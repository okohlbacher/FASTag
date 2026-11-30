// src/CliParam.h: cliDefaultParam() is the Param the tool runs with at its
// defaults, and the frozen -out_spectra parameter list is well formed.
//
// With --print-legacy-out-spectra-parameters it prints that list, one name a
// line, for out_spectra_params_test.sh to compare with what the tool writes.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT

#include "CliParam.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <set>
#include <string>

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
  }
}

int main(int argc, char** argv)
{
  if (argc > 1 && std::strcmp(argv[1], "--print-legacy-out-spectra-parameters") == 0)
  {
    for (std::string_view n : FASTag::Cli::LEGACY_OUT_SPECTRA_PARAMETERS) std::cout << n << "\n";
    return 0;
  }

  const FASTag::Param lib;
  const FASTag::Param p = FASTag::cliDefaultParam();
  // The values the tool registers (FASTag.cpp registerOptions_), spelled out
  // here so a change to a default is a deliberate edit in two places.
  check(p.tag_length == 3, "tag_length 3");
  check(p.max_extension == 0, "extension 0");
  check(p.max_gaps == 1, "gaps 1 (the library default is 0)");
  check(p.deisotope, "deisotoping on (the library default is off)");
  check(p.peaks_per_window == 10, "peaks_per_window 10");
  check(p.peaks_per_window_da == -1 && lib.peaks_per_window_da == -1, "peaks_per_window_da -1 (as peaks_per_window)");
  {
    // At a Da tolerance a set peaks_per_window_da wins; ppm and -1 keep peaks_per_window.
    FASTag::Param q = p;
    check(FASTag::effectivePeaksPerWindow(q) == 10, "ppm, -1: peaks_per_window");
    q.tol_ppm = false;
    check(FASTag::effectivePeaksPerWindow(q) == 10, "Da, -1: peaks_per_window");
    q.peaks_per_window_da = 9;
    check(FASTag::effectivePeaksPerWindow(q) == 9, "Da, 9: 9");
    q.peaks_per_window_da = 0;
    check(FASTag::effectivePeaksPerWindow(q) == 0, "Da, 0: windowing off");
    q.tol_ppm = true;
    check(FASTag::effectivePeaksPerWindow(q) == 10, "ppm, 0: peaks_per_window");
  }
  check(p.frag_tol == 20.0 && p.tol_ppm, "fragment tolerance 20 ppm");
  check(p.max_peak_count == 400, "max_peaks 400");
  check(p.max_tag_count == 50, "max_tags 50");
  check(!p.diversity && !p.per_residue_conf, "diversity and res_conf off");
  check(p.max_evalue == 20.0, "max_evalue 20");
  check(p.gap_penalty == 100.0, "gap_penalty 100");
  check(p.complement_tol == lib.complement_tol, "complement_tol 0.02 Da, the library's");
  check(p.complement_rule == lib.complement_rule && p.complement_rule == FASTag::ComplementRule::SAME_CHARGE,
        "complement_rule same_charge (1.11)");
  check(p.complement_tol_mode == FASTag::ComplementTolMode::DA, "complement tolerance in Da (1.11)");
  check(p.complement_tol_factor == lib.complement_tol_factor && p.complement_tol_factor == 0.5,
        "complement factor k 0.5, the library's (its own option, not the Da value)");
  check(!p.complement_midp, "complement mid-p off (1.11)");
  check(FASTag::Cli::complementRuleFromString("precursor") == FASTag::ComplementRule::PRECURSOR
            && FASTag::Cli::complementRuleFromString("both") == FASTag::ComplementRule::BOTH
            && FASTag::Cli::complementRuleFromString("same_charge") == FASTag::ComplementRule::SAME_CHARGE,
        "complement_rule strings");
  check(p.mods.size() == 1, "one default modification");
  if (p.mods.size() == 1)
  {
    const FASTag::ModSpec& m = p.mods.front();
    check(m.residue == 'C' && !m.variable && m.name == "Carbamidomethyl",
          "fixed Carbamidomethyl on C (" + m.name + ")");
    check(std::fabs(m.delta - 57.021464) < 1e-5, "Carbamidomethyl adds 57.021464 Da");
  }
  check(FASTag::cliDefaultParam(false).mods.empty(), "without resolving, no modifications");

  // The frozen list: 77 distinct names, the tool's own options first and
  // TOPPBase's six common ones last, as 1.11 writes them.
  const auto& names = FASTag::Cli::LEGACY_OUT_SPECTRA_PARAMETERS;
  std::set<std::string_view> distinct(names.begin(), names.end());
  check(names.size() == 77 && distinct.size() == 77, "77 distinct legacy -out_spectra parameters");
  check(names.front() == "in" && names[names.size() - 6] == "log" && names.back() == "test",
        "legacy list starts at -in and ends with the common options");
  check(FASTag::Cli::isLegacyOutSpectraParameter("species_evidence"), "species_evidence (1.10) is legacy");
  check(!FASTag::Cli::isLegacyOutSpectraParameter("acquisition_check"), "a 1.12 option is not legacy");

  if (failures == 0) std::cout << "cli_param_test: all checks passed\n";
  return failures ? 1 : 0;
}
