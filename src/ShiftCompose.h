// Mass-shift survey (1.21.6): combined shifts, isotope variants and families of
// the -delta_out rows (#314, #315, #316).
//
// Three readings of the rows ShiftSurvey::groupBins made, each mass-only and
// none of them an identification:
//   - isotope variants: a row at a parent row + n x 13C (n = 1, 2) whose gaps
//     all sit on the precursor-derived flank, where a mis-picked monoisotopic
//     precursor peak lands; its spectra count with the parent;
//   - compositions: the combination of the -massgap_out modifications
//     (data/digest/massgap_mods.tsv, Digest::combinations / Digest::explain)
//     plus the run's label that explains a parent row's delta, with a gate
//     against chance multi-member names and an explicit ambiguous result
//     when a reading with a different chemistry fits better than the one the
//     priors prefer;
//   - families: n x one modification (plus label units) summed, each row in
//     at most one family.
// See doc and README "Mass-shift survey" for the rules and their measured
// behaviour.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "Digest.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace FASTag
{
  namespace ShiftCompose
  {
    /// The rules' constants (CliParam.h Cli::Fixed holds the values a run uses).
    struct Settings
    {
      int max_members = 3;          ///< non-label members of a composition (MASSGAP_MAX_MODS)
      int max_label_units = 2;      ///< label units on top of the members
      std::uint64_t seen_min = 20;  ///< spectra that make a member "seen" / a label a candidate
      double label_share = 0.02;    ///< share of the shifted samples an active label needs
      /// Isotope parents' minimum spectra, tried in order: the first whose chance control passes is used.
      std::vector<std::uint64_t> parent_ladder = {3, 5, 10, 20};
      /// The chance control's fake steps (Da): no chemistry is 0.90-1.10 Da from another shift so often.
      std::vector<double> fake_steps = {0.90, 0.95, 1.05, 1.10};
      double chance_limit = 0.10;   ///< fake-step pairing allowed, as a share of the 13C grouping
      /// Further steps grouped at every ladder rung tried, for Result::control only (a proof's fake steps); no effect.
      std::vector<double> control_steps;
      double iso_cap = 0.00967;     ///< Da: half the 13C - deamidation separation
      double shift_min = 0.5;       ///< Da: rows nearer 0 get no composition
    };

    /// The 13C - 12C mass difference (Da).
    inline constexpr double C13 = 1.0033548378;
    /// Deamidation (-NH +O), the +1 Da step next to 13C (Da).
    inline constexpr double DEAMIDATION = 0.984016;

    /// A residue-specific, non-label Unimod name that fits a row, for the isotope veto.
    struct NameFit
    {
      double error = 0.0;          ///< gap - name mass (Da)
      std::uint64_t support = 0;   ///< localized spectra on its sites
    };

    /// What compose() reads of one -delta_out row.
    struct RowIn
    {
      double delta = 0.0;              ///< the row's delta (Da)
      std::uint64_t spectra = 0;       ///< samples in the row
      double tol_da = 0.0;             ///< the row's name tolerance (Da)
      std::uint64_t gapped = 0;        ///< samples with a nonzero gap
      std::uint64_t prec_flank = 0;    ///< of them on the precursor-derived flank
      std::uint64_t ext_trunc = 0;     ///< samples classed extension or truncation
      std::uint64_t localized = 0;     ///< localized samples
      std::vector<NameFit> names;      ///< residue-specific non-label Unimod matches
    };

    /// One composition: members (indices into the modification list,
    /// ascending, the active label excluded) and label units.
    struct Reading
    {
      std::vector<int> members;
      int label_units = 0;
      double error = 0.0;  ///< delta - composition mass (Da)
    };

    /// compose()'s reading of one row.
    struct RowOut
    {
      int parent = -1;              ///< an isotope variant: the parent row's index
      int step = 0;                 ///< ... and its 13C count (1, 2)
      double iso_error = 0.0;       ///< (delta - parent) - step x 13C (Da)
      std::uint64_t isotope_spectra = 0;  ///< a parent: its variants' spectra
      /// A parent row: none (unnamed), one (named) or several (ambiguous: the
      /// best by prior first, then the better-fitting rivals, at most 3).
      std::vector<Reading> readings;
      /// The family the row's spectra count in (a variant: its parent's): the
      /// one distinct member, or the label for a label-only composition; -1 none.
      int family = -1;
      int family_units = 0;         ///< units of the family's modification
    };

    /// One isotope grouping compose() ran: the parent minimum, the step (Da), and what it grouped.
    struct ControlRow
    {
      std::uint64_t parent_min = 0;
      double step = 0.0;
      std::uint64_t rows = 0, spectra = 0;  ///< variant rows and their spectra
    };

    /// compose()'s result.
    struct Result
    {
      std::vector<RowOut> rows;     ///< parallel to the input rows
      int label = -1;               ///< the active label's index, -1 none
      std::vector<int> seen;        ///< members seen alone, ascending
      std::uint64_t shifted = 0;    ///< samples in rows with |delta| >= shift_min
      std::uint64_t iso_parent_min = 0;  ///< the parent minimum the chance control chose; 0 = no grouping
      std::uint64_t iso_chance = 0;      ///< the fake-step pairing (spectra, most of any step) at that minimum
      /// Every grouping run, in order: per ladder rung tried, 13C, the fake steps, the control steps.
      std::vector<ControlRow> control;
    };

    /**
      @brief Isotope variants, compositions and families of the -delta_out rows.

      Isotope variant (V of parent P, both rows): V's gapped samples all on
      the precursor-derived flank; e = (V - P) - n x C13 (n = 1, 2) within
      min(V's tolerance, iso_cap) and nearer than every deamidation-type
      step (n = 1: DEAMIDATION; n = 2: C13 + DEAMIDATION, 2 x DEAMIDATION);
      no NameFit of V with a smaller |error| than e covering at least half of
      V's localized samples; P a parent (not a variant) with >= the parent
      minimum spectra, before V in the order spectra (most first), then
      delta. Among several parents: smallest |e|, then most spectra, then
      lower delta. The run's chance control: the same grouping at each fake
      step (C13 replaced, the deamidation step scaled with it) pairs rows by
      chance; the parent minimum is the first of parent_ladder at which the
      most any fake step groups is at most chance_limit x the 13C grouping
      (and that is not 0); when none qualifies, no row is a variant.

      Label: among the @p is_label modifications, the one whose 1 x mass rows
      (parents, with their variants; less the extension/truncation samples)
      hold the most spectra, if >= max(seen_min, label_share x shifted). It
      leaves the member pool and adds 0..max_label_units units to any
      composition.

      Compositions (parent rows with |delta| >= shift_min): Digest::explain()
      over the pool's combinations of 1..max_members, for each label unit
      count; admissible: one member taken once (or none), or members all
      "seen" (each the sole once-taken member of unambiguous best readings of
      parent groups holding >= seen_min spectra in all). Best = fewest
      members, fewest label units, highest prior product, smallest |error|,
      then the member indices. Ambiguous when another admissible reading with
      the same member and label counts but other members fits with a smaller
      |error|.

      Deterministic: depends on the rows and the list only.

      @param[in] rows the rows, in any order
      @param[in] mods the modification list (masses resolved)
      @param[in] is_label which of @p mods may be a run's label
      @param[in] s the rules' constants
      @return the readings
    */
    Result compose(const std::vector<RowIn>& rows, const std::vector<Digest::GapMod>& mods,
                   const std::vector<bool>& is_label, const Settings& s);

    /// A modification's name as the new cells print it: TMTpro is
    /// "TMTpro/iTRAQ8plex" (1.8 mDa apart: mass cannot tell them), the rest as listed.
    std::string modName(const Digest::GapMod& m);

    /// "Phospho + Phospho + TMT6plex": members and label units in list order, joined by " + ".
    std::string formatReading(const Reading& r, int label, const std::vector<Digest::GapMod>& mods);

    /// Where a modification may sit: a residue (term 'A'), or a terminus
    /// ('N', 'C'; 'n', 'c' = the protein's) with an origin residue or 'X' (any).
    struct SiteSpec
    {
      char origin = 'X';
      char term = 'A';
    };
    /// Unimod title -> its shown (hidden="0") specificities.
    using SiteTable = std::map<std::string, std::vector<SiteSpec>>;

    /**
      @brief The shown specificities of every Unimod entry of a unimod.xml.

      Unimod marks the common sites of an entry shown (hidden="0": Phospho on
      S, T, Y) and the rare ones hidden (Phospho on H, C, D, R, K, E);
      OpenMS's reader drops that flag, so the file is scanned here.

      @param[in] path the file (absolute, or resolved as OpenMS::File::find does)
      @param[out] error why nothing was read
      @return the table
    */
    SiteTable shownSites(const std::string& path, std::string* error = nullptr);

    /// The residues a sample's gap may sit on, and the termini it reaches.
    struct Region
    {
      std::string residues;
      bool nterm = false, cterm = false;            ///< the region holds the peptide's N- / C-terminal residue
      bool prot_nterm = false, prot_cterm = false;  ///< ... which is the protein's terminus too
    };

    /**
      @brief Whether @p r can carry every unit, each on its own site.

      A unit takes a residue of its origin (term 'A'), or the region's N- /
      C-terminus (a terminal unit; an origin other than 'X' also needs that
      terminal residue; a protein-terminal one the protein's terminus). A
      residue's side chain and its peptide's terminus are separate sites (an
      N-terminal TMT and a phospho on the first S fit together).

      @param[in] r the region
      @param[in] units each unit's specificities (an empty list fits nowhere)
      @return whether an assignment exists
    */
    bool carries(const Region& r, const std::vector<const std::vector<SiteSpec>*>& units);
  }
}
