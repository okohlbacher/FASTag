// Tag placement: place a tag on a database peptide by flanking
// masses and localize a single mass gap. Dataset-independent -- the "spectrum"
// flank masses are computed from the peptide itself, so a correct placement
// must reconcile with delta 0, and an injected gap must localize.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "TagRecon.h"
#include "cz_synth.h"

#include <OpenMS/CHEMISTRY/EmpiricalFormula.h>
#include <OpenMS/CHEMISTRY/Residue.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>
#include <OpenMS/CONCEPT/Constants.h>
#include <OpenMS/KERNEL/MSSpectrum.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace FASTag;
using namespace OpenMS;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
  }

  double resMass(char c)
  {
    return ResidueDB::getInstance()->getResidue(std::string(1, c))->getMonoWeight(Residue::Internal);
  }
  double sumMass(const std::string& s)
  {
    double m = 0; for (char c : s) m += resMass(c); return m;
  }

}

int main()
{
  // A tryptic peptide (ends in K, no internal K/R): trypsin yields it whole.
  // Flanked by tryptic boundaries so the digest produces it cleanly.
  const std::string pep = "SAMPLEVGATSDGK";
  std::vector<FASTAFile::FASTAEntry> entries;
  entries.emplace_back("PROT1", "test protein", "MSTVWYAAR" + pep + "GTANLEFDSK");
  ProteomeIndex idx;
  idx.build(entries, /*fixed_mods=*/{}, /*isobaric_tol=*/0);
  check(idx.proteinCount() == 1, "index built over the protein");
  TagReconciler r(0.02, /*ppm=*/false, /*both=*/true);
  r.attach(&idx, /*missed=*/0, /*min_len=*/4);
  r.setModCandidates({{"Phospho", 79.96633, "STY"}, {"Acetyl", 42.01057, "K"},
                      {"Oxidation", 15.99491, "M"}});

  // --- Exact placement: an internal 4-mer with its true flanking masses ---
  {
    const size_t pos = 4;                // tag = pep[4..8)
    const std::string tag = pep.substr(pos, 4);      // "LEVG"
    const double nflank = sumMass(pep.substr(0, pos));           // S A M P
    const double cflank = sumMass(pep.substr(pos + 4));          // A T S D G K
    auto res = r.reconcile(tag, nflank, cflank);
    bool exact = false;
    for (const auto& x : res)
      if (x.peptide == pep && x.pos == pos && x.nterm_match && x.cterm_match &&
          std::fabs(x.delta_mass) < 1e-6 && x.start == 9) exact = true;  // after MSTVWYAAR
    check(exact, "exact placement of an internal tag reconciles with delta 0, at its protein offset");
  }

  // --- Modification gap on the C-side: +79.96633 (phospho) ---
  {
    const size_t pos = 4;
    const std::string tag = pep.substr(pos, 4);
    const double nflank = sumMass(pep.substr(0, pos));
    const double cflank = sumMass(pep.substr(pos + 4)) + 79.96633;  // a phospho somewhere C-side
    auto res = r.reconcile(tag, nflank, cflank);
    bool localized = false, interpreted = false;
    for (const auto& x : res)
      if (x.peptide == pep && x.pos == pos && x.nterm_match && !x.cterm_match &&
          std::fabs(x.delta_mass - 79.96633) < 1e-3 &&
          x.region_lo == static_cast<int>(pos + 4) && x.region_hi == static_cast<int>(pep.size()) - 1)
      {
        localized = true;
        if (x.delta_interp.rfind("mod:Phospho@", 0) == 0) interpreted = true;
      }
    check(localized, "a C-side +79.966 gap localizes to the C-flank region with the right mass");
    check(interpreted, "gap interpretation reads the +79.966 gap as mod:Phospho@S/T");
  }

  // --- Substitution gap: replace a region residue X by Y, delta = m(Y)-m(X) ---
  {
    const size_t pos = 4;                               // tag "LEVG", region C = "ATSDGK"
    const std::string tag = pep.substr(pos, 4);
    // A->S substitution in the C region: delta = m(S) - m(A) = 87.03203 - 71.03711.
    const double dsub = 87.03203 - 71.03711;
    const double nflank = sumMass(pep.substr(0, pos));
    const double cflank = sumMass(pep.substr(pos + 4)) + dsub;
    auto res = r.reconcile(tag, nflank, cflank);
    bool sub = false;
    for (const auto& x : res)
      if (x.peptide == pep && !x.cterm_match && std::fabs(x.delta_mass - dsub) < 1e-3 &&
          x.delta_interp == "sub:A->S")
        sub = true;
    check(sub, "gap interpretation reads an A->S mass gap as sub:A->S");
  }

  // --- Modification gap on the N-side ---
  {
    const size_t pos = 6;
    const std::string tag = pep.substr(pos, 4);
    const double nflank = sumMass(pep.substr(0, pos)) + 42.01057;   // acetyl somewhere N-side
    const double cflank = sumMass(pep.substr(pos + 4));
    auto res = r.reconcile(tag, nflank, cflank);
    bool localized = false;
    for (const auto& x : res)
      if (x.peptide == pep && x.pos == pos && !x.nterm_match && x.cterm_match &&
          std::fabs(x.delta_mass - 42.01057) < 1e-3 &&
          x.region_lo == 0 && x.region_hi == static_cast<int>(pos) - 1)
        localized = true;
    check(localized, "an N-side +42.011 gap localizes to the N-flank region");
  }

  // --- Both flanks wrong: rejected (only one gap allowed) ---
  {
    const size_t pos = 5;
    const std::string tag = pep.substr(pos, 4);
    const double nflank = sumMass(pep.substr(0, pos)) + 16.0;
    const double cflank = sumMass(pep.substr(pos + 4)) + 16.0;
    auto res = r.reconcile(tag, nflank, cflank);
    bool any_this_pep = false;
    for (const auto& x : res) if (x.peptide == pep && x.pos == pos) any_this_pep = true;
    check(!any_this_pep, "a tag with both flanks off is rejected");
  }

  // --- Reversed (b-derived) placement: reversed tag, swapped flanks ---
  {
    const size_t pos = 4;
    const std::string tag = pep.substr(pos, 4);
    const std::string rev(tag.rbegin(), tag.rend());
    // A b-derived reading stores the tag reversed, and its flanks are what
    // FASTagger computes under the y assumption: cterm = low b ion's neutral
    // mass - H2O = N-side residues - H2O; nterm = precursor - high b ion =
    // C-side residues + H2O.
    const double water = EmpiricalFormula("H2O").getMonoWeight();
    const double nflank_spec = sumMass(pep.substr(pos + 4)) + water;  // the tag's "nterm"
    const double cflank_spec = sumMass(pep.substr(0, pos)) - water;   // the tag's "cterm"
    auto res = r.reconcile(rev, nflank_spec, cflank_spec);
    bool ok = false;
    for (const auto& x : res)
      if (x.peptide == pep && x.pos == pos && x.reversed && x.nterm_match && x.cterm_match)
        ok = true;
    check(ok, "a reversed tag reconciles with swapped, water-offset flanks");
    // The water-free swap (the old convention) is two waters off and rejected.
    bool stale = false;
    for (const auto& x : r.reconcile(rev, sumMass(pep.substr(pos + 4)), sumMass(pep.substr(0, pos))))
      if (x.peptide == pep && x.pos == pos && x.reversed && x.nterm_match && x.cterm_match)
        stale = true;
    check(!stale, "water-free swapped flanks are not an exact reversed placement");
  }

  // --- ppm: the precursor-derived N flank is judged at the peptide's mass ---
  {
    // 20 ppm of the ~500 Da N flank is 0.010 Da; a +0.015 Da error there is
    // ~10 ppm of the peptide, an ordinary precursor-scale error.
    const size_t pos = 5;
    const std::string tag = pep.substr(pos, 4);
    TagReconciler rp(20.0, /*ppm=*/true, /*both=*/true);
    rp.attach(&idx, /*missed=*/0, /*min_len=*/4);
    bool exact = false;
    for (const auto& x : rp.reconcile(tag, sumMass(pep.substr(0, pos)) + 0.015,
                                      sumMass(pep.substr(pos + 4))))
      if (x.peptide == pep && x.pos == pos && !x.reversed && x.nterm_match && x.cterm_match)
        exact = true;
    check(exact, "a precursor-scale error on the N flank still places exactly (ppm)");
    // The C flank (one low fragment) keeps its own-mass tolerance.
    bool c_exact = false;
    for (const auto& x : rp.reconcile(tag, sumMass(pep.substr(0, pos)),
                                      sumMass(pep.substr(pos + 4)) + 0.015))
      if (x.peptide == pep && x.pos == pos && !x.reversed && x.cterm_match)
        c_exact = true;
    check(!c_exact, "the C flank is still judged at its own mass");
  }

  // --- Site localization: shifted b/y fragments pick the modified residue ---
  {
    // Oxidation on the M of the N-side region "SAMP" (tag "LEVG" at pos 4); the
    // spectrum is the singly charged b/y ladder of SAM[Oxidation]PLEVGATSDGK.
    const size_t pos = 4, site = 2;
    const double ox = 15.99491;
    const double water = EmpiricalFormula("H2O").getMonoWeight();
    const std::string tag = pep.substr(pos, 4);
    // nlabel: a fixed N-term label every b ion carries (0 = unlabelled);
    // mod: the mass on the M.
    auto ladder = [&](double nlabel, double mod) {
      MSSpectrum s;
      for (size_t i = 1; i < pep.size(); ++i)
      {
        const double b = sumMass(pep.substr(0, i)) + nlabel + (site < i ? mod : 0.0);
        const double y = sumMass(pep.substr(pep.size() - i)) + water +
                         (site >= pep.size() - i ? mod : 0.0);
        s.push_back(Peak1D(b + Constants::PROTON_MASS_U, 100.0f));
        s.push_back(Peak1D(y + Constants::PROTON_MASS_U, 100.0f));
      }
      s.sortByPosition();
      return s;
    };
    const MSSpectrum spec = ladder(0.0, ox);
    const double nflank = sumMass(pep.substr(0, pos)) + ox;
    const double cflank = sumMass(pep.substr(pos + 4));
    auto placed = [&](const Reconciliation& x) {
      return x.peptide == pep && x.pos == pos && !x.reversed && !x.nterm_match;
    };
    // Off by default: no tied list is built, whatever the call.
    bool not_recorded = false;
    for (const auto& x : r.reconcile(tag, nflank, cflank, &spec, 2))
      if (placed(x)) not_recorded = x.loc_pos == static_cast<int>(site) && x.loc_tied.empty();
    check(not_recorded, "without setRecordTied(true) loc_tied stays empty");
    r.setRecordTied(true);
    bool unique = false, unlocalized = false, tied = false;
    bool unique_detail = false, unloc_detail = false, tied_detail = false;
    for (const auto& x : r.reconcile(tag, nflank, cflank, &spec, 2))
      if (placed(x))
      {
        unique = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1 &&
                 x.loc_site == 9 + site + 1;  // "MSTVWYAAR" precedes the peptide
        // -recon_loc_detail: the one tied site is the call, and it leads its
        // best rival (the S or A) by the ions between them.
        unique_detail = x.loc_tied == std::vector<int>{static_cast<int>(site)} && x.loc_evidence > 0 &&
                        x.loc_evidence < x.loc_score;
      }
    for (const auto& x : r.reconcile(tag, nflank, cflank))
      if (placed(x)) { unlocalized = x.loc_pos < 0; unloc_detail = x.loc_tied.empty(); }
    const MSSpectrum empty;
    for (const auto& x : r.reconcile(tag, nflank, cflank, &empty, 2))
      if (placed(x))
      {
        tied = x.loc_pos == 0 && x.loc_score == 0 && x.loc_ties == 4;
        tied_detail = x.loc_tied == std::vector<int>{0, 1, 2, 3} && x.loc_evidence == 0;
      }
    check(unique, "an N-side +15.995 gap localizes uniquely to the M by its fragments");
    check(unlocalized, "without a spectrum nothing is localized");
    check(tied, "with no fragment evidence every region residue ties, the first reported");
    check(unique_detail, "a unique site is the only tied site and leads its rival by > 0 ions");
    check(unloc_detail, "without a spectrum no site is tied");
    check(tied_detail, "with no fragment evidence all four region sites are tied, evidence 0");

    // A fixed N-term label (TMT6plex) is in the N-side gap but not in the
    // prefixes: on the ladder it must ride on every b ion, or the label-only b
    // ions before the M match no state and S, A and M tie.
    // A gap that is the label alone lands on the first residue.
    const double tmt = 229.162932;
    r.setFixedTermMods(tmt, 0.0);
    const MSSpectrum labelled = ladder(tmt, ox), label_only = ladder(tmt, 0.0);
    bool label_unique = false, label_first = false;
    // loc_tied agrees with loc_pos and loc_ties whichever reading won.
    auto tiedOk = [](const Reconciliation& x) {
      return static_cast<int>(x.loc_tied.size()) == x.loc_ties && !x.loc_tied.empty() &&
             x.loc_tied.front() == x.loc_pos && std::is_sorted(x.loc_tied.begin(), x.loc_tied.end());
    };
    bool label_tied_ok = false, empty_label_tied_ok = false, strict_tied_ok = false;
    for (const auto& x : r.reconcile(tag, nflank + tmt, cflank, &labelled, 2))
      if (placed(x))
      {
        label_unique = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1;
        label_tied_ok = tiedOk(x) && x.loc_tied.front() == static_cast<int>(site);
        // The same placement under the survey's STRICT model (localize()).
        Reconciliation y = x;
        y.loc_pos = -1; y.loc_score = 0; y.loc_ties = 0; y.loc_tied.clear();
        r.localize(y, labelled, 2, nullptr, nullptr, LocModel::STRICT);
        strict_tied_ok = tiedOk(y) && y.loc_pos == static_cast<int>(site);
      }
    // No fragment evidence on a labelled run: both readings score 0 everywhere,
    // the labelled one is kept, and every region site is tied.
    for (const auto& x : r.reconcile(tag, nflank + tmt, cflank, &empty, 2))
      if (placed(x)) empty_label_tied_ok = tiedOk(x) && x.loc_ties == 4;
    check(label_tied_ok, "labelled reading: loc_tied is the one M site");
    check(strict_tied_ok, "STRICT localize(): loc_tied agrees with loc_pos and loc_ties");
    check(empty_label_tied_ok, "labelled run without evidence: all four sites tied in loc_tied");
    for (const auto& x : r.reconcile(tag, nflank - ox + tmt, cflank, &label_only, 2))
      if (placed(x)) label_first = x.loc_pos == 0 && x.loc_ties == 1;
    check(label_unique, "a fixed N-term label + oxidation gap localizes uniquely to the M");
    check(label_first, "a gap of the fixed N-term label alone localizes to the first residue");

    // An unlabelled peptide (incomplete labelling) has the oxidation alone in
    // its gap; read as label + rest, the M would tie with S and A.
    bool unlabelled_unique = false;
    for (const auto& x : r.reconcile(tag, nflank, cflank, &spec, 2))
      if (placed(x))
        unlabelled_unique = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1;
    check(unlabelled_unique, "an unlabelled peptide's gap on a labelled run localizes to the M");

    // "Alone" at 20 ppm of the peptide, not of the SAMP flank: 0.02 Da over the
    // label is precursor-scale error, not a 0.02 Da shift for the b ions to place.
    TagReconciler rp(20.0, /*ppm=*/true, /*both=*/true);
    rp.attach(&idx, /*missed=*/0, /*min_len=*/4);
    rp.setFixedTermMods(tmt, 0.0);
    bool label_err_first = false;
    for (const auto& x : rp.reconcile(tag, nflank - ox + tmt + 0.02, cflank, &label_only, 2))
      if (placed(x)) label_err_first = x.loc_pos == 0 && x.loc_ties == 1;
    check(label_err_first, "a label-only gap off by precursor-scale error stays on the first residue");
  }

  // --- A variable mod inside the tag rides on the localization ladder ---
  {
    // GM[Ox]AM[Ox]AAK: tag "MAAK" at 3 with its M oxidized, gap = Oxidation
    // on M1 in the N-side region "GMA". y ions only. Without the tag's mod on
    // the ladder, the y ions between M1 and the tag matched "shifted" by
    // coincidence (gap mass == tag mod mass) and the call moved to A2.
    const std::string gp = "GMAMAAK";
    std::vector<FASTAFile::FASTAEntry> e2;
    e2.emplace_back("PROT2", "test protein", "MSTVWYAAR" + gp + "GTANLEFDSK");
    ProteomeIndex idx2;
    idx2.build(e2, {}, 0);
    TagReconciler r2(0.02, /*ppm=*/false, /*both=*/false);
    r2.attach(&idx2, 0, 4);
    const double ox = 15.99491;
    const double water = EmpiricalFormula("H2O").getMonoWeight();
    MSSpectrum s;
    for (size_t i = 1; i < gp.size(); ++i)
    {
      double y = sumMass(gp.substr(gp.size() - i)) + water;
      const size_t from = gp.size() - i;
      if (from <= 1) y += ox;  // M1, the gap
      if (from <= 3) y += ox;  // M3, the tag's own mod
      s.push_back(Peak1D(y + Constants::PROTON_MASS_U, 100.0f));
    }
    s.sortByPosition();
    const std::vector<double> shift = {ox, 0.0, 0.0, 0.0};
    bool right = false;
    for (const auto& x : r2.reconcile("MAAK", sumMass("GMA") + ox, 0.0, &s, 2, &shift))
      if (x.peptide == gp && x.pos == 3 && !x.nterm_match && x.cterm_match)
        right = x.loc_pos == 1 && x.loc_ties == 1;
    check(right, "a gap equal to the tag's own mod localizes to M1 with the mod on the ladder");
  }

  // --- c/z-dot localization (1.12 #15 phase B) ---
  {
    // SAMPLEVGATS[Phospho]DGK as an ETD spectrum: c and z-dot ions at 1+ and
    // 2+ from OpenMS's TheoreticalSpectrumGenerator. Tag LEVG at 4, the gap
    // (+79.966) on the C side ATSDGK, true site S at 10, a competing T at 9.
    r.setFixedTermMods(0.0, 0.0);  // the label section above set TMT
    const size_t pos = 4, site = 10;
    const double ph = 79.96633;
    const IonSeries::IonPair cz = IonSeries::ionPair(IonSeries::Series::CZ);
    const CzSynth::Spec etd = CzSynth::make("SAMPLEVGATS(Phospho)DGK", 3, CzSynth::Ions::CZ, 2);
    const std::string tag = pep.substr(pos, 4), rev(tag.rbegin(), tag.rend());
    const double nside = sumMass(pep.substr(0, pos)), cside = sumMass(pep.substr(pos + 4)) + ph;
    auto gapC = [&](const Reconciliation& x, bool reversed) {
      return x.peptide == pep && x.pos == pos && x.reversed == reversed && x.nterm_match && !x.cterm_match;
    };
    bool fwd_unique = false, rev_unique = false, by_unique = false, fwd_found = false;
    for (const auto& x : r.reconcile(tag, nside, cside, &etd.spec, 3, nullptr, &cz))
      if (gapC(x, false))
      {
        fwd_found = true;
        fwd_unique = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1 && x.loc_score > 0;
      }
    // The reversed (c-derived) read: flanks in the c/z convention.
    const double off = cz.reversedOffset();
    for (const auto& x : r.reconcile(rev, cside + off, nside - off, &etd.spec, 3, nullptr, &cz))
      if (gapC(x, true)) rev_unique = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1;
    // The same spectrum localized on b/y ladders explains nothing: no unique site.
    for (const auto& x : r.reconcile(tag, nside, cside, &etd.spec, 3))
      if (gapC(x, false)) by_unique = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1;
    check(fwd_found, "c/z: the phospho gap places on the C side");
    check(fwd_unique, "c/z: a phosphopeptide c/z-dot ladder localizes the gap uniquely to S under cz");
    check(rev_unique, "c/z: the reversed (c-derived) read localizes it uniquely too");
    check(!by_unique, "c/z: on b/y ladders the ETD spectrum does not localize it");
    // A b/y spectrum under the b/y default is unchanged by the new argument.
    const CzSynth::Spec cid = CzSynth::make("SAMPLEVGATS(Phospho)DGK", 3, CzSynth::Ions::BY, 2);
    bool by_ok = false, by_explicit = false;
    for (const auto& x : r.reconcile(tag, nside, cside, &cid.spec, 3))
      if (gapC(x, false)) by_ok = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1;
    const IonSeries::IonPair byp = IonSeries::ionPair(IonSeries::Series::BY);
    for (const auto& x : r.reconcile(tag, nside, cside, &cid.spec, 3, nullptr, &byp))
      if (gapC(x, false)) by_explicit = x.loc_pos == static_cast<int>(site) && x.loc_ties == 1;
    check(by_ok && by_explicit, "c/z: a b/y ladder still localizes under b/y, with and without the pair");
  }

  // --- protein_index: the placement's protein ordinal (1.12 P2) ---
  {
    std::vector<FASTAFile::FASTAEntry> e3;
    e3.emplace_back("A", "", "MSTVWYAAR");
    e3.emplace_back("B", "", "GGGR" + pep);
    e3.emplace_back("B", "", "WWWR" + pep);  // a duplicate accession
    ProteomeIndex idx3;
    idx3.build(e3, {}, 0);
    TagReconciler r3(0.02, false, false);
    r3.attach(&idx3, 0, 4);
    const size_t pos = 4;
    const auto res = r3.reconcile(pep.substr(pos, 4), sumMass(pep.substr(0, pos)), sumMass(pep.substr(pos + 4)));
    std::vector<uint32_t> ords;
    bool consistent = true;
    for (const auto& x : res)
    {
      ords.push_back(x.protein_index);
      consistent = consistent && x.protein == idx3.accession(x.protein_index);
    }
    std::sort(ords.begin(), ords.end());
    check(ords == std::vector<uint32_t>({1, 2}), "protein_index tells duplicate accessions apart");
    check(consistent, "protein_index names the placement's protein");
  }

  // --- 1.16: in ppm the gap is interpreted at its flank's tolerance ---
  {
    // 1.15 took ppm of the gap itself: 20 ppm of 15.995 Da is 0.3 mDa, so
    // an Oxidation (M) gap 2 mDa off -- 1.4 ppm of this peptide -- was "?".
    // Its own peptide: SAMP holds A and S, and sub:A->S is Oxidation's
    // mass to the last digit (mods win only an exact tie).
    const std::string pep = "GMWPLEVGATSDGK";
    std::vector<FASTAFile::FASTAEntry> e4;
    e4.emplace_back("PROT1", "test protein", "MSTVWYAAR" + pep + "GTANLEFDSK");
    ProteomeIndex idx4;
    idx4.build(e4, {}, 0);
    TagReconciler r4(20.0, /*ppm=*/true, /*both=*/false);
    r4.attach(&idx4, 0, 4);
    r4.setModCandidates({{"Oxidation", 15.994915, "M"}});
    const size_t pos = 4;
    const std::string tag = pep.substr(pos, 4);
    bool named = false, mismatch = false;
    for (const auto& x : r4.reconcile(tag, sumMass(pep.substr(0, pos)) + 15.994915 + 0.002, sumMass(pep.substr(pos + 4))))
      if (x.peptide == pep && x.pos == pos && !x.nterm_match) named = x.delta_interp == "mod:Oxidation@M";
    // ... and a gap outside every flank tolerance still is no Oxidation.
    for (const auto& x : r4.reconcile(tag, sumMass(pep.substr(0, pos)) + 15.994915 + 0.2, sumMass(pep.substr(pos + 4))))
      if (x.peptide == pep && x.pos == pos && !x.nterm_match) mismatch = x.delta_interp != "mod:Oxidation@M";
    check(named, "ppm: a +15.997 N-side gap on GMWP is mod:Oxidation@M (flank-scale tolerance)");
    check(mismatch, "ppm: a +16.195 gap is not Oxidation");
  }

  // --- 1.16: substitutions at their own, tighter tolerance ---
  {
    // GMWP holds P; sub:P->V is +2.01565. A gap 6 mDa off (13 ppm of the
    // ~450 Da N flank) is a substitution at the 20 ppm fragment tolerance
    // (1.15, setSubstitutionTolerance(0)) and "?" at 5 ppm; a gap 0.5 mDa
    // off stays sub:P->V. Modifications keep the fragment tolerance.
    const std::string pep = "GMWPLEVGATSDGK";
    std::vector<FASTAFile::FASTAEntry> e5;
    e5.emplace_back("PROT1", "test protein", "MSTVWYAAR" + pep + "GTANLEFDSK");
    ProteomeIndex idx5;
    idx5.build(e5, {}, 0);
    const double pv = resMass('V') - resMass('P');
    const size_t pos = 4;
    const std::string tag = pep.substr(pos, 4);
    auto interp = [&](const TagReconciler& rr, double gap) {
      std::string out = "none";
      for (const auto& x : rr.reconcile(tag, sumMass(pep.substr(0, pos)) + gap, sumMass(pep.substr(pos + 4))))
        if (x.peptide == pep && x.pos == pos && !x.nterm_match) out = x.delta_interp;
      return out;
    };
    TagReconciler loose(20.0, /*ppm=*/true, /*both=*/false);
    loose.attach(&idx5, 0, 4);
    loose.setModCandidates({{"Oxidation", 15.994915, "M"}});
    loose.setSubstitutionTolerance(0.0, true);
    TagReconciler tight(20.0, /*ppm=*/true, /*both=*/false);
    tight.attach(&idx5, 0, 4);
    tight.setModCandidates({{"Oxidation", 15.994915, "M"}});
    tight.setSubstitutionTolerance(5.0, true);
    check(interp(loose, pv - 0.006) == "sub:P->V", "sub tolerance 0: a 6 mDa-off gap is sub:P->V (1.15)");
    check(interp(tight, pv - 0.006) == "?", "sub tolerance 5 ppm: a 6 mDa-off gap is '?'");
    check(interp(tight, pv + 0.0005) == "sub:P->V", "sub tolerance 5 ppm: a 0.5 mDa-off gap is sub:P->V");
    check(interp(tight, 15.994915 + 0.006) == "mod:Oxidation@M", "a modification keeps the fragment tolerance");
    TagReconciler da(0.02, /*ppm=*/false, /*both=*/false);
    da.attach(&idx5, 0, 4);
    da.setSubstitutionTolerance(0.003, false);
    check(interp(da, pv - 0.006) == "?" && interp(da, pv - 0.002) == "sub:P->V", "a Da substitution tolerance");
  }

  // --- Neutral-loss localization (F5 follow-up, -recon_loc_neutral_loss) ---
  {
    // Phospho on the T of the C-side region "ATSDGK" of SAMPLEVGATSDGK (tag
    // "LEVG" at pos 4, region 8-13: A8 T9 S10 D11 G12 K13). The spectrum
    // holds only the H3PO4-loss form of every b/y ion that carries the site,
    // as a pS/pT spectrum can: no intact shifted ion, no unshifted one.
    const double phos = 79.966331, h3po4 = 97.976896;
    const double water = EmpiricalFormula("H2O").getMonoWeight();
    const size_t pos = 4, site = 9, L = pep.size();
    const std::string tag = pep.substr(pos, 4);
    // The loss form of every b (with_b) / y (with_y) ion that carries a gap on @p at.
    auto lossOnly = [&](size_t at, bool with_b, bool with_y) {
      MSSpectrum sp;
      for (size_t i = 1; i < L; ++i)
      {
        if (with_b && at < i)
          sp.push_back(Peak1D(sumMass(pep.substr(0, i)) + phos - h3po4 + Constants::PROTON_MASS_U, 100.0f));
        if (with_y && at >= L - i)
          sp.push_back(Peak1D(sumMass(pep.substr(L - i)) + water + phos - h3po4 + Constants::PROTON_MASS_U, 100.0f));
      }
      sp.sortByPosition();
      return sp;
    };
    const MSSpectrum s = lossOnly(site, true, true);
    const double nflank = sumMass(pep.substr(0, pos));
    const double cflank = sumMass(pep.substr(pos + 4)) + phos;
    auto call = [&](const TagReconciler& rr, const MSSpectrum& sp, double cf) {
      Reconciliation out;
      for (const auto& x : rr.reconcile(tag, nflank, cf, &sp, 2))
        if (x.peptide == pep && x.pos == pos && !x.reversed && !x.cterm_match) out = x;
      return out;
    };
    TagReconciler off(0.02, /*ppm=*/false, /*both=*/true);
    off.attach(&idx, 0, 4);
    off.setRecordTied(true);
    TagReconciler on(0.02, /*ppm=*/false, /*both=*/true);
    on.attach(&idx, 0, 4);
    on.setRecordTied(true);
    on.setNeutralLoss(phos, h3po4, "ST");
    TagReconciler any(0.02, /*ppm=*/false, /*both=*/true);
    any.attach(&idx, 0, 4);
    any.setNeutralLoss(phos, h3po4, "");
    const Reconciliation a = call(off, s, cflank), b = call(on, s, cflank), c = call(any, s, cflank);
    check(a.loc_pos == 8 && a.loc_ties == 6 && a.loc_score == 0,
          "without neutral-loss scoring a loss-only spectrum ties all six region sites");
    check(b.loc_pos == static_cast<int>(site) && b.loc_ties == 1 && b.loc_evidence > 0 &&
              b.loc_tied == std::vector<int>{static_cast<int>(site)} && b.loc_site == 9 + site + 1,
          "with neutral-loss scoring (S/T) the loss ions call the T uniquely");
    check(c.loc_pos == static_cast<int>(site) && c.loc_ties == 1,
          "with neutral-loss scoring on any residue the T is still the unique call");
    // Only S and T sites score the loss. Loss ions of a gap on the A8: with
    // any residue the A is called (13 ions), with S/T it scores nothing and
    // the T, carrying 12 of those ions, is called.
    const MSSpectrum on_a = lossOnly(8, true, true);
    const Reconciliation a_any = call(any, on_a, cflank), a_st = call(on, on_a, cflank);
    check(a_any.loc_pos == 8 && a_any.loc_ties == 1, "loss scoring on any residue calls the A8 of an A8 loss spectrum");
    check(a_st.loc_pos == static_cast<int>(site) && a_st.loc_ties == 1,
          "loss scoring on S/T gives the A8 nothing: the T9 is called");
    // Both ladders count: the b losses alone call T9 (4 ions vs S10's 3), the
    // y losses alone of a gap on S10 call S10 (10 ions vs T9's 9).
    const Reconciliation only_b = call(on, lossOnly(site, true, false), cflank);
    const Reconciliation only_y = call(on, lossOnly(10, false, true), cflank);
    check(only_b.loc_pos == static_cast<int>(site) && only_b.loc_ties == 1 && only_b.loc_score == 4,
          "b-ion losses alone call the T");
    check(only_y.loc_pos == 10 && only_y.loc_ties == 1 && only_y.loc_score == 10, "y-ion losses alone call the S");
    // A gap 0.03 Da off the modification (beyond the 0.02 Da tolerance) is not one.
    const Reconciliation off_mass = call(on, s, cflank + 0.03);
    check(off_mass.loc_score == 0 && off_mass.loc_ties == 6, "a gap 0.03 Da off phosphorylation scores no loss ions");
    // A gap that is not the modification is scored as before.
    const Reconciliation ox_off = call(off, s, cflank - phos + 15.994915);
    const Reconciliation ox_on = call(on, s, cflank - phos + 15.994915);
    check(ox_off.loc_pos == ox_on.loc_pos && ox_off.loc_score == ox_on.loc_score &&
              ox_off.loc_ties == ox_on.loc_ties && ox_off.loc_tied == ox_on.loc_tied,
          "a +15.995 gap localizes the same with and without neutral-loss scoring");
    // Doubly charged loss ions (a 3+ precursor): H3PO4 comes off the neutral
    // mass before the charge divides it.
    {
      MSSpectrum s2;
      for (const auto& pk : s) s2.push_back(Peak1D((pk.getMZ() + Constants::PROTON_MASS_U) / 2.0, 100.0f));
      s2.sortByPosition();
      Reconciliation z2;
      for (const auto& x : on.reconcile(tag, nflank, cflank, &s2, 3))
        if (x.peptide == pep && x.pos == pos && !x.reversed && !x.cterm_match) z2 = x;
      // (COUNT may add a coincidental 1+ match of a 2+ peak: at least as many.)
      check(z2.loc_pos == static_cast<int>(site) && z2.loc_ties == 1 && z2.loc_score >= b.loc_score,
            "doubly charged loss ions call the T as the singly charged ones do");
    }
    // ppm: the gate takes the tolerance of the gap's flank. A forward tag's
    // C-side flank (ATSDGK + gap, ~630 Da) is a fragment's: 10 ppm = 6.3 mDa
    // there, so sulfation (+79.956815, 9.5 mDa off) is no phosphorylation;
    // the peptide-scale 10 ppm (13.5 mDa) would have let it in.
    {
      const double sulfo = 79.956815;
      TagReconciler ppm(10.0, /*ppm=*/true, /*both=*/true);
      ppm.attach(&idx, 0, 4);
      ppm.setNeutralLoss(phos, h3po4, "ST");
      auto lossAt = [&](double shift) {
        MSSpectrum sp;
        for (size_t i = 1; i < L; ++i)
        {
          if (site < i) sp.push_back(Peak1D(sumMass(pep.substr(0, i)) + shift - h3po4 + Constants::PROTON_MASS_U, 100.0f));
          if (site >= L - i)
            sp.push_back(Peak1D(sumMass(pep.substr(L - i)) + water + shift - h3po4 + Constants::PROTON_MASS_U, 100.0f));
        }
        sp.sortByPosition();
        return sp;
      };
      const Reconciliation ph = call(ppm, lossAt(phos), cflank);
      const Reconciliation su = call(ppm, lossAt(sulfo), cflank - phos + sulfo);
      check(ph.loc_pos == static_cast<int>(site) && ph.loc_ties == 1, "10 ppm: a phosphorylation gap scores its loss ions");
      check(su.loc_score == 0 && su.loc_ties == 6, "10 ppm: a sulfation gap on a fragment-derived flank scores none");
    }
    // A fixed N-terminal label rides on the gap: TMT + phosphate on the S0
    // of the N-side region SAMP. The labelled reading's site-borne part is
    // the phosphate, so its b-ion losses (label on, phosphate off) call S0.
    {
      const double tmt = 229.162932;
      TagReconciler lab(0.02, /*ppm=*/false, /*both=*/true);
      lab.attach(&idx, 0, 4);
      lab.setFixedTermMods(tmt, 0.0);
      lab.setNeutralLoss(phos, h3po4, "ST");
      TagReconciler lab_off(0.02, /*ppm=*/false, /*both=*/true);
      lab_off.attach(&idx, 0, 4);
      lab_off.setFixedTermMods(tmt, 0.0);
      MSSpectrum sp;
      for (size_t i = 1; i < L; ++i)
        sp.push_back(Peak1D(sumMass(pep.substr(0, i)) + tmt + phos - h3po4 + Constants::PROTON_MASS_U, 100.0f));
      sp.sortByPosition();
      auto nside = [&](const TagReconciler& rr) {
        Reconciliation out;
        for (const auto& x : rr.reconcile(tag, nflank + tmt + phos, sumMass(pep.substr(pos + 4)), &sp, 2))
          if (x.peptide == pep && x.pos == pos && !x.reversed && !x.nterm_match) out = x;
        return out;
      };
      const Reconciliation lon = nside(lab), loff = nside(lab_off);
      check(loff.loc_ties == 4 && loff.loc_score == 0, "labelled phospho gap without loss scoring: all four sites tie");
      check(lon.loc_pos == 0 && lon.loc_ties == 1 && lon.loc_score == static_cast<int>(L) - 1,
            "labelled phospho gap: the loss ions of the label + phosphate b ions call the S0");
    }
    // localize() (the -delta_out survey) never counts the loss.
    Reconciliation y = b;
    y.loc_pos = -1; y.loc_score = 0; y.loc_ties = 0; y.loc_tied.clear();
    on.localize(y, s, 2, nullptr, nullptr, LocModel::COUNT);
    check(y.loc_pos == 8 && y.loc_ties == 6 && y.loc_score == 0, "localize() ignores neutral-loss scoring");
  }

  if (failures == 0) std::cout << "tagrecon_test: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
