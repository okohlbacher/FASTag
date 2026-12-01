// The run QC as mzQC 1.0.0; see MzQC.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "MzQC.h"

#include "Json.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <set>

namespace FASTag::MzQC
{
  namespace
  {
    /// A PSI-MS term as the CV states it: pymzqc compares name and definition.
    struct Term
    {
      const char* accession;
      const char* name;
      const char* definition;  ///< nullptr: none written (UO units, which pymzqc does not compare)
    };
    // PSI-MS CV 4.2.18 (data-version 4.2.18, 2026-11-19), verbatim.
    constexpr Term MS1_COUNT{"MS:4000059", "number of MS1 spectra", "The number of MS1 events in the run."};
    constexpr Term MS2_COUNT{"MS:4000060", "number of MS2 spectra", "The number of MS2 events in the run."};
    constexpr Term KNOWN_CHARGES{
        "MS:4000063", "MS2 known precursor charges fractions",
        "The fraction of MS/MS precursors of the corresponding charge. The fractions [0,1] are given in the "
        "'Fraction' column, corresponding charges in the 'Charge state' column. The highest charge state is to be "
        "interpreted as that charge state or higher."};
    constexpr Term UNKNOWN_CHARGES{
        "MS:4000064", "MS2 unknown and likely precursor charges fractions",
        "The fractions of inferred charge state of MS/MS precursors. The fractions [0,1] are given in the "
        "'Fraction' column, corresponding charges in the 'Charge state' column. Charge 0 represents unknown "
        "charge states."};
    constexpr Term MEDIAN_CHARGE{"MS:4000175", "median MS2 precursor charge in all spectra",
                                 "Median MS2 precursor charge in all spectra"};
    constexpr Term MEAN_CHARGE{"MS:4000173", "mean MS2 precursor charge in all spectra",
                               "Mean MS2 precursor charge in all spectra"};
    constexpr Term RATIO_3_2{"MS:4000169", "ratio of 3+ over 2+ of all MS2 known precursor charges",
                             "The ratio of 3+ over 2+ MS2 precursor charge count of all spectra."};
    constexpr Term CHARGE_STATE{"MS:1000041", "charge state", nullptr};  // a column key only
    constexpr Term COUNT_UNIT{"UO:0000189", "count unit", nullptr};
    constexpr Term FRACTION_UNIT{"UO:0000191", "fraction", nullptr};
    constexpr Term INSTRUMENT_MODEL{"MS:1000031", "instrument model",
                                    "Instrument model name not including the vendor's name."};
    constexpr Term SERIAL_NUMBER{"MS:1000529", "instrument serial number", "Serial Number of the instrument."};
    constexpr Term CENTROID{"MS:1000127", "centroid spectrum",
                            "A spectrum representation in which each peak is recorded as a single discrete data "
                            "point at a distinct coordinate value (e.g. m/z; wavelength; drift time) with a "
                            "corresponding intensity."};
    constexpr Term PROFILE{"MS:1000128", "profile spectrum",
                           "A spectrum representation in which ion signal for each peak is recorded as a "
                           "distribution of intensity values across the coordinate range (e.g. m/z; wavelength; "
                           "drift time)."};
    constexpr Term QC_SOFTWARE{"MS:1003399", "quality control software",
                               "Software that creates or manipulates QC-related data."};
    constexpr Term MZML{"MS:1000584", "mzML format", "Proteomics Standards Initiative mzML file format."};
    constexpr Term MGF{"MS:1001062", "Mascot MGF format", "Mascot MGF file format."};
    // "Initiatve" as the CV spells it: pymzqc compares the text.
    constexpr Term MZPEAK{"MS:1003610", "mzPeak format", "Proteomics Standards Initiatve mzPeak file format."};
    constexpr Term THERMO_RAW{"MS:1000563", "Thermo RAW format", "Thermo Scientific RAW file format."};
    constexpr Term BRUKER_TDF{"MS:1002817", "Bruker TDF format", "Bruker TDF raw file format."};

    const Term& formatTerm(Format f)
    {
      switch (f)
      {
        case Format::MGF: return MGF;
        case Format::MZPEAK: return MZPEAK;
        case Format::THERMO_RAW: return THERMO_RAW;
        case Format::BRUKER_TDF: return BRUKER_TDF;
        case Format::MZML: break;
      }
      return MZML;
    }

    std::string lower(std::string_view s)
    {
      std::string o(s);
      for (char& c : o) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return o;
    }

    bool endsWithNoCase(std::string_view s, std::string_view suffix)
    {
      return s.size() >= suffix.size() && lower(s.substr(s.size() - suffix.size())) == suffix;
    }

    /// Percent-encodes everything but the unreserved characters and '/'.
    std::string encodePath(std::string_view p)
    {
      static const char* const HEX = "0123456789ABCDEF";
      std::string o;
      o.reserve(p.size());
      for (const char ch : p)
      {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) && c < 0x80) o += ch;
        else if (c == '-' || c == '.' || c == '_' || c == '~' || c == '/') o += ch;
        else
        {
          o += '%';
          o += HEX[c >> 4];
          o += HEX[c & 15];
        }
      }
      return o;
    }

    std::vector<std::string> components(std::string_view p)
    {
      std::vector<std::string> c;
      std::size_t i = 0;
      while (i <= p.size())
      {
        const std::size_t j = std::min(p.find('/', i), p.size());
        if (j > i) c.emplace_back(p.substr(i, j - i));
        i = j + 1;
      }
      return c;
    }

    /// The value of qc row @p key; nullptr when the rows have none.
    const std::string* qcValue(const std::vector<Digest::Row>& rows, std::string_view key)
    {
      for (const Digest::Row& r : rows)
        if (r.section == "qc" && r.key == key) return &r.value;
      return nullptr;
    }

    bool parseCount(const std::string* v, std::uint64_t& out)
    {
      if (!v || v->empty()) return false;
      const char* e = v->data() + v->size();
      const auto [p, ec] = std::from_chars(v->data(), e, out);
      return ec == std::errc() && p == e;
    }

    /// @p s with every byte that is not part of a valid UTF-8 sequence replaced by U+FFFD
    /// (a file name on POSIX may be any bytes; JSON text must be UTF-8).
    std::string validUtf8(std::string_view s)
    {
      std::string o;
      o.reserve(s.size());
      for (std::size_t i = 0; i < s.size();)
      {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        bool ok = n > 0 && i + n <= s.size();
        for (std::size_t k = 1; ok && k < n; ++k) ok = (static_cast<unsigned char>(s[i + k]) >> 6) == 0x2;
        if (ok && n > 1)
        {
          // No overlong forms, no surrogates, nothing above U+10FFFF.
          std::uint32_t cp = c & (0xFF >> (n + 1));
          for (std::size_t k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
          static constexpr std::uint32_t MIN[] = {0, 0, 0x80, 0x800, 0x10000};
          ok = cp >= MIN[n] && cp <= 0x10FFFF && (cp < 0xD800 || cp > 0xDFFF);
        }
        if (ok)
        {
          o.append(s.substr(i, n));
          i += n;
        }
        else
        {
          o += "\xEF\xBF\xBD";
          ++i;
        }
      }
      return o;
    }

    /// The JSON text, two spaces per level.
    class Writer
    {
    public:
      std::string out;
      void open(char c)
      {
        out += c;
        first_.push_back(true);
      }
      void close(char c)
      {
        const bool empty = first_.back();
        first_.pop_back();
        if (!empty) newline_();
        out += c;
      }
      /// A key in the current object (or an array element when @p key is null).
      void key(const char* k)
      {
        if (!first_.back()) out += ',';
        first_.back() = false;
        newline_();
        if (k)
        {
          out += Json::jsonString(k);
          out += ": ";
        }
      }
      void str(const char* k, std::string_view v)
      {
        key(k);
        out += Json::jsonString(validUtf8(v));
      }
      void raw(const char* k, std::string_view v)
      {
        key(k);
        out += v;
      }
      void number(const char* k, double v)
      {
        key(k);
        Json::appendJsonNumber(out, v);
      }
      void integer(const char* k, std::uint64_t v)
      {
        key(k);
        out += std::to_string(v);
      }
      /// The fields of @p t (accession, name, description) in the open object.
      void term(const Term& t)
      {
        str("accession", t.accession);
        str("name", t.name);
        if (t.definition) str("description", t.definition);
      }
      /// A unit object under "unit".
      void unit(const Term& t)
      {
        key("unit");
        open('{');
        term(t);
        close('}');
      }

    private:
      std::vector<bool> first_;
      void newline_()
      {
        out += '\n';
        out.append(2 * first_.size(), ' ');
      }
    };

    /// A cvParameter element (in an array) with an optional string value.
    void cvParam(Writer& w, const Term& t, const std::string* value = nullptr)
    {
      w.key(nullptr);
      w.open('{');
      w.term(t);
      if (value) w.str("value", *value);
      w.close('}');
    }

    /// The metric object header: accession, name, description.
    void metricOpen(Writer& w, const Term& t)
    {
      w.key(nullptr);
      w.open('{');
      w.term(t);
    }
  }

  bool isMzQCPath(std::string_view path) { return endsWithNoCase(path, ".mzqc"); }

  std::string fileUri(std::string_view path, bool windows)
  {
    std::string p(path);
    if (windows)
    {
      std::replace(p.begin(), p.end(), '\\', '/');
      // The Win32 long-path and device prefixes name the same file: \\?\C:\x, \\?\UNC\server\share\x.
      for (const char* pre : {"//?/", "//./"})
        if (p.compare(0, 4, pre) == 0)
        {
          p = endsWithNoCase(p.substr(0, 8), "/unc/") && p.size() > 8 ? "//" + p.substr(8) : p.substr(4);
          break;
        }
    }
    if (windows && p.size() >= 2 && p[0] == '/' && p[1] == '/')
    {
      // UNC: //server/share/... -> file://server/share/...
      const std::size_t slash = p.find('/', 2);
      const std::string host = p.substr(2, slash == std::string::npos ? std::string::npos : slash - 2);
      return "file://" + encodePath(host) + (slash == std::string::npos ? std::string("/") : encodePath(p.substr(slash)));
    }
    if (windows && p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':')
      return "file:///" + p.substr(0, 2) + encodePath(p.size() > 2 && p[2] == '/' ? p.substr(2) : "/" + p.substr(2));
    return (p.empty() || p[0] != '/' ? "file:///" : "file://") + encodePath(p);
  }

  std::string absolutePath(const std::string& path)
  {
    namespace fs = std::filesystem;
    std::string s = path;
#ifdef _WIN32
    while (s.size() > 1 && (s.back() == '/' || s.back() == '\\') && s[s.size() - 2] != ':') s.pop_back();
#else
    while (s.size() > 1 && s.back() == '/') s.pop_back();
#endif
    std::error_code ec;
    fs::path a = fs::absolute(fs::path(s), ec);
    if (ec) a = fs::path(s);
    const fs::path file = a.filename();
    if (file.empty() || file == "." || file == "..")
    {
      const fs::path w = fs::weakly_canonical(a, ec);
      return (ec ? a.lexically_normal() : w).generic_string();
    }
    // The folder as the file system resolves it (a symlink followed by .. is
    // not collapsed lexically); the file keeps the name it was given.
    fs::path dir = fs::weakly_canonical(a.parent_path(), ec);
    if (ec || dir.empty()) dir = a.parent_path().lexically_normal();
    return (dir / file).generic_string();
  }

  std::string fileUriOf(const std::string& path)
  {
#ifdef _WIN32
    constexpr bool windows = true;
#else
    constexpr bool windows = false;
#endif
    return fileUri(absolutePath(path), windows);
  }

  std::vector<std::string> inputNames(const std::vector<std::string>& paths)
  {
    std::vector<std::vector<std::string>> comps;
    comps.reserve(paths.size());
    for (const std::string& p : paths) comps.push_back(components(p));
    std::vector<std::size_t> depth(paths.size(), 1);
    const auto nameOf = [&](std::size_t i) {
      const auto& c = comps[i];
      const std::size_t k = std::min(depth[i], c.size());
      std::string n;
      for (std::size_t j = c.size() - k; j < c.size(); ++j) n += (n.empty() ? "" : "/") + c[j];
      return n;
    };
    for (bool changed = true; changed;)
    {
      changed = false;
      std::map<std::string, std::vector<std::size_t>> by_name;
      for (std::size_t i = 0; i < paths.size(); ++i) by_name[nameOf(i)].push_back(i);
      for (const auto& [n, idx] : by_name)
      {
        std::set<std::vector<std::string>> distinct;
        for (const std::size_t i : idx) distinct.insert(comps[i]);
        if (distinct.size() < 2) continue;  // one input, or the same path twice
        for (const std::size_t i : idx)
          if (depth[i] < comps[i].size())
          {
            ++depth[i];
            changed = true;
          }
      }
    }
    std::vector<std::string> names;
    for (std::size_t i = 0; i < paths.size(); ++i) names.push_back(nameOf(i));
    return names;
  }

  std::string labelOf(const std::string& name)
  {
    for (const char* ext : {".d.zip", ".mzml", ".mgf", ".mzpeak", ".raw", ".d"})
      if (endsWithNoCase(name, ext) && name.size() > std::string_view(ext).size())
        return name.substr(0, name.size() - std::string_view(ext).size());
    return name;
  }

  Representation representationOf(const std::vector<RunQC::ScanFacts>& facts)
  {
    std::uint8_t seen = 0;
    for (const RunQC::ScanFacts& f : facts)
    {
      if (!f.valid) continue;
      if (f.type == 0 || (seen != 0 && f.type != seen)) return Representation::UNKNOWN;
      seen = f.type;
    }
    return seen == 1 ? Representation::CENTROID : seen == 2 ? Representation::PROFILE : Representation::UNKNOWN;
  }

  Charges chargesOf(const std::map<int, std::uint64_t>& counts, std::uint64_t ms2)
  {
    Charges c;
    c.ms2 = ms2;
    c.counts = counts;
    if (ms2 == 0) return c;
    const auto count = [&](int z) {
      const auto it = counts.find(z);
      return it == counts.end() ? std::uint64_t{0} : it->second;
    };
    const double d = static_cast<double>(ms2);
    int top = 0;
    for (const auto& [z, n] : counts)
    {
      if (n == 0 || z == 0) continue;
      c.known += n;
      if (z < 0)
      {
        c.known_charge.push_back(z);
        c.known_fraction.push_back(static_cast<double>(n) / d);
      }
      else top = std::max(top, std::min(z, CHARGE_TOP));
    }
    for (int z = 1; z <= top; ++z)
    {
      std::uint64_t n = count(z);
      if (z == CHARGE_TOP)  // that charge or higher
        for (const auto& [z2, n2] : counts)
          if (z2 > CHARGE_TOP) n += n2;
      c.known_charge.push_back(z);
      c.known_fraction.push_back(static_cast<double>(n) / d);
    }
    c.unknown_fraction = static_cast<double>(count(0)) / d;
    if (c.known > 0)
    {
      // Median of the known charges: the middle one, or the mean of the two middle ones.
      const std::uint64_t lo = (c.known - 1) / 2, hi = c.known / 2;
      std::uint64_t seen = 0;
      double zlo = 0, zhi = 0, sum = 0;
      bool have_lo = false;
      for (const auto& [z, n] : counts)
      {
        if (z == 0 || n == 0) continue;
        sum += static_cast<double>(z) * static_cast<double>(n);
        if (!have_lo && lo < seen + n)
        {
          zlo = z;
          have_lo = true;
        }
        if (hi < seen + n && hi >= seen) zhi = z;
        seen += n;
      }
      c.median = (zlo + zhi) / 2;
      c.mean = sum / static_cast<double>(c.known);
    }
    if (count(2) > 0)
    {
      c.has_ratio = true;
      c.ratio_3_2 = static_cast<double>(count(3)) / static_cast<double>(count(2));
    }
    return c;
  }

  std::string creationDate()
  {
    std::time_t t = std::time(nullptr);
    if (const char* sde = std::getenv("SOURCE_DATE_EPOCH"); sde && *sde)
    {
      long long v = 0;
      const char* e = sde + std::char_traits<char>::length(sde);
      // Up to 9999-12-31T23:59:59Z, the last date RFC 3339 can spell.
      if (const auto [p, ec] = std::from_chars(sde, e, v); ec == std::errc() && p == e && v >= 0 && v <= 253402300799LL)
        t = static_cast<std::time_t>(v);
    }
    std::tm tm{};
#ifdef _WIN32
    const bool ok = gmtime_s(&tm, &t) == 0;
#else
    const bool ok = gmtime_r(&t, &tm) != nullptr;
#endif
    if (!ok) return "1970-01-01T00:00:00Z";
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
  }

  std::string document(const std::vector<Run>& runs, const std::string& version, const std::string& creation_date,
                       std::string& error)
  {
    error.clear();
    std::vector<std::string> generic;
    if (runs.empty())
    {
      error = "no run to write";
      return {};
    }
    for (const Run& r : runs) generic.push_back(absolutePath(r.path));
    // Names and labels as written (valid UTF-8), unique among the runs (pymzqc
    // checks both): two inputs whose names differ only in bytes that are not
    // UTF-8 must not collapse into one. A taken value gets " (k)", the lowest
    // k not taken by any value, given or made.
    const auto uniquify = [](std::vector<std::string> v, const std::vector<std::string>& owner) {
      std::set<std::string> taken(v.begin(), v.end());
      std::map<std::string, std::string> first;  // value -> the owner that keeps it
      for (std::size_t i = 0; i < v.size(); ++i)
      {
        const auto [it, fresh] = first.emplace(v[i], owner[i]);
        if (fresh || it->second == owner[i]) continue;
        for (std::size_t k = 2;; ++k)
          if (std::string c = v[i] + " (" + std::to_string(k) + ")"; !taken.count(c))
          {
            v[i] = c;
            taken.insert(c);
            first.emplace(c, owner[i]);
            break;
          }
      }
      return v;
    };
    std::vector<std::string> names = inputNames(generic);
    for (std::string& n : names) n = validUtf8(n);
    names = uniquify(names, generic);  // one name per location; the same path twice keeps its name
    // Labels: the name without its extension, the name when stems clash.
    std::vector<std::string> labels, run_id;
    {
      std::map<std::string, std::size_t> stems;
      for (const std::string& n : names) ++stems[labelOf(n)];
      for (std::size_t i = 0; i < names.size(); ++i)
      {
        labels.push_back(stems[labelOf(names[i])] > 1 ? names[i] : labelOf(names[i]));
        run_id.push_back(std::to_string(i));  // every run its own label
      }
      labels = uniquify(labels, run_id);
    }

    Writer w;
    w.open('{');
    w.key("mzQC");
    w.open('{');
    w.str("version", MZQC_VERSION);
    w.str("creationDate", creation_date);
    std::string desc = "Run QC by FASTag " + version + " (qc_version " + std::to_string(RunQC::QC_VERSION) +
                       "): the metrics with a PSI-MS term. Tag yield, MS2 redundancy, the counts per analyser "
                       "class, the resolution and the isobaric kit call are in the TSV report (-qc_out <name>.tsv).";
    w.key("runQualities");
    w.open('[');
    for (std::size_t i = 0; i < runs.size(); ++i)
    {
      const Run& run = runs[i];
      const auto& rows = run.rows;
      const std::string* sub = qcValue(rows, "subsampled");
      const bool subsampled = sub && *sub == "1";
      std::uint64_t ms1 = 0, ms2 = 0;
      const bool have_ms1 = parseCount(qcValue(rows, "count_ms1"), ms1);
      const bool have_ms2 = parseCount(qcValue(rows, "count_ms2"), ms2);
      std::map<int, std::uint64_t> counts;
      static constexpr std::string_view PREFIX = "precursor_charge_";
      for (const Digest::Row& r : rows)
      {
        if (r.section != "qc" || r.key.size() <= PREFIX.size() || r.key.compare(0, PREFIX.size(), PREFIX) != 0) continue;
        const std::string zs = r.key.substr(PREFIX.size());
        int z = 0;
        const auto [p, ec] = std::from_chars(zs.data(), zs.data() + zs.size(), z);
        std::uint64_t n = 0;
        if (ec != std::errc() || p != zs.data() + zs.size() || !parseCount(&r.value, n)) continue;  // _share rows
        counts[z] = n;
      }
      const Charges ch = chargesOf(counts, have_ms2 ? ms2 : 0);
      const bool counts_out = !subsampled && have_ms1 && have_ms2;
      const bool charges_out = have_ms2 && ms2 > 0;
      if (!counts_out && !charges_out)
      {
        error = "the run QC of " + names[i] + " has no metric with a PSI-MS term (" +
                (subsampled ? "subsampled, so no spectrum counts, and no MS2 read" : "no spectrum counts") + ")";
        return {};
      }
      const std::string& label = labels[i];
      if (subsampled)
      {
        const std::string* read = qcValue(rows, "spectra_read");
        const std::string* total = qcValue(rows, "spectra_input");
        desc += " " + label + " was subsampled (" + (read ? *read : "?") + " of " + (total ? *total : "?") +
                " spectra read): its spectrum counts are left out and its charge metrics cover the spectra read.";
      }

      w.key(nullptr);
      w.open('{');
      // ---- metadata ----
      w.key("metadata");
      w.open('{');
      w.str("label", label);
      w.key("inputFiles");
      w.open('[');
      w.key(nullptr);
      w.open('{');
      w.str("name", names[i]);
      w.str("location", run.location.empty() ? fileUriOf(run.path) : run.location);
      w.key("fileFormat");
      w.open('{');
      w.term(formatTerm(run.format));
      w.close('}');
      const auto stated = [&](const char* key) -> const std::string* {
        const std::string* v = qcValue(rows, key);
        return v && !v->empty() && *v != "n/a" ? v : nullptr;
      };
      const std::string* model = stated("instrument_model");
      const std::string* serial = stated("instrument_serial_number");
      const Representation rep = run.format == Format::MZML ? run.representation : Representation::UNKNOWN;
      if (model || serial || rep != Representation::UNKNOWN)
      {
        w.key("fileProperties");
        w.open('[');
        if (model) cvParam(w, INSTRUMENT_MODEL, model);
        if (serial) cvParam(w, SERIAL_NUMBER, serial);
        if (rep == Representation::CENTROID) cvParam(w, CENTROID);
        if (rep == Representation::PROFILE) cvParam(w, PROFILE);
        w.close(']');
      }
      w.close('}');
      w.close(']');
      w.key("analysisSoftware");
      w.open('[');
      w.key(nullptr);
      w.open('{');
      w.term(QC_SOFTWARE);
      w.str("value", "FASTag");
      w.str("version", version);
      w.str("uri", SOFTWARE_URI);
      w.close('}');
      w.close(']');
      w.close('}');
      // ---- qualityMetrics ----
      w.key("qualityMetrics");
      w.open('[');
      if (counts_out)
      {
        metricOpen(w, MS1_COUNT);
        w.integer("value", ms1);
        w.unit(COUNT_UNIT);
        w.close('}');
        metricOpen(w, MS2_COUNT);
        w.integer("value", ms2);
        w.unit(COUNT_UNIT);
        w.close('}');
      }
      if (charges_out)
      {
        const auto table = [&](const Term& t, const std::vector<int>& z, const std::vector<double>& f) {
          metricOpen(w, t);
          w.key("value");
          w.open('{');
          std::string zs = "[", fs = "[";
          for (std::size_t k = 0; k < z.size(); ++k)
          {
            zs += (k ? ", " : "") + std::to_string(z[k]);
            if (k) fs += ", ";
            Json::appendJsonNumber(fs, f[k]);
          }
          w.raw(CHARGE_STATE.accession, zs + "]");
          w.raw(FRACTION_UNIT.accession, fs + "]");
          w.close('}');
          w.close('}');
        };
        if (!ch.known_charge.empty()) table(KNOWN_CHARGES, ch.known_charge, ch.known_fraction);
        table(UNKNOWN_CHARGES, {0}, {ch.unknown_fraction});
        if (ch.known > 0)
        {
          metricOpen(w, MEDIAN_CHARGE);
          w.number("value", ch.median);
          w.close('}');
          metricOpen(w, MEAN_CHARGE);
          w.number("value", ch.mean);
          w.close('}');
        }
        if (ch.has_ratio)
        {
          metricOpen(w, RATIO_3_2);
          w.number("value", ch.ratio_3_2);
          w.close('}');
        }
      }
      w.close(']');
      w.close('}');
    }
    w.close(']');
    w.str("description", desc);
    w.key("controlledVocabularies");
    w.open('[');
    w.key(nullptr);
    w.open('{');
    w.str("name", "Proteomics Standards Initiative Mass Spectrometry Ontology");
    w.str("uri", PSI_MS_URI);
    w.str("version", PSI_MS_VERSION);
    w.close('}');
    w.close(']');
    w.close('}');
    w.close('}');
    w.out += '\n';
    return w.out;
  }
}
