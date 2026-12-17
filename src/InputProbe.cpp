// -probe_input and -dump_spectrum (1.12 G1). See InputProbe.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "InputProbe.h"

#include "AcquisitionProbe.h"
#include "GzipInput.h"
#include "GzipMzML.h"
#include "IndexedMzMLReader.h"
#include "IonSeries.h"
#include "MgfReader.h"
#include "MzPeakStream.h"
#include "NumFormat.h"
#include "RunQC.h"
#include "Shortlist.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/FASTAFile.h>
#include <OpenMS/FORMAT/FileHandler.h>
#include <OpenMS/FORMAT/FileNameUtils.h>
#include <OpenMS/FORMAT/FileTypes.h>
#include <OpenMS/FORMAT/MzMLFile.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/KERNEL/MSExperiment.h>
#include <OpenMS/KERNEL/OnDiscMSExperiment.h>
#include <OpenMS/METADATA/MassAnalyzer.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>
#include <OpenMS/SYSTEM/File.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <functional>
#include <memory>

#ifdef _OPENMP
#include <omp.h>
#endif

using namespace OpenMS;

namespace FASTag::Probe
{
  // ---- JSON ---------------------------------------------------------------

  JsonObject::JsonObject(const char* record)
  {
    buf_ = "{\"record\":";
    buf_ += jsonString(record);
  }

  void JsonObject::key_(const char* key)
  {
    buf_ += ',';
    buf_ += jsonString(key);
    buf_ += ':';
  }

  JsonObject& JsonObject::str(const char* key, std::string_view v)
  {
    key_(key);
    buf_ += jsonString(v);
    return *this;
  }

  JsonObject& JsonObject::strOrNull(const char* key, std::string_view v)
  {
    key_(key);
    buf_ += v.empty() ? std::string("null") : jsonString(v);
    return *this;
  }

  JsonObject& JsonObject::num(const char* key, double v)
  {
    key_(key);
    appendJsonNumber(buf_, v);
    return *this;
  }

  JsonObject& JsonObject::count(const char* key, std::size_t v)
  {
    key_(key);
    appendNum(buf_, v);
    return *this;
  }

  JsonObject& JsonObject::integer(const char* key, long long v)
  {
    key_(key);
    appendNum(buf_, v);
    return *this;
  }

  JsonObject& JsonObject::boolean(const char* key, bool v)
  {
    key_(key);
    buf_ += v ? "true" : "false";
    return *this;
  }

  JsonObject& JsonObject::null(const char* key)
  {
    key_(key);
    buf_ += "null";
    return *this;
  }

  JsonObject& JsonObject::raw(const char* key, std::string_view json)
  {
    key_(key);
    buf_ += json;
    return *this;
  }

  std::string JsonObject::line() const { return buf_ + "}\n"; }

  // ---- mzML header --------------------------------------------------------

  namespace
  {
    /// Value of attribute @p name in the tag starting at @p at ("" if none).
    std::string attr(std::string_view xml, std::size_t at, std::string_view name)
    {
      const std::size_t end = xml.find('>', at);
      const std::string_view tag = xml.substr(at, end == std::string_view::npos ? std::string_view::npos : end - at);
      for (std::size_t k = tag.find(name); k != std::string_view::npos; k = tag.find(name, k + 1))
      {
        // a whole attribute name: preceded by whitespace, followed by =
        if (k == 0 || !(tag[k - 1] == ' ' || tag[k - 1] == '\t' || tag[k - 1] == '\n' || tag[k - 1] == '\r')) continue;
        std::size_t e = k + name.size();
        while (e < tag.size() && (tag[e] == ' ' || tag[e] == '\t')) ++e;
        if (e >= tag.size() || tag[e] != '=') continue;
        ++e;
        while (e < tag.size() && (tag[e] == ' ' || tag[e] == '\t')) ++e;
        if (e >= tag.size() || (tag[e] != '"' && tag[e] != '\'')) continue;
        const char q = tag[e];
        const std::size_t v = e + 1;
        const std::size_t ve = tag.find(q, v);
        if (ve == std::string_view::npos) return {};
        return std::string(tag.substr(v, ve - v));
      }
      return {};
    }

    /// Position of the next element <@p name (followed by a name end).
    std::size_t findElement(std::string_view xml, std::string_view name, std::size_t from, std::size_t to)
    {
      const std::string open = "<" + std::string(name);
      for (std::size_t k = xml.find(open, from); k != std::string_view::npos && k < to; k = xml.find(open, k + 1))
      {
        const std::size_t e = k + open.size();
        if (e < xml.size() && (xml[e] == ' ' || xml[e] == '>' || xml[e] == '/' || xml[e] == '\t' || xml[e] == '\n' ||
                               xml[e] == '\r'))
          return k;
      }
      return std::string_view::npos;
    }
  }

  bool isAnalyzerAccession(std::string_view a)
  {
    // MS:1000443 mass analyzer type and its children (psi-ms.obo).
    static const std::array<std::string_view, 18> ANALYZERS = {
        "MS:1000443", "MS:1000078", "MS:1000079", "MS:1000080", "MS:1000081", "MS:1000082",
        "MS:1000083", "MS:1000084", "MS:1000254", "MS:1000264", "MS:1000284", "MS:1000288",
        "MS:1000291", "MS:1000484", "MS:1000139", "MS:1002806", "MS:1003379", "MS:1003378"};
    return std::find(ANALYZERS.begin(), ANALYZERS.end(), a) != ANALYZERS.end();
  }

  MzmlHeader parseMzmlHeader(std::string_view xml)
  {
    MzmlHeader h;
    const std::size_t n = xml.size();
    for (std::size_t ic = findElement(xml, "instrumentConfiguration", 0, n); ic != std::string_view::npos;
         ic = findElement(xml, "instrumentConfiguration", ic + 1, n))
    {
      const std::string id = attr(xml, ic, "id");
      const std::size_t end = std::min(n, xml.find("</instrumentConfiguration>", ic));
      std::string name;
      int best_order = -1;
      for (std::size_t a = findElement(xml, "analyzer", ic, end); a != std::string_view::npos;
           a = findElement(xml, "analyzer", a + 1, end))
      {
        const std::size_t ae = std::min(end, xml.find("</analyzer>", a));
        int order = 0;
        const std::string o = attr(xml, a, "order");
        std::from_chars(o.data(), o.data() + o.size(), order);
        for (std::size_t c = findElement(xml, "cvParam", a, ae); c != std::string_view::npos;
             c = findElement(xml, "cvParam", c + 1, ae))
        {
          if (!isAnalyzerAccession(attr(xml, c, "accession"))) continue;
          if (order >= best_order)
          {
            best_order = order;
            name = attr(xml, c, "name");
          }
          break;
        }
      }
      if (!id.empty()) h.analyzer_of[id] = name;
      if (end >= n) break;
    }
    if (const std::size_t run = findElement(xml, "run", 0, n); run != std::string_view::npos)
      h.default_config = attr(xml, run, "defaultInstrumentConfigurationRef");
    return h;
  }

  MzmlHeader readMzmlHeader(const std::string& path)
  {
    constexpr std::size_t MAX_BYTES = 8u << 20, STEP = 1u << 16;
    // A gzip-compressed mzML (1.24): its decompressed head.
    if (Gzip::isGzip(path)) return parseMzmlHeader(Gzip::readUntil(path, "<spectrumList", MAX_BYTES));
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::string buf;
    while (buf.size() < MAX_BYTES)
    {
      const std::size_t have = buf.size();
      buf.resize(have + STEP);
      f.read(buf.data() + have, static_cast<std::streamsize>(STEP));
      buf.resize(have + static_cast<std::size_t>(f.gcount()));
      // <run ...> precedes the spectrumList and carries the default ref.
      const std::size_t sl = buf.find("<spectrumList");
      if (sl != std::string::npos)
      {
        buf.resize(sl);
        break;
      }
      if (f.gcount() == 0) break;
    }
    return parseMzmlHeader(buf);
  }

  RunQC::InstrumentMap analyzerMap(const std::string& mzml, const Instrument* run_instrument)
  {
    RunQC::InstrumentMap map;
    if (!mzml.empty())
    {
      const MzmlHeader h = readMzmlHeader(mzml);
      for (const auto& [id, name] : h.analyzer_of) map.by_config[id] = RunQC::analyzerFromName(name);
      map.default_config = h.default_config;
    }
    if (run_instrument) map.run_default = RunQC::lastAnalyzerOf(*run_instrument);
    return map;
  }

  std::string scanConfigRef(std::string_view xml)
  {
    const std::size_t cut = std::min(xml.size(), xml.find("<binaryDataArrayList"));
    const std::size_t sl = findElement(xml, "scanList", 0, cut);
    if (sl == std::string_view::npos) return {};
    const std::size_t sc = findElement(xml, "scan", sl + 1, cut);
    if (sc == std::string_view::npos) return {};
    return attr(xml, sc, "instrumentConfigurationRef");
  }

  const char* indexStateName(bool has_index_list, bool rebuilt)
  {
    if (!has_index_list) return "absent";
    return rebuilt ? "stale" : "ok";
  }

  bool hasIndexListOffset(const std::string& path)
  {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamoff size = f.tellg();
    const std::streamoff take = std::min<std::streamoff>(size, 4096);
    std::string tail(static_cast<std::size_t>(take), '\0');
    f.seekg(size - take);
    f.read(tail.data(), take);
    return tail.find("<indexListOffset>") != std::string::npos;
  }

  namespace
  {
    /// hasIndexListOffset() over the decompressed content of a gzip file (1.24).
    bool gzHasIndexListOffset(const std::shared_ptr<const Gzip::Index>& gz)
    {
      const std::uint64_t size = gz->size();
      const std::uint64_t take = std::min<std::uint64_t>(size, 4096);
      std::string tail(static_cast<std::size_t>(take), '\0');
      Gzip::Cursor c(gz);
      return c.read(size - take, tail.data(), tail.size()) && tail.find("<indexListOffset>") != std::string::npos;
    }
  }

  // ---- shared reader setup ------------------------------------------------

  namespace
  {
    enum class Kind
    {
      MZML,
      MZPEAK,
      MGF
    };

    bool isMzPeakPath(const std::string& p)
    {
      return FileHandler::getTypeByFileName(p) == FileTypes::MZPEAK || MzPeakFile::isMzPeak(p);
    }

    /// The input's kind as FASTag's run decides it, or Status::UNSUPPORTED;
    /// @p gzip: a gzip-compressed mzML or MGF (src/GzipInput.h).
    Status kindOf(const std::string& in, Kind& kind, std::string& error, bool& gzip)
    {
      bool mzpeak = isMzPeakPath(in);
      const Gzip::Verdict v = Gzip::classify(in, mzpeak);
      if (!v.refusal.empty())
      {
        error = v.refusal;
        return Status::UNSUPPORTED;
      }
      gzip = v.gzip;
      // getTypeByFileName sees through ".gz": x.mzpeak.gz is refused above, x.mzML.gz is no mzPeak.
      if (gzip) mzpeak = false;
      if (mzpeak)
      {
        if (!MzPeakFile::isSupported())
        {
          error = "This build has no mzPeak support: the OpenMS it uses was built without it "
                  "(OPENMS_ENABLE_MZPEAK). Supply mzML.";
          return Status::UNSUPPORTED;
        }
        kind = Kind::MZPEAK;
        return Status::OK;
      }
      if (FileHandler::getTypeByFileName(in) == FileTypes::MGF)
      {
        kind = Kind::MGF;
        return Status::OK;
      }
      std::string lower = Gzip::plainName(in);
      std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
      if (lower.size() >= 5 && lower.compare(lower.size() - 5, 5, ".mzml") == 0)
      {
        kind = Kind::MZML;
        return Status::OK;
      }
      error = "Input '" + in + "' is neither .mzML, .mzpeak nor .mgf.";
      return Status::UNSUPPORTED;
    }

    const char* kindName(Kind k)
    {
      return k == Kind::MZML ? "mzML" : k == Kind::MZPEAK ? "mzPeak" : "MGF";
    }

    /// The MGF reader a run opens: over the file, or over a gzip file's decompressed content (@p gz).
    std::unique_ptr<FASTag::MgfReader> openMgf(const std::string& in, std::shared_ptr<const Gzip::Index> gz)
    {
      return std::make_unique<FASTag::MgfReader>(in, std::move(gz));
    }

    /// The mzML readers, chosen as a run without -out_spectra chooses them.
    struct MzmlReaders
    {
      std::unique_ptr<FASTag::IndexedMzMLReader> fast;
      /// OnDiscMSExperiment, or for a .mzML.gz its streamed equivalent (Gzip::OnDiscMzML).
      std::unique_ptr<IMSExperimentRandomAccess> ondisc;
      std::shared_ptr<PeakMap> ondisc_meta;
      bool ondisc_ok = false;
      PeakMap exp;
      std::size_t n = 0;
      /// gzip (1.24): the access points into the decompressed content, which the readers read as a plain file.
      std::shared_ptr<const Gzip::Index> gz;

      void open(const std::string& in, std::shared_ptr<const Gzip::Index> gz_index = nullptr)
      {
        gz = std::move(gz_index);
        auto candidate = std::make_unique<FASTag::IndexedMzMLReader>(in, gz);
        if (candidate->ok() && candidate->reportsSpectrumMetadata())
        {
          fast = std::move(candidate);
          n = fast->getNrSpectra();
          return;
        }
        if (gz)
        {
          auto od = std::make_unique<Gzip::OnDiscMzML>();
          if ((ondisc_ok = od->openFile(in, gz))) ondisc_meta = od->getMetaData();
          ondisc = std::move(od);
        }
        else
        {
          auto od = std::make_unique<OnDiscMSExperiment>();
          if ((ondisc_ok = od->openFile(in))) ondisc_meta = od->getMetaData();
          ondisc = std::move(od);
        }
        if (ondisc_ok)
        {
          n = ondisc->getNrSpectra();
          return;
        }
        // gzip: OpenMS's XML layer decompresses the file as it loads it.
        FileHandler().loadExperiment(in, exp, {FileTypes::MZML});
        n = exp.size();
      }
    };

    /**
      A gzip-compressed input's first spectra, found as the probe decompresses
      it (1.24): the probe stops once it has the spectra it reads, so a large
      .mzML.gz or .mgf.gz is not read to its end. Given the decompressed
      content a piece at a time (Gzip::Index::Consumer), it ends the content
      where spectrum @c want (0-based) starts: the probe then reads spectra
      0 to want - 1, at the offsets a scan of the plain file finds.
    */
    struct PrefixScan
    {
      bool mgf = false;
      std::size_t want = 0;
      std::vector<std::uint64_t> offsets;  ///< mzML: where each <spectrum starts, then where the last ends
      std::size_t begins = 0;              ///< MGF: BEGIN IONS lines seen
      bool in_list = false;                ///< mzML: inside the spectrumList
      bool done = false;                   ///< nothing more to look for: read to the end
      std::string carry;                   ///< the end of the last piece, not yet looked at
      std::uint64_t carry_at = 0;          ///< where carry starts

      static bool isNameEnd(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '>'; }

      std::uint64_t operator()(std::string_view piece, std::uint64_t at)
      {
        if (done) return Gzip::Index::NO_CUT;
        std::string buf;
        buf.reserve(carry.size() + piece.size());
        buf += carry;
        buf += piece;
        const std::uint64_t base = carry_at;
        static_cast<void>(at);
        return mgf ? mgf_(buf, base) : mzml_(buf, base);
      }

    private:
      // As IndexedMzMLReader::scanSpectrumOffsets: a <spectrum tag (name
      // ended) inside the spectrumList. A tag is looked at once 32 bytes
      // after its start are there.
      std::uint64_t mzml_(const std::string& buf, std::uint64_t base)
      {
        constexpr std::size_t SEEN = 32;
        constexpr std::string_view OPEN = "<spectrum", LIST_OPEN = "<spectrumList", LIST_CLOSE = "</spectrumList";
        const auto tag_at = [&buf](std::size_t k, std::string_view name) {
          return buf.compare(k, name.size(), name) == 0 && k + name.size() < buf.size() &&
                 isNameEnd(buf[k + name.size()]);
        };
        const std::size_t limit = buf.size() > SEEN ? buf.size() - SEEN : 0;
        for (std::size_t k = buf.find('<'); k != std::string::npos && k < limit; k = buf.find('<', k + 1))
        {
          if (!in_list)
          {
            in_list = tag_at(k, LIST_OPEN);
            continue;
          }
          // The list ends within the spectra wanted: the content is read to its end.
          if (tag_at(k, LIST_CLOSE))
          {
            done = true;
            return Gzip::Index::NO_CUT;
          }
          if (!tag_at(k, OPEN)) continue;
          offsets.push_back(base + k);
          if (offsets.size() == want + 1) return base + k;
        }
        keep_(buf, base, limit);
        return Gzip::Index::NO_CUT;
      }

      // As MgfReader's markers: a line whose content, trimmed of spaces, tabs
      // and CRs, is BEGIN IONS. A line is looked at once it is complete.
      std::uint64_t mgf_(const std::string& buf, std::uint64_t base)
      {
        std::size_t pos = 0;
        while (true)
        {
          const std::size_t nl = buf.find('\n', pos);
          if (nl == std::string::npos) break;
          std::size_t b = pos, e = nl;
          // A UTF-8 byte-order mark before the first line (MgfReader skips it).
          if (base + b == 0 && buf.compare(0, 3, "\xEF\xBB\xBF") == 0) b = 3;
          while (b < e && (buf[b] == ' ' || buf[b] == '\t' || buf[b] == '\r')) ++b;
          while (e > b && (buf[e - 1] == ' ' || buf[e - 1] == '\t' || buf[e - 1] == '\r')) --e;
          if (std::string_view(buf).substr(b, e - b) == "BEGIN IONS" && ++begins == want + 1) return base + pos;
          pos = nl + 1;
        }
        keep_(buf, base, pos);
        return Gzip::Index::NO_CUT;
      }

      /// Keeps buf from @p from on, for the next piece.
      void keep_(const std::string& buf, std::uint64_t base, std::size_t from)
      {
        carry.assign(buf, from, std::string::npos);
        carry_at = base + from;
      }
    };

    /**
      Decompresses the gzip file @p in as far as the probe needs (PrefixScan):
      the first @p want spectra (of an MGF when @p mgf). @return the access
      points, as far as the pass went; @p offsets the mzML spectrum offsets
      when it stopped early.
    */
    std::shared_ptr<const Gzip::Index> probePrefix(const std::string& in, bool mgf, std::size_t want,
                                                   std::vector<std::uint64_t>& offsets)
    {
      PrefixScan scan;
      scan.mgf = mgf;
      scan.want = want;
      auto gz = Gzip::Index::build(in, [&scan](std::string_view piece, std::uint64_t at) { return scan(piece, at); });
      offsets = std::move(scan.offsets);
      return gz;
    }

    std::string lowerCase(std::string s)
    {
      std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
      return s;
    }

    /// The name of the last analyser of an OpenMS Instrument (mzPeak).
    std::string lastAnalyzer(const Instrument& inst)
    {
      const MassAnalyzer* best = nullptr;
      for (const MassAnalyzer& a : inst.getMassAnalyzers())
        if (a.getType() != MassAnalyzer::AnalyzerType::ANALYZERNULL && (!best || a.getOrder() >= best->getOrder()))
          best = &a;
      if (!best) return {};
      return lowerCase(MassAnalyzer::NamesOfAnalyzerType[static_cast<std::size_t>(best->getType())]);
    }

    /// Reads [first, first + min(len, 16 KB)) of @p f.
    std::string readHead(std::istream& f, std::pair<std::uint64_t, std::uint64_t> range)
    {
      if (range.second <= range.first) return {};
      const std::uint64_t len = std::min<std::uint64_t>(range.second - range.first, 16384);
      std::string s(static_cast<std::size_t>(len), '\0');
      f.clear();
      f.seekg(static_cast<std::streamoff>(range.first));
      f.read(s.data(), static_cast<std::streamsize>(len));
      s.resize(static_cast<std::size_t>(f.gcount()));
      return s;
    }
  }

  // ---- -probe_input -------------------------------------------------------

  bool isFastaPath(const std::string& p)
  {
    std::string l = p;
    std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c) { return std::tolower(c); });
    for (const char* ext : {".fasta", ".fa", ".faa", ".fas"})
    {
      const std::size_t n = std::char_traits<char>::length(ext);
      if (l.size() > n && l.compare(l.size() - n, n, ext) == 0) return true;
    }
    return false;
  }

  std::string fastaRecord(const std::string& path, const std::vector<std::string>& decoy_affixes)
  {
    JsonObject f("fasta");
    f.str("path", path);
    try
    {
      std::vector<FASTAFile::FASTAEntry> entries;
      FASTAFile().load(path, entries);
      std::size_t decoys = 0;
      std::map<std::string, std::size_t> by_affix;
      for (const FASTAFile::FASTAEntry& e : entries)
      {
        if (!FASTag::Shortlist::isDecoy(e.identifier, decoy_affixes)) continue;
        ++decoys;
        for (const std::string& af : decoy_affixes)
          if (FASTag::Shortlist::isDecoy(e.identifier, {af})) { ++by_affix[af]; break; }
      }
      std::string affix;
      std::size_t best = 0;
      for (const auto& [af, n] : by_affix)
        if (n > best) { best = n; affix = af; }
      f.count("proteins", entries.size()).count("decoys", decoys).strOrNull("decoy_affix", affix);
    }
    catch (const Exception::BaseException& e)
    {
      f.null("proteins").null("decoys").null("decoy_affix").str("error", e.what());
    }
    return f.line();
  }

  ProbeOutput probeInput(const std::string& in, const ProbeOptions& opt)
  {
    namespace Acq = FASTag::Acquisition;
    namespace IS = FASTag::IonSeries;
    ProbeOutput out;
    // A FASTA alone (the GUI's cheap database check): the probe and fasta
    // records only; no spectra file is read.
    if (isFastaPath(in))
    {
      if (!File::readable(in))
      {
        out.status = Status::NOT_READABLE;
        out.error = "Cannot read '" + in + "'.";
        return out;
      }
      out.jsonl = JsonObject("probe").integer("format", FORMAT).str("version", opt.version).str("input", in)
                      .str("file_format", "FASTA").line();
      out.jsonl += fastaRecord(in, opt.decoy_affixes);
      out.jsonl += JsonObject("end").line();
      return out;
    }
    Kind kind = Kind::MZML;
    bool gzip = false;
    if ((out.status = kindOf(in, kind, out.error, gzip)) != Status::OK) return out;
    const Acq::ProbeLimits lim = Acq::probeLimits(opt.probe_spectra);

    // What the passes below collect.
    bool gz_partial = false;  // gzip: the probe stopped before the end (the first spectra only)
    std::size_t gz_read = 0;  // ... after this many spectra
    std::string inst_name, inst_model, analyzer, analyzer_from;
    std::size_t ms1 = 0, ms2 = 0;
    std::vector<MSSpectrum> heads;           // the probed MS2, without peaks
    std::vector<std::string> head_configs;   // their scan's instrument configuration ("" = none)
    const char* index_state = "not_applicable";
    Acq::ProbeResult acq;
    try
    {
      Acq::ProbeSource src;
      src.n_total = 0;
      std::unique_ptr<FASTag::MgfReader> mgf;
      MzmlReaders mz;
      if (kind == Kind::MZPEAK)
      {
        const MzPeakRunScan scan = scanMzPeakRun(in, lim, opt.mzpeak_threads);
        ms1 = scan.ms1;
        ms2 = scan.ms2;
        heads = scan.ms2_head;
        head_configs.assign(heads.size(), std::string());
        inst_name = scan.settings.getInstrument().getName();
        inst_model = scan.settings.getInstrument().getModel();
        analyzer = lastAnalyzer(scan.settings.getInstrument());
        if (!analyzer.empty()) analyzer_from = "run_default";
        src.mzpeak = true;
        src.mzpeak_threads = opt.mzpeak_threads;
      }
      else if (kind == Kind::MGF)
      {
        try
        {
          // gzip: decompressed only as far as the blocks the probe reads (PrefixScan).
          std::shared_ptr<const Gzip::Index> gz;
          if (gzip)
          {
            std::vector<std::uint64_t> unused;
            gz = probePrefix(in, true, lim.max_spectra, unused);
            gz_partial = !gz->whole();
          }
          mgf = openMgf(in, gz);
          if (gz_partial) gz_read = mgf->getNrSpectra();
        }
        catch (const Exception::FileEmpty&)
        {
          out.status = Status::EMPTY;
          out.error = "'" + in + "' contains no BEGIN IONS block; is it an MGF file?";
          return out;
        }
        catch (const Exception::FileNotReadable& e)
        {
          out.status = Status::NOT_READABLE;
          out.error = e.what();
          return out;
        }
        // Every MGF block is an MS2 (MgfReader.h).
        ms2 = mgf->getNrSpectra();
        for (std::size_t i = 0; i < ms2 && heads.size() < lim.max_ms2 && i < lim.max_spectra; ++i)
        {
          MSSpectrum s;
          try
          {
            s = mgf->getSpectrum(i);
          }
          catch (const Exception::BaseException&)
          {
            // A block the tagging loop would report; its head counts as unknown.
            s = MSSpectrum();
            s.setMSLevel(2);
          }
          s.clear(false);
          heads.push_back(std::move(s));
        }
        head_configs.assign(heads.size(), std::string());
        src.mgf = mgf.get();
        src.n_total = ms2;
      }
      else
      {
        if (gzip)
        {
          // Decompressed only as far as the spectra the probe reads (PrefixScan):
          // the acquisition probe's, and the first METADATA_PROBE for the
          // reader's check. A file whose spectra end before that is read whole,
          // and probed as the plain file.
          const std::size_t want = std::max<std::size_t>(lim.max_spectra, FASTag::IndexedMzMLReader::METADATA_PROBE);
          std::vector<std::uint64_t> offsets;
          std::shared_ptr<const Gzip::Index> gz = probePrefix(in, false, want, offsets);
          if (!gz->whole() && offsets.size() == want + 1)
          {
            auto prefix = std::make_unique<FASTag::IndexedMzMLReader>(in, gz, std::move(offsets));
            if (prefix->ok() && prefix->reportsSpectrumMetadata())
            {
              mz.gz = gz;
              mz.fast = std::move(prefix);
              mz.n = mz.fast->getNrSpectra();
              gz_partial = true;
              gz_read = mz.n;
            }
          }
          // The whole content (or one FASTag's mzML reader cannot read: then as the run reads it).
          if (!mz.fast) mz.open(in, gz->whole() ? gz : Gzip::Index::build(in));
        }
        else mz.open(in);
        // Run-level instrument, as -digest_out reads it (the header alone).
        try
        {
          PeakMap head;
          MzMLFile mf;
          mf.getOptions().setMetadataOnly(true);
          mf.load(in, head);
          inst_name = head.getInstrument().getName();
          inst_model = head.getInstrument().getModel();
        }
        catch (const Exception::BaseException&)
        {
        }
        const MzmlHeader header = readMzmlHeader(in);
        // The scan configuration of a kept head. Of a gzip-compressed file
        // through the reader that has just read the head: its cursor still
        // holds those bytes, where a stream of its own would decompress the
        // text again.
        std::unique_ptr<std::istream> raw;
        if (mz.fast && !mz.gz) raw = std::make_unique<std::ifstream>(in, std::ios::binary);
        const auto config_of = [&raw, &mz](FASTag::IndexedMzMLReader& r, std::size_t i) -> std::string {
          if (!mz.gz) return scanConfigRef(readHead(*raw, r.spectrumByteRange(i)));
          const auto range = r.spectrumByteRange(i);
          if (range.second <= range.first) return {};
          return scanConfigRef(r.readBytes(range.first, static_cast<std::size_t>(
                                                            std::min<std::uint64_t>(range.second - range.first, 16384))));
        };
        // One spectrum, in order: the counts, and the first MS2 heads.
        const auto take = [&](std::size_t i, MSSpectrum& s, const std::function<std::string()>& config) {
          if (s.getMSLevel() == 1) ++ms1;
          if (s.getMSLevel() != 2) return;
          ++ms2;
          if (i >= lim.max_spectra || heads.size() >= lim.max_ms2) return;
          s.clear(false);
          heads.push_back(std::move(s));
          head_configs.push_back(config());
        };
        // A gzip-compressed file is read in parallel rounds, each thread
        // through a reader copy (a cursor) of its own, and taken in order:
        // one serial pass would decompress the whole text once more on one
        // core. The counts and heads are the serial loop's.
        std::vector<std::unique_ptr<FASTag::IndexedMzMLReader>> copies;
        int team = 1;
#ifdef _OPENMP
        team = std::max(1, omp_get_max_threads());
#endif
        if (mz.fast && mz.gz && team > 1 && mz.n > 1)
          for (int t = 1; t < team; ++t)
          {
            auto c = std::make_unique<FASTag::IndexedMzMLReader>(*mz.fast);
            if (!c->ok())
            {
              copies.clear();
              break;
            }
            copies.push_back(std::move(c));
          }
        std::shared_ptr<PeakMap> od_meta = mz.ondisc_ok ? mz.ondisc_meta : nullptr;
        if (!copies.empty())
        {
          const int threads = static_cast<int>(copies.size()) + 1;
          constexpr std::size_t PER = 64;  // spectra a thread reads in a row
          const std::size_t round = PER * static_cast<std::size_t>(threads);
          std::vector<MSSpectrum> got(round);
          std::vector<std::string> cfg(round);
          std::vector<std::exception_ptr> failed(round);
          for (std::size_t i0 = 0; i0 < mz.n; i0 += round)
          {
            const std::size_t k_end = std::min(round, mz.n - i0);
            const bool heads_open = i0 < lim.max_spectra && heads.size() < lim.max_ms2;
#pragma omp parallel for num_threads(threads) schedule(static, PER)
            for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(k_end); ++k)
            {
              int tid = 0;
#ifdef _OPENMP
              tid = omp_get_thread_num();
#endif
              FASTag::IndexedMzMLReader& r = tid == 0 ? *mz.fast : *copies[static_cast<std::size_t>(tid - 1)];
              const std::size_t at = static_cast<std::size_t>(k);
              try
              {
                got[at] = r.getSpectrumMetadata(i0 + at);
                cfg[at].clear();
                if (heads_open && got[at].getMSLevel() == 2 && i0 + at < lim.max_spectra) cfg[at] = config_of(r, i0 + at);
              }
              catch (...)
              {
                failed[at] = std::current_exception();
              }
            }
            for (std::size_t k = 0; k < k_end; ++k)
            {
              if (failed[k]) std::rethrow_exception(failed[k]);
              take(i0 + k, got[k], [&cfg, k] { return cfg[k]; });
            }
          }
        }
        else
          for (std::size_t i = 0; i < mz.n; ++i)
          {
            MSSpectrum s;
            if (mz.fast) s = mz.fast->getSpectrumMetadata(i);
            else if (od_meta) s = i < od_meta->size() ? (*od_meta)[i] : MSSpectrum();
            else s = mz.exp[i];
            take(i, s, [&] { return mz.fast ? config_of(*mz.fast, i) : std::string(); });
          }
        // The analyser most probed MS2 are read out in; the run's default
        // configuration for MS2 that name none.
        std::map<std::string, std::size_t> votes;
        bool from_scans = false;
        for (const std::string& ref : head_configs)
        {
          const std::string& cfg = ref.empty() ? header.default_config : ref;
          from_scans = from_scans || !ref.empty();
          const auto it = header.analyzer_of.find(cfg);
          if (it != header.analyzer_of.end() && !it->second.empty()) ++votes[it->second];
        }
        if (heads.empty() && !header.default_config.empty())
        {
          const auto it = header.analyzer_of.find(header.default_config);
          if (it != header.analyzer_of.end() && !it->second.empty()) votes[it->second] = 1;
        }
        std::size_t best = 0;
        for (const auto& [name, n] : votes)
          if (n > best) { best = n; analyzer = name; }
        if (!analyzer.empty()) analyzer_from = from_scans ? "spectra" : "run_default";
        // The index; of a gzip-compressed file, that of the decompressed text,
        // which the run reads by it as it reads a plain file. A probe that
        // stopped early has not seen it.
        const bool has_index = mz.gz ? gzHasIndexListOffset(mz.gz) : hasIndexListOffset(in);
        if (gz_partial) index_state = "not_checked";
        else if (!has_index) index_state = "absent";
        else if (mz.fast) index_state = indexStateName(true, mz.fast->indexRebuilt());
        else index_state = mz.ondisc_ok ? "ok" : "stale";
        src.fastmz = mz.fast.get();
        if (mz.ondisc_ok) src.ondisc_meta = mz.ondisc_meta.get();
        else if (!mz.fast) src.exp = &mz.exp;
        src.n_total = mz.n;
      }
      acq = Acq::probeRun(in, src, opt.probe_spectra);
      if (!acq.ok)
      {
        out.status = Status::CORRUPT;
        out.error = acq.error;
        return out;
      }
    }
    catch (const Exception::FileNotReadable& e)
    {
      out.status = Status::NOT_READABLE;
      out.error = e.what();
      return out;
    }
    catch (const Exception::FileEmpty& e)
    {
      out.status = Status::EMPTY;
      out.error = e.what();
      return out;
    }
    catch (const Exception::BaseException& e)
    {
      out.status = Status::CORRUPT;
      out.error = e.what();
      return out;
    }
    catch (const std::exception& e)
    {
      out.status = Status::CORRUPT;
      out.error = e.what();
      return out;
    }

    // ---- the records
    std::string& j = out.jsonl;
    {
      JsonObject probe("probe");
      probe.integer("format", FORMAT).str("version", opt.version).str("input", in).str("file_format", kindName(kind));
      // 1.24: a gzip-compressed mzML or MGF, which the run streams through zlib.
      if (gzip) probe.str("compression", "gzip");
      j += probe.line();
    }

    // Ion mobility of the probed MS2, by unit; the commonest names it.
    std::size_t im_vssc = 0, im_drift = 0, im_faims = 0;
    std::size_t centroid = 0, profile = 0, untyped = 0;
    IS::ActivationCounts act;
    for (const MSSpectrum& s : heads)
    {
      DriftTimeUnit unit = DriftTimeUnit::NONE;
      if (s.containsIMData()) unit = s.getIMData().second;
      else if (s.getDriftTime() != IMTypes::DRIFTTIME_NOT_SET) unit = s.getDriftTimeUnit();
      if (unit == DriftTimeUnit::VSSC) ++im_vssc;
      else if (unit == DriftTimeUnit::MILLISECOND) ++im_drift;
      else if (unit == DriftTimeUnit::FAIMS_COMPENSATION_VOLTAGE) ++im_faims;
      // MGF declares no type, and FASTag tags it as read: centroid.
      const SpectrumSettings::SpectrumType t =
          kind == Kind::MGF ? SpectrumSettings::SpectrumType::CENTROID : s.SpectrumSettings::getType();
      if (t == SpectrumSettings::SpectrumType::CENTROID) ++centroid;
      else if (t == SpectrumSettings::SpectrumType::PROFILE) ++profile;
      else ++untyped;
      act.add(IS::activationClass(s));
    }
    const char* ion_mobility = nullptr;
    if (im_vssc + im_drift + im_faims > 0)
      ion_mobility = im_vssc >= im_drift && im_vssc >= im_faims ? "1/K0" : im_drift >= im_faims ? "drift" : "FAIMS";

    // 1.16.4: the analyser the probed MS2's Thermo filter strings name
    // (ITMS / FTMS, RunQC::analyzerFromFilter), as -tolerance_by_analyzer
    // classes a spectrum first: a hybrid's instrument configurations often
    // do not say where its MS2 were read, its filter strings do.
    std::size_t filter_itms = 0, filter_ftms = 0;
    for (const MSSpectrum& s : heads)
    {
      if (!s.metaValueExists("filter string")) continue;
      const RunQC::Analyzer a = RunQC::analyzerFromFilter(std::string(s.getMetaValue("filter string").toString()));
      if (a == RunQC::Analyzer::ITMS) ++filter_itms;
      else if (a == RunQC::Analyzer::FTMS) ++filter_ftms;
    }

    JsonObject inst("instrument");
    inst.strOrNull("name", inst_name).strOrNull("model", inst_model).strOrNull("ms2_analyzer", analyzer);
    inst.strOrNull("ms2_analyzer_from", analyzer_from);
    if (ion_mobility) inst.str("ion_mobility", ion_mobility);
    else inst.null("ion_mobility");
    inst.count("ms2_filter_itms", filter_itms).count("ms2_filter_ftms", filter_ftms);
    j += inst.line();

    namespace FC = FASTag::Centroid;
    const FC::Input input = kind == Kind::MZPEAK ? FC::Input::MZPEAK : kind == Kind::MGF ? FC::Input::MGF : FC::Input::MZML;
    const FC::Policy policy = FC::policyFor(opt.pick_mode, input);
    const char* verdict = heads.empty()           ? "none"
                          : profile == 0 && untyped == 0 ? "centroid"
                          : centroid == 0 && untyped == 0 ? "profile"
                          : profile == 0 && centroid == 0 ? "unknown"
                                                          : "mixed";
    const char* mode_name = opt.pick_mode == FC::Mode::OFF ? "off" : "legacy";
    JsonObject spectra("spectra");
    // A gzip probe that stopped early (1.24) has not counted the whole file.
    if (gz_partial) spectra.null("ms1").null("ms2");
    else spectra.count("ms1", ms1).count("ms2", ms2);
    spectra.count("ms2_probed", heads.size())
             .count("ms2_centroid", centroid)
             .count("ms2_profile", profile)
             .count("ms2_type_unknown", untyped)
             .str("verdict", verdict)
             .str("pick_profile", mode_name)
             .boolean("will_pick", policy.pick && profile > 0)
             .boolean("may_pick_unknown", false);  // -pick_unknown_type, removed in 1.14
    // ... and says how many it read instead.
    if (gz_partial) spectra.boolean("whole_file", false).count("spectra_read", gz_read);
    j += spectra.line();

    j += JsonObject("activation")
             .count("of", act.total())
             .count("collisional", act.of(IS::Activation::COLLISIONAL))
             .count("electron", act.of(IS::Activation::ELECTRON))
             .count("hybrid", act.of(IS::Activation::HYBRID))
             .count("unknown", act.of(IS::Activation::UNKNOWN))
             .line();

    j += JsonObject("index").str("state", index_state).line();

    const Acq::AcqCall& c = acq.call;
    const bool refuse = c.mode == Acq::Mode::DIA && opt.acquisition_check == "refuse";
    JsonObject a("acquisition");
    a.str("mode", Acq::modeName(c)).str("why", c.why).boolean("warn", c.warn).boolean("refuse", refuse);
    a.str("check", opt.acquisition_check).count("ms2_probed", c.n_ms2).count("windows", c.n_win);
    a.num("median_width", c.median_width);
    j += a.line();

    if (!opt.fasta.empty()) j += fastaRecord(opt.fasta, opt.decoy_affixes);
    j += JsonObject("end").line();
    return out;
  }

  // ---- -dump_spectrum ------------------------------------------------------

  std::string spectrumRecord(const MSSpectrum& spec, std::size_t index, bool picked, const Param& p,
                             const Param* p_cz)
  {
    const bool has_prec = !spec.getPrecursors().empty();
    const double prec_mz = has_prec ? spec.getPrecursors().front().getMZ() : 0.0;
    const int given = has_prec ? std::max(0, spec.getPrecursors().front().getCharge()) : 0;
    // What tag_one tags: an MS2 with peaks and a precursor.
    const bool tagged = spec.getMSLevel() == 2 && !spec.empty() && has_prec;
    const MSSpectrum peaks = !tagged ? MSSpectrum()
                             : p_cz ? preparedPeaksHybrid(spec, prec_mz, given, p, *p_cz)
                                    : preparedPeaks(spec, prec_mz, given, p);
    JsonObject o("spectrum");
    o.integer("format", FORMAT).str("native_id", spec.getNativeID()).count("index", index);
    o.integer("ms_level", static_cast<long long>(spec.getMSLevel())).num("rt", spec.getRT());
    if (has_prec) o.num("precursor", prec_mz);
    else o.null("precursor");
    o.integer("charge", given > 0 ? given : 2).integer("charge_given", given);
    o.num("tolerance", p.frag_tol).str("tolerance_unit", p.tol_ppm ? "ppm" : "Da");
    o.boolean("picked", picked).boolean("deisotoped", p.deisotope).boolean("tagged", tagged);
    o.count("n_read", spec.size()).count("n", peaks.size());
    std::string mz = "[", in = "[";
    for (std::size_t i = 0; i < peaks.size(); ++i)
    {
      if (i) { mz += ','; in += ','; }
      appendJsonNumber(mz, peaks[i].getMZ());
      appendJsonNumber(in, peaks[i].getIntensity());
    }
    mz += ']';
    in += ']';
    o.raw("mz", mz).raw("int", in);
    return o.line();
  }

  DumpOutput dumpSpectrum(const std::string& in, const std::string& id, const DumpOptions& opt)
  {
    namespace FC = FASTag::Centroid;
    DumpOutput out;
    Kind kind = Kind::MZML;
    bool gzip = false;
    if ((out.status = kindOf(in, kind, out.error, gzip)) != Status::OK) return out;
    MSSpectrum spec;
    std::size_t index = 0;
    int pick_result = 0;
    // -tolerance_by_analyzer: the analyser map the run classes this spectrum
    // with (analyzerMap, built from the same reader the run uses).
    const bool by_analyzer = opt.itms_tol > 0;
    RunQC::InstrumentMap imap;
    try
    {
      if (kind == Kind::MZPEAK)
      {
        ExperimentalSettings settings;
        out.found = readMzPeakSpectrumById(in, opt.mzpeak_threads, id,
                                           FC::policyFor(opt.pick_mode, FC::Input::MZPEAK),
                                           spec, index, pick_result, &settings);
        if (out.found && by_analyzer) imap = analyzerMap("", &settings.getInstrument());
      }
      else
      {
        std::function<MSSpectrum(std::size_t)> read, meta;
        std::size_t n = 0;
        std::unique_ptr<FASTag::MgfReader> mgf;
        MzmlReaders mz;
        if (kind == Kind::MGF)
        {
          try
          {
            mgf = openMgf(in, gzip ? Gzip::Index::build(in) : nullptr);
          }
          catch (const Exception::FileEmpty&)
          {
            out.status = Status::EMPTY;
            out.error = "'" + in + "' contains no BEGIN IONS block; is it an MGF file?";
            return out;
          }
          n = mgf->getNrSpectra();
          read = [&](std::size_t i) -> MSSpectrum { return mgf->getSpectrum(i); };
          meta = read;
        }
        else
        {
          mz.open(in, gzip ? Gzip::Index::build(in) : nullptr);
          n = mz.n;
          std::shared_ptr<PeakMap> od_meta = mz.ondisc_ok ? mz.ondisc_meta : nullptr;
          // The scan's instrumentConfigurationRef too, as the run reads it
          // under -tolerance_by_analyzer (#182).
          read = [&](std::size_t i) -> MSSpectrum {
            if (mz.fast)
              return mz.fast->getSpectrum(i, by_analyzer ? FASTag::IndexedMzMLReader::ALL_FIELDS |
                                                               FASTag::IndexedMzMLReader::STEP0_SCAN_EXTRAS
                                                         : FASTag::IndexedMzMLReader::ALL_FIELDS);
            if (mz.ondisc_ok) return mz.ondisc->getSpectrum(i);
            return mz.exp[i];
          };
          meta = [&, od_meta](std::size_t i) -> MSSpectrum {
            if (mz.fast) return mz.fast->getSpectrumMetadata(i);
            if (od_meta) return i < od_meta->size() ? (*od_meta)[i] : MSSpectrum();
            return mz.exp[i];
          };
        }
        // MGF native IDs are "index=<i>" (MgfReader.h): try that one first.
        std::size_t hint = n;
        if (kind == Kind::MGF && id.rfind("index=", 0) == 0)
        {
          std::size_t v = 0;
          const char* b = id.data() + 6;
          const auto r = std::from_chars(b, id.data() + id.size(), v);
          if (r.ec == std::errc() && r.ptr == id.data() + id.size() && v < n) hint = v;
        }
        if (hint < n && meta(hint).getNativeID() == id) { index = hint; out.found = true; }
        for (std::size_t i = 0; !out.found && i < n; ++i)
          if (meta(i).getNativeID() == id) { index = i; out.found = true; }
        if (out.found)
        {
          spec = read(index);
          PeakPickerHiRes picker;
          pick_result = FC::apply(spec, picker,
                                  FC::policyFor(opt.pick_mode, kind == Kind::MGF ? FC::Input::MGF : FC::Input::MZML));
          // As the run: an mzML's head, and the run instrument of a fully
          // loaded mzML only (the indexed and on-disc readers give none).
          if (by_analyzer && kind == Kind::MZML)
            imap = analyzerMap(in, !mz.fast && !mz.ondisc_ok ? &mz.exp.getInstrument() : nullptr);
        }
      }
    }
    catch (const Exception::FileNotReadable& e)
    {
      out.status = Status::NOT_READABLE;
      out.error = e.what();
      return out;
    }
    catch (const Exception::BaseException& e)
    {
      out.status = Status::CORRUPT;
      out.error = e.what();
      return out;
    }
    catch (const std::exception& e)
    {
      out.status = Status::CORRUPT;
      out.error = e.what();
      return out;
    }
    if (!out.found) return out;
    // #15 phase B: the series the tagging loop reads this spectrum as. The
    // run writes the ion_series column under cz, and under auto when it
    // reads the activation (mzML) and some MS2 is electron activated -- this
    // one, whenever auto reads it as c/z -- so for the dumped spectrum the
    // column rule reduces to its own activation.
    namespace IS = FASTag::IonSeries;
    Param p = opt.param;
    const IS::Activation act = IS::activationClass(spec);
    const bool reads_act = IS::autoReadsActivation(kind == Kind::MZPEAK, kind == Kind::MGF);
    // Under -ion_series_hybrid both a hybrid spectrum writes the column too
    // and is tagged twice; it is dumped as the union of both preparations.
    const bool run_column =
        opt.ion_mode == IS::Mode::CZ
        || (opt.ion_mode == IS::Mode::AUTO && reads_act
            && (act == IS::Activation::ELECTRON || (opt.hybrid_both && act == IS::Activation::HYBRID)));
    const IS::Series sr = IS::seriesInRun(opt.ion_mode, act, run_column);
    if (spec.getMSLevel() == 2 && sr != IS::Series::BY) p.ion_pair = IS::ionPair(sr);
    const bool two_pass = spec.getMSLevel() == 2 && IS::hybridTwoPass(opt.ion_mode, act, run_column, opt.hybrid_both);
    // -tolerance_by_analyzer: an ion-trap MS2 at -fragment_tolerance_itms, as
    // the run classes it (RunQC::isIonTrap: the filter string, then the
    // scan's or the run's instrument configuration, then the run instrument).
    if (by_analyzer && spec.getMSLevel() == 2)
    {
      if (RunQC::isIonTrap(spec, imap))
      {
        p.frag_tol = opt.itms_tol;
        p.tol_ppm = false;
      }
    }
    Param p_cz = p;
    p_cz.ion_pair = IS::ionPair(IS::Series::CZ);
    out.jsonl = spectrumRecord(spec, index, pick_result > 0, p, two_pass ? &p_cz : nullptr);
    out.jsonl += JsonObject("end").line();
    return out;
  }
}
