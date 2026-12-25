// Run QC report (FASTag 1.16, -qc_out); see RunQC.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "RunQC.h"

#include <OpenMS/ANALYSIS/QUANTITATION/ItraqEightPlexQuantitationMethod.h>
#include <OpenMS/ANALYSIS/QUANTITATION/ItraqFourPlexQuantitationMethod.h>
#include <OpenMS/ANALYSIS/QUANTITATION/TMTEighteenPlexQuantitationMethod.h>
#include <OpenMS/ANALYSIS/QUANTITATION/TMTElevenPlexQuantitationMethod.h>
#include <OpenMS/ANALYSIS/QUANTITATION/TMTSixPlexQuantitationMethod.h>
#include <OpenMS/ANALYSIS/QUANTITATION/TMTSixteenPlexQuantitationMethod.h>
#include <OpenMS/ANALYSIS/QUANTITATION/TMTTenPlexQuantitationMethod.h>
#include <OpenMS/CONCEPT/Constants.h>
#include <OpenMS/DATASTRUCTURES/DateTime.h>
#include <OpenMS/IONMOBILITY/IMTypes.h>
#include <OpenMS/KERNEL/PeakTypeEstimator.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>

#include <algorithm>
#include <bit>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <utility>

using namespace OpenMS;

namespace FASTag::RunQC
{
  namespace
  {
    std::string lower(std::string_view s)
    {
      std::string r(s);
      for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      return r;
    }

    /// A positive, finite number from a meta value of any type; NaN otherwise.
    double positiveMeta(const MetaInfoInterface& s, const char* name)
    {
      if (!s.metaValueExists(name)) return std::numeric_limits<double>::quiet_NaN();
      const DataValue& v = s.getMetaValue(name);
      double d = std::numeric_limits<double>::quiet_NaN();
      if (v.valueType() == DataValue::STRING_VALUE)
      {
        const std::string t = v.toString();
        char* end = nullptr;
        d = std::strtod(t.c_str(), &end);
        if (end == t.c_str()) d = std::numeric_limits<double>::quiet_NaN();
      }
      else if (v.valueType() == DataValue::DOUBLE_VALUE || v.valueType() == DataValue::INT_VALUE)
        d = static_cast<double>(v);
      return std::isfinite(d) && d > 0 ? d : std::numeric_limits<double>::quiet_NaN();
    }

    double median(std::vector<double> v)
    {
      if (v.empty()) return std::numeric_limits<double>::quiet_NaN();
      const std::size_t m = v.size() / 2;
      std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(m), v.end());
      const double hi = v[m];
      if (v.size() % 2) return hi;
      const double lo = *std::max_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(m));
      return (lo + hi) / 2.0;
    }

    /// A share with four decimals; "" when the denominator is 0.
    std::string share(std::uint64_t a, std::uint64_t b)
    {
      if (b == 0) return {};
      char buf[32];
      std::snprintf(buf, sizeof buf, "%.4f", static_cast<double>(a) / static_cast<double>(b));
      return buf;
    }

    std::string whole(double v)
    {
      if (!std::isfinite(v)) return "n/a";
      char buf[32];
      std::snprintf(buf, sizeof buf, "%.0f", v);
      return buf;
    }

    const char* assessName(Assess a)
    {
      switch (a)
      {
        case Assess::OK: return "assessable";
        case Assess::ION_TRAP: return "ion_trap_ms2";
        case Assess::LOW_MASS_CUTOFF: return "low_mass_cutoff";
        case Assess::NO_PEAKS: return "no_peaks";
      }
      return "?";
    }

    const char* sourceName(Source s)
    {
      switch (s)
      {
        case Source::FILTER: return "filter";
        case Source::CONFIG: return "config";
        case Source::RUN: return "run";
        case Source::NONE: return "none";
      }
      return "?";
    }

    constexpr double BIN_WIDTH = 1.0005079;
    constexpr double H2O = 18.0105646863;
    constexpr double NH3 = 17.0265491015;
    constexpr double C13 = 1.0033548378;

    /// Immonium (and related) ions removed before the cosine (m/z, 1+).
    constexpr std::array<double, 24> IMMONIUM = {
        30.0338,  44.0495,  60.0444,  70.0651,  72.0808,  74.0600,  76.0215,  84.0808,
        86.0964,  87.0553,  88.0393,  101.0709, 101.1073, 102.0550, 104.0528, 110.0713,
        112.0869, 120.0478, 120.0808, 129.1022, 129.1135, 133.0430, 136.0757, 159.0917};
  }

  // ---- analyser classes ----------------------------------------------------

  const char* analyzerName(Analyzer a)
  {
    switch (a)
    {
      case Analyzer::ITMS: return "ITMS";
      case Analyzer::FTMS: return "FTMS";
      case Analyzer::TOF: return "TOF";
      case Analyzer::OTHER: return "other";
      case Analyzer::UNKNOWN: return "unknown";
    }
    return "unknown";
  }

  Analyzer analyzerFromFilter(std::string_view filter)
  {
    std::size_t b = 0;
    while (b < filter.size() && std::isspace(static_cast<unsigned char>(filter[b]))) ++b;
    std::size_t e = b;
    while (e < filter.size() && !std::isspace(static_cast<unsigned char>(filter[e]))) ++e;
    const std::string tok = lower(filter.substr(b, e - b));
    if (tok == "ftms") return Analyzer::FTMS;
    if (tok == "itms") return Analyzer::ITMS;
    if (tok == "tofms" || tok == "astms") return Analyzer::TOF;
    if (tok.size() > 2 && tok.compare(tok.size() - 2, 2, "ms") == 0) return Analyzer::OTHER;
    return Analyzer::UNKNOWN;
  }

  Analyzer analyzerFromName(std::string_view name)
  {
    const std::string n = lower(name);
    if (n.empty()) return Analyzer::UNKNOWN;
    if (n.find("orbitrap") != std::string::npos || n.find("fourier transform") != std::string::npos
        || n.find("cyclotron") != std::string::npos || n.find("ft-icr") != std::string::npos)
      return Analyzer::FTMS;
    if (n.find("ion trap") != std::string::npos || n.find("iontrap") != std::string::npos) return Analyzer::ITMS;
    if (n.find("time-of-flight") != std::string::npos || n.find("time of flight") != std::string::npos
        || n == "tof" || n.find("astral") != std::string::npos)
      return Analyzer::TOF;
    return Analyzer::OTHER;
  }

  Analyzer analyzerFromType(MassAnalyzer::AnalyzerType t)
  {
    using T = MassAnalyzer::AnalyzerType;
    switch (t)
    {
      case T::ANALYZERNULL:
      case T::SIZE_OF_ANALYZERTYPE: return Analyzer::UNKNOWN;
      case T::PAULIONTRAP:
      case T::RADIALEJECTIONLINEARIONTRAP:
      case T::AXIALEJECTIONLINEARIONTRAP:
      case T::IT:
      case T::LIT: return Analyzer::ITMS;
      case T::FOURIERTRANSFORM:
      case T::ORBITRAP:
      case T::CYCLOTRON: return Analyzer::FTMS;
      case T::TOF: return Analyzer::TOF;
      default: return Analyzer::OTHER;
    }
  }

  ScanFacts factsOf(const MSSpectrum& s, const InstrumentMap& map)
  {
    ScanFacts f;
    f.valid = true;
    f.ms_level = static_cast<std::uint8_t>(std::min<UInt>(s.getMSLevel(), 255));
    f.rt = s.getRT();
    f.type = s.getType() == SpectrumSettings::SpectrumType::CENTROID ? 1
             : s.getType() == SpectrumSettings::SpectrumType::PROFILE ? 2 : 0;
    const auto& pcs = s.getPrecursors();
    f.n_precursors = static_cast<std::uint16_t>(std::min<std::size_t>(pcs.size(), 65535));
    if (!pcs.empty())
    {
      f.charge = static_cast<std::int16_t>(std::clamp(pcs.front().getCharge(), 0, 32767));
      f.precursor_mz = pcs.front().getMZ();
    }
    if (s.getDriftTimeUnit() == DriftTimeUnit::VSSC && s.getDriftTime() != IMTypes::DRIFTTIME_NOT_SET)
      f.im = static_cast<float>(s.getDriftTime());
    if (s.getDriftTimeUnit() == DriftTimeUnit::FAIMS_COMPENSATION_VOLTAGE &&
        s.getDriftTime() != IMTypes::DRIFTTIME_NOT_SET)
      f.faims_cv = static_cast<float>(s.getDriftTime());
    const auto& wins = s.getInstrumentSettings().getScanWindows();
    for (const auto& w : wins)
      if (std::isfinite(w.begin) && (std::isnan(f.scan_low) || w.begin < f.scan_low))
        f.scan_low = static_cast<float>(w.begin);
    double r = positiveMeta(s, "mass resolving power");
    if (std::isnan(r)) r = positiveMeta(s, "mass resolution");
    if (std::isfinite(r)) f.stated_resolution = static_cast<float>(r);
    if (!pcs.empty())
    {
      const Precursor& p = pcs.front();
      if (std::isfinite(p.getIntensity()) && p.getIntensity() > 0) f.precursor_intensity = p.getIntensity();
      const double w = p.getIsolationWindowLowerOffset() + p.getIsolationWindowUpperOffset();
      if (std::isfinite(w) && w > 0) f.isolation_width = static_cast<float>(w);
    }
    {
      double it = std::numeric_limits<double>::quiet_NaN();
      for (const char* key : {"MS:1000927", "ion injection time"})
      {
        if (std::isnan(it)) it = positiveMeta(s, key);
        if (std::isnan(it) && !s.getAcquisitionInfo().empty()) it = positiveMeta(*s.getAcquisitionInfo().begin(), key);
      }
      if (std::isfinite(it)) f.injection_time = static_cast<float>(it);
    }

    if (s.metaValueExists("filter string"))
    {
      const Analyzer a = analyzerFromFilter(std::string(s.getMetaValue("filter string").toString()));
      if (a != Analyzer::UNKNOWN)
      {
        f.analyzer = a;
        f.source = Source::FILTER;
        return f;
      }
    }
    for (const auto& acq : s.getAcquisitionInfo())
    {
      if (!acq.metaValueExists("instrument_configuration_ref")) continue;
      const auto it = map.by_config.find(std::string(acq.getMetaValue("instrument_configuration_ref").toString()));
      if (it != map.by_config.end() && it->second != Analyzer::UNKNOWN)
      {
        f.analyzer = it->second;
        f.source = Source::CONFIG;
        return f;
      }
      break;
    }
    if (const auto it = map.by_config.find(map.default_config);
        it != map.by_config.end() && it->second != Analyzer::UNKNOWN)
    {
      f.analyzer = it->second;
      f.source = Source::RUN;
    }
    else if (map.run_default != Analyzer::UNKNOWN)
    {
      f.analyzer = map.run_default;
      f.source = Source::RUN;
    }
    return f;
  }

  bool isIonTrap(const MSSpectrum& s, const InstrumentMap& map)
  {
    return factsOf(s, map).analyzer == Analyzer::ITMS;
  }

  Analyzer lastAnalyzerOf(const Instrument& ins)
  {
    Analyzer a = Analyzer::UNKNOWN;
    Int order = std::numeric_limits<Int>::min();
    for (const MassAnalyzer& m : ins.getMassAnalyzers())
      if (m.getOrder() >= order)
      {
        order = m.getOrder();
        a = analyzerFromType(m.getType());
      }
    return a;
  }

  // ---- resolution ----------------------------------------------------------

  std::vector<ResolutionPoint> measureResolution(const MSSpectrum& profile, const ResolutionRules& rules)
  {
    std::vector<ResolutionPoint> out;
    if (profile.size() < 5) return out;
    MSSpectrum in = profile;
    in.sortByPosition();
    in.setType(SpectrumSettings::SpectrumType::PROFILE);
    std::vector<double> pos;
    pos.reserve(in.size());
    for (const auto& p : in)
      if (p.getIntensity() > 0 && std::isfinite(p.getIntensity())) pos.push_back(p.getIntensity());
    if (pos.size() < 5) return out;
    const double background = median(std::move(pos));

    PeakPickerHiRes pp;
    Param par = pp.getParameters();
    par.setValue("report_FWHM", "true");
    par.setValue("report_FWHM_unit", "absolute");
    par.setValue("signal_to_noise", 0.0);
    pp.setParameters(par);
    MSSpectrum picked;
    pp.pick(in, picked);
    const MSSpectrum::FloatDataArray* fw = nullptr;
    for (const auto& a : picked.getFloatDataArrays())
      if (a.getName() == "FWHM") fw = &a;
    if (!fw || fw->size() != picked.size()) return out;

    struct Cand { double mz, fwhm, apex; };
    std::vector<Cand> pass;
    for (std::size_t k = 0; k < picked.size(); ++k)
    {
      const double mz = picked[k].getMZ(), w = (*fw)[k], apex = picked[k].getIntensity();
      if (!std::isfinite(w) || w <= 0 || !std::isfinite(mz) || mz <= 0) continue;
      if (!(apex >= rules.min_signal_to_background * background)) continue;
      // Points with signal inside the FWHM: an undersampled peak has too few.
      const auto lo = in.MZBegin(mz - w / 2), hi = in.MZEnd(mz + w / 2);
      int points = 0;
      for (auto it = lo; it != hi; ++it)
        if (it->getIntensity() > 0) ++points;
      if (points < rules.min_points) continue;
      // Isolated: no comparable neighbour within isolation_fwhm FWHM.
      bool isolated = true;
      for (std::size_t j = k; j-- > 0 && mz - picked[j].getMZ() <= rules.isolation_fwhm * w;)
        if (picked[j].getIntensity() >= rules.neighbour_share * apex) { isolated = false; break; }
      for (std::size_t j = k + 1; isolated && j < picked.size() && picked[j].getMZ() - mz <= rules.isolation_fwhm * w; ++j)
        if (picked[j].getIntensity() >= rules.neighbour_share * apex) isolated = false;
      if (!isolated) continue;
      pass.push_back({mz, w, apex});
    }
    std::sort(pass.begin(), pass.end(), [](const Cand& a, const Cand& b) {
      return a.apex != b.apex ? a.apex > b.apex : a.mz < b.mz;
    });
    if (pass.size() > rules.max_peaks) pass.resize(rules.max_peaks);
    std::sort(pass.begin(), pass.end(), [](const Cand& a, const Cand& b) { return a.mz < b.mz; });
    for (const Cand& c : pass) out.push_back({c.mz, c.mz / c.fwhm});
    return out;
  }

  std::size_t bandOf(double mz)
  {
    std::size_t b = 0;
    while (b + 1 < BAND_LOW.size() && mz >= BAND_LOW[b + 1]) ++b;
    return b;
  }

  std::string bandName(std::size_t b)
  {
    const auto i = [](double v) { return std::to_string(static_cast<long>(v)); };
    if (b + 1 >= BAND_LOW.size()) return "mz" + i(BAND_LOW.back()) + "+";
    return "mz" + i(BAND_LOW[b]) + "-" + i(BAND_LOW[b + 1]);
  }

  std::vector<std::size_t> profileSamples(const std::vector<ScanFacts>& facts, std::size_t per_class,
                                          bool include_centroid)
  {
    std::map<std::pair<int, int>, std::vector<std::size_t>> by_class;
    for (std::size_t i = 0; i < facts.size(); ++i)
    {
      const ScanFacts& f = facts[i];
      if (!f.valid || (f.type == 1 && !include_centroid) || f.ms_level == 0) continue;
      by_class[{static_cast<int>(f.analyzer), f.ms_level}].push_back(i);
    }
    std::vector<std::size_t> out;
    for (const auto& [k, idx] : by_class)
    {
      const std::size_t g = idx.size();
      if (g <= per_class)
      {
        out.insert(out.end(), idx.begin(), idx.end());
        continue;
      }
      for (std::size_t j = 0; j < per_class; ++j)
        out.push_back(idx[static_cast<std::size_t>((static_cast<double>(j) + 0.5) * static_cast<double>(g)
                                                   / static_cast<double>(per_class))]);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
  }

  // ---- isobaric reporters --------------------------------------------------

  ReporterTable::ReporterTable()
  {
    std::vector<std::unique_ptr<IsobaricQuantitationMethod>> methods;
    methods.emplace_back(std::make_unique<TMTSixPlexQuantitationMethod>());
    methods.emplace_back(std::make_unique<TMTTenPlexQuantitationMethod>());
    methods.emplace_back(std::make_unique<TMTElevenPlexQuantitationMethod>());
    methods.emplace_back(std::make_unique<TMTSixteenPlexQuantitationMethod>());
    methods.emplace_back(std::make_unique<TMTEighteenPlexQuantitationMethod>());
    methods.emplace_back(std::make_unique<ItraqFourPlexQuantitationMethod>());
    methods.emplace_back(std::make_unique<ItraqEightPlexQuantitationMethod>());
    family_low = {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
    family_high = {0.0, 0.0};
    for (const auto& m : methods)
    {
      Kit kit;
      kit.name = m->getMethodName();
      kit.family = kit.name.rfind("itraq", 0) == 0 ? 1 : 0;
      // The label: TMT 6/10/11 carry TMT (229.16), TMTpro 16/18 and iTRAQ8
      // 304.2 (Digest's TMTpro key), iTRAQ4 its own (144.10).
      const char* lab = kit.name == "itraq4plex"                             ? "iTRAQ4"
                        : kit.name == "itraq8plex" || kit.name == "tmt16plex" || kit.name == "tmt18plex" ? "TMTpro"
                                                                                                        : "TMT";
      const auto& keys = Digest::labelKeys();
      for (std::size_t l = 0; l < keys.size(); ++l)
        if (std::string_view(keys[l].name) == lab) kit.label = static_cast<std::uint8_t>(l);
      for (const auto& ch : m->getChannelInformation())
      {
        const double c = ch.center;
        std::size_t k = 0;
        while (k < mz.size() && std::fabs(mz[k] - c) > 1e-4) ++k;
        if (k == mz.size())
        {
          mz.push_back(c);
          label.push_back(ch.name);
          family.push_back(kit.family);
        }
        else
          label[k] = ch.name;  // the larger kit's (later) name: 127N rather than 127
        kit.channels |= 1u << k;
        family_mask[kit.family] |= 1u << k;
        family_low[kit.family] = std::min(family_low[kit.family], c);
        family_high[kit.family] = std::max(family_high[kit.family], c);
      }
      kit.patterns = {kit.channels};
      kits.push_back(std::move(kit));
    }
    // TMT 6-plex has two reagent generations with different 127/129 channels.
    // OpenMS's TMTSixPlexQuantitationMethod has only the current one
    // (127N 127.124760, 129N 129.131468; MSnbase TMT6b). The original reagent
    // (Dayon et al., Anal. Chem. 2008; MSnbase TMT6, e.g. PXD000001) carries
    // 127C and 129C, 13C rather than 15N: 127.131079 and 129.137787 in MSnbase,
    // 127.131081 and 129.137790 in OpenMS's TMTTenPlexQuantitationMethod. Those
    // are already channels here (from TMT10), so the second pattern only
    // reuses existing bits.
    for (auto& kit : kits)
    {
      if (kit.name != "tmt6plex") continue;
      std::uint32_t orig = 0;
      for (const double c : {126.127725, 127.131081, 128.134433, 129.137790, 130.141141, 131.138176})
      {
        std::size_t k = 0;
        while (k < mz.size() && std::fabs(mz[k] - c) > 1e-4) ++k;
        if (k == mz.size()) throw std::logic_error("ReporterTable: original TMT6 channel not in the TMT10 table");
        orig |= 1u << k;
        family_low[kit.family] = std::min(family_low[kit.family], c);
        family_high[kit.family] = std::max(family_high[kit.family], c);
      }
      family_mask[kit.family] |= orig;
      kit.patterns.push_back(orig);
      kit.channels |= orig;
    }
  }

  const char* ReporterTable::familyName(std::size_t f) { return f == 0 ? "TMT" : "iTRAQ"; }

  std::uint32_t reportersSeen(const MSSpectrum& s, const ReporterTable& t)
  {
    std::vector<double> pos;
    pos.reserve(s.size());
    for (const auto& p : s)
      if (p.getIntensity() > 0 && std::isfinite(p.getIntensity())) pos.push_back(p.getIntensity());
    if (pos.empty()) return 0;
    const double bg = median(std::move(pos));
    const double lo = std::min(t.family_low[0], t.family_low[1]) - 1.0;
    const double hi = std::max(t.family_high[0], t.family_high[1]) + 1.0;
    std::vector<double> best(t.mz.size(), 0.0);
    for (const auto& p : s)
    {
      const double m = p.getMZ();
      if (m < lo || m > hi || !(p.getIntensity() > 0)) continue;
      for (std::size_t c = 0; c < t.mz.size(); ++c)
        if (std::fabs(m - t.mz[c]) <= t.mz[c] * REPORTER_TOL_PPM * 1e-6)
          best[c] = std::max(best[c], static_cast<double>(p.getIntensity()));
    }
    std::uint32_t mask = 0;
    for (std::size_t c = 0; c < t.mz.size(); ++c)
      if (best[c] > 0 && best[c] >= REPORTER_MIN_SB * bg) mask |= 1u << c;
    return mask;
  }

  Assess assessReporters(const ScanFacts& f, double lowest_peak, const ReporterTable& t, std::size_t family)
  {
    if (!std::isfinite(lowest_peak)) return Assess::NO_PEAKS;
    const double low = std::isfinite(f.scan_low) ? static_cast<double>(f.scan_low) : lowest_peak;
    if (low > t.family_low[family] - 0.5) return Assess::LOW_MASS_CUTOFF;
    if (f.analyzer == Analyzer::ITMS) return Assess::ION_TRAP;
    return Assess::OK;
  }

  void ReporterTally::merge(const ReporterTally& o)
  {
    for (std::size_t f = 0; f < FAMILY_COUNT; ++f)
      for (std::size_t a = 0; a < ASSESS_COUNT; ++a) by_assess[f][a] += o.by_assess[f][a];
    if (seen.size() < o.seen.size()) seen.resize(o.seen.size(), 0);
    for (std::size_t c = 0; c < o.seen.size(); ++c) seen[c] += o.seen[c];
  }

  ReporterCall callReporters(const ReporterTally& t, const ReporterTable& table, std::uint64_t n_ms3)
  {
    ReporterCall call;
    std::array<std::string, FAMILY_COUNT> state, reason;
    for (std::size_t f = 0; f < FAMILY_COUNT; ++f)
    {
      const auto& by = t.by_assess[f];
      const std::uint64_t ok = by[static_cast<std::size_t>(Assess::OK)];
      std::uint64_t total = 0;
      for (const auto v : by) total += v;
      for (std::size_t c = 0; c < table.mz.size(); ++c)
        if (table.family[c] == f && ok > 0 && c < t.seen.size()
            && static_cast<double>(t.seen[c]) >= REPORTER_MIN_SHARE * static_cast<double>(ok))
          call.observed[f] |= 1u << c;
      if (ok < REPORTER_MIN_ASSESSABLE)
      {
        state[f] = "not_assessable";
        if (total == 0) reason[f] = "no_ms2";
        else
        {
          // The most frequent reason, the first of equals.
          std::size_t worst = 0;
          for (std::size_t a = 1; a < ASSESS_COUNT; ++a)
            if (by[a] > 0 && (worst == 0 || by[a] > by[worst])) worst = a;
          reason[f] = worst == 0 || by[worst] < ok ? "too_few_assessable_ms2" : assessName(static_cast<Assess>(worst));
        }
        continue;
      }
      const bool present = static_cast<std::size_t>(std::popcount(call.observed[f])) >= REPORTER_MIN_CHANNELS;
      if (!present && n_ms3 > 0)
      {
        state[f] = "not_assessable";
        reason[f] = "sps_ms3_not_read";
        continue;
      }
      state[f] = present ? "present" : "absent";
    }
    for (const auto& kit : table.kits)
    {
      KitCall kc;
      const std::size_t f = kit.family;
      if (state[f] == "not_assessable") kc = {"not_assessable", reason[f]};
      else if (state[f] == "present" && std::any_of(kit.patterns.begin(), kit.patterns.end(), [&](std::uint32_t p) {
                 return (call.observed[f] & ~p) == 0;
               }))
        kc = {"present", "-"};
      else kc = {"absent", "-"};
      if (kc.state == "present") call.compatible.push_back(kit.name);
      call.kits.push_back(kc);
    }
    return call;
  }

  LabelEvidence labelEvidence(const Digest::TerminusCounter& tc, const Digest::DigestSettings& s)
  {
    LabelEvidence ev;
    ev.counted = true;
    ev.tags = tc.tags;
    const Digest::LabelCall c = Digest::labelCall(tc, s);
    ev.called = c.called;
    ev.reason = c.reason;
    ev.da_tagged = Digest::reportSettings(s, tc).da_tagged;
    const auto& keys = Digest::labelKeys();
    for (std::size_t l = 0; l < keys.size(); ++l)
    {
      ev.ends[l] = tc.lab_n[l] + tc.lab_c[l];
      ev.background[l] = tc.lab_bg_n[l] + tc.lab_bg_c[l];
      ev.passed[l] = std::find(c.labels.begin(), c.labels.end(), keys[l].name) != c.labels.end();
      ev.names[l] = Digest::labelCallName(l, s);
    }
    return ev;
  }

  CleavageEvidence cleavageEvidence(const Digest::TerminusCounter& tc, const Digest::DigestSettings& s)
  {
    CleavageEvidence ev;
    ev.counted = true;
    ev.tags = tc.tags;
    ev.ends = tc.tot();
    const Digest::DigestSettings rs = Digest::reportSettings(s, tc);  // the -digest_out no-call rule
    ev.low_resolution = rs.low_resolution;
    ev.da_tagged = rs.da_tagged;
    // The K and R keys (labelled K and Arg10 included), as Digest::krShare() sums them.
    const auto& keys = Digest::residueKeys();
    for (int k = 0; k < Digest::NUM_KEYS; ++k)
      if (keys[k].name[0] == 'K' || keys[k].name[0] == 'R') ev.kr_ends += tc.res(k);
    return ev;
  }

  KitDecision decideKit(const ReporterCall& call, const ReporterTable& table, const LabelEvidence& ev)
  {
    KitDecision d;
    std::array<bool, FAMILY_COUNT> present{}, assessed{};
    for (std::size_t k = 0; k < table.kits.size() && k < call.kits.size(); ++k)
    {
      if (call.kits[k].state == "present") present[table.kits[k].family] = true;
      if (call.kits[k].state != "not_assessable") assessed[table.kits[k].family] = true;
    }
    if (std::none_of(present.begin(), present.end(), [](bool b) { return b; }))
    {
      // none: a family was assessed and found absent; not_assessable: none could be.
      d.kit = std::any_of(assessed.begin(), assessed.end(), [](bool b) { return b; }) ? "none" : "not_assessable";
      return d;
    }
    // The smallest compatible kit per (family, label), in table order.
    std::vector<std::size_t> cand;
    for (std::size_t k = 0; k < table.kits.size() && k < call.kits.size(); ++k)
    {
      if (call.kits[k].state != "present") continue;
      const auto& kit = table.kits[k];
      const bool have = std::any_of(cand.begin(), cand.end(), [&](std::size_t j) {
        return table.kits[j].family == kit.family && table.kits[j].label == kit.label;
      });
      if (!have) cand.push_back(k);
    }
    // The labels of the present families that passed the label call.
    std::array<bool, Digest::NUM_LABELS> relevant{};
    for (const auto& kit : table.kits)
      if (present[kit.family]) relevant[kit.label] = true;
    std::vector<std::size_t> passed;
    if (ev.counted && ev.called)
      for (std::size_t l = 0; l < relevant.size(); ++l)
        if (relevant[l] && ev.passed[l]) passed.push_back(l);
    if (!ev.counted) d.why = "not_counted";
    else if (!ev.called) d.why = ev.reason.empty() ? "few_tags" : ev.reason;
    else if (passed.empty()) d.why = "no_label";
    else if (passed.size() > 1) d.why = "several_labels";
    else
    {
      std::vector<std::size_t> mine;
      for (const std::size_t k : cand)
        if (table.kits[k].label == passed.front()) mine.push_back(k);
      if (mine.size() == 1)
      {
        d.kit = table.kits[mine.front()].name;
        d.evidence = "label_mass";
        d.candidates = {d.kit};
        d.label = static_cast<int>(passed.front());
        return d;
      }
      if (mine.empty())
      {
        // The label mass and the channels disagree: a run cannot be both, so
        // report both pieces of evidence and call no kit.
        d.why = "label_conflict";
        d.kit = "conflict";
        d.evidence = "label_conflict";
        d.label = static_cast<int>(passed.front());
        for (const std::size_t k : cand) d.candidates.push_back(table.kits[k].name);
        return d;
      }
      d.why = "several_labels";
    }
    d.evidence = "reporters_only";
    for (const std::size_t k : cand) d.candidates.push_back(table.kits[k].name);
    d.kit = d.candidates.size() == 1 ? d.candidates.front() : "ambiguous";
    return d;
  }

  // ---- redundancy ----------------------------------------------------------

  Fingerprint fingerprint(const MSSpectrum& s, double precursor_mz, int charge, const ReporterTable& table,
                          double tol, bool tol_ppm, std::size_t top_peaks)
  {
    const double H = Constants::PROTON_MASS_U;
    std::vector<double> remove(table.mz.begin(), table.mz.end());
    remove.insert(remove.end(), IMMONIUM.begin(), IMMONIUM.end());
    if (precursor_mz > 0)
    {
      const std::vector<int> zs = charge > 0 ? std::vector<int>{charge} : std::vector<int>{2, 3};
      for (const int z : zs)
      {
        const double M = (precursor_mz - H) * z;
        for (int zz = 1; zz <= z; ++zz)
        {
          const double m = (M + zz * H) / zz;
          for (const double d : {0.0, -H2O, -NH3, C13}) remove.push_back(m + d / zz);
        }
      }
    }
    std::sort(remove.begin(), remove.end());
    const auto near_removed = [&](double m) {
      const double w = tol_ppm ? m * tol * 1e-6 : tol;
      const auto it = std::lower_bound(remove.begin(), remove.end(), m - w);
      return it != remove.end() && *it <= m + w;
    };
    std::vector<std::pair<double, double>> pk;  // intensity, m/z
    pk.reserve(s.size());
    for (const auto& p : s)
    {
      const double m = p.getMZ(), in = p.getIntensity();
      if (!(in > 0) || !std::isfinite(in) || !std::isfinite(m) || m <= 0) continue;
      if (near_removed(m)) continue;
      pk.emplace_back(in, m);
    }
    std::sort(pk.begin(), pk.end(), [](const auto& a, const auto& b) {
      return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    if (pk.size() > top_peaks) pk.resize(top_peaks);
    std::map<std::uint32_t, double> bins;
    for (const auto& [in, m] : pk) bins[static_cast<std::uint32_t>(std::lround(m / BIN_WIDTH))] += std::sqrt(in);
    double norm = 0;
    for (const auto& [b, w] : bins) norm += w * w;
    norm = std::sqrt(norm);
    Fingerprint fp;
    fp.reserve(bins.size());
    if (norm > 0)
      for (const auto& [b, w] : bins) fp.emplace_back(b, static_cast<float>(w / norm));
    return fp;
  }

  double cosine(const Fingerprint& a, const Fingerprint& b, std::size_t& matched)
  {
    matched = 0;
    double dot = 0;
    for (std::size_t i = 0, j = 0; i < a.size() && j < b.size();)
    {
      if (a[i].first < b[j].first) ++i;
      else if (b[j].first < a[i].first) ++j;
      else
      {
        dot += static_cast<double>(a[i].second) * static_cast<double>(b[j].second);
        ++matched;
        ++i;
        ++j;
      }
    }
    return dot;
  }

  RedundancyResult cluster(const std::vector<RedundancyRecord>& recs, const RedundancyRules& R, bool by_tag)
  {
    RedundancyResult res;
    const std::size_t n = recs.size();
    res.spectra = n;
    res.cluster_of.assign(n, 0);
    // Candidate pairs in (charge, m/z, index) order.
    std::vector<std::uint32_t> ord(n);
    std::iota(ord.begin(), ord.end(), 0u);
    std::sort(ord.begin(), ord.end(), [&](std::uint32_t a, std::uint32_t b) {
      const auto& A = recs[a];
      const auto& B = recs[b];
      if (A.charge != B.charge) return A.charge < B.charge;
      if (A.mz != B.mz) return A.mz < B.mz;
      return A.index < B.index;
    });
    struct Edge
    {
      std::uint32_t a, b;
      float sim;
    };
    std::vector<Edge> edges;
    for (std::size_t x = 0; x < n; ++x)
    {
      const RedundancyRecord& A = recs[ord[x]];
      if (by_tag && !A.tagged) continue;
      const double lim = A.mz + A.mz * R.precursor_ppm * 1e-6;
      for (std::size_t y = x + 1; y < n; ++y)
      {
        const RedundancyRecord& B = recs[ord[y]];
        if (B.charge != A.charge || B.mz > lim) break;
        if (by_tag && !B.tagged) continue;
        if (std::fabs(A.rt - B.rt) > R.rt_span) continue;
        const bool ai = std::isnan(A.im), bi = std::isnan(B.im);
        if (ai != bi || (!ai && std::fabs(A.im - B.im) > R.im_window)) continue;
        ++res.pairs_compared;
        float sim = 1.0f;
        if (by_tag)
        {
          if (A.tag != B.tag) continue;
        }
        else
        {
          std::size_t matched = 0;
          const double c = cosine(A.fp, B.fp, matched);
          if (matched < R.min_matched || c < R.min_cosine) continue;
          sim = static_cast<float>(c);
        }
        ++res.links;
        edges.push_back({std::min(ord[x], ord[y]), std::max(ord[x], ord[y]), sim});
      }
    }
    // Linked groups (union-find), each clustered on its own.
    std::vector<std::uint32_t> parent(n);
    std::iota(parent.begin(), parent.end(), 0u);
    const auto find = [&](std::uint32_t v) {
      while (parent[v] != v) v = parent[v] = parent[parent[v]];
      return v;
    };
    for (const Edge& e : edges)
    {
      const std::uint32_t ra = find(e.a), rb = find(e.b);
      if (ra != rb) parent[std::max(ra, rb)] = std::min(ra, rb);
    }
    std::map<std::uint32_t, std::vector<std::uint32_t>> groups;  // root (lowest record) -> members, ascending
    for (std::uint32_t v = 0; v < n; ++v) groups[find(v)].push_back(v);
    std::map<std::uint32_t, std::vector<const Edge*>> group_edges;
    for (const Edge& e : edges) group_edges[find(e.a)].push_back(&e);

    std::uint32_t next_id = 0;
    std::vector<std::uint32_t> local(n, 0);
    for (auto& [root, members] : groups)
    {
      if (members.size() == 1)
      {
        res.cluster_of[members[0]] = next_id++;
        continue;
      }
      std::vector<std::vector<std::uint32_t>> pieces;
      if (members.size() > R.max_component)
      {
        ++res.components_split;
        std::vector<std::uint32_t> by_rt = members;
        std::sort(by_rt.begin(), by_rt.end(), [&](std::uint32_t a, std::uint32_t b) {
          return recs[a].rt != recs[b].rt ? recs[a].rt < recs[b].rt : a < b;
        });
        for (std::size_t k = 0; k < by_rt.size(); k += R.max_component)
        {
          std::vector<std::uint32_t> p(by_rt.begin() + static_cast<std::ptrdiff_t>(k),
                                       by_rt.begin() + static_cast<std::ptrdiff_t>(std::min(by_rt.size(), k + R.max_component)));
          std::sort(p.begin(), p.end());
          pieces.push_back(std::move(p));
        }
      }
      else
        pieces.push_back(members);
      for (const auto& piece : pieces)
      {
        const std::size_t m = piece.size();
        for (std::size_t k = 0; k < m; ++k) local[piece[k]] = static_cast<std::uint32_t>(k) + 1;  // 0 = not here
        std::vector<float> S(m * m, -1.0f);
        for (const Edge* e : group_edges[root])
        {
          const std::uint32_t la = local[e->a], lb = local[e->b];
          if (la == 0 || lb == 0) continue;
          S[(la - 1) * m + (lb - 1)] = S[(lb - 1) * m + (la - 1)] = e->sim;
        }
        std::vector<std::vector<std::uint32_t>> mem(m);
        std::vector<double> rlo(m), rhi(m);
        std::vector<char> alive(m, 1);
        for (std::size_t k = 0; k < m; ++k)
        {
          mem[k] = {static_cast<std::uint32_t>(k)};
          rlo[k] = rhi[k] = recs[piece[k]].rt;
        }
        for (;;)
        {
          float best = -1.0f;
          std::size_t ba = 0, bb = 0;
          for (std::size_t a = 0; a < m; ++a)
          {
            if (!alive[a]) continue;
            for (std::size_t b = a + 1; b < m; ++b)
            {
              if (!alive[b]) continue;
              const float s = S[a * m + b];
              if (s <= best || s < 0) continue;
              if (std::max(rhi[a], rhi[b]) - std::min(rlo[a], rlo[b]) > R.rt_span) continue;
              best = s;
              ba = a;
              bb = b;
            }
          }
          if (best < 0) break;
          for (std::size_t k = 0; k < m; ++k)
          {
            if (!alive[k] || k == ba || k == bb) continue;
            const float s1 = S[ba * m + k], s2 = S[bb * m + k];
            const float v = (s1 < 0 || s2 < 0) ? -1.0f : std::min(s1, s2);
            S[ba * m + k] = S[k * m + ba] = v;
          }
          mem[ba].insert(mem[ba].end(), mem[bb].begin(), mem[bb].end());
          rlo[ba] = std::min(rlo[ba], rlo[bb]);
          rhi[ba] = std::max(rhi[ba], rhi[bb]);
          alive[bb] = 0;
        }
        for (std::size_t a = 0; a < m; ++a)
        {
          if (!alive[a]) continue;
          const std::uint32_t id = next_id++;
          for (const std::uint32_t k : mem[a]) res.cluster_of[piece[k]] = id;
          if (mem[a].size() > 1)
          {
            ++res.clusters;
            res.in_clusters += mem[a].size();
            res.largest = std::max<std::uint64_t>(res.largest, mem[a].size());
          }
        }
        for (const std::uint32_t v : piece) local[v] = 0;
      }
    }
    return res;
  }

  // ---- PSM estimate -----------------------------------------------------------

  PsmCalibration loadPsmCalibration(const std::string& path)
  {
    PsmCalibration c;
    std::ifstream in(path);
    if (!in)
    {
      c.error = "cannot read " + path;
      return c;
    }
    const auto split = [](const std::string& line) {
      std::vector<std::string> f;
      std::size_t a = 0;
      while (true)
      {
        const std::size_t b = line.find('\t', a);
        f.push_back(line.substr(a, b == std::string::npos ? std::string::npos : b - a));
        if (b == std::string::npos) break;
        a = b + 1;
      }
      return f;
    };
    const auto number = [](const std::string& s, double& v) {
      char* end = nullptr;
      v = std::strtod(s.c_str(), &end);
      return !s.empty() && end == s.c_str() + s.size() && std::isfinite(v);
    };
    std::map<std::string, std::size_t> col;
    std::string line;
    const auto failed = [&]() -> PsmCalibration& {
      c.classes.clear();
      return c;
    };
    // Owner decision 2026-12-08 (#322): a table an editor saved with a UTF-8 byte-order mark, or with lines of
    // only spaces or tabs (or CR, VT, FF), is read as the same table without them. Before, it was refused: the BOM
    // made the first line neither a comment nor the header it was, a blank line was read as a header or a row.
    bool first = true;
    while (std::getline(in, line))
    {
      if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
      first = false;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.find_first_not_of(" \t\r\v\f") == std::string::npos) continue;  // empty, or only blanks
      if (line[0] == '#')
      {
        static const std::string V = "# version:";
        if (line.compare(0, V.size(), V) == 0)
        {
          c.version = line.substr(V.size());
          c.version.erase(0, c.version.find_first_not_of(" \t"));
        }
        continue;
      }
      const std::vector<std::string> f = split(line);
      if (col.empty())
      {
        for (std::size_t k = 0; k < f.size(); ++k) col[f[k]] = k;
        for (const char* need : {"class", "p_tagged", "p_untagged", "factor", "validated"})
          if (!col.count(need))
          {
            c.error = path + ": no column " + need;
            return failed();
          }
        if (col.count("p_sparse") != col.count("sparse_peaks"))
        {
          c.error = path + ": p_sparse and sparse_peaks go together (a v2 table has both)";
          return failed();
        }
        if (col.count("p_sparse")) c.model = 2;
        continue;
      }
      PsmCalibrationClass k;
      double validated = -1;
      const auto at = [&](const char* name) -> std::string {
        const std::size_t j = col.at(name);
        return j < f.size() ? f[j] : std::string();
      };
      k.name = at("class");
      bool bad = k.name.empty() || !number(at("p_tagged"), k.p_tagged) || !number(at("p_untagged"), k.p_untagged) ||
                 !number(at("factor"), k.factor) || !number(at("validated"), validated) || k.p_tagged < 0 ||
                 k.p_tagged > 1 || k.p_untagged < 0 || k.p_untagged > 1 || k.factor < 1 ||
                 (validated != 0 && validated != 1);
      if (!bad && c.model == 2)
      {
        // v2: the near-empty bin, and the QC-failure limits ("-" = not checked).
        double sp = 0;
        bad = !number(at("p_sparse"), k.p_sparse) || k.p_sparse < 0 || k.p_sparse > 1 ||
              !number(at("sparse_peaks"), sp) || sp < 1 || sp > 1e6 || sp != std::floor(sp);
        k.sparse_peaks = bad ? 0 : static_cast<std::uint32_t>(sp);
        for (const auto& [name, field] : {std::pair<const char*, double*>{"min_tag_yield", &k.min_tag_yield},
                                          {"min_median_peaks", &k.min_median_peaks},
                                          {"min_ms2_time_span", &k.min_ms2_time_span},
                                          {"min_ms2", &k.min_ms2},
                                          {"max_ms1_ms2", &k.max_ms1_ms2}})
        {
          if (bad || !col.count(name)) continue;
          const std::string v = at(name);
          if (v == "-") continue;
          bad = !number(v, *field) || *field < 0;
        }
      }
      if (bad)
      {
        c.error = path + ": a malformed row: " + line;
        return failed();
      }
      k.validated = validated == 1;
      for (const PsmCalibrationClass& o : c.classes)
        if (o.name == k.name)
        {
          c.error = path + ": class " + k.name + " listed twice";
          return failed();
        }
      c.classes.push_back(k);
    }
    if (c.classes.empty()) c.error = path + ": no class";
    if (c.version.empty() && c.error.empty()) c.error = path + ": no '# version:' line";
    if (!c.error.empty()) return failed();
    return c;
  }

  std::string psmClass(const std::array<std::uint64_t, ANALYZER_COUNT>& by_class, std::uint64_t n,
                       const std::string& model, bool timstof, std::string& why, std::uint64_t* n_class)
  {
    why.clear();
    if (n == 0)
    {
      why = "no_ms2";
      return {};
    }
    std::size_t top = 0;
    for (std::size_t a = 1; a < ANALYZER_COUNT; ++a)
      if (by_class[a] > by_class[top]) top = a;
    if (n_class) *n_class = by_class[top];
    // At least 90 % of the MS2 read in one class (10 * count >= 9 * n, exact in integers).
    if (10 * by_class[top] < 9 * n)
    {
      why = "mixed_ms2_analysers";
      return {};
    }
    std::string lower = model;
    for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const Analyzer a = static_cast<Analyzer>(top);
    std::string cls;
    if (a == Analyzer::FTMS) cls = "FTMS";
    else if (a == Analyzer::ITMS) cls = "ITMS";
    else if (a == Analyzer::TOF && lower.find("astral") == std::string::npos &&
             (timstof || lower.find("timstof") != std::string::npos))
      cls = "timsTOF";
    // A Bruker .d records no analyser for its MS2 (count_ms2_unknown): its class is timsTOF all the same (the
    // v2 held-out study found every timsTOF run n/a, unknown_analyser). Likewise an unknown analyser on a
    // model naming timsTOF (an mzML converted without the analyser).
    else if (a == Analyzer::UNKNOWN && lower.find("astral") == std::string::npos &&
             (timstof || lower.find("timstof") != std::string::npos))
      cls = "timsTOF";
    if (a == Analyzer::UNKNOWN && cls.empty())
    {
      why = "unknown_analyser";
      return {};
    }
    if (cls.empty())
      why = std::string("no_calibration_") +
            (a == Analyzer::TOF && lower.find("astral") != std::string::npos ? "Astral" : analyzerName(a));
    return cls;
  }

  PsmEstimate psmEstimate(const std::array<std::uint64_t, ANALYZER_COUNT>& by_class, std::uint64_t n,
                          std::uint64_t n_tagged, const std::string& model, bool timstof, const PsmCalibration& cal,
                          const PsmRunFacts& facts)
  {
    PsmEstimate e;
    e.model = cal.model;
    if (!cal.error.empty())
    {
      e.why = "calibration";
      return e;
    }
    const std::string cls = psmClass(by_class, n, model, timstof, e.why, &e.n_class);
    if (cls.empty()) return e;
    const auto it = std::find_if(cal.classes.begin(), cal.classes.end(),
                                 [&](const PsmCalibrationClass& k) { return k.name == cls; });
    if (it == cal.classes.end())
    {
      e.why = "no_calibration_" + cls;
      return e;
    }
    e.cls = cls;
    const double tagged = static_cast<double>(std::min(n_tagged, n));
    if (cal.model == 2)
    {
      // Three bins: near-empty MS2 (any tag), then the tagged and untagged rest.
      // Clamped so that no bin is negative for any facts (kimi/vibe #215 r1): near-empty tagged <= tagged,
      // near-empty untagged <= untagged.
      const std::uint64_t n_t = std::min(n_tagged, n);
      const std::uint64_t sparse_tagged = std::min({facts.n_sparse_tagged, facts.n_sparse, n_t});
      const std::uint64_t sparse = sparse_tagged + std::min(std::min(facts.n_sparse, n) - std::min(sparse_tagged,
                                                            std::min(facts.n_sparse, n)), n - n_t);
      e.n_sparse = sparse;
      const double t_rest = tagged - static_cast<double>(sparse_tagged);
      const double u_rest = static_cast<double>(n) - tagged - static_cast<double>(sparse - sparse_tagged);
      e.estimate = static_cast<double>(sparse) * it->p_sparse + t_rest * it->p_tagged + u_rest * it->p_untagged;
      // The QC check: far outside the class's development range (limits from the table; NaN = not checked).
      const auto fmt = [](double v, int digits = 6) {  // significant digits, locale-independent
        char buf[64];
        const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::general, digits);
        return std::string(buf, r.ptr);
      };
      // "a < b" with enough digits that the two differ when they do (kimi #215 r2).
      const auto cmp = [&](double a, const char* op, double b) {
        int d = 6;
        while (d < 17 && fmt(a, d) == fmt(b, d)) ++d;
        return fmt(a, d) + " " + op + " " + fmt(b, d);
      };
      const auto check = [&](bool checked, bool fails, const char* name, const std::string& what) {
        if (checked) e.qc_checked.push_back(name);
        if (!checked || !fails) return;
        e.qc_failure.push_back(name);
        e.qc_detail += (e.qc_detail.empty() ? "" : "; ") + what;
      };
      // The tag yield of the MS2 that are not near-empty: near zero, the run's spectra carry no fragment
      // ladder at all (an empty acquisition), and P(id | untagged) does not hold for them. Every MS2 near-empty:
      // yield 0 (kimi #215 r2). A subsample checks it only on 100 or more such MS2 (a small sample's yield is noise).
      const double rest = static_cast<double>(n - sparse);
      const double ty = rest > 0 ? t_rest / rest : 0.0;
      check(std::isfinite(it->min_tag_yield) && (!facts.subsampled || rest >= 100 || rest == 0),
            ty < it->min_tag_yield, "low_tag_yield",
            rest > 0 ? "tag yield of the MS2 with " + fmt(it->sparse_peaks) + " peaks or more " +
                           cmp(ty, "<", it->min_tag_yield)
                     : "every MS2 has fewer than " + fmt(it->sparse_peaks) + " peaks (tag yield 0 < " +
                           fmt(it->min_tag_yield) + ")");
      check(std::isfinite(it->min_median_peaks) && std::isfinite(facts.median_peaks),
            facts.median_peaks < it->min_median_peaks, "low_peak_density",
            "median MS2 peak count (positive intensity) " + cmp(facts.median_peaks, "<", it->min_median_peaks));
      check(std::isfinite(it->min_ms2_time_span) && std::isfinite(facts.ms2_time_span),
            facts.ms2_time_span < it->min_ms2_time_span, "short_ms2_time_span",
            "MS2 time span (s) " + cmp(facts.ms2_time_span, "<", it->min_ms2_time_span));
      check(!facts.subsampled && std::isfinite(it->min_ms2), static_cast<double>(n) < it->min_ms2, "low_ms2_count",
            "MS2 count " + cmp(static_cast<double>(n), "<", it->min_ms2));
      const double ratio = static_cast<double>(facts.n_ms1) / static_cast<double>(n);
      check(!facts.subsampled && std::isfinite(it->max_ms1_ms2), ratio > it->max_ms1_ms2, "high_ms1_ms2_ratio",
            "MS1 / MS2 " + cmp(ratio, ">", it->max_ms1_ms2));
    }
    else
      e.estimate = tagged * it->p_tagged + (static_cast<double>(n) - tagged) * it->p_untagged;
    e.low = e.estimate / it->factor;
    e.high = e.estimate * it->factor;
    e.fraction = e.estimate / static_cast<double>(n);
    e.validated = it->validated;
    return e;
  }

  // ---- the run --------------------------------------------------------------

  RunInfo runInfoOf(const ExperimentalSettings& es)
  {
    const auto trimmed = [](std::string v) {
      const auto sp = [](unsigned char c) { return std::isspace(c) != 0; };
      while (!v.empty() && sp(static_cast<unsigned char>(v.back()))) v.pop_back();
      std::size_t b = 0;
      while (b < v.size() && sp(static_cast<unsigned char>(v[b]))) ++b;
      return v.substr(b);
    };
    RunInfo r;
    const Instrument& ins = es.getInstrument();
    r.model = trimmed(ins.getName());
    // A name ending in "instrument model" is a PSI-MS parent term ("instrument
    // model", "Thermo Fisher Scientific instrument model", ...): the vendor's
    // own model string, when there is one, says more.
    const std::string vendor_model = trimmed(ins.getModel());
    const std::string_view generic = "instrument model";
    const bool parent_term = r.model.size() >= generic.size() &&
                             r.model.compare(r.model.size() - generic.size(), generic.size(), generic) == 0;
    if (r.model.empty() || (parent_term && !vendor_model.empty())) r.model = vendor_model;
    if (r.model == generic) r.model.clear();
    if (ins.metaValueExists("instrument serial number"))
      r.serial = trimmed(ins.getMetaValue("instrument serial number").toString());
    if (es.metaValueExists("mzml_start_time_stamp")) r.start_time = trimmed(es.getMetaValue("mzml_start_time_stamp").toString());
    if (r.start_time.empty() && es.getDateTime().isValid()) r.start_time = es.getDateTime().toString("yyyy-MM-ddThh:mm:ss");
    return r;
  }

  Collector::Collector(std::size_t n_total, InstrumentMap map, std::size_t threads, double frag_tol, bool tol_ppm)
    : map_(std::move(map)), frag_tol_(frag_tol), tol_ppm_(tol_ppm), facts_(n_total), threads_(std::max<std::size_t>(1, threads)),
      peak_stats_(n_total)
  {
    for (Thread& t : threads_) t.reporters.seen.assign(table_.mz.size(), 0);
    reporters_.seen.assign(table_.mz.size(), 0);
  }

  void Collector::scan(std::size_t tid, std::size_t index, const MSSpectrum& s)
  {
    if (index >= facts_.size()) return;
    facts_[index] = factsOf(s, map_);
    if (!extras_mzqc_) return;  // what follows only the mzQC document reads
    native_ids_[index] = s.getNativeID();  // the injection and half-TIC tables
    if (facts_[index].ms_level == 2 && tid < threads_.size())
      for (const Precursor& p : s.getPrecursors())
        if (std::isfinite(p.getMZ()) && p.getMZ() > 0 && p.getMZ() < 1e12 && !p.metaValueExists(SELECTED_ION_ABSENT))
          threads_[tid].selected_keys.push_back(static_cast<long long>(std::floor(p.getMZ() * 100.0 + 0.5)));
  }

  void Collector::setExtras(bool on, bool mzqc)
  {
    extras_ = on;
    extras_mzqc_ = on && mzqc;
    ms2_extra_.assign(on ? facts_.size() : 0, Ms2Extra{});
    native_ids_.assign(extras_mzqc_ ? facts_.size() : 0, std::string{});
  }

  void Collector::ms2(std::size_t tid, std::size_t index, const MSSpectrum& s, double best_evalue,
                      const std::string& best_tag)
  {
    if (index >= facts_.size()) return;
    Thread& t = threads_[tid];
    const ScanFacts& f = facts_[index];
    peaks(index, s);
    if (extras_)
    {
      // mzQC phase 2 and the TSV's qc_version 5 rows: the MS2 as read, its peak count and empty flag.
      Ms2Extra& e = ms2_extra_[index];
      e.read = true;
      e.n_peaks = static_cast<std::uint32_t>(std::min<std::size_t>(s.size(), 0xFFFFFFFFu));
      // The TSV alone (setExtras(true, false)): read, n_peaks and empty, by the same test as below.
      if (!extras_mzqc_)
        e.empty = std::all_of(s.begin(), s.end(), [](const Peak1D& p) { return !(p.getIntensity() != 0); });
    }
    if (extras_mzqc_)
    {
      // mzQC only: its TIC and S/N (and the empty flag, in the same pass).
      Ms2Extra& e = ms2_extra_[index];
      std::vector<float> pos;
      pos.reserve(s.size());
      for (const auto& p : s)
      {
        if (p.getIntensity() != 0) e.empty = false;  // NaN and infinity are not 0
        if (!std::isfinite(p.getIntensity())) continue;  // nor are they summed
        e.tic += p.getIntensity();
        if (p.getIntensity() > 0) pos.push_back(p.getIntensity());
      }
      if (!pos.empty())
      {
        const float top = *std::max_element(pos.begin(), pos.end());
        const std::size_t h = pos.size() / 2;
        std::nth_element(pos.begin(), pos.begin() + static_cast<std::ptrdiff_t>(h), pos.end());
        double med = pos[h];
        if (pos.size() % 2 == 0)
          med = (static_cast<double>(*std::max_element(pos.begin(), pos.begin() + static_cast<std::ptrdiff_t>(h))) + med) / 2;
        e.sn = static_cast<double>(top) / med;
      }
    }
    ++t.ms2_read;
    const bool tagged = best_evalue <= TAG_EVALUE;
    if (tagged) ++t.ms2_tagged;
    if (index < psm_peaks_.size())
    {
      // -qc_psm_estimate v2: the peak count as the census counts it (Census::signal(): a finite m/z and a
      // positive, finite intensity, as float), which the v2 calibration was made with.
      std::uint32_t k = 0;
      for (const auto& p : s)
      {
        const float in = static_cast<float>(p.getIntensity());
        if (std::isfinite(p.getMZ()) && std::isfinite(in) && in > 0 && k < PSM_NOT_READ - 1) ++k;
      }
      psm_peaks_[index] = k;
      psm_tagged_[index] = tagged ? 1 : 0;
    }
    double lowest = std::numeric_limits<double>::quiet_NaN();
    for (const auto& p : s)
      if (p.getIntensity() > 0 && std::isfinite(p.getMZ()) && !(p.getMZ() >= lowest)) lowest = p.getMZ();
    std::uint32_t seen = 0;
    bool seen_done = false;
    for (std::size_t fam = 0; fam < FAMILY_COUNT; ++fam)
    {
      const Assess a = assessReporters(f, lowest, table_, fam);
      ++t.reporters.by_assess[fam][static_cast<std::size_t>(a)];
      if (a != Assess::OK) continue;
      if (!seen_done)
      {
        seen = reportersSeen(s, table_);
        seen_done = true;
      }
      const std::uint32_t mine = seen & table_.family_mask[fam];
      for (std::size_t c = 0; c < table_.mz.size(); ++c)
        if (mine & (1u << c)) ++t.reporters.seen[c];
    }
    if (s.empty() || s.getPrecursors().empty()) return;
    RedundancyRecord r;
    r.index = index;
    r.mz = s.getPrecursors().front().getMZ();
    r.rt = s.getRT();
    r.im = f.im;
    r.charge = std::max(0, s.getPrecursors().front().getCharge());
    r.tagged = tagged;
    if (tagged) r.tag = best_tag;
    r.fp = fingerprint(s, r.mz, r.charge, table_, frag_tol_, tol_ppm_, RedundancyRules{}.top_peaks);
    t.records.push_back(std::move(r));
  }

  void Collector::peaks(std::size_t index, const MSSpectrum& s)
  {
    if (index >= peak_stats_.size()) return;
    std::vector<float> in(s.size());
    for (std::size_t k = 0; k < s.size(); ++k) in[k] = s[k].getIntensity();
    peaks(index, in);
  }

  void Collector::peaks(std::size_t index, const std::vector<float>& intensities)
  {
    if (index >= peak_stats_.size()) return;
    PeakStats& p = peak_stats_[index];
    p = PeakStats{};
    p.read = true;
    p.n_peaks = static_cast<std::uint32_t>(std::min<std::size_t>(intensities.size(), 0xFFFFFFFFu));
    std::vector<float> fin;
    fin.reserve(intensities.size());
    for (const float x : intensities)
    {
      if (!std::isfinite(x)) continue;
      fin.push_back(x);
      p.tic += x;
      if (!(x <= p.bpi)) p.bpi = x;  // also the first (NaN)
    }
    if (p.tic > 0)
    {
      // The fewest peaks, most intense first, whose sum reaches half the TIC: the k of a sort, found by
      // selection in O(n) (a profile MS1 has tens of thousands of points). Each step splits the range at
      // its middle; if the larger half already reaches what is still needed, the answer lies inside it,
      // else all of it and the middle element are taken and the rest is searched.
      double need = p.tic / 2;
      std::size_t k = 0;
      auto first = fin.begin(), last = fin.end();
      while (first != last && need > 0)
      {
        const auto mid = first + (last - first) / 2;
        std::nth_element(first, mid, last, std::greater<float>());
        double top = 0;
        for (auto it = first; it != mid; ++it) top += *it;
        if (top >= need)
        {
          last = mid;
          continue;
        }
        need -= top + *mid;
        k += static_cast<std::size_t>(mid - first) + 1;
        first = mid + 1;
      }
      p.half_tic = static_cast<double>(k) / static_cast<double>(p.n_peaks);
    }
  }

  Collector::IonCurrent Collector::ionCurrent(bool subsampled) const
  {
    IonCurrent ic;
    std::vector<std::pair<double, double>> pts[3];  // (rt, tic): MS1, MS2, every level; input order
    std::vector<std::pair<double, double>> bp;      // (rt, bpi) of every level with a time
    std::vector<double> half1, half2;
    std::uint64_t ms1_total = 0, ms1_unread = 0, msn_unread = 0;
    double t_first = std::numeric_limits<double>::infinity(), t_last = -t_first;
    std::uint64_t n_timed = 0;
    for (std::size_t i = 0; i < facts_.size(); ++i)
    {
      const ScanFacts& f = facts_[i];
      if (!f.valid) continue;
      const bool has_rt = std::isfinite(f.rt) && f.rt >= 0;
      if (has_rt)
      {
        ++n_timed;
        t_first = std::min(t_first, f.rt);
        t_last = std::max(t_last, f.rt);
      }
      if (f.ms_level == 1) ++ms1_total;
      const PeakStats& p = peak_stats_[i];
      if (!p.read)
      {
        if (f.ms_level == 1) ++ms1_unread;       // an MS1 whose peaks could not be read
        else if (f.ms_level != 2) ++msn_unread;  // an MSn (or level not given) whose peaks could not be read
        continue;
      }
      if (std::isfinite(p.half_tic) && f.ms_level == 1) half1.push_back(p.half_tic);
      if (std::isfinite(p.half_tic) && f.ms_level == 2) half2.push_back(p.half_tic);
      if (std::isfinite(p.bpi))
      {
        ++ic.n_bpi;
        if (!(p.bpi <= ic.bpi_max)) ic.bpi_max = p.bpi;  // with or without a time
      }
      if (!has_rt) continue;
      if (f.ms_level == 1 || f.ms_level == 2) pts[f.ms_level - 1].emplace_back(f.rt, p.tic);
      pts[2].emplace_back(f.rt, p.tic);
      if (std::isfinite(p.bpi)) bp.emplace_back(f.rt, p.bpi);
    }
    ic.n_ms1 = pts[0].size();
    ic.n_ms2 = pts[1].size();
    ic.n_half_ms1 = half1.size();
    ic.n_half_ms2 = half2.size();
    ic.n_all = pts[2].size();
    // Why a value is not given: for the MS1 rows (ms1_why), for the rows over every spectrum (all_why).
    if (subsampled) ic.ms1_why = ic.all_why = ic.ms2_why = "subsampled";
    else if (!ms1_peaks_unavailable_.empty()) ic.ms1_why = ic.all_why = ms1_peaks_unavailable_;
    else if (ms1_unread > 0) ic.ms1_why = ic.all_why = "spectra_unreadable";
    else
    {
      if (msn_unread > 0) ic.all_why = "spectra_unreadable";  // the MS1 rows stand
      if (ms1_total == 0) ic.ms1_why = "no_ms1";
    }
    if (!ic.ms2_why.empty() || !ic.all_why.empty()) ic.bpi_max = std::numeric_limits<double>::quiet_NaN();
    if (!ic.ms2_why.empty()) return ic;
    const auto area = [](std::vector<std::pair<double, double>> v) {
      std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      double s = 0;
      for (std::size_t k = 1; k < v.size(); ++k) s += (v[k].first - v[k - 1].first) * (v[k].second + v[k - 1].second) / 2;
      return s;
    };
    const auto median = [](std::vector<double> v) {
      std::sort(v.begin(), v.end());
      const std::size_t h = v.size() / 2;
      return v.size() % 2 ? v[h] : (v[h - 1] + v[h]) / 2;
    };
    if (pts[1].size() >= 2) ic.area_ms2 = area(pts[1]);
    if (!half2.empty()) ic.half_tic_median_ms2 = median(half2);
    if (ic.ms1_why.empty())
    {
      if (pts[0].size() >= 2) ic.area_ms1 = area(pts[0]);
      if (!half1.empty()) ic.half_tic_median_ms1 = median(half1);
    }
    if (!ic.all_why.empty()) return ic;
    if (pts[2].size() >= 2) ic.area = area(pts[2]);
    // Quarters of the run's time span: the area of the TIC curve (linear between spectra) inside each, and
    // the highest base peak of the spectra in each (the last quarter holds the end).
    ic.t0 = t_first;
    ic.duration = n_timed >= 2 ? t_last - t_first : 0;
    const double q = ic.duration / 4;
    if (q > 0 && std::isfinite(q))
    {
      std::vector<std::pair<double, double>> v = pts[2];
      std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      ic.area_quarters.assign(4, 0.0);
      for (std::size_t k = 1; k < v.size(); ++k)
      {
        const auto [ta, ya] = v[k - 1];
        const auto [tb, yb] = v[k];
        if (!(tb > ta)) continue;
        for (std::size_t j = 0; j < 4; ++j)
        {
          const double lo = std::max(ta, t_first + j * q), hi = std::min(tb, j == 3 ? t_last : t_first + (j + 1) * q);
          if (!(hi > lo)) continue;
          const double y_lo = ya + (yb - ya) * (lo - ta) / (tb - ta), y_hi = ya + (yb - ya) * (hi - ta) / (tb - ta);
          ic.area_quarters[j] += (hi - lo) * (y_lo + y_hi) / 2;
        }
      }
      std::vector<double> mx(4, std::numeric_limits<double>::quiet_NaN());
      for (const auto& [t, b] : bp)
      {
        const std::size_t j = std::min<std::size_t>(3, static_cast<std::size_t>((t - t_first) / q));
        if (!(b <= mx[j])) mx[j] = b;
      }
      for (std::size_t j = 0; j < 4; ++j)
        if (std::isfinite(mx[j]))
        {
          ic.bpi_quarter_start.push_back(t_first + j * q);
          ic.bpi_quarter_max.push_back(mx[j]);
        }
    }
    return ic;
  }

  void Collector::finish()
  {
    for (Thread& t : threads_)
    {
      reporters_.merge(t.reporters);
      ms2_read_ += t.ms2_read;
      ms2_tagged_ += t.ms2_tagged;
      for (auto& r : t.records) records_.push_back(std::move(r));
      selected_keys_.insert(selected_keys_.end(), t.selected_keys.begin(), t.selected_keys.end());
      t = Thread{};
    }
    std::sort(records_.begin(), records_.end(),
              [](const RedundancyRecord& a, const RedundancyRecord& b) { return a.index < b.index; });
    std::sort(selected_keys_.begin(), selected_keys_.end());
    selected_keys_.erase(std::unique(selected_keys_.begin(), selected_keys_.end()), selected_keys_.end());
  }

  std::vector<std::size_t> Collector::profileSamples(bool include_centroid) const
  {
    return RunQC::profileSamples(facts_, PROFILE_SAMPLES, include_centroid);
  }

  Collector::ProfileMeasure Collector::measureProfile(std::size_t index, const MSSpectrum& s) const
  {
    ProfileMeasure m;
    if (index >= facts_.size() || !facts_[index].valid) return m;
    m.valid = true;
    if (facts_[index].type != 2
        && PeakTypeEstimator::estimateType(s.begin(), s.end()) != SpectrumSettings::SpectrumType::PROFILE)
    {
      m.centroid = true;
      return m;
    }
    m.points = measureResolution(s);
    return m;
  }

  void Collector::addProfile(std::size_t index, const ProfileMeasure& m)
  {
    if (!m.valid || index >= facts_.size()) return;
    const ScanFacts& f = facts_[index];
    const std::pair<int, int> key{static_cast<int>(f.analyzer), f.ms_level};
    if (m.centroid)
    {
      ++sampled_centroid_[key];
      return;
    }
    ++measured_spectra_[key];
    auto& bands = measured_[key];
    for (const ResolutionPoint& p : m.points) bands[bandOf(p.mz)].push_back(p.resolution);
  }

  std::vector<Digest::Row> Collector::rows(bool subsampled) const
  {
    using Digest::num;
    const std::string sec = "qc";
    std::vector<Digest::Row> r;
    r.push_back({sec, "qc_version", std::to_string(QC_VERSION), "-",
                 "The qc section follows format " + std::to_string(QC_VERSION) + "."});

    // ---- instrument (run metadata) ----
    {
      const std::string absent = run_info_absent_.empty() ? std::string("the input does not state it") : run_info_absent_;
      const auto meta = [&](const char* key, const std::string& v, const std::string& what, const char* from) {
        r.push_back({sec, key, v.empty() ? "n/a" : v, "-",
                     v.empty() ? what + " is not known: " + absent + "."
                               : what + " is " + v + " (" + from + ")."});
      };
      meta("instrument_model", run_info_.model, "The instrument model", "as the input's run metadata names it");
      meta("instrument_serial_number", run_info_.serial, "The instrument serial number", "as the input's run metadata states it");
      meta("start_timestamp", run_info_.start_time, "The acquisition start",
           "ISO 8601, as the input's run metadata states it");
    }
    std::uint64_t read = 0;
    std::map<int, std::uint64_t> by_level;
    std::map<std::pair<int, int>, std::uint64_t> by_class;  // (level, analyser)
    std::array<std::uint64_t, SOURCE_COUNT> by_source{};
    std::map<int, std::uint64_t> charges;
    std::uint64_t ms2 = 0, sps = 0;
    std::map<std::pair<int, int>, std::vector<double>> stated;  // (analyser, level)
    std::map<std::pair<int, int>, std::array<std::uint64_t, 3>> types;  // unknown, centroid, profile
    for (const ScanFacts& f : facts_)
    {
      if (!f.valid) continue;
      ++read;
      ++by_level[f.ms_level];
      ++by_class[{f.ms_level, static_cast<int>(f.analyzer)}];
      ++by_source[static_cast<std::size_t>(f.source)];
      ++types[{static_cast<int>(f.analyzer), f.ms_level}][f.type];
      if (std::isfinite(f.stated_resolution))
        stated[{static_cast<int>(f.analyzer), f.ms_level}].push_back(f.stated_resolution);
      if (f.ms_level == 2)
      {
        ++ms2;
        ++charges[f.charge];
      }
      if (f.ms_level >= 3 && f.n_precursors > 1) ++sps;
    }
    const std::string total = num(static_cast<std::uint64_t>(facts_.size()));
    r.push_back({sec, "spectra_input", total, "-", total + " spectra in the input."});
    r.push_back({sec, "spectra_read", num(read), total,
                 subsampled ? "Spectra read (subsampled: every count below covers these only)."
                            : "Spectra read: every spectrum of the input."});
    r.push_back({sec, "subsampled", subsampled ? "1" : "0", "-",
                 subsampled ? "The spectra were subsampled." : "Every spectrum was read."});

    // ---- counts ----
    if (!by_level.count(1)) by_level[1] = 0;
    if (!by_level.count(2)) by_level[2] = 0;
    for (const auto& [lv, c] : by_level)
    {
      const std::string L = "ms" + std::to_string(lv);
      r.push_back({sec, "count_" + L, num(c), num(read),
                   num(c) + " spectra of MS level " + std::to_string(lv) + " (metadata only; peaks are not needed)."});
      for (std::size_t a = 0; a < ANALYZER_COUNT; ++a)
      {
        const auto it = by_class.find({lv, static_cast<int>(a)});
        if (it == by_class.end()) continue;
        const char* an = analyzerName(static_cast<Analyzer>(a));
        r.push_back({sec, "count_" + L + "_" + an, num(it->second), num(c),
                     num(it->second) + " MS" + std::to_string(lv) + " spectra read out in analyser class " + an + "."});
      }
    }
    for (std::size_t s = 0; s < SOURCE_COUNT; ++s)
    {
      const char* sn = sourceName(static_cast<Source>(s));
      static const char* const WHAT[] = {"the Thermo filter string", "the instrument configuration the scan references",
                                         "the run's default instrument configuration", "nothing (class unknown)"};
      r.push_back({sec, std::string("analyzer_source_") + sn, num(by_source[s]), num(read),
                   "Spectra whose analyser class came from " + std::string(WHAT[s]) + "."});
    }
    r.push_back({sec, "sps_ms3", num(sps), num(by_level.count(3) ? by_level.at(3) : 0),
                 "MS3 spectra with more than one precursor (synchronous precursor selection)."});

    // ---- resolution ----
    for (const auto& [key, tcount] : types)
    {
      const auto [a, lv] = key;
      if (lv == 0) continue;
      const std::string cls = std::string(analyzerName(static_cast<Analyzer>(a))) + "_ms" + std::to_string(lv);
      const std::uint64_t n_cls = tcount[0] + tcount[1] + tcount[2];
      const auto st = stated.find(key);
      double stated_med = std::numeric_limits<double>::quiet_NaN();
      if (st != stated.end())
      {
        stated_med = median(st->second);
        r.push_back({sec, "resolution_stated_" + cls, whole(stated_med), num(static_cast<std::uint64_t>(st->second.size())),
                     "The median resolving power the file states for " + cls + " spectra (as the vendor defines it, "
                     "usually at a reference m/z)."});
      }
      else
        r.push_back({sec, "resolution_stated_" + cls, "n/a", num(n_cls), "The file states no resolving power for " + cls + " spectra."});
      // Measured.
      const auto mi = measured_.find(key);
      std::vector<double> all;
      if (mi != measured_.end())
        for (std::size_t b = 0; b < BAND_LOW.size(); ++b)
        {
          const auto& v = mi->second[b];
          if (v.empty()) continue;
          all.insert(all.end(), v.begin(), v.end());
          r.push_back({sec, "resolution_measured_" + cls + "_" + bandName(b), whole(median(v)),
                       num(static_cast<std::uint64_t>(v.size())),
                       "The median m/z / FWHM of the isolated peaks of " + bandName(b) + " in the profile " + cls +
                           " spectra sampled (n = peaks)."});
        }
      std::string why;
      if (all.empty())
      {
        const auto ms = measured_spectra_.find(key);
        const std::uint64_t measured_n = ms == measured_spectra_.end() ? 0 : ms->second;
        if (!profile_unavailable_.empty()) why = profile_unavailable_;
        else if (tcount[2] == 0 && measured_n == 0) why = "centroid_only";
        else why = "no_qualifying_peaks";
        r.push_back({sec, "resolution_measured_" + cls, "n/a", "-",
                     "Not measured: " + why + " (centroid_only: the class has centroided spectra only)."});
      }
      const bool have_stated = std::isfinite(stated_med);
      r.push_back({sec, "resolution_source_" + cls, have_stated ? "stated" : !all.empty() ? "measured" : "n/a", "-",
                   "Where resolution_" + cls + " comes from: stated by the file, else measured on profile spectra."});
      r.push_back({sec, "resolution_" + cls, have_stated ? whole(stated_med) : !all.empty() ? whole(median(all)) : "n/a",
                   "-", "The resolution of " + cls + " spectra: the stated value, else the median measured over every m/z band."});
    }

    // ---- precursor charge ----
    if (!charges.count(0)) charges[0] = 0;
    for (const auto& [z, c] : charges)
    {
      const std::string zs = std::to_string(z);
      r.push_back({sec, "precursor_charge_" + zs, num(c), num(ms2),
                   z == 0 ? "MS2 spectra with no precursor charge given (unknown)." : "MS2 spectra with precursor charge " + zs + "."});
      r.push_back({sec, "precursor_charge_" + zs + "_share", share(c, ms2), num(ms2),
                   "The share of the MS2 spectra with precursor charge " + zs + "."});
    }

    // ---- reporters ----
    std::uint64_t n_ms3 = by_level.count(3) ? by_level.at(3) : 0;
    const ReporterCall call = callReporters(reporters_, table_, n_ms3);
    for (std::size_t f = 0; f < FAMILY_COUNT; ++f)
    {
      const std::string fam = ReporterTable::familyName(f);
      std::uint64_t tot = 0;
      for (const auto v : reporters_.by_assess[f]) tot += v;
      const std::uint64_t ok = reporters_.by_assess[f][static_cast<std::size_t>(Assess::OK)];
      r.push_back({sec, "reporter_assessable_" + fam, num(ok), num(tot),
                   "MS2 spectra that can show " + fam + " reporters (high-resolution analyser, the reporter range "
                   "inside the scan)."});
      for (std::size_t a = 1; a < ASSESS_COUNT; ++a)
        r.push_back({sec, "reporter_" + fam + "_" + assessName(static_cast<Assess>(a)),
                     num(reporters_.by_assess[f][a]), num(tot), "MS2 spectra not assessable for " + fam + ": " +
                         assessName(static_cast<Assess>(a)) + "."});
      std::string obs;
      for (std::size_t c = 0; c < table_.mz.size(); ++c)
        if (call.observed[f] & (1u << c))
          obs += (obs.empty() ? "" : ",") + table_.label[c] + ":" + share(reporters_.seen[c], ok);
      r.push_back({sec, "reporter_observed_" + fam, obs.empty() ? "none" : obs, num(ok),
                   "Channels seen (within " + whole(REPORTER_TOL_PPM) + " ppm, at least 3x the median peak) in at "
                   "least 20% of the assessable MS2, with that share."});
    }
    for (std::size_t k = 0; k < table_.kits.size(); ++k)
    {
      const auto& kit = table_.kits[k];
      const KitCall& kc = call.kits[k];
      r.push_back({sec, "reporter_" + kit.name, kc.state, num(reporters_.by_assess[kit.family][0]),
                   kc.state == "not_assessable" ? "Not assessable: " + kc.reason + "."
                   : kc.state == "present" ? "Present: every observed channel of the family is one of the kit's."
                                           : "Absent."});
    }
    std::string compat;
    for (const auto& c : call.compatible) compat += (compat.empty() ? "" : ",") + c;
    r.push_back({sec, "reporter_compatible_kits", compat.empty() ? "none" : compat, "-",
                 "Kits compatible with the observed reporters, smallest first; several when the channels do not decide."});

    // ---- the kit call (qc_version 3): what was seen, not what it could be ----
    const KitDecision kd = decideKit(call, table_, label_ev_);
    const auto& keys = Digest::labelKeys();
    std::size_t kit_family = FAMILY_COUNT;
    for (const auto& kit : table_.kits)
      if (!kd.candidates.empty() && kit.name == kd.candidates.front()) kit_family = kit.family;
    const std::string kit_n =
        kit_family < FAMILY_COUNT ? num(reporters_.by_assess[kit_family][static_cast<std::size_t>(Assess::OK)]) : "-";
    std::string cands;
    for (const auto& c : kd.candidates) cands += (cands.empty() ? "" : ",") + c;
    static const std::map<std::string, std::string> WHY = {
        {"not_counted", "no tag ends were counted"},
        {"low_resolution", "the fragment tolerance is in Da, so the label windows do not hold"},
        {"few_tags", "too few tag ends for a label call"},
        {"no_label", "no label of the family passed the label call"},
        {"several_labels", "more than one label passed the label call"},
        {"label_conflict", "the label that passed has no kit with every observed channel"}};
    // 1.16.3: the label mass by its label_call name (TMTpro/iTRAQ8).
    const auto labelName = [&](std::size_t l) {
      return label_ev_.names[l].empty() ? std::string(keys[l].name) : label_ev_.names[l];
    };
    const std::string why = kd.why == "low_resolution" && label_ev_.da_tagged
                                ? "most filtered tags come from MS2 tagged at a Da tolerance, so the label windows do not hold"
                            : WHY.count(kd.why) ? WHY.at(kd.why)
                                                : kd.why;
    // For a conflict: "<label> (<n> tag ends of <m>)" and the kits the channels allow.
    std::string conflict_label, conflict_kits;
    if (kd.evidence == "label_conflict")
    {
      const std::size_t l = static_cast<std::size_t>(kd.label);
      conflict_label = labelName(l) + " (" + num(label_ev_.ends[l]) + " tag ends of " +
                       num(label_ev_.tags) + " filtered tags)";
      for (std::size_t i = 0; i < kd.candidates.size(); ++i)
        conflict_kits += (i == 0 ? "" : " or ") + kd.candidates[i];
    }
    r.push_back({sec, "reporter_kit", kd.kit, kit_n,
                 kd.evidence == "label_conflict"
                     ? "Conflict: the label mass says " + conflict_label + ", but the observed channels fit only " +
                           conflict_kits + "; no kit is called."
                 : kd.evidence == "label_mass"
                     ? "The kit: the smallest kit of the " + labelName(static_cast<std::size_t>(kd.label)) +
                           " label that holds every observed channel; larger kits whose extra channels were not seen are not named."
                 : kd.evidence == "reporters_only"
                     ? std::string(kd.kit == "ambiguous" ? "Ambiguous: " : "") +
                           "the family is not decided by label mass (" + why +
                           "); reporter_kit_candidates lists the smallest kit per label the channels allow."
                 : kd.kit == "not_assessable" ? "No reporter family could be assessed (see reporter_<kit>)."
                                              : "No reporter family is present (a family not assessable is marked so in reporter_<kit>)."});
    r.push_back({sec, "reporter_kit_candidates", cands.empty() ? "none" : cands, "-",
                 kd.evidence == "label_conflict"
                     ? "The kits the observed channels allow; they contradict the label mass, so none is called."
                     : "The smallest kit per label consistent with the observed channels (and with the label mass when "
                       "it decides); one entry when the kit is called."});
    std::string ev_desc;
    if (kd.evidence == "label_mass")
    {
      const std::size_t l = static_cast<std::size_t>(kd.label);
      ev_desc = "The label mass decides: " + labelName(l) + " on " + num(label_ev_.ends[l]) +
                " tag ends of " + num(label_ev_.tags) + " filtered tags (" + num(label_ev_.background[l]) +
                " at +0.5 Da).";
    }
    else if (kd.evidence == "reporters_only")
      ev_desc = "Reporter channels only: " + why + ".";
    else if (kd.evidence == "label_conflict")
      ev_desc = "The label mass and the reporter channels disagree: the label mass says " + conflict_label +
                ", the observed channels fit only " + conflict_kits + ".";
    else
      ev_desc = "No reporter family is present.";
    r.push_back({sec, "reporter_family_evidence", kd.evidence,
                 kd.evidence == "label_mass" || kd.evidence == "label_conflict"
                     ? num(label_ev_.ends[static_cast<std::size_t>(kd.label)])
                     : "-",
                 ev_desc});
    std::string delta = "n/a";
    if (kd.label >= 0)
    {
      char b[32];
      std::snprintf(b, sizeof b, "%.6f", keys[static_cast<std::size_t>(kd.label)].mass);
      delta = b;
    }
    r.push_back({sec, "reporter_label_delta", delta, label_ev_.counted ? num(label_ev_.tags) : "-",
                 kd.label >= 0 ? "The label mass found on the tag ends (Da; n = filtered tags)."
                               : "No label mass decides the family."});
    // Per channel: the assessable MS2 of the family with the reporter above
    // the noise threshold. Every channel of the decided label's kits; without
    // a label decision, every channel of each present family.
    std::uint32_t mask = 0;
    for (const auto& kit : table_.kits)
    {
      const bool in_family = std::any_of(kd.candidates.begin(), kd.candidates.end(), [&](const std::string& c) {
        for (const auto& k2 : table_.kits)
          if (k2.name == c) return k2.family == kit.family && (kd.label < 0 || k2.label == kit.label);
        return false;
      });
      if (in_family) mask |= kit.channels;
    }
    std::vector<std::size_t> chans;
    for (std::size_t c = 0; c < table_.mz.size(); ++c)
      if (mask & (1u << c)) chans.push_back(c);
    std::sort(chans.begin(), chans.end(), [&](std::size_t a, std::size_t b) {
      return table_.family[a] != table_.family[b] ? table_.family[a] < table_.family[b] : table_.mz[a] < table_.mz[b];
    });
    for (const std::size_t c : chans)
    {
      const std::uint64_t ok = reporters_.by_assess[table_.family[c]][static_cast<std::size_t>(Assess::OK)];
      const std::uint64_t seen = c < reporters_.seen.size() ? reporters_.seen[c] : 0;
      char mz[32];
      std::snprintf(mz, sizeof mz, "%.6f", table_.mz[c]);
      const std::string key = "reporter_channel_" + table_.label[c];
      r.push_back({sec, key, num(seen), num(ok),
                   "Assessable " + std::string(ReporterTable::familyName(table_.family[c])) +
                       " MS2 with reporter " + table_.label[c] + " (m/z " + mz + ") within " +
                       whole(REPORTER_TOL_PPM) + " ppm at 3x the median peak or more."});
      const std::string sh = share(seen, ok);
      r.push_back({sec, key + "_share", sh.empty() ? "n/a" : sh, num(ok),
                   "The share of the assessable MS2 with reporter " + table_.label[c] + "."});
    }

    // ---- tag yield ----
    r.push_back({sec, "ms2_tagged_e001", num(ms2_tagged_), num(ms2_read_),
                 "MS2 spectra whose best reported tag has E <= 0.01 (the census best tag)."});
    r.push_back({sec, "tag_yield", share(ms2_tagged_, ms2_read_), num(ms2_read_),
                 "The share of the MS2 spectra read with a tag at E <= 0.01."});

    // ---- redundancy ----
    const RedundancyRules rules;
    for (const bool by_tag : {false, true})
    {
      const RedundancyResult cr = cluster(records_, rules, by_tag);
      const std::string p = by_tag ? "redundancy_tag_" : "redundancy_";
      const std::string what = by_tag ? "the same best tag (E <= 0.01)" : "binned cosine >= 0.8 over >= 6 bins";
      if (!by_tag)
        r.push_back({sec, "redundancy_ms2", num(cr.spectra), num(ms2_read_),
                     "MS2 spectra with peaks and a precursor, clustered for redundancy."});
      r.push_back({sec, p + "share", share(cr.in_clusters, cr.spectra), num(cr.spectra),
                   "The share of those MS2 in clusters of size > 1 (same charge, precursor within 10 ppm, RT span "
                   "<= 60 s, 1/K0 within 0.02, " + what + "; complete linkage)."});
      r.push_back({sec, p + "clusters", num(cr.clusters), num(cr.spectra), "Clusters of size > 1."});
      r.push_back({sec, p + "largest", num(cr.largest), num(cr.spectra), "The largest cluster."});
      r.push_back({sec, p + "pairs_compared", num(cr.pairs_compared), "-",
                   "Pairs inside the precursor, charge, RT and mobility windows that were compared."});
      r.push_back({sec, p + "components_split", num(cr.components_split), "-",
                   "Linked groups larger than " + num(static_cast<std::uint64_t>(rules.max_component)) +
                       " spectra, clustered in RT chunks of that size (bounds time and memory)."});
    }

    // ---- ion current (qc_version 4): from the peaks of every spectrum read ----
    {
      const IonCurrent ic = ionCurrent(subsampled);
      static const std::map<std::string, std::string> WHY = {
          {"subsampled", "the spectra were subsampled, so it would be the sample's"},
          {"mzpeak_input", "an mzPeak input keeps no MS1 peaks"},
          {"bruker_input", "a Bruker .d is read for its MS2 frames only"},
          {"spectra_unreadable", "the peaks of some MS1 or MSn spectra could not be read"},
          {"no_ms1", "the run has no MS1 spectra"}};
      const auto why = [&](const std::string& w) { return WHY.count(w) ? WHY.at(w) : w; };
      static const std::string FEW = "fewer than two spectra with peaks and a time";
      const auto val = [&](const char* key, double v, const std::string& w, std::uint64_t n, const std::string& what,
                           const std::string& absent) {
        if (!w.empty())
          r.push_back({sec, key, "n/a", "-", what + " is not given: " + why(w) + "."});
        else if (!std::isfinite(v))
          r.push_back({sec, key, "n/a", num(n), what + " is not given: " + (n >= 2 && absent == FEW ? std::string("not a finite number") : absent) + "."});
        else
          r.push_back({sec, key, num(v), num(n), what + "."});
      };
      const std::string& few = FEW;
      val("tic_area_ms1", ic.area_ms1, ic.ms1_why, ic.n_ms1,
          "The area under the MS1 total ion current against time (trapezoids; intensity x s)", few);
      val("tic_area_ms2", ic.area_ms2, ic.ms2_why, ic.n_ms2,
          "The area under the MS2 total ion current against time (trapezoids; intensity x s)", few);
      val("tic_area", ic.area, ic.all_why, ic.n_all,
          "The area under the total ion current of every spectrum (MS1, MS2, MSn as one chromatogram) against "
          "time (trapezoids)", few);
      val("base_peak_intensity_max", ic.bpi_max, ic.all_why, ic.n_bpi,
          "The highest base peak intensity of every spectrum read", "no spectrum with a peak");
      val("half_tic_median_ms1", ic.half_tic_median_ms1, ic.ms1_why, ic.n_half_ms1,
          "The median half-TIC of the MS1 spectra (the fewest peaks, most intense first, holding half the TIC, "
          "over all peaks)", "no MS1 with a total ion current > 0");
      val("half_tic_median_ms2", ic.half_tic_median_ms2, ic.ms2_why, ic.n_half_ms2,
          "The median half-TIC of the MS2 spectra (the fewest peaks, most intense first, holding half the TIC, "
          "over all peaks)", "no MS2 with a total ion current > 0");
    }

    // ---- run-level times and rates (qc_version 5): the scalars the mzQC file
    // holds too (src/MzQC.cpp phase2(): MS:4000067, 4000107, 4000100, 4000192),
    // and the medians of its distributions (MS:4000062, 4000131, 4000136) ----
    {
      double t_first = std::numeric_limits<double>::infinity(), t_last = -t_first;
      std::uint64_t n_timed = 0, ms2_timed = 0, ms2_read = 0, empty = 0;
      std::vector<double> peaks, it1, it2, ms1_rt;
      for (std::size_t i = 0; i < facts_.size(); ++i)
      {
        const ScanFacts& f = facts_[i];
        if (!f.valid) continue;
        const bool has_rt = std::isfinite(f.rt) && f.rt >= 0;  // as phase2(): negative = none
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
        if (has_rt) ++ms2_timed;
        if (std::isfinite(f.injection_time)) it2.push_back(f.injection_time);
        if (i < ms2_extra_.size() && ms2_extra_[i].read)
        {
          ++ms2_read;
          if (ms2_extra_[i].empty) ++empty;
          peaks.push_back(ms2_extra_[i].n_peaks);
        }
      }
      const double duration = t_last - t_first;
      static const std::string SUB = "the spectra were subsampled, so it would be the sample's";
      const auto row = [&](const char* key, bool ok, double v, std::uint64_t n, const std::string& what,
                           const std::string& absent) {
        if (subsampled && absent == SUB)
          r.push_back({sec, key, "n/a", "-", what + " is not given: " + SUB + "."});
        else if (!ok || !std::isfinite(v))
          r.push_back({sec, key, "n/a", num(n), what + " is not given: " + absent + "."});
        else
          r.push_back({sec, key, num(v), num(n), what + "."});
      };
      row("run_duration", n_timed >= 2, duration, n_timed,
          "The time from the first to the last spectrum read (s; MS:4000067)", subsampled ? SUB : "fewer than two spectra with a time");
      row("ms2_rate", n_timed >= 2 && duration > 0 && ms2_timed > 0, duration > 0 ? ms2_timed / duration : 0.0,
          ms2_timed, "The MS2 per second over the run (MS2 with a time / run_duration; Hz; the mean of MS:4000107's quarters)",
          subsampled ? SUB : "no MS2 with a time, or no time span");
      row("empty_ms2", ms2_read > 0, static_cast<double>(empty), ms2_read,
          "The MS2 without a peak of intensity > 0 (MS:4000100)", subsampled ? SUB : "no MS2 read");
      row("peak_density_median_ms2", !peaks.empty(), median(peaks), peaks.size(),
          "The median number of peaks of the MS2 as read (MS:4000062 holds its quartiles)", "no MS2 read");
      row("injection_time_median_ms1", !it1.empty(), median(it1), it1.size(),
          "The median ion injection time of the MS1 (ms; MS:4000131 holds its quartiles)",
          "no MS1 states an injection time");
      row("injection_time_median_ms2", !it2.empty(), median(it2), it2.size(),
          "The median ion injection time of the MS2 (ms; MS:4000136 holds its quartiles)",
          "no MS2 states an injection time");
      std::vector<double> gaps;
      for (std::size_t k = 1; k < ms1_rt.size(); ++k) gaps.push_back(ms1_rt[k] - ms1_rt[k - 1]);  // input order
      row("cycle_time_median_ms1", !gaps.empty(), median(gaps), gaps.size(),
          "The median time between consecutive MS1 (s; MS:4000192)", subsampled ? SUB : "fewer than two MS1 with a time");
    }

    // ---- tag-end K/R share (qc_version 6): TSV only, no PSI-MS term yet (never an ID-based one) ----
    // It follows the run-level rows; the SILAC rows and the optional PSM estimate rows come after it.
    {
      const CleavageEvidence& ce = cleavage_ev_;
      const std::string what =
          "The share of the tag ends matching a residue that are K or R (labelled K and Arg10 included; tags ungapped "
          "with E <= 1; the -digest_out share.kr, to four decimals)";
      std::string why;
      if (!ce.counted) why = "no tag ends were counted";
      else if (ce.da_tagged)
        why = "most tags come from MS2 tagged at a Da tolerance (ion-trap MS2 are, unless -uniform_tolerance is given), "
              "so the 0.008 Da residue windows do not hold";
      else if (ce.low_resolution) why = "the fragment tolerance is in Da, so the 0.008 Da residue windows do not hold";
      else if (ce.ends == 0) why = "no tag end matches a residue";
      if (why.empty())
        r.push_back({sec, "tag_end_kr_share", share(ce.kr_ends, ce.ends), num(ce.ends),
                     what + ": a tag-based cleavage specificity (about 0.11 when the ends fall on random residues)."});
      else r.push_back({sec, "tag_end_kr_share", "n/a", ce.counted ? num(ce.ends) : "-", what + " is not given: " + why + "."});
    }

    // ---- SILAC (qc_version 7): TSV only, experimental (SilacPairs; the full evidence: FASTAG_LABEL_FORMAT=5) ----
    {
      static const std::map<std::string, std::string> WHY = {
          {"mzpeak_input", "the MS1 peaks of an mzPeak input are not read for it"},
          {"mgf_input", "an MGF has no MS1 spectra"},
          {"bruker_tmp_space", "there is too little temporary space to read the MS1 frames"},
          {"bruker_ms1_unreadable", "the MS1 frames could not be read"}};
      const std::string what =
          "The SILAC labels of the run (Lys4, Arg6, Lys6, Lys8, Arg10): light and heavy isotope envelopes that elute "
          "together in MS1";
      std::string why;
      if (subsampled) why = "the spectra were subsampled";
      else if (!silac_) why = "it was not looked for";
      else if (silac_->reason == "few_features")
        why = "fewer than " + num(static_cast<std::uint64_t>(SilacPairs::Settings{}.features_min)) + " precursors have an isotope envelope in MS1";
      else if (!silac_->called)
        why = WHY.count(silac_->ms1_source) ? WHY.at(silac_->ms1_source) : "the run has no readable MS1 spectra with a retention time";
      const std::string n = why.empty() || (silac_ && !subsampled && silac_->ms1 > 0) ? num(static_cast<std::uint64_t>(silac_->features)) : "-";
      // The 6.02 Da pairs whose mass difference is nearer heavy proline (made from Arg10): said in both rows, and not
      // confirmed where no Arg10 is called that explains them.
      std::string open = silac_ ? silac_->unconfirmed : "", proline;
      if (why.empty())
        for (const SilacPairs::LabelResult& L : silac_->labels)
          if (L.reason == "pro_conversion")
          {
            proline = " " + L.named + ": " + num(static_cast<std::uint64_t>(L.pairs)) + " pairs, " + num(L.decoys) +
                      " expected by chance, but their mass difference is nearer that of heavy proline, which cells make from Arg10.";
            if (silac_->labels[3].call != "present") open = open == "none" ? L.named : open + "+" + L.named;
          }
      const auto row = [&](const char* key, const std::string& value, const char* call, std::string text) {
        if (!why.empty())
        {
          r.push_back({sec, key, "n/a", n, "The SILAC call (experimental) is not given: " + why + "."});
          return;
        }
        for (const SilacPairs::LabelResult& L : silac_->labels)
          if (L.call == call)
            text += " " + L.named + ": " + num(static_cast<std::uint64_t>(L.pairs)) + " pairs, " + num(L.decoys) + " expected by chance.";
        r.push_back({sec, key, value, n, text + proline + " n: the distinct precursors with an isotope envelope in MS1. "
                                                "Experimental: not validated on independent runs."});
      };
      row("silac", silac_ ? silac_->silac : "", "present",
          what + ", confirmed by the heavy forms' y1 ions or tag ends. A run with only light or only heavy peptides reads none.");
      row("silac_unconfirmed", open, "unconfirmed",
          what + ", but no y1 ion or tag end confirms the label. Other labels of the same mass difference (dimethyl, "
                 "mTRAQ, ICPL) give such pairs too.");
    }

    // ---- PSM estimate (-qc_psm_estimate only; these rows are optional, so qc_version does not count them) ----
    if (psm_on_)
    {
      std::array<std::uint64_t, ANALYZER_COUNT> ms2_by_class{};
      for (const ScanFacts& f : facts_)
        if (f.valid && f.ms_level == 2) ++ms2_by_class[static_cast<std::size_t>(f.analyzer)];
      PsmRunFacts pf;
      if (psm_cal_.model == 2)
      {
        // v2: near-empty MS2 under the class's threshold, the median peak count and MS2 time span of the MS2
        // read, and the MS1 count (as count_ms1).
        std::string no;
        const std::string cls = psmClass(ms2_by_class, ms2_read_, run_info_.model, psm_timstof_, no);
        const auto k = std::find_if(psm_cal_.classes.begin(), psm_cal_.classes.end(),
                                    [&](const PsmCalibrationClass& c) { return c.name == cls; });
        const std::uint32_t below = k == psm_cal_.classes.end() ? 0 : k->sparse_peaks;
        std::vector<double> npk;
        double t0 = std::numeric_limits<double>::infinity(), t1 = -t0;
        std::uint64_t timed = 0;
        for (std::size_t i = 0; i < facts_.size(); ++i)
        {
          if (facts_[i].valid && facts_[i].ms_level == 1) ++pf.n_ms1;
          if (i >= psm_peaks_.size() || psm_peaks_[i] == PSM_NOT_READ) continue;
          npk.push_back(psm_peaks_[i]);
          if (psm_peaks_[i] < below)
          {
            ++pf.n_sparse;
            if (psm_tagged_[i]) ++pf.n_sparse_tagged;
          }
          if (std::isfinite(facts_[i].rt) && facts_[i].rt >= 0)  // as run_duration: negative = no time
          {
            ++timed;
            t0 = std::min(t0, facts_[i].rt);
            t1 = std::max(t1, facts_[i].rt);
          }
        }
        if (!npk.empty()) pf.median_peaks = median(std::move(npk));
        if (timed >= 2) pf.ms2_time_span = t1 - t0;
        pf.subsampled = subsampled;
      }
      const PsmEstimate e =
          psmEstimate(ms2_by_class, ms2_read_, ms2_tagged_, run_info_.model, psm_timstof_, psm_cal_, pf);
      static const std::map<std::string, std::string> WHY = {
          {"no_ms2", "no MS2 was read"},
          {"mixed_ms2_analysers", "no analyser class holds 90 % of the MS2"},
          {"unknown_analyser", "the MS2 analyser class is not known (an MGF states none)"},
          {"calibration", "the calibration table could not be read"}};
      std::string why = WHY.count(e.why) ? WHY.at(e.why) : e.why;
      if (e.why == "calibration") why += " (" + psm_cal_.error + ")";
      else if (e.why.rfind("no_calibration_", 0) == 0)
        why = "the calibration has no class " + e.why.substr(15) + " (FTMS, ITMS and timsTOF only)";
      const bool v2 = psm_cal_.model == 2;
      // v2: the held-out test of v1 (output/mzqc/RESULT-qc-validation.md) found the level off by +40 to +160 %
      // on new projects while runs ranked well within a class; v2 says so, and how to anchor it.
      // (1.21: the table is always the user's -qc_psm_calibration; the shipped development tables were removed.)
      const std::string dev =
          !v2 ? " Development calibration, not validated: a planning figure, not a count of identifications."
              : " From the calibration table given with -qc_psm_calibration (one tools/psm_anchor.py made from searched "
                "runs of the user's own lab holds for runs like those); not a count of identifications.";
      const bool ok = e.why.empty();
      // v2: a run far outside its class's development range is a QC failure, not a lower ID rate: the
      // numbers are withheld (value qc_failure) and psm_estimate_unflagged keeps the estimate.
      const bool failed = ok && v2 && !e.qc_failure.empty();
      std::string reasons, checked;
      for (const std::string& q : e.qc_failure) reasons += (reasons.empty() ? "" : ",") + q;
      for (const std::string& q : e.qc_checked) checked += (checked.empty() ? "" : ", ") + q;
      const std::string qc_why = "QC failure (" + reasons + "): " + e.qc_detail +
                                 ", far outside the " + e.cls + " range of the calibration table; the estimate would not hold. "
                                 "psm_estimate_unflagged keeps the number.";
      const std::string n = num(ms2_read_);
      r.push_back({sec, "psm_estimate_class", ok ? e.cls : "n/a", ok ? num(e.n_class) : "-",
                   ok ? "The calibration class of the run (the analyser class of at least 90 % of its MS2)."
                      : "No PSM estimate: " + why + "."});
      const PsmCalibrationClass* cls_cal = nullptr;
      for (const PsmCalibrationClass& c : psm_cal_.classes)
        if (c.name == e.cls) cls_cal = &c;
      const auto val = [&](const char* key, double v, const std::string& what) {
        if (failed)
          r.push_back({sec, key, "qc_failure", n, qc_why});
        // Owner decision 2026-12-08 (#322): a value that is not finite is n/a, never "inf" (in practice only
        // psm_estimate_high, estimate x a factor near DBL_MAX; the others are bounded by the MS2 count).
        else if (ok && !std::isfinite(v))
          r.push_back({sec, key, "n/a", n,
                       what + " The value is not given: it is not a finite number (the class's factor in the "
                              "calibration table, " + num(cls_cal ? cls_cal->factor : 0.0) + ", is too large)."});
        else
          r.push_back({sec, key, ok ? num(v) : "n/a", ok ? n : "-", ok ? what + dev : "No PSM estimate: " + why + "."});
      };
      val("psm_estimate", e.estimate,
          v2 ? "Estimated identified MS2 (three-bin: near-empty MS2 x P(id | near-empty) + the other tagged MS2 x "
               "P(id | tagged) + the other untagged MS2 x P(id | untagged), from ms2_tagged_e001, "
               "psm_estimate_sparse_ms2 and the class's calibration)."
             : "Estimated identified MS2 (two-bin: tagged MS2 x P(id | tagged) + untagged MS2 x P(id | untagged), "
               "from ms2_tagged_e001 and the class's calibration).");
      val("psm_estimate_low", e.low, "The lower end of the estimate's 90 % interval (estimate / the class's factor).");
      val("psm_estimate_high", e.high, "The upper end of the estimate's 90 % interval (estimate x the class's factor).");
      val("psm_estimate_fraction", e.fraction, "The estimate over the MS2 read.");
      r.push_back({sec, "psm_estimate_calibration", psm_cal_.version.empty() ? "n/a" : psm_cal_.version, "-",
                   "The calibration table's version (" + psm_user_table_ + ", -qc_psm_calibration)."});
      r.push_back({sec, "psm_estimate_validated", ok ? (e.validated ? "1" : "0") : "n/a", "-",
                   ok ? (e.validated ? (v2 ? "The -qc_psm_calibration table marks the class validated (not checked by FASTag)."
                                           : "The class passed the preregistered validation.")
                                     : "The class has not passed the preregistered validation (yet).")
                      : "No PSM estimate: " + why + "."});
      if (v2)
      {
        // v2 only, after v1's seven rows (a v1 table writes exactly those seven).
        r.push_back({sec, "psm_estimate_model", "v2", "-",
                     "The estimator: v2 (three bins and a QC check; a calibration table with p_sparse)."});
        const PsmCalibrationClass* k = cls_cal;
        r.push_back({sec, "psm_estimate_sparse_ms2", ok ? num(e.n_sparse) : "n/a", ok ? n : "-",
                     ok ? "Near-empty MS2: fewer than " + num(static_cast<std::uint64_t>(k ? k->sparse_peaks : 0)) +
                              " peaks of positive intensity; their P(id) is the class's p_sparse (the shipped table: "
                              "15 peaks, Sage's and MSFragger's default minimum, and 0)."
                        : "No PSM estimate: " + why + "."});
        r.push_back({sec, "psm_estimate_qc", ok ? (failed ? "qc_failure" : "pass") : "n/a", "-",
                     !ok ? "No PSM estimate: " + why + "."
                         : failed ? qc_why
                                  : e.qc_checked.empty()
                                      ? "No QC limit was checked (the table sets none for " + e.cls +
                                            ", or the run gives no value for those it sets)."
                                      : "No QC limit of the table was exceeded (checked: " + checked + ")."});
        r.push_back({sec, "psm_estimate_qc_reasons", ok ? (failed ? reasons : "none") : "n/a", "-",
                     !ok ? "No PSM estimate: " + why + "."
                         : failed ? e.qc_detail + "."
                                  : "No QC failure."});
        r.push_back({sec, "psm_estimate_unflagged", ok ? num(e.estimate) : "n/a", ok ? n : "-",
                     ok ? "The estimate whether or not the run fails the QC check (psm_estimate is qc_failure when it "
                          "does)." + dev
                        : "No PSM estimate: " + why + "."});
      }
    }
    return r;
  }
}
