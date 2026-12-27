// SILAC from MS1 precursor pairs (FASTAG_LABEL_FORMAT=5; the 2026-12-24 redesign).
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
//   9. the call: pairs, decoy ratio, excess rate, few features, no MS1; present
//      only when the y1 check or the tag-end check passes, unconfirmed otherwise;
//      no heavy-only call by tag ends;
//  13. the 6.020129 Da shift is "Arg6 or Lys6"; y1 ions or tag ends name the residue.
// Synthetic evidence pins the rules; it does not choose a default.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "SilacPairs.h"

#include <OpenMS/CONCEPT/Constants.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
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

/// Every field of two evaluations, exactly (the batches must not change a bit).
static bool sameEvaluated(const SP::Evaluated& a, const SP::Evaluated& b)
{
  if (a.feature != b.feature || a.mono != b.mono || a.z != b.z || a.rt != b.rt || a.im != b.im || a.ends != b.ends ||
      a.y1 != b.y1 || a.group != b.group || a.inferred != b.inferred || a.pmax != b.pmax || a.half != b.half || a.p0 != b.p0 ||
      a.p1 != b.p1 || a.lowres != b.lowres || a.scans != b.scans || a.matches.size() != b.matches.size())
    return false;
  for (std::size_t i = 0; i < a.matches.size(); ++i)
  {
    const SP::Match &x = a.matches[i], &y = b.matches[i];
    if (x.shift != y.shift || x.light_mono != y.light_mono || x.heavy != y.heavy || x.light != y.light || x.measured != y.measured)
      return false;
  }
  return true;
}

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
    const auto ev = find(envs, {query(M, 2, 98, -1, SP::END_K), query(M + LYS8, 2, 101, -1, SP::END_K8)}, s);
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
    const SP::Call c = SP::summarise(ev, s1);
    check(c.features == 2, "two distinct features (light and heavy)");
    check(c.labels[2].pairs == 1, "the pair counts once");
    check(c.labels[2].pairs_heavy_prec == 1, "the pair was also found from the heavy MS2");
    check(std::fabs(c.labels[2].heavy_fraction - 0.5) < 0.05, "heavy fraction about 0.5 for 1:1");
    check(c.labels[2].ends_agree == 1, "the heavy MS2 ends in K+8: agrees with Lys8 (the light MS2's K end does not vote)");
    check(c.labels[2].ends_check == "few" && c.labels[2].y1_check == "few" && c.labels[2].call == "unconfirmed" &&
              c.labels[2].basis == "ms1_pairs",
          "Lys8 by MS1 pairs alone (no y1, one tag end): unconfirmed");
    check(c.labels[0].pairs == 0 && c.labels[1].pairs == 0 && c.labels[3].pairs == 0, "no other label");
    check(c.called && c.silac == "none" && c.unconfirmed == "Lys8", "run call: no label present, Lys8 unconfirmed");
    s1.ends_min = 1;  // the one K+8 end now counts: the tag-end check passes and confirms
    const SP::Call cp = SP::summarise(ev, s1);
    check(cp.labels[2].ends_check == "pass" && cp.labels[2].call == "present" && cp.silac == "Lys8" && cp.unconfirmed == "none",
          "Lys8 with the tag-end check passed: present");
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
    const SP::Call c = SP::summarise(ev, s1);
    check(has(matches(ev[0], s), "Lys8 1 + 0") && has(matches(ev[1], s), "Lys8 1 - 0"), "both MS2 find the pair 30 s apart");
    check(c.labels[2].pairs == 1, "MS2 30 s apart: one pair");
  }

  // 2. Arg6 = exactly the light M+6: an unlabelled 4 kDa peptide's tail is no partner.
  {
    const double M = 4000.1;
    const auto ev = find({{M, 3, 100, 1e8}}, {query(M, 3, 100)}, s);
    check(ev[0].feature, "large peptide is a feature");
    const auto m = matches(ev[0], s);
    check(!has(m, "Arg6 or Lys6 1 + 0"), "M+6 isotope is not an Arg6 partner");
    check(!has(m, "Lys4 1 + 0"), "M+4 isotope is not a Lys4 partner");
    // A real Arg6 partner (1:1) on top of the tail is found; at 1:2 it is not (the tail rule is conservative).
    const auto ev2 = find({{M, 3, 100, 1e8}, {M + ARG6, 3, 100, 1e8}}, {query(M, 3, 100)}, s);
    check(has(matches(ev2[0], s), "Arg6 or Lys6 1 + 0"), "a real Arg6 partner on the tail is found");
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
    const SP::Call c = SP::summarise(ev, s1);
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
      const SP::Call c = SP::summarise(ev, s1);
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
    check(has(matches(evp[0], s4), "Arg6 or Lys6 1 + 0") && has(matches(eva[0], s4), "Arg6 or Lys6 1 + 0"), "both are Arg6-window matches");
    const SP::Call cp = SP::summarise(evp, s4), ca = SP::summarise(eva, s4);
    check(cp.labels[1].pro6 == 1 && cp.labels[1].pairs == 0, "6.0138 Da: pro6, not an Arg6 pair");
    check(ca.labels[1].pro6 == 0 && ca.labels[1].pairs == 1, "6.0201 Da: an Arg6 pair");
    const SP::Call c3 = SP::summarise(evp, [&] { SP::Settings x = s4; x.split_pro = false; return x; }());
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
      const SP::Call c = SP::summarise(ev, s4);
      check(c.labels[1].pro6 == 60 && c.labels[1].pairs == 40, "60 pro6, 40 Arg6 pairs");
      check(c.labels[1].call == "not_assessable" && c.labels[1].reason == "pro_conversion", "median guard: Arg6 not assessable");
      // format 5: the shift check reads the 40 Arg6 pairs' median (6.0200), not the window's (6.0140, heavy proline
      // included), so it passes and the median guard is still reached
      SP::Settings s5 = s4;
      SP::setV6(s5);
      const SP::Call c5 = SP::summarise(ev, s5);
      check(std::fabs(c5.labels[1].shift_median - 6.0140) < 1e-9 && std::fabs(c5.labels[1].pairs_shift_median - 6.0200) < 1e-9,
            "format 5: the window median 6.0140, the Arg6 pairs' median 6.0200");
      check(c5.labels[1].shift_check == "pass" && c5.labels[1].call == "not_assessable" && c5.labels[1].reason == "pro_conversion",
            "format 5: Arg6 pairs at 6.0200 pass the shift check; the median guard makes Arg6 not assessable");
      // with no heavy proline in the window the two medians agree
      std::vector<SP::Evaluated> ev40(ev.begin() + 60, ev.end());
      const SP::Call c40 = SP::summarise(ev40, s5);
      check(c40.labels[1].pro6 == 0 && c40.labels[1].shift_median == c40.labels[1].pairs_shift_median &&
                c40.labels[1].shift_check == "pass" && c40.labels[1].call == "unconfirmed",
            "format 5: 40 Arg6 pairs alone pass the shift check (unconfirmed: no y1, no tag ends)");
      // a true Arg6 culture next to Arg10 (triple SILAC): the heavy-proline pairs do not pull the Arg6 pairs' shift check
      std::vector<SP::Evaluated> ev3 = ev;
      for (int i = 0; i < 60; ++i) ev3[static_cast<std::size_t>(i)].matches[0].measured = 6.0138;
      for (int i = 60; i < 100; ++i) ev3[static_cast<std::size_t>(i)].matches[0].measured = 6.0201;
      const SP::Call c3p = SP::summarise(ev3, s5);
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
        const D::Row w = row(rows5, "Arg6 or Lys6.shift_median"), p = row(rows5, "Arg6 or Lys6.pairs_shift_median");
        check(w.value == "6.014" && w.n == "100" &&
                  w.description == "The measured mass difference of the 100 pairs in the Arg6 or Lys6 window (the 40 Arg6 or Lys6 "
                                   "pairs and the 60 heavy-proline pairs) has a median of 6.014 Da (Arg6 or Lys6: 6.020129, heavy "
                                   "proline: 6.0138); the pro_conversion guard reads it.",
              "format-5 Arg6.shift_median row: n 100, heavy proline included (" + w.n + ": " + w.description + ")");
        check(p.value == "6.02" && p.n == "40" &&
                  p.description == "The measured mass difference of the 40 pairs (the 60 heavy-proline pairs left out) has a "
                                   "median of 6.02 Da; the shift check reads it.",
              "format-5 Arg6.pairs_shift_median row: n 40, heavy proline left out (" + p.n + ": " + p.description + ")");
        check(row(rows5, "Lys8.shift_median").n == row(rows5, "Lys8.pairs_shift_median").n,
              "format 5: the other labels' two medians count the same pairs");
        SP::Call r4 = c;
        r4.format = 4;
        const D::Row w4 = row(SP::rows(r4, s4), "Arg6 or Lys6.shift_median");
        check(w4.value == "6.014" && w4.n == "40" &&
                  w4.description == "The pairs' measured mass difference has a median of 6.014 Da (Arg6 or Lys6: 6.020129).",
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
    // The pairs are found from the heavy form's MS2; the first ends_k of them have a light R tag end, the next
    // ends_r an R+10 one.
    auto mk = [](std::size_t features, std::size_t pairs, std::size_t decoys, int label, std::size_t ends_k = 0,
                 std::size_t ends_r = 0) {
      std::vector<SP::Evaluated> ev;
      const auto sh = SP::shifts(0.08);
      auto shift_of = [&](int kind) {
        for (int k = 1; k < SP::NUM_SHIFTS; ++k)
          if (sh[static_cast<std::size_t>(k)].label == label && sh[static_cast<std::size_t>(k)].n == 1 &&
              sh[static_cast<std::size_t>(k)].sign == -1 && sh[static_cast<std::size_t>(k)].kind == kind)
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
        if (i < ends_k) e.ends = SP::END_R;
        else if (i < ends_k + ends_r) e.ends = SP::END_R10;
        if (i >= features - decoys) e.matches.push_back({shift_of(1), e.mono, 1.0, 1.0});
        ev.push_back(e);
      }
      return ev;
    };
    SP::Settings sc;
    {
      const SP::Call c = SP::summarise(mk(1000, 60, 20, 3), sc);  // decoys = 10 (mean)
      check(c.labels[3].call == "unconfirmed" && c.labels[3].basis == "ms1_pairs" && c.silac == "none" && c.unconfirmed == "Arg10",
            "Arg10: 60 pairs, 10 decoys, rate 0.05, no y1 and no tag ends: unconfirmed");
    }
    {
      const SP::Call c = SP::summarise(mk(1000, 60, 60, 3), sc);  // decoys = 30
      check(c.labels[3].call == "unconfirmed", "decoy ratio exactly 2: the pair rule holds");
      const SP::Call c2 = SP::summarise(mk(1000, 60, 62, 3), sc);  // decoys = 31
      check(c2.labels[3].call == "not_detected", "decoy ratio below 2: not detected");
    }
    // Tag ends confirm, they do not veto: a failed or silent ends check leaves the label unconfirmed, not undetected.
    {
      const SP::Call c = SP::summarise(mk(1000, 60, 0, 3, 30, 30), sc);
      check(c.labels[3].ends_check == "fail" && c.labels[3].call == "unconfirmed", "Arg10 heavy forms ending half in light R: ends_check fail, no veto, unconfirmed");
      const SP::Call c2 = SP::summarise(mk(1000, 60, 0, 3, 5, 30), sc);
      check(c2.labels[3].ends_check == "pass" && c2.labels[3].call == "present" && c2.silac == "Arg10" && c2.unconfirmed == "none",
            "Arg10 heavy forms ending 30/35 in R+10: present");
      const SP::Call c3 = SP::summarise(mk(1000, 60, 0, 3, 10, 5), sc);
      check(c3.labels[3].ends_check == "few" && c3.labels[3].call == "unconfirmed", "15 ends: not checked, unconfirmed");
      // the rows: the call value, its sentence, and the run section's unconfirmed row
      SP::Call r = c;
      r.format = 5;
      const auto rs = SP::rows(r, sc);
      std::string said;
      for (const D::Row& x : rs)
        if (x.section == "ms1pair" && x.key == "Arg10.call") said = x.description;
      check(value(rs, "ms1pair", "Arg10.call") == "unconfirmed" && value(rs, "ms1pair", "Arg10.basis") == "ms1_pairs" &&
                value(rs, "silac5", "silac") == "none" && value(rs, "silac5", "unconfirmed") == "Arg10" &&
                said.find("neither the y1 check (few), the contrast check (few) nor the tag-end check (fail) passes") != std::string::npos,
            "rows: Arg10 unconfirmed, silac none, unconfirmed Arg10 (" + said + ")");
      SP::Call r2 = c2;
      r2.format = 5;
      const auto rs2 = SP::rows(r2, sc);
      check(value(rs2, "ms1pair", "Arg10.call") == "present" && value(rs2, "silac5", "silac") == "Arg10" &&
                value(rs2, "silac5", "unconfirmed") == "none",
            "rows: Arg10 present, unconfirmed none");
    }
    {
      const SP::Call c = SP::summarise(mk(10000, 40, 0, 3), sc);  // rate 0.004
      check(c.labels[3].call == "not_detected", "rate below 0.005: not detected");
    }
    {
      // no decoy at all: the ratio counts one (20 pairs >= 3 x 1)
      const SP::Call c0 = SP::summarise(mk(1000, 20, 0, 3), sc);
      check(c0.labels[3].call == "unconfirmed", "20 pairs, 0 decoys: the pair rule holds (ratio against one decoy)");
      SP::Settings s3 = sc;
      s3.decoy_ratio = 25;
      const SP::Call c1 = SP::summarise(mk(1000, 20, 0, 3), s3);
      check(c1.labels[3].call == "not_detected", "ratio 25 against at least one decoy: 20 pairs not enough");
    }
    {
      const SP::Call c = SP::summarise(mk(1000, 19, 0, 3), sc);
      check(c.labels[3].call == "not_detected", "19 pairs: not detected");
    }
    {
      const SP::Call c = SP::summarise(mk(150, 60, 0, 3), sc);
      check(!c.called && c.reason == "few_features" && c.labels[3].call == "not_assessable", "150 features: no call");
    }
    // No heavy-only call: tag ends without MS1 pairs call nothing, whatever they end in (the tag-end fallback, its
    // enrichment check and its Arg10 resolver are gone, with their rows).
    {
      SP::Call c = SP::summarise(mk(1000, 0, 0, 2, 900, 0), sc);
      check(c.labels[2].pairs == 0 && c.labels[2].call == "not_detected" && c.labels[2].basis == "-" && c.silac == "none" &&
                c.unconfirmed == "none",
            "900 of 1000 spectra ending in K, no Lys8 pair: not detected");
      c.format = 5;
      bool gone = true;
      for (const D::Row& x : SP::rows(c, sc))
        gone = gone && x.value != "tag_ends" && x.key.find("ms1_check") == std::string::npos &&
               x.key.find("heavy_ends") == std::string::npos && x.key.find("heavy_light") == std::string::npos &&
               x.key.find("heavy_enrichment") == std::string::npos && x.section != "route" && x.section != "silac2";
      check(gone, "no tag_ends basis, no ms1_check or heavy-end row, no route or silac2 section");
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
        return SP::summarise(ev, sc);
      };
      const SP::Call bad = run_y1(1u << 3);  // light R y1 only
      check(bad.labels[3].y1_contradict == 60 && bad.labels[3].y1_check == "fail" && bad.labels[3].call == "not_detected",
            "heavy-form MS2 with the light R y1: Arg10 not detected");
      const SP::Call good = run_y1(1u << 5);  // R+10 y1 only
      check(good.labels[3].y1_confirm == 60 && good.labels[3].y1_check == "pass" && good.labels[3].call == "present",
            "heavy-form MS2 with the R+10 y1: Arg10 present");
      const SP::Call none = run_y1(0);
      check(none.labels[3].y1_check == "few" && none.labels[3].call == "unconfirmed", "no y1 at all: not checked, unconfirmed");
      {
        // The contrast: 60 pairs found from the heavy form (40 end in R+10, 20 in R: 0.67, the share check fails; all
        // show the light R y1) and 60 found from the light form, of which n_light end in R+10 by chance.
        int light_side = 0;
        for (int k = 1; k < SP::NUM_SHIFTS; ++k)
          if (sh[static_cast<std::size_t>(k)].label == 3 && sh[static_cast<std::size_t>(k)].n == 1 &&
              sh[static_cast<std::size_t>(k)].sign == 1 && sh[static_cast<std::size_t>(k)].kind == 0)
            light_side = k;
        auto run_c = [&](int n_light) {
          std::vector<SP::Evaluated> ev;
          for (int i = 0; i < 1000; ++i)
          {
            SP::Evaluated e;
            e.feature = true;
            e.z = 2;
            e.mono = 400.0 + i;
            e.rt = 100;
            if (i < 60)
            {
              e.y1 = 1u << 3;
              e.ends = i < 40 ? SP::END_R10 : SP::END_R;
              e.matches.push_back({heavy_side, e.mono - 5.0, 1.0, 1.0});
            }
            else if (i < 120)
            {
              if (i - 60 < n_light) e.ends = SP::END_R10;
              e.matches.push_back({light_side, e.mono, 1.0, 1.0});
            }
            ev.push_back(e);
          }
          return SP::summarise(ev, sc);
        };
        const SP::Call real = run_c(2), chance = run_c(40);
        check(real.labels[3].ends_check == "fail" && real.labels[3].y1_check == "fail" && real.labels[3].ends_light == 2 &&
                  real.labels[3].contrast_check == "pass" && real.labels[3].call == "present",
              "heavy ends in the heavy forms only: the contrast confirms, and a failed y1 check is then no veto");
        check(chance.labels[3].ends_light == 40 && chance.labels[3].contrast_check == "fail" && chance.labels[3].call == "not_detected",
              "heavy ends as often in the light forms: chance, no confirmation");
      }

      // ---- format 5 (the v6 candidate): the y1 check on high-resolution MS2, both y1 ions confirm; the shift check ----
      SP::Settings s6 = sc;
      SP::setV6(s6);
      check(s6.y1_hires_only && std::fabs(s6.shift_tol - 0.002) < 1e-12, "setV6: the v6 rules");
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
        return SP::summarise(ev, st);
      };
      {
        // (a) ion-trap MS2 do not vote: the light R y1 on 60 ion-trap MS2 fails v5's check, not format 5's
        const SP::Call v5 = run6(sc, 1u << 3, true, 0);
        const SP::Call v6 = run6(s6, 1u << 3, true, 0);
        check(v5.labels[3].y1_check == "fail" && v5.labels[3].call == "not_detected", "v5: ion-trap y1 contradictions fail");
        check(v6.labels[3].y1_lowres == 60 && v6.labels[3].y1_contradict == 0 && v6.labels[3].y1_check == "few" &&
                  v6.labels[3].call == "unconfirmed",
              "format 5: ion-trap MS2 are counted apart and do not vote (no veto, no confirmation)");
        // high-resolution MS2 still vote
        const SP::Call hr = run6(s6, 1u << 3, false, 0);
        check(hr.labels[3].y1_contradict == 60 && hr.labels[3].y1_check == "fail" && hr.labels[3].call == "not_detected",
              "format 5: high-resolution MS2 with the light R y1 still fail");
      }
      {
        // (a) a pair with both y1 ions does not vote: 40 with both, 20 with the light one only: 0 confirm / 20 -> fail
        const std::uint8_t both = (1u << 3) | (1u << 5);
        const SP::Call v6 = run6(s6, 1u << 3, false, 0, 40, both);
        check(v6.labels[3].y1_both == 40 && v6.labels[3].y1_contradict == 20 && v6.labels[3].y1_check == "fail" &&
                  v6.labels[3].call == "not_detected",
              "both y1 ions do not vote (0 of 20 confirm)");
        SP::Call c6 = v6;
        c6.format = 5;
        const auto r6 = SP::rows(c6, s6);
        auto row = [](const std::vector<D::Row>& rs, const std::string& key) {
          for (const D::Row& r : rs)
            if (r.section == "ms1pair" && r.key == key) return r;
          return D::Row{};
        };
        const D::Row y6 = row(r6, "Arg10.y1_check");
        check(y6.value == "fail" && y6.n == "20" &&
                  y6.description == "Fewer than 0.5 of them show the heavy y1: the heavy forms do not end in R+10.",
              "y1_check row: n 20 (" + y6.n + ": " + y6.description + ")");
      }
      {
        // One vote per pair: 60 pairs show the R+10 y1; one more, fragmented 100 times, shows the light R y1.
        std::vector<SP::Evaluated> ev;
        for (int i = 0; i < 1100; ++i)
        {
          SP::Evaluated e;
          e.feature = true;
          e.z = 2;
          e.mono = 400.0 + (i < 1000 ? i : 60);  // the last 100 repeat feature 60
          e.rt = 100;
          e.y1 = i < 60 ? 1u << 5 : 1u << 3;
          if (i < 61 || i >= 1000) e.matches.push_back({heavy_side, e.mono - 5.0, 1.0, 1.0});
          ev.push_back(e);
        }
        const SP::LabelResult L = SP::summarise(ev, s6).labels[3];
        check(L.pairs == 61 && L.y1_confirm == 60 && L.y1_contradict == 1 && L.y1_check == "pass" && L.call == "present",
              "y1: one vote per pair, however often it was fragmented");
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
      auto call = SP::summarise(features, st).labels[1];
      check(call.pairs == 20 && call.pro6 == 0 && call.call == "unconfirmed",
            "ion-trap y1 cannot classify an exact Arg6 pair as Pro6");
      features[0].lowres = false;
      call = SP::summarise(features, st).labels[1];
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
      call = SP::summarise(features, st).labels[1];
      check(call.pairs == 20 && call.pro6 == 10 && call.y1_contradict == 0 && call.call == "unconfirmed",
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
      check(std::fabs(y[6] - 153.1329) < 1e-3, "y1 of K+6");
      // The R+10 y1 is the b2 of A+L as well: with that b2's a2 ion (157.1335) the spectrum gives no R+10 y1.
      const std::vector<double> al{157.1335, y[5], 500.0};
      const std::vector<float> ali{500.f, 500.f, 1000.f};
      check(SP::y1Flags(al.data() + 1, ali.data() + 1, 2) == (1u << 5), "y1Flags: R+10 y1 alone");
      check(SP::y1Flags(al.data(), ali.data(), 3) == SP::Y1_AL, "y1Flags: with the A+L a2 ion the R+10 y1 is not read");
    }
    {
      const SP::Call c = SP::noMs1("mgf_input");
      const auto r = SP::rows(c, sc);
      check(value(r, "silac3", "status") == "no_call" && value(r, "silac3", "reason") == "no_ms1", "no MS1: no_call no_ms1");
      check(value(r, "ms1pair", "Lys8.call") == "not_assessable" && value(r, "silac3", "unconfirmed") == "-", "no MS1: labels not assessable");
      check(value(r, "ms1pair", "format") == "3", "format row");
    }
  }

  // 13. The 6.020129 Da shift is 13C6 on R or on K: "Arg6 or Lys6" until y1 ions or tag ends name the residue.
  {
    check(std::string(SP::labels()[1].name) == "Arg6 or Lys6" && std::fabs(SP::labels()[1].delta - ARG6) < 1e-12, "the 6.0201 Da label's name");
    const auto sh = SP::shifts(s.decoy_offset);
    int light_side = 0, heavy_side = 0;
    for (int k = 1; k < SP::NUM_SHIFTS; ++k)
    {
      const SP::Shift& f = sh[static_cast<std::size_t>(k)];
      if (f.label == 1 && f.n == 1 && f.kind == 0) (f.sign > 0 ? light_side : heavy_side) = k;
    }
    // 1000 features, 60 pairs at 6.0201 Da from the heavy form's MS2, which show the y1 flags; the first ends_k of
    // them have a tag ending in end_k (K+6), the next ends_r in end_r (R+6)
    auto mk6 = [&](std::size_t ends_k, std::size_t ends_r, std::uint8_t y1 = 0, std::uint8_t end_k = SP::END_K6,
                   std::uint8_t end_r = SP::END_R6) {
      std::vector<SP::Evaluated> ev;
      for (std::size_t i = 0; i < 1000; ++i)
      {
        SP::Evaluated e;
        e.feature = true;
        e.z = 2;
        e.mono = 400.0 + static_cast<double>(i);
        e.rt = 100;
        if (i < 60)
        {
          e.matches.push_back({heavy_side, e.mono - 3.0, 1.0, 1.0});
          e.y1 = y1;
        }
        if (i < ends_k) e.ends = end_k;
        else if (i < ends_k + ends_r) e.ends = end_r;
        ev.push_back(e);
      }
      SP::Call c = SP::summarise(ev, s);
      c.format = 5;
      return c;
    };
    auto residue = [&](const SP::Call& c) { return value(SP::rows(c, s), "ms1pair", "Arg6 or Lys6.residue"); };
    {
      const SP::Call c = mk6(5, 30);  // 30 of 35 ends in R+6
      check(c.labels[1].ends_check == "pass" && c.labels[1].named == "Arg6" && c.labels[1].call == "present" && c.silac == "Arg6" &&
                residue(c) == "Arg6",
            "tag ends in R: Arg6, present");
    }
    {
      const SP::Call c = mk6(30, 5);  // 30 of 35 ends in K+6: a Lys6 run (PXD057266 was called Arg6 present)
      check(c.labels[1].ends_check == "fail" && c.labels[1].lys6.ends_check == "pass" && c.labels[1].named == "Lys6" &&
                c.labels[1].call == "present" && c.silac == "Lys6" && c.unconfirmed == "none" && residue(c) == "Lys6",
            "tag ends in K+6: Lys6, present (and not Arg6)");
      const auto rs = SP::rows(c, s);
      check(value(rs, "ms1pair", "Arg6 or Lys6.call") == "present" && value(rs, "ms1pair", "Arg6.call").rfind("<missing", 0) == 0 &&
                value(rs, "ms1pair", "Arg6 or Lys6.lys6_ends_check") == "pass" && value(rs, "silac5", "silac") == "Lys6",
            "rows: keyed by the label name Arg6 or Lys6, the run section names Lys6");
      const SP::Call y = mk6(0, 0, 1u << 6);  // the K+6 y1 alone
      check(y.labels[1].lys6.y1_check == "pass" && y.labels[1].y1_check == "few" && y.labels[1].named == "Lys6" && y.silac == "Lys6",
            "K+6 y1 on the heavy forms: Lys6, present");
      // A label elsewhere on the peptide (ICPL, dimethyl): the heavy forms end in plain R, which confirms nothing.
      const SP::Call icpl = mk6(0, 30, 0, SP::END_K6, SP::END_R);
      check(icpl.labels[1].ends_other == 30 && icpl.labels[1].ends_check == "fail" && icpl.labels[1].call == "unconfirmed" &&
                icpl.labels[1].named == "Arg6 or Lys6" && icpl.silac == "none",
            "light R ends on the heavy forms do not confirm Arg6");
      check(value(SP::rows(icpl, s), "silac5", "silac") == "none" &&
                [&] { for (const D::Row& r : SP::rows(icpl, s)) if (r.section == "silac5" && r.key == "silac") return r.description; return std::string(); }() ==
                    "No SILAC label was confirmed.",
            "run text: no label confirmed");
    }
    {
      const SP::Call c = mk6(20, 20);  // mixed ends
      check(c.labels[1].ends_check == "fail" && c.labels[1].named == "Arg6 or Lys6" && c.labels[1].call == "unconfirmed" &&
                c.unconfirmed == "Arg6 or Lys6" && residue(c) == "-",
            "mixed tag ends: Arg6 or Lys6, unconfirmed");
      const SP::Call few = mk6(10, 0);  // 10 ends: below ends_min, K or not
      check(few.labels[1].ends_check == "few" && few.labels[1].named == "Arg6 or Lys6" && few.labels[1].call == "unconfirmed",
            "few tag ends: not named");
    }
    {
      const std::size_t keep = s.pairs_min;
      s.pairs_min = 100;  // 60 pairs: the pair rule fails
      const SP::Call c = mk6(5, 30);
      check(c.labels[1].call == "not_detected" && c.labels[1].ends_check == "pass" && c.labels[1].named == "Arg6 or Lys6" &&
                residue(c) == "-",
            "no label called: no residue named, whatever the tag ends say");
      s.pairs_min = keep;
    }
    {
      const SP::Call c = mk6(30, 5, 1u << 4);  // the R+6 y1 and K+6 tag ends: both residues carry the label
      check(c.labels[1].y1_check == "pass" && c.labels[1].ends_check == "fail" && c.labels[1].named == "Arg6+Lys6" &&
                c.labels[1].call == "present" && c.silac == "Arg6+Lys6",
            "R+6 y1 and K+6 ends: Arg6+Lys6, present (the failed R+6 ends check is no veto)");
      const SP::Call a = mk6(0, 0, 1u << 4);
      check(a.labels[1].named == "Arg6" && a.silac == "Arg6", "R+6 y1 alone: Arg6");
    }
  }

  // Digest::wilson (the interval of pairs / features; reference: the closed form in CPython, 17 digits)
  {
    const auto a = D::wilson(10, 50);
    check(std::fabs(a[0] - 0.11243750015776111) < 1e-15 && std::fabs(a[1] - 0.33037105932225419) < 1e-15, "Wilson 10/50");
    const auto z = D::wilson(0, 50), o = D::wilson(50, 50), e = D::wilson(0, 0);
    check(z[0] == 0.0 && std::fabs(z[1] - 0.071347599133358724) < 1e-15, "Wilson 0/50 starts at 0");
    check(o[1] == 1.0 && std::fabs(o[0] - 0.92865240086664136) < 1e-15, "Wilson 50/50 ends at 1");
    check(e[0] == 0.0 && e[1] == 1.0, "Wilson 0/0 is [0, 1]");
  }

  // ---- no retention times (OpenMS leaves them at -1): nothing is looked up or kept open
  {
    SP::Settings s;
    s.infer_charge = true;
    SP::Finder f({query(1500.0, 2, -1), query(1600.0, 0, -1)}, s);
    const double mz = 751.0;
    const float in = 1e5f;
    for (int k = 0; k < 5; ++k) f.addMs1(-1, &mz, &in, nullptr, 1);
    f.finish();
    check(f.ms1() == 0 && f.evaluated().empty() && f.badRt() == 1, "no retention times: no MS1 counted, no precursor evaluated");
  }

  // ---- the tag-end keys FASTag.cpp reads by position: 0-2 are K ends, 3-4 R ends
  {
    const auto& k = D::silac2Keys();
    check(std::string(k[5].name) == "R+10" && std::string(k[7].name) == "K+6" && std::fabs(k[7].mass - k[0].mass - ARG6) < 1e-9,
          "keys 5 and 7 are R+10 and K+6 (the tagging loop reads them by index)");
    const char* want[] = {"K", "K+4", "K+8", "R", "R+6"};
    for (std::size_t i = 0; i < 5; ++i) check(std::string(k[i].name) == want[i], std::string("end key ") + want[i]);
    check(k[1].mass == 128.09496 + 4.025107 && k[2].mass == 128.09496 + 8.014199 && k[4].mass == 156.10111 + 6.020129,
          "Lys4, Lys8 and Arg6 end masses");
    for (const D::ResidueKey& r : D::residueKeys())
      for (const D::Silac2Key& q : k)
        if (std::string(r.name) == q.name) check(r.mass == q.mass, std::string("mass of ") + q.name);
  }

  // ---- Finder's batches split the work, never the result ----
  // The reference sums every scan as it comes, on one thread (batch_scans 1: the order of 1.29.0, which opened a
  // parallel region per scan). Every other split, serial or parallel, must give the same evaluations bit for bit, in the
  // same order. The run has a gap no MS1 covers (queries there are never opened), queries before the first and after
  // the last scan, an empty scan, two scans at one time, scans without a retention time, light/heavy pairs and noise,
  // chargeless queries (charge candidates), and ion mobility in the second round.
  for (const bool with_im : {false, true})
  {
    std::mt19937 rng(20261226);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    std::vector<Env> envs;
    std::vector<SP::Query> qs;
    for (int k = 0; k < 80; ++k)
    {
      const double mass = 800 + 2200 * U(rng), apex = 10 + 400 * U(rng), h = std::pow(10.0, 4 + 3 * U(rng));
      const int z = 2 + static_cast<int>(3 * U(rng));
      const double im = with_im ? 0.7 + 0.6 * U(rng) : -1;
      envs.push_back({mass, z, apex, h, im, 3 + 7 * U(rng)});
      if (U(rng) < 0.5) envs.push_back({mass + (U(rng) < 0.5 ? LYS8 : ARG6), z, apex, h * U(rng), im, envs.back().sigma});
      SP::Query q = query(mass, z, apex + 4 * (U(rng) - 0.5), im, static_cast<std::uint8_t>(U(rng) * 4));
      q.y1 = static_cast<std::uint8_t>(U(rng) * 4);
      q.lowres = U(rng) < 0.2;
      if (U(rng) < 0.15) q.z = 0;  // chargeless: looked up at candidate charges
      qs.push_back(q);
    }
    for (const double rt : {-50.0, 230.0, 250.0, 270.0, 800.0}) qs.push_back(query(1500, 2, rt));  // outside every scan
    for (const double rt : {100.0, 100.0, 0.0, 420.0}) qs.push_back(query(1200, 3, rt));  // ties, first and last scan
    std::vector<Scan> scans;
    std::uniform_real_distribution<double> noise_mz(350, 1600);
    for (double rt = 0; rt <= 420; rt += 0.5)
    {
      if (rt > 200 && rt < 300) continue;  // the gap
      struct P { double mz; float in, im; };
      std::vector<P> ps;
      if (rt != 50)  // an empty scan
      {
        for (const Env& e : envs)
        {
          const double h = e.height * std::exp(-0.5 * std::pow((rt - e.apex_rt) / e.sigma, 2));
          if (h < 1) continue;
          for (int j = 0; j < 6; ++j)
            ps.push_back({(e.mass + j * SP::C13_DELTA) / e.z + PROTON, static_cast<float>(h * SP::averagineRatio(e.mass, j)),
                          static_cast<float>(e.im)});
        }
        for (int j = 0; j < 150; ++j)
          ps.push_back({noise_mz(rng), static_cast<float>(1e3 * U(rng)), static_cast<float>(with_im ? 0.6 + 0.8 * U(rng) : -1)});
      }
      std::sort(ps.begin(), ps.end(), [](const P& a, const P& b) { return a.mz < b.mz; });
      Scan sc;
      sc.rt = rt;
      for (const P& p : ps) { sc.mz.push_back(p.mz); sc.in.push_back(p.in); sc.im.push_back(p.im); }
      if (!with_im) sc.im.clear();
      scans.push_back(sc);
      if (rt == 100) scans.push_back(sc);  // two scans at one time
      if (rt == 150)
      {
        Scan bad = sc;
        bad.rt = std::numeric_limits<double>::quiet_NaN();
        scans.push_back(bad);
        bad.rt = -1;  // OpenMS's "not stated"
        scans.push_back(bad);
      }
    }
    SP::Settings base = s;
    base.infer_charge = base.split_pro = true;
    SP::setV7(base);
    const std::size_t NEVER = std::numeric_limits<std::size_t>::max();
    struct Out
    {
      std::vector<SP::Evaluated> ev;
      std::size_t ms1 = 0, ms1_im = 0;
    };
    auto evaluate_with = [&](std::size_t scans_per_batch, std::size_t peaks_per_batch, std::size_t parallel_from) {
      SP::Settings t = base;
      t.batch_scans = scans_per_batch;
      t.batch_peaks = peaks_per_batch;
      t.parallel_min_pairs = parallel_from;
      SP::Finder f(qs, t);
      for (const Scan& sc : scans) f.addMs1(sc.rt, sc.mz.data(), sc.in.data(), sc.im.empty() ? nullptr : sc.im.data(), sc.mz.size());
      f.finish();
      return Out{f.evaluated(), f.ms1(), f.ms1Im()};
    };
    const Out ref = evaluate_with(1, NEVER, NEVER);
    const std::string round = with_im ? " (ion mobility)" : "";
    std::size_t features = 0, matched = 0, never = 0, inferred = 0;
    for (const SP::Evaluated& e : ref.ev)
    {
      features += e.feature;
      matched += !e.matches.empty();
      never += e.scans == 0;
      inferred += e.inferred;
    }
    check(features >= 20 && matched >= 5 && never >= 5 && inferred >= 3 && ref.ms1 == scans.size() - 2,
          "batches" + round + ": the reference run exercises features, pairs, never-opened and charge-candidate queries (" +
            std::to_string(features) + " " + std::to_string(matched) + " " + std::to_string(never) + " " + std::to_string(inferred) + ")");
    // The empty scan has no mobility array: every other MS1 counts as one with ion mobility.
    check(!with_im || ref.ms1_im + 1 == ref.ms1, "batches" + round + ": every MS1 with peaks counted with ion mobility");
    const std::vector<std::array<std::size_t, 3>> splits = {
      {512, std::size_t(1) << 22, 2048},  // the defaults
      {1, NEVER, 0},                      // scan by scan, parallel
      {0, NEVER, NEVER},                  // 0 is taken as 1
      {7, NEVER, 0},                      // batch ends inside open windows and inside the gap
      {64, NEVER, NEVER},
      {NEVER, NEVER, 0},                  // one batch for the whole run
      {NEVER, 500, 0},                    // ended by the peak cap
      {NEVER, 1, 0},                      // every scan ends its batch by peaks
    };
    for (const auto& sp : splits)
    {
      const Out o = evaluate_with(sp[0], sp[1], sp[2]);
      bool same = o.ev.size() == ref.ev.size() && o.ms1 == ref.ms1 && o.ms1_im == ref.ms1_im;
      for (std::size_t i = 0; same && i < o.ev.size(); ++i) same = sameEvaluated(o.ev[i], ref.ev[i]);
      check(same, "batches" + round + ": scans " + std::to_string(sp[0]) + ", peaks " + std::to_string(sp[1]) + ", parallel from " +
                    std::to_string(sp[2]) + " gives the reference's evaluations");
      check(SP::summarise(o.ev, base).silac == SP::summarise(ref.ev, base).silac, "batches" + round + ": the same call");
    }
  }

  // ---- The order of evaluated(): v1.29.0's, independent of the batches ----
  // An independent model of 1.29.0's bookkeeping: per scan (with a retention time), first the open queries whose
  // window has passed (in retention-time order), then the queries whose window lies wholly before the scan (never
  // opened); at the end the open queries, then the rest. Distinct m/z make every evaluation identifiable.
  {
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> U(0.0, 1.0);
    SP::Settings so = s;
    so.infer_charge = false;
    std::vector<SP::Query> qs;
    for (int k = 0; k < 300; ++k) qs.push_back(query(1000 + k * 3.1, 2, -30 + 500 * U(rng)));
    std::vector<double> rts;
    for (double rt = 0; rt <= 420; rt += 1.5)
      if (!(rt > 120 && rt < 200) && !(rt > 300 && rt < 340)) rts.push_back(rt);  // two gaps
    // A negative retention time is "not stated": the Finder leaves such a query out (badRt()), so does the model.
    std::vector<SP::Query> sorted;
    for (const SP::Query& q : qs)
      if (q.rt >= 0) sorted.push_back(q);
    std::sort(sorted.begin(), sorted.end(), [](const SP::Query& a, const SP::Query& b) { return a.rt != b.rt ? a.rt < b.rt : a.mz < b.mz; });
    std::vector<double> want;  // m/z in evaluation order
    std::vector<SP::Query> open;
    std::size_t next = 0;
    const double w = so.rt_window;
    for (const double rt : rts)
    {
      std::size_t k = 0;
      while (k < open.size() && open[k].rt + w < rt) want.push_back(open[k++].mz);
      open.erase(open.begin(), open.begin() + static_cast<std::ptrdiff_t>(k));
      while (next < sorted.size() && sorted[next].rt - w <= rt)
      {
        if (sorted[next].rt + w < rt) want.push_back(sorted[next].mz);
        else open.push_back(sorted[next]);
        ++next;
      }
    }
    for (const SP::Query& q : open) want.push_back(q.mz);
    for (; next < sorted.size(); ++next) want.push_back(sorted[next].mz);
    const double mz0 = 700, in0 = 1e5;
    for (const std::size_t bs : {std::size_t(1), std::size_t(5), std::size_t(512)})
    {
      SP::Settings t = so;
      t.batch_scans = bs;
      t.parallel_min_pairs = bs == 5 ? 0 : t.parallel_min_pairs;
      SP::Finder f(qs, t);
      for (const double rt : rts)
      {
        const double mz = mz0;
        const float in = static_cast<float>(in0);
        f.addMs1(rt, &mz, &in, nullptr, 1);
      }
      f.finish();
      std::vector<double> got;
      for (const SP::Evaluated& e : f.evaluated()) got.push_back(e.mono);
      bool same = got.size() == want.size();
      for (std::size_t i = 0; same && i < got.size(); ++i) same = std::fabs(got[i] - want[i]) < 1e-9;
      check(f.badRt() == qs.size() - sorted.size(), "the queries without a retention time are left out");
      check(same, "evaluation order of 1.29.0 with batches of " + std::to_string(bs) + " scans (" + std::to_string(got.size()) +
                    " of " + std::to_string(want.size()) + ")");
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
