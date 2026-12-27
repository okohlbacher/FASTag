// Calibrated species presence or abstention for -species (1.12 #1, opt-in
// with -species_call decoy).
//
// The 1.10 species q-value tests a genus against a binomial background (the
// share of indexed k-mers in its subtree), which is not the unit of evidence
// (one spectrum counted for the taxa of its best tag) and ignores the main
// source of false genera: tags shared with the true organism by homology.
// This module tests, for the call only, the spectra a genus explains ALONE:
//
//   * The genera are taken in descending order of observed spectra. For genus
//     g, e_g is the number of its spectra that count for no genus already
//     called present (its exclusive spectra). What it shares with a present
//     genus is measured, not modelled: spill_g = o_g - e_g.
//   * random part: every evaluated target tag is also looked up as D
//     deterministic decoy tags (decoyTag() in SpeciesLookup.h) through the same
//     filters; d_g decoy spectra (summed over the D replicates) give the rate
//     r_g = (d_g + 0.5) / (D * N_trials) per trial, where a trial is a spectrum
//     with at least one evaluated target tag. A spectrum a present genus
//     explains is no trial for the genera below it:
//     lambda_g = r_g * (N_trials - spectra explained so far).
//
// p_g = P(X >= e_g), X ~ Poisson(lambda_g), Bonferroni-adjusted over the
// genera with o_g >= Taxonomy::OBSERVED_FLOOR. g is present when the adjusted
// p <= alpha, e_g / N_units >= tau and e_g >= n_min; its spectra are then
// explained. After the pass every present genus is rechecked against all the
// other present ones (genera called later may explain its spectra) and
// dropped if its own spectra no longer suffice. Decision, in this order:
// run-level no_call (low_resolution, few_spectra); present; no_call
// near_neighbour (it shares spectra with a present genus, its whole count o_g
// is significant against the random part, but its exclusive spectra do not
// make it present); otherwise not_detected with a detection limit. The report
// never says "absent".
//
// Up to 1.28 the shared part was modelled from the k-mer overlap of the index
// (C[g][h] * N_h). That underestimates it, because the abundant proteins of a
// sample are the conserved ones: a human run had ten genera present. On the
// 37 Orbitrap runs of the species benchmark the false genus calls went from
// 384 to 30 and the genera of the truth found from 53 to 52 of 56 (tau 0.01).
//
// Pure functions, no I/O except loadParams(); deterministic.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace FASTag::SpeciesCall
{
  /**
    @brief The frozen decision parameters (data/taxonomy/species_call.tsv).
  */
  struct Params
  {
    double alpha = 0.01;        ///< q-value threshold
    double tau = 0.0;           ///< minimum share of the run's units
    uint64_t n_min = 10;        ///< minimum observed spectra of a present genus
    int decoys = 0;             ///< D the file was calibrated with; 0 = not stated
    std::string version;        ///< free text, e.g. "1.12.0-provisional"
    std::string training_sha256;///< sha256 of the training run list, or "none"
  };

  /**
    @brief Reads the decision parameters from a key<TAB>value table.

    '#' comments and blank lines are ignored. Keys alpha, tau and n_min are
    required; decoys, version and training_sha256 are optional; reagent_n_min
    (of -species_reagents, removed in 1.14) is accepted and ignored, so older
    files still load; any other key is an error, so a typo cannot silently keep
    a default. A duplicate key is also an error. @p out is assigned only on
    success.

    @param[in] path Path of the parameter file.
    @param[out] out Parsed parameters (unchanged on failure).
    @param[out] err If not null, receives the error message (prefixed with @p path) on failure.
    @return False on a missing file, a malformed line, a missing, duplicate or
      unknown key, or a value out of range (alpha in (0,1], tau in [0,1],
      n_min >= 1, decoys in [0,1000]); true otherwise.
  */
  bool loadParams(const std::string& path, Params& out, std::string* err);

  /**
    @brief Outcome of the species call for one genus.
  */
  enum class Call { PRESENT, NO_CALL, NOT_DETECTED };

  /**
    @brief Returns the report name of a call.
    @param[in] c The call.
    @return "present", "no_call" or "not_detected".
  */
  const char* callName(Call c);

  /**
    @brief One genus (or whatever -species_rank is) entering the call.
  */
  struct GenusInput
  {
    uint32_t taxid = 0;          ///< NCBI taxonomy id of the genus
    uint64_t observed = 0;       ///< o_g: target spectra counted for g
    uint64_t decoy_spectra = 0;  ///< d_g: decoy spectra, summed over the D replicates
  };

  /**
    @brief Run-level inputs of the species call.
  */
  struct RunInput
  {
    uint64_t n_units = 0;        ///< spectra with any target taxon evidence
    uint64_t n_trials = 0;       ///< spectra with at least one evaluated target tag
    int decoys = 5;              ///< D
    uint64_t min_units = 200;    ///< below this n_units the run is a few_spectra no_call
    bool low_resolution = false; ///< fragment tolerance in Da
  };

  /**
    @brief Statistics and call of one genus, as reported.
  */
  struct GenusStat
  {
    uint32_t taxid = 0;            ///< NCBI taxonomy id of the genus
    uint64_t observed = 0;         ///< o_g: target spectra counted for g
    uint64_t decoy_spectra = 0;    ///< d_g: decoy spectra, summed over the D replicates
    uint64_t exclusive = 0;        ///< e_g: spectra of g that count for no present genus above it
    double random_expected = 0.0;  ///< r_g * N_trials
    double spill = 0.0;            ///< o_g - e_g: spectra shared with a present genus above
    double expected = 0.0;         ///< spill + lambda_g: the count expected without g
    double pvalue = 1.0;           ///< P(X >= e_g | lambda_g)
    double qvalue = 1.0;           ///< pvalue, Bonferroni-adjusted over the tested genera; 1 when not tested
    double qvalue_random = 1.0;    ///< the same for o_g against the random part alone
    double share = 0.0;            ///< e_g as a share of the run's units
    double lod = -1.0;             ///< detection limit as a share; < 0 = not applicable
    bool tested = false;           ///< observed >= Taxonomy::OBSERVED_FLOOR
    Call call = Call::NOT_DETECTED; ///< the decision
    std::string reason;            ///< pass, low_resolution, few_spectra,
                                   ///< near_neighbour, not_significant, low_share,
                                   ///< few_genus_spectra
  };

  /**
    @brief Upper tail of the Poisson distribution.
    @param[in] o Observed count.
    @param[in] lambda Poisson mean.
    @return P(X >= o) for X ~ Poisson(lambda); 1 for o == 0.
  */
  double poissonUpperTail(uint64_t o, double lambda);

  /**
    @brief The random part of the null.
    @param[in] decoy_spectra d: decoy spectra summed over the D replicates.
    @param[in] decoys D: number of decoy replicates.
    @param[in] n_trials N_trials: spectra with at least one evaluated target tag.
    @return r_g * N_trials with r_g = (d + 0.5) / (D * N_trials).
  */
  double randomExpected(uint64_t decoy_spectra, int decoys, uint64_t n_trials);

  /**
    @brief Spectra that count for the same set of genera.

    first: indices into the genera passed to callGenera(), sorted ascending,
    no duplicates; second: the number of spectra.
  */
  using Pattern = std::pair<std::vector<std::size_t>, uint64_t>;

  /**
    @brief The call for every genus of @p genera.

    One pass in descending order of observed spectra, as described in the
    file header: a genus is tested on the spectra no present genus above it
    explains.

    @param[in] genera The genera entering the call.
    @param[in] patterns The spectra with taxon evidence, grouped by the set of
      genera each counts for; the observed count of a genus is the sum over
      the patterns that contain it.
    @param[in] run Run-level inputs.
    @param[in] params Decision parameters.
    @return One GenusStat per entry of @p genera, in the same order.
  */
  std::vector<GenusStat> callGenera(const std::vector<GenusInput>& genera,
                                    const std::vector<Pattern>& patterns,
                                    const RunInput& run, const Params& params);
}
