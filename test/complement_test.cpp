// Complement ions and their tolerance (1.12 E2) at the library level: the
// same-charge partner and -complement_window's Da and fragment modes. (The
// alternatives -complement_rule precursor|both and -complement_midp were
// removed in 1.21.)
//
// Cases that depend on preprocessing run twice: under cliDefaultParam()
// (deisotoping on, as the tool runs) and with deisotoping off.
//   (a) complementMz: M/z + 2p - m, FASTag 1.11's expression.
//   (b) a 3+ precursor with y at 2+ and b at 1+: at the CLI default (the 2+
//       y ions moved onto the 1+ scale) the same-charge partners are found,
//       and they reach the E-values through Tables.
//   (c) pair sums off by 0.3 Da: the fragment mode at k = 0.5 with a 0.5 Da
//       fragment tolerance finds the complements, 0.02 Da about none.
//   (d) the tail equals P(X >= c) summed from Boost's pdf; the support ends.
//   (e) the default Param reproduces the stored E-value vector that FASTag
//       1.11.0 (78390cd) wrote for 5 synthetic spectra, under both Params.
//   negatives: the fragment-charge cap of 8 holds.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
#include "CliParam.h"
#include "FASTagger.h"
#include "complement_synth.h"

#include <OpenMS/CONCEPT/Constants.h>

#include <boost/math/distributions/hypergeometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace OpenMS;
using FASTag::ComplementTolMode;

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf("FAIL %d: ", __LINE__); \
  std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

namespace
{
  struct RefRow
  {
    int ci, pi;
    size_t rank;
    const char* seq;
    int charge;
    double evalue, p_complement;
  };
  const RefRow REF[] = {
#include "complement_ref_1_11.inc"
  };

  /// Both Params of the plan: the CLI's and the CLI's without deisotoping.
  std::vector<std::pair<const char*, FASTag::Param>> bothParams()
  {
    FASTag::Param cli = FASTag::cliDefaultParam();
    FASTag::Param off = cli;
    off.deisotope = false;
    return {{"cli", cli}, {"deisotope off", off}};
  }

  int pop(const std::vector<int>& v, size_t z) { return z < v.size() ? v[z] : -1; }
}

int main()
{
  const double P = Constants::PROTON_MASS_U;

  // ---------------------------------------------------------------- (a)
  {
    const double M = 1500.73, m = 612.31;
    CHECK(FASTag::complementMz(M, 1, m) == M / 1 + 2.0 * P - m, "z=1: not M/z + 2p - m");
    CHECK(std::fabs(FASTag::complementMz(M, 2, m) - (M / 2 + 2 * P - m)) < 1e-12, "z=2: not M/2 + 2p - m");
    // A real pair: b and y at 1+, and at 2+.
    const double nb = 700.0, ny = M - nb;
    CHECK(std::fabs(FASTag::complementMz(M, 1, nb + P) - (ny + P)) < 1e-9, "the 1+ partner of a 1+ b ion");
    CHECK(std::fabs(FASTag::complementMz(M, 2, (nb + 2 * P) / 2) - (ny + 2 * P) / 2) < 1e-9,
          "the 2+ partner of a 2+ b ion");
    std::printf("a. complementMz identities\n");
  }

  // ---------------------------------------------------------------- (b)
  {
    const std::string pep = "SAMPLERKDLVEGFNTWQRAGHK";
    // Isotope envelopes, so the deisotoper can move the 2+ y ions.
    const ComplementSynth::Spec s = ComplementSynth::make(pep, 3, true, 3, 0.0, 0, 21);
    FASTag::Param off = FASTag::cliDefaultParam();
    off.deisotope = false;
    const FASTag::Param cli = FASTag::cliDefaultParam();

    const auto off_same = FASTag::complementPopulation(s.spec, s.prec_mz, 3, off);
    const auto cli_same = FASTag::complementPopulation(s.spec, s.prec_mz, 3, cli);
    std::printf("b. 3+ precursor, y 2+ / b 1+: kept %d/%d peaks; z=1 complements off %d, cli %d\n",
                pop(off_same, 0), pop(cli_same, 0), pop(off_same, 1), pop(cli_same, 1));
    CHECK(off_same.size() == 3 && cli_same.size() == 3, "a 3+ precursor tries fragment charges 1 and 2");
    // CLI default: the deisotoper moved the y ions onto the 1+ scale, where
    // the same-charge partner pairs them.
    CHECK(pop(cli_same, 1) >= 10, "deisotoped: found %d z=1 complements", pop(cli_same, 1));

    // Through tagSpectrum: the complements reach p_complement via Tables.
    const FASTag::Tables tab(cli);
    int below = 0;
    for (const auto& t : FASTag::tagSpectrum(s.spec, s.prec_mz, 3, cli, tab)) below += t.p_complement < 1.0;
    CHECK(below > 0, "deisotoped: no tag carries complement evidence");
  }

  // ---------------------------------------------------------------- (c)
  for (const auto& [name, base] : bothParams())
  {
    // Every fragment +0.15 Da: each b/y pair sum is 0.3 Da off.
    const ComplementSynth::Spec s = ComplementSynth::make("VGAHAGEYGAEALERK", 2, false, 0, 0.15, 0, 31);
    FASTag::Param p = base;
    p.frag_tol = 0.5;
    p.tol_ppm = false;
    FASTag::Param frag = p;
    FASTag::Cli::setComplementTolerance(frag, FASTag::Cli::COMPLEMENT_TOLERANCE, 0.5, "fragment");
    FASTag::Param da = p;
    FASTag::Cli::setComplementTolerance(da, 0.02, FASTag::Cli::COMPLEMENT_TOL_FACTOR, "Da");
    CHECK(frag.complement_tol_mode == ComplementTolMode::FRAGMENT && frag.complement_tol_factor == 0.5
          && frag.complement_tol == base.complement_tol, "fragment unit: k in force, the Da value kept");
    // The fragment unit with both values at their CLI defaults runs at the
    // library's k (0.5), not at the Da default 0.02 read as k.
    FASTag::Param unit_only = p;
    FASTag::Cli::setComplementTolerance(unit_only, FASTag::Cli::COMPLEMENT_TOLERANCE,
                                        FASTag::Cli::COMPLEMENT_TOL_FACTOR, "fragment");
    CHECK(unit_only.complement_tol_factor == FASTag::Param{}.complement_tol_factor
          && unit_only.complement_tol_factor == 0.5, "fragment unit alone: k %g, want 0.5",
          unit_only.complement_tol_factor);
    const FASTag::ComplementSpec cs = FASTag::ComplementSpec::fromParam(frag);
    CHECK(std::fabs(cs.tol(400.0, 900.0) - 0.5) < 1e-12, "fragment window at 0.5 Da: %g", cs.tol(400.0, 900.0));
    FASTag::Param ppm = frag;
    ppm.frag_tol = 20.0;
    ppm.tol_ppm = true;
    CHECK(std::fabs(FASTag::ComplementSpec::fromParam(ppm).tol(400.0, 900.0) - 0.5 * 20e-6 * 1300.0) < 1e-12,
          "fragment window in ppm follows both m/z");
    const int nf = pop(FASTag::complementPopulation(s.spec, s.prec_mz, 2, frag), 1);
    const int nd = pop(FASTag::complementPopulation(s.spec, s.prec_mz, 2, da), 1);
    const int kept = pop(FASTag::complementPopulation(s.spec, s.prec_mz, 2, da), 0);
    std::printf("c. [%s] 0.3 Da pair offset: fragment k=0.5 finds %d, 0.02 Da finds %d of %d peaks\n",
                name, nf, nd, kept);
    CHECK(nf >= kept - 2, "[%s] fragment mode found %d of %d", name, nf, kept);
    CHECK(nd <= 2, "[%s] 0.02 Da found %d complements 0.3 Da off", name, nd);
  }

  // ---------------------------------------------------------------- (d)
  {
    struct HG { unsigned N, K, n; };
    const HG cases[] = {{60, 12, 4}, {100, 30, 6}, {40, 35, 7}, {25, 5, 5}, {400, 80, 9}, {10, 10, 4}};
    int checked = 0;
    for (const HG& c : cases)
    {
      boost::math::hypergeometric_distribution<double> h(c.K, c.n, c.N);
      const unsigned lo = (c.n + c.K > c.N) ? c.n + c.K - c.N : 0u, hi = std::min(c.K, c.n);
      for (unsigned obs = lo; obs <= hi; ++obs)
      {
        double ge = 0;
        for (unsigned x = obs; x <= hi; ++x) ge += boost::math::pdf(h, x);
        const double got = FASTag::complementPValue(c.N, c.K, c.n, obs);
        const double ref = obs <= lo ? 1.0 : ge;
        CHECK(std::fabs(got - ref) < 1e-12, "plain N%u K%u n%u obs%u: %.17g vs %.17g",
              c.N, c.K, c.n, obs, got, ref);
        ++checked;
      }
      CHECK(FASTag::complementPValue(c.N, c.K, c.n, hi + 1) == 0.0, "above the support");
    }
    std::printf("d. %d hypergeometric points against Boost\n", checked);
  }

  // ---------------------------------------------------------------- (e)
  {
    FASTag::Param cli = FASTag::cliDefaultParam();
    FASTag::Param off = cli;
    off.deisotope = false;
    const FASTag::Param* params[2] = {&cli, &off};
    int rows = 0, worst_rank = 0;
    double worst = 0;
    for (int pi = 0; pi < 2; ++pi)
    {
      const FASTag::Tables tab(*params[pi]);
      for (int ci = 0; ci < 5; ++ci)
      {
        const ComplementSynth::Case& c = ComplementSynth::REF_CASES[ci];
        const ComplementSynth::Spec s = ComplementSynth::make(c.pep, c.charge, c.y2, c.iso, 0.0, c.noise, c.seed);
        const auto tags = FASTag::tagSpectrum(s.spec, s.prec_mz, c.charge, *params[pi], tab);
        for (const RefRow& r : REF)
        {
          if (r.ci != ci || r.pi != pi) continue;
          if (r.rank == 999)
          {
            CHECK(tags.size() == static_cast<size_t>(r.evalue), "case %d param %d: %zu tags, 1.11 wrote %g",
                  ci, pi, tags.size(), r.evalue);
            continue;
          }
          ++rows;
          if (r.rank >= tags.size()) { CHECK(false, "case %d param %d: no rank %zu", ci, pi, r.rank); continue; }
          const FASTag::Tag& t = tags[r.rank];
          CHECK(t.seq == r.seq && t.charge == r.charge, "case %d param %d rank %zu: %s/%d, 1.11 %s/%d",
                ci, pi, r.rank, t.seq.c_str(), t.charge, r.seq, r.charge);
          const double de = std::fabs(t.evalue - r.evalue) / std::max(1e-300, std::fabs(r.evalue));
          const double dp = std::fabs(t.p_complement - r.p_complement);
          if (de > worst) { worst = de; worst_rank = static_cast<int>(r.rank); }
          CHECK(de <= 1e-12 && dp <= 1e-15, "case %d param %d rank %zu: E %.17g vs 1.11 %.17g, p_c %.17g vs %.17g",
                ci, pi, r.rank, t.evalue, r.evalue, t.p_complement, r.p_complement);
        }
      }
    }
    std::printf("e. %d rows equal FASTag 1.11.0 (largest relative E-value difference %.3g at rank %d)\n",
                rows, worst, worst_rank);
    CHECK(rows >= 40, "only %d reference rows; the check would prove little", rows);
    // The spelled-out generator Param is the CLI's.
    CHECK(cli.complement_tol_mode == ComplementTolMode::DA && cli.complement_tol == 0.02,
          "CLI complement defaults are not 1.11's");
  }

  // ---------------------------------------------------------- negatives
  for (const auto& [name, base] : bothParams())
  {
    // The fragment-charge cap: a 12+ precursor tries charges 1..8.
    const ComplementSynth::Spec s12 = ComplementSynth::make("VGAHAGEYGAEALERSAMPLERKDLVEGFNTWQR", 12, false, 0, 0.0, 0, 52);
    const auto v12 = FASTag::complementPopulation(s12.spec, s12.prec_mz, 12, base);
    CHECK(v12.size() == 9, "[%s] charge 12: %zu fragment-charge slots, want 8 + 1", name, v12.size());
    const FASTag::Tables t12(base);
    for (const auto& t : FASTag::tagSpectrum(s12.spec, s12.prec_mz, 12, base, t12))
      CHECK(t.charge >= 1 && t.charge <= 8 && std::isfinite(t.evalue), "[%s] tag at charge %d", name, t.charge);
  }
  std::printf("negatives: charge cap 8\n");

  if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
  std::printf("complement_test: all checks passed\n");
  return 0;
}
