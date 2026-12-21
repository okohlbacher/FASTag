// -label_format 3 (1.17 silac3): SILAC from MS1 precursor pairs.
//
// Synthetic MS1 scans (averagine envelopes eluting as Gaussian peaks), one
// rule each (src/SilacPairs.h):
//   1. a light/heavy Lys8 pair is found from either form's MS2 and counted
//      once, with its heavy intensity fraction;
//   2. Arg6 sits exactly on the light form's M+6 isotope: the averagine tail of
//      an unlabelled peptide is not a partner;
//   3. a constant background ion is no feature (it does not elute as a peak);
//   4. a partner that does not co-elute is no partner;
//   5. Lys4 n = 2 (8.0502 Da) next to a Lys8 partner (8.0142 Da): the stronger
//      fit takes it;
//   6. on ion-mobility MS1 a partner at another 1/K0 is no partner;
//   7. a partner at a decoy shift counts as a decoy pair only;
//   8. 1+ precursors are not looked up;
//   9. the call: pairs, decoy ratio, excess rate, few features, no MS1,
//      tag-end and y1 checks, and heavy-only by tag ends for an unaliased
//      label only;
//  12. format 4, the MS1 check of a heavy-only call: the enrichment peak one
//      isotope spacing below a labelled precursor is measured, and a tag-end
//      call needs light partners or enrichment peaks on its heavy-end features.
// Synthetic evidence pins the rules; it does not choose a default.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
#include "SilacPairs.h"

#include <OpenMS/CONCEPT/Constants.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace SP = FASTag::SilacPairs;
namespace D = FASTag::Digest;

static int failures = 0;
static void check(bool ok, const std::string& what)
{
  if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
}
static std::string value(const std::vector<D::Row>& rows, const std::string& section, const std::string& key)
{
  for (const D::Row& r : rows)
    if (r.section == section && r.key == key) return r.value;
  return "<missing " + section + " " + key + ">";
}

static const double PROTON = OpenMS::Constants::PROTON_MASS_U;

/// One envelope in the synthetic run.
struct Env
{
  double mass;     ///< neutral monoisotopic mass
  int z;
  double apex_rt;  ///< s; < 0: constant (background)
  double height;
  double im = -1;  ///< 1/K0, < 0: none
  double sigma = 6.0;
};

struct Scan
{
  double rt;
  std::vector<double> mz;
  std::vector<float> in, im;
};

/// Scans every 2 s from 60 to 140 s.
static std::vector<Scan> run(const std::vector<Env>& envs, bool with_im)
{
  std::vector<Scan> out;
  for (double rt = 60; rt <= 140; rt += 2)
  {
    struct P { double mz; float in, im; };
    std::vector<P> ps;
    for (const Env& e : envs)
    {
      const double h = e.apex_rt < 0 ? e.height : e.height * std::exp(-0.5 * std::pow((rt - e.apex_rt) / e.sigma, 2));
      if (h < 1) continue;
      double norm = 0;
      for (int k = 0; k < 8; ++k) norm += SP::averagineRatio(e.mass, k);
      for (int k = 0; k < 8; ++k)
        ps.push_back({(e.mass + k * SP::C13_DELTA) / e.z + PROTON, static_cast<float>(h * SP::averagineRatio(e.mass, k) / norm),
                      static_cast<float>(e.im)});
    }
    std::sort(ps.begin(), ps.end(), [](const P& a, const P& b) { return a.mz < b.mz; });
    Scan s;
    s.rt = rt;
    for (const P& p : ps)
    {
      s.mz.push_back(p.mz);
      s.in.push_back(p.in);
      s.im.push_back(p.im);
    }
    if (!with_im) s.im.clear();
    out.push_back(std::move(s));
  }
  return out;
}

static SP::Query query(double mass, int z, double rt, double im = -1, std::uint8_t ends = 0)
{
  SP::Query q;
  q.mz = mass / z + PROTON;
  q.z = z;
  q.rt = rt;
  q.im = im;
  q.ends = ends;
  return q;
}

static std::vector<SP::Evaluated> find(const std::vector<Env>& envs, const std::vector<SP::Query>& qs, const SP::Settings& s,
                                       bool with_im = false)
{
  SP::Finder f(qs, s);
  for (const Scan& sc : run(envs, with_im))
    f.addMs1(sc.rt, sc.mz.data(), sc.in.data(), sc.im.empty() ? nullptr : sc.im.data(), sc.mz.size());
  f.finish();
  return f.evaluated();
}

/// The matches of evaluation @p e as "label n sign kind" strings.
static std::vector<std::string> matches(const SP::Evaluated& e, const SP::Settings& s)
{
  const auto sh = SP::shifts(s.decoy_offset);
  std::vector<std::string> out;
  for (const SP::Match& m : e.matches)
  {
    const SP::Shift& f = sh[static_cast<std::size_t>(m.shift)];
    out.push_back(std::string(SP::labels()[static_cast<std::size_t>(f.label)].name) + " " + std::to_string(f.n) + " " +
                  (f.sign > 0 ? "+" : "-") + " " + std::to_string(f.kind));
  }
  return out;
}

static bool has(const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); }

int main()
{
  SP::Settings s;
  const double LYS8 = 8.014199, ARG6 = 6.020129, LYS4 = 4.025107;

  // averagine sanity
  check(std::fabs(SP::averagineRatio(1000, 1) - 0.55) < 0.1, "averagine M+1/M0 at 1000 Da about 0.55");
  check(SP::averagineRatio(3000, 6) > SP::averagineRatio(1500, 6), "the M+6 tail grows with mass");
  check(SP::averagineRatio(2000, 0) == 1.0, "ratio 0 is 1");

  // 1. Lys8 pair, 1:1, z = 2, found from the light and from the heavy MS2, counted once.
  {
    const double M = 1600.8;
    const std::vector<Env> envs{{M, 2, 100, 1e7}, {M + LYS8, 2, 100, 1e7}};
    const auto ev = find(envs, {query(M, 2, 98, -1, SP::END_K), query(M + LYS8, 2, 101)}, s);
    check(ev.size() == 2, "two evaluations");
    check(ev[0].feature && ev[1].feature, "both precursors are features");
    const auto m0 = matches(ev[0], s), m1 = matches(ev[1], s);
    check(has(m0, "Lys8 1 + 0"), "light MS2: Lys8 partner above");
    check(has(m1, "Lys8 1 - 0"), "heavy MS2: Lys8 partner below");
    check(!has(m0, "Lys4 2 + 0"), "light MS2: Lys4 n=2 (0.036 Da away) does not take the Lys8 partner");
    check(m0.size() == 1 && m1.size() == 1, "one match each (no decoy, no other label)");
    SP::Settings s1 = s;
    s1.features_min = 1;
    s1.pairs_min = 1;
    s1.decoy_ratio = 1;  // one pair, no decoy: the ratio counts at least one decoy
    s1.rate_min = 0;
    const SP::Call c = SP::summarise(ev, s1, nullptr);
    check(c.features == 2, "two distinct features (light and heavy)");
    check(c.labels[2].pairs == 1, "the pair counts once");
    check(c.labels[2].pairs_heavy_prec == 1, "the pair was also found from the heavy MS2");
    check(std::fabs(c.labels[2].heavy_fraction - 0.5) < 0.05, "heavy fraction about 0.5 for 1:1");
    check(c.labels[2].ends_agree == 1, "the light MS2 ends in K: agrees with Lys8");
    check(c.labels[2].call == "present" && c.labels[2].basis == "ms1_pairs", "Lys8 present by MS1 pairs");
    check(c.labels[0].pairs == 0 && c.labels[1].pairs == 0 && c.labels[3].pairs == 0, "no other label");
    check(c.called && c.silac == "Lys8", "run call Lys8");
    check(std::fabs(c.labels[2].shift_median - LYS8) < 0.002, "measured Lys8 shift within 2 mDa");
  }

  // 1b. The two forms fragmented 30 s apart (each within its own window): still one pair.
  {
    const double M = 1650.82;
    const std::vector<Env> envs{{M, 2, 100, 1e7, -1, 12.0}, {M + LYS8, 2, 100, 1e7, -1, 12.0}};
    const auto ev = find(envs, {query(M, 2, 85), query(M + LYS8, 2, 115)}, s);
    SP::Settings s1 = s;
    s1.features_min = 1;
    s1.pairs_min = 1;
    const SP::Call c = SP::summarise(ev, s1, nullptr);
    check(has(matches(ev[0], s), "Lys8 1 + 0") && has(matches(ev[1], s), "Lys8 1 - 0"), "both MS2 find the pair 30 s apart");
    check(c.labels[2].pairs == 1, "MS2 30 s apart: one pair");
  }

  // 2. Arg6 = exactly the light M+6: an unlabelled 4 kDa peptide's tail is no partner.
  {
    const double M = 4000.1;
    const auto ev = find({{M, 3, 100, 1e8}}, {query(M, 3, 100)}, s);
    check(ev[0].feature, "large peptide is a feature");
    const auto m = matches(ev[0], s);
    check(!has(m, "Arg6 1 + 0"), "M+6 isotope is not an Arg6 partner");
    check(!has(m, "Lys4 1 + 0"), "M+4 isotope is not a Lys4 partner");
    // A real Arg6 partner (1:1) on top of the tail is found; at 1:2 it is not (the tail rule is conservative).
    const auto ev2 = find({{M, 3, 100, 1e8}, {M + ARG6, 3, 100, 1e8}}, {query(M, 3, 100)}, s);
    check(has(matches(ev2[0], s), "Arg6 1 + 0"), "a real Arg6 partner on the tail is found");
  }

  // 3. A constant background ion is no feature.
  {
    const double M = 1200.6;
    const auto ev = find({{M, 2, -1, 1e7}, {M + LYS8, 2, -1, 1e7}}, {query(M, 2, 100)}, s);
    check(!ev[0].feature, "a constant ion is not a feature");
    check(ev[0].matches.empty(), "and has no partner");
  }

  // 4. No co-elution: the partner elutes 30 s later.
  {
    const double M = 1400.7;
    const auto ev = find({{M, 2, 100, 1e7}, {M + LYS8, 2, 130, 1e7}}, {query(M, 2, 100)}, s);
    check(ev[0].feature && !has(matches(ev[0], s), "Lys8 1 + 0"), "a partner that does not co-elute is no partner");
  }

  // 5. Lys4 n = 2 only: found as Lys4 n=2, not as Lys8.
  {
    const double M = 1800.9;
    const auto ev = find({{M, 2, 100, 1e7}, {M + 2 * LYS4, 2, 100, 1e7}}, {query(M, 2, 100)}, s);
    const auto m = matches(ev[0], s);
    check(has(m, "Lys4 2 + 0") && !has(m, "Lys8 1 + 0"), "2 x Lys4 is Lys4 n=2, not Lys8");
  }

  // 6. Ion mobility: a partner at another 1/K0 is no partner; at the same, it is.
  {
    const double M = 1500.75;
    const auto ev = find({{M, 2, 100, 1e7, 0.95}, {M + LYS8, 2, 100, 1e7, 1.10}}, {query(M, 2, 100, 0.95)}, s, true);
    check(ev[0].feature && ev[0].matches.empty(), "partner 0.15 V s/cm2 away is no partner");
    const auto ev2 = find({{M, 2, 100, 1e7, 0.95}, {M + LYS8, 2, 100, 1e7, 0.955}}, {query(M, 2, 100, 0.95)}, s, true);
    check(has(matches(ev2[0], s), "Lys8 1 + 0"), "partner at the same 1/K0 is found");
  }

  // 7. A partner at a decoy shift is a decoy pair.
  {
    const double M = 1300.65;
    const auto ev = find({{M, 2, 100, 1e7}, {M + LYS8 + s.decoy_offset, 2, 100, 1e7}}, {query(M, 2, 100)}, s);
    const auto m = matches(ev[0], s);
    check(has(m, "Lys8 1 + 2") && !has(m, "Lys8 1 + 0"), "a partner at Lys8 + decoy offset is the upper decoy");
    SP::Settings s1 = s;
    s1.features_min = 1;
    const SP::Call c = SP::summarise(ev, s1, nullptr);
    check(c.labels[2].pairs == 0 && std::fabs(c.labels[2].decoys - 0.5) < 1e-9, "decoys are the mean of the two decoy shifts");
  }

  // 10. Format 4: a precursor without a charge is looked up at 2..5; the MS1 envelope picks the charge.
  {
    SP::Settings s4 = s;
    s4.infer_charge = true;
    for (int zt : {2, 3, 4})
    {
      const double M = 2100.95;
      SP::Query q = query(M, zt, 100);
      q.z = 0;  // stated: none
      const auto ev = find({{M, zt, 100, 1e7}, {M + LYS8, zt, 100, 1e7}}, {q}, s4);
      int chosen = 0, n_feat = 0;
      for (const auto& e : ev)
        if (e.feature)
        {
          ++n_feat;
          chosen = e.z;
          check(e.inferred, "the chosen candidate is marked inferred");
          check(has(matches(e, s4), "Lys8 1 + 0"), "the Lys8 partner is found at the inferred charge " + std::to_string(zt));
        }
      check(n_feat == 1 && chosen == zt, "one candidate kept, at the true charge " + std::to_string(zt) + " (got " + std::to_string(chosen) + ")");
      SP::Settings s1 = s4;
      s1.features_min = 1;
      const SP::Call c = SP::summarise(ev, s1, nullptr);
      check(c.inferred == 1 && c.features == 1, "one inferred feature");
    }
    // without format 4 a chargeless precursor is not looked up
    SP::Query q = query(2100.95, 3, 100);
    q.z = 0;
    SP::Finder f({q}, s);
    check(f.chargeless() == 0 && f.lowCharge() == 1, "format 3: z = 0 is left out");
  }

  // 11. Format 4: an Arg6-window partner at heavy proline's 6.0138 Da is pro6, at 6.0201 Da Arg6.
  {
    SP::Settings s4 = s;
    s4.split_pro = true;
    s4.features_min = 1;
    s4.pairs_min = 1;
    s4.decoy_ratio = 1;
    s4.rate_min = 0;
    const double M = 1700.85, PRO6 = 6.013809;
    const auto evp = find({{M, 2, 100, 1e7}, {M + PRO6, 2, 100, 1e7}}, {query(M, 2, 100)}, s4);
    const auto eva = find({{M, 2, 100, 1e7}, {M + ARG6, 2, 100, 1e7}}, {query(M, 2, 100)}, s4);
    check(has(matches(evp[0], s4), "Arg6 1 + 0") && has(matches(eva[0], s4), "Arg6 1 + 0"), "both are Arg6-window matches");
    const SP::Call cp = SP::summarise(evp, s4, nullptr), ca = SP::summarise(eva, s4, nullptr);
    check(cp.labels[1].pro6 == 1 && cp.labels[1].pairs == 0, "6.0138 Da: pro6, not an Arg6 pair");
    check(ca.labels[1].pro6 == 0 && ca.labels[1].pairs == 1, "6.0201 Da: an Arg6 pair");
    const SP::Call c3 = SP::summarise(evp, [&] { SP::Settings x = s4; x.split_pro = false; return x; }(), nullptr);
    check(c3.labels[1].pairs == 1, "format 3 counts it as Arg6");
    // the median guard stays in format 4: an Arg6 call whose window median is heavy-proline-like is not assessable
    {
      const auto sh = SP::shifts(s4.decoy_offset);
      int a6 = 0;
      for (int k = 1; k < SP::NUM_SHIFTS; ++k)
        if (sh[static_cast<std::size_t>(k)].label == 1 && sh[static_cast<std::size_t>(k)].n == 1 && sh[static_cast<std::size_t>(k)].sign == 1 &&
            sh[static_cast<std::size_t>(k)].kind == 0)
          a6 = k;
      std::vector<SP::Evaluated> ev;
      for (int i = 0; i < 100; ++i)
      {
        SP::Evaluated e;
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + i;
        e.rt = 100;
        // 60 pro-like (6.0140), 40 Arg6-like (6.0200): split leaves 40 Arg6 pairs, the window median is 6.0140
        e.matches.push_back({a6, e.mono, 1.0, 1.0, i < 60 ? 6.0140 : 6.0200});
        ev.push_back(e);
      }
      const SP::Call c = SP::summarise(ev, s4, nullptr);
      check(c.labels[1].pro6 == 60 && c.labels[1].pairs == 40, "60 pro6, 40 Arg6 pairs");
      check(c.labels[1].call == "not_assessable" && c.labels[1].reason == "pro_conversion", "median guard: Arg6 not assessable");
      // format 5: the shift check reads the 40 Arg6 pairs' median (6.0200), not the window's (6.0140, heavy proline
      // included), so it passes and the median guard is still reached
      SP::Settings s5 = s4;
      SP::setV6(s5);
      const SP::Call c5 = SP::summarise(ev, s5, nullptr);
      check(std::fabs(c5.labels[1].shift_median - 6.0140) < 1e-9 && std::fabs(c5.labels[1].pairs_shift_median - 6.0200) < 1e-9,
            "format 5: the window median 6.0140, the Arg6 pairs' median 6.0200");
      check(c5.labels[1].shift_check == "pass" && c5.labels[1].call == "not_assessable" && c5.labels[1].reason == "pro_conversion",
            "format 5: Arg6 pairs at 6.0200 pass the shift check; the median guard makes Arg6 not assessable");
      // with no heavy proline in the window the two medians agree
      std::vector<SP::Evaluated> ev40(ev.begin() + 60, ev.end());
      const SP::Call c40 = SP::summarise(ev40, s5, nullptr);
      check(c40.labels[1].pro6 == 0 && c40.labels[1].shift_median == c40.labels[1].pairs_shift_median &&
                c40.labels[1].shift_check == "pass" && c40.labels[1].call == "present",
            "format 5: 40 Arg6 pairs alone: present");
      // a true Arg6 culture next to Arg10 (triple SILAC): the heavy-proline pairs do not pull the Arg6 pairs' shift check
      std::vector<SP::Evaluated> ev3 = ev;
      for (int i = 0; i < 60; ++i) ev3[static_cast<std::size_t>(i)].matches[0].measured = 6.0138;
      for (int i = 60; i < 100; ++i) ev3[static_cast<std::size_t>(i)].matches[0].measured = 6.0201;
      const SP::Call c3p = SP::summarise(ev3, s5, nullptr);
      check(c3p.labels[1].shift_check == "pass" && std::fabs(c3p.labels[1].pairs_shift_median - 6.0201) < 1e-9,
            "format 5: triple SILAC, the Arg6 pairs' median passes");
      // the rows say which median is which: format 5's Arg6.shift_median counts the 100 window pairs (heavy proline
      // included), Arg6.pairs_shift_median the 40 Arg6 pairs; format 4's shift_median row is unchanged
      {
        auto row = [](const std::vector<D::Row>& rs, const std::string& key) {
          for (const D::Row& r : rs)
            if (r.section == "ms1pair" && r.key == key) return r;
          return D::Row{};
        };
        SP::Call r5 = c5;
        r5.format = 5;
        const auto rows5 = SP::rows(r5, s5);
        const D::Row w = row(rows5, "Arg6.shift_median"), p = row(rows5, "Arg6.pairs_shift_median");
        check(w.value == "6.014" && w.n == "100" &&
                  w.description == "The measured mass difference of the 100 pairs in the Arg6 window (the 40 Arg6 pairs and the 60 "
                                   "heavy-proline pairs) has a median of 6.014 Da (Arg6: 6.020129, heavy proline: 6.0138); the "
                                   "pro_conversion guard reads it.",
              "format-5 Arg6.shift_median row: n 100, heavy proline included (" + w.n + ": " + w.description + ")");
        check(p.value == "6.02" && p.n == "40" &&
                  p.description == "The measured mass difference of the 40 pairs (the 60 heavy-proline pairs left out) has a "
                                   "median of 6.02 Da; the shift check reads it.",
              "format-5 Arg6.pairs_shift_median row: n 40, heavy proline left out (" + p.n + ": " + p.description + ")");
        check(row(rows5, "Lys8.shift_median").n == row(rows5, "Lys8.pairs_shift_median").n,
              "format 5: the other labels' two medians count the same pairs");
        SP::Call r4 = c;
        r4.format = 4;
        const D::Row w4 = row(SP::rows(r4, s4), "Arg6.shift_median");
        check(w4.value == "6.014" && w4.n == "40" &&
                  w4.description == "The pairs' measured mass difference has a median of 6.014 Da (Arg6: 6.020129).",
              "format-4 Arg6.shift_median row unchanged (" + w4.n + ": " + w4.description + ")");
      }
    }
  }

  // 8. 1+ precursors are not looked up.
  {
    const double M = 900.4;
    SP::Finder f({query(M, 1, 100), query(M, 2, 100)}, s);
    check(f.lowCharge() == 1, "one 1+ query left out");
  }

  // 9. The call rules on synthetic evaluations.
  {
    auto mk = [](std::size_t features, std::size_t pairs, std::size_t decoys, int label, std::size_t ends_k = 0,
                 std::size_t ends_r = 0) {
      std::vector<SP::Evaluated> ev;
      const auto sh = SP::shifts(0.08);
      auto shift_of = [&](int kind) {
        for (int k = 1; k < SP::NUM_SHIFTS; ++k)
          if (sh[static_cast<std::size_t>(k)].label == label && sh[static_cast<std::size_t>(k)].n == 1 &&
              sh[static_cast<std::size_t>(k)].sign == 1 && sh[static_cast<std::size_t>(k)].kind == kind)
            return k;
        return 0;
      };
      for (std::size_t i = 0; i < features; ++i)
      {
        SP::Evaluated e;
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + static_cast<double>(i);  // all distinct
        e.rt = 100;
        if (i < pairs) e.matches.push_back({shift_of(0), e.mono, 1.0, 1.0});
        if (i < ends_k) e.ends = SP::END_K;
        else if (i < ends_k + ends_r) e.ends = SP::END_R;
        if (i >= features - decoys) e.matches.push_back({shift_of(1), e.mono, 1.0, 1.0});
        ev.push_back(e);
      }
      return ev;
    };
    SP::Settings sc;
    {
      const SP::Call c = SP::summarise(mk(1000, 60, 20, 3), sc, nullptr);  // decoys = 10 (mean)
      check(c.labels[3].call == "present", "Arg10: 60 pairs, 10 decoys, rate 0.05: present");
    }
    {
      const SP::Call c = SP::summarise(mk(1000, 60, 60, 3), sc, nullptr);  // decoys = 30
      check(c.labels[3].call == "present", "decoy ratio exactly 2: present");
      const SP::Call c2 = SP::summarise(mk(1000, 60, 62, 3), sc, nullptr);  // decoys = 31
      check(c2.labels[3].call == "not_detected", "decoy ratio below 2: not detected");
    }
    // Tag ends: Arg10 pairs whose spectra end mostly in K are not Arg10.
    {
      const SP::Call c = SP::summarise(mk(1000, 60, 0, 3, 30, 30), sc, nullptr);
      check(c.labels[3].ends_check == "fail" && c.labels[3].call == "present", "Arg10 pairs ending half in K: ends_check fail, reported only");
      const SP::Call c2 = SP::summarise(mk(1000, 60, 0, 3, 5, 30), sc, nullptr);
      check(c2.labels[3].ends_check == "pass" && c2.labels[3].call == "present", "Arg10 pairs ending 30/35 in R: present");
      const SP::Call c3 = SP::summarise(mk(1000, 60, 0, 3, 10, 5), sc, nullptr);
      check(c3.labels[3].ends_check == "few" && c3.labels[3].call == "present", "15 ends: not checked, present");
    }
    {
      const SP::Call c = SP::summarise(mk(10000, 40, 0, 3), sc, nullptr);  // rate 0.004
      check(c.labels[3].call == "not_detected", "rate below 0.005: not detected");
    }
    {
      // no decoy at all: the ratio counts one (20 pairs >= 3 x 1)
      const SP::Call c0 = SP::summarise(mk(1000, 20, 0, 3), sc, nullptr);
      check(c0.labels[3].call == "present", "20 pairs, 0 decoys: present (ratio against one decoy)");
      SP::Settings s3 = sc;
      s3.decoy_ratio = 25;
      const SP::Call c1 = SP::summarise(mk(1000, 20, 0, 3), s3, nullptr);
      check(c1.labels[3].call == "not_detected", "ratio 25 against at least one decoy: 20 pairs not enough");
    }
    {
      const SP::Call c = SP::summarise(mk(1000, 19, 0, 3), sc, nullptr);
      check(c.labels[3].call == "not_detected", "19 pairs: not detected");
    }
    {
      const SP::Call c = SP::summarise(mk(150, 60, 0, 3), sc, nullptr);
      check(!c.called && c.reason == "few_features" && c.labels[3].call == "not_assessable", "150 features: no call");
    }
    // Heavy only by tag ends: Lys8 (unaliased) yes, Arg10 (aliased A+L) never.
    {
      D::Silac2Call e2;
      for (int l = 0; l < 4; ++l) e2.labels[static_cast<std::size_t>(l)].call = "not_detected";
      e2.labels[2].call = "present";
      e2.labels[2].share = 0.95;
      e2.labels[2].ci = {0.9, 0.98};
      e2.labels[3].call = "present";
      e2.labels[3].share = 0.99;
      e2.labels[3].ci = {0.95, 1.0};
      e2.labels[3].alias = "AL";
      const SP::Call c = SP::summarise(mk(1000, 0, 0, 2), sc, &e2);
      check(c.labels[2].call == "present" && c.labels[2].basis == "tag_ends", "Lys8 heavy only by tag ends");
      check(c.labels[3].call == "not_detected", "Arg10 never by tag ends (A+L alias)");
      e2.labels[2].share = 0.7;
      const SP::Call c2 = SP::summarise(mk(1000, 0, 0, 2), sc, &e2);
      check(c2.labels[2].call == "not_detected", "tag-end share 0.7 is not heavy only");
    }
    // y1 of the heavy form's MS2: Arg10 pairs whose heavy MS2 show the light R y1 are not Arg10.
    {
      const auto sh = SP::shifts(sc.decoy_offset);
      int heavy_side = 0;
      for (int k = 1; k < SP::NUM_SHIFTS; ++k)
        if (sh[static_cast<std::size_t>(k)].label == 3 && sh[static_cast<std::size_t>(k)].n == 1 &&
            sh[static_cast<std::size_t>(k)].sign == -1 && sh[static_cast<std::size_t>(k)].kind == 0)
          heavy_side = k;
      auto run_y1 = [&](std::uint8_t y1) {
        std::vector<SP::Evaluated> ev;
        for (int i = 0; i < 1000; ++i)
        {
          SP::Evaluated e;
          e.feature = true;
          e.z = 2;
          e.mono = 400.0 + i;
          e.rt = 100;
          e.y1 = y1;
          if (i < 60) e.matches.push_back({heavy_side, e.mono - 5.0, 1.0, 1.0});
          ev.push_back(e);
        }
        return SP::summarise(ev, sc, nullptr);
      };
      const SP::Call bad = run_y1(1u << 3);  // light R y1 only
      {
        // a failed y1 check is not undone by the heavy-only tag-end path
        D::Silac2Call e2;
        for (int l = 0; l < 4; ++l) e2.labels[static_cast<std::size_t>(l)].call = "not_detected";
        e2.labels[3].call = "present";
        e2.labels[3].share = 0.95;
        e2.labels[3].ci = {0.9, 0.98};  // no alias here on purpose: only the failed check stops it
        const SP::Call b2 = [&] {
          std::vector<SP::Evaluated> v;
          for (int i = 0; i < 1000; ++i)
          {
            SP::Evaluated e;
            e.feature = true;
            e.z = 2;
            e.mono = 400.0 + i;
            e.rt = 100;
            e.y1 = 1u << 3;
            if (i < 60) e.matches.push_back({heavy_side, e.mono - 5.0, 1.0, 1.0});
            v.push_back(e);
          }
          return SP::summarise(v, sc, &e2);
        }();
        check(b2.labels[3].y1_check == "fail" && b2.labels[3].call == "not_detected", "y1 fail is not overridden by tag ends");
      }
      check(bad.labels[3].y1_contradict == 60 && bad.labels[3].y1_check == "fail" && bad.labels[3].call == "not_detected",
            "heavy-form MS2 with the light R y1: Arg10 not detected");
      const SP::Call good = run_y1(1u << 5);  // R+10 y1 only
      check(good.labels[3].y1_confirm == 60 && good.labels[3].y1_check == "pass" && good.labels[3].call == "present",
            "heavy-form MS2 with the R+10 y1: Arg10 present");
      const SP::Call none = run_y1(0);
      check(none.labels[3].y1_check == "few" && none.labels[3].call == "present", "no y1 at all: not checked");

      // ---- format 5 (the v6 candidate): the y1 check on high-resolution MS2, both y1 ions confirm; the shift check ----
      SP::Settings s6 = sc;
      SP::setV6(s6);
      check(s6.y1_hires_only && s6.y1_both_confirms && std::fabs(s6.shift_tol - 0.002) < 1e-12, "setV6: the v6 rules");
      // ev: 1000 features, 60 Arg10 pairs found from the heavy form; per pair its y1 flags, ion-trap flag and the
      // measured shift (0: not measured)
      auto run6 = [&](const SP::Settings& st, std::uint8_t y1, bool lowres, double measured, int n_other_y1 = 0,
                      std::uint8_t other_y1 = 0) {
        std::vector<SP::Evaluated> ev;
        for (int i = 0; i < 1000; ++i)
        {
          SP::Evaluated e;
          e.feature = true;
          e.z = 2;
          e.mono = 400.0 + i;
          e.rt = 100;
          e.lowres = lowres;
          e.y1 = i < n_other_y1 ? other_y1 : y1;
          if (i < 60) e.matches.push_back({heavy_side, e.mono - 5.0, 1.0, 1.0, measured});
          ev.push_back(e);
        }
        return SP::summarise(ev, st, nullptr);
      };
      {
        // (a) ion-trap MS2 do not vote: the light R y1 on 60 ion-trap MS2 fails v5's check, not format 5's
        const SP::Call v5 = run6(sc, 1u << 3, true, 0);
        const SP::Call v6 = run6(s6, 1u << 3, true, 0);
        check(v5.labels[3].y1_check == "fail" && v5.labels[3].call == "not_detected", "v5: ion-trap y1 contradictions fail");
        check(v6.labels[3].y1_lowres == 60 && v6.labels[3].y1_contradict == 0 && v6.labels[3].y1_check == "few" &&
                  v6.labels[3].call == "present",
              "format 5: ion-trap MS2 are counted apart and do not vote");
        // high-resolution MS2 still vote
        const SP::Call hr = run6(s6, 1u << 3, false, 0);
        check(hr.labels[3].y1_contradict == 60 && hr.labels[3].y1_check == "fail" && hr.labels[3].call == "not_detected",
              "format 5: high-resolution MS2 with the light R y1 still fail");
      }
      {
        // (a) MS2 with both y1 ions confirm in format 5; v5 left them out
        const std::uint8_t both = (1u << 3) | (1u << 5);
        // 40 with both, 20 with the light one only: v5 1 vs 0 ... (both not counted): 0 confirm / 20 -> fail
        const SP::Call v5 = run6(sc, 1u << 3, false, 0, 40, both);
        const SP::Call v6 = run6(s6, 1u << 3, false, 0, 40, both);
        check(v5.labels[3].y1_both == 40 && v5.labels[3].y1_check == "fail", "v5: both y1 ions do not confirm");
        check(v6.labels[3].y1_both == 40 && v6.labels[3].y1_contradict == 20 && v6.labels[3].y1_check == "pass" &&
                  v6.labels[3].call == "present",
              "format 5: both y1 ions confirm (40 of 60)");
        // the y1_check row counts what the check counted: format 5 the 60 MS2 (40 with both y1 ions), format 4 the 20
        SP::Call c6 = v6;
        c6.format = 5;
        const auto r6 = SP::rows(c6, s6);
        auto row = [](const std::vector<D::Row>& rs, const std::string& key) {
          for (const D::Row& r : rs)
            if (r.section == "ms1pair" && r.key == key) return r;
          return D::Row{};
        };
        const D::Row y6 = row(r6, "Arg10.y1_check");
        check(y6.value == "pass" && y6.n == "60" && y6.description.find("40 of 60") != std::string::npos,
              "format-5 y1_check row: n 60, 40 of 60 confirm (" + y6.n + ": " + y6.description + ")");
        SP::Call c4 = v5;
        c4.format = 4;
        const D::Row y4 = row(SP::rows(c4, sc), "Arg10.y1_check");
        check(y4.value == "fail" && y4.n == "20" && y4.description == "Fewer than 0.5 of them show the heavy y1: the heavy forms are not Arg10-labelled.",
              "format-4 y1_check row unchanged: n 20 (" + y4.n + ": " + y4.description + ")");
      }
      {
        // (b) the shift check: median 10.0083 passes, 10.0123 (4 mDa off) fails, no measured shift is not checked
        const SP::Call ok = run6(s6, 1u << 5, false, 10.0083);
        const SP::Call off = run6(s6, 1u << 5, false, 10.0123);
        const SP::Call none6 = run6(s6, 1u << 5, false, 0);
        check(ok.labels[3].shift_check == "pass" && ok.labels[3].call == "present", "format 5: shift 10.0083 passes");
        check(off.labels[3].shift_check == "fail" && off.labels[3].call == "not_detected" && off.labels[3].basis == "-",
              "format 5: a median 4 mDa off the label fails");
        check(none6.labels[3].shift_check.empty() && none6.labels[3].call == "present", "format 5: no measured shift, no check");
        const SP::Call v5 = run6(sc, 1u << 5, false, 10.0123);
        check(v5.labels[3].shift_check.empty() && v5.labels[3].call == "present", "v5: no shift check");
        // the rows of format 5 name the new checks
        SP::Call c = off;
        c.format = 5;
        const auto r = SP::rows(c, s6);
        check(value(r, "ms1pair", "Arg10.shift_check") == "fail" && value(r, "ms1pair", "Arg10.y1_both") == "0" &&
                  value(r, "ms1pair", "Arg10.y1_low_res") == "0" && value(r, "silac5", "silac") == "none",
              "format-5 rows: shift_check, y1_both, y1_low_res, section silac5");
        SP::Call c4 = off;
        c4.format = 4;
        check(value(SP::rows(c4, sc), "ms1pair", "Arg10.shift_check").rfind("<missing", 0) == 0, "format-4 rows have no shift check row");
      }
    }
    // Arg6 pair classification and y1 validation must use compatible evidence.
    {
      SP::Settings st;
      st.split_pro = true;
      SP::setV7(st);
      const auto shifts = SP::shifts(st.decoy_offset);
      int arg6_heavy = 0;
      for (int i = 1; i < SP::NUM_SHIFTS; ++i)
      {
        const auto& shift = shifts[static_cast<std::size_t>(i)];
        if (shift.label == 1 && shift.n == 1 && shift.kind == 0 && shift.sign == -1) arg6_heavy = i;
      }

      const double arg6_mass = SP::labels()[1].delta;
      std::vector<SP::Evaluated> features(200);
      for (std::size_t i = 0; i < features.size(); ++i)
      {
        auto& e = features[i];
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + static_cast<double>(i);
        e.rt = 100;
        if (i < 20) e.matches.push_back({arg6_heavy, e.mono - arg6_mass / e.z, 1, 1, arg6_mass});
      }

      features[0].y1 = 1u << 5;  // R+10 only
      features[0].lowres = true;
      auto call = SP::summarise(features, st, nullptr).labels[1];
      check(call.pairs == 20 && call.pro6 == 0 && call.call == "present",
            "ion-trap y1 cannot classify an exact Arg6 pair as Pro6");
      features[0].lowres = false;
      call = SP::summarise(features, st, nullptr).labels[1];
      check(call.pairs == 19 && call.pro6 == 1 && call.call == "not_detected",
            "high-resolution R+10 y1 can still classify a pair as Pro6");

      features[0].y1 = 0;
      constexpr double pro6_mass = 6.013809;
      for (std::size_t i = 20; i < 30; ++i)
      {
        auto& e = features[i];
        e.y1 = 1u << 3;  // light R only, on a pair classified as Pro6
        e.matches.push_back({arg6_heavy, e.mono - pro6_mass / e.z, 1, 1, pro6_mass});
      }
      call = SP::summarise(features, st, nullptr).labels[1];
      check(call.pairs == 20 && call.pro6 == 10 && call.y1_contradict == 0 && call.call == "present",
            "y1 from excluded Pro6 pairs cannot veto the retained Arg6 pairs");
    }

    // y1Flags: a peak at the K+8 y1 above 5 % of the base peak, R y1 below it.
    {
      const auto& y = SP::y1Masses();
      check(std::fabs(y[3] - 175.11895) < 1e-3 && std::fabs(y[5] - 185.1272) < 1e-3, "y1 of R and R+10");
      const std::vector<double> mz{y[2] + 0.001, y[3], 500.0};
      const std::vector<float> in{100.f, 40.f, 1000.f};
      const std::uint8_t f = SP::y1Flags(mz.data(), in.data(), mz.size());
      check(f == (1u << 2), "y1Flags: K+8 at 10 % (6 ppm off) yes, R at 4 % no");
      const std::vector<float> zero{0.f, 0.f, 0.f};
      check(SP::y1Flags(mz.data(), zero.data(), mz.size()) == 0, "y1Flags: zero intensities are no peaks");
    }
    {
      const SP::Call c = SP::noMs1("mgf_input");
      const auto r = SP::rows(c, sc);
      check(value(r, "silac3", "status") == "no_call" && value(r, "silac3", "reason") == "no_ms1", "no MS1: no_call no_ms1");
      check(value(r, "ms1pair", "Lys8.call") == "not_assessable", "no MS1: labels not assessable");
      check(value(r, "ms1pair", "format") == "3", "format row");
    }
  }

  // 12. Format 4: the MS1 check of a heavy-only (tag-end) call.
  {
    // 12a. evaluate(): a Lys8 peptide at 99 % atom purity carries a light-atom form one spacing below (8 % here);
    // an unlabelled one has nothing there. Both are measured; the decoy (two spacings below) is empty.
    {
      const double M = 1500.0;
      SP::Settings s4e = s;
      s4e.heavy_ms1 = true;
      std::vector<Env> envs{{M, 2, 100, 1e6}, {M - SP::C13_DELTA, 2, 100, 0.08e6}, {M + 300.0, 2, 100, 1e6}};
      const auto ev = find(envs, {query(M, 2, 100), query(M + 300.0, 2, 100)}, s4e);
      bool lab = false, plain = false;
      for (const SP::Evaluated& e : ev)
      {
        if (!e.feature) continue;
        if (std::fabs((e.mono - PROTON) * 2 - M) < 0.01)
        {
          lab = e.enr > 0.06 && e.enr < 0.1 && e.enr_corr > 0.9 && e.enr_both >= 3 && e.enr2 < 0.01;
        }
        if (std::fabs((e.mono - PROTON) * 2 - (M + 300.0)) < 0.01) plain = e.enr >= 0 && e.enr < 0.001;
      }
      check(lab, "enrichment peak of a labelled precursor: about 0.08 of the monoisotopic peak, co-eluting");
      check(plain, "no enrichment peak on an unlabelled precursor");
      // the precursor stated one isotope above its monoisotopic peak (r = -1): measured below the true mono
      const auto ev1 = find(envs, {query(M + SP::C13_DELTA, 2, 100)}, s4e);
      check(!ev1.empty() && ev1[0].feature && std::fabs((ev1[0].mono - PROTON) * 2 - M) < 0.01 && ev1[0].enr > 0.06 &&
                ev1[0].enr < 0.1 && ev1[0].enr2 < 0.01,
            "r = -1: the enrichment peak is measured below the corrected monoisotopic peak");
      // formats 1-3 do not compute it
      const auto ev3 = find(envs, {query(M, 2, 100)}, s);
      check(!ev3.empty() && ev3[0].feature && ev3[0].enr < 0, "format 3: the enrichment peak is not measured");
    }
    // 12b. summarise(): Lys8 heavy only by tag ends, now with the MS1 check (format 4).
    D::Silac2Call e2;
    for (int l = 0; l < 4; ++l) e2.labels[static_cast<std::size_t>(l)].call = "not_detected";
    e2.labels[2].call = "present";
    e2.labels[2].share = 0.95;
    e2.labels[2].ci = {0.9, 0.98};
    const auto sh = SP::shifts(s.decoy_offset);
    auto lys8_light = [&](int kind) {
      for (int k = 1; k < SP::NUM_SHIFTS; ++k)
        if (sh[static_cast<std::size_t>(k)].label == 2 && sh[static_cast<std::size_t>(k)].n == 1 &&
            sh[static_cast<std::size_t>(k)].sign == -1 && sh[static_cast<std::size_t>(k)].kind == kind)
          return k;
      return 0;
    };
    // features: 1000, of them `he` with a K+8 tag end; `enr` of those with an enrichment peak, `enr2` with one at M-2,
    // `partners` with a light partner, `pdec` with a partner at the lower decoy shift
    auto mk = [&](std::size_t he, std::size_t enr, std::size_t enr2, std::size_t partners, std::size_t pdec) {
      std::vector<SP::Evaluated> ev;
      for (std::size_t i = 0; i < 1000; ++i)
      {
        SP::Evaluated e;
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + static_cast<double>(i);
        e.rt = 100;
        e.enr = 0.0;
        e.enr2 = 0.0;
        if (i < he)
        {
          e.heavy = 4u;  // Lys8
          if (i < enr) { e.enr = 0.1; e.enr_corr = 0.95; e.enr_both = 10; }
          if (i < enr2) { e.enr2 = 0.1; e.enr2_corr = 0.95; e.enr2_both = 10; }
          if (i < partners) e.matches.push_back({lys8_light(0), e.mono - 4.0, 1.0, 1.0});
          if (i < pdec) e.matches.push_back({lys8_light(1), e.mono - 4.0, 1.0, 1.0});
        }
        ev.push_back(e);
      }
      return ev;
    };
    SP::Settings s4;
    s4.infer_charge = s4.split_pro = s4.heavy_ms1 = true;
    {
      const SP::Call c = SP::summarise(mk(100, 45, 3, 0, 0), s4, &e2);
      check(c.labels[2].he_features == 100 && c.labels[2].he_enr == 45 && c.labels[2].he_enr_decoys == 3,
            "heavy-end features and their enrichment peaks are counted");
      check(c.labels[2].ms1_check == "pass" && c.labels[2].call == "present" && c.labels[2].basis == "tag_ends",
            "45 of 100 heavy-end features with enrichment peaks: MS1 check pass, Lys8 by tag ends");
    }
    {
      const SP::Call c = SP::summarise(mk(100, 0, 0, 0, 0), s4, &e2);
      check(c.labels[2].ms1_check == "fail" && c.labels[2].call == "not_detected",
            "no enrichment peak and no light partner: MS1 check fail, no heavy-only call");
      const SP::Call c3 = SP::summarise(mk(100, 0, 0, 0, 0), s, &e2);
      check(c3.labels[2].call == "present" && c3.labels[2].basis == "tag_ends" && c3.labels[2].ms1_check.empty(),
            "format 3 (no heavy_ms1): the tag-end call stands as before, nothing checked");
    }
    {
      const SP::Call c = SP::summarise(mk(19, 19, 0, 19, 0), s4, &e2);
      check(c.labels[2].ms1_check == "few" && c.labels[2].call == "not_detected", "19 heavy-end features: few, no heavy-only call");
    }
    {
      const SP::Call c = SP::summarise(mk(200, 30, 0, 0, 0), s4, &e2);
      check(c.labels[2].ms1_check == "fail", "enrichment peaks on 0.15 of the heavy-end features (below 0.2): fail");
      const SP::Call c2 = SP::summarise(mk(200, 40, 0, 0, 0), s4, &e2);
      check(c2.labels[2].ms1_check == "pass", "enrichment peaks on 0.2 of the heavy-end features: pass");
    }
    {
      const SP::Call c = SP::summarise(mk(100, 40, 21, 0, 0), s4, &e2);
      check(c.labels[2].ms1_check == "fail", "40 enrichment peaks against 21 at M-2: below 2 x the decoys, fail");
    }
    {
      const SP::Call c = SP::summarise(mk(100, 0, 0, 25, 2), s4, &e2);
      check(c.labels[2].he_pairs == 25 && c.labels[2].he_pair_decoys == 1.0 && c.labels[2].ms1_check == "pass" &&
                c.labels[2].call == "present",
            "25 heavy-end features with light partners (decoys 1): pass");
      const SP::Call c2 = SP::summarise(mk(100, 0, 0, 25, 26), s4, &e2);  // decoy mean 13
      check(c2.labels[2].ms1_check == "fail", "25 light partners against 13 decoy partners: fail");
    }
    {
      // a light partner at the upper decoy shift counts as a decoy as well (mean of the two kinds)
      auto lys8_upper = lys8_light(2);
      std::vector<SP::Evaluated> ev = mk(100, 0, 0, 25, 0);
      for (std::size_t i = 0; i < 26; ++i) ev[i].matches.push_back({lys8_upper, ev[i].mono - 4.0, 1.0, 1.0});
      const SP::Call c = SP::summarise(ev, s4, &e2);
      check(c.labels[2].he_pair_decoys == 13.0 && c.labels[2].ms1_check == "fail", "26 upper-decoy partners: decoys 13, 25 partners fail");
    }
    {
      // not measured (enr < 0) is out of the share's denominator: 30 peaks of 100 measured pass, of 200 they would not
      std::vector<SP::Evaluated> ev = mk(200, 30, 0, 0, 0);
      for (std::size_t i = 100; i < 200; ++i) ev[i].enr = ev[i].enr2 = -1;
      const SP::Call c = SP::summarise(ev, s4, &e2);
      check(c.labels[2].he_enr_n == 100 && c.labels[2].he_enr == 30 && c.labels[2].ms1_check == "pass",
            "unmeasured heavy-end features are not in the denominator of the enrichment share");
    }
    {
      // duplicates (two MS2 of one peptide) merge into one feature: the heavy end of one, the enrichment peak of the other
      std::vector<SP::Evaluated> ev;
      for (std::size_t i = 0; i < 1000; ++i)
      {
        SP::Evaluated e;
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + static_cast<double>(i);
        e.rt = 100;
        e.enr = e.enr2 = 0.0;
        ev.push_back(e);
      }
      for (std::size_t i = 0; i < 30; ++i)
      {
        ev[i].heavy = 4u;
        SP::Evaluated d = ev[i];
        d.heavy = 0;
        d.rt = 110;
        d.enr = 0.1; d.enr_corr = 0.95; d.enr_both = 10;
        ev.push_back(d);
      }
      const SP::Call c = SP::summarise(ev, s4, &e2);
      check(c.features == 1000 && c.labels[2].he_features == 30 && c.labels[2].he_enr == 30 && c.labels[2].ms1_check == "pass",
            "duplicates merge: heavy end and enrichment peak from two MS2 of one feature count once, together");
    }
    {
      // a heavy-only call supported by light partners while the MS1-pair call itself fails (rate below 0.005)
      std::vector<SP::Evaluated> ev = mk(100, 0, 0, 25, 0);
      for (std::size_t i = 1000; i < 10000; ++i)
      {
        SP::Evaluated e;
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + static_cast<double>(i);
        e.rt = 100;
        ev.push_back(e);
      }
      const SP::Call c = SP::summarise(ev, s4, &e2);
      check(c.labels[2].ms1_check == "pass" && c.labels[2].call == "present" && c.labels[2].basis == "tag_ends",
            "light partners carry the MS1 check; the call is by tag ends (MS1 pairs alone fail on the rate)");
    }
    {
      D::Silac2Call ends;
      auto& arg10 = ends.labels[3];
      arg10.alias = "AL";
      arg10.route = "y";
      arg10.call = "present";
      arg10.share = 0.99;
      arg10.ci[0] = 0.95;
      auto features = mk(100, 45, 3, 0, 0);
      for (std::size_t i = 0; i < 100; ++i)
      {
        features[i].heavy = 1u << 3;
        features[i].y1 = 1u << 5;
      }
      check(SP::summarise(features, s4, &ends).labels[3].call == "present",
            "Arg10 y1 and enrichment resolve an AL alias");
      for (auto& feature : features) feature.lowres = true;
      check(SP::summarise(features, s4, &ends).labels[3].call == "not_detected",
            "ion-trap y1 cannot resolve an AL alias");
      for (auto& feature : features)
      {
        feature.lowres = false;
        feature.y1 = (1u << 5) | (1u << 3);
      }
      check(SP::summarise(features, s4, &ends).labels[3].call == "not_detected",
            "mixed light and heavy y1 cannot resolve an AL alias");
    }
    {
      SP::Settings exact = s4;
      SP::setV7(exact);
      auto features = mk(100, 0, 0, 25, 0);
      for (auto& feature : features)
        for (auto& match : feature.matches) match.measured = SP::labels()[2].delta + 0.004;
      auto call = SP::summarise(features, exact, &e2).labels[2];
      check(call.shift_check == "fail" && call.call == "not_detected",
            "off-mass pairs cannot support the tag-end fallback");
      features = mk(100, 45, 3, 25, 0);
      for (auto& feature : features)
        for (auto& match : feature.matches) match.measured = SP::labels()[2].delta + 0.004;
      call = SP::summarise(features, exact, &e2).labels[2];
      check(call.shift_check == "fail" && call.call == "present" && call.basis == "tag_ends",
            "independent enrichment can support the fallback despite off-mass pairs");
    }
    {
      // the description says why a tag-end call was not made
      SP::Call c = SP::summarise(mk(100, 0, 0, 0, 0), s4, &e2);
      c.format = 4;
      const auto r = SP::rows(c, s4);
      bool said = false;
      for (const D::Row& x : r)
        if (x.section == "ms1pair" && x.key == "Lys8.call") said = x.description.find("no MS1 support") != std::string::npos;
      check(c.labels[2].ends_unsupported && said, "not detected: the description names the missing MS1 support");
    }
    {
      // the rows: format 4 reports the check
      SP::Call c = SP::summarise(mk(100, 45, 3, 0, 0), s4, &e2);
      c.format = 4;
      const auto r = SP::rows(c, s4);
      check(value(r, "ms1pair", "Lys8.ms1_check") == "pass" && value(r, "ms1pair", "Lys8.heavy_ends") == "100" &&
                value(r, "ms1pair", "Lys8.heavy_enrichment") == "45",
            "format-4 rows carry the MS1 check");
      SP::Call c3 = SP::summarise(mk(100, 45, 3, 0, 0), s, &e2);
      c3.format = 3;
      check(value(SP::rows(c3, s), "ms1pair", "Lys8.ms1_check").rfind("<missing", 0) == 0, "format-3 rows have no MS1 check row");
    }
  }

  if (failures)
  {
    std::cerr << failures << " failure(s)\n";
    return 1;
  }
  std::cout << "silac3_test: all checks passed\n";
  return 0;
}
