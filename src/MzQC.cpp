// The run QC as mzQC 1.0.0; see MzQC.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "MzQC.h"

#include "Json.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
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
    // Ion current from the peaks of every spectrum (qc_version 4; PSI-MS CV 4.2.18, verbatim).
    constexpr Term TIC_AREA_MS1{"MS:4000029", "area under TIC in MS1",
        "The area under the total ion current chromatogram (MS:1000235) of all MS1 spectra."};
    constexpr Term TIC_AREA{"MS:4000155", "area under TIC",
        "The area under the total ion chromatogram."};
    constexpr Term TIC_AREA_Q{"MS:4000156", "area under TIC RT quantiles",
        "The area under the total ion chromatogram of the retention time quantiles. Number of quantiles are given by the n-tuple."};
    constexpr Term BPI_MAX{"MS:4000202", "base peak intensity maximum",
        "The maximum base peak intensity (MS:1000505) of all spectra in a single run."};
    constexpr Term BPI_RANGES{"MS:4000203", "base peak intensity maxima per time ranges",
        "The maximum base peak intensity (MS:1000505) of all spectra in a single run in the given retention time ranges. The time windows are specified by the 2nd column defining the start time in seconds and the 3rd column defining the duration in seconds. To define a range from a starting time until the run's end, -1 may be used for the duration with 0 for the start."};
    constexpr Term HALF_TIC{"MS:4000068", "spectra half-TIC",
        "The minimal proportion of peaks needed to account for at least 50% of the total ion current in each individual spectrum considered, recorded in a mandatory fraction column. Either USI or native spectrum identifier columns must be present as well."};
    constexpr Term BPI_COLUMN{"MS:1000505", "base peak intensity", nullptr};  // a column key only
    constexpr Term DURATION_COLUMN{"NCIT:C25330", "Duration", nullptr};  // a column key only
    // Phase 2 (PSI-MS CV 4.2.18, verbatim; MS:4000107's double space included).
    constexpr Term EMPTY_MS2{"MS:4000100", "number of empty MS2 scans",
        "Number of MS2 scans where the scans' peaks intensity sums to 0 (i.e. no peaks or only 0-intensity peaks)."};
    constexpr Term RUN_DURATION{"MS:4000067", "MS run duration",
        "The duration of the mass spectrometry acquisition (as measured by the time between the last scan and first scan) in seconds."};
    constexpr Term DISTINCT_PREC{"MS:4000225", "number of distinct precursor m/z values",
        "The number of distinct selected ion m/z values (MS:1000744) recorded in MS2 scan headers in a single MS run, where two values are considered identical if they agree after rounding to 2 decimal places."};
    constexpr Term ISO_WIDTH{"MS:4000224", "MS2 precursor isolation window median width",
        "The median width of the precursor isolation window applied during MS2 fragmentation in a single MS run, measured as the distance from the lower to the upper isolation window bound, that is the sum of the isolation window lower offset (MS:1000828) and the isolation window upper offset (MS:1000829). The width is independent of the isolation window target m/z and remains defined if the target falls outside the window bounds."};
    constexpr Term DENSITY_Q{"MS:4000062", "MS2 density quantiles",
        "The first to n-th quantile of MS2 peak density (scan peak counts). A value triplet represents the original QuaMeter metrics, the quartiles of MS2 density. The number of values in the tuple implies the quantile mode."};
    constexpr Term DENSITY_MEAN{"MS:4000112", "MS2 peak density distribution mean",
        "From the distribution of peak densities in MS2, the mean"};
    constexpr Term DENSITY_SIGMA{"MS:4000113", "MS2 peak density distribution sigma",
        "From the distribution of peak densities in MS2, the sigma value"};
    constexpr Term DENSITY_LOW{"MS:4000114", "MS2 peak density distribution low outliers",
        "From the distribution of peak densities in MS2, the list of outliers below a in-file defined threshold"};
    constexpr Term DENSITY_HIGH{"MS:4000115", "MS2 peak density distribution high outliers",
        "From the distribution of peak densities in MS2, the list of outliers above a in-file defined threshold"};
    constexpr Term PINT_Q{"MS:4000116", "MS2 precursor intensity distribution",
        "From the distribution of MS2 precursor intensities, the quantiles. E.g. a value triplet represents the quartiles Q1, Q2, Q3."};
    constexpr Term PINT_MEAN{"MS:4000117", "MS2 precursor intensity distribution mean",
        "From the distribution of MS2 precursor intensities, the mean"};
    constexpr Term PINT_SIGMA{"MS:4000118", "MS2 precursor intensity distribution sigma",
        "From the distribution of MS2 precursor intensities, the sigma value"};
    constexpr Term PINT_LOW{"MS:4000119", "MS2 precursor intensity distribution low outliers",
        "From the distribution of precursor intensities, the list of outliers below a in-file defined threshold"};
    constexpr Term PINT_HIGH{"MS:4000120", "MS2 precursor intensity distribution high outliers",
        "From the distribution of precursor intensities, the list of outliers above a in-file defined threshold"};
    constexpr Term PINT_RANGE{"MS:4000160", "MS2 precursor intensity range",
        "Minimum and maximum MS2 precursor intensity recorded."};
    constexpr Term SN_Q{"MS:4000126", "MS2 signal-to-noise ratio quantiles",
        "From the distribution of signal-to-noise ratio in MS2, the quantiles. I.e. a value triplet represents the quartiles Q1, Q2, Q3"};
    constexpr Term SN_MEAN{"MS:4000127", "MS2 signal-to-noise ratio mean",
        "From the distribution of signal-to-noise ratio in MS2, the mean"};
    constexpr Term SN_SIGMA{"MS:4000128", "MS2 signal-to-noise ratio sigma",
        "From the distribution of signal-to-noise ratio in MS2, the sigma value"};
    constexpr Term SN_LOW{"MS:4000129", "MS2 signal-to-noise ratio low outliers",
        "From the distribution of signal-to-noise ratio in MS2, the list of outliers below a in-file defined threshold"};
    constexpr Term SN_HIGH{"MS:4000130", "MS2 signal-to-noise ratio high outliers",
        "From the distribution of signal-to-noise ratio in MS2, the list of outliers above a in-file defined threshold"};
    constexpr Term MS2_FREQ{"MS:4000107", "MS2 frequency in equal parts of subsequent RT",
        "Average MS2 frequency  during retention time periods between adjacent retention time quantiles. (Four values implies values for 1st, 2nd, 3rd, 4th quarter.)"};
    constexpr Term MS2_RT_FRACTION{"MS:4000185", "MS2 quantile RT fraction",
        "The interval used for acquisition of quantiles of all MS2 events divided by retention time duration. The number of values in the tuple implies the quantile mode."};
    constexpr Term MS2_TIC{"MS:4000212", "MS2 total ion current",
        "Tabular representation of the total ion current (TIC) of the MS2 spectra. It is a tabular representation of the total ion current detected in each of a series of mass spectra versus time (similar to the MS:1000235, but a mzQC valid table), using only the MS2 spectra."};
    constexpr Term MS2_TIC_AREA{"MS:4000030", "area under TIC in MS2",
        "The area under the total ion current chromatogram (MS:1000235) of all MS2 spectra."};
    constexpr Term INJECTION{"MS:4000105", "ion injection parameters",
        "Tabular representation of the parameters around ion selection like the amount of time spent filling an ion trapping device for each scan acquisition."};
    constexpr Term MS1_IT_Q{"MS:4000131", "MS1 ion collection time quantiles",
        "From the distribution of ion injection times (MS:1000927) for MS1, the quantiles. I.e. a value triplet represents the quartiles Q1, Q2, Q3"};
    constexpr Term MS1_IT_MEAN{"MS:4000132", "MS1 ion collection time mean",
        "From the distribution of ion injection times (MS:1000927) for MS1, the mean"};
    constexpr Term MS1_IT_SIGMA{"MS:4000133", "MS1 ion collection time sigma",
        "From the distribution of ion injection times (MS:1000927) for MS1, the sigma value"};
    constexpr Term MS1_IT_LOW{"MS:4000134", "MS1 ion collection time low outliers",
        "From the distribution of ion injection times (MS:1000927) for MS1, the list of outliers below a in-file defined threshold"};
    constexpr Term MS1_IT_HIGH{"MS:4000135", "MS1 ion collection time high outliers",
        "From the distribution of ion injection times (MS:1000927) for MS1, the list of outliers above a in-file defined threshold"};
    constexpr Term MS2_IT_Q{"MS:4000136", "MS2 ion collection time quantiles",
        "From the distribution of ion injection times (MS:1000927) for MS2, the quantiles. I.e. a value triplet represents the quartiles Q1, Q2, Q3"};
    constexpr Term MS2_IT_MEAN{"MS:4000137", "MS2 ion collection time mean",
        "From the distribution of ion injection times (MS:1000927) for MS2, the mean"};
    constexpr Term MS2_IT_SIGMA{"MS:4000138", "MS2 ion collection time sigma",
        "From the distribution of ion injection times (MS:1000927) for MS2, the sigma value"};
    constexpr Term MS2_IT_LOW{"MS:4000139", "MS2 ion collection time low outliers",
        "From the distribution of ion injection times (MS:1000927) for MS2, the list of outliers below a in-file defined threshold"};
    constexpr Term MS2_IT_HIGH{"MS:4000140", "MS2 ion collection time high outliers",
        "From the distribution of ion injection times (MS:1000927) for MS2, the list of outliers above a in-file defined threshold"};
    constexpr Term MS1_CYCLE{"MS:4000192", "MS1 median cycle time",
        "The median time between consecutive MS1 scans across the full run."};
    constexpr Term MZ_UNIT{"MS:1000040", "m/z",
        "Three-character symbol m/z is used to denote the quantity formed by dividing the mass of an ion in unified atomic mass units by its charge number (regardless of sign). The symbol is written in italicized lower case letters with no spaces. Note 1: The term mass-to-charge-ratio is deprecated. Mass-to-charge ratio has been used for the abscissa of a mass spectrum, although the quantity measured is not the quotient of the ion's mass to its electric charge. The three-character symbol m/z is recommended for the quantity that is the independent variable in a mass spectrum Note 2: The proposed unit thomson (Th) is deprecated."};
    constexpr Term INTENSITY_UNIT{"MS:1000043", "intensity unit",
        "Intensity units are commonly arbitrary. Detected in counts per second (cps) when using counting detectors, but measured in volts when using analog detectors."};
    constexpr Term SECOND_UNIT{"UO:0000010", "second", nullptr};
    constexpr Term MS_UNIT{"UO:0000028", "millisecond", nullptr};
    constexpr Term HERTZ_UNIT{"UO:0000106", "hertz", nullptr};
    constexpr Term TIC_COLUMN{"MS:1000285", "total ion current", nullptr};  // a column key only
    constexpr Term NATIVE_ID_COLUMN{"MS:1000767", "native spectrum identifier format", nullptr};  // a column key only
    constexpr Term INJECTION_COLUMN{"MS:1000927", "ion injection time", nullptr};  // a column key only
    constexpr Term MS_LEVEL_COLUMN{"MS:1000511", "ms level", nullptr};  // a column key only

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

    /// "[a, b, ...]" of numbers (integers when @p ints).
    std::string numberList(const std::vector<double>& v, bool ints = false)
    {
      std::string o = "[";
      for (std::size_t k = 0; k < v.size(); ++k)
      {
        if (k) o += ", ";
        if (ints) o += std::to_string(static_cast<long long>(v[k]));
        else Json::appendJsonNumber(o, v[k]);
      }
      return o + "]";
    }

    /// A single-value metric.
    void single(Writer& w, const Term& t, double v, const Term* unit = nullptr, bool integer = false)
    {
      metricOpen(w, t);
      if (integer) w.integer("value", static_cast<std::uint64_t>(v));
      else w.number("value", v);
      if (unit) w.unit(*unit);
      w.close('}');
    }

    /// An n-tuple metric.
    void tuple(Writer& w, const Term& t, const std::vector<double>& v, const Term* unit = nullptr, bool ints = false)
    {
      metricOpen(w, t);
      w.raw("value", numberList(v, ints));
      if (unit) w.unit(*unit);
      w.close('}');
    }

    /// Quartiles, mean, sigma and the low/high outliers of @p v (each left
    /// out when undefined: no value, or sigma with one value).
    void distribution(Writer& w, const std::vector<double>& v, const Term& q, const Term& mean, const Term& sigma,
                      const Term& low, const Term& high, const Term* unit, const Term* q_unit, bool int_quartiles = false)
    {
      if (v.empty()) return;
      tuple(w, q, Stats::quartiles(v), q_unit, int_quartiles);
      single(w, mean, Stats::mean(v), unit);
      if (v.size() >= 2) single(w, sigma, Stats::sigma(v), unit);
      const auto [lo, hi] = Stats::outliers(v);
      tuple(w, low, lo, unit);
      tuple(w, high, hi, unit);
    }

    /**
      The phase-2 metrics of @p run (its facts set). Run-wide counts, rates,
      times and per-scan tables are left out when @p subsampled (they would
      be the sample's); distributions are kept.
    */
    void phase2(Writer& w, const MzQC::Run& run, bool subsampled)
    {
      const auto& facts = *run.facts;
      static const std::vector<RunQC::Collector::Ms2Extra> NO_EXTRA;
      const auto& extra = run.ms2 ? *run.ms2 : NO_EXTRA;
      const auto ex = [&](std::size_t i) -> const RunQC::Collector::Ms2Extra* {
        return i < extra.size() && extra[i].read ? &extra[i] : nullptr;
      };
      double t_first = std::numeric_limits<double>::infinity(), t_last = -t_first;
      std::vector<double> ms2_rt, peaks, sn, pint, width, it1, it2, ms1_rt;
      std::uint64_t empty = 0, ms2_read = 0, n_ms2 = 0, n_timed = 0;
      std::vector<std::pair<double, double>> tic;  // (rt, tic) per MS2 read with a time, input order
      for (std::size_t i = 0; i < facts.size(); ++i)
      {
        const RunQC::ScanFacts& f = facts[i];
        if (!f.valid) continue;
        // A time that is negative (OpenMS's "none", e.g. an MGF without RTINSECONDS) or not finite is not known.
        const bool has_rt = std::isfinite(f.rt) && f.rt >= 0;
        if (has_rt)
        {
          ++n_timed;
          t_first = std::min(t_first, f.rt);
          t_last = std::max(t_last, f.rt);
        }
        if (f.ms_level == 1)
        {
          if (has_rt) ms1_rt.push_back(f.rt);
          if (std::isfinite(f.injection_time)) it1.push_back(f.injection_time);
          continue;
        }
        if (f.ms_level != 2) continue;
        ++n_ms2;
        if (has_rt) ms2_rt.push_back(f.rt);
        if (std::isfinite(f.injection_time)) it2.push_back(f.injection_time);
        if (std::isfinite(f.precursor_intensity)) pint.push_back(f.precursor_intensity);
        if (std::isfinite(f.isolation_width)) width.push_back(f.isolation_width);
        if (const auto* e = ex(i))
        {
          ++ms2_read;
          if (e->empty) ++empty;
          peaks.push_back(e->n_peaks);
          if (std::isfinite(e->sn)) sn.push_back(e->sn);
          if (has_rt) tic.emplace_back(f.rt, e->tic);
        }
      }
      const double duration = t_last - t_first;
      const bool timed = !subsampled && n_timed >= 2 && duration / 4 > 0;  // a quarter of the span is > 0

      if (!subsampled && ms2_read > 0) single(w, EMPTY_MS2, static_cast<double>(empty), &COUNT_UNIT, true);
      if (!subsampled && n_timed >= 2) single(w, RUN_DURATION, duration, &SECOND_UNIT);
      if (!subsampled && n_ms2 > 0 && run.selected_ion_keys)
        single(w, DISTINCT_PREC, static_cast<double>(run.selected_ion_keys->size()), &COUNT_UNIT, true);
      if (!width.empty()) single(w, ISO_WIDTH, Stats::median(width), &MZ_UNIT);
      // The units as the CV states them: MS:4000062 has the count unit, MS:4000112-115 none.
      distribution(w, peaks, DENSITY_Q, DENSITY_MEAN, DENSITY_SIGMA, DENSITY_LOW, DENSITY_HIGH, nullptr, &COUNT_UNIT, true);
      distribution(w, pint, PINT_Q, PINT_MEAN, PINT_SIGMA, PINT_LOW, PINT_HIGH, &INTENSITY_UNIT, &INTENSITY_UNIT);
      if (!pint.empty())
        tuple(w, PINT_RANGE, {*std::min_element(pint.begin(), pint.end()), *std::max_element(pint.begin(), pint.end())});
      distribution(w, sn, SN_Q, SN_MEAN, SN_SIGMA, SN_LOW, SN_HIGH, nullptr, nullptr);
      if (timed && !ms2_rt.empty())
      {
        // MS2 per second in each quarter of the run's time span.
        std::vector<double> n(4, 0.0);
        for (const double t : ms2_rt)
          n[std::min<std::size_t>(3, static_cast<std::size_t>((t - t_first) / (duration / 4)))] += 1;
        for (double& x : n) x /= duration / 4;
        tuple(w, MS2_FREQ, n, &HERTZ_UNIT);
        // The time each quarter of the MS2 took, as a fraction of the run's duration.
        std::vector<double> r = ms2_rt;
        std::sort(r.begin(), r.end());
        std::vector<double> frac;
        double prev = r.front();
        for (std::size_t k = 1; k <= 4; ++k)
        {
          const double b = r[(k * r.size() + 3) / 4 - 1];
          frac.push_back((b - prev) / duration);
          prev = b;
        }
        tuple(w, MS2_RT_FRACTION, frac, &FRACTION_UNIT);
      }
      if (!subsampled && !tic.empty())
      {
        metricOpen(w, MS2_TIC);
        w.key("value");
        w.open('{');
        std::vector<double> ti, rt;
        for (const auto& [t, c] : tic)
        {
          rt.push_back(t);
          ti.push_back(c);
        }
        w.raw(TIC_COLUMN.accession, numberList(ti));
        w.raw(SECOND_UNIT.accession, numberList(rt));
        w.close('}');
        w.close('}');
      }
      // Ion current (qc_version 4): the TSV's values, from the peaks of every spectrum (RunQC::Collector::ionCurrent()).
      if (run.ion)
      {
        const RunQC::Collector::IonCurrent& ic = *run.ion;
        if (std::isfinite(ic.area_ms1)) single(w, TIC_AREA_MS1, ic.area_ms1);
        if (std::isfinite(ic.area_ms2)) single(w, MS2_TIC_AREA, ic.area_ms2);
        if (std::isfinite(ic.area)) single(w, TIC_AREA, ic.area);
        if (std::isfinite(ic.area) && ic.area_quarters.size() == 4) tuple(w, TIC_AREA_Q, ic.area_quarters);
        if (std::isfinite(ic.bpi_max)) single(w, BPI_MAX, ic.bpi_max, &INTENSITY_UNIT);
        if (std::isfinite(ic.bpi_max) && !ic.bpi_quarter_max.empty())
        {
          metricOpen(w, BPI_RANGES);
          w.key("value");
          w.open('{');
          w.raw(BPI_COLUMN.accession, numberList(ic.bpi_quarter_max));
          w.raw(SECOND_UNIT.accession, numberList(ic.bpi_quarter_start));
          w.raw(DURATION_COLUMN.accession,
                numberList(std::vector<double>(ic.bpi_quarter_max.size(), ic.duration / 4)));
          w.close('}');
          w.close('}');
        }
        // Per spectrum (every level, TIC > 0), with its native id, when every spectrum's peaks were read.
        if (ic.all_why.empty() && ic.ms2_why.empty() && run.peak_stats && run.native_ids)
        {
          std::string ids = "[", frac = "[";
          bool any = false;
          for (std::size_t i = 0; i < facts.size() && i < run.peak_stats->size(); ++i)
          {
            const auto& p = (*run.peak_stats)[i];
            if (!facts[i].valid || !p.read || !std::isfinite(p.half_tic))
              continue;
            if (any)
            {
              ids += ", ";
              frac += ", ";
            }
            any = true;
            ids += Json::jsonString(validUtf8(i < run.native_ids->size() ? (*run.native_ids)[i] : std::string()));
            Json::appendJsonNumber(frac, p.half_tic);
          }
          if (any)
          {
            metricOpen(w, HALF_TIC);
            w.key("value");
            w.open('{');
            w.raw(FRACTION_UNIT.accession, frac + "]");
            w.raw(NATIVE_ID_COLUMN.accession, ids + "]");
            w.close('}');
            w.close('}');
          }
        }
      }
      // Ion injection time (2b).
      if (!subsampled && run.native_ids)
      {
        std::vector<std::size_t> rows;
        for (std::size_t i = 0; i < facts.size(); ++i)
          if (facts[i].valid && std::isfinite(facts[i].injection_time)) rows.push_back(i);
        if (!rows.empty())
        {
          metricOpen(w, INJECTION);
          w.key("value");
          w.open('{');
          std::string ids = "[", times = "[", levels = "[";
          for (std::size_t k = 0; k < rows.size(); ++k)
          {
            const std::size_t i = rows[k];
            if (k)
            {
              ids += ", ";
              times += ", ";
              levels += ", ";
            }
            ids += Json::jsonString(validUtf8(i < run.native_ids->size() ? (*run.native_ids)[i] : std::string()));
            Json::appendJsonNumber(times, facts[i].injection_time);
            levels += std::to_string(facts[i].ms_level);
          }
          w.raw(NATIVE_ID_COLUMN.accession, ids + "]");
          w.raw(INJECTION_COLUMN.accession, times + "]");
          w.raw(MS_LEVEL_COLUMN.accession, levels + "]");
          w.close('}');
          w.close('}');
        }
      }
      distribution(w, it1, MS1_IT_Q, MS1_IT_MEAN, MS1_IT_SIGMA, MS1_IT_LOW, MS1_IT_HIGH, &MS_UNIT, &MS_UNIT);
      distribution(w, it2, MS2_IT_Q, MS2_IT_MEAN, MS2_IT_SIGMA, MS2_IT_LOW, MS2_IT_HIGH, &MS_UNIT, &MS_UNIT);
      if (!subsampled && ms1_rt.size() >= 2)
      {
        // Consecutive MS1 in input (acquisition) order.
        std::vector<double> d;
        for (std::size_t k = 1; k < ms1_rt.size(); ++k) d.push_back(ms1_rt[k] - ms1_rt[k - 1]);
        single(w, MS1_CYCLE, Stats::median(d), &SECOND_UNIT);
      }
    }
  }

  namespace Stats
  {
    std::vector<double> quartiles(std::vector<double> v)
    {
      if (v.empty()) return {};
      std::sort(v.begin(), v.end());
      std::vector<double> q;
      for (std::size_t k = 1; k <= 3; ++k)
      {
        const std::size_t rank = (k * v.size() + 3) / 4;  // ceil(k n / 4)
        q.push_back(v[std::max<std::size_t>(rank, 1) - 1]);
      }
      return q;
    }

    double median(std::vector<double> v)
    {
      if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
      std::sort(v.begin(), v.end());
      const std::size_t h = v.size() / 2;
      return v.size() % 2 ? v[h] : (v[h - 1] + v[h]) / 2;
    }

    double mean(const std::vector<double>& v)
    {
      if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
      double s = 0;
      for (const double x : v) s += x;
      return s / static_cast<double>(v.size());
    }

    double sigma(const std::vector<double>& v)
    {
      if (v.size() < 2) return std::numeric_limits<double>::quiet_NaN();
      const double m = mean(v);
      double ss = 0;
      for (const double x : v) ss += (x - m) * (x - m);
      return std::sqrt(ss / static_cast<double>(v.size() - 1));
    }

    std::pair<std::vector<double>, std::vector<double>> outliers(std::vector<double> v)
    {
      std::pair<std::vector<double>, std::vector<double>> o;
      if (v.empty()) return o;
      const std::vector<double> q = quartiles(v);
      const double iqr = q[2] - q[0], lo = q[0] - 1.5 * iqr, hi = q[2] + 1.5 * iqr;
      std::sort(v.begin(), v.end());
      for (const double x : v)
      {
        if (x < lo) o.first.push_back(x);
        else if (x > hi) o.second.push_back(x);
      }
      return o;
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
    // gzip input (1.24): x.mzML.gz and x.mgf.gz are labelled x, as x.mzML and x.mgf are.
    for (const char* ext : {".mzml.gz", ".mgf.gz"})
      if (endsWithNoCase(name, ext) && name.size() > std::string_view(ext).size())
        return name.substr(0, name.size() - std::string_view(ext).size());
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

  std::string utcDate(long long seconds)
  {
    // Days since 1970-01-01 to the proleptic Gregorian date (H. Hinnant's
    // civil_from_days), not gmtime: MSVC's gmtime_s stops at the year 3000.
    long long days = seconds / 86400, rest = seconds % 86400;
    if (rest < 0)
    {
      rest += 86400;
      --days;
    }
    const long long z = days + 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const long long doe = z - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long d = doy - (153 * mp + 2) / 5 + 1;
    const long long m = mp < 10 ? mp + 3 : mp - 9;
    const long long y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char b[48];
    std::snprintf(b, sizeof b, "%04lld-%02lld-%02lldT%02lld:%02lld:%02lldZ", y, m, d, rest / 3600, rest / 60 % 60,
                  rest % 60);
    return b;
  }

  std::string creationDate()
  {
    long long t = static_cast<long long>(std::time(nullptr));
    if (const char* sde = std::getenv("SOURCE_DATE_EPOCH"); sde && *sde)
    {
      long long v = 0;
      const char* e = sde + std::char_traits<char>::length(sde);
      // Up to 9999-12-31T23:59:59Z, the last date RFC 3339 can spell.
      if (const auto [p, ec] = std::from_chars(sde, e, v); ec == std::errc() && p == e && v >= 0 && v <= 253402300799LL)
        t = v;
    }
    return utcDate(t);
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
                       "class, the resolution, the isobaric kit call, the tag-end K/R share (tag_end_kr_share) "
                       "and the SILAC call (silac) are in the TSV report (-qc_out <name>.tsv).";
    const bool full = std::any_of(runs.begin(), runs.end(), [](const Run& r) { return r.full_report; });
    if (full) desc = "Run QC by FASTag " + version +
        ". FASTAG:0000001 contains the full FASTag report. Columns 2 through 6 are section, key, value, n and description.";
    bool phase2_desc = false;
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
      // A subsampled run without MS2 still has its MS1 injection times (phase 2).
      const bool ms1_injection = run.facts && std::any_of(run.facts->begin(), run.facts->end(), [](const auto& f) {
        return f.valid && f.ms_level == 1 && std::isfinite(f.injection_time);
      });
      if (!counts_out && !charges_out && !ms1_injection)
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
                " spectra read): its spectrum counts are left out and its charge metrics cover the spectra read" +
                (run.facts ? std::string("; so do its distributions, and its run-wide counts, times, rates and "
                                         "per-scan tables are left out.")
                           : std::string("."));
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
      if (run.facts)
      {
        phase2(w, run, subsampled);
        phase2_desc = true;
      }
      if (run.full_report)
      {
        metricOpen(w, {"FASTAG:0000001", "FASTag run report", "Full run, QC and monitoring rows as text."});
        w.key("value");
        w.open('{');
        using Row = Digest::Row;
        const auto column = [&](const char* id, std::string Row::*field) {
          w.key(id);
          w.open('[');
          for (const auto& row : rows) w.str(nullptr, row.*field);
          w.close(']');
        };
        column("FASTAG:0000002", &Row::section);
        column("FASTAG:0000003", &Row::key);
        column("FASTAG:0000004", &Row::value);
        column("FASTAG:0000005", &Row::n);
        column("FASTAG:0000006", &Row::description);
        w.close('}');
        w.close('}');
      }
      w.close(']');
      w.close('}');
    }
    if (phase2_desc)
      desc += " Quantiles are by nearest rank (Q_k = the sorted value at rank ceil(k n / 4)); sigma is the sample "
              "standard deviation (n - 1); outliers are the values below Q1 - 1.5 IQR or above Q3 + 1.5 IQR "
              "(Tukey), ascending. MS2 peak density is the number of peaks of each MS2 as read, its TIC their "
              "summed finite intensity, empty MS2 those whose every intensity is 0. MS2 signal-to-noise: per MS2 "
              "with a peak of intensity > 0, its highest intensity divided by the median of its intensities > 0 "
              "(the median as noise estimator). Precursor intensity > 0 and isolation window width (lower + upper "
              "offset) > 0 of each MS2's first precursor, as the input states them. Distinct precursor m/z: every "
              "stated selected ion m/z of the MS2 (not an isolation target standing in for a missing one), "
              "rounded half up to 2 decimals as a binary double, as the CV term defines it. Scan times: those "
              "stated (>= 0). Run duration: the last minus the first scan time. MS2 frequency: the MS2 per second "
              "in each of four equal parts of that span (\"equal parts of subsequent RT\"); MS2 quantile RT "
              "fraction: the time from the first MS2 to the nearest-rank quartile MS2 and on to the last, each "
              "over the run duration. Ion current, from the peaks of every spectrum as read (a Thermo .raw: "
              "the vendor's centroids): a spectrum's TIC is its summed finite intensity, its base peak the highest; "
              "the areas under the TIC (MS1, MS2, every level as one chromatogram) are trapezoids over time; the "
              "base peak maximum covers every spectrum, with or without a time; the retention time quantiles of "
              "MS:4000156 and the time ranges of MS:4000203 are the four equal parts of the run's span (the area of "
              "the TIC curve, linear between spectra, inside each; the highest base peak of the spectra in each); "
              "half-TIC: the fewest peaks, most intense first, whose intensities reach half the TIC, over all the "
              "spectrum's peaks, for every spectrum with a TIC > 0. Ion injection time (ms) as "
              "the input states it for the first scan of each spectrum (mzML MS:1000927, the Thermo trailer); "
              "MS1 cycle time: the median time between consecutive MS1 scans.";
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
    if (full)
    {
      // Self-contained local terms, never assigned a PSI-MS accession.
      std::string obo = "format-version: 1.2\ndata-version: 1.0\nontology: fastag\n\n"
                        "[Term]\nid: FASTAG:0000001\nname: FASTag run report\n"
                        "def: \"Full run, QC and monitoring rows as text.\" []\nis_a: MS:4000005 ! table\n";
      for (int j = 2; j <= 6; ++j) obo += "relationship: has_column FASTAG:000000" + std::to_string(j) + "\n";
      int j = 2;
      for (const char* name : {"section", "key", "value", "n", "description"})
        obo += "\n[Term]\nid: FASTAG:000000" + std::to_string(j++) + "\nname: FASTag " + name +
               "\nrelationship: has_value_type xsd:string\n";
      w.key(nullptr);
      w.open('{');
      w.str("name", "FASTag QC vocabulary");
      w.str("uri", "data:text/plain;charset=utf-8," + encodePath(obo));
      w.str("version", "1.0");
      w.close('}');
    }
    w.close(']');
    w.close('}');
    w.close('}');
    w.out += '\n';
    return w.out;
  }
}
