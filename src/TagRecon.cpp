// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "TagRecon.h"

#include "FastaFilter.h"  // MAX_FILTER_LEN

#include <OpenMS/CHEMISTRY/EmpiricalFormula.h>
#include <OpenMS/CHEMISTRY/Residue.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>
#include <OpenMS/CONCEPT/Constants.h>

#include <algorithm>
#include <cctype>
#include <cmath>

using namespace OpenMS;

namespace FASTag
{
  void TagReconciler::attach(const ProteomeIndex* idx, int missed_cleavages, int min_len)
  {
    mc_ = missed_cleavages;
    min_len_ = std::max(1, min_len);
    idx_ = idx;
    // Unmodified masses: they feed only interpretDelta_'s substitution
    // arithmetic, and a fixed mod shifts the database flank and the substituted
    // residue identically, so sub:X->Y deltas stay on the unmodified scale
    // (mods on the substituted residue itself are the mod candidates' job).
    // Database flanks come from the index's fixed-mod-adjusted prefixes.
    for (const Residue* r : ResidueDB::getInstance()->getResidues("Natural19WithoutI"))
      residue_masses_[static_cast<unsigned char>(r->getOneLetterCode()[0])] =
          r->getMonoWeight(Residue::Internal);
  }

  void TagReconciler::wantedFlanks_(bool reversed, double nterm_mass, double cterm_mass,
                                   const IonSeries::IonPair* series, double& want_n, double& want_c)
  {
    static const double WATER = EmpiricalFormula("H2O").getMonoWeight();
    if (!series || series->kind == IonSeries::Series::BY)
    {
      want_n = reversed ? cterm_mass + WATER : nterm_mass;
      want_c = reversed ? std::max(0.0, nterm_mass - WATER) : cterm_mass;
    }
    else
    {
      // Another series (#15 phase B): the same swap with the series' own
      // reversed offset (c/z-dot: offC - offN = -15.0347; the tagger's
      // clamp at 0 mirrored as for b/y).
      const double off = series->reversedOffset();
      want_n = reversed ? std::max(0.0, cterm_mass + off) : nterm_mass;
      want_c = reversed ? std::max(0.0, nterm_mass - off) : cterm_mass;
    }
  }

  void TagReconciler::tryPlace_(const ProteomeIndex::TagOcc& occ, const ProteomeIndex::Window& w,
                               double nterm_mass, double cterm_mass,
                               const MSSpectrum* spec, int frag_charges,
                               const std::vector<double>* tag_shift,
                               const IonSeries::IonPair* series,
                               std::vector<Reconciliation>& out) const
  {
    const double db_n = idx_->massBetween(w.start, occ.pos);
    const double db_c = idx_->massBetween(occ.pos + occ.len, w.end);

    // Under the y-ion assumption the tag's nterm_mass is the N-side flank and
    // cterm_mass the C-side. A reversed (b-derived) placement reads the peptide
    // C->N, so the two spectrum flanks swap relative to the peptide -- and
    // carry a one-water offset: the tagger subtracts H2O from the low peak (a
    // y ion has it, a b ion does not) and the precursor's H2O stays on the
    // high side. So cterm_mass = N-side residues - H2O and nterm_mass =
    // C-side residues + H2O. (The C-side clamp mirrors the tagger's at 0.)
    static const double WATER = EmpiricalFormula("H2O").getMonoWeight();
    double want_n, want_c;
    wantedFlanks_(occ.reversed, nterm_mass, cterm_mass, series, want_n, want_c);

    // The spectrum flank that is the precursor less the top fragment (want_n
    // forward, want_c reversed) carries an error on the PEPTIDE's mass scale,
    // not the flank's: the precursor's error plus that of a fragment of
    // nearly the peptide's mass. Judge it at the peptide mass; the other
    // flank comes from a low fragment alone and is judged at its own mass.
    // (In Da mode both tolerances are the same constant.)
    const double pep_tol = tolAt_(idx_->massBetween(w.start, w.end) + WATER);
    const bool n_from_prec = !occ.reversed;
    const double n_tol = n_from_prec ? pep_tol : tolAt_(std::max(db_n, want_n));
    const double c_tol = n_from_prec ? tolAt_(std::max(db_c, want_c)) : pep_tol;
    const bool n_ok = std::fabs(db_n - want_n) <= n_tol;
    const bool c_ok = std::fabs(db_c - want_c) <= c_tol;

    // Only ONE flank may carry a mass gap: a peptide with mismatches on both
    // sides of the tag is under-constrained and, in TagRecon's own words, hurts
    // both speed and accuracy. Reject those.
    if (!n_ok && !c_ok) return;

    const size_t pos = occ.pos - w.start;  // peptide-local tag start
    const size_t L = w.end - w.start;
    const size_t klen = occ.len;

    Reconciliation r;
    r.protein_index = idx_->proteinIndexAt(occ.pos);
    r.protein = idx_->accession(r.protein_index);
    r.peptide = idx_->originalText(w.start, w.end);  // original DB spelling
    r.start = idx_->proteinOffset(w.start);
    r.pos = pos;
    r.tag_len = klen;
    r.reversed = occ.reversed;
    r.nterm_match = n_ok;
    r.cterm_match = c_ok;
    r.win_start = w.start;
    r.win_end = w.end;
    r.pep_mass = idx_->massBetween(w.start, w.end) + WATER;
    {
      const uint32_t plen = idx_->proteinLength(r.protein_index);
      const ProteomeIndex::Pos pstart = w.start - r.start;  // the protein's first residue
      r.protein_nterm = r.start == 0 || (r.start == 1 && idx_->originalText(pstart, pstart + 1) == "M");
      r.protein_cterm = r.start + L == plen;
    }
    if (n_ok && c_ok) { r.delta_mass = 0.0; r.region_lo = 0; r.region_hi = -1; }
    else if (!n_ok)   // gap is on the N-side residues [0, pos)
    {
      r.delta_mass = want_n - db_n;
      r.region_lo = 0;
      r.region_hi = static_cast<int>(pos) - 1;
    }
    else              // gap is on the C-side residues [pos+klen, L)
    {
      r.delta_mass = want_c - db_c;
      r.region_lo = static_cast<int>(pos + klen);
      r.region_hi = static_cast<int>(L) - 1;
    }
    // Gap interpretation: explain the localized gap as a mod or a
    // substitution. The region is read folded (masses are I/L-blind).
    if (r.region_hi >= r.region_lo && std::fabs(r.delta_mass) > 1e-6)
    {
      const std::string region =
          idx_->foldedText(w.start + static_cast<uint32_t>(r.region_lo),
                           w.start + static_cast<uint32_t>(r.region_hi) + 1);
      // Judged in ppm of the flank the gap was measured on (the database
      // and spectrum flank of the mismatched side, 200 Da at least), not of
      // the gap: 1.15 took ppm of the gap itself, 0.3 mDa for +15.995 at
      // 20 ppm, so a variable Oxidation (M) gap came out "?". Not the
      // peptide-scale tolerance the precursor-derived flank's match uses:
      // that one bounds a placement, and at 40 mDa it let substitutions
      // explain isotope and oxidation gaps they are far from.
      const double gap_flank = std::max(n_ok ? std::max(db_c, want_c) : std::max(db_n, want_n), 200.0);
      const double tol = tolAt_(gap_flank);
      const double sub_tol =
          sub_tol_ > 0 ? std::min(tol, sub_ppm_ ? gap_flank * sub_tol_ * 1e-6 : sub_tol_) : tol;
      r.delta_interp = interpretDelta_(r.delta_mass, region, tol, sub_tol);
      // -recon_loc_neutral_loss: the gap is judged a phosphorylation at the
      // tolerance of the flank it is on (as the flank match itself: the
      // peptide's scale for the precursor-derived flank, the fragment's own
      // for the other). 0 = off.
      const double nl_tol = nl_loss_ != 0.0 ? (n_ok ? c_tol : n_tol) : 0.0;
      if (spec) localize_(r, w, *spec, frag_charges, occ, tag_shift, series, LocModel::COUNT, nl_tol);
    }
    out.push_back(std::move(r));
  }

  void TagReconciler::localize_(Reconciliation& r, const ProteomeIndex::Window& w,
                                const MSSpectrum& spec, int frag_charges,
                                const ProteomeIndex::TagOcc& occ,
                                const std::vector<double>* tag_shift,
                                const IonSeries::IonPair* series, LocModel model,
                                double nl_tol) const
  {
    // Shifted-fragment scoring. With the gap on residue j of an L-residue
    // peptide, b_i (residues [0,i)) carries it iff j < i and y_i (residues
    // [L-i,L)) iff j >= L-i. Each ion is looked up once plain and once
    // shifted; a site scores the ions matched in the state it puts them in.
    // Only ions ending inside the region differ between sites (the
    // site-determining ions); every other ion adds the same to all of them.
    //
    // The ladder is the index's prefix masses -- the masses the flank check
    // used, fixed mods included -- not AASequence + TheoreticalSpectrumGenerator:
    // an arbitrary-delta modification is registered in the process-global
    // ModificationsDB once per distinct value, i.e. once per reconciled delta.
    //
    // A fixed terminal mod (TMT/iTRAQ N-term label) is in the spectrum's flank
    // but not in the prefixes, so a labelled peptide's gap on that side
    // includes it: it rides on every ion from that terminus and only the rest
    // of the gap is the site's. An unlabelled peptide's gap (incomplete
    // labelling) does not, so both readings are scored and the one explaining
    // more ions is kept, the labelled one on a tie. A flank that matched on
    // the label's side showed no label, so no ion carries it. A gap that is
    // the label alone is scored whole, which places it on the terminal residue
    // it sits on. "Alone" is judged at the peptide's mass, not the flank's: an
    // N-side flank is the precursor less a y ion and carries an error on that
    // scale, and a rest that small is no shift any ion could show.
    //
    // Variable mods INSIDE the tag (@p tag_shift, per tag residue N->C) are
    // put on the ladder: an ion spanning such a residue carries its shift in
    // both states. Left off, a gap whose mass equals the tag's mod made the
    // ions between the true site and the tag match "shifted" by coincidence
    // and pulled the call toward the tag -- a wrong unique site on y-dominated
    // spectra, not just lost evidence.
    // Residue-specific and protein-terminal fixed mods are not on it either: a
    // gap carrying one ties its site with every residue nearer that terminus.
    static const double WATER = EmpiricalFormula("H2O").getMonoWeight();
    const bool by = !series || series->kind == IonSeries::Series::BY;
    const int L = static_cast<int>(w.end - w.start);
    // shift_pre[i] = summed tag-mod shift on peptide residues [0, i).
    std::vector<double> shift_pre(static_cast<size_t>(L) + 1, 0.0);
    if (tag_shift && tag_shift->size() == occ.len)
    {
      std::vector<double> at(static_cast<size_t>(L), 0.0);
      const size_t pos = occ.pos - w.start;
      for (size_t t = 0; t < occ.len; ++t)
      {
        const size_t pi = pos + (occ.reversed ? occ.len - 1 - t : t);
        if (pi < at.size()) at[pi] += (*tag_shift)[t];
      }
      for (int i = 0; i < L; ++i) shift_pre[i + 1] = shift_pre[i] + at[i];
    }
    const double label = r.nterm_match ? fixed_c_ : fixed_n_;
    const bool alone = std::fabs(r.delta_mass - label) <=
                       tolAt_(idx_->massBetween(w.start, w.end) + label);
    auto hits = [&](double neutral) {
      int n = 0;
      for (int z = 1; z <= frag_charges; ++z)
      {
        const double mz = (neutral + z * Constants::PROTON_MASS_U) / z;
        if (spec.findNearest(mz, tolAt_(mz)) >= 0) ++n;
      }
      return n;
    };
    // [i] = charges matched for the ion of length i, plain (0) / shifted (1),
    // and (bn, yn) shifted less the neutral loss (setNeutralLoss).
    std::vector<int> b0(L, 0), b1(L, 0), y0(L, 0), y1(L, 0), bn, yn;
    // F5 follow-up (-recon_loc_neutral_loss): the sites whose residue loses
    // nl_loss_ (lose[j]), when the site-borne gap is the modification.
    std::vector<char> lose;
    // The region sites sharing a reading's best score (r.loc_tied).
    std::vector<int> tied;
    // Score every region site with @p lab on every ion from the gap's
    // terminus and the rest of the gap on the site; keep the best site if it
    // beats the reading scored before.
    auto place = [&](double lab) {
      const double tn = r.nterm_match ? 0.0 : lab, tc = r.nterm_match ? lab : 0.0;
      const double d = r.delta_mass - lab;
      // The gap less the label is the modification, within @p nl_tol (the
      // tolerance of the gap's flank, tryPlace_): its shifted ions also count
      // after the loss on the sites whose residue loses it. By mass alone, so
      // a gap as close as sulfation (+79.957) passes at a tolerance above
      // 9.5 mDa. b/y only (the HCD/CID loss; a c/z-dot tag of an ETD
      // spectrum is scored as before).
      const bool nl = nl_tol > 0.0 && by && nl_loss_ != 0.0 && (r.region_hi >= r.region_lo) &&
                      std::fabs(d - nl_delta_) <= nl_tol;
      if (nl)
      {
        bn.assign(static_cast<size_t>(L), 0); yn.assign(static_cast<size_t>(L), 0);
        lose.assign(static_cast<size_t>(L), 0);
        for (int j = r.region_lo; j <= r.region_hi && j < L; ++j)
        {
          const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(r.peptide[static_cast<size_t>(j)])));
          lose[static_cast<size_t>(j)] = nl_res_.empty() || nl_res_.find(c) != std::string::npos;
        }
      }
      for (int i = 1; i < L; ++i)
      {
        // b/y: 1.11's expressions. Another series (#15 phase B, c/z-dot):
        // its N-ion is prefix + offN, its C-ion suffix + offC.
        const double b = by ? idx_->massBetween(w.start, w.start + i) + shift_pre[i]
                            : idx_->massBetween(w.start, w.start + i) + shift_pre[i] + series->offN;
        const double y = idx_->massBetween(w.end - i, w.end) + (by ? WATER : series->offC)
                         + (shift_pre[L] - shift_pre[L - i]);
        b0[i] = hits(b + tn); b1[i] = hits(b + tn + d);
        y0[i] = hits(y + tc); y1[i] = hits(y + tc + d);
        if (nl) { bn[i] = hits(b + tn + d - nl_loss_); yn[i] = hits(y + tc + d - nl_loss_); }
      }
      int best = -1, pos = -1, ties = 0, second = -1;
      tied.clear();
      for (int j = r.region_lo; j <= r.region_hi; ++j)
      {
        int score = 0;
        for (int i = 1; i < L; ++i)
          score += (j < i ? b1[i] : b0[i]) + (j >= L - i ? y1[i] : y0[i]);
        if (nl && lose[static_cast<size_t>(j)])
          for (int i = 1; i < L; ++i)
            score += (j < i ? bn[i] : 0) + (j >= L - i ? yn[i] : 0);
        if (score > best) { second = best; best = score; pos = j; ties = 1; if (record_tied_) tied.assign(1, j); }
        else { if (score == best) { ++ties; if (record_tied_) tied.push_back(j); } second = std::max(second, score); }
      }
      if (r.loc_pos < 0 || best > r.loc_score)
      {
        r.loc_pos = pos; r.loc_score = best; r.loc_ties = ties; r.loc_tied.swap(tied);
        // Site-determining evidence: the best less the best rival (shared
        // ions cancel); a single-site region has no rival and no evidence.
        r.loc_alternatives = r.region_hi - r.region_lo;
        r.loc_evidence = r.loc_alternatives > 0 ? best - second : 0;
      }
    };
    // 1.16b (UNIQUE, STRICT): the same ions and states, but a site scores
    // its DISTINCT matched peaks (a peak supports one ion of a site's
    // hypothesis at most), and under STRICT a shifted ion's peak that is an
    // H2O / NH3 loss satellite of an observed unshifted ion at the same
    // charge is not counted: an HCD loss peak sits exactly where a -18.011
    // or -17.027 shift puts the ion, on every candidate site.
    const int Z = frag_charges;
    static const double NH3 = EmpiricalFormula("NH3").getMonoWeight();
    // [i * Z + z - 1] = the matched peak's index, -1 none.
    std::vector<int> pb0, pb1, py0, py1;
    auto peak = [&](double neutral, int z) {
      const double mz = (neutral + z * Constants::PROTON_MASS_U) / z;
      return static_cast<int>(spec.findNearest(mz, tolAt_(mz)));
    };
    auto placeUnique = [&](double lab) {
      const double tn = r.nterm_match ? 0.0 : lab, tc = r.nterm_match ? lab : 0.0;
      const double d = r.delta_mass - lab;
      const size_t n = static_cast<size_t>(L) * static_cast<size_t>(Z);
      pb0.assign(n, -1); pb1.assign(n, -1); py0.assign(n, -1); py1.assign(n, -1);
      std::vector<double> bt(static_cast<size_t>(L), 0.0), yt(static_cast<size_t>(L), 0.0);
      for (int i = 1; i < L; ++i)
      {
        bt[i] = (by ? idx_->massBetween(w.start, w.start + i) + shift_pre[i]
                    : idx_->massBetween(w.start, w.start + i) + shift_pre[i] + series->offN) + tn;
        yt[i] = idx_->massBetween(w.end - i, w.end) + (by ? WATER : series->offC)
                + (shift_pre[L] - shift_pre[L - i]) + tc;
        for (int z = 1; z <= Z; ++z)
        {
          const size_t k = static_cast<size_t>(i) * Z + z - 1;
          pb0[k] = peak(bt[i], z); pb1[k] = peak(bt[i] + d, z);
          py0[k] = peak(yt[i], z); py1[k] = peak(yt[i] + d, z);
        }
      }
      int excluded = 0;
      if (model == LocModel::STRICT)
      {
        // Loss satellites (neutral) of the observed unshifted ions, per charge.
        std::vector<std::vector<double>> sat(static_cast<size_t>(Z));
        for (int i = 1; i < L; ++i)
          for (int z = 1; z <= Z; ++z)
          {
            const size_t k = static_cast<size_t>(i) * Z + z - 1;
            for (const double m : {pb0[k] >= 0 ? bt[i] : -1.0, py0[k] >= 0 ? yt[i] : -1.0})
              if (m > 0)
              {
                sat[z - 1].push_back(m - WATER);
                sat[z - 1].push_back(m - NH3);
              }
          }
        for (auto& v : sat) std::sort(v.begin(), v.end());
        auto isSat = [&](double neutral, int z) {
          const auto& v = sat[z - 1];
          const double mz = (neutral + z * Constants::PROTON_MASS_U) / z;
          const double tol_n = tolAt_(mz) * z;  // the m/z tolerance on the neutral scale
          const auto it = std::lower_bound(v.begin(), v.end(), neutral - tol_n);
          return it != v.end() && *it <= neutral + tol_n;
        };
        for (int i = 1; i < L; ++i)
          for (int z = 1; z <= Z; ++z)
          {
            const size_t k = static_cast<size_t>(i) * Z + z - 1;
            if (pb1[k] >= 0 && isSat(bt[i] + d, z)) { pb1[k] = -1; ++excluded; }
            if (py1[k] >= 0 && isSat(yt[i] + d, z)) { py1[k] = -1; ++excluded; }
          }
      }
      int best = -1, pos = -1, ties = 0, second = -1;
      tied.clear();
      std::vector<int> peaks;
      for (int j = r.region_lo; j <= r.region_hi; ++j)
      {
        peaks.clear();
        for (int i = 1; i < L; ++i)
          for (int z = 1; z <= Z; ++z)
          {
            const size_t k = static_cast<size_t>(i) * Z + z - 1;
            const int pbk = j < i ? pb1[k] : pb0[k];
            const int pyk = j >= L - i ? py1[k] : py0[k];
            if (pbk >= 0) peaks.push_back(pbk);
            if (pyk >= 0) peaks.push_back(pyk);
          }
        std::sort(peaks.begin(), peaks.end());
        const int score = static_cast<int>(std::unique(peaks.begin(), peaks.end()) - peaks.begin());
        if (score > best) { second = best; best = score; pos = j; ties = 1; if (record_tied_) tied.assign(1, j); }
        else { if (score == best) { ++ties; if (record_tied_) tied.push_back(j); } second = std::max(second, score); }
      }
      if (r.loc_pos < 0 || best > r.loc_score)
      {
        r.loc_pos = pos; r.loc_score = best; r.loc_ties = ties; r.loc_tied.swap(tied);
        r.loc_alternatives = r.region_hi - r.region_lo;
        r.loc_evidence = r.loc_alternatives > 0 ? best - second : 0;
        r.loc_excluded = excluded;
      }
    };
    if (model == LocModel::COUNT)
    {
      if (label != 0.0 && !alone) place(label);  // labelled: the label rides along
      place(0.0);  // unlabelled, or the gap is the label alone: scored whole
    }
    else
    {
      if (label != 0.0 && !alone) placeUnique(label);
      placeUnique(0.0);
    }
    r.loc_site = idx_->proteinOffset(w.start + static_cast<uint32_t>(r.loc_pos)) + 1;
  }

  void TagReconciler::localize(Reconciliation& r, const MSSpectrum& spec, int precursor_charge,
                               const std::vector<double>* tag_shift,
                               const IonSeries::IonPair* series, LocModel model) const
  {
    if (!idx_ || r.loc_pos >= 0 || r.region_hi < r.region_lo || std::fabs(r.delta_mass) <= 1e-6 ||
        r.win_end <= r.win_start)
      return;
    const ProteomeIndex::Window w{r.win_start, r.win_end};
    const ProteomeIndex::TagOcc occ{static_cast<ProteomeIndex::Pos>(r.win_start + r.pos),
                                    static_cast<uint16_t>(r.tag_len), r.reversed};
    const int frag_charges = std::max(1, (precursor_charge > 0 ? precursor_charge : 2) - 1);
    localize_(r, w, spec, frag_charges, occ, tag_shift, series, model);
  }

  std::string TagReconciler::interpretDelta_(double delta, const std::string& region, double tol,
                                             double sub_tol) const
  {
    // Two hypotheses, both localized to `region`:
    //   modification -- delta ~= a candidate mod's shift, and the region carries a
    //                   residue that mod applies to;
    //   substitution -- delta ~= mass(Y) - mass(X) for some residue X IN the region
    //                   replaced by any residue Y (unmodified masses; see attach()).
    // The best fit (smallest mass error) wins; a modification breaks a near-tie
    // because it is the more common explanation of a given mass shift.
    std::string best;
    double best_err = tol;
    bool best_is_mod = false;

    for (const ModCandidate& m : mods_)
    {
      const double err = std::fabs(delta - m.delta);
      if (err > tol) continue;
      bool applies = m.residues.empty();
      char site = 0;
      if (!applies)
        for (char c : region)
          if (m.residues.find(c) != std::string::npos) { applies = true; site = c; break; }
      if (!applies) continue;
      if (err < best_err || (err <= best_err && !best_is_mod))
      {
        best_err = err; best_is_mod = true;
        best = "mod:" + m.name + "@" + (site ? std::string(1, site) : region.substr(0, 1));
      }
    }

    static const char AA[] = "GASPVTCLNDQKEMHFRYW";
    for (char x : region)
    {
      const double mx = residue_masses_[static_cast<unsigned char>(x)];
      if (mx <= 0) continue;
      for (const char* y = AA; *y; ++y)
      {
        if (*y == x) continue;
        const double my = residue_masses_[static_cast<unsigned char>(*y)];
        if (my <= 0) continue;
        const double err = std::fabs(delta - (my - mx));
        if (err <= sub_tol && err < best_err)  // strict: mods win ties
        {
          best_err = err; best_is_mod = false;
          best = std::string("sub:") + x + "->" + *y;
        }
      }
    }
    return best.empty() ? "?" : best;
  }

  std::vector<Reconciliation> TagReconciler::reconcile(const std::string& tag,
                                                       double nterm_mass, double cterm_mass,
                                                       const MSSpectrum* spec,
                                                       int precursor_charge,
                                                       const std::vector<double>* tag_shift,
                                                       const IonSeries::IonPair* series) const
  {
    std::vector<Reconciliation> out;
    if (!idx_) return out;
    const int len = static_cast<int>(tag.size());
    if (len < min_len_ || len > MAX_FILTER_LEN) return out;

    std::vector<ProteomeIndex::TagOcc> occs;
    idx_->locateTag(tag, both_, occs);  // folds, collapse-branches, dedupes
    const int frag_charges = std::max(1, (precursor_charge > 0 ? precursor_charge : 2) - 1);

    std::vector<ProteomeIndex::Window> windows;
    for (const auto& occ : occs)
    {
      windows.clear();
      idx_->windowsAt(occ.pos, occ.len, mc_, windows);
      for (const auto& w : windows)
        tryPlace_(occ, w, nterm_mass, cterm_mass, spec, frag_charges, tag_shift, series, out);
    }
    return out;
  }

  std::vector<Reconciliation> TagReconciler::reconcileByMass(const std::string& tag, double nterm_mass,
                                                             double cterm_mass,
                                                             const IonSeries::IonPair* series) const
  {
    std::vector<Reconciliation> out;
    if (!idx_) return out;
    const int len = static_cast<int>(tag.size());
    if (len < min_len_ || len > MAX_FILTER_LEN) return out;

    std::vector<ProteomeIndex::TagOcc> occs;
    idx_->locateTag(tag, both_, occs);
    static const double WATER = EmpiricalFormula("H2O").getMonoWeight();
    std::vector<ProteomeIndex::Window> windows;
    std::vector<double> want_n, want_c;
    for (const auto& occ : occs)
    {
      double wn, wc;
      wantedFlanks_(occ.reversed, nterm_mass, cterm_mass, series, wn, wc);
      want_n.assign(1, wn);
      want_c.assign(1, wc);
      if (fixed_n_ != 0.0 && wn - fixed_n_ >= 0.0) want_n.push_back(wn - fixed_n_);
      if (fixed_c_ != 0.0 && wc - fixed_c_ >= 0.0) want_c.push_back(wc - fixed_c_);
      // A superset of tryPlace's tolerances: both are at most the tolerance
      // at the peptide's mass, which is below the flanks plus the tag plus
      // water (fixed masses are never negative in this bound's use; a
      // negative one only lowers the window mass).
      const double tag_mass = idx_->massBetween(occ.pos, occ.pos + occ.len);
      const double tol = tolAt_(std::max(wn, 0.0) + std::max(wc, 0.0) + tag_mass + WATER +
                               std::fabs(fixed_n_) + std::fabs(fixed_c_)) * 1.5;
      windows.clear();
      idx_->windowsByMass(occ.pos, occ.len, want_n, want_c, tol, windows);
      for (const auto& w : windows)
        tryPlace_(occ, w, nterm_mass, cterm_mass, nullptr, 1, nullptr, series, out);
    }
    return out;
  }
}
