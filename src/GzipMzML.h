// An indexed .mzML.gz read the way OpenMS's OnDiscMSExperiment reads an
// indexed mzML (1.24), streamed through zlib (src/GzipInput.h).
//
// WHY THIS EXISTS: a run with -out_spectra (and a run whose mzML FASTag's own
// reader cannot read) reads a plain mzML through OnDiscMSExperiment: the
// spectrum metadata loaded up front by OpenMS's mzML reader, then each
// spectrum's peaks decoded from its byte range in the file by the index. That
// reader opens the file by path and seeks in it, which a gzip stream does not
// allow, and the only other OpenMS way, loading the whole .mzML.gz, holds
// every spectrum in memory. This class does what OnDiscMSExperiment does, step
// for step, over the decompressed content:
//   - the index: found as IndexedMzMLDecoder::findIndexListOffset finds it
//     (the last 1023 bytes, the same pattern) and parsed by OpenMS's own
//     IndexedMzMLDecoder::domParseIndexedEnd_, on the same text;
//   - the metadata: OpenMS's mzML reader over the gzip file (no peaks), as
//     OnDiscMSExperiment::loadMetaData_ loads it; OpenMS's XML layer
//     decompresses gzip as it parses, a buffer at a time;
//   - a spectrum: its metadata, then its byte range (to the next spectrum,
//     the last one to the chromatograms or the index) given to OpenMS's
//     MzMLSpectrumDecoder, as IndexedMzMLHandler gives it, and the IM peak
//     type set as OnDiscMSExperiment sets it.
// So a spectrum is what OnDiscMSExperiment gives for the plain file, and
// -out_spectra writes the plain file's spectra. Each clone() reads through a
// cursor of its own; the index, offsets and metadata are shared.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <OpenMS/KERNEL/IMSExperimentRandomAccess.h>
#include <OpenMS/KERNEL/MSExperiment.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace FASTag::Gzip
{
  class Index;
  class Cursor;

  /**
    @brief An indexed .mzML.gz read as OnDiscMSExperiment reads an indexed mzML (see the file comment).
  */
  class OnDiscMzML : public OpenMS::IMSExperimentRandomAccess
  {
  public:
    OnDiscMzML();
    /// @brief A reader over the same file for another thread: shares the index and metadata, reads through its own cursor.
    OnDiscMzML(const OnDiscMzML& other);
    OnDiscMzML& operator=(const OnDiscMzML&) = delete;
    ~OnDiscMzML() override;

    /**
      @brief Opens the gzip-compressed mzML @p path, as OnDiscMSExperiment::openFile opens an mzML.

      @param[in] path the .mzML.gz (read again by OpenMS's mzML reader for the metadata)
      @param[in] gz the access points into its decompressed content (the whole content)
      @return false when the content has no index OpenMS reads (as OnDiscMSExperiment::openFile); the metadata
        is then not loaded
      @throw OpenMS::Exception::BaseException as OpenMS's mzML reader throws on the content
    */
    bool openFile(const std::string& path, std::shared_ptr<const Index> gz);

    /// @brief The spectrum metadata, as OnDiscMSExperiment::getMetaData() (null before a successful openFile()).
    std::shared_ptr<OpenMS::PeakMap> getMetaData() const;

    OpenMS::Size getNrSpectra() const override;
    OpenMS::Size getNrChromatograms() const override;
    /// @brief Spectrum @p id: its metadata and peaks, as OnDiscMSExperiment::getSpectrum gives it (default options).
    OpenMS::MSSpectrum getSpectrum(OpenMS::Size id) override;
    OpenMS::MSSpectrum getSpectrumMetadata(OpenMS::Size id) override;
    double getSpectrumRT(OpenMS::Size id) const override;
    OpenMS::UInt getSpectrumMSLevel(OpenMS::Size id) const override;
    bool isSortedByRT() const override;
    /// @brief Not read (FASTag reads no chromatograms): throws NotImplemented.
    OpenMS::MSChromatogram getChromatogram(OpenMS::Size id) override;
    std::shared_ptr<const OpenMS::ExperimentalSettings> getExperimentalSettings() const override;
    std::unique_ptr<OpenMS::IMSExperimentRandomAccess> clone() const override;

  private:
    struct Shared;
    std::shared_ptr<const Shared> shared_;
    std::shared_ptr<OpenMS::PeakMap> meta_;
    std::unique_ptr<Cursor> cursor_;
  };
}
