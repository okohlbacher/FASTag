// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
//
// --------------------------------------------------------------------------
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
// --------------------------------------------------------------------------

// The FASTag TOPP tool: the TOPPFASTag class shared by its units
// (FASTag.cpp: main_() and main(); FASTagOptions.cpp: option registration and
// option queries; FASTagReports.cpp: tag TSV rows and report paths;
// FASTagModes.cpp: the GUI modes -probe_input and -dump_spectrum).

#pragma once

#include <optional>

#include <OpenMS/CONCEPT/VersionInfo.h>
#include <OpenMS/APPLICATIONS/ParameterInformation.h>
#include <OpenMS/APPLICATIONS/TOPPBase.h>
#include <OpenMS/CHEMISTRY/ModificationsDB.h>
#include <OpenMS/CHEMISTRY/ModifiedPeptideGenerator.h>
#include <OpenMS/CHEMISTRY/ProteaseDB.h>
#include <OpenMS/CHEMISTRY/ResidueModification.h>
#include <OpenMS/CONCEPT/LogStream.h>
#include <OpenMS/DATASTRUCTURES/FASTAContainer.h>
#include <OpenMS/DATASTRUCTURES/ListUtils.h>
#include <OpenMS/DATASTRUCTURES/StringUtils.h>
#include <OpenMS/FORMAT/FASTAFile.h>
#include <OpenMS/FORMAT/FileHandler.h>
#include <OpenMS/FORMAT/FileNameUtils.h>
#include <OpenMS/FORMAT/MzMLFile.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/IONMOBILITY/IMTypes.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>
#include <OpenMS/KERNEL/MSExperiment.h>
#include <OpenMS/KERNEL/OnDiscMSExperiment.h>
#include <OpenMS/FORMAT/DATAACCESS/MSDataWritingConsumer.h>
#include <OpenMS/SYSTEM/File.h>

#include "Acquisition.h"
#include "AcquisitionProbe.h"
#include "AlkylationCall.h"
#include "AlkylationTags.h"
#include "BrukerInput.h"
#include "Centroid.h"
#include "CliParam.h"
#include "CliValues.h"
#include "ComplementTol.h"
#include "Census.h"
#include "CensusIds.h"
#include "CensusScore.h"
#include "ClusterAcc.h"
#include "Digest.h"
#include "FASTagger.h"
#include "FastaFilter.h"
#include "FileIdentity.h"
#include "Glyco.h"
#include "GzipInput.h"
#include "GzipMzML.h"
#include "IndexedMzMLReader.h"
#include "InputProbe.h"
#include "IonSeries.h"
#include "MgfReader.h"
#include "MzPeakEmbed.h"
#include "MzQC.h"
#include "NumFormat.h"
#include "OutputGuard.h"
#include "PrecursorHypotheses.h"
#include "Proforma.h"
#include "ReconIds.h"
#include "RunMeta.h"
#include "RunQC.h"
#include "Cleavage.h"
#include "SearchConfig.h"
#include "ShiftSurvey.h"
#include "Sha256.h"
#include "Shortlist.h"
#include "SpeciesCall.h"
#include "SpeciesEvidence.h"
#include "SpeciesLookup.h"
#include "SpectrumSampler.h"
#include "TagFDR.h"
#include "TagRecon.h"
#include "Terminus.h"
#include "TaxDeconv.h"
#include "TaxIndex.h"
#include "TaxStats.h"
#include "ThermoInput.h"
#include "Usi.h"
#include "MzPeakStream.h"


#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <iomanip>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#include <io.h>
#define fastag_dup _dup
#define fastag_dup2 _dup2
#define fastag_fdopen _fdopen
#else
#include <sys/resource.h>
#include <unistd.h>
#define fastag_dup dup
#define fastag_dup2 dup2
#define fastag_fdopen fdopen
#endif

#ifdef _OPENMP
#include <omp.h>
#endif
// `schedule(FASTAG_MONOTONIC dynamic, n)`: chunks strictly in index order,
// which the tagging loop's block ring depends on. From OpenMP 5.0 a bare
// `dynamic` means NONmonotonic, and libomp then lets threads steal chunks out
// of order; before 4.5 there is no modifier to write (MSVC's /openmp is 2.0),
// and dynamic scheduling is monotonic by definition.
#if defined(_OPENMP) && _OPENMP >= 201511
#define FASTAG_MONOTONIC monotonic:
#else
#define FASTAG_MONOTONIC
#endif
#ifndef _OPENMP
static inline int omp_get_max_threads() { return 1; }
static inline int omp_get_thread_num() { return 0; }
#endif


/// Directory holding the bundled taxonomy, or "" when there is none (FASTag.cpp).
std::string taxonomyDir_();

/// @name State shared by the tool units
//@{
/// Options on the command line (`-name`, set by main()): TOPPBase does not
/// tell an explicit default value from the default. Read for
/// -shortlist_specificity (post-1.13.1, aspn) and the msfragger shortlist
/// defaults (post-1.13.1, msfragger).
inline std::set<std::string> g_cli_options;

/// 1.21.3: the temporary copy of the -ini file without its ignored items (main(); removed-options.tsv
/// ini_at_default), or empty. TOPPBase has read it once main_() runs, which removes it first, so that a
/// signal or a stop request later in the run leaves no copy behind; main() removes it too (early exits).
inline std::string g_temp_ini;

/// FASTAG_FULL_PRECISION=1: the tag TSV writes nterm_mass, cterm_mass and
/// evalue in shortest round-trip form, so a differential test reads the
/// doubles -digest_out counted. Deliberately not an option.
inline const bool g_full_precision = [] {
  const char* e = std::getenv("FASTAG_FULL_PRECISION");
  return e != nullptr && std::strcmp(e, "1") == 0;
}();
/// FASTAG_PATH_PEAKS=1: the tag TSV gains a last column path_mz, the m/z of
/// each row's path peaks (Tag::path_mz, ';'-separated, the two peaks of a
/// gap step ':'-separated, shortest round-trip form), so a test can check
/// -subsume_tags on the peaks and steps it compares.
/// Deliberately not an option.
inline const bool g_path_peaks = [] {
  const char* e = std::getenv("FASTAG_PATH_PEAKS");
  return e != nullptr && std::strcmp(e, "1") == 0;
}();
//@}

class TOPPFASTag : public OpenMS::TOPPBase
{
  // -out_spectra (mzML) compatibility shim (1.12 P3, decided in P0).
  // TOPPBase::getProcessingInfo_ lists EVERY registered parameter as a
  // "parameter: <name>" userParam of the exported mzML, so an option added
  // after 1.11 would change the exported bytes even at its default. Options
  // outside the frozen 1.11 list (FASTag::Cli::LEGACY_OUT_SPECTRA_PARAMETERS)
  // are dropped from it while they hold their registered default; a
  // non-default value is kept, so the provenance stays truthful whenever an
  // option actually acted. Removing entries keeps the order of the rest:
  // MetaInfo is ordered by registry index, which follows registration order.
  OpenMS::DataProcessing outSpectraProcessingInfo_() const;

  /// The value 1.20 wrote for a frozen -out_spectra parameter that is no
  /// longer registered or whose option changed (1.21), from the run's
  /// options; false for any other name (its own value is written).
  bool frozenProvenanceValue_(const std::string& name, OpenMS::DataValue& value) const;

  // What -complement_tolerance_unit auto decided (set by the probe in main_).
  struct ComplAutoRecord
  {
    bool on = false;
    std::string tol;       ///< Da in force, full precision
    std::string source;    ///< measured, lower_bound (raised to -complement_tolerance) or fallback
    std::string measured;  ///< Da as measured, full precision; empty when not measured
    std::string probe;   ///< the probe's statistics, as logged
  };
  ComplAutoRecord compl_auto_rec_;
  /// 1.21 (C3, C4): -complement_window and -subsample, parsed at the start of main_.
  FASTag::Cli::ComplementWindow compl_window_;
  FASTag::Cli::Subsample subsample_;
  /// 1.15.5 change A: complement auto because the fragment unit is Da and no complement option was given.
  bool compl_auto_by_unit_ = false;
  /// 1.15.5 change B: ion-trap Params in force, and the log line naming them.
  bool itms_on_ = false;
  std::string itms_log_;

  /// 1.21 (C8): what -preset set: option -> value (a list space-separated), for
  /// each option of the preset the run does not give. Set at the start of
  /// main_(); read through intOption_(), doubleOption_(), stringOption_(),
  /// column_() and the tag lengths.
  std::map<std::string, std::string> preset_;
  std::string preset_applied_;  ///< "-option value, ..." for the log, the shortlist header
  /// 1.21 (Q28): the shipped data files this run read for an option left empty
  /// (option -> path), written by -params_out as that option's value.
  std::map<std::string, std::string> resolved_paths_;

  /**
    @brief Writes -params_out (1.20.1, G14): the parameters in force as an INI.

    Every option with its value in this run, the shortlist recipe's values
    filled in and -shortlist_defaults plain when the recipe held (so that
    -ini repeats them; an INI cannot mark a default value as given), and
    the FASTag version. -params_out itself is written empty.

    @param[in] path The file to write (the staged name).
    @return Whether the file was written.
  */
  bool writeParamsOut_(const std::string& path) const;

  /// 1.21 (C1): an option's value as given, unchecked (TOPPBase checks an output
  /// file's format and folder when it is read; "auto" is no file).
  std::string rawOption_(const std::string& name) const { return getParam_().getValue(name).toString(); }

  /// 1.21 (C1): a report's path: "" (off), the path given, or for "auto" the
  /// path derived from -out (<out> with its extension replaced by @p suffix).
  std::string reportPath_(const std::string& name, const std::string& out, const char* suffix) const
  {
    const std::string v = rawOption_(name);
    if (v.empty()) return v;
    return v == "auto" ? defaultReportPath_(out, suffix) : getStringOption_(name);
  }

  /// The census paths: with the census on, a path not given is derived too (as -census did until 1.20).
  std::string censusPath_(const std::string& name, const std::string& out, const char* suffix) const
  {
    const std::string p = reportPath_(name, out, suffix);
    return p.empty() && censusOn_() ? defaultReportPath_(out, suffix) : p;
  }

  bool glycoOn_() const { return !rawOption_("glyco_out").empty(); }
  bool speciesOn_() const { return !rawOption_("species_out").empty(); }
  bool censusOn_() const { return !rawOption_("census_out").empty() || !rawOption_("census_summary_out").empty(); }

  /// 1.21 (C6): the shipped proteome -recon_fasta names (human, mouse, yeast,
  /// ecoli), or "". A file of that name in the working directory is refused
  /// as ambiguous before any work (main_); ./human names the file.
  /// Decided once, at the start of main_ (recon_shipped_): an output the run
  /// writes may be named like a proteome and must not change the answer.
  std::string reconShipped_() const { return recon_shipped_; }
  std::string recon_shipped_;

  /// -recon_fasta as a FASTA file: "" when it names a shipped proteome.
  std::string reconFasta_() const
  {
    return reconShipped_().empty() ? getStringOption_("recon_fasta") : std::string();
  }

  /// Whether -columns (or the preset's columns) lists @p name (1.21, C5).
  bool column_(const std::string& name) const
  {
    OpenMS::StringList c = getStringList_("columns");
    if (const auto p = preset_.find("columns"); p != preset_.end())
    {
      c.clear();
      std::istringstream in(p->second);
      for (std::string w; in >> w;) c.push_back(w);
    }
    return std::find(c.begin(), c.end(), name) != c.end();
  }

  /// getDoubleOption_(@p name), or the preset's value when it applies (1.21).
  double doubleOption_(const std::string& name) const;

  /// getStringOption_(@p name), or the preset's value when it applies (1.21).
  std::string stringOption_(const std::string& name) const;

  /// getIntOption_(@p name), or the preset's value when it applies.
  int intOption_(const std::string& name) const;

  /// TOPPBase's getStringOption_ and getStringList_. On Windows a read of an output option is held under
  /// FASTag::Outputs::OptionRead: the stop watcher never ends the process inside TOPPBase's check of an output path,
  /// whose OpenMS File::writable() probe (a hidden .omswt file created and removed at once) it once left behind.
  /// Hides TOPPBase's members, so every read in this class goes through them; the value is TOPPBase's, unchanged,
  /// and elsewhere they are TOPPBase's calls and nothing more.
  std::string getStringOption_(const std::string& name) const
  {
#ifdef _WIN32
    FASTag::Outputs::OptionRead hold(name, probesOutput_(name));
#endif
    return OpenMS::TOPPBase::getStringOption_(name);
  }
  OpenMS::StringList getStringList_(const std::string& name) const
  {
#ifdef _WIN32
    FASTag::Outputs::OptionRead hold(name, probesOutput_(name));
#endif
    return OpenMS::TOPPBase::getStringList_(name);
  }
  /// Whether TOPPBase checks option @p name as an output path (File::writable): an output file, prefix or file list.
  /// Unknown to TOPPBase (it throws for the read itself): held, the safe side.
  bool probesOutput_(const std::string& name) const
  {
    try
    {
      const auto t = findEntry_(name).type;
      return t == OpenMS::ParameterInformation::OUTPUT_FILE || t == OpenMS::ParameterInformation::OUTPUT_PREFIX
             || t == OpenMS::ParameterInformation::OUTPUT_FILE_LIST;
    }
    catch (...)
    {
      return true;
    }
  }

public:
  // toolhandler_test = false: FASTag lives outside the OpenMS tree and so is
  // not in ToolHandler's list. Passing true makes the TOPPBase constructor
  // throw InvalidValue on startup.
  TOPPFASTag();

protected:
  void registerOptionsAndFlags_() override;

  /// True when option @p name holds a value other than its registered
  /// default, read through the typed getter of its registered type: a flag
  /// when given, a number when it differs, a string (or file path) when it
  /// differs, so an empty-default path when it is set. Used by the
  /// table-driven -stream refusals and the ignored-option warnings.
  bool optionNonDefault_(const std::string& name) const;

  /// The user set option @p name: on the command line, or a value other than
  /// its default from an INI (an INI value equal to the default cannot be
  /// told from the default).
  bool optionGiven_(const std::string& name) const;

  /// True when option @p name is registered in this build and holds a value
  /// other than its default (optionNonDefault_, plus integer lists). False
  /// for a name this build does not register.
  bool registeredNonDefault_(const std::string& name) const;

  /// Default report path: @p out with its extension replaced by @p suffix --
  /// only if the dot is in the FILE NAME. `-out /tmp/run.v1/tags` has its
  /// last dot in the directory, and cutting there would write elsewhere.
  static std::string defaultReportPath_(const std::string& out, const char* suffix);

  /// Append free text as one TSV field: a tab, CR or LF (an mzML id may
  /// carry them as &#9; / &#10;) would shift columns or split the row.
  static void appendField_(std::string& buf, const std::string& text);

  /// The tag TSV header line, matching appendTagRow_'s columns.
  /// @p hyp (1.12 #6, non-default -unknown_charge or -isotope_error only)
  /// adds the hypothesis columns after the other optional ones; @p
  /// ion_series (1.12 #15 phase B) the ion_series column after those; @p
  /// terminus (-terminus) the series and terminus columns last.
  /// @p db_proteins (-fasta_proteins) the db_proteins, db_genes and
  /// db_protein_count columns after those.
  static std::string tagHeader_(bool proforma, bool res_conf, bool usi, bool hyp = false, bool ion_series = false,
                                bool terminus = false, bool db_proteins = false);

  /// One TSV row for one tag, appended to buf. File mode and -stream both call
  /// this, so the two formats cannot drift. readSpeciesFields_() reads columns
  /// back out of these rows and must change with them.
  //
  // Appended field by field, so a very long native ID needs no fixed-buffer
  // fallback. Flanking masses at 4 decimals (0.1 mDa) -- %g's 6 significant
  // digits are coarser than the tolerance the tag was found with, and these
  // are what a downstream search constrains on. Numbers go through appendNum,
  // not snprintf: the same text as "%.4f" / "%g" / "%.3f", without the locale
  // lock every worker queues on in macOS's printf (NumFormat.h).
  static void appendTagRow_(std::string& buf, const FASTag::Tag& t,
                           const std::string& native_id, const char* hit,
                           bool want_proforma, const std::string& proforma_fixed,
                           bool want_res_conf, const std::string& usi = std::string(),
                           const FASTag::Hyp::Hypothesis* hyp = nullptr,
                           bool want_series = false,
                           const FASTag::Terminus::Call* term = nullptr,
                           const std::string* db_cells = nullptr);

  /// Reads back, from one appendTagRow_ line [start, nl) of @p r, the columns
  /// species detection needs: 0 (spectrum id), 1 (tag), 7 (gapped) and 8
  /// (E-value). Must change whenever appendTagRow_'s column order does. The
  /// printed E-value is parsed on purpose, not the tag's double, so ties are
  /// those of the TSV. @p gapped and @p evalue stay false and NaN when the
  /// line lacks those columns.
  /// @return false when the line has no tag column.
  static bool readSpeciesFields_(const std::string& r, size_t start, size_t nl, std::string& id,
                                std::string& tag, bool& gapped, double& evalue);

  /// ProForma global fixed-modification prefix: each fixed residue
  /// modification becomes `<[Name]@Residue>`. Fixed mods change residue
  /// masses but are NOT in the tag sequence, so a bare `C` is really
  /// carbamidomethyl-C; the prefix declares that for the whole proteoform.
  /// Built from the resolved modifications, so terminal ones (absorbed into
  /// the flanking masses, see resolveMods_) are left out.
  static std::string buildProformaPrefix_(const std::vector<FASTag::ModSpec>& mods);

  /// Resolve OpenMS/UniMod modification names to FASTag::ModSpec via
  /// ModificationsDB. Terminal mods are skipped with a note -- they are absorbed
  /// into the reported flanking masses, not the internal residue alphabet.
  /// Peptide-terminal ones on any residue are summed into @p term_n / @p term_c
  /// when given (the -recon_localize fragment ladder needs them).
  /// @p kept receives the full ID of every residue modification added to @p out.
  /// @return false if a name is not in ModificationsDB (logged): a typo must
  ///   not run with the wrong chemistry and exit 0.
  bool resolveMods_(const OpenMS::StringList& names, bool variable, std::vector<FASTag::ModSpec>& out,
                    OpenMS::StringList& kept, double* term_n = nullptr, double* term_c = nullptr);

  FILE* stream_data_ = nullptr;  ///< the REAL stdout in -stream mode

  /// The exit code of a G1 mode's status (src/InputProbe.h).
  ExitCodes probeExit_(FASTag::Probe::Status s) const;

  /// Writes @p jsonl to the sealed stdout; false when that fails.
  bool writeGuiStream_(const std::string& jsonl);

  /// 1.12 G1 -probe_input: the input's metadata as JSON lines, nothing else.
  ExitCodes probeInputMode_();

  /// 1.12 G1 -dump_spectrum: one spectrum's tagged peaks as JSON lines.
  ExitCodes dumpSpectrumMode_(const std::string& in, const FASTag::Param& p);

  /// 1.18 -qc_read: the run QC of an mzQC file as -qc_out TSV rows on the sealed stdout (src/MzQCRead.h).
  ExitCodes qcReadMode_();

  /// 1.18 -qc_merge: several mzQC files into -qc_merge_out / -qc_merge_tsv (src/MzQCRead.h).
  ExitCodes qcMergeMode_();

  /**
    @brief Species detection from the tags (-species, -species_call): phase 10 of main_().

    Taxonomic / species detection from the tags.

    For every spectrum, the SET of taxa its tags support (a tag supports a
    taxon when every one of its k-mers is in that taxon -- intersection, so a
    longer tag is more specific). Each taxon is counted ONCE per spectrum, not
    per tag, so correlated tags from one spectrum cannot manufacture evidence.
    Roll the per-leaf counts up the taxonomy, compare each node against the
    breadth it has in the index, and rank. The q-value is a ranking aid, not a
    calibrated FDR: the per-k-mer background is a proxy and the chimeric-null
    problem described for -entrapment_fasta applies here too.

    The parameters are main_()'s locals of the same names.
    @return the exit code main_() returns, or std::nullopt to continue
  */
  std::optional<ExitCodes> detectSpecies_(bool want_species, FASTag::SpeciesOrientation species_orient, bool species_both,
                                          bool species_call_on, FASTag::SpeciesCall::Params& species_call_params,
                                          std::string& species_call_params_path, const std::string& in,
                                          const std::string& out, std::vector<int>& lengths, const char* length_opt,
                                          std::map<std::string, std::vector<std::pair<std::string, double>>>& by_spec);

  ExitCodes main_(int, const char**) override;
  /// The run (main_() without the live gzip input's last check).
  ExitCodes run_();
  /// 1.24.x: the index pass of a .mzML.gz read while it runs (main_() reports its failure, whatever ended the run).
  std::shared_ptr<const FASTag::Gzip::Index> gz_live_index_;
  bool gz_failure_said_ = false;  ///< the run reported the pass's failure itself
  /**
    1.26: the input, pinned before the run first reads it (src/FileIdentity.h). main_() checks
    once more at the end: a run whose input changed while it was read (another file renamed
    onto its name, or the file written to) fails with INPUT_FILE_NOT_READABLE, whatever else
    the change did to the run. Covers the reads by the path in between, OpenMS's readers
    included; the readers' copies check at every open of their own.
  */
  void pinInput_(const std::string& in);
  std::string input_path_;
  FASTag::FileIdentity input_identity_;
  /// The run's outputs written directly (a device or pipe, OutputGuard.h): main_()'s message names them.
  std::vector<std::string> direct_outputs_;
};
