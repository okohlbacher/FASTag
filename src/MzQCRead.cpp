// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
//
// --------------------------------------------------------------------------
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
// --------------------------------------------------------------------------

// -qc_read and -qc_merge: see MzQCRead.h.

#include "MzQCRead.h"

#include "MzQC.h"
#include "NumFormat.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#if FASTAG_HAS_MZQC_READER
#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/MzQCFile.h>
#endif

namespace FASTag::MzQCRead
{
  bool available() { return FASTAG_HAS_MZQC_READER != 0; }

  const char* unavailableReason()
  {
    return "this FASTag was built against an OpenMS without the mzQC reader (MzQCFile::load, "
           "OpenMS/OpenMS#11039)";
  }

  std::vector<double> fiveNumbers(std::vector<double> v)
  {
    if (v.empty()) return {};
    std::sort(v.begin(), v.end());
    const auto q = [&](double p) {
      const double h = p * static_cast<double>(v.size() - 1);
      const std::size_t lo = static_cast<std::size_t>(std::floor(h));
      const std::size_t hi = std::min(lo + 1, v.size() - 1);
      return std::lerp(v[lo], v[hi], h - static_cast<double>(lo));  // no overflow for finite ends
    };
    return {v.front(), q(0.25), q(0.5), q(0.75), v.back()};
  }

#if FASTAG_HAS_MZQC_READER
  using OpenMS::DataValue;
  using Doc = OpenMS::MzQC;

  namespace
  {
    // PSI-MS 4.2.18 (as src/MzQC.cpp writes it).
    constexpr const char* QC_SOFTWARE = "MS:1003399";
    constexpr const char* QC_SOFTWARE_NAME = "quality control software";
    constexpr const char* QC_SOFTWARE_DEF = "Software that creates or manipulates QC-related data.";

    std::string shortest(double v)
    {
      std::string s;
      appendShortest(s, v);
      return s;
    }

    bool isNumber(const DataValue& v)
    {
      return (v.valueType() == DataValue::INT_VALUE || v.valueType() == DataValue::DOUBLE_VALUE) &&
             std::isfinite(static_cast<double>(v));
    }

    /// @p x as a whole number when it is one up to the rounding of a product or sum of a few doubles (16 ulp of
    /// the result; |x| < 2^53), else nullopt. FASTag's fraction n / d times d gives back n within 2 ulp; a value
    /// that is not whole (1.00000007) is not one.
    std::optional<long long> wholeOf(double x)
    {
      if (!std::isfinite(x) || std::fabs(x) > 9007199254740992.0) return std::nullopt;
      const double r = std::round(x);
      if (std::fabs(x - r) > 16 * std::numeric_limits<double>::epsilon() * std::max(1.0, std::fabs(r))) return std::nullopt;
      return static_cast<long long>(r);
    }

    /// @p x as a count (a whole number >= 0), else -1.
    long long countOf(double x)
    {
      const auto w = wholeOf(x);
      return w && *w >= 0 ? *w : -1;
    }

    /// A single number as the TSV writes it: an integer as one, a double in shortest round-trip form.
    std::string text(const DataValue& v)
    {
      if (v.valueType() == DataValue::INT_VALUE) return std::to_string(static_cast<long long>(v));
      if (v.valueType() == DataValue::DOUBLE_VALUE) return shortest(static_cast<double>(v));
      return v.toString();
    }

    std::vector<double> numbers(const DataValue& v)
    {
      std::vector<double> out;
      if (v.valueType() == DataValue::INT_LIST)
        for (const int x : v.toIntList()) out.push_back(x);
      else if (v.valueType() == DataValue::DOUBLE_LIST)
        out = v.toDoubleList();
      return out;
    }

    /// The single-number metric @p acc of @p q, or null.
    const Doc::QualityMetric* single(const Doc::Quality& q, const char* acc)
    {
      for (const auto& m : q.quality_metrics)
        if (m.accession == acc && m.value_type == Doc::ValueType::SINGLE_VALUE && isNumber(m.value)) return &m;
      return nullptr;
    }

    const Doc::QualityMetric* metric(const Doc::Quality& q, const char* acc, Doc::ValueType t)
    {
      for (const auto& m : q.quality_metrics)
        if (m.accession == acc && m.value_type == t) return &m;
      return nullptr;
    }

    /// The column @p key of a table metric as numbers (empty if missing or not numeric).
    std::vector<double> column(const Doc::QualityMetric& m, const char* key)
    {
      for (const auto& [k, v] : m.table)
        if (k == key) return numbers(v);
      return {};
    }

    double median(std::vector<double> v)  // as RunQC's: the middle value, or the mean of the two middle ones
    {
      std::sort(v.begin(), v.end());
      const std::size_t m = v.size() / 2;
      return v.size() % 2 ? v[m] : (v[m - 1] + v[m]) / 2.0;
    }

    /// A share as the TSV writes it (RunQC share(): four decimals).
    std::string share(std::uint64_t a, std::uint64_t b)
    {
      char buf[32];
      std::snprintf(buf, sizeof buf, "%.4f", static_cast<double>(a) / static_cast<double>(b));
      return buf;
    }

    std::string oneLine(std::string s)
    {
      for (char& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
      return s;
    }

    struct Rows
    {
      std::string out = "section\tkey\tvalue\tn\tdescription\n";
      void add(const char* sec, const std::string& key, const std::string& value, const std::string& n,
               const std::string& desc)
      {
        out += std::string(sec) + '\t' + oneLine(key) + '\t' + oneLine(value) + '\t' + n + '\t' + oneLine(desc) + '\n';
      }
    };
  }

  bool load(const std::string& path, Doc& doc, std::string& error)
  {
    error.clear();
    try
    {
      Doc d;
      OpenMS::MzQCFile().load(path, d);
      doc = std::move(d);
      return true;
    }
    catch (const OpenMS::Exception::ParseError& e)
    {
      error = path + ": not a valid mzQC 1.0 file: " + e.what();
    }
    catch (const OpenMS::Exception::BaseException& e)
    {
      error = path + ": " + e.what();
    }
    catch (const std::exception& e)
    {
      error = path + ": " + e.what();
    }
    return false;
  }

  std::string runTsv(const Doc::Quality& run, const std::string& source)
  {
    Rows r;
    const Doc::Metadata& md = run.metadata;
    for (const auto& s : md.analysis_software)
      if (s.value.valueType() == DataValue::STRING_VALUE && s.value.toString() == "FASTag")
      {
        r.add("run", "version", s.version, "-", "FASTag " + s.version + " wrote the mzQC file this report was read from.");
        break;
      }
    if (!md.input_files.empty())
      r.add("run", "input", md.input_files.front().name, "-", "The spectra were read from " + md.input_files.front().name + ".");
    r.add("run", "qc_source", "mzQC", "-",
          "This report was read from the mzQC file " + source +
              ": it holds only the metrics with a PSI-MS term (tag yield, redundancy, the kit call and resolution are "
              "in the -qc_out TSV only).");
    if (!md.input_files.empty())
      for (const auto& p : md.input_files.front().file_properties)
      {
        if (p.value_type != Doc::ValueType::SINGLE_VALUE) continue;
        if (p.accession == "MS:1000031")
          r.add("qc", "instrument_model", p.value.toString(), "-",
                "The instrument model is " + p.value.toString() + " (as the mzQC file states it).");
        else if (p.accession == "MS:1000529")
          r.add("qc", "instrument_serial_number", p.value.toString(), "-",
                "The instrument serial number is " + p.value.toString() + " (as the mzQC file states it).");
      }

    const Doc::QualityMetric* ms1 = single(run, "MS:4000059");
    const Doc::QualityMetric* ms2 = single(run, "MS:4000060");
    // Counts only when they are counts (whole and >= 0).
    const auto count = [&](const Doc::QualityMetric* m, const char* key, const std::string& what) {
      const long long c = m ? countOf(static_cast<double>(m->value)) : -1;
      if (c >= 0) r.add("qc", key, std::to_string(c), "-", what);
    };
    count(ms1, "count_ms1", "Spectra of MS level 1 (MS:4000059).");
    count(ms2, "count_ms2", "Spectra of MS level 2 (MS:4000060).");

    // Charges: MS:4000064 (charge 0) and MS:4000063 (1 .. the top row, which holds that charge or higher).
    std::map<long long, double> frac;
    long long top = 0;
    if (const auto* m = metric(run, "MS:4000064", Doc::ValueType::TABLE))
    {
      const std::vector<double> z = column(*m, "MS:1000041"), f = column(*m, "UO:0000191");
      for (std::size_t i = 0; i < z.size() && i < f.size(); ++i)
        if (countOf(z[i]) >= 0 && std::isfinite(f[i]) && f[i] >= 0 && f[i] <= 1) frac[countOf(z[i])] = f[i];
    }
    if (const auto* m = metric(run, "MS:4000063", Doc::ValueType::TABLE))
    {
      const std::vector<double> z = column(*m, "MS:1000041"), f = column(*m, "UO:0000191");
      for (std::size_t i = 0; i < z.size() && i < f.size(); ++i)
      {
        // Negative charge states are written as they are (MzQC::chargesOf); only the positive ones fold at the top.
        const auto zi = wholeOf(z[i]);
        if (!zi || *zi == 0 || !std::isfinite(f[i]) || f[i] < 0 || f[i] > 1) continue;
        frac[*zi] = f[i];
        top = std::max(top, *zi);
      }
    }
    const long long n2s = ms2 ? countOf(static_cast<double>(ms2->value)) : -1;
    const std::uint64_t n2 = n2s > 0 ? static_cast<std::uint64_t>(n2s) : 0;
    for (const auto& [z, f] : frac)
    {
      if (z != 0 && !(f > 0)) continue;  // the TSV lists the charges seen (and always 0)
      const std::string zs = std::to_string(z);
      // FASTag's table folds every charge from CHARGE_TOP up into that row (src/MzQC.h).
      // FASTag's row of CHARGE_TOP holds that charge and every higher one, which the TSV lists one by one: that
      // row is given back as precursor_charge_6plus (a key of its own, never the TSV's precursor_charge_6).
      const bool fold = z == top && z >= FASTag::MzQC::CHARGE_TOP;
      const std::string higher = fold ? " or higher (the mzQC table's last row holds every higher charge)" : "";
      const std::string key = "precursor_charge_" + zs + (fold ? "plus" : "");
      // The count only when the fraction gives one back exactly (FASTag writes count / count_ms2); else the share.
      const long long cs = n2 > 0 ? countOf(f * static_cast<double>(n2)) : -1;
      if (cs >= 0)
      {
        const auto c = static_cast<std::uint64_t>(cs);
        r.add("qc", key, std::to_string(c), std::to_string(n2),
              z == 0 ? "MS2 spectra with no precursor charge given (unknown; MS:4000064)."
                     : "MS2 spectra with precursor charge " + zs + higher + " (MS:4000063).");
        r.add("qc", key + "_share", share(c, n2), std::to_string(n2),
              "The share of the MS2 spectra with precursor charge " + zs + higher + ".");
      }
      else
      {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.4f", f);
        r.add("qc", key + "_share", buf, "-",
              "The share of the MS2 spectra read with precursor charge " + zs + higher +
                  (n2 > 0 ? " (no count: this fraction of count_ms2 is not a whole number)."
                          : " (the run's MS2 count is not in the file)."));
      }
    }

    static const std::pair<const char*, const char*> SCALARS[] = {
        {"MS:4000029", "tic_area_ms1"}, {"MS:4000030", "tic_area_ms2"}, {"MS:4000155", "tic_area"},
        {"MS:4000202", "base_peak_intensity_max"}, {"MS:4000067", "run_duration"}};
    for (const auto& [acc, key] : SCALARS)
      if (const auto* m = single(run, acc)) r.add("qc", key, text(m->value), "-", m->name + " (" + acc + ").");
    count(single(run, "MS:4000100"), "empty_ms2", "The MS2 without a peak of intensity > 0 (MS:4000100).");

    // ms2_rate: the MS2 with a time over the run's duration, as the TSV computes it.
    const Doc::QualityMetric* dur = single(run, "MS:4000067");
    if (const auto* m = metric(run, "MS:4000107", Doc::ValueType::N_TUPLE); m && dur)
    {
      // FASTag's shape only: four finite rates over the quarters of a finite duration, adding up to a count.
      const double d = static_cast<double>(dur->value);
      const std::vector<double> q = numbers(m->value);
      double sum = 0;
      bool ok = q.size() == 4 && std::isfinite(d) && d > 0;
      for (const double x : q)
      {
        ok = ok && std::isfinite(x) && x >= 0;
        sum += x * (d / 4);
      }
      const long long ns = ok ? countOf(sum) : -1;
      const auto n = static_cast<std::uint64_t>(ns > 0 ? ns : 0);
      if (n > 0)
        r.add("qc", "ms2_rate", shortest(static_cast<double>(n) / d), std::to_string(n),
              "The MS2 per second over the run (MS2 with a time / run_duration; Hz; from MS:4000107 and MS:4000067).");
    }
    if (const auto* m = metric(run, "MS:4000105", Doc::ValueType::TABLE))
    {
      const std::vector<double> t = column(*m, "MS:1000927"), lv = column(*m, "MS:1000511");
      for (const int level : {1, 2})
      {
        std::vector<double> v;
        for (std::size_t i = 0; i < t.size() && i < lv.size(); ++i)
          // FASTag reads injection times as float and writes the float's shortest form (MzQC.cpp: appendJsonNumber
          // of a float), so the float is recovered exactly by narrowing the parsed double; the TSV takes the
          // median of those floats widened to double. (A double another writer states keeps float precision.)
          if (countOf(lv[i]) == level && std::isfinite(t[i])) v.push_back(static_cast<double>(static_cast<float>(t[i])));
        if (!v.empty())
          r.add("qc", level == 1 ? "injection_time_median_ms1" : "injection_time_median_ms2", shortest(median(v)),
                std::to_string(v.size()),
                std::string("The median ion injection time of the MS") + (level == 1 ? "1" : "2") + " (ms; from MS:4000105).");
      }
    }
    if (const auto* m = single(run, "MS:4000192"))
      r.add("qc", "cycle_time_median_ms1", text(m->value), "-", "The median time between consecutive MS1 (s; MS:4000192).");
    return r.out;
  }

  namespace
  {
    /// A file URI's path (percent-decoded; "file://host/x" keeps "//host/x"); anything else as it is.
    std::string pathOf(const std::string& location)
    {
      std::string p = location;
      if (p.rfind("file://", 0) != 0) return p;  // not a file URI: compared as written
      {
        p = p.substr(7);
        if (p.size() >= 3 && p[0] == '/' && std::isalpha(static_cast<unsigned char>(p[1])) && p[2] == ':') p = p.substr(1);
        else if (!p.empty() && p[0] != '/') p = "//" + p;
      }
      std::string out;
      for (std::size_t i = 0; i < p.size(); ++i)
      {
        if (p[i] == '%' && i + 2 < p.size() && std::isxdigit(static_cast<unsigned char>(p[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(p[i + 2])))
        {
          out += static_cast<char>(std::stoi(p.substr(i + 1, 2), nullptr, 16));
          i += 2;
        }
        else out += p[i];
      }
      return out;
    }

    /// The key two locations of one file share: pathOf() with '\\' as '/', "." and ".." resolved lexically, a
    /// drive letter and a UNC host in lower case (Windows compares them without case).
    std::string locationKey(const std::string& location)
    {
      std::string p = pathOf(location);
      std::replace(p.begin(), p.end(), '\\', '/');
      std::string head;
      std::size_t i = 0;
      if (p.size() >= 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':')
      {
        head = std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(p[0])))) + ":";
        i = 2;
      }
      else if (p.rfind("//", 0) == 0)
      {
        const std::size_t e = std::min(p.find('/', 2), p.size());
        head = p.substr(0, e);
        std::transform(head.begin(), head.end(), head.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        i = e;
      }
      std::vector<std::string> parts;
      while (i <= p.size())
      {
        const std::size_t e = std::min(p.find('/', i), p.size());
        const std::string seg = p.substr(i, e - i);
        if (seg == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!seg.empty() && seg != ".") parts.push_back(seg);
        i = e + 1;
      }
      std::string key = head;
      for (const std::string& seg : parts) key += "/" + seg;
      return key;
    }

    std::string unitOf(const Doc::QualityMetric& m) { return m.units.empty() ? "" : m.units.front().accession; }
  }

  Merged merge(const std::vector<Input>& inputs, const std::string& version, const std::string& creation_date)
  {
    Merged out;
    Doc& doc = out.doc;
    std::vector<std::size_t> origin;  // input index of each run
    for (std::size_t k = 0; k < inputs.size(); ++k)
    {
      const Doc& d = inputs[k].doc;
      if (d.run_qualities.empty())
      {
        out.error = inputs[k].path + ": holds no runQuality (only setQualities); -qc_merge combines the run QC of runs";
        return out;
      }
      if (!d.set_qualities.empty())
        out.warnings.push_back(inputs[k].path + ": its " + std::to_string(d.set_qualities.size()) +
                               " setQuality(ies) are not carried over; the set is made again from all runs");
      for (const auto& q : d.run_qualities)
      {
        doc.run_qualities.push_back(q);
        origin.push_back(k);
      }
    }
    const std::size_t n = doc.run_qualities.size();
    if (n < 2)
    {
      out.error = "-qc_merge needs at least two runs; the input holds " + std::to_string(n);
      return out;
    }

    // The same run twice: one location in two runs.
    std::map<std::string, std::size_t> where;
    for (std::size_t i = 0; i < n; ++i)
      for (const auto& f : doc.run_qualities[i].metadata.input_files)
      {
        if (f.location.empty()) continue;
        // The location as a path (percent-decoded, normalised: locationKey), so two spellings of one file are one run.
        const auto [it, fresh] = where.emplace(locationKey(f.location), i);
        if (!fresh && it->second != i)
        {
          out.error = inputs[origin[it->second]].path + " and " + inputs[origin[i]].path + " hold the same run (" +
                      f.location + "): give each run once";
          return out;
        }
      }

    // inputFile names: one location per name in the file. Clashing names get their locations' parent folders.
    std::map<std::string, std::set<std::string>> locs;
    for (const auto& q : doc.run_qualities)
      for (const auto& f : q.metadata.input_files) locs[f.name].insert(f.location);
    for (const auto& [name, ls] : locs)
    {
      if (ls.size() < 2) continue;
      std::vector<std::string> paths(ls.begin(), ls.end());
      for (std::string& p : paths) p = pathOf(p);
      std::vector<std::string> names = FASTag::MzQC::inputNames(paths);
      std::set<std::string> distinct(names.begin(), names.end());
      std::map<std::string, std::string> renamed;
      std::size_t k = 0;
      for (const std::string& l : ls)
      {
        renamed[l] = distinct.size() == names.size() ? names[k] : name + " [" + std::to_string(k + 1) + "]";
        ++k;
      }
      for (auto& q : doc.run_qualities)
        for (auto& f : q.metadata.input_files)
          if (f.name == name && renamed.count(f.location))
          {
            out.warnings.push_back("inputFile " + name + " (" + f.location + ") is named " + renamed[f.location] +
                                   " here: another run's inputFile has that name");
            f.name = renamed[f.location];
          }
    }
    // A name made above can be another file's name already (e.g. "a/run.mzML" of a merged input): until each name
    // stands for one location, the files after the first of a clashing name get " [k]", a name no file has.
    for (bool clash = true; clash;)
    {
      clash = false;
      std::map<std::string, std::string> first;  // name -> its first location
      std::set<std::string> names;
      for (const auto& q : doc.run_qualities)
        for (const auto& f : q.metadata.input_files)
        {
          names.insert(f.name);
          first.emplace(f.name, f.location);
        }
      for (auto& q : doc.run_qualities)
        for (auto& f : q.metadata.input_files)
          if (first[f.name] != f.location)
          {
            std::string want;
            for (std::size_t k = 2; want.empty() || names.count(want); ++k) want = f.name + " [" + std::to_string(k) + "]";
            out.warnings.push_back("inputFile " + f.name + " (" + f.location + ") is named " + want +
                                   " here: another run's inputFile has that name");
            f.name = want;
            clash = true;
            break;
          }
    }
    // Labels: unique in the file. A clashing label becomes its first inputFile's label, else gets " [k]".
    std::map<std::string, std::size_t> label_count;
    for (const auto& q : doc.run_qualities) ++label_count[q.metadata.label];
    std::set<std::string> used;
    for (const auto& q : doc.run_qualities)
      if (label_count[q.metadata.label] == 1) used.insert(q.metadata.label);
    for (auto& q : doc.run_qualities)
    {
      std::string& l = q.metadata.label;
      if (label_count[l] == 1) continue;
      std::string want = q.metadata.input_files.empty() ? l : FASTag::MzQC::labelOf(q.metadata.input_files.front().name);
      for (std::size_t k = 2; want.empty() || used.count(want); ++k) want = l + " [" + std::to_string(k) + "]";
      out.warnings.push_back("run " + l + " is labelled " + want + " here: another run has the same label");
      used.insert(want);
      l = want;
    }

    // Vocabularies: by name. The runs are copied as read, with the term names and definitions of the release
    // their file lists; one file can list one release of a vocabulary only, so inputs that list two releases
    // (or two URIs) of one are refused rather than written with definitions that do not match the file's CV.
    std::map<std::string, std::string> cv_from;  // name -> the input that listed it first
    for (const Input& in : inputs)
      for (const auto& cv : in.doc.controlled_vocabularies)
      {
        auto it = std::find_if(doc.controlled_vocabularies.begin(), doc.controlled_vocabularies.end(),
                               [&](const Doc::ControlledVocabulary& c) { return c.name == cv.name; });
        if (it == doc.controlled_vocabularies.end())
        {
          doc.controlled_vocabularies.push_back(cv);
          cv_from[cv.name] = in.path;
        }
        else if (it->uri != cv.uri || it->version != cv.version)
        {
          const auto rel = [](const Doc::ControlledVocabulary& c) { return c.version.empty() ? c.uri : c.version; };
          out.error = cv_from[cv.name] + " and " + in.path + " list two releases of " + cv.name + " (" + rel(*it) +
                      ", " + rel(cv) + "); an mzQC file names one: merge files written with the same release";
          return out;
        }
      }

    // The set.
    Doc::Quality set;
    set.metadata.label = "set of " + std::to_string(n) + " runs";
    for (std::size_t k = 2; used.count(set.metadata.label); ++k)
      set.metadata.label = "set of " + std::to_string(n) + " runs [" + std::to_string(k) + "]";
    for (const auto& q : doc.run_qualities)
      for (const auto& f : q.metadata.input_files) set.metadata.input_files.push_back(f);
    Doc::AnalysisSoftware sw;
    sw.accession = QC_SOFTWARE;
    sw.name = QC_SOFTWARE_NAME;
    sw.description = QC_SOFTWARE_DEF;
    sw.setValue(DataValue(std::string("FASTag")));
    sw.version = version;
    sw.uri = FASTag::MzQC::SOFTWARE_URI;
    set.metadata.analysis_software.push_back(sw);

    std::vector<std::string> order;
    std::map<std::string, const Doc::QualityMetric*> first;
    for (const auto& q : doc.run_qualities)
      for (const auto& m : q.quality_metrics)
        if (m.accession.rfind("MS:", 0) == 0 && m.value_type == Doc::ValueType::SINGLE_VALUE && isNumber(m.value) &&
            !first.count(m.accession))
        {
          first[m.accession] = &m;
          order.push_back(m.accession);
        }
    for (const std::string& acc : order)
    {
      const Doc::QualityMetric& f = *first[acc];
      std::vector<double> v;
      bool same_unit = true;
      for (const auto& q : doc.run_qualities)
        for (const auto& m : q.quality_metrics)
          if (m.accession == acc && m.value_type == Doc::ValueType::SINGLE_VALUE && isNumber(m.value))
          {
            same_unit = same_unit && unitOf(m) == unitOf(f);
            if (std::isfinite(static_cast<double>(m.value))) v.push_back(static_cast<double>(m.value));
            break;
          }
      if (!same_unit)
      {
        out.warnings.push_back(acc + " (" + f.name + ") is not summarised: the runs state it in different units");
        continue;
      }
      if (v.empty()) continue;
      Doc::QualityMetric s;
      s.accession = f.accession;
      s.name = f.name;
      // The term's definition, as the runs state it: pymzqc's semantic check requires the CV's own text. What
      // the five numbers are is said in the file's description, and how many runs each covers in the TSV.
      s.description = f.description;
      s.setValue(DataValue(fiveNumbers(v)));
      s.units = f.units;
      set.quality_metrics.push_back(std::move(s));
    }
    if (set.quality_metrics.empty())
    {
      out.error = "the runs share no PSI-MS metric with a single number: there is nothing to summarise";
      return out;
    }
    doc.set_qualities.push_back(std::move(set));
    doc.version = FASTag::MzQC::MZQC_VERSION;
    doc.creation_date = creation_date;
    doc.description = "FASTag " + version + " -qc_merge: the run QC of " + std::to_string(n) + " runs from " +
                      std::to_string(inputs.size()) + " mzQC files, as read, and one setQuality (" + doc.set_qualities.front().metadata.label +
                      ") whose metrics are, for every PSI-MS metric that is a single number in at least one run, the "
                      "five-number summary across the runs that state it as a finite number: an n-tuple of the minimum, "
                      "first quartile, median, third quartile and maximum (quartiles by linear interpolation between "
                      "order statistics, R type 7), in the runs' unit. Each run's own value is in its runQuality.";
    return out;
  }

  std::string compareTsv(const Doc& doc)
  {
    std::string o = "accession\tname\tunit";
    for (const auto& q : doc.run_qualities) o += '\t' + oneLine(q.metadata.label);
    o += "\tn\tmin\tq1\tmedian\tq3\tmax\n";
    if (doc.set_qualities.empty()) return o;
    for (const auto& s : doc.set_qualities.front().quality_metrics)
    {
      o += s.accession + '\t' + oneLine(s.name) + '\t' + (s.units.empty() ? "-" : oneLine(s.units.front().name));
      std::size_t have = 0;
      for (const auto& q : doc.run_qualities)
      {
        const Doc::QualityMetric* m = single(q, s.accession.c_str());
        o += '\t' + (m && std::isfinite(static_cast<double>(m->value)) ? text(m->value) : std::string("n/a"));
        if (m && std::isfinite(static_cast<double>(m->value))) ++have;
      }
      o += '\t' + std::to_string(have);
      for (const double x : numbers(s.value)) o += '\t' + shortest(x);
      o += '\n';
    }
    return o;
  }
#endif
}
