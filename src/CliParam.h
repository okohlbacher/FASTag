// The command line's tagging parameters, in one place (1.12 P3).
//
// FASTag::Param (FASTagger.h) carries the LIBRARY defaults: deisotoping off,
// no gap edges, the strongest 100 peaks. The tool registers different ones
// (deisotoping on, -gaps 1, -max_peaks 400, -peaks_per_window 10, the fixed
// Carbamidomethyl (C)), and a unit test that claims "as the CLI runs it" must
// use those. The defaults below are the single source of both: FASTag.cpp
// registers its options with them and starts its Param fill from
// cliDefaultParam(), and tests call cliDefaultParam() directly.
//
// Also here: the -out_spectra parameter names that 1.11 writes, frozen for the
// compatibility shim (see legacyOutSpectraParameterNames()).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "FASTagger.h"

#include <OpenMS/CHEMISTRY/ModificationsDB.h>
#include <OpenMS/CHEMISTRY/ResidueModification.h>

#include <array>
#include <string_view>

namespace FASTag::Cli
{
  // Registered defaults of the options that fill FASTag::Param. Changing one
  // changes --help, the CTD and every run that relies on it.
  inline constexpr int TAG_LENGTH = 3;  ///< -tag_length
  inline constexpr int EXTENSION = 0;  ///< -extension
  inline constexpr const char* EXTENSION_DA_STOP = "off";  ///< -extension_da_stop (#151; opt-in until a held-out test)
  inline constexpr int GAPS = 1;       ///< -gaps
  inline constexpr const char* GAPS_DA = "off";  ///< -gaps_da (off since PREREG-gaps-da passed)
  inline constexpr const char* GAP_GROUPS = "off";  ///< -gap_groups (opt-in; on needs a held-out test)
  inline constexpr bool DEISOTOPE = true;  ///< -no_deisotope is a flag, off
  inline constexpr int PEAKS_PER_WINDOW = 10;                ///< -peaks_per_window
  inline constexpr double FRAGMENT_TOLERANCE = 20.0;        ///< -fragment_tolerance
  inline constexpr const char* FRAGMENT_TOLERANCE_UNIT = "ppm";  ///< -fragment_tolerance_unit
  inline constexpr int MAX_PEAKS = 400;                     ///< -max_peaks
  inline constexpr int MAX_TAGS = 50;                       ///< -max_tags
  inline constexpr double MAX_EVALUE = 20.0;                ///< -max_evalue
  inline constexpr double GAP_PENALTY = 100.0;              ///< -gap_penalty
  inline constexpr const char* FIXED_MODIFICATIONS = "Carbamidomethyl (C)";  ///< -fixed_modifications
  // 1.12 E2 complement options (-complement_*): defaults are FASTag 1.11.
  inline constexpr const char* COMPLEMENT_RULE = "same_charge";  ///< -complement_rule
  inline constexpr double COMPLEMENT_TOLERANCE = 0.02;      ///< Da, unit Da
  inline constexpr double COMPLEMENT_TOL_FACTOR = 0.5;       ///< k, unit fragment
  inline constexpr const char* COMPLEMENT_TOLERANCE_UNIT = "Da";  ///< -complement_tolerance_unit
  inline constexpr bool COMPLEMENT_MIDP = false;  ///< -complement_midp is a flag, off

  /// 1.21: options made constants (owner decision Q4; output/cli-review PROPOSAL D1-D6, B6-B10). Each keeps
  /// the value it had as an option's default, so no run changes; a command line or INI that gives one stops
  /// with exit 6 (data/cli/removed-options.tsv). The -out_spectra provenance writes the frozen ones literally
  /// (TOPPFASTag::frozenProvenanceValue_).
  namespace Fixed
  {
    // D1: -massgap_out
    inline constexpr double MASSGAP_WINDOW = 0.02;     ///< Da, ppm run (was -massgap_window)
    inline constexpr double MASSGAP_WINDOW_DA = 0.5;   ///< Da, Da run (was -massgap_window_da)
    inline constexpr int MASSGAP_MIN_SPECTRA = 20;     ///< was -massgap_min_spectra
    inline constexpr double MASSGAP_MIN_SHARE = 0.005; ///< was -massgap_min_share
    inline constexpr int MASSGAP_MIN_BIN = 2;          ///< was -massgap_min_bin
    inline constexpr int MASSGAP_MAX_MODS = 3;         ///< was -massgap_max_mods
    inline constexpr int MASSGAP_TOP = 5;              ///< was -massgap_top
    inline constexpr double MASSGAP_SILAC_SHARE = 0.08;///< was -massgap_silac_share
    inline constexpr int MASSGAP_SILAC_MIN = 500;      ///< was -massgap_silac_min
    // D2: -digest_out, -label_out
    inline constexpr int DIGEST_TAG_MIN = 100;             ///< was -digest_tag_min
    inline constexpr double DIGEST_WINDOW = 0.008;         ///< Da, was -digest_window
    inline constexpr double DIGEST_BACKGROUND_SHARE = 0.05;///< was -digest_background_share
    inline constexpr int DIGEST_SILAC_MIN = 50;            ///< was -digest_silac_min
    // D3: -alkylation_out
    inline constexpr int ALKYLATION_MIN_SPECTRA = 10;      ///< was -alkylation_min_spectra
    inline constexpr double ALKYLATION_MIN_SHARE = 0.6;    ///< was -alkylation_min_share
    inline constexpr double ALKYLATION_WINDOW = 0.0;       ///< 0 = by run tolerance; was -alkylation_window
    // D4: estimator margins and probe sizes
    inline constexpr int COMPLEMENT_PROBE = 500;           ///< was -complement_probe
    // (-charge_infer_margin and -check_header_margin: FASTag::Hyp::INFER_MARGIN_DEFAULT, HEADER_MARGIN_DEFAULT)
    // D5: -species
    inline constexpr double SPECIES_MAX_KMER_SHARE = 1.0;  ///< identity; was -species_max_kmer_share
    inline constexpr double SPECIES_MIN_MARGIN = 0.0;      ///< identity; was -species_min_margin
    inline constexpr int SPECIES_CALL_MIN_UNITS = 200;     ///< was -species_call_min_units
    inline constexpr int SPECIES_CALL_DECOYS = 5;          ///< was -species_call_decoys
    inline constexpr double SPECIES_PI0 = 1.0;             ///< Benjamini-Hochberg; was -species_pi0
    // D6: -delta_out interpretation windows
    inline constexpr double DELTA_NAME_TOLERANCE = 10.0;   ///< ppm, was -delta_name_tolerance (_unit ppm)
    inline constexpr double DELTA_ISOBAR_TOLERANCE = 0.001;///< Da, was -delta_isobar_tolerance
    inline constexpr double DELTA_GROUP = 0.004;           ///< Da, was -delta_group
    inline constexpr double RECON_SUB_TOLERANCE = 5.0;     ///< ppm, was -recon_sub_tolerance (_unit ppm)
  }

  /**
    @brief Converts a -complement_rule value to the library's rule.
    @param[in] s "precursor", "both" or "same_charge"
    @return the rule; unknown values (TOPPBase refuses them first) map to SameCharge
  */
  inline ComplementRule complementRuleFromString(std::string_view s)
  {
    if (s == "precursor") return ComplementRule::PRECURSOR;
    if (s == "both") return ComplementRule::BOTH;
    return ComplementRule::SAME_CHARGE;
  }

  /**
    @brief Applies -complement_tolerance (Da), -complement_tol_factor (k) and -complement_tolerance_unit to @p p.

    The unit selects the one in force: Da uses the absolute window, fragment
    k*(fragment tol at m + at the partner). Each value has its own default,
    so "-complement_tolerance_unit fragment" alone runs at the library's
    k = 0.5, not at the Da default 0.02.

    @param[out] p the Param whose complement tolerance fields are set
    @param[in] tol_da the absolute tolerance (Da)
    @param[in] factor the factor k on the fragment tolerance
    @param[in] unit "fragment" selects the factor; anything else the Da window
  */
  inline void setComplementTolerance(Param& p, double tol_da, double factor, std::string_view unit)
  {
    p.complement_tol = tol_da;
    p.complement_tol_factor = factor;
    p.complement_tol_mode = unit == "fragment" ? ComplementTolMode::FRAGMENT : ComplementTolMode::DA;
  }

  /**
    @brief The Param the tool runs with when no option is given.

    The complement options (1.12 E2) are set to their registered defaults,
    which equal the library's: same-charge rule, 0.02 Da (k 0.5 in the
    fragment unit), no mid-p.

    @param[in] resolve_mods when true, the default fixed modification is
      resolved through ModificationsDB exactly as the tool's resolveMods_
      resolves a residue modification (I folded to L); when false `mods`
      stays empty, which is what the tool wants before it resolves
      -fixed_modifications and -variable_modifications itself (and what
      keeps a run with -fixed_modifications "" from parsing UniMod)
    @return the default Param
  */
  inline Param cliDefaultParam(bool resolve_mods = true)
  {
    Param p;
    p.tag_length = TAG_LENGTH;
    p.max_extension = EXTENSION;
    p.extension_da_stop = std::string_view(EXTENSION_DA_STOP) == "on";
    p.max_gaps = GAPS;
    p.gaps_da = std::string_view(GAPS_DA) == "on";
    p.gap_groups = std::string_view(GAP_GROUPS) == "on";
    p.deisotope = DEISOTOPE;
    p.peaks_per_window = PEAKS_PER_WINDOW;
    p.frag_tol = FRAGMENT_TOLERANCE;
    p.tol_ppm = std::string_view(FRAGMENT_TOLERANCE_UNIT) == "ppm";
    p.max_peak_count = static_cast<size_t>(MAX_PEAKS);
    p.max_tag_count = MAX_TAGS;
    p.diversity = false;
    p.per_residue_conf = false;
    p.max_evalue = MAX_EVALUE;
    p.gap_penalty = GAP_PENALTY;
    p.complement_rule = complementRuleFromString(COMPLEMENT_RULE);
    setComplementTolerance(p, COMPLEMENT_TOLERANCE, COMPLEMENT_TOL_FACTOR, COMPLEMENT_TOLERANCE_UNIT);
    p.complement_midp = COMPLEMENT_MIDP;
    if (resolve_mods)
    {
      const OpenMS::ResidueModification* mod =
          OpenMS::ModificationsDB::getInstance()->getModification(FIXED_MODIFICATIONS);
      ModSpec ms;
      ms.residue = mod->getOrigin() == 'I' ? 'L' : mod->getOrigin();
      ms.delta = mod->getDiffMonoMass();
      ms.name = mod->getId();
      ms.variable = false;
      p.mods.push_back(ms);
    }
    return p;
  }

  /// @brief The "parameter: <name>" entries FASTag 1.11 (78390cd) writes into the
  /// processing info of an -out_spectra mzML, in the order it writes them:
  /// its 71 tool options and TOPPBase's 6 common ones. Equal to the header of
  /// the refs-1.10.0 gate reference out_spectra_mzml (checked on 2026-11-06).
  ///
  /// FROZEN. An option registered after 1.11 is left out of that list while
  /// it holds its registered default (TOPPFASTag::outSpectraProcessingInfo_),
  /// so adding options keeps the exported bytes; a non-default value is
  /// listed, so the provenance stays truthful whenever an option acted.
  /// out_spectra_params_test checks that the tool writes exactly this list at
  /// defaults.
  inline constexpr std::array<std::string_view, 77> LEGACY_OUT_SPECTRA_PARAMETERS = {
      "in", "out", "fasta", "out_spectra", "tag_length", "tag_lengths", "extension", "gaps",
      "no_deisotope", "fragment_tolerance", "fragment_tolerance_unit", "max_peaks",
      "peaks_per_window", "max_tags", "subsample_spectra", "subsample_fraction",
      "mzpeak_read_memory", "subsample_seed", "progress", "stream", "diversity", "proforma",
      "res_conf", "usi_collection", "entrapment_fasta", "recon_out", "recon_fasta",
      "recon_missed_cleavages", "recon_min_length", "recon_localize", "delta_out",
      "recon_id_out", "species", "glyco", "glyco_out", "glyco_min_fraction", "digest_out",
      "label_out", "massgap_out", "digest_models", "digest_tag_min", "digest_window",
      "digest_background_share", "digest_silac_min", "massgap_window", "massgap_window_da",
      "massgap_min_spectra", "massgap_min_share", "massgap_min_bin", "massgap_max_mods",
      "massgap_top", "massgap_silac_share", "massgap_silac_min", "taxdb", "taxonomy_nodes",
      "taxonomy_names", "species_out", "species_min_len", "species_max_kmer_share",
      "species_min_margin", "species_use_gapped", "species_deconvolve", "species_evidence",
      "species_rank", "max_evalue", "gap_penalty", "isobaric_tolerance", "min_filter_length",
      "orientation", "fixed_modifications", "variable_modifications", "log", "debug",
      "threads", "no_progress", "force", "test"};

  /// @brief Every option of FASTag 1.20.1 in its registration order (from its -write_ini; FROZEN). The
  /// -out_spectra provenance lists its entries in this order, so that a 1.21 run writes the "parameter:"
  /// entries in the order the 1.20 spelling of the run wrote them: an option renamed or merged since is
  /// listed under its 1.20 name (TOPPFASTag::outSpectraProcessingInfo_).
  inline constexpr std::array<std::string_view, 210> PARAMETER_ORDER_1_20 = {
      "in", "out", "fasta", "out_spectra", "tag_length", "tag_lengths", "extension", "extension_da_stop",
      "gaps", "gaps_da", "gap_groups", "tmt_pseudo_filter", "tmt_reporter_filter", "no_deisotope", "fragment_tolerance", "fragment_tolerance_unit",
      "tolerance_by_analyzer", "fragment_tolerance_itms", "max_peaks", "peaks_per_window", "max_tags", "subsample_spectra", "subsample_fraction", "mzpeak_read_memory",
      "subsample_seed", "progress", "stream", "diversity", "subsume_tags", "terminus", "proforma", "res_conf",
      "usi_collection", "entrapment_fasta", "fasta_proteins", "recon_out", "recon_fasta", "recon_proteome", "recon_missed_cleavages", "recon_min_length",
      "recon_localize", "recon_loc_detail", "recon_loc_neutral_loss", "delta_out", "recon_id_out", "species", "glyco", "glyco_out",
      "glyco_min_fraction", "digest_out", "label_out", "label_discovery_out", "label_discovery_max_flank", "label_discovery_depth", "label_discovery_min_spectra", "label_discovery_min_share",
      "label_discovery_window_n", "label_discovery_window_c", "label_discovery_unimod_top", "massgap_out", "digest_models", "digest_tag_min", "digest_window", "digest_background_share",
      "digest_silac_min", "label_format", "label_call_min_tags", "massgap_window", "massgap_window_da", "massgap_min_spectra", "massgap_min_share", "massgap_min_bin",
      "massgap_max_mods", "massgap_top", "massgap_silac_share", "massgap_silac_min", "taxdb", "taxonomy_nodes", "taxonomy_names", "species_out",
      "species_min_len", "species_max_kmer_share", "species_min_margin", "species_use_gapped", "species_deconvolve", "species_evidence", "species_rank", "max_evalue",
      "gap_penalty", "isobaric_tolerance", "min_filter_length", "orientation", "fixed_modifications", "variable_modifications", "acquisition_check", "acquisition_probe_spectra",
      "pick_profile", "pick_unknown_type", "complement_rule", "complement_tolerance", "complement_tol_factor", "complement_tolerance_unit", "complement_probe", "complement_midp",
      "unknown_charge", "charge_min", "charge_max", "charge_infer_margin", "isotope_error", "check_header_charge", "check_header_margin", "check_header_out",
      "ion_series", "ion_series_photo", "ion_series_hybrid", "shortlist_out", "fasta_out", "shortlist_background", "shortlist_defaults", "shortlist_max_evalue",
      "shortlist_min_spectra", "shortlist_gapped", "shortlist_exact_only", "shortlist_parsimony", "shortlist_top", "shortlist_decoy_affix", "shortlist_force", "shortlist_protease",
      "shortlist_specificity", "search_config_out", "search_engine", "search_config_template", "search_precursor_tolerance", "search_precursor_unit", "search_isotope_errors", "search_missed_cleavages",
      "search_nterm_acetyl", "search_decoy_prefix", "search_shifts", "search_shifts_out", "shift_max_variable", "shift_max_offsets", "shift_expand_sites", "shift_site_min_share",
      "shift_site_min_count", "shift_site_min_ions", "species_call", "species_reagents", "species_call_params", "species_call_min_units", "species_call_decoys", "species_pi0",
      "species_orientation", "digest_models_version", "digest_detection", "digest_flank2", "digest_min_confidence", "digest_calibration", "digest_quality", "alkylation_out",
      "alkylation_proteome", "alkylation_min_spectra", "alkylation_min_share", "alkylation_window", "alkylation_tags_out", "alkylation_alias_budget", "alkylation_resolved_alias", "alkylation_immonium_gate",
      "census", "census_out", "census_summary_out", "census_ids", "census_ids_accept", "census_ids_fdr", "census_triage_evalue", "qc_out",
      "params_out", "qc_psm_estimate", "qc_psm_estimate_v2", "qc_psm_calibration", "qc_merge", "qc_merge_out", "qc_merge_tsv", "qc_read",
      "census_ids_exact", "census_score", "census_sorted_out", "census_mirror_check", "probe_input", "dump_spectrum", "data_paths", "delta_name_tolerance",
      "delta_name_tolerance_unit", "delta_group", "delta_spectra_out", "recon_sub_tolerance", "recon_sub_tolerance_unit", "delta_select", "delta_loc_model", "delta_loc_min_evidence",
      "delta_loc_null", "delta_isotope_flank", "delta_isobar_tolerance", "delta_counts_out", "log", "debug", "threads", "no_progress",
      "force", "test"};

  /**
    @brief Whether @p name is one of LEGACY_OUT_SPECTRA_PARAMETERS.
    @param[in] name a parameter name
    @return true when listed
  */
  inline bool isLegacyOutSpectraParameter(std::string_view name)
  {
    for (std::string_view n : LEGACY_OUT_SPECTRA_PARAMETERS)
      if (n == name) return true;
    return false;
  }
}

namespace FASTag
{
  using Cli::cliDefaultParam;
}
