// Exact pruning of the seed walk (1.16.6): the pruned walk reports exactly
// what the unpruned walk reports. src/FASTagger.cpp is compiled into this test
// with FASTAG_PRUNE_SELFTEST, so every tagSpectrum() call tags the spectrum
// both ways, checks the seed count against the unpruned walk and throws when a
// field of a tag differs. The spectra are residue ladders with jitter from a
// few ulps up to the tolerance, over cutoffs around the reported E-values:
// - tolerances near an ulp of the m/z (1e-9 and 1e-8 ppm, 1e-9 Da), where the
//   walk's m/z-spread bound once rounded above the scorer's statistic (review
//   round 1 of #158, kimi and codex);
// - the two Da cases codex gave (a seed and an extended tag at 1e-9 Da);
// - 0.5 Da and 20 ppm with gaps and extension, the real settings;
// - a gap penalty of +inf (library only), where the cut is a NaN comparison;
// - fragments at negative m/z and near 2^563 (review round 2, codex and kimi);
// - ppm weights many orders apart around m/z 0 (review round 3, codex).
#include "FASTagger.h"

#include <OpenMS/CHEMISTRY/Residue.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>
#include <OpenMS/KERNEL/MSSpectrum.h>

#include <cmath>
#include <cstdio>
#include <exception>
#include <random>
#include <string>
#include <vector>

using namespace OpenMS;

#ifndef FASTAG_PRUNE_SELFTEST
#error "prune_selftest_test needs FASTAG_PRUNE_SELFTEST (CMakeLists.txt compiles FASTagger.cpp with it)"
#endif

namespace
{
  int g_fail = 0, g_runs = 0, g_tagged = 0;

  double mass(char c) { return ResidueDB::getInstance()->getResidue(std::string(1, c))->getMonoWeight(Residue::Internal); }

  void tag(const char* what, const MSSpectrum& s, double pmz, int charge, const FASTag::Param& p, const FASTag::Tables& t)
  {
    ++g_runs;
    try
    {
      g_tagged += !FASTag::tagSpectrum(s, pmz, charge, p, t).empty();
    }
    catch (const std::exception& e)
    {
      if (++g_fail <= 10) std::fprintf(stderr, "FAIL %s: %s\n", what, e.what());
    }
  }

  MSSpectrum spectrum(const std::vector<double>& mz, std::mt19937_64* rng = nullptr)
  {
    MSSpectrum s;
    std::uniform_real_distribution<double> U(10, 1000);
    double in = 100;
    for (const double m : mz)
    {
      Peak1D pk;
      pk.setMZ(m);
      pk.setIntensity(rng ? U(*rng) : (in += 50));
      s.push_back(pk);
    }
    s.sortByPosition();
    return s;
  }

  /// Ladders of 5-7 residues from a random start, each peak moved by up to
  /// 64 ulps (rel false) or by a random fraction of the tolerance (rel true),
  /// with @p noise random peaks; tagged at every cutoff of @p cuts.
  void fuzz(const char* what, FASTag::Param p, int iters, unsigned seed, bool rel, int noise,
            const std::vector<double>& cuts)
  {
    const std::string names = "GASPVTLNDEFYWKRHMQC";
    std::vector<double> M;
    for (const char c : names) M.push_back(mass(c));
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> U(0, 1);
    std::vector<FASTag::Param> ps;
    std::vector<FASTag::Tables> tabs;
    for (const double c : cuts) { ps.push_back(p); ps.back().max_evalue = c; tabs.emplace_back(ps.back()); }
    for (int it = 0; it < iters; ++it)
    {
      std::vector<double> mz;
      const double base = 150 + 600 * U(rng);
      const int L = 5 + static_cast<int>(U(rng) * 3);
      const int maxulp = 1 + static_cast<int>(U(rng) * 64);
      double cum = 0;
      for (int k = 0; k < L; ++k)
      {
        double m = base + cum;
        if (rel)
        {
          const double t = p.tol_ppm ? m * p.frag_tol * 1e-6 : p.frag_tol;
          m += (U(rng) * 2 - 1) * t * std::pow(10.0, -6 * U(rng));
        }
        else
        {
          const long j = std::lround((U(rng) * 2 - 1) * maxulp);
          for (long u = 0; u < std::labs(j); ++u) m = std::nextafter(m, j > 0 ? INFINITY : 0.0);
        }
        mz.push_back(m);
        cum += M[static_cast<size_t>(U(rng) * static_cast<double>(M.size())) % M.size()];
      }
      for (int k = 0; k < noise; ++k) mz.push_back(100 + 1800 * U(rng));
      const MSSpectrum s = spectrum(mz, &rng);
      for (size_t c = 0; c < cuts.size(); ++c)
      {
        const std::string w = std::string(what) + " #" + std::to_string(it) + " cut " + std::to_string(cuts[c]);
        tag(w.c_str(), s, 1500, 2, ps[c], tabs[c]);
      }
    }
  }
}

int main()
{
  const std::vector<double> cuts = {1e-6, 1e-4, 1e-3, 3e-3, 6e-3, 1e-2, 0.03, 0.1, 0.3, 1, 3};
  FASTag::Param p;
  p.tag_length = 4; p.max_gaps = 0; p.max_extension = 0; p.max_tag_count = 0;

  // Tolerances near an ulp of the m/z.
  p.tol_ppm = true;
  for (const double tol : {1e-9, 1.1578355003642993e-9, 1e-8, 1e-7})
  {
    p.frag_tol = tol;
    fuzz("ppm ulp", p, 600, 1, false, 0, cuts);
    fuzz("ppm rel", p, 300, 2, true, 0, cuts);
  }
  p.tol_ppm = false;
  for (const double tol : {1e-9, 1e-7})
  {
    p.frag_tol = tol;
    fuzz("Da ulp", p, 300, 3, false, 0, cuts);
  }

  // codex's two Da cases: 2+ at m/z 800, 1e-9 Da, no gaps; a seed of one
  // residue, and the same with -extension 1.
  {
    const double u = std::nextafter(600.0, 1e9) - 600.0, G = mass('G'), P = mass('P');
    for (const double cut : {0.0115, 0.01155, 0.0119, 0.0093, 0.00935, 0.0101})
    {
      FASTag::Param q;
      q.tag_length = 1; q.max_gaps = 0; q.tol_ppm = false; q.frag_tol = 1e-9; q.max_tag_count = 0; q.max_evalue = cut;
      const FASTag::Tables t(q);
      tag("codex seed", spectrum({600, 600 + G + 13 * u}), 800, 2, q, t);
      q.max_extension = 1;
      const FASTag::Tables te(q);
      tag("codex extension", spectrum({600, 600 + G - 300 * u, 600 + (G + P) - 298 * u}), 800, 2, q, te);
    }
  }

  // Review round 2: fragments at negative m/z (the slack once turned
  // negative there, codex and kimi), and at m/z near 2^563 (the walk's sums
  // overflowed while the scorer's statistic stayed finite, codex).
  {
    const double G = mass('G');
    for (const double cut : {0.01, 0.001, 1.0})
    {
      FASTag::Param q;
      q.tag_length = 1; q.max_gaps = 0; q.tol_ppm = false; q.frag_tol = 1e-9; q.max_tag_count = 0; q.max_evalue = cut;
      const FASTag::Tables t(q);
      tag("negative m/z (-660)", spectrum({-660, -660 + G}), 800, 2, q, t);
      tag("negative m/z (-10000)", spectrum({-10000, -10000 + G}), 800, 2, q, t);
    }
    const double T = std::ldexp(1.0, 563), u = std::ldexp(1.0, 511);
    FASTag::Param q;
    q.tag_length = 3; q.max_gaps = 0; q.tol_ppm = false; q.frag_tol = 1.9 * u; q.max_tag_count = 0; q.max_evalue = 0.9;
    q.mods = {{'G', 4 * u - G, "Gx", false}};
    const FASTag::Tables t(q);
    tag("m/z near 2^563", spectrum({T + 2 * u, T + 5 * u, T + 8 * u, T + 12 * u}), 2 * T, 2, q, t);
  }

  // Review round 3 (codex): ppm weights many orders apart, a peak at m/z
  // <= 0 weighed at 1 beside one near 0 at 1e6 ppm; the walk's Welford sum
  // rounded above the scorer's statistic.
  for (const double cut : {20.0, 26.0, 30.0})
  {
    FASTag::Param q;
    q.tag_length = 2; q.max_gaps = 0; q.max_extension = 0; q.max_tag_count = 0; q.tol_ppm = true; q.frag_tol = 1e6;
    q.deisotope = false; q.peaks_per_window = 0; q.complement_tol = 0.02; q.max_evalue = cut;
    const FASTag::Tables t(q);
    tag("mixed ppm weights", spectrum({-56.521463735, 9e-8, 56.521463915}), 800, 2, q, t);
  }
  {
    // The same regime at random: G ladders across m/z 0, 1e5 and 1e6 ppm.
    std::mt19937_64 rng(5);
    std::uniform_real_distribution<double> U(0, 1);
    const double G = mass('G');
    for (const double tol : {1e5, 1e6})
    {
      FASTag::Param q;
      q.tag_length = 2; q.max_gaps = 0; q.max_extension = 0; q.max_tag_count = 0; q.tol_ppm = true; q.frag_tol = tol;
      q.deisotope = false; q.peaks_per_window = 0;
      std::vector<FASTag::Param> qs;
      std::vector<FASTag::Tables> ts;
      for (const double c : {1.0, 5.0, 20.0, 30.0, 100.0}) { qs.push_back(q); qs.back().max_evalue = c; ts.emplace_back(qs.back()); }
      for (int it = 0; it < 300; ++it)
      {
        const double b = -G * (0.5 + U(rng)), j = 1e-6 * (U(rng) - 0.5);
        const MSSpectrum s = spectrum({b, b + G + j * U(rng), b + 2 * G + j * U(rng), b + 3 * G + j}, &rng);
        for (size_t c = 0; c < qs.size(); ++c) tag("mixed ppm weights, random", s, 800, 2, qs[c], ts[c]);
      }
    }
  }

  // Real settings, gaps and extension on, noise peaks.
  for (const bool ppm : {false, true})
  {
    FASTag::Param q;
    q.tag_length = 3; q.max_gaps = 1; q.max_extension = 2; q.max_tag_count = 0; q.tol_ppm = ppm;
    q.frag_tol = ppm ? 20 : 0.5;
    fuzz(ppm ? "20 ppm gaps ext" : "0.5 Da gaps ext", q, 200, 4, true, 12, {1e-4, 0.01, 1, 100});
  }
  // -extension_da_stop (#151): an extension that stops early stays inside the
  // bound's envelope (it is a prefix of the unstopped walk).
  {
    FASTag::Param q;
    q.tag_length = 3; q.max_gaps = 1; q.max_extension = 2; q.max_tag_count = 0; q.tol_ppm = false;
    q.frag_tol = 0.5; q.extension_da_stop = true;
    fuzz("0.5 Da gaps ext da_stop", q, 200, 4, true, 12, {1e-4, 0.01, 1, 100});
  }

  // -gap_groups on: a full spelling budget admits the rest of an isobaric group,
  // so the graph's stored spelling count (gspell, Reach) must count it too.
  // 1 Da windows reach the budget on almost every gap edge.
  for (const double da : {0.5, 1.0})
  {
    FASTag::Param q;
    q.tag_length = 3; q.max_gaps = 1; q.max_extension = 2; q.max_tag_count = 0; q.tol_ppm = false;
    q.frag_tol = da; q.gap_groups = true;
    fuzz(da == 1.0 ? "1 Da gaps ext gap_groups" : "0.5 Da gaps ext gap_groups", q, 200, 4, true, 12, {1e-4, 0.01, 1, 100});
  }

  // -gap_groups with a constructed alphabet: fixed shifts put every residue at
  // 100 Da, so all 190 pairs form one isobaric group of 361 spellings, which
  // the stored per-edge count (Graph::gspell) must hold without wrapping.
  {
    FASTag::Param q;
    for (const OpenMS::Residue* r : OpenMS::ResidueDB::getInstance()->getResidues("Natural19WithoutI"))
      q.mods.push_back({r->getOneLetterCode()[0], 100.0 - r->getMonoWeight(OpenMS::Residue::Internal), "equalize", false});
    q.tag_length = 2; q.max_gaps = 1; q.tol_ppm = false; q.frag_tol = 0.01; q.max_tag_count = 0;
    q.gap_groups = true;
    for (const double c : {1e-6, 20.0, 1e6})
    {
      q.max_evalue = c;
      const FASTag::Tables t(q);
      tag("gap_groups, one 361-spelling group", spectrum({300, 500}), 800, 1, q, t);
    }
  }

  // A gap penalty of +inf: the gapped tag main reports through inf / inf.
  {
    FASTag::Param q;
    q.tag_length = 2; q.max_gaps = 1; q.tol_ppm = false; q.frag_tol = 0.02; q.max_tag_count = 0; q.max_evalue = 1e-6;
    q.gap_penalty = INFINITY;
    const FASTag::Tables t(q);
    tag("infinite gap penalty", spectrum({300, 300 + 2 * mass('G')}), 800, 2, q, t);
  }

  std::printf("prune_selftest_test: %d runs, %d with tags, %d failed\n", g_runs, g_tagged, g_fail);
  if (g_tagged == 0) { std::fprintf(stderr, "FAIL: no run produced a tag\n"); return 1; }
  return g_fail ? 1 : 0;
}
