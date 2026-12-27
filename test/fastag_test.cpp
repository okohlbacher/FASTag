// End-to-end: build a spectrum from a known peptide and require FASTag to read
// that peptide back. Residue masses come from OpenMS, so the test uses OpenMS to
// build the spectrum too -- if the two disagreed, this would catch it.
//
// EVERY TEST HERE HAS BEEN MUTATION-CHECKED: the behaviour it names was broken
// on purpose and the test confirmed to fail. Four tests in this project have
// been caught asserting something true by construction, so "it passes" is not
// evidence that it tests anything.
//
// Two traps found while doing that, both of which produced confident wrong
// answers:
//   - a stale build. Restoring a mutated source without touching it can leave
//     the old object linked, and the run then reports the mutation's behaviour
//     as if it were the code's. Always touch the file and confirm a recompile.
//   - a mutation that does not mutate. Blanking the inner branch of the
//     duplicate-peak collapse only changes WHICH duplicate survives; the else
//     branch still collapses. It looked like a surviving mutation for two
//     rounds. Check that the mutation changes behaviour before concluding the
//     test is weak.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "FASTagger.h"

#include <OpenMS/CHEMISTRY/AASequence.h>
#include <OpenMS/CHEMISTRY/EmpiricalFormula.h>
#include <OpenMS/CHEMISTRY/Residue.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>
#include <OpenMS/CONCEPT/Constants.h>
#include <OpenMS/KERNEL/MSSpectrum.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace OpenMS;

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf("FAIL %d: ", __LINE__); \
  std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

/// Ideal singly-charged b and y ions, plus optional noise.
static MSSpectrum synth(const std::string& pep, int noise, unsigned seed, double& prec_mz)
{
  const AASequence aa = AASequence::fromString(pep);
  const double M = aa.getMonoWeight();
  prec_mz = (M + 2 * Constants::PROTON_MASS_U) / 2;

  MSSpectrum s;
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> hi(0.6, 1.0), lo(0.02, 0.3),
      nz(120.0, std::max(200.0, M - 40.0));

  for (size_t i = 1; i < aa.size(); ++i)
  {
    s.emplace_back(aa.getPrefix(i).getMonoWeight(Residue::BIon, 1), hi(rng));
    s.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), hi(rng));
  }
  for (int i = 0; i < noise; ++i)
  {
    // One draw per statement, intensity first (the x86-64 GCC order); see complement_synth.h.
    const double in = lo(rng);
    const double mz = nz(rng);
    s.emplace_back(mz, in);
  }
  s.sortByPosition();
  return s;
}

/// Is `tag` a subsequence of `pep`? Either orientation, I/L folded -- tags are
/// stored N->C under a y-ion assumption, so b-derived tags read reversed.
static bool reads(const std::string& pep, std::string tag)
{
  auto fold = [](std::string x) { for (char& c : x) if (c == 'I') c = 'L'; return x; };
  const std::string p = fold(pep), t = fold(tag);
  const std::string r(t.rbegin(), t.rend());
  return p.find(t) != std::string::npos || p.find(r) != std::string::npos;
}

int main()
{
  const std::vector<std::string> peps = {
      "SAMPLER", "PEPTIDEK", "VGAHAGEYGAEALER", "DFTPAELR", "YLGYLEQLLR"};

  // 1. clean spectra: the top-ranked tag must read the peptide
  {
    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    const FASTag::Tables tab(p);
    int ok = 0, n = 0;
    for (const auto& pep : peps)
    {
      double pmz = 0;
      const MSSpectrum s = synth(pep, 0, 42, pmz);
      const auto tags = FASTag::tagSpectrum(s, pmz, 2, p, tab);
      CHECK(!tags.empty(), "no tags for %s", pep.c_str());
      if (tags.empty()) continue;
      ++n;
      if (reads(pep, tags[0].seq)) ++ok;
      else std::printf("   note: top tag for %s was '%s'\n", pep.c_str(), tags[0].seq.c_str());
    }
    CHECK(ok == n, "top tag correct for %d/%d", ok, n);
    std::printf("1. top-ranked tag reads the peptide for %d/%d clean spectra\n", ok, n);
  }

  // 2. noise: precision of the reported set must stay high
  {
    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02; p.max_tag_count = 10;
    const FASTag::Tables tab(p);
    int good = 0, all = 0;
    for (const auto& pep : peps)
    {
      double pmz = 0;
      const MSSpectrum s = synth(pep, 60, 7, pmz);
      for (const auto& t : FASTag::tagSpectrum(s, pmz, 2, p, tab))
      { ++all; if (reads(pep, t.seq)) ++good; }
    }
    const double prec = all ? double(good) / all : 0;
    CHECK(prec > 0.5, "precision %.2f too low with noise", prec);
    std::printf("2. with 60 noise peaks: %d/%d tags correct (%.0f%%)\n", good, all, 100 * prec);
  }

  // 3. flanking masses place the tag on the peptide
  //    nterm + tag + cterm == peptide residue mass holds by construction, so it
  //    proves nothing; the real check is that nterm lands on an actual prefix.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    const AASequence aa = AASequence::fromString(pep);
    std::vector<double> prefix{0.0};
    for (size_t i = 1; i <= aa.size(); ++i) prefix.push_back(aa.getPrefix(i).getMonoWeight(Residue::Internal));

    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    const FASTag::Tables tab(p);
    double pmz = 0;
    const MSSpectrum s = synth(pep, 0, 1, pmz);
    const auto tags = FASTag::tagSpectrum(s, pmz, 2, p, tab);
    int placed = 0;
    for (const auto& t : tags)
      for (double a : prefix)
        if (std::fabs(a - t.nterm_mass) < 0.03) { ++placed; break; }
    // Only y-derived tags can land on a prefix. Flanking masses assume the
    // low-m/z peak is a y ion, so b-derived tags carry a one-water offset --
    // measured at ~57% of output, which caps this fraction near 43%.
    CHECK(placed > 0, "no tag placed on a real prefix mass");
    std::printf("3. flanking masses: %d/%zu tags land on a real peptide prefix\n"
                "   (the rest are b-derived, offset by one water by construction)\n",
                placed, tags.size());
  }

  // 4. extension lengthens tags without wrecking them
  {
    const std::string pep = "VGAHAGEYGAEALER";
    FASTag::Param base;
    base.frag_tol = 0.02; base.tol_ppm = false; base.complement_tol = 0.02;
    FASTag::Param ext = base; ext.max_extension = 4;
    const FASTag::Tables tb(base), te(ext);
    double pmz = 0;
    const MSSpectrum s = synth(pep, 0, 1, pmz);
    size_t lb = 0, le = 0;
    for (const auto& t : FASTag::tagSpectrum(s, pmz, 2, base, tb)) lb = std::max(lb, t.seq.size());
    const auto grown = FASTag::tagSpectrum(s, pmz, 2, ext, te);
    for (const auto& t : grown) le = std::max(le, t.seq.size());
    CHECK(lb == 3, "seed length should be exactly 3, got %zu", lb);
    CHECK(le > lb, "extension produced no longer tag (%zu vs %zu)", le, lb);
    int tr = 0, tot = 0;
    for (const auto& t : grown) if (t.extended) { ++tot; if (reads(pep, t.seq)) ++tr; }
    CHECK(tot == 0 || tr > 0, "no extended tag was correct");
    std::printf("4. extension: max length %zu -> %zu; %d/%d extended tags read the peptide\n",
                lb, le, tr, tot);
  }

  // 5. determinism -- the tie-breaks exist for this
  {
    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02; p.max_extension = 4;
    const FASTag::Tables tab(p);
    double pmz = 0;
    const MSSpectrum s = synth("VGAHAGEYGAEALER", 40, 3, pmz);
    const auto a = FASTag::tagSpectrum(s, pmz, 2, p, tab);
    const auto b = FASTag::tagSpectrum(s, pmz, 2, p, tab);
    bool same = a.size() == b.size();
    for (size_t i = 0; same && i < a.size(); ++i)
      same = a[i].seq == b[i].seq && a[i].evalue == b[i].evalue;
    CHECK(same, "output is not reproducible across runs");
    std::printf("5. repeated runs produce identical output\n");
  }

  // 6. degenerate input must not crash or fabricate
  {
    FASTag::Param p;
    const FASTag::Tables tab(p);
    MSSpectrum empty;
    CHECK(FASTag::tagSpectrum(empty, 500, 2, p, tab).empty(), "empty spectrum");
    MSSpectrum tiny;
    tiny.emplace_back(100.0, 1.0);
    tiny.emplace_back(200.0, 1.0);
    CHECK(FASTag::tagSpectrum(tiny, 500, 2, p, tab).empty(), "too few peaks");
    double pmz = 0;
    const MSSpectrum s = synth("SAMPLER", 0, 3, pmz);
    FASTag::tagSpectrum(s, pmz, 0, p, tab);      // unknown charge
    FASTag::tagSpectrum(s, 0.0, 2, p, tab);      // no precursor
    // A garbage peak far out in m/z (nothing drops a negative one) must not
    // break the per-window peak budget (the CLI default is 10 per window).
    {
      FASTag::Param pw = p;
      pw.peaks_per_window = 10;
      const FASTag::Tables tw(pw);
      MSSpectrum g = s;
      g.emplace_back(-1e21, 1.0);
      g.sortByPosition();
      bool threw = false;
      try { FASTag::tagSpectrum(g, pmz, 2, pw, tw); } catch (...) { threw = true; }
      CHECK(!threw, "a peak at m/z -1e21 aborted tagging");
    }
    std::printf("6. empty, too-few-peaks, unknown charge, missing precursor and a garbage m/z all survive\n");
  }

  // 7. a gap bridges a missing peak, and spells it in the RIGHT ORDER
  //
  // The ordering is the part worth testing. A gap step is reversed twice --
  // once because traversal is C->N, once within the pair -- and getting it
  // wrong transposes exactly two residues while leaving the pair sum, both
  // flanking masses and every score untouched. No mass-based check can see it.
  //
  // Built from y ions only, so there is no b/y ambiguity to hide behind, with
  // one interior y ion deleted. Nothing can span that hole without a gap.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    synth(pep, 0, 1, pmz);   // for the precursor m/z only

    MSSpectrum y;
    for (size_t i = 1; i < aa.size(); ++i)
      y.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.5 + 0.02 * i);
    const double drop = aa.getSuffix(6).getMonoWeight(Residue::YIon, 1);
    MSSpectrum holed;
    for (const auto& pk : y) if (std::fabs(pk.getMZ() - drop) > 1e-6) holed.push_back(pk);
    holed.sortByPosition();

    // Uncapped deliberately. This checks that the gap machinery SPELLS the
    // peptide correctly, which is a different question from whether it ranks it
    // highly. On this spectrum -- 14 y ions, no b ions, no noise -- gap edges
    // join nearly arbitrary peak pairs and the correct tag lands at rank 59, so
    // a top-50 cap would hide it and this test would report an ordering failure
    // that is really a ranking one. Real spectra carry ~100 peaks and measure
    // far better (see Gapped-Tags-Results); the rank is printed below so a
    // regression in it stays visible.
    FASTag::Param off;
    off.frag_tol = 0.02; off.tol_ppm = false; off.complement_tol = 0.02;
    off.tag_length = 6; off.max_tag_count = 0; off.max_evalue = 0;
    FASTag::Param on = off; on.max_gaps = 1;
    const FASTag::Tables tf(off), tn(on);

    const auto without = FASTag::tagSpectrum(holed, pmz, 2, off, tf);
    const auto with = FASTag::tagSpectrum(holed, pmz, 2, on, tn);

    int gapped_correct = 0, gapped_total = 0;
    for (const auto& t : with)
      if (t.gapped) { ++gapped_total; if (reads(pep, t.seq)) ++gapped_correct; }

    CHECK(gapped_total > 0, "no gapped tag produced across a deleted peak");
    CHECK(gapped_correct > 0, "gapped tags produced but none reads the peptide -- "
                              "the two residues either side of the gap are most "
                              "likely transposed");

    // The assertion above only means something if transposing the gap would
    // actually break it. Prove the checker discriminates.
    int would_catch = 0;
    for (const auto& t : with)
    {
      if (!t.gapped || !reads(pep, t.seq)) continue;
      for (size_t i = 0; i + 1 < t.seq.size(); ++i)
      {
        std::string sw = t.seq;
        std::swap(sw[i], sw[i + 1]);
        if (sw != t.seq && !reads(pep, sw)) { ++would_catch; break; }
      }
    }
    CHECK(would_catch > 0, "reads() cannot distinguish a transposition here, so "
                           "the ordering check above proves nothing");
    std::printf("7. gap spans a deleted peak: %d/%d gapped tags read the peptide "
                "(%zu tags without gaps)\n"
                "   negative control: %d would fail if two residues were swapped\n",
                gapped_correct, gapped_total, without.size(), would_catch);
  }

  // 8. every emitted row must close on its own mass
  //
  //    nterm + mass(seq) + cterm == precursor residue mass, for EVERY row.
  //
  // This is the check that catches a whole class at once. It held by
  // construction while one path produced one tag, which is why an earlier
  // version of this file asserted it and proved nothing. With gaps a path spells
  // several sequences, and giving them all the flanks of the best-matching
  // composition breaks closure by the difference between compositions -- rows
  // that contradict their own sequence, which is exactly what a downstream
  // search consumes as a precursor constraint. Now that each spelling is
  // rescored against its own pair mass the identity is restored, and it is worth
  // asserting precisely because it is no longer automatic.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    p.tag_length = 6; p.max_gaps = 1; p.max_tag_count = 0;
    const FASTag::Tables tab(p);
    double pmz = 0;
    const MSSpectrum s = synth(pep, 20, 11, pmz);
    const auto tags = FASTag::tagSpectrum(s, pmz, 2, p, tab);

    const double prec_res = pmz * 2 - 2 * Constants::PROTON_MASS_U
                          - EmpiricalFormula("H2O").getMonoWeight();
    int checked = 0, closed = 0, gapped = 0;
    double worst = 0;
    for (const auto& t : tags)
    {
      double m = 0;
      for (char c : t.seq)
        m += ResidueDB::getInstance()->getResidue(std::string(1, c))->getMonoWeight(Residue::Internal);
      const double err = std::fabs(t.nterm_mass + m + t.cterm_mass - prec_res);
      ++checked; worst = std::max(worst, err);
      if (err < 0.05) ++closed;
      if (t.gapped) ++gapped;
    }
    CHECK(checked > 0, "no tags to check closure on");
    CHECK(gapped > 0, "no gapped tag in the closure check, so it proves nothing");
    CHECK(closed == checked, "%d/%d rows do not close on their own mass "
          "(worst %.4f Da) -- a spelling is carrying another composition's flanks",
          closed, checked, worst);
    std::printf("8. mass closure: %d/%d rows satisfy nterm+seq+cterm == precursor "
                "(%d gapped, worst %.5f Da)\n", closed, checked, gapped, worst);
  }

  // 9. a charge-3 precursor survives, with two fragment charges in play
  //
  // Every other test here uses charge 2, where n_frag_charges == 1. Nothing
  // exercised the n_frag_charges > 1 path at all, which is how a real bug lived
  // there: prepare() pooled the complement population across charges while
  // scorePath counted at one charge, so the hypergeometric's K and obs came from
  // different populations. Fixed; this test covers the path.
  //
  // WHAT THIS DOES NOT PROVE. It does not discriminate that bug: reintroducing
  // the pooled count leaves this test passing with byte-identical output, which
  // was verified rather than assumed. A discriminating test needs a spectrum
  // whose complement population is EMPTY at one fragment charge and non-empty at
  // another -- then pooled and per-charge disagree about whether the complement
  // subscore applies at all, and Fisher's degrees of freedom change with it.
  // Constructing that spectrum is fiddly and is left as a follow-up rather than
  // dressed up as done.
  {
    const std::string pep = "VGAHAGEYGAEALERSAMPLERK";
    const AASequence aa = AASequence::fromString(pep);
    const double M = aa.getMonoWeight();

    // Charge 3 precursor -> n_frag_charges = 2, so +1 and +2 complements both
    // exist and a pooled count would differ from a per-charge one.
    const double pmz = (M + 3 * Constants::PROTON_MASS_U) / 3;
    MSSpectrum s;
    for (size_t i = 1; i < aa.size(); ++i)
    {
      s.emplace_back(aa.getPrefix(i).getMonoWeight(Residue::BIon, 1), 0.7);
      s.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.8);
      // a few doubly-charged fragments, so the z=2 complement population is
      // genuinely different from the z=1 one
      if (i % 3 == 0)
        s.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 2) / 2.0, 0.4);
    }
    s.sortByPosition();

    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    const FASTag::Tables tab(p);
    const auto tags = FASTag::tagSpectrum(s, pmz, 3, p, tab);

    CHECK(!tags.empty(), "no tags from a charge-3 precursor");
    // Every E-value must be finite and positive. A mismatched population can
    // push the hypergeometric outside its support, which is how this surfaces.
    int bad = 0;
    for (const auto& t : tags)
      if (!(t.evalue > 0.0) || !std::isfinite(t.evalue) ||
          !(t.p_complement >= 0.0 && t.p_complement <= 1.0)) ++bad;
    CHECK(bad == 0, "%d tags have an out-of-range E-value or complement p-value", bad);
    int correct = 0;
    for (const auto& t : tags) if (reads(pep, t.seq)) ++correct;
    CHECK(correct > 0, "no tag from the charge-3 spectrum reads the peptide");
    std::printf("9. charge-3 precursor (2 fragment charges): %zu tags, %d read the "
                "peptide, %d with an out-of-range p-value\n", tags.size(), correct, bad);
  }

  // 10. the stored direction is N->C, asserted FORWARD-ONLY
  //
  // reads() accepts either orientation, because a b-derived tag legitimately
  // reads reversed. That is right for every other test here and useless for
  // this one: mutation testing showed the whole suite passes with spell()
  // reversed, so nothing was pinning the storage convention at all.
  //
  // A y-only spectrum removes the ambiguity. Traversal runs low->high m/z, which
  // is C->N for y ions, and spell() reverses it, so a correct tag must appear in
  // the peptide FORWARD. Searching forward only is the whole point -- do not be
  // tempted to reuse reads() here.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    synth(pep, 0, 1, pmz);                       // for the precursor m/z

    MSSpectrum y;                                // y ions only: no b/y ambiguity
    for (size_t i = 1; i < aa.size(); ++i)
      y.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.5 + 0.02 * i);
    y.sortByPosition();

    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    const FASTag::Tables tab(p);
    const auto tags = FASTag::tagSpectrum(y, pmz, 2, p, tab);

    auto fold = [](std::string x) { for (char& c : x) if (c == 'I') c = 'L'; return x; };
    const std::string fp = fold(pep);
    int fwd = 0, rev_only = 0;
    for (const auto& t : tags)
    {
      const std::string ft = fold(t.seq);
      const std::string rt(ft.rbegin(), ft.rend());
      const bool f = fp.find(ft) != std::string::npos;
      const bool r = fp.find(rt) != std::string::npos;
      if (f) ++fwd; else if (r) ++rev_only;
    }
    CHECK(fwd > 0, "no tag from a y-only spectrum reads the peptide forward");
    CHECK(fwd > rev_only,
          "%d tags read forward but %d only backwards -- the stored direction "
          "looks reversed", fwd, rev_only);
    std::printf("10. y-only spectrum: %d tags read N->C forward, %d only reversed\n",
                fwd, rev_only);
  }

  // 11. duplicated m/z peaks must not change the result
  //
  // diaTracer pseudo-spectra can carry many peaks sharing an m/z.
  // prepare() collapses them keeping
  // the strongest, because each otherwise consumes a slot in the peak budget and
  // shifts every intensity rank.
  //
  // Mutation testing showed the suite passed with that collapse disabled: the
  // synthetic spectra had no duplicates, so nothing exercised it. This feeds the
  // same spectrum twice, once with duplicates injected, and requires identical
  // output. Verified to FAIL when the collapse is removed.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    double pmz = 0;
    const MSSpectrum clean = synth(pep, 20, 5, pmz);

    // Same peaks, but every third one repeated at exactly its own m/z with a
    // lower intensity -- the case prepare() is meant to fold away.
    MSSpectrum dup;
    size_t k = 0;
    for (const auto& pk : clean)
    {
      dup.push_back(pk);
      // EQUAL intensity, not weaker. A first version injected at 0.5x, so the
      // cap discarded the duplicates before they could displace anything and the
      // test passed with the collapse removed. A duplicate only costs a slot if
      // it ranks high enough to occupy one.
      if (k++ % 3 == 0) dup.emplace_back(pk.getMZ(), pk.getIntensity());
    }
    dup.sortByPosition();
    CHECK(dup.size() > clean.size(), "no duplicates were actually injected");

    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    // The cap MUST bind, or duplicates displace nothing and this proves nothing.
    // A first version left the default 100 against ~66 peaks, and passed happily
    // with the collapse removed.
    p.max_peak_count = 30;
    const FASTag::Tables tab(p);
    const auto a = FASTag::tagSpectrum(clean, pmz, 2, p, tab);
    const auto b = FASTag::tagSpectrum(dup, pmz, 2, p, tab);

    bool same = a.size() == b.size();
    for (size_t i = 0; same && i < a.size(); ++i)
      same = a[i].seq == b[i].seq && a[i].evalue == b[i].evalue;
    CHECK(same, "duplicated m/z peaks changed the output: %zu tags vs %zu",
          a.size(), b.size());
    std::printf("11. %zu duplicate peaks injected: %zu tags either way, identical\n",
                dup.size() - clean.size(), a.size());
  }

  // 12. the peak cap keeps exactly max_peaks, and the boundary is the strongest
  //
  // Mutation testing showed an off-by-one in the cap went unnoticed. The cap is
  // the single most consequential parameter -- it decides which peaks exist at
  // all -- so its boundary deserves an exact assertion rather than a smoke test.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    synth(pep, 0, 9, pmz);                       // for the precursor m/z only

    // A controlled ladder: y ions with intensity DECREASING along the series, so
    // the strongest k peaks are exactly the first k and therefore consecutive.
    // Without that, the top-k of a noisy spectrum are scattered and no tag of
    // any length survives a tight cap -- which is a fact about noise, not about
    // the cap, and would make this test assert the wrong thing.
    MSSpectrum s;
    for (size_t i = 1; i < aa.size(); ++i)
      s.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1),
                     static_cast<float>(1.0 - 0.02 * i));
    s.sortByPosition();

    // Assert the BOUNDARY, not a bound. A length-L tag needs L+1 peaks, so with
    // the cap at exactly tag_length there can be no tag, and at tag_length + 1
    // there can. An off-by-one either way moves that edge. Asserting "no tag is
    // longer than the cap allows" instead is vacuous: tag length is fixed by
    // tag_length, so it holds for any cap.
    const int TL = 5;
    size_t at_edge = 0, past_edge = 0;
    for (int cap : {TL, TL + 1})
    {
      FASTag::Param p;
      p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
      p.max_peak_count = static_cast<size_t>(cap);
      p.tag_length = TL;
      const FASTag::Tables tab(p);
      const size_t n = FASTag::tagSpectrum(s, pmz, 2, p, tab).size();
      if (cap == TL) at_edge = n; else past_edge = n;
    }
    CHECK(at_edge == 0, "cap %d retains too many peaks: %zu tags where a "
          "%d-residue tag needs %d peaks", TL, at_edge, TL, TL + 1);
    CHECK(past_edge > 0, "cap %d retains too few peaks: no tags at all", TL + 1);
    std::printf("12. peak cap boundary: %zu tags at cap=%d, %zu at cap=%d\n",
                at_edge, TL, past_edge, TL + 1);
  }

  // 13. the gap penalty REORDERS but never removes a tag
  //
  // The invariant that protects sensitivity. Tagging is a prefilter, so the
  // penalty must change which tag is tried first and nothing else. When it was
  // first applied it also gated the E-value cutoff, and total recall fell from
  // 71.3% to 51.9% on the astral benchmark profile -- gapped tags were not
  // demoted but deleted. That is the regression this guards.
  //
  // Asserts BOTH halves: the tag sets must be equal, and the orders must differ.
  // Without the second half a penalty that did nothing at all would pass.
  {
    const std::string pep = "VGAHAGEYGAEALER";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    synth(pep, 0, 1, pmz);

    MSSpectrum y;
    for (size_t i = 1; i < aa.size(); ++i)
      y.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.5 + 0.02 * i);
    const double drop = aa.getSuffix(6).getMonoWeight(Residue::YIon, 1);
    MSSpectrum holed;
    for (const auto& pk : y) if (std::fabs(pk.getMZ() - drop) > 1e-6) holed.push_back(pk);
    holed.sortByPosition();

    // A cutoff must be ACTIVE for this test to mean anything: with max_evalue 0
    // nothing can be filtered out and the set equality holds trivially.
    FASTag::Param base;
    base.frag_tol = 0.02; base.tol_ppm = false; base.complement_tol = 0.02;
    base.tag_length = 6; base.max_gaps = 1; base.max_tag_count = 0;
    base.max_evalue = 20.0;

    FASTag::Param flat = base; flat.gap_penalty = 1.0;
    FASTag::Param pen  = base; pen.gap_penalty = 100.0;
    const FASTag::Tables tf(flat), tp(pen);

    const auto a = FASTag::tagSpectrum(holed, pmz, 2, flat, tf);
    const auto b = FASTag::tagSpectrum(holed, pmz, 2, pen, tp);

    auto keys = [](const std::vector<FASTag::Tag>& v) {
      std::vector<std::string> k;
      for (const auto& t : v) k.push_back(t.seq);
      return k;
    };
    std::vector<std::string> ka = keys(a), kb = keys(b);
    const bool order_differs = ka != kb;
    std::sort(ka.begin(), ka.end());
    std::sort(kb.begin(), kb.end());

    CHECK(!a.empty() && !b.empty(), "no tags produced; test asserts nothing");
    CHECK(ka == kb, "gap penalty changed the tag SET (%zu vs %zu tags) -- it must "
          "reorder only, or sensitivity is lost", a.size(), b.size());
    CHECK(order_differs, "gap penalty changed nothing at all; either it is not "
          "applied or this spectrum has no gapped tags to demote");

    size_t gapped = 0;
    for (const auto& t : a) if (t.gapped) ++gapped;
    CHECK(gapped > 0, "no gapped tags here, so the penalty is untested");
    std::printf("13. gap penalty reorders only: %zu tags both ways, %zu gapped, "
                "order changed=%d\n", a.size(), gapped, order_differs ? 1 : 0);
  }

  // 14. deisotoping must survive an ion-trap tolerance
  //
  // OpenMS's deisotoper throws above 100 ppm or 0.1 Da, and FASTag passed the
  // fragment tolerance straight through -- so deisotoping at the 0.3 Da an ion
  // trap needs killed the tool with an uncaught exception. The combination is
  // reachable by following doc/TEST-DATA.md, which names 0.3 Da for the Eclipse
  // benchmark file.
  {
    double pmz = 0;
    const MSSpectrum s = synth("VGAHAGEYGAEALER", 40, 5, pmz);
    FASTag::Param p;
    p.frag_tol = 0.3; p.tol_ppm = false; p.complement_tol = 0.3;
    p.deisotope = true; p.tag_length = 3;
    const FASTag::Tables tab(p);
    bool threw = false;
    try { FASTag::tagSpectrum(s, pmz, 2, p, tab); }
    catch (...) { threw = true; }
    CHECK(!threw, "deisotoping threw at a 0.3 Da fragment tolerance");
    std::printf("14. deisotope at 0.3 Da (ion trap): no exception\n");
  }

  // 16. res_conf: one value per residue, N->C ORDER (the reversal trap), gap
  //     duplication, and consistency with min/mean within quantization.
  {
    double pmz;
    const std::string pep = "VGAHAGEYGAEALER";
    const MSSpectrum s = synth(pep, 0, 21, pmz);
    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02;
    p.tag_length = 5; p.per_residue_conf = true;
    const FASTag::Tables tab(p);
    const auto tags = FASTag::tagSpectrum(s, pmz, 2, p, tab);
    CHECK(!tags.empty(), "res_conf run yields tags");
    bool sizes = true, consistent = true;
    for (const auto& t : tags)
    {
      if (t.res_conf.size() != t.n_res) sizes = false;
      int mn = 101, sum = 0;
      // min/mean are EDGE-weighted; a gap writes its edge value twice, so
      // recompute over edges by collapsing the duplicate.
      for (size_t i = 0; i < t.res_conf.size(); ++i)
      {
        mn = std::min(mn, static_cast<int>(t.res_conf[i]));
        sum += t.res_conf[i];
      }
      if (std::fabs(mn / 100.0 - t.min_conf) > 0.011) consistent = false;
      // The mean identity is edge-weighted vs residue-weighted (a gap writes
      // its edge twice), so only the ungapped case is directly comparable.
      if (!t.gapped && t.n_res > 1 &&
          std::fabs(sum / (100.0 * t.res_conf.size()) - t.mean_conf) > 0.011)
        consistent = false;
    }
    CHECK(sizes, "res_conf has exactly n_res entries");
    CHECK(consistent, "min(res_conf)/100 matches min_conf within quantization");

    // ORDER, pinned by construction: four peaks at exact residue spacings
    // S, G, A (low->high m/z), the HIGHEST-m/z peak nearly dead. Traversal is
    // C->N, storage N->C, so the spelled tag is "AGS" and the weak edge -- A,
    // resting on the dead peak -- must surface at INDEX 0 after the reversal.
    // A mirrored implementation puts it at index 2; no other check catches
    // that (the pair mass is direction-blind).
    {
      MSSpectrum ms;
      ms.emplace_back(200.0, 1000.0f);
      ms.emplace_back(200.0 + 87.03203, 900.0f);              // +S
      ms.emplace_back(200.0 + 87.03203 + 57.02146, 800.0f);   // +G
      ms.emplace_back(200.0 + 87.03203 + 57.02146 + 71.03711, 5.0f);  // +A, weak
      FASTag::Param mp;
      mp.frag_tol = 0.02; mp.tol_ppm = false; mp.complement_tol = 0.02;
      mp.tag_length = 3; mp.per_residue_conf = true;
      const FASTag::Tables mtab(mp);
      const auto mtags = FASTag::tagSpectrum(ms, 600.0, 1, mp, mtab);
      bool found = false, ordered = false;
      for (const auto& t : mtags)
        if (FASTag::baseSequence(t.seq) == "AGS" && t.res_conf.size() == 3)
        {
          found = true;
          ordered = t.res_conf[0] < t.res_conf[2] &&
                    t.res_conf[0] == *std::min_element(t.res_conf.begin(), t.res_conf.end());
        }
      CHECK(found, "the constructed AGS tag is emitted");
      CHECK(ordered, "the weak N-terminal edge's confidence sits at index 0 (reversal correct)");
    }
    // gap duplication
    FASTag::Param pg = p;
    pg.max_gaps = 1; pg.tag_length = 4;
    const FASTag::Tables tabg(pg);
    const auto tg = FASTag::tagSpectrum(s, pmz, 2, pg, tabg);
    bool gap_dup = true, saw_gap = false;
    for (const auto& t : tg)
    {
      if (!t.gapped) continue;
      saw_gap = true;
      if (t.res_conf.size() != t.n_res) gap_dup = false;
    }
    CHECK(!saw_gap || gap_dup, "gapped tags still carry n_res confidences");
    std::printf("16. res_conf: sizes, min agreement, order observable, gaps%s\n",
                saw_gap ? "" : " (no gapped tag in fixture)");
  }

  // 17. mergeLengths, on synthetic per-length lists (index 0 = shortest seed).
  // Each tag carries its own row ID in low_mz, which is not part of the key.
  // The rule decides real -tag_lengths output (thousands of exact E-value ties
  // on iPRG), but real data never exercises the charge and gapped parts of the
  // key, and the shell test cannot decide a printed tie, so it is pinned here.
  {
    auto tag = [](int id, const std::string& seq, double evalue, int charge = 1,
                  bool gapped = false, double nterm = 100.0) {
      FASTag::Tag t;
      t.seq = seq; t.evalue = evalue; t.charge = charge; t.gapped = gapped;
      t.nterm_mass = nterm; t.cterm_mass = 200.0; t.low_mz = id;
      return t;
    };
    const std::vector<std::vector<FASTag::Tag>> per_length = {
        {tag(1, "TIE", 0.2),             // exact tie with id 11: the shorter keeps it
         tag(2, "LOW", 0.5),             // id 12 scores lower: this one goes
         tag(3, "CHG", 0.3),             // id 13 differs in charge only: both stay
         tag(4, "GAP", 0.4),             // id 14 differs in gapped only: both stay
         tag(5, "REP", 0.6),             // repeated here, best 0.05 beats id 15's 0.1,
         tag(6, "REP", 0.05),            //   so both 5 and 6 stay, unchanged
         tag(7, "MASS", 0.3),            // id 17 differs by 1e-7 Da in nterm: both stay
         tag(8, "S[Phospho]TK", 0.3),    // id 18 is "STK": annotations count, both stay
         tag(9, "BST", 0.05)},           // ids 19, 20 have best 0.02 < 0.05: 9 goes
        {tag(11, "TIE", 0.2),
         tag(12, "LOW", 0.1),            // ties id 21 in the longest: kept here
         tag(13, "CHG", 0.01, 2),
         tag(14, "GAP", 0.01, 1, true),
         tag(15, "REP", 0.1),
         tag(16, "ONE", 0.9),            // one length only: stays
         tag(17, "MASS", 0.01, 1, false, 100.0 + 1e-7),
         tag(18, "STK", 0.01),
         tag(19, "BST", 0.3),            // the length's best is its second row, not its first
         tag(20, "BST", 0.02)},
        {tag(21, "LOW", 0.1),
         tag(22, "TIE", 0.2)}};          // a three-way tie: still the shortest
    std::vector<double> got;
    for (const FASTag::Tag& t : FASTag::mergeLengths(per_length)) got.push_back(t.low_mz);
    const std::vector<double> want = {1, 3, 4, 5, 6, 7, 8, 12, 13, 14, 16, 17, 18, 19, 20};
    std::string g;
    for (double id : got) g += " " + std::to_string(static_cast<int>(id));
    CHECK(got == want, "mergeLengths kept rows%s; want 1 3 4 5 6 7 8 12 13 14 16 17 18 19 20", g.c_str());
    // One length: nothing to merge, every row in order (the tool does not call
    // it for one length, but the rule must not drop a within-length repeat).
    const auto one = FASTag::mergeLengths({per_length[0]});
    CHECK(one.size() == per_length[0].size(), "one length keeps all %zu rows, got %zu",
          per_length[0].size(), one.size());
    std::printf("17. mergeLengths: ties to the shorter, lowest best E-value, exact key\n");
  }

  // 18. a full gap budget keeps the same isobaric spelling in every process
  //
  // A gap's window can hold more spellings than MAX_GAP_SPELLINGS (8). Pairs
  // are admitted lightest first, so the cut can fall inside a group of
  // isobaric compositions, and which one survived used to follow the last bit
  // of OpenMS's residue masses (summed in Element* order, i.e. heap order,
  // which Windows randomises per process) and std::sort's order among ties:
  // on Windows one -tag_lengths run wrote HMPSADK where another wrote HMPSEGK.
  // The spelling decides now. At 1 Da, the window around V+T holds AK, PC and
  // AE (6 spellings) and room for one of SL/VT; around N+E, NQ, LE and NK,
  // and room for one of DQ/NE. On Linux x86-64 the old order kept VT here; it
  // kept NE in FASTag itself but DQ in this binary, whose heap differs.
  {
    struct Case { std::string pep, kept, dropped; };
    const auto rev = [](std::string x) { std::reverse(x.begin(), x.end()); return x; };
    for (const Case& c : {Case{"GAVTWGR", "SL", "VT"}, Case{"GANEWGR", "DQ", "NE"}})
    {
      // y1, y2, y3 and y5 only: y4 deleted, so y3 -> y5 is one gap step over
      // exactly that pair, and y6 too, which y3 would otherwise also reach
      // within 1 Da by a pair (DR for A+V+T).
      const AASequence aa = AASequence::fromString(c.pep);
      double pmz = 0;
      synth(c.pep, 0, 1, pmz);   // for the precursor m/z only
      MSSpectrum y;
      for (size_t i = 1; i < aa.size(); ++i)
        if (i != 4 && i != 6) y.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.5 + 0.02 * i);
      y.sortByPosition();
      const double from = aa.getSuffix(3).getMonoWeight(Residue::YIon, 1);

      FASTag::Param p;
      p.frag_tol = 1.0; p.tol_ppm = false; p.complement_tol = 0.02;
      p.tag_length = 2; p.max_gaps = 1; p.max_tag_count = 0; p.max_evalue = 0;
      const FASTag::Tables tab(p);
      std::set<std::string> at_gap;
      for (const auto& t : FASTag::tagSpectrum(y, pmz, 2, p, tab))
        if (t.gapped && t.charge == 1 && std::fabs(t.low_mz - from) < 1e-6) at_gap.insert(t.seq);
      std::string got;
      for (const auto& s : at_gap) got += " " + s;
      CHECK(at_gap.size() == 8, "%s: %zu spellings at the gap, want the full budget of 8:%s",
            c.pep.c_str(), at_gap.size(), got.c_str());
      CHECK(at_gap.count(c.kept) && at_gap.count(rev(c.kept)),
            "%s: the budget must keep %s (both orders):%s", c.pep.c_str(), c.kept.c_str(), got.c_str());
      CHECK(!at_gap.count(c.dropped) && !at_gap.count(rev(c.dropped)),
            "%s: the budget must drop %s, the isobaric spelling after %s:%s",
            c.pep.c_str(), c.dropped.c_str(), c.kept.c_str(), got.c_str());
    }
    std::printf("18. a full gap budget cuts isobaric groups by spelling (SL over VT, DQ over NE)\n");
  }

  // 18b. A full gap budget and an E-value cutoff
  //
  // The cases of 18 at 1 Da, where the budget binds. With an E-value cutoff
  // the seed count comes from the graph's stored spelling count
  // (Graph::gspell, Reach) instead of emit()'s pushes; both must count the
  // same spellings, or every E-value of the spectrum moves. A cutoff at the
  // median E prunes, and each surviving tag must carry the E-value of the
  // unpruned run.
  {
    for (const std::string pep : {"GAVTWGR", "GANEWGR"})
    {
      const AASequence aa = AASequence::fromString(pep);
      double pmz = 0;
      synth(pep, 0, 1, pmz);
      MSSpectrum y;
      for (size_t i = 1; i < aa.size(); ++i)
        if (i != 4 && i != 6) y.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.5 + 0.02 * i);
      y.sortByPosition();

      FASTag::Param p;
      p.frag_tol = 1.0; p.tol_ppm = false; p.complement_tol = 0.02;
      p.tag_length = 2; p.max_gaps = 1; p.max_tag_count = 0; p.max_evalue = 0;
      const FASTag::Tables tab(p);
      const auto all = FASTag::tagSpectrum(y, pmz, 2, p, tab);
      std::vector<double> es;
      for (const auto& t : all) es.push_back(t.evalue);
      std::sort(es.begin(), es.end());
      FASTag::Param cut = p;
      cut.max_evalue = es.empty() ? 1.0 : es[es.size() / 2];
      const FASTag::Tables tc(cut);
      size_t n_cut = 0, n_bad = 0;
      for (const auto& t : FASTag::tagSpectrum(y, pmz, 2, cut, tc))
      {
        ++n_cut;
        bool found = false;
        for (const auto& u : all)
          if (u.seq == t.seq && u.charge == t.charge && std::fabs(u.low_mz - t.low_mz) < 1e-9)
            found = found || u.evalue == t.evalue;
        n_bad += !found;
      }
      CHECK(n_cut > 0 && n_bad == 0, "%s: with a cutoff %zu of %zu tags differ from the unpruned E-values",
            pep.c_str(), n_bad, n_cut);
    }
    std::printf("18b. a full gap budget gives the same E-values with and without a cutoff\n");
  }

  // 19. m/z fidelity is calibrated per peak in ppm: no m/z dependence
  //
  // Independent +-10 ppm errors on every peak, 20 ppm tolerance. The SSE used
  // to be divided by the tolerance at the tag's LOWEST peak, so tags starting
  // at low m/z (whose later peaks have several times that tolerance) read up
  // to ~16x the true SSE and their p_mzfidelity sat near 1 (mean ~0.7 below
  // 300 m/z against ~0.1 above 1000). Per-peak normalisation makes it flat.
  {
    const std::string pep = "GASPVTLNDQKEMHFRYWGASPVTLNDK";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    synth(pep, 0, 1, pmz);
    FASTag::Param p;
    p.frag_tol = 20; p.tol_ppm = true; p.complement_tol = 0.02;
    p.tag_length = 4; p.max_tag_count = 0; p.max_evalue = 0;
    const FASTag::Tables tab(p);
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> err(-10e-6, 10e-6);
    double lo_sum = 0, hi_sum = 0;
    int lo_n = 0, hi_n = 0;
    for (int rep = 0; rep < 60; ++rep)
    {
      MSSpectrum y;
      for (size_t i = 1; i < aa.size(); ++i)
      {
        const double mz = aa.getSuffix(i).getMonoWeight(Residue::YIon, 1);
        y.emplace_back(mz * (1.0 + err(rng)), 0.5 + 0.01 * static_cast<double>(i));
      }
      y.sortByPosition();
      for (const auto& t : FASTag::tagSpectrum(y, pmz, 2, p, tab))
      {
        if (t.charge != 1 || t.gapped || t.n_res != 4) continue;
        if (t.low_mz < 450) { lo_sum += t.p_mzfidelity; ++lo_n; }
        else if (t.low_mz > 1500) { hi_sum += t.p_mzfidelity; ++hi_n; }
      }
    }
    CHECK(lo_n > 50 && hi_n > 50, "too few tags (%d low, %d high); the test asserts nothing", lo_n, hi_n);
    const double lo = lo_n ? lo_sum / lo_n : 0, hi = hi_n ? hi_sum / hi_n : 1;
    CHECK(lo < 2.0 * hi, "p_mzfidelity depends on m/z: mean %.3f below 450 m/z vs %.3f above 1500", lo, hi);
    std::printf("19. m/z fidelity in ppm is flat: mean p %.3f (low m/z) vs %.3f (high)\n", lo, hi);
  }

  // 20. a complete ladder grows no gap edges
  //
  // A gap stands for one missing peak. With every y ion present, gaps=1 used
  // to add a gapped re-reading for every pair of peaks two residues apart,
  // all counted in n_seeds, so the contiguous tags' E-values got worse with no
  // new evidence. The peptide avoids N, Q, R and W inside the ladder: a single
  // step by one of those IS a two-residue sum (GG, GA, GV, AD...), and that
  // gapped alternative reading stays, as it should.
  {
    const std::string pep = "SAMPLEFPETDYK";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    synth(pep, 0, 1, pmz);
    MSSpectrum y;
    for (size_t i = 1; i < aa.size(); ++i)
      y.emplace_back(aa.getSuffix(i).getMonoWeight(Residue::YIon, 1), 0.5 + 0.02 * static_cast<double>(i));
    y.sortByPosition();
    FASTag::Param off;
    off.frag_tol = 0.02; off.tol_ppm = false; off.complement_tol = 0.02;
    off.tag_length = 4; off.max_tag_count = 0; off.max_evalue = 0;
    FASTag::Param on = off; on.max_gaps = 1;
    const FASTag::Tables tf(off), tn(on);
    const auto a = FASTag::tagSpectrum(y, pmz, 2, off, tf);
    const auto b = FASTag::tagSpectrum(y, pmz, 2, on, tn);
    size_t gapped = 0;
    for (const auto& t : b) gapped += t.gapped ? 1 : 0;
    CHECK(!a.empty(), "no tags; the test asserts nothing");
    CHECK(gapped == 0, "%zu gapped rows on a complete ladder (no peak is missing)", gapped);
    bool same = a.size() == b.size();
    for (size_t i = 0; same && i < a.size(); ++i)
      same = a[i].seq == b[i].seq && a[i].evalue == b[i].evalue;
    CHECK(same, "gaps on changed the contiguous tags or their E-values (%zu vs %zu rows)", a.size(), b.size());
    std::printf("20. complete ladder: %zu rows with gaps off, %zu with gaps on, %zu gapped\n",
                a.size(), b.size(), gapped);
  }

  // 21. deisotoping does not depend on the intensity scale
  //
  // The ported ThresholdMower step drops peaks below an absolute 0.05. synth()
  // writes intensities in [0.02, 1], i.e. relative ones, and lost every peak
  // under 0.05 with deisotoping on; scaled by 2^-10 it lost all and gave no
  // tag. Powers of two keep the float intensities exact.
  {
    double pmz = 0;
    const MSSpectrum s = synth("VGAHAGEYGAEALER", 60, 11, pmz);
    FASTag::Param p;
    p.frag_tol = 20; p.tol_ppm = true; p.complement_tol = 0.02;
    p.deisotope = true; p.tag_length = 3; p.max_tag_count = 0; p.max_evalue = 0;
    const FASTag::Tables tab(p);
    const auto ref = FASTag::tagSpectrum(s, pmz, 2, p, tab);
    CHECK(!ref.empty(), "no tags at scale 1; the test asserts nothing");
    for (double scale : {1024.0, 1.0 / 1024.0, 1.0 / 1048576.0})
    {
      MSSpectrum c = s;
      for (auto& pk : c) pk.setIntensity(static_cast<float>(pk.getIntensity() * scale));
      const auto got = FASTag::tagSpectrum(c, pmz, 2, p, tab);
      bool same = got.size() == ref.size();
      for (size_t i = 0; same && i < got.size(); ++i)
        same = got[i].seq == ref[i].seq && got[i].evalue == ref[i].evalue
               && got[i].nterm_mass == ref[i].nterm_mass;
      CHECK(same, "intensities x %g changed the tags (%zu vs %zu)", scale, got.size(), ref.size());
    }
    std::printf("21. deisotoping is scale-invariant: %zu tags at every scale\n", ref.size());
  }

  // 22. a fragment seen as 1+ and 2+ is one peak after deisotoping
  //
  // For a 3+ precursor every y ion is present as 1+ and as 2+, each with its
  // C13 isotope, at +-3 ppm. The deisotoper moves the 2+ copy onto the 1+
  // scale a few ppm from the 1+ copy; both survived, so every tag was emitted
  // twice with flanks ~1e-4 Da apart.
  {
    const std::string pep = "LGEYGFQNALLVR";
    const AASequence aa = AASequence::fromString(pep);
    const double P = Constants::PROTON_MASS_U, C13 = Constants::C13C12_MASSDIFF_U;
    const double pmz3 = (aa.getMonoWeight() + 3 * P) / 3;
    MSSpectrum s;
    for (size_t i = 1; i < aa.size(); ++i)
    {
      const double M = aa.getSuffix(i).getMonoWeight(Residue::Full, 0);  // neutral y
      const double e1 = (i % 2 ? 3e-6 : -3e-6), e2 = -e1;
      const double r = M / 1800.0;   // the averagine M+1 ratio the deisotoper expects
      s.emplace_back((M + P) * (1 + e1), 1.0);
      s.emplace_back((M + P + C13) * (1 + e1), r);
      s.emplace_back((M + 2 * P) / 2 * (1 + e2), 0.7);
      s.emplace_back((M + 2 * P + C13) / 2 * (1 + e2), 0.7 * r);
    }
    s.sortByPosition();
    FASTag::Param p;
    p.frag_tol = 20; p.tol_ppm = true; p.complement_tol = 0.02;
    p.deisotope = true; p.tag_length = 4; p.max_tag_count = 0; p.max_evalue = 0;
    const FASTag::Tables tab(p);
    const auto tags = FASTag::tagSpectrum(s, pmz3, 3, p, tab);
    size_t dup = 0;
    for (size_t i = 0; i < tags.size(); ++i)
      for (size_t j = i + 1; j < tags.size(); ++j)
        if (tags[i].seq == tags[j].seq && tags[i].charge == tags[j].charge
            && std::fabs(tags[i].nterm_mass - tags[j].nterm_mass) < 0.01
            && tags[i].nterm_mass != tags[j].nterm_mass)
          ++dup;
    size_t correct = 0;
    for (const auto& t : tags) correct += reads(pep, t.seq) ? 1 : 0;
    CHECK(correct > 0, "no correct tag; the test asserts nothing");
    CHECK(dup == 0, "%zu tag pairs differ only by ~1e-4 Da flanks (1+ and moved 2+ copies)", dup);
    std::printf("22. 1+/2+ copies merged: %zu tags, %zu correct, %zu near-duplicate pairs\n",
                tags.size(), correct, dup);
  }

  // 23. The census diag (-census): passing a SpectrumDiag never changes the
  //     tags (seq, masses, E-value bits, order), n_kept agrees with the
  //     minimum peak count, and every tag has high_mz >= low_mz and a
  //     positive path TIC. Single- and multi-length overloads alike.
  {
    FASTag::Param p;
    p.frag_tol = 0.02; p.tol_ppm = false; p.complement_tol = 0.02; p.max_gaps = 1;
    const FASTag::Tables tab(p);
    std::vector<FASTag::Param> lp(2, p);
    lp[0].tag_length = 3; lp[1].tag_length = 5;
    const std::vector<FASTag::Tables> ltab = {FASTag::Tables(lp[0]), FASTag::Tables(lp[1])};
    auto same = [](const std::vector<FASTag::Tag>& a, const std::vector<FASTag::Tag>& b) {
      if (a.size() != b.size()) return false;
      for (size_t i = 0; i < a.size(); ++i)
        if (a[i].seq != b[i].seq || std::memcmp(&a[i].evalue, &b[i].evalue, sizeof(double)) != 0
            || a[i].nterm_mass != b[i].nterm_mass || a[i].cterm_mass != b[i].cterm_mass
            || a[i].charge != b[i].charge || a[i].low_mz != b[i].low_mz)
          return false;
      return true;
    };
    size_t n_tags = 0, n_spec = 0;
    for (const auto& pep : peps)
      for (int noise : {0, 30})
      {
        double pmz = 0;
        const MSSpectrum s = synth(pep, noise, 5, pmz);
        FASTag::SpectrumDiag d;
        const auto plain = FASTag::tagSpectrum(s, pmz, 2, p, tab);
        const auto with = FASTag::tagSpectrum(s, pmz, 2, p, tab, &d);
        CHECK(same(plain, with), "%s: tags differ with a diag pointer", pep.c_str());
        CHECK(d.prepared && !d.bad_precursor, "%s: diag not filled", pep.c_str());
        CHECK(d.enough_peaks == (d.n_kept >= size_t(std::max(2, p.tag_length + 1 - p.max_gaps))),
              "%s: enough_peaks %d with %zu kept", pep.c_str(), int(d.enough_peaks), d.n_kept);
        CHECK(d.n_kept > 0 && d.n_kept <= s.size(), "%s: n_kept %zu of %zu", pep.c_str(), d.n_kept, s.size());
        CHECK(with.empty() || d.n_edges > 0, "%s: tags without edges", pep.c_str());
        for (const auto& t : with)
        {
          CHECK(t.high_mz > t.low_mz, "%s: high_mz %g <= low_mz %g", pep.c_str(), t.high_mz, t.low_mz);
          CHECK(t.peak_tic > 0, "%s: peak_tic %g", pep.c_str(), double(t.peak_tic));
        }
        n_tags += with.size();
        ++n_spec;

        FASTag::SpectrumDiag dm;
        const auto mplain = FASTag::tagSpectrum(s, pmz, 2, lp, ltab);
        const auto mwith = FASTag::tagSpectrum(s, pmz, 2, lp, ltab, &dm);
        CHECK(mplain.size() == mwith.size() && same(mplain[0], mwith[0]) && same(mplain[1], mwith[1]),
              "%s: multi-length tags differ with a diag pointer", pep.c_str());
        CHECK(dm.n_kept == d.n_kept && dm.n_compl == d.n_compl && dm.n_edges == d.n_edges,
              "%s: multi-length diag differs from single (%zu/%zu kept, %zu/%zu edges)", pep.c_str(),
              dm.n_kept, d.n_kept, dm.n_edges, d.n_edges);
      }
    // Too few peaks, and a NaN precursor.
    MSSpectrum two;
    two.emplace_back(300.1, 10.0f);
    two.emplace_back(400.2, 20.0f);
    FASTag::SpectrumDiag d2;
    CHECK(FASTag::tagSpectrum(two, 600.0, 2, p, tab, &d2).empty() && d2.prepared && !d2.enough_peaks
              && d2.n_kept == 2 && d2.n_edges == 0,
          "2 peaks: prepared %d enough %d kept %zu", int(d2.prepared), int(d2.enough_peaks), d2.n_kept);
    FASTag::SpectrumDiag dn;
    dn.n_kept = 99;  // reset by the call
    CHECK(FASTag::tagSpectrum(two, std::nan(""), 2, p, tab, &dn).empty() && dn.bad_precursor && !dn.prepared
              && dn.n_kept == 0,
          "NaN precursor diag");
    CHECK(n_tags > 0, "no tags at all; the check asserts nothing");
    std::printf("23. census diag: %zu tags over %zu spectra unchanged by the diag pointer\n", n_tags, n_spec);
  }

  // 24. extension at a Da tolerance stops where the spectrum cannot decide (#151)
  //
  // A complete b/y ladder of FHWMYEK at 0.5 Da plus decoy peaks one residue
  // below y1. The checks count the tags whose path peaks (Tag::path_mz) hold
  // a decoy, against the seeds' count without extension (a seed may start on
  // a decoy; extension must add none where the step is undecidable):
  //   (a) one decoy, y1 - A, without a complementary ion: the greedy walk of
  //       1.19.0 (extension_da_stop false) reaches it, the stop does not;
  //   (a') the same decoy with its complement: the stop reaches it too, so
  //       (a) is the complement rule at work, not a walk that never gets there;
  //   (b) two decoys, y1 - A and y1 - S, each with its complement: the step
  //       is ambiguous and the stop reaches neither;
  //   (e) one decoy between L and N (0.96 Da apart, each within 0.5 Da),
  //       with its complement: one peak, two residue masses -- ambiguous by
  //       mass alone (K and Q are no fixture: at 0.5 Da the alphabet keeps
  //       one of them);
  //   (c) a ppm tolerance ignores the switch; (d) the clean ladder extends.
  // A ladder rich in G and A (VGAHAGEYGAEALER) is no fixture for this: at 0.5
  // Da its two-residue steps read as one residue (GA as K/Q), and the stop
  // ends every walk before it reaches y1.
  {
    const std::string pep = "FHWMYEK";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    const MSSpectrum ladder = synth(pep, 0, 1, pmz);
    const double M = aa.getMonoWeight();
    const double y1 = aa.getSuffix(1).getMonoWeight(Residue::YIon, 1);
    const auto res = [](char r) { return ResidueDB::getInstance()->getResidue(r)->getMonoWeight(Residue::Internal); };
    const auto compl1 = [&](double mz) { return M + 2 * Constants::PROTON_MASS_U - mz; };  // 1+ partner
    const auto with = [&](const std::vector<double>& extra) {
      MSSpectrum t = ladder;
      for (double mz : extra) t.emplace_back(mz, 1.0);
      t.sortByPosition();
      return t;
    };
    FASTag::Param da;
    da.frag_tol = 0.5; da.tol_ppm = false; da.complement_tol = 0.5; da.max_extension = 6;
    da.max_tag_count = 0; da.max_evalue = 0;   // every candidate: a cap or the cutoff could hide one through a decoy
    FASTag::Param da_stop = da; da_stop.extension_da_stop = true;
    FASTag::Param seeds = da; seeds.max_extension = 0;
    const FASTag::Tables tda(da), tst(da_stop), tse(seeds);
    struct Count { int ext = 0, decoy = 0; size_t maxlen = 0; };
    const auto count = [&](const MSSpectrum& sp, const FASTag::Param& p, const FASTag::Tables& tb,
                           const std::vector<double>& decoys) {
      Count c;
      for (const auto& t : FASTag::tagSpectrum(sp, pmz, 2, p, tb))
      {
        c.maxlen = std::max(c.maxlen, t.seq.size());
        if (t.extended) ++c.ext;
        bool hit = false;
        for (double d : decoys)
          for (double mz : t.path_mz) hit = hit || std::fabs(mz - d) < 1e-6;
        c.decoy += hit;
      }
      return c;
    };
    const double dA = y1 - res('A'), dS = y1 - res('S');
    // (a) no complement
    const MSSpectrum a = with({dA});
    const Count ag = count(a, da, tda, {dA}), as = count(a, da_stop, tst, {dA}), a0 = count(a, seeds, tse, {dA});
    CHECK(ag.decoy > a0.decoy, "(a) the greedy walk should reach the decoy (%d vs %d seeds; the fixture would test nothing)",
          ag.decoy, a0.decoy);
    CHECK(as.ext > 0 && as.decoy == a0.decoy, "(a) with the stop: %d tags reach the decoy, seeds %d (%d extended)",
          as.decoy, a0.decoy, as.ext);
    // (a') with its complement
    const MSSpectrum ac = with({dA, compl1(dA)});
    const Count acs = count(ac, da_stop, tst, {dA}), ac0 = count(ac, seeds, tse, {dA});
    CHECK(acs.decoy > ac0.decoy, "(a') with a complement the stop should reach the decoy (%d vs %d seeds)",
          acs.decoy, ac0.decoy);
    // (b) two decoys with complements: ambiguous
    const MSSpectrum b = with({dA, dS, compl1(dA), compl1(dS)});
    const Count bg = count(b, da, tda, {dA, dS}), bs = count(b, da_stop, tst, {dA, dS}), b0 = count(b, seeds, tse, {dA, dS});
    CHECK(bg.decoy > b0.decoy, "(b) the greedy walk should reach a decoy (%d vs %d seeds)", bg.decoy, b0.decoy);
    CHECK(bs.ext > 0 && bs.decoy == b0.decoy, "(b) with the stop: %d tags reach a decoy, seeds %d (%d extended)",
          bs.decoy, b0.decoy, bs.ext);
    // (e) one peak, two residue masses (L and N both fit it)
    const double dKQ = y1 - 0.5 * (res('L') + res('N'));
    const MSSpectrum e = with({dKQ, compl1(dKQ)});
    const Count eg = count(e, da, tda, {dKQ}), es = count(e, da_stop, tst, {dKQ}), e0 = count(e, seeds, tse, {dKQ});
    CHECK(eg.decoy > e0.decoy, "(e) the greedy walk should reach the L/N decoy (%d vs %d seeds)", eg.decoy, e0.decoy);
    CHECK(es.ext > 0 && es.decoy == e0.decoy, "(e) with the stop: %d tags reach the L/N decoy, seeds %d (%d extended)",
          es.decoy, e0.decoy, es.ext);
    // (c) ppm: the switch changes nothing
    FASTag::Param pp; pp.frag_tol = 20; pp.tol_ppm = true; pp.complement_tol = 20; pp.max_extension = 6;
    FASTag::Param pps = pp; pps.extension_da_stop = true;
    const FASTag::Tables tpp(pp), tps(pps);
    const auto r0 = FASTag::tagSpectrum(a, pmz, 2, pp, tpp), r1 = FASTag::tagSpectrum(a, pmz, 2, pps, tps);
    bool same = r0.size() == r1.size() && !r0.empty();
    for (size_t i = 0; same && i < r0.size(); ++i) same = r0[i].seq == r1[i].seq && r0[i].evalue == r1[i].evalue;
    CHECK(same, "(c) ppm output differs with extension_da_stop (%zu vs %zu tags)", r0.size(), r1.size());
    // (d) the clean ladder still extends beyond the seed
    const Count dl = count(ladder, da_stop, tst, {});
    CHECK(dl.ext > 0 && dl.maxlen > 3, "(d) clean ladder: %d extended, max length %zu", dl.ext, dl.maxlen);
    std::printf("24. Da extension stop: tags through a decoy, greedy -> stop (seeds): %d -> %d (%d) without a "
                "complement, %d (%d) with one; ambiguous %d -> %d (%d), one peak two masses %d -> %d (%d); ppm "
                "unchanged; clean ladder to length %zu\n",
                ag.decoy, as.decoy, a0.decoy, acs.decoy, ac0.decoy, bg.decoy, bs.decoy, b0.decoy, eg.decoy, es.decoy,
                e0.decoy, dl.maxlen);
  }

  // 25. the same stop at a ppm tolerance, opt-in apart (extension_ppm_stop; #151 follow-up)
  //
  // Test 24's counts do not work at 20 ppm: a decoy one residue below y1 is
  // already inside a seed (decoy, y1, y2, y3), whose walk up the ladder needs
  // no ambiguous step, so greedy and stop report the same tags through it.
  // The complement rule is tested on FHWMYEK's y ladder alone (no b ion, so
  // no peak has a complementary ion), the ambiguity rule by (d):
  // (mutation check 2026-12-16: with the ambiguity branch switched off at ppm,
  // (d) fails with 1 tag; (a)-(c) still pass)
  //   (a) the greedy walk extends the seeds; the ppm stop extends none;
  //   (b) the full b/y ladder (every peak complemented) still extends with it;
  //   (c) extension_ppm_stop leaves a Da tolerance alone, extension_da_stop
  //       leaves ppm alone (24 c), on both spectra.
  //   (d) the ambiguity rule at ppm (two peaks; one peak with two residue
  //       masses cannot occur at 20 ppm): the full ladder plus decoys, each
  //       with its complement, at y1 - A and y1 - S (two ways down from y1)
  //       and y3 + G (two ways up from y3). A tag holding a decoy and y5 spans
  //       5 residues, so no seed holds one; only extension can make it. The
  //       greedy walk does (seed y2..y5 extended down through y1); with the
  //       stop no tag does, while one decoy alone (dA with its complement, no
  //       ambiguity) is reached with the stop too (the walk gets there).
  {
    const std::string pep = "FHWMYEK";
    const AASequence aa = AASequence::fromString(pep);
    double pmz = 0;
    const MSSpectrum ladder = synth(pep, 0, 1, pmz);
    MSSpectrum yonly;
    for (const auto& pk : ladder)
      for (size_t i = 1; i < pep.size(); ++i)
        if (std::fabs(pk.getMZ() - aa.getSuffix(i).getMonoWeight(Residue::YIon, 1)) < 1e-6) { yonly.push_back(pk); break; }
    CHECK(yonly.size() == pep.size() - 1, "25 fixture: %zu y ions found, %zu expected", yonly.size(), pep.size() - 1);
    FASTag::Param pp;
    pp.frag_tol = 20; pp.tol_ppm = true; pp.complement_tol = 0.02; pp.max_extension = 6;  // complement_tol is in Da
    pp.max_tag_count = 0; pp.max_evalue = 0;
    FASTag::Param pp_stop = pp; pp_stop.extension_ppm_stop = true;
    FASTag::Param pp_da = pp; pp_da.extension_da_stop = true;
    FASTag::Param da;
    da.frag_tol = 0.5; da.tol_ppm = false; da.complement_tol = 0.5; da.max_extension = 6;
    da.max_tag_count = 0; da.max_evalue = 0;
    FASTag::Param da_ppm = da; da_ppm.extension_ppm_stop = true;
    const FASTag::Tables tpp(pp), tst(pp_stop), tpd(pp_da), tda(da), tdp(da_ppm);
    struct Count { int n = 0, ext = 0; size_t maxlen = 0; };
    const auto count = [&](const MSSpectrum& sp, const FASTag::Param& p, const FASTag::Tables& tb) {
      Count c;
      for (const auto& t : FASTag::tagSpectrum(sp, pmz, 2, p, tb))
      {
        ++c.n; c.maxlen = std::max(c.maxlen, t.seq.size());
        if (t.extended) ++c.ext;
      }
      return c;
    };
    const auto same = [&](const MSSpectrum& sp, const FASTag::Param& p0, const FASTag::Tables& t0,
                          const FASTag::Param& p1, const FASTag::Tables& t1) {
      const auto r0 = FASTag::tagSpectrum(sp, pmz, 2, p0, t0), r1 = FASTag::tagSpectrum(sp, pmz, 2, p1, t1);
      bool eq = r0.size() == r1.size() && !r0.empty();
      for (size_t i = 0; eq && i < r0.size(); ++i) eq = r0[i].seq == r1[i].seq && r0[i].evalue == r1[i].evalue;
      return eq;
    };
    const Count yg = count(yonly, pp, tpp), ys = count(yonly, pp_stop, tst);
    CHECK(yg.ext > 0 && yg.maxlen > 3, "25 (a) y ladder at ppm: the greedy walk should extend (%d extended, max %zu)",
          yg.ext, yg.maxlen);
    CHECK(ys.n > 0 && ys.ext == 0 && ys.maxlen == 3,
          "25 (a) y ladder at ppm with the stop: %d tags, %d extended, max length %zu (no complements: none may extend)",
          ys.n, ys.ext, ys.maxlen);
    const Count fs = count(ladder, pp_stop, tst);
    CHECK(fs.ext > 0 && fs.maxlen > 3, "25 (b) full ladder at ppm with the stop: %d extended, max length %zu", fs.ext, fs.maxlen);
    for (const MSSpectrum* sp : {static_cast<const MSSpectrum*>(&yonly), &ladder})
    {
      CHECK(same(*sp, da, tda, da_ppm, tdp), "25 (c) a Da tolerance changed with extension_ppm_stop");
      CHECK(same(*sp, pp, tpp, pp_da, tpd), "25 (c) a ppm tolerance changed with extension_da_stop");
    }
    // (d) ambiguity at ppm: tags whose path holds a decoy and y5
    const double M = aa.getMonoWeight();
    const auto yion = [&](size_t i) { return aa.getSuffix(i).getMonoWeight(Residue::YIon, 1); };
    const auto res = [](char r) { return ResidueDB::getInstance()->getResidue(r)->getMonoWeight(Residue::Internal); };
    const auto compl1 = [&](double mz) { return M + 2 * Constants::PROTON_MASS_U - mz; };
    const double dA = yion(1) - res('A'), dS = yion(1) - res('S'), uG = yion(3) + res('G'), y5 = yion(5);
    const auto with = [&](const std::vector<double>& extra) {
      MSSpectrum t = ladder;
      for (double mz : extra) t.emplace_back(mz, 1.0);
      t.sortByPosition();
      return t;
    };
    const auto spans = [&](const MSSpectrum& sp, const FASTag::Param& p, const FASTag::Tables& tb) {
      int n = 0;
      for (const auto& t : FASTag::tagSpectrum(sp, pmz, 2, p, tb))
      {
        bool decoy = false, top = false;
        for (double mz : t.path_mz)
        {
          decoy = decoy || std::fabs(mz - dA) < 1e-6 || std::fabs(mz - dS) < 1e-6;
          top = top || std::fabs(mz - y5) < 1e-6;
        }
        n += decoy && top;
      }
      return n;
    };
    const MSSpectrum amb = with({dA, dS, uG, compl1(dA), compl1(dS), compl1(uG)});
    const MSSpectrum one = with({dA, compl1(dA)});
    const int dg = spans(amb, pp, tpp), ds = spans(amb, pp_stop, tst), d1 = spans(one, pp_stop, tst);
    const Count sa = count(amb, pp_stop, tst);
    CHECK(dg > 0, "25 (d) the greedy walk should extend through a decoy to y5 (%d tags; the fixture would test nothing)", dg);
    CHECK(d1 > 0, "25 (d) one decoy, no ambiguity: the stop should reach it with y5 (%d tags)", d1);
    CHECK(ds == 0 && sa.ext > 0, "25 (d) ambiguous steps at ppm with the stop: %d tags hold a decoy and y5 (%d extended)",
          ds, sa.ext);
    std::printf("25. ppm extension stop: y ladder without complements, greedy %d extended (max length %zu) -> stop %d "
                "(max %zu); full ladder with the stop to length %zu; ambiguous steps, tags with a decoy and y5: greedy "
                "%d -> stop %d (one decoy, no ambiguity: %d); each unit's switch leaves the other alone\n",
                yg.ext, yg.maxlen, ys.ext, ys.maxlen, fs.maxlen, dg, ds, d1);
  }

  std::printf(failures ? "\n%d FAILURES\n" : "\nall checks passed\n", failures);
  return failures ? 1 : 0;
}
