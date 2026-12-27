// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "GzipMzML.h"
#include "GzipInput.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/FileHandler.h>
#include <OpenMS/FORMAT/HANDLERS/IndexedMzMLDecoder.h>
#include <OpenMS/FORMAT/HANDLERS/MzMLSpectrumDecoder.h>
#include <OpenMS/FORMAT/OPTIONS/PeakFileOptions.h>
#include <OpenMS/IONMOBILITY/IMTypes.h>

#include <charconv>
#include <iostream>
#include <regex>
#include <string_view>

using namespace OpenMS;

namespace FASTag::Gzip
{
  namespace
  {
    /// OpenMS's index parser, which IndexedMzMLDecoder keeps protected: the
    /// same parse of the same text as IndexedMzMLDecoder::parseOffsets.
    struct IndexParser : public IndexedMzMLDecoder
    {
      using IndexedMzMLDecoder::domParseIndexedEnd_;
    };

    /// The offset of <indexList>, as IndexedMzMLDecoder::findIndexListOffset
    /// finds it in a file: the last 1023 bytes, the same pattern; -1 when it
    /// is not there.
    std::int64_t findIndexListOffset(Cursor& c)
    {
      constexpr std::uint64_t BUFFER = 1023;
      const std::uint64_t size = c.size();
      const std::uint64_t n = std::min(size, BUFFER);
      std::string tail(static_cast<std::size_t>(n), '\0');
      if (!c.read(size - n, tail.data(), tail.size())) return -1;
      static const std::regex listoffset_rx(R"(<[^>/]*indexListOffset\s*>\s*(\d*))");
      std::smatch m;
      if (!std::regex_search(tail, m, listoffset_rx) || m[1].length() == 0) return -1;
      // As IndexedMzMLUtils::stringToStreampos: an unsigned 64-bit number, else an error.
      const std::string digits = m[1].str();
      unsigned long long v = 0;
      const auto r = std::from_chars(digits.data(), digits.data() + digits.size(), v);
      if (r.ec != std::errc() || r.ptr != digits.data() + digits.size())
        throw Exception::ConversionError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                         "Could not convert string '" + digits + "' to a 64 bit integer.");
      return static_cast<std::int64_t>(v);
    }

    /// As OnDiscMSExperiment's: a spectrum with an ion mobility array is IM_PROFILE unless its metadata says otherwise.
    void setDefaultIMPeakType(MSSpectrum& spectrum)
    {
      if (spectrum.containsIMData() && spectrum.getIMPeakType() == IMPeakType::UNKNOWN)
        spectrum.setIMPeakType(IMPeakType::IM_PROFILE);
    }

    void checkMeta(Size id, Size n, const PeakMap* meta)
    {
      if (id >= n || (meta != nullptr && id >= meta->size()))
        throw Exception::IndexOverflow(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, static_cast<SignedSize>(id), n);
      if (meta == nullptr)
        throw Exception::IllegalArgument(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                         "Spectrum meta data (RT, MS level, precursors) is not available.");
    }
  }

  struct OnDiscMzML::Shared
  {
    std::string path;
    std::shared_ptr<const Index> gz;
    std::vector<std::uint64_t> spectra;      ///< spectrum offsets, in index order
    std::vector<std::uint64_t> chromatograms;  ///< chromatogram offsets
    std::uint64_t index_offset = 0;
    bool spectra_before_chroms = true;
  };

  OnDiscMzML::OnDiscMzML() = default;

  OnDiscMzML::OnDiscMzML(const OnDiscMzML& other)
    : IMSExperimentRandomAccess(other), shared_(other.shared_), meta_(other.meta_)
  {
    if (shared_) cursor_ = std::make_unique<Cursor>(shared_->gz);
  }

  OnDiscMzML::~OnDiscMzML() = default;

  bool OnDiscMzML::openFile(const std::string& path, std::shared_ptr<const Index> gz)
  {
    auto sh = std::make_shared<Shared>();
    sh->path = path;
    sh->gz = gz;
    Cursor c(gz);
    // IndexedMzMLHandler::parseFooter_: the offset, then the index after it.
    const std::int64_t index_offset = findIndexListOffset(c);
    if (index_offset < 0)
    {
      std::cerr << "IndexedMzMLHandler: Could not find element indexListOffset at the end of " << path
                << ". Maybe this is not an indexedMzML.\n";
      return false;
    }
    const std::uint64_t size = gz->size();
    if (static_cast<std::uint64_t>(index_offset) > size)
    {
      std::cerr << "IndexedMzMLDecoder::parseOffsets Error: Offset was " << index_offset << " (not between 0 and "
                << size << ").\n";
      return false;
    }
    const std::uint64_t tail_length = size - static_cast<std::uint64_t>(index_offset);
    if (tail_length == 0) return false;
    // IndexedMzMLDecoder::parseOffsets: "<indexedmzML>", the bytes from the offset to the end, "\n".
    std::string xml = "<indexedmzML>";
    const std::size_t prefix = xml.size();
    xml.resize(prefix + static_cast<std::size_t>(tail_length) + 1);
    if (!c.read(static_cast<std::uint64_t>(index_offset), xml.data() + prefix, static_cast<std::size_t>(tail_length)))
      return false;
    xml.back() = '\n';
    IndexedMzMLDecoder::OffsetVector spectra, chromatograms;
    const int res = IndexParser().domParseIndexedEnd_(xml, spectra, chromatograms);
    std::string().swap(xml);
    for (const auto& o : spectra) sh->spectra.push_back(static_cast<std::uint64_t>(static_cast<std::streamoff>(o.second)));
    for (const auto& o : chromatograms)
      sh->chromatograms.push_back(static_cast<std::uint64_t>(static_cast<std::streamoff>(o.second)));
    sh->index_offset = static_cast<std::uint64_t>(index_offset);
    sh->spectra_before_chroms = sh->spectra.empty() || sh->chromatograms.empty() || sh->spectra[0] < sh->chromatograms[0];
    if (res != 0) return false;
    // OnDiscMSExperiment::loadMetaData_: every spectrum's metadata, no peaks.
    auto meta = std::make_shared<PeakMap>();
    FileHandler f;
    PeakFileOptions options;
    options.setFillData(false);
    f.setOptions(options);
    f.loadExperiment(path, *meta, {FileTypes::MZML});
    shared_ = sh;
    meta_ = meta;
    cursor_ = std::make_unique<Cursor>(gz);
    return true;
  }

  std::shared_ptr<PeakMap> OnDiscMzML::getMetaData() const { return meta_; }

  Size OnDiscMzML::getNrSpectra() const { return shared_ ? shared_->spectra.size() : 0; }

  Size OnDiscMzML::getNrChromatograms() const { return shared_ ? shared_->chromatograms.size() : 0; }

  MSSpectrum OnDiscMzML::getSpectrum(Size id)
  {
    const Shared& sh = *shared_;
    const Size n = sh.spectra.size();
    if (id >= n)
      throw Exception::IllegalArgument(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                       "id needs to be smaller than the number of spectra, was " + std::to_string(id) +
                                           " maximal allowed is " + std::to_string(n));
    MSSpectrum spectrum;
    if (meta_) spectrum = (*meta_)[id];
    // IndexedMzMLHandler::getSpectrumById_helper_: to the next spectrum; the
    // last one to the chromatograms (when they follow) or to the index.
    const std::uint64_t start = sh.spectra[id];
    std::uint64_t end = 0;
    if (id + 1 == n) end = sh.chromatograms.empty() || !sh.spectra_before_chroms ? sh.index_offset : sh.chromatograms[0];
    else end = sh.spectra[id + 1];
    std::string text;
    if (end > start)
    {
      text.resize(static_cast<std::size_t>(end - start));
      if (!cursor_->read(start, text.data(), text.size()))
        throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "spectrum index " + std::to_string(id),
                                    cursor_->error() + " in " + sh.path);
      // As std::string(buffer) there: up to the first NUL.
      if (const std::size_t z = text.find('\0'); z != std::string::npos) text.resize(z);
    }
    MzMLSpectrumDecoder(false).domParseSpectrum(text, spectrum);
    spectrum.updateRanges();
    if (meta_) setDefaultIMPeakType(spectrum);
    return spectrum;
  }

  MSSpectrum OnDiscMzML::getSpectrumMetadata(Size id)
  {
    checkMeta(id, getNrSpectra(), meta_.get());
    MSSpectrum spectrum = (*meta_)[id];
    spectrum.clear(false);
    spectrum.getFloatDataArrays().clear();
    spectrum.getStringDataArrays().clear();
    spectrum.getIntegerDataArrays().clear();
    return spectrum;
  }

  double OnDiscMzML::getSpectrumRT(Size id) const
  {
    checkMeta(id, getNrSpectra(), meta_.get());
    return (*meta_)[id].getRT();
  }

  UInt OnDiscMzML::getSpectrumMSLevel(Size id) const
  {
    checkMeta(id, getNrSpectra(), meta_.get());
    return (*meta_)[id].getMSLevel();
  }

  bool OnDiscMzML::isSortedByRT() const { return meta_ && meta_->isSorted(false); }

  MSChromatogram OnDiscMzML::getChromatogram(Size)
  {
    throw Exception::NotImplemented(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION);
  }

  std::shared_ptr<const ExperimentalSettings> OnDiscMzML::getExperimentalSettings() const
  {
    return std::static_pointer_cast<const ExperimentalSettings>(meta_);
  }

  std::unique_ptr<IMSExperimentRandomAccess> OnDiscMzML::clone() const { return std::make_unique<OnDiscMzML>(*this); }
}
