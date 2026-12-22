// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
//
// --------------------------------------------------------------------------
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
// --------------------------------------------------------------------------

#include "FASTagTool.h"
#ifdef FASTAG_HAVE_MZPEAK_STORE_STREAMING
#include "SpectrumPull.h"
#endif
#include "QCMonitor.h"
#include "Presets.h"
#include "RemovedOptions.h"
#include "Terminus.h"
#include "ShiftCompose.h"
#include "SilacPairs.h"

#include <random>
#include <numeric>
#include <limits>
#include <locale>
#include <type_traits>
#include <sstream>

#include <future>
#include <tuple>
#include <unordered_set>

#ifdef FASTAG_MIMALLOC
#include <mimalloc.h> // Windows: mimalloc with CRT redirection (CMakeLists.txt)
#endif
#ifdef __GLIBC__
#include <malloc.h> // mallopt (mzML and mzPeak input)
#endif

using namespace OpenMS;

namespace
{
  /// Program start, for FASTAG_TIMING. Static init runs before main, so the
  /// pre-loop phases (opening the archive, building its metadata map, the
  /// tolerance probe) are attributable rather than lumped into "the rest".
  const std::chrono::steady_clock::time_point g_t_program = std::chrono::steady_clock::now();
  double g_t_open = 0; ///< seconds spent constructing the input reader
  double g_t_probe = 0, g_t_tables = 0; ///< tolerance probe, null tables
  /// When main_() finished a file run; what follows it is teardown.
  std::chrono::steady_clock::time_point g_t_main_end;
  /// The mzPeak input read by index, once run_() is done with it: kept to the end of the process (see run_()).
  FASTag::MzPeakInput* g_mzpeak_kept_to_exit = nullptr;
  /// 1.24.x: a gzip mzML is not read while its index pass runs (the run is read again after one that was).
  std::atomic<bool> g_gz_live_off{false};
  /// 1.24.x: the run read live did not read what the reader of the complete file reads: main() reads it again.
  std::atomic<bool> g_gz_live_rerun{false};
  /// 1.26.x: keeps TOPPBase's "FASTag took ..." line of a run that is read again (g_gz_live_rerun) off stdout:
  /// set when main_() returns, lifted by main() once TOPPBase::main() has returned. Stdout keeps one such line,
  /// the kept run's.
  std::optional<Logger::LogSinkGuard> g_gz_rerun_untimed;
  /// FASTAG_TIMING: the named steps before and after the tagging loop, in
  /// the order they ran (one clock read each, so recorded always); printed
  /// as one FASTAG_TIMING_STEPS line when main_() ends.
  std::vector<std::pair<const char*, double>> g_steps;
  /// Records step @p name as the time since @p a, and returns now.
  std::chrono::steady_clock::time_point step_(const char* name, std::chrono::steady_clock::time_point a)
  {
    const auto now = std::chrono::steady_clock::now();
    g_steps.emplace_back(name, std::chrono::duration<double>(now - a).count());
    return now;
  }

  /// Thrown by the tagging loop at the first MS2 with an ion mobility per
  /// peak when -out_spectra is mzPeak, which cannot store it.
  struct IonMobilityRefused {};

  /// FASTAG_INDEX_PART_LIMIT=<n>: the most text characters one part of a
  /// ProteomeIndex holds. For tests only: it splits a small database the way
  /// one above 4 GiB is split. Unset, empty or not a positive number: the
  /// 4 GiB part limit.
  uint64_t indexPartLimit_()
  {
    const char* v = std::getenv("FASTAG_INDEX_PART_LIMIT");
    if (!v || !*v) return FASTag::ProteomeIndexPart::TEXT_LIMIT;
    char* end = nullptr;
    const unsigned long long n = std::strtoull(v, &end, 10);
    return (end && *end == 0 && n > 0) ? static_cast<uint64_t>(n) : FASTag::ProteomeIndexPart::TEXT_LIMIT;
  }

  /// Is @p what OpenMS's refusal of a non-ASCII userParam name
  /// (Exception::InvalidMetaValueName, OpenMS/OpenMS#11046)? XMLFile::parse
  /// passes it on as a ParseError, so only its text tells it apart.
  bool isNonAsciiMetaName_(const char* what)
  {
    return std::string_view(what).find("Meta value names must not contain non-ASCII characters") !=
           std::string_view::npos;
  }

  /// -fasta_proteins writes a protein as its identifier only: warn once per
  /// database (@p what) whose entries repeat an identifier, since a hit in
  /// one of them cannot be told from one in another (the GUI does not align
  /// such an identifier).
  void warnRepeatedIdentifiers_(const std::vector<FASTAFile::FASTAEntry>& entries, const char* what)
  {
    std::unordered_set<std::string> seen;
    seen.reserve(entries.size());
    size_t repeated = 0;
    const std::string* first = nullptr;
    for (const auto& e : entries)
    {
      if (seen.insert(e.identifier).second) continue;
      if (!first) first = &e.identifier;
      ++repeated;
    }
    if (repeated == 0) return;
    OPENMS_LOG_WARN << "-fasta_proteins: " << repeated << (repeated == 1 ? " entry" : " entries") << " of the " << what
                    << " repeat an earlier identifier (first: " << *first << "); db_proteins names a protein by its "
                    << "identifier only, so a hit in such an entry cannot be told from one in another entry of that "
                    << "identifier." << std::endl;
  }


  /// The value of environment variable @p name, "" when it is unset or empty.
  std::string envOf_(const char* name)
  {
    const char* env = std::getenv(name);
    return env == nullptr ? std::string() : std::string(env);
  }

  /// The folders beside the executable where the shipped digest data is
  /// looked for: the cmake --install tree (../share/FASTag/digest), the flat
  /// release layout (share-FASTag-digest; a build tree links data/digest
  /// there, CMakeLists.txt FASTAG_STAGE_DATA_IN_BUILD) and a plain digest/.
  std::vector<std::string> digestCandidates_()
  {
    const std::string exe = File::getExecutablePath();
    return {exe + "../share/FASTag/digest", exe + "share-FASTag-digest", exe + "digest"};
  }

  /// Directory holding the shipped digest data (protease models, mass-gap
  /// modifications): $FASTAG_DIGEST_DIR, else the first candidate beside the
  /// executable that holds digest_models.tsv. "" when there is none. A
  /// FASTAG_DIGEST_DIR that names no folder finds nothing (the error says
  /// so): it is not silently replaced by other data.
  std::string digestDir_()
  {
    const std::string env = envOf_("FASTAG_DIGEST_DIR");
    if (!env.empty()) return File::isDirectory(env) ? env : std::string();
    for (const std::string& c : digestCandidates_())
      if (File::exists(c + "/digest_models.tsv")) return c;
    return std::string();
  }

  /// @p d with a trailing "digest" replaced by "alkylation"; "" when it does
  /// not end in "digest".
  std::string alkylationSibling_(std::string d)
  {
    while (!d.empty() && (d.back() == '/' || d.back() == '\\')) d.pop_back();
    if (d.size() < 6 || d.compare(d.size() - 6, 6, "digest") != 0) return std::string();
    return d.substr(0, d.size() - 6) + "alkylation";
  }

  /// 1.12 D (#3g): directory of the shipped -alkylation_proteome proteomes:
  /// $FASTAG_ALKYLATION_DIR, else "alkylation" beside the digest data
  /// directory (share/FASTag/digest -> share/FASTag/alkylation,
  /// share-FASTag-digest -> share-FASTag-alkylation). "" when there is none.
  /// As for the digest data, a FASTAG_ALKYLATION_DIR that names no folder
  /// finds nothing.
  std::string alkylationDir_()
  {
    const std::string env = envOf_("FASTAG_ALKYLATION_DIR");
    if (!env.empty()) return File::isDirectory(env) ? env : std::string();
    const std::string a = alkylationSibling_(digestDir_());
    return !a.empty() && File::isDirectory(a) ? a : std::string();
  }

  /// @p p without "." and ".." steps, for messages.
  std::string shownPath_(const std::string& p)
  {
    return std::filesystem::path(p).lexically_normal().string();
  }

  /// Where a shipped data file was looked for, for the error that names it:
  /// the folder @p env_name names (and whether it is one), else the folder
  /// found (@p dir), else every candidate (@p cands).
  std::string searchedFor_(const char* env_name, const std::string& dir, const std::vector<std::string>& cands)
  {
    const std::string env = envOf_(env_name);
    if (!env.empty())
      return File::isDirectory(env) ? "it is not in '" + env + "', the folder " + env_name + " names"
                                    : std::string(env_name) + " is set to '" + env + "', which is not a folder";
    if (!dir.empty()) return "it is not in '" + shownPath_(dir) + "'";
    std::string where;
    for (const std::string& c : cands) where += (where.empty() ? "" : ", ") + shownPath_(c);
    return "looked in " + where;
  }

  /// -data_paths (the desktop app's capability check): one JSON line with the
  /// folders this FASTag reads its shipped data from, as a run would
  /// (digestDir_, alkylationDir_, with this process's environment), the
  /// digest folders looked in (FASTAG_DIGEST_DIR as given, or the three
  /// beside the executable), the shipped proteomes whose file is there, and
  /// what -alkylation_proteome auto reads without a database: "none" (the
  /// call from the tags alone; before 1.16 auto meant the human proteome).
  std::string dataPathsJson_()
  {
    namespace P = FASTag::Probe;
    const std::string env = envOf_("FASTAG_DIGEST_DIR");
    const std::string digest = digestDir_();
    const std::string alk = alkylationDir_();
    std::string j = "{\"digest_dir\":" + (digest.empty() ? std::string("null") : P::jsonString(shownPath_(digest)));
    j += ",\"digest_from_env\":" + std::string(env.empty() ? "false" : "true") + ",\"digest_searched\":[";
    const std::vector<std::string> searched = env.empty() ? digestCandidates_() : std::vector<std::string>{env};
    for (std::size_t i = 0; i < searched.size(); ++i) j += (i ? "," : "") + P::jsonString(env.empty() ? shownPath_(searched[i]) : env);
    j += "],\"alkylation_dir\":" + (alk.empty() ? std::string("null") : P::jsonString(shownPath_(alk))) + ",\"proteomes\":[";
    std::string mtext;
    const bool manifest = !alk.empty() && File::exists(alk + "/proteomes.tsv");
    if (manifest)
    {
      std::ifstream mf((alk + "/proteomes.tsv").c_str(), std::ios::binary);
      mtext.assign(std::istreambuf_iterator<char>(mf), std::istreambuf_iterator<char>());
    }
    bool first = true;
    for (const char* name : {"human", "mouse", "yeast", "ecoli"})
    {
      if (alk.empty()) break;
      FASTag::Alkylation::ShippedProteome sp;
      const std::string file = manifest ? (FASTag::Alkylation::findShippedProteome(mtext, name, sp) ? sp.file : std::string())
                                        : std::string(name) + ".fasta.gz";
      if (file.empty() || file.find_first_of("/\\") != std::string::npos || !File::exists(alk + "/" + file)) continue;
      j += (first ? "" : ",") + P::jsonString(name);
      first = false;
    }
    j += "],\"alkylation_auto\":\"none\"}\n";
    return j;
  }

  /// The error for shipped digest data a run needs and does not find: what
  /// needs it (@p what), the file, where it was looked for, and the fixes in
  /// order, ending with @p tail (an option that replaces the file, or the
  /// output to leave out). One line: the GUI shows the first line.
  void missingDigestData_(const std::string& what, const std::string& file, const std::string& dir, const std::string& tail)
  {
    OPENMS_LOG_ERROR << what << " needs " << file << " from FASTag's shipped digest data, and it was not found ("
                     << searchedFor_("FASTAG_DIGEST_DIR", dir, digestCandidates_())
                     << "). To fix: use an installed FASTag (cmake --install puts the data in "
                        "<prefix>/share/FASTag/digest), or set FASTAG_DIGEST_DIR to a folder that holds "
                     << file << " (data/digest in the FASTag sources), or " << tail << "." << std::endl;
  }

  /// @p dir/@p file when the file is there, else "".
  std::string shippedFile_(const std::string& dir, const std::string& file)
  {
    return !dir.empty() && File::exists(dir + "/" + file) ? dir + "/" + file : std::string();
  }

  /// k of a taxonomy index, read from its 16-byte header alone.
  ///
  /// Exists so the tag-length precondition can be checked BEFORE tagging.
  /// Loading the index to learn k maps a ~1 GB file, which is exactly the work
  /// we want to refuse to waste.
  ///
  /// Every index format puts k at the same place: magic(4) | u32 version | u32 k,
  /// so the current "FTX2", its packed form "FTZ1" and the legacy "FTXI" are accepted.
  int peekTaxdbK_(const std::string& path)
  {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) return -1;
    char magic[4];
    if (!f.read(magic, 4)) return -1;
    const bool v1 = std::memcmp(magic, "FTXI", 4) == 0;
    const bool v2 = std::memcmp(magic, "FTX2", 4) == 0;
    const bool z1 = std::memcmp(magic, "FTZ1", 4) == 0;
    if (!v1 && !v2 && !z1) return -1;
    std::uint32_t ver = 0, k = 0;
    if (!f.read(reinterpret_cast<char*>(&ver), 4)) return -1;
    if (!f.read(reinterpret_cast<char*>(&k), 4)) return -1;
    // Reject a header the real loader would reject, so a corrupt/hostile file
    // does not yield a plausible k and a misleading precondition error.
    if ((v1 && ver != 1) || (v2 && ver != 2) || (z1 && ver != 1)) return -1;
    if (k < 1 || k > static_cast<std::uint32_t>(FASTag::TaxIndex::MAX_K)) return -1;
    return static_cast<int>(k);
  }

}

/// Directory holding the bundled taxonomy, or "" when there is none:
/// $FASTAG_TAXONOMY_DIR (a custom or larger reference set), else a
/// directory beside the executable.
///
/// Anchored to the EXECUTABLE, not OPENMS_DATA_PATH: this is FASTag's own
/// data, and a user pointing OPENMS_DATA_PATH at a system OpenMS must not
/// silently lose the taxonomy that shipped beside the binary they run.
std::string taxonomyDir_()
{
  const char* env = std::getenv("FASTAG_TAXONOMY_DIR");
  if (env != nullptr && *env != '\0' && File::isDirectory(std::string(env))) return std::string(env);

  // Both layouts the project ships:
  //   ../share/FASTag/taxonomy   a normal `cmake --install` tree (bin/ + share/)
  //   ./share-FASTag-taxonomy    the release tarball, which is flat: the
  //                              executable sits at the root next to lib/ and
  //                              share-OpenMS/, so there is no ../share to find.
  // Prefer a directory that has the INDEX (a fully usable set), then one with
  // the dumps (installable -- the index is a separate download), then any that
  // merely exists (so the error names a real path). First-that-exists would
  // let an empty or dumps-only install tree mask a complete one beside it.
  const std::string exe = File::getExecutablePath();
  const std::string cands[] = {exe + "../share/FASTag/taxonomy",
                          exe + "share-FASTag-taxonomy",
                          exe + "taxonomy"};
  std::string with_dumps, any;
  for (const std::string& c : cands)
  {
    if (!File::isDirectory(c)) continue;
    if (any.empty()) any = c;
    const bool dumps = File::exists(c + "/nodes.dmp") && File::exists(c + "/names.dmp");
    if (dumps && !FASTag::TaxIndex::findInDir(c).empty()) return c;   // complete (.taxdb or .ftz)
    if (dumps && with_dumps.empty()) with_dumps = c;
  }
  return !with_dumps.empty() ? with_dumps : any;
}

//-------------------------------------------------------------------------
/**
  @page TOPP_FASTag FASTag

  @brief Infers partial sequence tags from MS/MS spectra.

  Based on DirecTag (Tabb et al., J Proteome Res 2008, 7:3838). The main
  algorithmic change is that the intensity null is computed by dynamic
  programming instead of by enumerating every C(n,k) subset of peak ranks,
  which makes tags longer than four residues practical. Seed tags can
  optionally be extended (-extension) and can contain one mass gap (-gaps).
  For the inputs, outputs and further analyses (FASTA filtering, spectra
  output as mzML or mzPeak, species detection, reconciliation, digest
  reports), see README.md.

  <B>The command line parameters of this tool are:</B>
  @verbinclude TOPP_FASTag.cli
*/
//-------------------------------------------------------------------------

bool TOPPFASTag::frozenProvenanceValue_(const std::string& name, DataValue& value) const
{
  // 1.21: frozen names whose option changed, as the 1.20 command of the same run wrote them.
  // Renamed (E1-E4): the value under the new name.
  if (name == "progress")
  {
    value = DataValue(getFlag_("progress_events") ? "true" : "false");
    return true;
  }
  if (name == "species_min_len" || name == "min_filter_length" || name == "orientation")
  {
    const std::string now = name == "species_min_len" ? "species_min_length"
                            : name == "min_filter_length" ? "fasta_min_length" : "db_orientation";
    value = DataValue(getParam_().getValue(now));
    return true;
  }
  if (name == "species" || name == "glyco")  // flags until 1.20; the path switches the report on since
  {
    value = DataValue((name == "species" ? speciesOn_() : glycoOn_()) ? "true" : "false");
    return true;
  }
  if (name == "species_out" || name == "glyco_out")  // "auto" was the flag with no path
  {
    const std::string v = rawOption_(name);
    value = DataValue(v == "auto" ? std::string() : v);
    return true;
  }
  if (name == "proforma" || name == "res_conf")  // flags until 1.20 (-columns)
  {
    value = DataValue(column_(name) ? "true" : "false");
    return true;
  }
  if (name == "subsample_spectra" || name == "subsample_fraction")  // -subsample
  {
    if (name == "subsample_spectra") value = DataValue(static_cast<int>(subsample_.count));
    else value = DataValue(subsample_.fraction);
    return true;
  }
  if (name == "recon_fasta")  // a shipped proteome name was 1.20's -recon_proteome
  {
    value = DataValue(reconShipped_().empty() ? getParam_().getValue("recon_fasta").toString() : std::string());
    return true;
  }
  if (name == "tag_length" || name == "tag_lengths")
  {
    // -tag_length <n> was 1.20's -tag_length <n>; several lengths were -tag_lengths (with -tag_length at 3).
    IntList l = getIntList_("tag_length");
    if (const auto t = preset_.find("tag_length"); t != preset_.end())  // the preset's lengths (C8)
    {
      l.clear();
      std::istringstream in(t->second);
      for (int x; in >> x;) l.push_back(x);
    }
    if (name == "tag_length") value = DataValue(l.size() == 1 ? l.front() : FASTag::Cli::TAG_LENGTH);
    else value = DataValue(l.size() == 1 ? IntList() : l);
    return true;
  }
  // 1.21: options of the frozen list that are no longer registered, with the
  // value 1.20 wrote for them (each was without effect or is now fixed).
  namespace X = FASTag::Cli::Fixed;
  static const std::map<std::string, DataValue> frozen = {
      {"mzpeak_read_memory", DataValue(0)},
      {"diversity", DataValue("false")},  // a flag's Param value
      {"species_evidence", DataValue("best")},
      {"species_max_kmer_share", DataValue(X::SPECIES_MAX_KMER_SHARE)},
      {"species_min_margin", DataValue(X::SPECIES_MIN_MARGIN)},
      {"digest_tag_min", DataValue(X::DIGEST_TAG_MIN)},
      {"digest_window", DataValue(X::DIGEST_WINDOW)},
      {"digest_background_share", DataValue(X::DIGEST_BACKGROUND_SHARE)},
      {"digest_silac_min", DataValue(X::DIGEST_SILAC_MIN)},
      {"massgap_window", DataValue(X::MASSGAP_WINDOW)},
      {"massgap_window_da", DataValue(X::MASSGAP_WINDOW_DA)},
      {"massgap_min_spectra", DataValue(X::MASSGAP_MIN_SPECTRA)},
      {"massgap_min_share", DataValue(X::MASSGAP_MIN_SHARE)},
      {"massgap_min_bin", DataValue(X::MASSGAP_MIN_BIN)},
      {"massgap_max_mods", DataValue(X::MASSGAP_MAX_MODS)},
      {"massgap_top", DataValue(X::MASSGAP_TOP)},
      {"massgap_silac_share", DataValue(X::MASSGAP_SILAC_SHARE)},
      {"massgap_silac_min", DataValue(X::MASSGAP_SILAC_MIN)},
  };
  const auto it = frozen.find(name);
  if (it == frozen.end()) return false;
  value = it->second;
  return true;
}

DataProcessing TOPPFASTag::outSpectraProcessingInfo_() const
{
  // Frozen provenance (1.21): the names of FASTag::Cli::LEGACY_OUT_SPECTRA_PARAMETERS
  // are written whether or not they are still registered, so that removing
  // or renaming an option keeps the exported bytes. MetaInfo is ordered by
  // the registry index of its keys, which the process assigns when it first
  // sees a name (getProcessingInfo_ below, unless the input already brought
  // it). Every 1.20.1 option name is registered here first, in 1.20.1's order
  // (PARAMETER_ORDER_1_20), so the entries, under their 1.20 names, come in
  // the order the 1.20 spelling of the run wrote them; an option new since
  // comes after them.
  const std::string prefix = "parameter: ";
  for (std::string_view n : FASTag::Cli::PARAMETER_ORDER_1_20)
    MetaInfoInterface::metaRegistry().registerName(prefix + std::string(n), "", "");
  DataProcessing p = getProcessingInfo_(DataProcessing::FILTERING);
  // In -test mode TOPPBase writes no parameters, only "parameter: mode"
  // (before 1.21 that entry was looked up as an option: exit 12).
  if (p.metaValueExists(prefix + "in"))
  {
    std::vector<std::string> keys;
    p.getKeys(keys);
    for (const std::string& k : keys)
    {
      if (k.compare(0, prefix.size(), prefix) != 0) continue;
      const std::string name = k.substr(prefix.size());
      if (FASTag::Cli::isLegacyOutSpectraParameter(name)) continue;
      // 1.21: an option whose value the frozen names already carry (a rename, a merge) is not listed apart, so
      // that the 1.20 spelling of the run writes the same list; a renamed or merged one outside the frozen names is
      // written below under its 1.20 name.
      if (name == "progress_events" || name == "species_min_length" || name == "fasta_min_length" ||
          name == "db_orientation" || name == "subsample" || name == "columns" || name == "complement_window" ||
          name == "preset" || name == "shortlist_gapped" || name == "uniform_tolerance" || name == "keep_subsumed_tags" ||
          name == "params_out" ||  // Q28: the app sets it on every run; a side file, no setting of the run
          ((name == "census_out" || name == "census_summary_out") && rawOption_(name) == "auto"))
      {
        p.removeMetaValue(k);
        continue;
      }
      // A flag's registered default (false) and its Param value ("false")
      // never compare equal, so a flag at its default would stay listed; ask
      // the flag itself.
      const ParameterInformation& e = findEntry_(name);
      const bool at_default = e.type == ParameterInformation::FLAG ? !getFlag_(name)
                                                                   : getParam_().getValue(name) == e.default_value;
      if (at_default) p.removeMetaValue(k);
    }
    // The 1.20 options the merged ones replaced, where 1.20 listed them (at a value other than their default).
    if (column_("terminus")) p.setMetaValue(prefix + "terminus", DataValue("true"));
    if (!reconShipped_().empty()) p.setMetaValue(prefix + "recon_proteome", DataValue(reconShipped_()));
    // E (Q21, Q22): a renamed option or a new flag outside the frozen names, under its 1.20 name and value.
    if (const std::string k = prefix + "precursor_isotope_errors"; p.metaValueExists(k))
    {
      p.setMetaValue(prefix + "isotope_error", p.getMetaValue(k));
      p.removeMetaValue(k);
    }
    if (getFlag_("uniform_tolerance")) p.setMetaValue(prefix + "tolerance_by_analyzer", DataValue("off"));
    if (getFlag_("keep_subsumed_tags")) p.setMetaValue(prefix + "subsume_tags", DataValue("off"));
    if (getFlag_("extension_da_stop")) p.setMetaValue(prefix + "extension_da_stop", DataValue("on"));
    // C1: the census was the flag -census ("auto" its derived path, not listed).
    if (censusOn_()) p.setMetaValue(prefix + "census", DataValue("true"));
    // C8: -shortlist_gapped was a flag; recipe is on under -preset db_reduction. A shortlist run of 1.21 is the
    // 1.20 run with -shortlist_defaults plain (no implicit recipe), or with the preset's values given.
    if (const std::string g = stringOption_("shortlist_gapped");
        g == "on" || (g == "recipe" && getStringOption_("preset") == "db_reduction"))
      p.setMetaValue(prefix + "shortlist_gapped", DataValue("true"));
    if (!rawOption_("shortlist_out").empty() || !rawOption_("fasta_out").empty() || !rawOption_("search_config_out").empty())
      p.setMetaValue(prefix + "shortlist_defaults", DataValue("plain"));
    // C8: what -preset set, as if given (its 1.20 spelling); -columns and -tag_length are written above and below.
    for (const auto& [opt, val] : preset_)
    {
      if (opt == "columns" || opt == "tag_length" || opt == "shortlist_gapped") continue;
      const ParameterInformation& e = findEntry_(opt);
      DataValue v;
      bool at_default = false;
      if (e.type == ParameterInformation::INT)
      {
        v = DataValue(intOption_(opt));
        at_default = intOption_(opt) == static_cast<int>(e.default_value);
      }
      else if (e.type == ParameterInformation::DOUBLE)
      {
        v = DataValue(doubleOption_(opt));
        at_default = doubleOption_(opt) == static_cast<double>(e.default_value);
      }
      else
      {
        v = DataValue(stringOption_(opt));
        at_default = stringOption_(opt) == e.default_value.toString();
      }
      if (FASTag::Cli::isLegacyOutSpectraParameter(opt) || !at_default) p.setMetaValue(prefix + opt, v);
      else p.removeMetaValue(prefix + opt);
    }
    {
      using K = FASTag::Cli::ComplementWindow::Kind;
      const auto& w = compl_window_;
      if (w.kind == K::AUTO) p.setMetaValue(prefix + "complement_tolerance_unit", DataValue("auto"));
      if (w.kind == K::FRAGMENT) p.setMetaValue(prefix + "complement_tolerance_unit", DataValue("fragment"));
      if (w.kind == K::FRAGMENT && w.factor != FASTag::Cli::COMPLEMENT_TOL_FACTOR)
        p.setMetaValue(prefix + "complement_tol_factor", DataValue(w.factor));
      if ((w.kind == K::DA || (w.kind == K::AUTO && w.da_given)) && w.da != FASTag::Cli::COMPLEMENT_TOLERANCE)
        p.setMetaValue(prefix + "complement_tolerance", DataValue(w.da));
    }
    for (std::string_view n : FASTag::Cli::LEGACY_OUT_SPECTRA_PARAMETERS)
    {
      const std::string k = prefix + std::string(n);
      DataValue v;
      if (frozenProvenanceValue_(std::string(n), v)) p.setMetaValue(k, v);
      else if (!p.metaValueExists(k))
        throw Exception::InvalidValue(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                      "frozen -out_spectra parameter without a value", std::string(n));
    }
  }
  // 1.13 item 15: under -complement_tolerance_unit auto the window in force
  // is not an option value, so it is recorded next to the options (full
  // precision; with -complement_tolerance_unit Da it reproduces the tags).
  // Absent without auto, so those exports keep their bytes.
  if (compl_auto_rec_.on)
  {
    p.setMetaValue("complement_tolerance (auto)", compl_auto_rec_.tol);
    p.setMetaValue("complement_tolerance (auto) source", compl_auto_rec_.source);
    if (!compl_auto_rec_.measured.empty())
      p.setMetaValue("complement_tolerance (auto) measured", compl_auto_rec_.measured);
    p.setMetaValue("complement_tolerance (auto) probe", compl_auto_rec_.probe);
  }
  return p;
}

TOPPFASTag::ExitCodes TOPPFASTag::main_(int, const char**)
{
  // 1.24.x: a .mzML.gz read while its index pass runs (gz_live in run_()).
  // Without the overlap a truncated or damaged file fails before anything
  // else is decided; read live, the run may end first (a refusal, an error)
  // while the pass is still to find the damage. However the run ended, its
  // pass is then waited for, and its failure is the run's: exit 3 with its
  // message, as without the overlap.
  ExitCodes rc = UNKNOWN_ERROR;
  std::exception_ptr thrown;
  try
  {
    rc = run_();
  }
  catch (...)
  {
    thrown = std::current_exception();
  }
  std::string gz_error;
  if (gz_live_index_)
  {
    try
    {
      gz_live_index_->wait();
    }
    catch (const Exception::BaseException& e)
    {
      gz_error = e.what();
    }
    gz_live_index_.reset();
  }
  // 1.26: the input changed while the run read it (src/FileIdentity.h). Whatever that did to the
  // run -- a copy of a reader refused it, a read failed, OpenMS read the other file, or nothing
  // showed -- the run fails, and is not read again live.
  if (!input_path_.empty())
  {
    const FASTag::FileIdentity now = FASTag::FileIdentity::ofPath(input_path_);
    if (!now.sameAs(input_identity_))
    {
      // The staged outputs are discarded; a device or pipe has what it got.
      std::string written = " No output was written.";
      if (!direct_outputs_.empty())
      {
        written = " No output file was written; do not use what was written to ";
        for (std::size_t i = 0; i < direct_outputs_.size(); ++i)
          written += (i == 0 ? "'" : i + 1 == direct_outputs_.size() ? " and '" : ", '") + direct_outputs_[i] + "'";
        written += ".";
      }
      OPENMS_LOG_ERROR << FASTag::InputChanged::message(input_path_, input_identity_, now) << written << std::endl;
      g_gz_live_rerun.store(false);
      return INPUT_FILE_NOT_READABLE;
    }
  }
  if (!gz_error.empty() && !gz_failure_said_)
  {
    OPENMS_LOG_ERROR << gz_error << " No output was written." << std::endl;
    return INPUT_FILE_CORRUPT;
  }
  if (thrown) std::rethrow_exception(thrown);
  // Read again (main()): the "FASTag took ..." line TOPPBase writes next times this discarded run, so it is kept off
  // stdout, which gets the one of the run read again. TOPPBase writes it on this thread.
  if (g_gz_live_rerun.load()) g_gz_rerun_untimed.emplace(getThreadLocalLogInfo(), std::cout);
  return rc;
}

void TOPPFASTag::pinInput_(const std::string& in)
{
  input_identity_ = FASTag::FileIdentity::ofPath(in);
  input_path_ = input_identity_.known ? in : std::string();
}

TOPPFASTag::ExitCodes TOPPFASTag::run_()
{
  // TOPPBase has read the -ini copy (main(), 1.21.3 ini_at_default): remove it now, before anything long runs.
  if (!g_temp_ini.empty())
  {
    std::error_code ec;
    std::filesystem::remove(g_temp_ini, ec);
  }
  // The phases of a run, in order; each starts at a "// ---- phase N" banner:
  //   (1) option checks, refusals and tagging parameters
  //   (2) report setup: digest, label and mass-gap tables, run rows
  //   (3) -stream mode, which returns early
  //   (4) opening the input and choosing the reader
  //   (5) the tolerance probe and the output collision check
  //   (6) the tagging loop: block ring, writer and per-spectrum work
  //   (7) q_db post-pass
  //   (8) glyco summary and reconciliation outputs
  //   (9) digest and label reports
  //   (10) species detection
  //   (11) filter summary and -out_spectra writing
  g_steps.clear();
  std::chrono::steady_clock::time_point t_step = step_("start", g_t_program);

  // -threads 0 is FASTag's default (main() puts it on argv when the user
  // gives none) and it means HALF the logical cores, where TOPPBase would
  // take all of them. A tagger that grabs every core makes the desktop it
  // runs on unusable for the minutes it needs, and the read path stops
  // scaling well before the core count anyway. An explicit -threads <n> is
  // honoured unchanged.
  // ---- 1.12 G: GUI modes (-probe_input, -dump_spectrum) ----
  // Under -stream the -stream refusal table refuses them; otherwise their
  // stdout carries JSON lines only, sealed below as -stream seals its data
  // channel.
  // 1.21 (C3, C4): the merged options' values; a number in them must be finite and at least 1e-9. Checked before
  // any mode returns (kimi on the 1.21 C merges: -probe_input skipped them).
  if (!FASTag::Cli::parseComplementWindow(getStringOption_("complement_window"), compl_window_))
  {
    OPENMS_LOG_ERROR << "-complement_window '" << getStringOption_("complement_window")
                     << "' is none of auto, auto:<x>Da, <x>Da or <k>fragment (<x>, <k> at least 1e-9)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!FASTag::Cli::parseSubsample(getStringOption_("subsample"), subsample_))
  {
    OPENMS_LOG_ERROR << "-subsample '" << getStringOption_("subsample")
                     << "' is neither a count of spectra (e.g. 5000) nor a share (e.g. 10%, at most 100%)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // -recon_fasta human|mouse|yeast|ecoli names a shipped proteome; a file of that name in the working directory
  // would make the value mean two things, so it is refused rather than one of them chosen silently.
  if (const std::string v = getParam_().getValue("recon_fasta").toString();
      v == "human" || v == "mouse" || v == "yeast" || v == "ecoli")
  {
    if (std::filesystem::exists(v))
    {
      OPENMS_LOG_ERROR << "-recon_fasta " << v << " is ambiguous: " << v << " is a shipped proteome and a file of that "
                       << "name is in the working directory. Give ./" << v << " for the file, or rename it." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    recon_shipped_ = v;
  }
  const bool probe_mode = !getFlag_("stream") && !getStringOption_("probe_input").empty();
  // 1.18 -qc_read: a GUI mode like -probe_input (TSV rows on the sealed stdout); -qc_merge writes files.
  const bool qc_read_mode = !getFlag_("stream") && !getStringOption_("qc_read").empty();
  const bool qc_merge_mode = !getFlag_("stream") && !getStringList_("qc_merge").empty();

  // 1.21 (C8): -preset <name> sets each option of data/cli/presets.tsv that
  // the run does not give: on the command line, or in an INI with a value
  // other than the option's default (optionGiven_: an INI cannot tell a
  // default value from no value). It replaces the implicit shortlist recipe
  // (1.15.4-1.20), which -preset db_reduction now sets. -shortlist_gapped
  // recipe (its default) follows the preset. Read through intOption_(),
  // doubleOption_(), stringOption_(), lengths and column_().
  {
    const std::string preset = getStringOption_("preset");
    for (const FASTag::Presets::Entry* e : FASTag::Presets::of(preset))
    {
      const bool follows = e->option == "shortlist_gapped" && getStringOption_("shortlist_gapped") == "recipe";
      if (!follows && optionGiven_(e->option)) continue;
      preset_[e->option] = e->value;
      preset_applied_ += std::string(preset_applied_.empty() ? "" : ", ") + "-" + e->option + " " + e->value;
    }
    // Not in the mzQC modes, which tag nothing: -qc_read's stdout is not sealed yet here.
    if (!preset.empty() && !qc_read_mode && !qc_merge_mode)
      OPENMS_LOG_INFO << "Preset " << preset << ": "
                      << (preset_applied_.empty() ? std::string("every option given") : preset_applied_)
                      << "; an option given on the command line wins, and one in an INI when its value is not the "
                         "option's default (an INI value equal to the default counts as not given)."
                      << std::endl;
  }
  const bool dump_mode = !getFlag_("stream") && !getStringOption_("dump_spectrum").empty();
  // -data_paths: a GUI mode like the two above (JSON on the sealed stdout).
  const bool data_paths_mode = !getFlag_("stream") && getFlag_("data_paths");
  const std::string out = getStringOption_("out");
  const std::string qc_out = getStringOption_("qc_out");
  const bool qc_only = out.empty() && !qc_out.empty() && !getFlag_("stream") &&
                       !probe_mode && !dump_mode && !data_paths_mode && !qc_read_mode && !qc_merge_mode;
  const bool monitor_on = qc_only || getFlag_("qc_monitor");
  const double ms1_ref = qc_only && !optionGiven_("qc_ms1_ref") ? 445.120025 : getDoubleOption_("qc_ms1_ref");
  if (qc_only)
  {
    for (const char* key : {"out_spectra", "recon_out", "recon_id_out", "delta_out", "delta_spectra_out",
                            "delta_counts_out", "glyco_out", "digest_out", "label_out", "massgap_out", "species_out",
                            "check_header_out", "shortlist_out", "fasta_out", "search_config_out", "alkylation_out",
                            "census_out", "census_summary_out", "census_sorted_out", "params_out",
                            "fasta", "entrapment_fasta"})
      if (!rawOption_(key).empty())
      {
        OPENMS_LOG_ERROR << "Add -out to use -" << key << " alongside -qc_out." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
  }

  if (getIntOption_("threads") == 0)
  {
    const unsigned cores = std::thread::hardware_concurrency();  // 0 if unknown
    const int n = std::max(1, static_cast<int>(cores / 2));
    TOPPBase::setMaxNumberOfThreads(n);  // omp_set_num_threads, or a no-op without OpenMP
    // Not under -stream: this runs before stdout is rewired into the data
    // channel, and a log line there is a corrupt spectrum block.
    if (!getFlag_("stream") && !probe_mode && !dump_mode && !data_paths_mode && !qc_read_mode && !qc_merge_mode)
      OPENMS_LOG_INFO << "-threads 0: using " << n << " of " << cores << " logical cores." << std::endl;
  }
#ifdef __GLIBC__
  // glibc grows the heap of a thread's arena (64 MiB reserved each) a few
  // pages at a time, one mprotect() per step, each under the process's
  // memory-map lock. The worker threads of an mzML or mzPeak run grow their
  // heaps that way (dax, PXD064064, 166,697 spectra, mzML at 128 threads:
  // 68,000 such calls, 8 s of system time). With a top pad of 64 MiB a heap
  // is made writable whole, in one call. The pad counts when a heap is made,
  // so it is set here, before the first thread of the run. It is never
  // undone, and a thread's heap then keeps the memory it freed (up to its
  // 64 MiB); peak memory did not rise measurably on four data sets at 8-128
  // threads, but rose by 0.4-0.6 GB at 1 thread, hence not there. Setting
  // the pad also stops glibc from raising its mmap threshold above 128 KiB;
  // the main thread would then map and unmap every block of that size anew
  // (the workers take theirs from their padded heaps), so the threshold is
  // set to 32 MiB, the ceiling glibc's own adjustment reaches.
  // Neither is set when the user tuned glibc's malloc (any MALLOC_* variable
  // or glibc.malloc tunable), nor in the modes that do not tag.
  {
    const std::string pin = getParam_().getValue("in").toString();  // raw: checked later, per mode
    const FileTypes::Type pin_type = pin.empty() ? FileTypes::UNKNOWN : FileHandler::getTypeByFileName(pin);
    const char* tunables = std::getenv("GLIBC_TUNABLES");
    bool user_tuned = tunables && std::strstr(tunables, "glibc.malloc.");
    for (char** e = environ; *e && !user_tuned; ++e) user_tuned = std::strncmp(*e, "MALLOC_", 7) == 0;
    if (omp_get_max_threads() > 1 && !user_tuned && !pin.empty() && !getFlag_("stream") && !probe_mode && !dump_mode
        && !data_paths_mode && !qc_read_mode && !qc_merge_mode
        && (pin_type == FileTypes::MZPEAK || pin_type == FileTypes::MZML || MzPeakFile::isMzPeak(pin)))
    {
      const bool set = mallopt(M_TOP_PAD, 64 << 20) == 1 && mallopt(M_MMAP_THRESHOLD, 32 << 20) == 1;
      if (std::getenv("FASTAG_TIMING"))
        std::cerr << (set ? "FASTAG_ALLOC heap_pad=64MiB mmap_threshold=32MiB" : "FASTAG_ALLOC heap_pad=refused") << std::endl;
    }
  }
#endif

  if (getFlag_("stream") || probe_mode || dump_mode || data_paths_mode || qc_read_mode)
  {
    // stdout is the -stream DATA CHANNEL. OpenMS logs through thread-local
    // streams that do not follow a global reconfig, and TOPPBase prints its
    // timing line after main_ returns -- so the only airtight seal is the
    // OS one: keep the real stdout as a private FILE*, then point fd 1 at
    // stderr for everything else in the process.
    const int data_fd = fastag_dup(1);
    if (data_fd < 0 || fastag_dup2(2, 1) < 0
        || !(stream_data_ = fastag_fdopen(data_fd, "w")))
    {
#ifndef _WIN32
      if (data_fd >= 0 && !stream_data_) close(data_fd);
#endif
      OPENMS_LOG_ERROR << (getFlag_("stream") ? "-stream" : probe_mode ? "-probe_input" : dump_mode ? "-dump_spectrum"
                           : qc_read_mode ? "-qc_read" : "-data_paths")
                       << ": cannot rewire stdout." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
#ifndef _WIN32
    // A consumer that vanishes must surface as an error, not a SIGPIPE kill
    // -- the flag help promises the process never dies mid-stream.
    signal(SIGPIPE, SIG_IGN);
#endif
  }
  // After the seal, so that a refusal, too, leaves stdout empty.
  // 1.20.1 (G14, kimi #249): -params_out records a tagging run; a mode that
  // tags nothing would drop it with exit 0.
  if ((probe_mode || dump_mode || data_paths_mode || qc_read_mode || qc_merge_mode) &&
      !getStringOption_("params_out").empty())
  {
    OPENMS_LOG_ERROR << "-params_out records the parameters of a tagging run; "
                     << (probe_mode ? "-probe_input" : dump_mode ? "-dump_spectrum" : data_paths_mode ? "-data_paths"
                         : qc_read_mode ? "-qc_read" : "-qc_merge")
                     << " tags nothing. Leave out -params_out." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (probe_mode && dump_mode)
  {
    OPENMS_LOG_ERROR << "-probe_input and -dump_spectrum are separate modes; give one of them." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // 1.18: the mzQC modes take no other mode and no run.
  if (qc_read_mode || qc_merge_mode)
  {
    const char* self = qc_read_mode ? "-qc_read" : "-qc_merge";
    if ((qc_read_mode && qc_merge_mode) || probe_mode || dump_mode || data_paths_mode)
    {
      OPENMS_LOG_ERROR << self << " is a mode of its own; give no other mode (-qc_read, -qc_merge, -probe_input, "
                          "-dump_spectrum, -data_paths)." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    if (!getStringOption_("in").empty() || !getStringOption_("out").empty())
    {
      OPENMS_LOG_ERROR << self << " reads mzQC files and tags nothing: give no -in or -out." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    if (qc_read_mode && (!getStringOption_("qc_merge_out").empty() || !getStringOption_("qc_merge_tsv").empty()))
    {
      OPENMS_LOG_ERROR << "-qc_merge_out and -qc_merge_tsv need -qc_merge (the mzQC files to combine), not -qc_read."
                       << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    return qc_read_mode ? qcReadMode_() : qcMergeMode_();
  }
  if (!qc_merge_mode && (!getStringOption_("qc_merge_out").empty() || !getStringOption_("qc_merge_tsv").empty()))
  {
    OPENMS_LOG_ERROR << "-qc_merge_out and -qc_merge_tsv need -qc_merge (the mzQC files to combine)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // 1.20.1 (G8): -probe_input returned before -data_paths was looked at, so
  // the second mode was dropped with exit 0; refused like the other pairs.
  if (probe_mode && data_paths_mode)
  {
    OPENMS_LOG_ERROR << "-probe_input and -data_paths are separate modes; give one of them." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (probe_mode) return probeInputMode_();
  if (data_paths_mode)
  {
    if (dump_mode)
    {
      OPENMS_LOG_ERROR << "-data_paths and -dump_spectrum are separate modes; give one of them." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    if (!writeGuiStream_(dataPathsJson_()))
    {
      OPENMS_LOG_ERROR << "-data_paths: cannot write to stdout." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    return EXECUTION_OK;
  }

  // ---- phase 1: option checks, refusals and tagging parameters ----------

  // 1.21 (C1): -species_out switches species detection on (the flag -species until 1.20).
  const bool want_species = speciesOn_();
  // 1.12 #1: the calibrated call runs only with species detection.
  const bool species_call_on = want_species && getStringOption_("species_call") != "none";
  // 1.12 #10: both tag orientations in the species lookup.
  const FASTag::SpeciesOrientation species_orient = getStringOption_("species_orientation") == "both"
      ? FASTag::SpeciesOrientation::BOTH : FASTag::SpeciesOrientation::FORWARD;
  const bool species_both = want_species && species_orient == FASTag::SpeciesOrientation::BOTH;

  // The seed lengths this run tags at, ascending and distinct (-tag_length,
  // one or more; the preset's when -preset sets it).
  const IntList tag_lengths = getIntList_("tag_length");
  if (tag_lengths.empty())
  {
    OPENMS_LOG_ERROR << "-tag_length needs at least one length." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  const std::set<int> distinct_lengths(tag_lengths.begin(), tag_lengths.end());
  std::vector<int> lengths(distinct_lengths.begin(), distinct_lengths.end());
  if (const auto r = preset_.find("tag_length"); r != preset_.end())
  {
    std::set<int> pl;
    std::istringstream in(r->second);
    for (int v; in >> v;) pl.insert(v);
    lengths.assign(pl.begin(), pl.end());
  }
  // The option a length advice must name.
  const char* const length_opt = "-tag_length ";

  // setMinFloat_ refuses values below 1e-9, but every comparison with NaN is
  // false, so TOPPBase lets -fragment_tolerance nan through.
  if (!std::isfinite(getDoubleOption_("fragment_tolerance")))
  {
    OPENMS_LOG_ERROR << "-fragment_tolerance must be a finite number greater than 0 (got "
                     << getDoubleOption_("fragment_tolerance") << ")." << std::endl;
    return ILLEGAL_PARAMETERS;
  }

  // The same NaN hole for every other floating-point option: setMin/MaxFloat_
  // cannot refuse NaN, and an option without a maximum takes inf. E.g.
  // -shortlist_max_evalue nan rejected every placement, -max_evalue nan
  // switched the cutoff off and -fragment_tolerance_itms nan gave 0 tags,
  // all with exit 0. 1.20.1 (G2): every registered double and double list,
  // not a hand-kept list that missed options. Refused here, before any
  // output opens.
  {
    const Param& prm = getParam_();
    for (auto it = prm.begin(); it != prm.end(); ++it)
    {
      const std::string name = it.getName();
      const ParamValue& v = it->value;
      bool finite = true;
      if (v.valueType() == ParamValue::DOUBLE_VALUE) finite = std::isfinite(static_cast<double>(v));
      else if (v.valueType() == ParamValue::DOUBLE_LIST)
        for (const double d : v.toDoubleVector()) finite = finite && std::isfinite(d);
      else continue;
      if (!finite)
      {
        OPENMS_LOG_ERROR << "-" << name << " must be a finite number (got " << v.toString() << ")." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
    }
  }

  // Species precondition, checked BEFORE the run rather than after.
  //
  // The index is keyed on k-mers, so a tag shorter than k can never be looked
  // up. With the default tag_length of 3 against the bundled k=7 index that is
  // EVERY tag, and the run would map the ~1 GB index to write a header-only
  // report -- which reads as "nothing found" instead of "nothing could be
  // found". Refuse up front and say exactly what to change.
  if (want_species)
  {
    std::string probe_taxdb = getStringOption_("taxdb");
    if (probe_taxdb.empty())
    {
      const std::string d = taxonomyDir_();
      if (!d.empty()) probe_taxdb = FASTag::TaxIndex::findInDir(d);
    }
    const int index_k = probe_taxdb.empty() ? -1 : peekTaxdbK_(probe_taxdb);
    if (index_k > 0)
    {
      const int reach = lengths.back() + 2 * intOption_("extension");
      if (reach < index_k)
      {
        OPENMS_LOG_ERROR << "-species: tag_length (" << lengths.back()
                         << ") + 2*extension (" << intOption_("extension") << ") = "
                         << reach << " cannot reach the index k = " << index_k
                         << ", so every tag would be too short to look up and the "
                         << "report would be empty. Set " << length_opt << index_k
                         << " (or raise -extension)." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
    }
  }

  const std::string in = getStringOption_("in");
  // The run's name: the input without ".gz" (1.24, gzip input), so that a
  // run of x.mzML.gz is named and labelled as one of x.mzML (USI run, the
  // reports' input row). Paths that must find the file keep `in`.
  const std::string in_name = FASTag::Gzip::plainName(in);
  const bool stream_mode = getFlag_("stream");
  if (dump_mode && in.empty())
  {
    OPENMS_LOG_ERROR << "-dump_spectrum needs -in, the file holding the spectrum." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!stream_mode && !dump_mode && (in.empty() || (!qc_only && out.empty())))
  {
    OPENMS_LOG_ERROR << "Provide -in and at least one of -out or -qc_out (or use -stream)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (stream_mode)
  {
    // Whole-run machinery is meaningless per-block: -out_spectra re-reads
    // indexed input, q_db needs the full curve, -species aggregates a run,
    // and the filter/recon paths are not per-spectrum-latency material.
    // Checked in table order; the first option set away from its default is
    // refused. A null message reads "-stream cannot be combined with
    // -<option>." Each 1.12 cluster adds its rows at its own anchor.
    struct StreamRefusal
    {
      const char* option;
      const char* message;
    };
    static const StreamRefusal stream_refusals[] = {
        {"fasta", nullptr},
        {"entrapment_fasta", nullptr},
        {"fasta_proteins", nullptr},
        {"recon_out", nullptr},
        {"species_out", "-stream cannot be combined with -species_out or -glyco_out."},
        {"taxdb", nullptr},
        {"out_spectra", nullptr},
        {"delta_out", nullptr},
        {"delta_spectra_out", nullptr},
        {"delta_counts_out", nullptr},
        {"recon_id_out", nullptr},
        {"usi_collection", nullptr},
        {"digest_out", nullptr},
        {"label_out", nullptr},
        {"massgap_out", nullptr},
        {"glyco_out", "-stream cannot be combined with -species_out or -glyco_out."},
        // ---- 1.12 E: -stream refusals ----
        {"pick_profile", nullptr},
        {"ion_series", nullptr},
        {"ion_series_hybrid", nullptr},
        {"unknown_charge", nullptr},
        {"charge_min", nullptr},
        {"charge_max", nullptr},
        {"precursor_isotope_errors", nullptr},
        {"check_header_charge", nullptr},
        {"check_header_out", nullptr},
        // ---- 1.12 A: -stream refusals ----
        {"shortlist_out", nullptr},
        {"fasta_out", nullptr},
        {"shortlist_background", nullptr},
        {"search_config_out", nullptr},
        // ---- 1.12 D: -stream refusals ----
        {"species_call", "-stream cannot be combined with -species_call."},
        {"species_orientation", nullptr},
        {"alkylation_out", nullptr},
        // ---- 1.12 F: -stream refusals ----
        {"census_out", nullptr},
        {"census_summary_out", nullptr},
        {"census_ids", nullptr},
        {"census_ids_fdr", nullptr},
        {"census_ids_accept", nullptr},    // 1.16
        {"census_triage_evalue", nullptr},
        // ---- 1.16 QC: -stream refusals ----
        {"qc_out", nullptr},
        {"qc_dips_out", nullptr},
        {"qc_dip_refs", nullptr},
        {"qc_monitor", nullptr},
        {"census_ids_exact", nullptr},     // 1.16 item 4
        {"census_score", nullptr},
        {"census_sorted_out", nullptr},
        {"census_mirror_check", nullptr},
        // ---- 1.12 G: -stream refusals ----
        {"probe_input", nullptr},
        {"dump_spectrum", nullptr},
        {"data_paths", nullptr},
        // ---- 1.18: -stream refusals ----
        {"qc_read", nullptr},
        {"qc_merge", nullptr},
        {"qc_merge_out", nullptr},
        {"qc_merge_tsv", nullptr},
        // ---- 1.20.1 (G7): a block is tagged whole; -subsample was dropped with exit 0 ----
        {"subsample", "-stream tags every spectrum of a block: it cannot be combined with -subsample."},
        {"params_out", nullptr},  // 1.20.1 (G14): written at the end of a run, which -stream has not
    };
    // The terminus columns need the run's precursor hypotheses.
    if (column_("terminus"))
    {
      OPENMS_LOG_ERROR << "-stream cannot be combined with -columns terminus." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    // 1.13 item 15: the probe needs random access to the run.
    if (compl_window_.kind == FASTag::Cli::ComplementWindow::Kind::AUTO)
    {
      OPENMS_LOG_ERROR << "-stream cannot be combined with -complement_window auto." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    for (const StreamRefusal& r : stream_refusals)
      // -subsample: by its value, as 1.20's two options were (-subsample 0 tags every spectrum).
      if (std::string_view(r.option) == "subsample" ? subsample_.count != 0 || subsample_.fraction > 0.0
                                                    : optionNonDefault_(r.option))
      {
        if (r.message)
        {
          OPENMS_LOG_ERROR << r.message << std::endl;
        }
        else
        {
          OPENMS_LOG_ERROR << "-stream cannot be combined with -" << r.option << "." << std::endl;
        }
        return ILLEGAL_PARAMETERS;
      }
  }
  // The index and its taxonomy are ONE coherent set. An index and dumps from
  // different sources silently drop every taxid one does not know and bias
  // the background, with no error. So it is all-bundle OR all-user: if ANY of
  // the three is given explicitly, ALL three must be.
  //
  // A -species_rank that no node in nodes.dmp carries would give an empty
  // report that reads as "no taxon found" (NCBI calls the top rank domain,
  // not superkingdom), so the rank is checked here, before tagging, after the
  // one-set rule. Only nodes.dmp is read. TOPPBase refuses an explicit
  // -taxonomy_nodes that does not exist; if the bundled nodes.dmp is missing,
  // the probe is skipped and the -species file checks report it.
  if (want_species)
  {
    const bool any_tax = !getStringOption_("taxdb").empty() || !getStringOption_("taxonomy_nodes").empty()
                         || !getStringOption_("taxonomy_names").empty();
    if (any_tax && (getStringOption_("taxdb").empty() || getStringOption_("taxonomy_nodes").empty()
                    || getStringOption_("taxonomy_names").empty()))
    {
      OPENMS_LOG_ERROR << "-taxdb, -taxonomy_nodes and -taxonomy_names are one set: "
                       << "give all three, or none (to use the bundled taxonomy). "
                       << "Mixing a custom index with another taxonomy silently "
                       << "drops every taxon the two do not share." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    std::string probe_nodes = getStringOption_("taxonomy_nodes");
    if (!any_tax)
    {
      const std::string d = taxonomyDir_();
      if (!d.empty()) probe_nodes = d + "/nodes.dmp";
    }
    if (!probe_nodes.empty() && File::exists(probe_nodes)
        && !FASTag::Taxonomy::rankInDump(probe_nodes, getStringOption_("species_rank")))
    {
      OPENMS_LOG_ERROR << "-species_rank '" << getStringOption_("species_rank")
                       << "': no node of the taxonomy has that rank (e.g. genus, family, "
                          "order, class, phylum, kingdom, domain)." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
  }
  // 1.12 #1: the -species_call decision parameters, read before tagging so
  // a missing or malformed file refuses the run instead of failing after it.
  std::string species_call_params_path;
  FASTag::SpeciesCall::Params species_call_params;
  if (species_call_on)
  {
    species_call_params_path = getStringOption_("species_call_params");
    if (species_call_params_path.empty())
    {
      const std::string d = taxonomyDir_();
      if (d.empty() || !File::exists(d + "/species_call.tsv"))
      {
        OPENMS_LOG_ERROR << "-species_call decoy: no shipped species_call.tsv"
                         << (d.empty() ? std::string(" (no taxonomy directory next to the executable)")
                                       : " in '" + d + "'")
                         << ". Pass -species_call_params, or set FASTAG_TAXONOMY_DIR." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
      species_call_params_path = d + "/species_call.tsv";
      resolved_paths_["species_call_params"] = species_call_params_path;  // 1.21 (Q28): for -params_out
    }
    std::string perr;
    if (!FASTag::SpeciesCall::loadParams(species_call_params_path, species_call_params, &perr))
    {
      OPENMS_LOG_ERROR << "-species_call_params: " << perr << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    if (species_call_params.decoys > 0 && species_call_params.decoys != FASTag::Cli::Fixed::SPECIES_CALL_DECOYS)
      OPENMS_LOG_WARN << "-species_call: the parameters in " << species_call_params_path
                      << " specify " << species_call_params.decoys
                      << " decoy replicates; this run uses "
                      << FASTag::Cli::Fixed::SPECIES_CALL_DECOYS << "." << std::endl;
  }
  // 1.12 #10: no analytic background follows from the orientation rule, so
  // the analytic log_pvalue and qvalue (forward index background) are
  // withheld under both, with or without -species_call decoy. The optional
  // decoy null (decoy_qvalue, call) remains experimental and uncalibrated.
  if (species_both)
    OPENMS_LOG_WARN << "-species_orientation both: the analytic log_pvalue and qvalue columns of the species "
                       "report are NA under both; "
                    << (species_call_on ? "use decoy_qvalue and call from -species_call decoy."
                                        : "use decoy_qvalue from -species_call decoy.")
                    << " These optional decoy values are experimental and not calibrated."
                    << std::endl;
  const std::string fasta = getStringOption_("fasta");
  const std::string out_spectra = getStringOption_("out_spectra");

  // The CLI's defaults (src/CliParam.h), then every option over them; the
  // modifications are resolved from the options below.
  FASTag::Param p = FASTag::cliDefaultParam(/*resolve_mods=*/false);
  p.tag_length = lengths.front();
  p.max_extension = intOption_("extension");
  p.extension_da_stop = getFlag_("extension_da_stop");
  p.extension_ppm_stop = getFlag_("extension_ppm_stop");
  p.max_gaps = getIntOption_("gaps");
  p.deisotope = !getFlag_("no_deisotope");
  p.peaks_per_window = getIntOption_("peaks_per_window");
  p.frag_tol = getDoubleOption_("fragment_tolerance");
  p.tol_ppm = getStringOption_("fragment_tolerance_unit") == "ppm";
  p.max_peak_count = static_cast<size_t>(getIntOption_("max_peaks"));
  p.max_tag_count = getIntOption_("max_tags");
    p.per_residue_conf = column_("res_conf");
  p.max_evalue = getDoubleOption_("max_evalue");
  p.gap_penalty = getDoubleOption_("gap_penalty");
    // 1.15.5 (PREREG-lowres-defaults, change A): with the fragment tolerance in
  // Da and no complement option given, the complement window is measured on
  // the run (auto) instead of the 0.02 Da default; not under -stream (the
  // probe needs random access) nor for mzPeak input (not measured there; see
  // the mzPeak check below).
  // 1.15.5 change B: each MS2 spectrum's tolerance from its analyzer.
  const bool by_analyzer = !getFlag_("uniform_tolerance");
  const double itms_tol = getDoubleOption_("fragment_tolerance_itms");
  using CW = FASTag::Cli::ComplementWindow;
  compl_auto_by_unit_ = getStringOption_("fragment_tolerance_unit") == "Da" && compl_window_.kind == CW::Kind::CONTEXT &&
                        !getFlag_("stream");
  FASTag::Cli::setComplementTolerance(p, compl_window_.da, compl_window_.factor,
                                      compl_auto_by_unit_ || compl_window_.kind == CW::Kind::AUTO ? "auto"
                                      : compl_window_.kind == CW::Kind::FRAGMENT                ? "fragment"
                                                                                                : "Da");
  // 1.12 #6: the precursor hypotheses; at the defaults (assume2, isotope 0)
  // hyp_on is false and the tagging loop runs exactly as in 1.11.
  FASTag::Hyp::HypParam hyp_param;
  FASTag::Hyp::parseMode(getStringOption_("unknown_charge"), hyp_param.mode);
  hyp_param.charge_min = getIntOption_("charge_min");
  hyp_param.charge_max = getIntOption_("charge_max");
  hyp_param.infer_margin = FASTag::Hyp::INFER_MARGIN_DEFAULT;
  hyp_param.isotope_errors.clear();
  for (const Int k : getIntList_("precursor_isotope_errors")) hyp_param.isotope_errors.push_back(k);
  // 1.13 (backlog #14): -check_header_charge; off leaves every output as before.
  FASTag::Hyp::parseHeaderCheck(getStringOption_("check_header_charge"), hyp_param.header_check);
  hyp_param.header_margin = FASTag::Hyp::HEADER_MARGIN_DEFAULT;
  const bool hdr_check_on = hyp_param.header_check != FASTag::Hyp::HeaderCheck::OFF;
  const std::string check_header_out = getStringOption_("check_header_out");
  if (const std::string herr = FASTag::Hyp::validate(hyp_param, p.frag_tol, p.tol_ppm); !herr.empty())
  {
    OPENMS_LOG_ERROR << herr << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // 1.13: experimental; say so whenever it runs.
  if (hyp_param.header_check == FASTag::Hyp::HeaderCheck::BOTH)
    OPENMS_LOG_WARN << "-check_header_charge both is experimental: a flagged spectrum is tagged under two "
                       "charges, and on held-out data about one flag in three was wrong (doc/HEADER-CHARGE-CHECK.md)."
                    << std::endl;
  const bool hyp_on = !hyp_param.isDefault();
  // #6: -species reads the selected hypothesis' rows only, through a per-row
  // flag carried beside the rows (Block::row_species).
  const bool species_sel_on = hyp_on && want_species;
  // The complement pairs the infer call counts: #2's rule and tolerance.
  // Not const: -complement_tolerance_unit auto sets the window after the
  // probe (phase 5) and rebuilds both.
  FASTag::ComplementSpec hyp_cs = FASTag::ComplementSpec::fromParam(p);
  // #15 phase B: a spectrum read as c/z-dot counts c/z-dot pairs (they sum
  // to M + H) for its charge and isotope evidence, as its tags do.
  FASTag::Param p_cz = p;
  p_cz.ion_pair = FASTag::IonSeries::ionPair(FASTag::IonSeries::Series::CZ);
  FASTag::ComplementSpec hyp_cs_cz = FASTag::ComplementSpec::fromParam(p_cz);
  // The residue modifications in use; -recon_id_out reports exactly these.
  StringList fixed_mods, variable_mods;
  double fixed_term_n = 0, fixed_term_c = 0;
  const bool fixed_known = resolveMods_(getStringList_("fixed_modifications"), false, p.mods,
                                        fixed_mods, &fixed_term_n, &fixed_term_c);
  const bool variable_known =
      resolveMods_(getStringList_("variable_modifications"), true, p.mods, variable_mods);
  if (!fixed_known || !variable_known) return ILLEGAL_PARAMETERS;
  if (!p.mods.empty())
  {
    std::string summary;
    for (const auto& m : p.mods)
      summary += (summary.empty() ? "" : ", ") + m.name + " (" + std::string(1, m.residue) + ", "
               + (m.variable ? "variable" : "fixed") + ")";
    OPENMS_LOG_INFO << "Modifications: " << summary << std::endl;
  }

  // Unconditional: the realised length bounds the null tables whether or not a
  // FASTA filter is in use.
  const int max_len = lengths.back() + 2 * p.max_extension;
  if (max_len > FASTag::MAX_FILTER_LEN)
  {
    OPENMS_LOG_ERROR << "Realised tag length can reach " << max_len << ", beyond the filter's "
                     << FASTag::MAX_FILTER_LEN << "-residue encoding." << std::endl;
    return ILLEGAL_PARAMETERS;
  }

  // One Param and one set of null tables per seed length, each exactly what
  // that length's own run would use.
  std::vector<FASTag::Param> len_params(lengths.size(), p);
  for (size_t i = 0; i < lengths.size(); ++i) len_params[i].tag_length = lengths[i];
  // ---- 1.12 G: -dump_spectrum ----
  // The preprocessing reads no tag length, so the first Param serves; the
  // dump sets the c/z-dot ion pair itself where -ion_series reads the
  // spectrum as c/z (InputProbe dumpSpectrum).
  if (dump_mode) return dumpSpectrumMode_(in, len_params.front());
  // #15 phase B: under -ion_series cz or auto a second set reads spectra as
  // c/z-dot ions (only the ion pair differs); under by it stays empty.
  const FASTag::IonSeries::Mode ion_mode = FASTag::IonSeries::modeFromString(getStringOption_("ion_series"));
  const FASTag::IonSeries::IonPair cz_pair = FASTag::IonSeries::ionPair(FASTag::IonSeries::Series::CZ);
  // 1.13 item 10: auto with -ion_series_hybrid both reads a hybrid spectrum
  // in two passes, with the b/y and the c/z-dot sets (no third set).
  const bool hybrid_both =
      ion_mode == FASTag::IonSeries::Mode::AUTO && getStringOption_("ion_series_hybrid") == "both";
  const bool cz_tables = ion_mode == FASTag::IonSeries::Mode::CZ || ion_mode == FASTag::IonSeries::Mode::AUTO;
  std::vector<FASTag::Param> len_params_cz;
  if (cz_tables)
  {
    len_params_cz = len_params;
    for (FASTag::Param& lp : len_params_cz) lp.ion_pair = cz_pair;
  }
  // 1.15.5 (change B, -tolerance_by_analyzer): the Params of ion-trap MS2
  // spectra, filled after the probes (empty while the option is off or the
  // run has no ion-trap spectra in its probe).
  std::vector<FASTag::Param> len_params_it, len_params_cz_it;
  // The Params of series @p sr (b/y or c/z-dot), of an ion-trap spectrum
  // when @p itms.
  const auto params_of = [&len_params, &len_params_cz, &len_params_it, &len_params_cz_it](
                             FASTag::IonSeries::Series sr, bool itms = false) -> const std::vector<FASTag::Param>& {
    if (sr == FASTag::IonSeries::Series::CZ) return itms ? len_params_cz_it : len_params_cz;
    return itms ? len_params_it : len_params;
  };
  auto build_tables = [&params_of](FASTag::IonSeries::Series sr = FASTag::IonSeries::Series::BY, bool itms = false) {
    const std::vector<FASTag::Param>& lps = params_of(sr, itms);
    std::vector<FASTag::Tables> t;
    t.reserve(lps.size());
    for (const FASTag::Param& lp : lps) t.emplace_back(lp);
    return t;
  };
  // One spectrum at every length: each length's tags as its own run reports
  // them (so 'max_tags' caps each length), in ascending length, with a tag
  // several lengths report kept from one of them only (mergeLengths). Every
  // consumer -- TSV, recon, identifications, -stream -- sees these rows.
  // @p diag (-census) is filled when given; it never changes the tags.
  // @p multiplicity (1.12 #6) is the number of precursor hypotheses tagged
  // for the spectrum; 1 changes nothing. @p cz (#15 phase B) reads the
  // spectrum as c/z-dot ions: len_params_cz with @p tabs built from it.
  auto tag_all = [&params_of](const MSSpectrum& s, double prec_mz, int charge,
                              const std::vector<FASTag::Tables>& tabs,
                              FASTag::SpectrumDiag* diag = nullptr, double multiplicity = 1.0,
                              FASTag::IonSeries::Series sr = FASTag::IonSeries::Series::BY, bool itms = false) {
    const std::vector<FASTag::Param>& lps = params_of(sr, itms);
    if (lps.size() == 1)
      return FASTag::tagSpectrum(s, prec_mz, charge, lps[0], tabs[0], diag, multiplicity);
    return FASTag::mergeLengths(FASTag::tagSpectrum(s, prec_mz, charge, lps, tabs, diag, multiplicity));
  };
  if (lengths.size() > 1)
  {
    std::string list;
    for (int L : lengths) list += (list.empty() ? "" : ", ") + std::to_string(L);
    OPENMS_LOG_INFO << "Seed tag lengths: " << list << std::endl;
  }

  const bool both_orientations = getStringOption_("db_orientation") == "both";
  const double iso_tol = getDoubleOption_("isobaric_tolerance");
  std::vector<std::pair<char, double>> fixed_deltas;
  for (const auto& m : p.mods)
    if (!m.variable) fixed_deltas.emplace_back(m.residue, m.delta);

  FASTag::FastaFilter filt(both_orientations);
  FASTag::FastaFilter entrap(both_orientations);
  const bool filtering = !fasta.empty();
  const std::string entrap_fasta = getStringOption_("entrapment_fasta");
  const bool entrap_on = !entrap_fasta.empty();
  if (entrap_on && !filtering)
  {
    OPENMS_LOG_ERROR << "-entrapment_fasta calibrates the -fasta filter; "
                        "give -fasta too." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // -fasta_proteins: the proteins (and positions) of each written -fasta hit.
  const int fasta_proteins = getIntOption_("fasta_proteins");
  if (fasta_proteins > 0 && !filtering)
  {
    OPENMS_LOG_ERROR << "-fasta_proteins names the -fasta proteins a tag matches; "
                        "give -fasta too." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // Their locate indexes (the -recon_out one when it reads the same -fasta),
  // gene names and decoy flags, per protein ordinal; the entrapment ones
  // annotate efwd/erev rows.
  FASTag::ProteomeIndex db_index_own, db_entrap_index;
  const FASTag::ProteomeIndex* db_index = nullptr;
  std::vector<std::string> db_genes, db_entrap_genes;
  std::vector<char> db_decoy, db_entrap_decoy;
  if (entrap_on && lengths.size() > 1)
  {
    // q_db is one curve over the run's E-values. Pooling several seed
    // lengths into it would give every row a q_db its own length's run
    // does not report.
    OPENMS_LOG_ERROR << "-entrapment_fasta calibrates q_db over one seed length; "
                        "run each of -tag_length's lengths separately." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (entrap_on && want_species)
  {
    OPENMS_LOG_ERROR << "-entrapment_fasta cannot be combined with -species: "
                        "entrapment matches are known-false calibration "
                        "material and would pollute the taxon evidence."
                     << std::endl;
    return ILLEGAL_PARAMETERS;
  }

  const std::string recon_out = getStringOption_("recon_out");
  // -subsume_tags (on by default): rows lying wholly in another row of their
  // spectrum are left out of -out (FASTag::subsumedTags); -terminus: the
  // series and terminus columns (src/Terminus.h).
  const bool subsume_on = !qc_only && !getFlag_("keep_subsumed_tags");
  const bool terminus_on = column_("terminus");
  const std::string delta_out = getStringOption_("delta_out");
  const std::string delta_spectra_out = getStringOption_("delta_spectra_out");
  // recon_on: -recon_out is written. place_on: tags are placed on the
  // database (the index is built, every tag reconciled, the delta sample
  // taken), whether or not -recon_out is written. Every reader of the
  // placements adds its term at its anchor.
  const bool recon_on = !recon_out.empty();
  // #5: the shortlist and the reduced FASTA rank placements; the engine
  // configuration needs the database and the protease check.
  const std::string shortlist_out = getStringOption_("shortlist_out");
  const std::string fasta_out = getStringOption_("fasta_out");
  const std::string search_config_out = getStringOption_("search_config_out");
  const bool shortlist_on = !shortlist_out.empty() || !fasta_out.empty();
  const bool handoff_on = shortlist_on || !search_config_out.empty();
  // #3g: -alkylation_out. Its call is read off the tags (the shadow pass of
  // 1.13 #22, no database); since feedback 202dbcf4 the placements of the
  // run's own reconciler only refine it, when there is a database: another
  // placement reader, -recon_fasta, -fasta or a non-default
  // -alkylation_proteome. The default auto no longer means the human proteome.
  const std::string alkylation_out = getStringOption_("alkylation_out");
  const bool alkylation_on = !alkylation_out.empty();
  // The shadow pass (1.13 #22: every MS2 tagged a second time with the C
  // alternatives) runs for -alkylation_out (one tally, run_acc.d.alkt). Its
  // own report, -alkylation_tags_out, was removed in 1.21: -alkylation_out
  // writes the same rows.
  const bool alkylation_shadow_on = alkylation_on;
  const std::string alk_prot_opt = alkylation_on ? getStringOption_("alkylation_proteome") : std::string();
  const bool alk_place = alkylation_on && (recon_on || handoff_on || !reconFasta_().empty() ||
                                           !fasta.empty() || !(alk_prot_opt.empty() || alk_prot_opt == "auto"));
  const bool place_on = recon_on
      // ---- 1.12 A: placement readers ----
      || handoff_on
      // ---- 1.12 D: placement readers ----
      || alk_place
      ;
  // Only -alkylation_out places: every other placement reader is off, so
  // the index is built on its database and only the tags it reads are
  // placed (recon_out, the hand-off and -delta_out read every tag).
  const bool alkylation_only_db = alk_place && !recon_on && !handoff_on;
  // The placement-report checks below keep their 1.11 meaning: placing for
  // -alkylation_out alone does not satisfy them (1.12 D #3g).
  const bool place_reports = place_on && !alkylation_only_db;
  // Feedback 422372a2 / 1.21 (C6): -recon_fasta <name>, a shipped proteome as
  // the database of -recon_out (before -fasta). The hand-off outputs name
  // their database to the engine and still need a FASTA file.
  const std::string recon_prot = reconShipped_();
  const bool recon_prot_on = !recon_prot.empty() && recon_on && !handoff_on;
  if (!recon_prot.empty() && !recon_prot_on)
    OPENMS_LOG_WARN << "-recon_fasta " << recon_prot << " is ignored: "
                    << (!recon_on ? "a shipped proteome is only read with -recon_out."
                        : "-shortlist_out, -fasta_out and -search_config_out need a FASTA file.")
                    << std::endl;
  if (!delta_out.empty() && !place_reports)
  {
    OPENMS_LOG_ERROR << "-delta_out requires -recon_out, -shortlist_out, -fasta_out or -search_config_out (the "
                        "histogram is aggregated over their placements)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!delta_spectra_out.empty() && delta_out.empty())
  {
    OPENMS_LOG_ERROR << "-delta_spectra_out requires -delta_out (it lists that table's samples)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  const bool recon_loc = getFlag_("recon_localize");
  if (recon_loc && !place_reports)
  {
    OPENMS_LOG_ERROR << "-recon_localize requires -recon_out (it adds columns "
                        "to the reconciliations)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // -recon_loc_detail (F5): the site-determining evidence and every tied
  // site of each localized gap, and (F5 follow-up) the peptide's start in
  // its protein: three columns after loc_ties.
  const bool recon_loc_detail = getFlag_("recon_loc_detail");
  if (recon_loc_detail && !recon_loc)
  {
    OPENMS_LOG_ERROR << "-recon_loc_detail requires -recon_localize (it adds "
                        "columns to its localization)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // -recon_loc_neutral_loss (F5 follow-up): a phosphorylation gap's shifted
  // ions also count after the H3PO4 loss, on S and T sites.
  const bool recon_loc_nl = getFlag_("recon_loc_neutral_loss");
  if (recon_loc_nl && !recon_loc)
  {
    OPENMS_LOG_ERROR << "-recon_loc_neutral_loss requires -recon_localize (it changes "
                        "its localization)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  const std::string recon_id_out = getStringOption_("recon_id_out");
  const bool recon_ids_on = !recon_id_out.empty();
  if (recon_ids_on && !recon_on)
  {
    OPENMS_LOG_ERROR << "-recon_id_out requires -recon_out (it writes the same "
                        "placements as identifications)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // #5 checks: a database to place on, the template only for Comet.
  const std::string search_engine = getStringOption_("search_engine");
  if (handoff_on && reconFasta_().empty() && fasta.empty())
  {
    OPENMS_LOG_ERROR << "-" << (!shortlist_out.empty() ? "shortlist_out" : !fasta_out.empty() ? "fasta_out" : "search_config_out")
                     << " needs a database: give -recon_fasta (or -fasta)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!getStringOption_("search_config_template").empty() && search_engine != "comet")
  {
    OPENMS_LOG_ERROR << "-search_config_template is a `comet -p` parameter file; it needs -search_engine comet "
                        "(a Sage or MSFragger configuration is written complete)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // The shortlist settings; the preset's values (set at the start of main_)
  // replace the values the user did not give. The help of the two -recon_*
  // options is frozen (1.11 interface, baseline_identity_test).
  FASTag::Shortlist::Settings sl_settings;
  sl_settings.gapped = stringOption_("shortlist_gapped") == "on";
  sl_settings.max_evalue = doubleOption_("shortlist_max_evalue");
  const int recon_min_length = intOption_("recon_min_length");
  const int recon_mc = intOption_("recon_missed_cleavages");
  sl_settings.min_spectra = static_cast<std::uint64_t>(intOption_("shortlist_min_spectra"));
  {
    const std::string pm = getStringOption_("shortlist_parsimony");
    sl_settings.parsimony = pm == "subset" ? FASTag::Shortlist::Parsimony::SUBSET
                          : pm == "greedy" ? FASTag::Shortlist::Parsimony::GREEDY
                                           : FASTag::Shortlist::Parsimony::NONE;
  }
  sl_settings.top = static_cast<std::size_t>(getIntOption_("shortlist_top"));
  const StringList sl_affix_option = getStringList_("shortlist_decoy_affix");
  std::vector<std::string> sl_affixes;
  for (const std::string& a : sl_affix_option)
    if (!a.empty()) sl_affixes.push_back(a);
  // 1.13 item 20: protease-aware placement for the hand-off outputs.
  const std::string sl_protease = getStringOption_("shortlist_protease");
  const bool sl_nontryptic = handoff_on && sl_protease != "trypsin";
  FASTag::Cleavage::Specificity sl_spec = FASTag::Cleavage::Specificity::FULL;
  FASTag::Cleavage::parseSpecificity(getStringOption_("shortlist_specificity"), sl_spec);
  if (sl_nontryptic && sl_settings.gapped)
  {
    OPENMS_LOG_WARN << "-shortlist_gapped is ignored with -shortlist_protease " << sl_protease
                    << ": windows found by flank mass have no mismatched flank." << std::endl;
    sl_settings.gapped = false;
  }
  if (!handoff_on && optionNonDefault_("shortlist_force"))
  {
    OPENMS_LOG_WARN << "-shortlist_force is only read for -fasta_out or -search_config_out; it is ignored here." << std::endl;
  }
  if (!shortlist_on && std::vector<std::string>(sl_affix_option.begin(), sl_affix_option.end())
                           != FASTag::Shortlist::defaultDecoyAffixes())
  {
    OPENMS_LOG_WARN << "-shortlist_decoy_affix is only read for -shortlist_out or -fasta_out; it is ignored here." << std::endl;
  }
  // TOPPBase lets an extension OpenMS does not know (ids.mzIdentML) through.
  if (recon_ids_on)
  {
    const FileTypes::Type t = FileHandler::getTypeByFileName(recon_id_out);
    if (t != FileTypes::IDXML && t != FileTypes::MZIDENTML && t != FileTypes::MZTAB)
    {
      OPENMS_LOG_ERROR << "-recon_id_out '" << recon_id_out << "': the extension picks the "
                          "format; use .idXML, .mzid or .mzTab." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
  }
  // -usi_collection: "mzspec:<collection>:<run>:" once; empty = no usi column.
  std::string usi_prefix;
  if (const std::string coll = getStringOption_("usi_collection"); !coll.empty())
  {
    if (!FASTag::isUsiCollection(coll))
    {
      OPENMS_LOG_ERROR << "-usi_collection '" << coll << "' is not a USI collection "
                          "identifier: give the dataset's PXDnnnnnn (or MSVnnnnnnnnn, "
                          "RPXDnnnnnn, RMSVnnnnnnnnn, PXLnnnnnn), or USI000000 while it "
                          "has none." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    // The input is .mzML, .mzpeak, .mgf or a Bruker .d / .d.zip (refused
    // otherwise below), so the last dot starts the extension, and a Bruker
    // run is named without ".d" or ".d.zip" (as its conversions are). Except
    // for MGF, whose run keeps it: USI 1.0 lets the msRun carry the
    // extension, and an MGF index points into the peak list, not into the
    // raw run it came from.
    const std::string file = File::basename(in_name);
    const bool mgf_run = FileHandler::getTypeByFileName(in_name) == FileTypes::MGF
                         && !FileNameUtils::hasCompressionSuffix(in_name);
    const std::string run = FASTag::Bruker::isBrukerPath(in) ? FASTag::Bruker::runName(in)
                            : mgf_run ? file : file.substr(0, file.rfind('.'));
    // USI 1.0 3.6.1: a run starting with '[' reads as a [subFolder] prefix.
    if (run.empty() || run[0] == '[')
    {
      OPENMS_LOG_ERROR << "-usi_collection: the run name '" << run << "' (the input "
                          "file name without extension) cannot be written into a USI: "
                          "it is empty or starts with '['. Rename the input." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    usi_prefix = "mzspec:" + coll + ":" + run + ":";
  }
  // -recon_id_out: the fixed modifications its peptides carry and the search
  // settings its run reports, filled with the reconciliation index below.
  ModifiedPeptideGenerator::MapToResidueType id_fixed;
  ProteinIdentification::SearchParameters id_params;
  FASTag::ProteomeIndex pindex;
  FASTag::TagReconciler recon(p.frag_tol, p.tol_ppm, both_orientations);
  // The database the index is built from (-recon_fasta, else -fasta), kept
  // for readers that stream it again; empty without placement.
  std::string recon_db;
  // #5: per database entry its accession, length, decoy flag and canonical
  // duplicate; the background to append; the residue composition of the
  // database for the protease check's background.
  std::vector<FASTag::Shortlist::ProteinInfo> sl_proteins;
  std::vector<FASTAFile::FASTAEntry> sl_background;
  std::vector<std::uint32_t> sl_bg_twins;  // database entries the background duplicates
  std::array<std::uint64_t, FASTag::Digest::NUM_AA> sl_db_residues{};
  std::size_t sl_decoys = 0;
  // 1.13 #18: entries starting with the MSFragger decoy prefix (MSFragger
  // generates no decoys; without -fasta_out the database must hold them).
  std::size_t sl_prefix_decoys = 0;
  const bool msfragger_on = !search_config_out.empty() && getStringOption_("search_engine") == "msfragger";
  const std::string msfragger_prefix =
      getStringOption_("search_decoy_prefix").empty() ? std::string("rev_") : getStringOption_("search_decoy_prefix");
  // #3g: where -alkylation_out's placements come from (its report says).
  std::string alk_db_source, alk_db;
  // 1.13 (#24): a shipped proteome's manifest row (entries 0 = no manifest).
  FASTag::Alkylation::ShippedProteome alk_shipped;
  std::string alk_manifest;
  // The shipped proteome @p name (human, mouse, yeast, ecoli) in @p path, its
  // manifest row in alk_shipped; @p who starts each message, @p alt is the
  // advice when it is missing. EXECUTION_OK when found.
  const auto findShipped = [&](const std::string& name, const char* who, const char* alt, std::string& path) -> ExitCodes
  {
    const std::string dir = alkylationDir_();
    path = dir.empty() ? std::string() : dir + "/" + name + ".fasta.gz";
    // 1.13 (#24): the shipped directory's proteomes.tsv names each file and
    // records its UniProt release, entries and sha256. A directory without
    // it (a FASTAG_ALKYLATION_DIR of one's own) is read as in 1.12.
    const std::string manifest = dir.empty() ? std::string() : dir + "/proteomes.tsv";
    if (!manifest.empty() && File::exists(manifest))
    {
      std::ifstream mf(manifest.c_str(), std::ios::binary);
      const std::string mtext((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
      if (!mf.good() && !mf.eof())
      {
        OPENMS_LOG_ERROR << who << ": cannot read '" << manifest << "'." << std::endl;
        return INPUT_FILE_NOT_READABLE;
      }
      if (!FASTag::Alkylation::findShippedProteome(mtext, name, alk_shipped))
      {
        OPENMS_LOG_ERROR << who << ": '" << manifest << "' has no valid row for the " << name
                         << " proteome (columns name, proteome, taxon, release, release_date, entries, "
                            "sha256, fasta_sha256, file; one row per name)." << std::endl;
        return INPUT_FILE_CORRUPT;
      }
      path = dir + "/" + alk_shipped.file;
      alk_manifest = manifest;
    }
    if (path.empty() || !File::exists(path))
    {
      // Where it was looked for: the folder beside the digest data, or
      // beside each place the digest data is looked for.
      std::vector<std::string> alk_cands;
      const std::string dd = digestDir_();
      for (const std::string& c : dd.empty() ? digestCandidates_() : std::vector<std::string>{dd})
        alk_cands.push_back(alkylationSibling_(c));
      OPENMS_LOG_ERROR << who << ": no shipped " << name << " proteome found ("
                       << searchedFor_("FASTAG_ALKYLATION_DIR", dir, alk_cands) << "). Give " << alt
                       << ", or use an installed FASTag "
                          "(cmake --install puts the proteomes in <prefix>/share/FASTag/alkylation), or set "
                          "FASTAG_ALKYLATION_DIR to a folder that holds "
                       << name << ".fasta.gz (data/alkylation in the FASTag sources)." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    return EXECUTION_OK;
  };
  // -recon_fasta <name>: the file -recon_out places on.
  std::string recon_prot_path;
  if (recon_prot_on)
  {
    const ExitCodes rc = findShipped(recon_prot, ("-recon_fasta " + recon_prot).c_str(), "-recon_fasta <fasta>", recon_prot_path);
    if (rc != EXECUTION_OK) return rc;
  }
  if (alk_place)
  {
    const std::string prot = alk_prot_opt;
    if (recon_prot_on)
    {
      if (optionNonDefault_("alkylation_proteome"))
        OPENMS_LOG_WARN << "-alkylation_proteome is ignored: -alkylation_out reads the placements on "
                           "-recon_fasta " << recon_prot << "." << std::endl;
      alk_db_source = "bundled:" + recon_prot;
    }
    else if (!reconFasta_().empty() || !alkylation_only_db)
    {
      if (optionNonDefault_("alkylation_proteome"))
        OPENMS_LOG_WARN << "-alkylation_proteome is ignored: -alkylation_out reads the placements on "
                        << (reconFasta_().empty() ? "-fasta" : "-recon_fasta") << "." << std::endl;
      alk_db_source = reconFasta_().empty() ? "fasta" : "recon_fasta";
    }
    else if (prot.empty() || prot == "auto")
    {
      // feedback 202dbcf4: auto with -fasta places on -fasta (the run's own
      // database); auto without any database places nothing (alk_place).
      alk_db = fasta;
      alk_db_source = "fasta";
    }
    else
    {
      const bool named = prot == "human" || prot == "mouse" || prot == "yeast" || prot == "ecoli";
      if (named)
      {
        std::string path;
        const ExitCodes rc = findShipped(prot, "-alkylation_out", "-alkylation_proteome <fasta> or -recon_fasta", path);
        if (rc != EXECUTION_OK) return rc;
        alk_db = path;
        alk_db_source = "bundled:" + prot;
      }
      else if (File::exists(prot) && !File::isDirectory(prot))
      {
        alk_db = prot;
        alk_db_source = "proteome";
      }
      else
      {
        OPENMS_LOG_ERROR << "-alkylation_proteome '" << prot << "' is neither auto, human, mouse, yeast, ecoli "
                            "nor a readable FASTA file. auto (the default) needs no database." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
    }
  }
  // The reconciler's minimum tag length (-recon_min_length, else derived
  // from the database); 0 when nothing places.
  int recon_min_len = 0;
  if (place_on)
  {
    recon_db = reconFasta_();
    if (recon_db.empty()) recon_db = recon_prot_on ? recon_prot_path : alkylation_only_db ? alk_db : fasta;
    if (recon_db.empty())
    {
      OPENMS_LOG_ERROR << "-recon_out needs a database: give -recon_fasta "
                          "(a FASTA file, or human, mouse, yeast or ecoli for a shipped proteome) or -fasta." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    std::vector<FASTAFile::FASTAEntry> rentries;
    // #3g: the shipped proteomes are gzip-compressed, which FASTAFile cannot read.
    // 1.13 (#24): of a shipped proteome also the sha256 of the FASTA text read.
    std::string alk_fasta_sha;
    // A shipped proteome (gzip-compressed): -alkylation_proteome's or -recon_fasta's.
    const bool shipped_db = alkylation_only_db || recon_prot_on;
    const char* shipped_who = recon_prot_on ? "-recon_fasta" : "-alkylation_out";
    const char* shipped_alt = recon_prot_on ? "-recon_fasta <fasta>" : "-alkylation_proteome <fasta>";
    if (shipped_db)
      FASTag::Alkylation::loadFasta(recon_db, rentries, alk_shipped.entries > 0 ? &alk_fasta_sha : nullptr);
    else FASTAFile().load(recon_db, rentries);
    // 1.13 (#24): a shipped proteome must be the FASTA its manifest records,
    // byte for byte (the report's database_release states that sha256), and
    // hold its entries; otherwise the file is truncated, edited or replaced.
    if (shipped_db && alk_shipped.entries > 0 && alk_fasta_sha != alk_shipped.fasta_sha256)
    {
      OPENMS_LOG_ERROR << shipped_who << ": the shipped " << alk_shipped.name << " proteome '" << recon_db
                       << "' reads as a FASTA with sha256 " << alk_fasta_sha << ", its proteomes.tsv records "
                       << alk_shipped.fasta_sha256 << " (UniProt " << alk_shipped.release
                       << "); the file is damaged or was replaced. Reinstall FASTag, or give "
                       << shipped_alt << "." << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    if (shipped_db && alk_shipped.entries > 0 && rentries.size() != alk_shipped.entries)
    {
      OPENMS_LOG_ERROR << shipped_who << ": the shipped " << alk_shipped.name << " proteome '" << recon_db
                       << "' holds " << rentries.size() << " entries, its proteomes.tsv records "
                       << alk_shipped.entries << " (UniProt " << alk_shipped.release
                       << "); the file is damaged or was replaced. Reinstall FASTag, or give "
                       << shipped_alt << "." << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    pindex.build(rentries, fixed_deltas, iso_tol, indexPartLimit_());
    if (handoff_on)
    {
      // Decoys by accession, per entry; duplicates by identifier and
      // sequence. Both aligned with the index ordinals (database order).
      const FASTag::Shortlist::DuplicateCheck dup = FASTag::Shortlist::checkDuplicates(rentries);
      if (!dup.conflict.empty())
      {
        OPENMS_LOG_ERROR << "'" << recon_db << "': the identifier '" << dup.conflict
                         << "' names two different sequences; the shortlist selects proteins by entry and "
                            "cannot tell which one is meant. Make the identifiers unique." << std::endl;
        return INPUT_FILE_CORRUPT;
      }
      if (dup.identical > 0)
        OPENMS_LOG_INFO << "Shortlist: " << dup.identical << " identical duplicate entries in '" << recon_db
                        << "' counted as their first entry." << std::endl;
      sl_proteins.resize(rentries.size());
      for (std::size_t i = 0; i < rentries.size(); ++i)
      {
        FASTag::Shortlist::ProteinInfo& pi = sl_proteins[i];
        pi.accession = rentries[i].identifier;
        pi.length = pindex.proteinLength(static_cast<uint32_t>(i));
        pi.decoy = FASTag::Shortlist::isDecoy(pi.accession, sl_affixes);
        pi.canonical = dup.canonical[i];
        if (msfragger_on && pi.accession.compare(0, msfragger_prefix.size(), msfragger_prefix) == 0) ++sl_prefix_decoys;
        if (pi.decoy) ++sl_decoys;
        else FASTag::Digest::addResidues(rentries[i].sequence, sl_db_residues);
      }
      // DecoyHelper's whole-database heuristic only to say what the input is.
      FASTAContainer<TFI_Vector> whole(rentries);
      const DecoyHelper::Result dh = DecoyHelper::findDecoyString(whole, true);
      if (sl_decoys > 0)
        OPENMS_LOG_WARN << "'" << recon_db << "' holds " << sl_decoys << " decoy entries"
                        << (dh.success ? " (a target-decoy database)" : "")
                        << "; they never enter the shortlist or -fasta_out." << std::endl;
      // release-3: on a database without decoys the heuristic can succeed with an empty affix; say nothing then.
      if (dh.success && !dh.name.empty() && !FASTag::Shortlist::isDecoy(dh.is_prefix ? dh.name + "x" : "x" + dh.name, sl_affixes))
        OPENMS_LOG_WARN << "'" << recon_db << "' looks like a target-decoy database with the decoy "
                        << (dh.is_prefix ? "prefix '" : "suffix '") << dh.name
                        << "', which -shortlist_decoy_affix does not list; add it there, or its decoys "
                           "count as targets." << std::endl;
      const std::string bg_path = getStringOption_("shortlist_background");
      if (!bg_path.empty() && !fasta_out.empty())
      {
        std::vector<FASTAFile::FASTAEntry> bg;
        FASTAFile().load(bg_path, bg);
        std::size_t bg_decoys = 0, bg_dup = 0;
        const std::string conflict =
            FASTag::Shortlist::selectBackground(rentries, bg, sl_affixes, sl_background, &bg_decoys, &bg_dup,
                                                &sl_bg_twins);
        if (!conflict.empty())
        {
          OPENMS_LOG_ERROR << "-shortlist_background '" << bg_path << "': the identifier '" << conflict
                           << "' names a different sequence than in '" << recon_db
                           << "' (or than an earlier background entry). Make the identifiers unique." << std::endl;
          return INPUT_FILE_CORRUPT;
        }
        OPENMS_LOG_INFO << "Shortlist background: " << sl_background.size() << " entries from '" << bg_path << "'"
                        << (bg_decoys ? ", " + std::to_string(bg_decoys) + " decoys left out" : std::string())
                        << (bg_dup ? ", " + std::to_string(bg_dup) + " already in the database (kept through it)"
                                  : std::string())
                        << std::endl;
      }
    }
    int rmin = recon_min_length;
    if (rmin == 0) rmin = pindex.autoMinLen();
    recon_min_len = rmin;
    recon.attach(&pindex, recon_mc, rmin);
    std::vector<FASTag::ModCandidate> cands;
    for (const auto& m : p.mods)
      if (m.variable) cands.push_back({m.name, m.delta, std::string(1, m.residue)});
    recon.setModCandidates(std::move(cands));
    recon.setFixedTermMods(fixed_term_n, fixed_term_c);
    recon.setRecordTied(recon_loc_detail);  // F5: loc_sites only when written
    // F5 follow-up: Phospho (Unimod 21, HO3P) and its H3PO4 loss.
    if (recon_loc_nl) recon.setNeutralLoss(79.966331, 97.976896, "ST");
    recon.setSubstitutionTolerance(FASTag::Cli::Fixed::RECON_SUB_TOLERANCE, /*ppm=*/true);
    if (recon_ids_on)
    {
      // The modifications the index was built with: residue ones only. A
      // terminal one is not in the window masses, so its mass is part of the
      // gap and must not also be on the peptide.
      id_params.db = recon_db;
      id_params.fixed_modifications = fixed_mods;
      id_params.variable_modifications = variable_mods;
      id_params.missed_cleavages = static_cast<UInt>(recon_mc);
      id_params.fragment_mass_tolerance = p.frag_tol;
      id_params.fragment_mass_tolerance_ppm = p.tol_ppm;
      id_params.digestion_enzyme = *ProteaseDB::getInstance()->getEnzyme("Trypsin");  // ProteomeIndex's rule
      id_fixed = ModifiedPeptideGenerator::getModifications(id_params.fixed_modifications);
    }
    OPENMS_LOG_INFO << "Recon index: " << pindex.proteinCount() << " proteins, "
                    << pindex.residueCount() << " residues"
                    << (pindex.partCount() > 1 ? " in " + std::to_string(pindex.partCount()) + " parts" : std::string())
                    << ", " << pindex.collapseRuleCount() << " isobaric rules; min tag length "
                    << rmin
                    << (recon_min_length == 0 ? " (derived)"
                        : preset_.count("recon_min_length") ? " (preset " + getStringOption_("preset") + ")"
                                                            : std::string(" (set)"))
                    << std::endl;
    // 1.24 (D. Tabb's report): decoys in the placement database, without a
    // hand-off (which says so itself). Their residues count toward the
    // derived floor, and tags place on them as on targets. Log text only.
    if (!handoff_on)
    {
      std::size_t n_decoy = 0, decoy_residues = 0;
      for (std::size_t i = 0; i < rentries.size(); ++i)
        if (FASTag::Shortlist::isDecoy(rentries[i].identifier, sl_affixes))
        {
          ++n_decoy;
          decoy_residues += pindex.residueCountOf(static_cast<uint32_t>(i));
        }
      if (n_decoy > 0)
      {
        const int with = pindex.autoMinLen();
        const int without = FASTag::autoMinFilterLen(pindex.residueCount() - decoy_residues, true);
        OPENMS_LOG_WARN << "'" << recon_db << "' holds " << n_decoy << " decoy entries (by -shortlist_decoy_affix); "
                        << "tags place on them as on targets (-recon_out, -delta_out and the reports built "
                           "on them). Derived from the database size, the shortest placed tag is "
                        << with << " residues with the decoys and " << without << " without them"
                        << (recon_min_length == 0 ? std::string()
                                                  : "; this run places from " + std::to_string(rmin) +
                                                        " (-recon_min_length)")
                        << ". Give a target-only FASTA to place on targets alone." << std::endl;
      }
    }
    // A large database raises the derived floor above 8 (decoys or not):
    // fewer tags are long enough to place.
    if (recon_min_length == 0 && rmin > 8)
    {
      // autoMinFilterLen() steps to k + 1 above 14.7^k / 40 residues: 9 above 54.5 M, 10 above 801.3 M.
      const auto step = [](int k) { return std::round(std::pow(FASTag::EFF_ALPHABET, k) / 40.0 / 1e5) / 10.0; };
      OPENMS_LOG_WARN << "'" << recon_db << "' holds " << pindex.residueCount() << " residues, so the shortest "
                      << "placed tag is derived as " << rmin << " residues (8 up to " << step(8)
                      << " M residues, 9 up to " << step(9) << " M, 10 above): only tags of " << rmin
                      << " or more residues place, and fewer spectra place than on a smaller database. "
                         "-recon_min_length sets the floor; a shorter one lets more tags place by chance."
                      << std::endl;
    }
    // 1.13 (#24): a run whose tags cannot reach that length places nothing,
    // and -alkylation_out cannot call (the default -tag_length 3 on a
    // shipped proteome, which needs 7 or 8).
    if (alk_place && max_len < rmin)
      OPENMS_LOG_WARN << "-alkylation_out: tags place on '" << recon_db << "' from " << rmin
                      << " residues, but this run's longest tag has " << max_len
                      << " (seed length + 2 x -extension); no tag will place and the placements will make no call "
                         "(the call comes from the tags alone). Give -tag_length " << rmin << " or more." << std::endl;
    if (recon_prot_on && max_len < rmin)
      OPENMS_LOG_WARN << "-recon_fasta " << recon_prot << ": tags place on the shipped " << recon_prot << " proteome from " << rmin
                      << " residues, but this run's longest tag has " << max_len
                      << " (seed length + 2 x -extension); no tag will place. Raise -extension or -tag_length."
                      << std::endl;
  }

  // ---- phase 2: report setup ---------------------------------------------

  // -digest_out, -label_out, -massgap_out: their tables are read here, so a
  // bad one is refused before any tagging.
  namespace FD = FASTag::Digest;
  const std::string digest_out = getStringOption_("digest_out");
  const std::string label_out = getStringOption_("label_out");
  const std::string massgap_out = getStringOption_("massgap_out");
  const bool digest_on = !digest_out.empty();
  const bool label_on = !label_out.empty();
  // Tag-end counting in the loop (PerThread::digest) feeds every report that
  // reads tag ends: one term per reader, each cluster at its anchor.
  const auto needCounting = [&]() {
    return digest_on || label_on
        // ---- 1.12 A: tag-end counting readers ----
        || handoff_on  // #5 protease check
        // ---- 1.12 D: tag-end counting readers ----
        // -qc_out (qc_version 3): the label mass decides the isobaric kit; (6) the tag-end K/R share.
        || !getStringOption_("qc_out").empty()
        ;
  };
  const bool count_on = needCounting();
  const bool massgap_on = !massgap_out.empty();
  // gap_needed: the mass-gap tables are loaded and the histogram rows are
  // kept as gaps (GapRow), for -massgap_out and every other gap reader.
  const bool gap_needed = massgap_on
      // ---- 1.12 A: mass-gap readers ----
      ;
  // delta_on: one delta sample per spectrum is taken and binned.
  const bool delta_on = !delta_out.empty() || gap_needed;
  // 1.16 mass-shift survey: -delta_out's site and name columns. The
  // selected sample's gap is localized (if -recon_localize did not) and
  // classed; each row is named from Unimod (ModificationsDB) and PSI-MOD
  // (the OBO file read with its own specificity, ShiftSurvey.h).
  const bool delta_sites = !delta_out.empty();
  const bool delta_per_spectrum = !delta_spectra_out.empty();
  const int64_t delta_group_bins = static_cast<int64_t>(std::llround(FASTag::Cli::Fixed::DELTA_GROUP / 0.0005));
  std::vector<FASTag::ShiftSurvey::Entry> survey_unimod, survey_psimod;
  std::vector<FASTag::ShiftSurvey::FixedMod> survey_fixed;
  const double survey_tol = FASTag::Cli::Fixed::DELTA_NAME_TOLERANCE;
  const bool survey_ppm = true;
  // 1.16b survey rules (README "Mass-shift survey"): the sample's
  // localization model and evidence threshold, the null, the isobar classes
  // and the count table. (1.21: -delta_select consensus, -delta_loc_model
  // count and -delta_isotope_flank any were removed: the sample is min_delta,
  // the isotope reading needs the precursor-derived flank.)
  const FASTag::LocModel delta_loc_model =
      getStringOption_("delta_loc_model") == "unique" ? FASTag::LocModel::UNIQUE : FASTag::LocModel::STRICT;
  const int delta_loc_min_evidence = getIntOption_("delta_loc_min_evidence");
  const double delta_loc_null = getDoubleOption_("delta_loc_null");
  const double delta_isobar_tol = FASTag::Cli::Fixed::DELTA_ISOBAR_TOLERANCE;
  const std::string delta_counts_out = getStringOption_("delta_counts_out");
  if (!delta_counts_out.empty() && delta_out.empty())
  {
    OPENMS_LOG_ERROR << "-delta_counts_out requires -delta_out (it counts that table's samples)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (delta_sites)
  {
    std::string err;
    survey_unimod = FASTag::ShiftSurvey::unimodEntries("CHEMISTRY/unimod.xml", &err);
    if (!err.empty())
      OPENMS_LOG_WARN << "-delta_out: Unimod not read (" << err << "); the unimod column stays empty."
                      << std::endl;
    err.clear();
    survey_psimod = FASTag::ShiftSurvey::psimodEntries("CHEMISTRY/PSI-MOD.obo", &err);
    if (!err.empty())
      OPENMS_LOG_WARN << "-delta_out: PSI-MOD not read (" << err << "); the psimod column stays empty."
                      << std::endl;
    for (const auto& m : p.mods)
      if (!m.variable) survey_fixed.push_back({m.residue, m.delta, m.name});
  }
  if (massgap_on && !place_reports)
  {
    OPENMS_LOG_ERROR << "-massgap_out requires -recon_out, -shortlist_out, -fasta_out or -search_config_out (the "
                        "gaps are those of their placements, as in -delta_out)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  FD::DigestSettings digest_settings;
  digest_settings.window = FASTag::Cli::Fixed::DIGEST_WINDOW;
  digest_settings.tag_min = FASTag::Cli::Fixed::DIGEST_TAG_MIN;
  digest_settings.background_share = FASTag::Cli::Fixed::DIGEST_BACKGROUND_SHARE;
  digest_settings.silac_min = FASTag::Cli::Fixed::DIGEST_SILAC_MIN;
  // The SILAC v6 candidate (development only, not an option): FASTAG_LABEL_FORMAT=5 with -label_out appends the
  // tag-end SILAC rows (route, silac2) and the MS1-pair rows (ms1pair, silac5) after label_call. -label_format
  // (formats 2-4) was removed in 1.21 after failed held-out tests; format 5 has had none (doc/DESIGN-digest.md).
  if (const char* lf = std::getenv("FASTAG_LABEL_FORMAT"); lf && *lf)
  {
    if (std::string(lf) == "5") digest_settings.label_format = label_on ? 5 : 1;
    else OPENMS_LOG_WARN << "FASTAG_LABEL_FORMAT=" << lf << " is ignored: only 5 (the SILAC v6 candidate) is known." << std::endl;
    if (!label_on && std::string(lf) == "5")
      OPENMS_LOG_WARN << "FASTAG_LABEL_FORMAT=5 is ignored without -label_out." << std::endl;
  }
  const bool silac3_on = digest_settings.label_format == 5;  // the MS1 pass (SilacPairs)
  FASTag::SilacPairs::Settings s3_settings;
  if (silac3_on)
  {
    auto& st = s3_settings;
    st.keep_candidates = std::getenv("FASTAG_SILAC3_DUMP") != nullptr;
    st.infer_charge = st.split_pro = st.heavy_ms1 = true;
    FASTag::SilacPairs::setV7(st);
    if (const char* overrides = std::getenv("FASTAG_SILAC3_SET"); overrides && *overrides)
    {
      std::stringstream assignments(overrides);
      std::set<std::string> seen;
      std::string assignment;
      bool valid = std::string_view(overrides).back() != ',';
      while (valid && std::getline(assignments, assignment, ','))
      {
        const auto eq = assignment.find('=');
        const std::string key = assignment.substr(0, eq);
        if (eq == std::string::npos || !seen.insert(key).second) { valid = false; break; }
        std::istringstream input(assignment.substr(eq + 1));
        input.imbue(std::locale::classic());
        double value = 0;
        if (!(input >> std::noskipws >> value) || !input.eof() || !std::isfinite(value))
        {
          valid = false;
          break;
        }
        auto assign = [value](auto& field, double min, double max)
        {
          using T = std::remove_reference_t<decltype(field)>;
          if (value < min || value > max) return false;
          if constexpr (std::is_integral_v<T>)
          {
            if (std::trunc(value) != value ||
                value >= std::ldexp(1.0, std::numeric_limits<T>::digits)) return false;
          }
          field = static_cast<T>(value);
          return true;
        };
        if (key == "z_min") valid = assign(st.z_min, 1, 100);
        else if (key == "ppm") valid = assign(st.ppm, 0, 1e9);
        else if (key == "rt_window") valid = assign(st.rt_window, 0, 1e9);
        else if (key == "im_window") valid = assign(st.im_window, 0, 1e9);
        else if (key == "decoy_offset") valid = assign(st.decoy_offset, 0, 1e9);
        else if (key == "cos_min") valid = assign(st.cos_min, 0, 1);
        else if (key == "corr_min") valid = assign(st.corr_min, -1, 1);
        else if (key == "scans_min") valid = assign(st.scans_min, 1, 1e6);
        else if (key == "tail_factor") valid = assign(st.tail_factor, 0, 1e9);
        else if (key == "pre_max") valid = assign(st.pre_max, 0, 1);
        else if (key == "peak_ratio") valid = assign(st.peak_ratio, 0, 1e9);
        else if (key == "crosstalk_da") valid = assign(st.crosstalk_da, 0, 1e9);
        else if (key == "pairs_min") valid = assign(st.pairs_min, 0, 1e9);
        else if (key == "decoy_ratio") valid = assign(st.decoy_ratio, 0, 1e9);
        else if (key == "rate_min") valid = assign(st.rate_min, 0, 1);
        else if (key == "ends_min") valid = assign(st.ends_min, 0, 1e9);
        else if (key == "ends_agree_min") valid = assign(st.ends_agree_min, 0, 1);
        else if (key == "y1_min") valid = assign(st.y1_min, 0, 1e9);
        else if (key == "y1_confirm_min") valid = assign(st.y1_confirm_min, 0, 1);
        else if (key == "centroid_ppm") valid = assign(st.centroid_ppm, 0, 1e9);
        else if (key == "enr_min") valid = assign(st.enr_min, 0, 1e9);
        else if (key == "enr_max") valid = assign(st.enr_max, 0, 1e9);
        else if (key == "enr_share_min") valid = assign(st.enr_share_min, 0, 1);
        else if (key == "he_min") valid = assign(st.he_min, 0, 1e9);
        else if (key == "shift_tol") valid = assign(st.shift_tol, 0, 1);
        else if (key == "y1_hires_only") valid = assign(st.y1_hires_only, 0, 1);
        else if (key == "y1_both_confirms") valid = assign(st.y1_both_confirms, 0, 1);
        else valid = false;
      }
      if (!valid || st.enr_min > st.enr_max || st.ppm <= 0 || st.centroid_ppm <= 0 ||
          st.rt_window <= 0 || st.decoy_offset <= 0)
      {
        OPENMS_LOG_ERROR << "Invalid FASTAG_SILAC3_SET: expected unique, recognized key=value settings in range." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
    }
  }
  digest_settings.low_resolution = !p.tol_ppm;
  FD::ModelTable protease_models;
  const std::string digest_models = getStringOption_("digest_models");
  // #9: -pick_profile (validated by its valid strings).
  FASTag::Centroid::Mode pick_mode = FASTag::Centroid::Mode::LEGACY;
  FASTag::Centroid::parseMode(getStringOption_("pick_profile"), pick_mode);
  // Report options set without the report that reads them: ignored, so say so.
  // Defaults are compared against the registered ones, never repeated here.
  // One row per option: {option, the report or switch that reads it,
  // whether that reader is on}. Rows warn in table order. Each 1.12 cluster
  // adds its rows at its own anchor.
  {
    struct IgnoredOption
    {
      const char* option;
      const char* reader;
      bool read;
    };
    const bool glyco_flag = glycoOn_();
    const bool qc_psm_read =
        qc_only || (!qc_out.empty() && !FASTag::MzQC::isMzQCPath(qc_out));
    // -taxdb and -species_out together switch species detection on, so
    // either one alone does nothing.
    const IgnoredOption ignored[] = {
        {"digest_models", "-digest_out", digest_on},
        // 1.20.1 (G6): the estimate is a row of the TSV report; an .mzQC -qc_out has none.
        {"qc_psm_calibration", "-qc_out with a .tsv report (an .mzQC report has no PSM estimate)", qc_psm_read},
        // 1.20.1 (G9)
        {"fragment_tolerance_itms", "the per-analyser tolerance (not -uniform_tolerance)", by_analyzer},
        {"glyco_min_fraction", "-glyco_out", glyco_flag},
        {"taxdb", "-species_out", want_species},
        {"taxonomy_nodes", "-species_out", want_species},
        {"taxonomy_names", "-species_out", want_species},
        {"species_rank", "-species_out", want_species},
        {"species_min_length", "-species_out", want_species},
        {"species_use_gapped", "-species_out", want_species},
        {"species_deconvolve", "-species_out", want_species},
        // ---- 1.12 E: ignored-option warnings ----
        {"acquisition_probe_spectra", "-acquisition_check refuse or warn",
         getStringOption_("acquisition_check") != "off"},
        {"ion_series_hybrid", "-ion_series auto", getStringOption_("ion_series") == "auto"},
        {"charge_min", "-unknown_charge enumerate or -check_header_charge",
         hyp_param.mode != FASTag::Hyp::ChargeMode::ASSUME2 || hdr_check_on},
        {"charge_max", "-unknown_charge enumerate or -check_header_charge",
         hyp_param.mode != FASTag::Hyp::ChargeMode::ASSUME2 || hdr_check_on},
        {"check_header_out", "-check_header_charge warn or both", hdr_check_on},
        // ---- 1.12 A: ignored-option warnings ----
        {"shortlist_background", "-fasta_out", !fasta_out.empty()},
        {"shortlist_max_evalue", "-shortlist_out or -fasta_out", shortlist_on},
        {"shortlist_min_spectra", "-shortlist_out or -fasta_out", shortlist_on},
        {"shortlist_gapped", "-shortlist_out or -fasta_out", shortlist_on},
        {"shortlist_parsimony", "-shortlist_out or -fasta_out", shortlist_on},
        {"shortlist_top", "-shortlist_out or -fasta_out", shortlist_on},
        {"shortlist_protease", "-shortlist_out, -fasta_out or -search_config_out", handoff_on},
        {"shortlist_specificity", "-shortlist_protease other than trypsin", sl_nontryptic},
        {"search_engine", "-search_config_out", !search_config_out.empty()},
        {"search_config_template", "-search_config_out", !search_config_out.empty()},
        {"search_precursor_tolerance", "-search_config_out", !search_config_out.empty()},
        {"search_precursor_unit", "-search_config_out", !search_config_out.empty()},
        {"search_isotope_errors", "-search_config_out", !search_config_out.empty()},
        {"search_missed_cleavages", "-search_config_out", !search_config_out.empty()},
        {"search_nterm_acetyl", "-search_config_out", !search_config_out.empty()},
        {"search_decoy_prefix", "-search_config_out", !search_config_out.empty()},
        // ---- 1.12 D: ignored-option warnings ----
        {"species_call", "-species_out", want_species},
        {"species_call_params", "-species_call decoy", species_call_on},
        {"species_orientation", "-species_out", want_species},
        {"digest_quality", "-digest_out", digest_on},  // 1.13 digqual
        {"alkylation_proteome", "-alkylation_out", alkylation_on},
        {"alkylation_alias_needs_database", "-alkylation_out", alkylation_on},
        {"alkylation_immonium_gate", "-alkylation_out", alkylation_on},
        // ---- 1.12 F: ignored-option warnings ----
        {"census_ids", "-census_out", censusOn_()},
        {"census_ids_fdr", "-census_ids",
         censusOn_() && !getStringOption_("census_ids").empty() && getStringOption_("census_ids_accept") == "qvalue"},
        {"census_ids_accept", "-census_ids", censusOn_() && !getStringOption_("census_ids").empty()},
        {"census_triage_evalue", "-census_ids", censusOn_() && !getStringOption_("census_ids").empty()},
        {"census_ids_exact", "-census_ids", censusOn_() && !getStringOption_("census_ids").empty()},
        {"census_score", "-census_out", censusOn_()},
        {"census_mirror_check", "-census_out with -fasta", censusOn_() && !getStringOption_("fasta").empty()},
        {"census_sorted_out", "-census_score", censusOn_() && getFlag_("census_score")},
    };
    for (const IgnoredOption& r : ignored)
    {
      if (!r.read && optionNonDefault_(r.option))
      {
        OPENMS_LOG_WARN << "-" << r.option << " is only read for " << r.reader << "; it is ignored here."
                        << std::endl;
      }
    }
  }
  // 1.21.6: -delta_out reads massgap_mods.tsv for its compositions too (optional there).
  const std::string digest_dir = (digest_on || gap_needed || delta_sites) ? digestDir_() : std::string();
  // The shipped tables resolved from the digest directory below: inputs the
  // run consumes although no option names them, so the path guard checks
  // every output against them too ({label, path}).
  std::vector<std::pair<std::string, std::string>> resolved_inputs;
  // A shipped table a run needs and does not find: the error names it, where
  // it was looked for and what to do (missingDigestData_), before any output.
  const auto no_digest_data = [&](const std::string& what, const std::string& file, const std::string& tail) {
    missingDigestData_(what, file, digest_dir, tail);
    return ILLEGAL_PARAMETERS;
  };
  // 1.12 D (#3c-#3f): the v2 models, detection, flank2 and calibration were
  // removed in 1.21 (never validated on held-out data): the 1.11 models.
  if (digest_on)
  {
    std::string models_path = digest_models;
    if (models_path.empty())
    {
      const std::string file = "digest_models.tsv";
      models_path = shippedFile_(digest_dir, file);
      if (models_path.empty())
        return no_digest_data("-digest_out", file, "give -digest_models <tsv>, or leave out -digest_out");
    }
    std::string err;
    if (!FD::loadModelTable(models_path, protease_models, &err))
    {
      OPENMS_LOG_ERROR << "-digest_models '" << models_path << "': " << err << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    // (Not named in -params_out: a -digest_models table is read as the user's, with its own report rows.)
    if (digest_models.empty()) resolved_inputs.emplace_back("digest_models (shipped)", models_path);
    digest_settings.models = digest_models.empty() ? "shipped" : digest_models;
    // The table's own background wins; else the FASTA's composition; else
    // the shipped human one.
    std::string background_fasta = reconFasta_();
    if (background_fasta.empty()) background_fasta = fasta;
    if (!digest_models.empty() && protease_models.has_bg) digest_settings.background = "models_table";
    else if (!background_fasta.empty())
    {
      // Streamed: only the residue counts are needed, not the entries.
      std::array<std::uint64_t, FD::NUM_AA> background_counts{};
      FASTAFile background_file;
      background_file.readStart(background_fasta);
      FASTAFile::FASTAEntry background_entry;
      while (background_file.readNext(background_entry)) FD::addResidues(background_entry.sequence, background_counts);
      protease_models.bg_c = protease_models.bg_n = FD::composition(background_counts, true, &digest_settings.background_pseudocount);
      protease_models.has_bg = true;
      digest_settings.background = "fasta:" + background_fasta;
    }
    else if (!protease_models.has_bg)
    {
      FD::ModelTable shipped;
      if (shippedFile_(digest_dir, "digest_models.tsv").empty())
        return no_digest_data("-digest_out with a -digest_models table without a background", "digest_models.tsv",
                              "give -fasta or -recon_fasta for the background");
      if (!FD::loadModelTable(digest_dir + "/digest_models.tsv", shipped, &err) || !shipped.has_bg)
      {
        OPENMS_LOG_ERROR << "The shipped digest_models.tsv in '" << digest_dir << "' has no background: " << err << std::endl;
        return INPUT_FILE_CORRUPT;
      }
      protease_models.bg_c = shipped.bg_c;
      protease_models.bg_n = shipped.bg_n;
      protease_models.has_bg = true;
      resolved_inputs.emplace_back("digest_models (shipped)", digest_dir + "/digest_models.tsv");
    }
  }
  // 1.13 digqual: the enzyme of -digest_quality must be a model of the table.
  const std::string digest_quality = digest_on ? getStringOption_("digest_quality") : std::string();
  if (!digest_quality.empty() && digest_quality != "auto")
  {
    bool found = false;
    for (const FD::Model& m : protease_models.models) found = found || m.name == digest_quality;
    if (!found)
    {
      std::string names;
      for (const FD::Model& m : protease_models.models) names += (names.empty() ? "" : ", ") + m.name;
      OPENMS_LOG_ERROR << "-digest_quality '" << digest_quality << "' is not a model of the protease table ("
                       << names << ") and not 'auto'." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
  }
  std::vector<FD::GapMod> gap_mods, cys_alkylations;
  std::vector<FD::Combo> gap_combos;
  FD::GapSettings gap_settings;
  if (gap_needed)
  {
    if (shippedFile_(digest_dir, "massgap_mods.tsv").empty())
      return no_digest_data("-massgap_out", "massgap_mods.tsv", "leave out -massgap_out");
    std::ifstream mf((digest_dir + "/massgap_mods.tsv").c_str());
    std::string err;
    if (!mf || !FD::parseGapMods(mf, gap_mods, &err))
    {
      OPENMS_LOG_ERROR << "'" << digest_dir << "/massgap_mods.tsv': " << (err.empty() ? "cannot read" : err) << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    resolved_inputs.emplace_back("massgap_mods (shipped)", digest_dir + "/massgap_mods.tsv");
    for (const char* c : {"Carbamidomethyl (C)", "Propionamide (C)", "Nethylmaleimide (C)",
                          "Methylthio (C)", "Carboxymethyl (C)"})
      cys_alkylations.push_back(FD::GapMod{c, c, 1.0, 0.0});
    const ModificationsDB* mdb = ModificationsDB::getInstance();
    for (std::vector<FD::GapMod>* list : {&gap_mods, &cys_alkylations})
      for (FD::GapMod& m : *list)
      {
        const ResidueModification* rm = nullptr;
        try { rm = mdb->getModification(m.site); }
        catch (const Exception::BaseException&) { rm = nullptr; }
        if (rm) m.mass = rm->getDiffMonoMass();
        else
        {
          OPENMS_LOG_ERROR << "-massgap_out: OpenMS does not know the modification '" << m.site << "'." << std::endl;
          return INPUT_FILE_CORRUPT;
        }
      }
    gap_settings.window = p.tol_ppm ? FASTag::Cli::Fixed::MASSGAP_WINDOW : FASTag::Cli::Fixed::MASSGAP_WINDOW_DA;
    gap_settings.min_spectra = static_cast<std::uint64_t>(FASTag::Cli::Fixed::MASSGAP_MIN_SPECTRA);
    gap_settings.min_share = FASTag::Cli::Fixed::MASSGAP_MIN_SHARE;
    gap_settings.min_bin = static_cast<std::uint64_t>(FASTag::Cli::Fixed::MASSGAP_MIN_BIN);
    gap_settings.max_mods = FASTag::Cli::Fixed::MASSGAP_MAX_MODS;
    gap_settings.top = FASTag::Cli::Fixed::MASSGAP_TOP;
    gap_settings.silac_share = FASTag::Cli::Fixed::MASSGAP_SILAC_SHARE;
    gap_settings.silac_min = static_cast<std::uint64_t>(FASTag::Cli::Fixed::MASSGAP_SILAC_MIN);
    gap_combos = FD::combinations(gap_mods, gap_settings.max_mods);
  }
  // 1.21.6 (#314-#316): -delta_out's compositions use -massgap_out's list. With
  // -massgap_out that list (a bad one has failed above); without it the
  // file is optional: read into temporaries, and on any error a warning and
  // empty composition and family columns, never a failed run. The shown
  // Unimod sites give the families' sited counts.
  std::vector<FD::GapMod> compose_mods;
  FASTag::ShiftCompose::SiteTable compose_sites;
  if (delta_sites)
  {
    if (gap_needed) compose_mods = gap_mods;
    else
    {
      const std::string mp = shippedFile_(digest_dir, "massgap_mods.tsv");
      std::string err;
      std::vector<FD::GapMod> tmp;
      if (mp.empty()) err = "massgap_mods.tsv not found in the digest data folder '" + digest_dir + "'";
      else
      {
        resolved_inputs.emplace_back("massgap_mods (shipped)", mp);
        std::ifstream mf(mp.c_str());
        if (!mf || !FD::parseGapMods(mf, tmp, &err))
        {
          if (err.empty()) err = "cannot read '" + mp + "'";
          tmp.clear();
        }
        // ModificationsDB reads unimod.xml on first use: a broken install warns here too.
        const ModificationsDB* mdb = nullptr;
        try { mdb = ModificationsDB::getInstance(); }
        catch (const std::exception& e)
        {
          err = std::string("OpenMS's modification database not read (") + e.what() + ")";
          tmp.clear();
        }
        for (FD::GapMod& m : tmp)
        {
          const ResidueModification* rm = nullptr;
          try { rm = mdb->getModification(m.site); }
          catch (const std::exception&) { rm = nullptr; }
          if (!rm)
          {
            err = "OpenMS does not know the modification '" + m.site + "'";
            tmp.clear();
            break;
          }
          m.mass = rm->getDiffMonoMass();
        }
      }
      if (err.empty()) compose_mods = std::move(tmp);
      else
        OPENMS_LOG_WARN << "-delta_out: " << err << "; the composition and family columns stay empty." << std::endl;
    }
    std::string err;
    compose_sites = FASTag::ShiftCompose::shownSites("CHEMISTRY/unimod.xml", &err);
    if (!err.empty())
      OPENMS_LOG_WARN << "-delta_out: Unimod sites not read (" << err << "); the sited counts stay 0." << std::endl;
  }
  // #5: the protease models the hand-off check scores the tag ends with
  // (-digest_out's table when that report is on, so both agree; else the
  // shipped one over the database's composition), and the engine
  // configuration, validated here so a bad template or an inexpressible
  // modification is refused before any tagging.
  FD::ModelTable sl_models;
  const FD::DigestSettings sl_digest = digest_on ? digest_settings : FD::DigestSettings();
  FASTag::SearchConfig::SearchPlan sl_plan;
  std::string sl_template;
  bool handoff_refused = false;
  // 1.14: the reduced FASTA would hold no protein; it is not written.
  bool empty_database = false;
  if (handoff_on)
  {
    if (digest_on) sl_models = protease_models;
    else
    {
      const std::string dd = digestDir_();
      std::string err;
      if (shippedFile_(dd, "digest_models.tsv").empty())
      {
        // Name the outputs given: the protease check runs for each of them.
        std::string given;
        for (const auto& o : {std::make_pair("-shortlist_out", &shortlist_out), std::make_pair("-fasta_out", &fasta_out),
                              std::make_pair("-search_config_out", &search_config_out)})
          if (!o.second->empty()) given += (given.empty() ? "" : ", ") + std::string(o.first);
        missingDigestData_(given + " (the protease check of the hand-off)", "digest_models.tsv", dd,
                           "give -digest_out with -digest_models <tsv> (the check then uses that table), or leave out "
                               + given);
        return ILLEGAL_PARAMETERS;
      }
      if (!FD::loadModelTable(dd + "/digest_models.tsv", sl_models, &err))
      {
        OPENMS_LOG_ERROR << "'" << dd << "/digest_models.tsv': " << err << std::endl;
        return INPUT_FILE_CORRUPT;
      }
      resolved_inputs.emplace_back("digest_models (shipped)", dd + "/digest_models.tsv");
      sl_models.bg_c = sl_models.bg_n = FD::composition(sl_db_residues, true);
      sl_models.has_bg = true;
    }
    // post-1.13.1 (aspn): an Asp-N digest has D at a third of its counted
    // N-terminal tag ends, not at all of them; without this it is called
    // `unspecific`. Only the experimental non-trypsin placement path.
    if (sl_nontryptic) FD::softenNterm(sl_models, "Asp-N", FD::NTERM_SITE_SHARE);
    if (!search_config_out.empty())
    {
      sl_plan.database = fasta_out.empty() ? recon_db : fasta_out;
      sl_plan.spectra = in;
      const ModificationsDB* mdb = ModificationsDB::getInstance();
      for (const std::string& nm : getStringList_("fixed_modifications"))
        if (!nm.empty()) sl_plan.fixed.push_back(mdb->getModification(nm));
      for (const std::string& nm : getStringList_("variable_modifications"))
        if (!nm.empty()) sl_plan.variable.push_back(mdb->getModification(nm));
      // By engine (post-1.13.1, nine development runs): MSFragger gets its own
      // closed-search defaults (2 missed cleavages, 20 ppm, protein N-terminal
      // acetylation); Sage and Comet are unchanged.
      const bool msf = search_engine == "msfragger";
      const std::string ac = getStringOption_("search_nterm_acetyl");
      const ResidueModification* acetyl = mdb->getModification("Acetyl (Protein N-term)");
      if ((ac == "yes" || (ac == "engine" && msf)) &&
          std::find(sl_plan.variable.begin(), sl_plan.variable.end(), acetyl) == sl_plan.variable.end())
        sl_plan.variable.push_back(acetyl);
      sl_plan.missed_cleavages = getIntOption_("search_missed_cleavages");
      if (sl_plan.missed_cleavages < 0)  // 2 measured with trypsin only
        sl_plan.missed_cleavages = msf && !sl_nontryptic ? 2 : recon_mc;
      sl_plan.fragment_tolerance = p.frag_tol;
      sl_plan.fragment_ppm = p.tol_ppm;
      sl_plan.precursor_ppm = getStringOption_("search_precursor_unit") == "ppm";
      sl_plan.precursor_tolerance = getDoubleOption_("search_precursor_tolerance");
      if (sl_plan.precursor_tolerance < 0) sl_plan.precursor_tolerance = msf && sl_plan.precursor_ppm ? 20.0 : 10.0;
      // -1: Sage and Comet none (as before); MSFragger its own default 0..3
      // (development runs: without it the search lost a third of its PSMs).
      sl_plan.isotope_errors = getIntOption_("search_isotope_errors");
      if (sl_plan.isotope_errors < 0) sl_plan.isotope_errors = search_engine == "msfragger" ? 3 : 0;
      sl_plan.decoy_prefix = getStringOption_("search_decoy_prefix");
      sl_plan.fastag_version = FASTAG_VERSION;
      sl_plan.threads = getIntOption_("threads");  // MSFragger num_threads; 0 = every CPU
      std::string err;
      // 1.13 item 20: a named rule is known now and validated with the
      // template below; 'auto' knows its rule only after the run.
      const bool sl_named = sl_nontryptic && sl_protease != "auto";
      if (sl_named)
        sl_plan.enzyme = FASTag::Cleavage::engineEnzyme(*FASTag::Cleavage::findRule(sl_protease), sl_spec);
      if (search_engine == "comet")
      {
        std::vector<std::pair<std::string, std::string>> keys;
        err = FASTag::SearchConfig::cometKeys(sl_plan, keys);
        const std::string tmpl_path = getStringOption_("search_config_template");
        if (err.empty() && !tmpl_path.empty())
        {
          std::ifstream tf(tmpl_path.c_str(), std::ios::binary);
          std::ostringstream ts;
          ts << tf.rdbuf();
          sl_template = ts.str();
          if (!tf.good() && !tf.eof()) err = "cannot read -search_config_template '" + tmpl_path + "'";
          else
          {
            const auto m = sl_named
                               ? FASTag::SearchConfig::mergeKeyValueTemplate(sl_template, keys, sl_plan.enzyme)
                               : FASTag::SearchConfig::mergeKeyValueTemplate(sl_template, keys);
            if (!m.error.empty()) err = "-search_config_template '" + tmpl_path + "': " + m.error;
          }
        }
      }
      else if (search_engine == "msfragger")
      {
        std::vector<std::pair<std::string, std::string>> keys;
        err = FASTag::SearchConfig::msfraggerKeys(sl_plan, keys);
        // A target-decoy database by DecoyHelper::findDecoyString's rule: the
        // prefix on at least 40 % of the entries (here case-sensitive, as
        // MSFragger matches it).
        if (err.empty() && fasta_out.empty() &&
            static_cast<double>(sl_prefix_decoys) < 0.4 * static_cast<double>(sl_proteins.size()))
          err = "MSFragger generates no decoys, and only " + std::to_string(sl_prefix_decoys) + " of " +
                std::to_string(sl_proteins.size()) + " entries of '" + recon_db + "' start with the decoy prefix '" +
                msfragger_prefix + "' (a target-decoy database has them on >= 40 %); give -fasta_out (FASTag then "
                "appends reversed decoys), a target-decoy database, or its prefix as -search_decoy_prefix";
      }
      if (err.empty() && sl_named && search_engine == "comet" &&
          getStringOption_("search_config_template").empty() && sl_plan.enzyme.comet_default < 0)
        err = "Comet's default enzyme table has no " + sl_plan.enzyme.name +
              " entry with this rule; give -search_config_template with one";
      if (!err.empty())
      {
        OPENMS_LOG_ERROR << "-search_config_out: " << err << "." << std::endl;
        return ILLEGAL_PARAMETERS;
      }
      // 'auto' with Comet: name the rules the run could call that have no
      // Comet enzyme entry (in the template, or in Comet's own table), so
      // the user learns it before the run; such a call is refused after the
      // run with neither hand-off output written.
      if (sl_nontryptic && !sl_named && search_engine == "comet")
      {
        std::vector<std::pair<std::string, std::string>> keys;
        FASTag::SearchConfig::cometKeys(sl_plan, keys);
        std::string missing;
        for (const FASTag::Cleavage::Rule& r : FASTag::Cleavage::rules())
        {
          const auto spec = r.unspecific() ? FASTag::Cleavage::Specificity::NONE : sl_spec;
          const auto enz = FASTag::Cleavage::engineEnzyme(r, spec);
          const bool has = sl_template.empty()
                               ? enz.comet_default >= 0
                               : FASTag::SearchConfig::mergeKeyValueTemplate(sl_template, keys, enz).error.empty();
          if (!has) missing += (missing.empty() ? "" : ", ") + r.name;
        }
        if (!missing.empty())
          OPENMS_LOG_WARN << "-shortlist_protease auto with Comet: " << (sl_template.empty()
                                                                              ? "Comet's default enzyme table"
                                                                              : "the -search_config_template")
                          << " has no entry for " << missing << "; if the run calls one of them, neither "
                          << "-fasta_out nor -search_config_out is written." << std::endl;
      }
      if (search_engine == "msfragger")
      {
        if (fasta_out.empty())
          OPENMS_LOG_INFO << "-search_config_out (msfragger): '" << recon_db << "' holds " << sl_prefix_decoys
                          << " entries with the decoy prefix '" << msfragger_prefix << "'." << std::endl;
      }
      else if (fasta_out.empty() && sl_decoys > 0)
        OPENMS_LOG_WARN << "-search_config_out names '" << recon_db << "', which holds " << sl_decoys
                        << " decoys, and lets the engine generate decoys as well; give -fasta_out to search "
                           "a database without them." << std::endl;
    }
  }
  // The run rows every report starts with (src/RunMeta.h), filled once.
  FASTag::RunReport::RunMeta run_meta;
  run_meta.version = FASTAG_VERSION;
  run_meta.input = File::basename(in_name);
  run_meta.fragment_tolerance = p.frag_tol;
  run_meta.fragment_tolerance_unit = getStringOption_("fragment_tolerance_unit");
  run_meta.tag_lengths = lengths;
  run_meta.subsample_fraction = subsample_.fraction;
  run_meta.subsample_spectra = static_cast<int>(subsample_.count);
  const auto run_rows = [&run_meta]() { return FASTag::RunReport::runRows(run_meta); };

  // ---- phase 3: -stream mode (returns early) -----------------------------

  if (stream_mode)
  {
    FILE* const dataf = stream_data_;  // the real stdout, sealed at entry
    const std::vector<FASTag::Tables> stream_tables = build_tables();
    const bool stream_proforma = column_("proforma");
    const std::string stream_proforma_prefix =
        stream_proforma ? buildProformaPrefix_(p.mods) : std::string();
    std::fputs(tagHeader_(stream_proforma, p.per_residue_conf, false).c_str(), dataf);
    std::fflush(dataf);

    std::string line, id;
    double prec_mz = 0;
    int charge = 0;
    MSSpectrum spec;
    bool in_block = false, bad_block = false, sink_dead = false;
    auto resync_error = [&](const std::string& msg) {
      if (std::fprintf(dataf, "#error %s %s\n", id.empty() ? "?" : id.c_str(), msg.c_str()) < 0
          || std::fflush(dataf) != 0)
        sink_dead = true;
      bad_block = true;
    };
    auto finish_block = [&]() {
      if (!in_block) return;
      if (!bad_block)
      {
        spec.sortByPosition();
        std::string buf;
        size_t n = 0;
        if (!spec.empty())
        {
          const auto tags = tag_all(spec, prec_mz, charge, stream_tables);
          const std::vector<char> drop = subsume_on ? FASTag::subsumedTags(tags) : std::vector<char>();
          for (size_t ti = 0; ti < tags.size(); ++ti)
          {
            if (!drop.empty() && drop[ti]) continue;
            appendTagRow_(buf, tags[ti], id, "-", stream_proforma, stream_proforma_prefix, p.per_residue_conf);
            ++n;
          }
        }
        if (std::fprintf(dataf, "%s#end %s %zu\n", buf.c_str(), id.c_str(), n) < 0
            || std::fflush(dataf) != 0)
          sink_dead = true;
      }
      in_block = bad_block = false;
      spec.clear(true);
      id.clear();
    };
    while (!sink_dead && std::getline(std::cin, line))
    {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.empty()) { finish_block(); continue; }
      if (line.rfind("spectrum ", 0) == 0)
      {
        finish_block();  // an unterminated previous block still gets its sentinel
        // Sized to the line: a token cannot be longer, so no ID is cut short.
        std::vector<char> idbuf(line.size() + 1, 0);
        if (std::sscanf(line.c_str(), "spectrum %s %lf %d", idbuf.data(), &prec_mz, &charge) != 3
            || !(prec_mz > 0) || !std::isfinite(prec_mz))
        {
          id.clear();
          in_block = true;
          resync_error("bad header (want: spectrum <id> <precursor_mz> <charge>)");
          continue;
        }
        id = idbuf.data();
        in_block = true;
        continue;
      }
      if (!in_block) continue;  // stray line between blocks
      if (bad_block) continue;  // resync: swallow until the blank line
      double mz, inten;
      if (std::sscanf(line.c_str(), "%lf %lf", &mz, &inten) != 2)
      {
        resync_error("bad peak line: " + line.substr(0, 64));
        continue;
      }
      spec.emplace_back(mz, static_cast<float>(inten));
    }
    finish_block();  // EOF mid-block: emit what we have
    if (sink_dead)
    {
      // The CONSUMER died (closed pipe), not us -- the malformed-input
      // promise still holds; a dead reader is the one thing worth exiting for.
      OPENMS_LOG_ERROR << "-stream: the output consumer closed the pipe; exiting." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    return EXECUTION_OK;
  }
  if (filtering)
  {
    std::vector<FASTAFile::FASTAEntry> entries;
    FASTAFile().load(fasta, entries);
    std::string err;
    if (!filt.load(entries, &err))
    {
      OPENMS_LOG_ERROR << "FASTA: " << err << std::endl;
      return INPUT_FILE_EMPTY;
    }
    const int min_filter_len = getIntOption_("fasta_min_length");
    if (min_filter_len > 0) filt.setMinLen(min_filter_len);
    if (iso_tol > 0) filt.deriveCollapses(iso_tol, fixed_deltas);
    // build() refuses a run whose longest tag cannot reach the filter's
    // floor. Every other seed length has to reach it too, as it would have
    // to on its own, and is refused the way build() refuses that run, so
    // the exit code is the same.
    for (size_t i = 0; i + 1 < lengths.size(); ++i)
      if (lengths[i] + 2 * p.max_extension < filt.minLen())
        throw Exception::InvalidParameter(
            __FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
            "Seed length " + std::to_string(lengths[i]) + " reaches at most " +
            std::to_string(lengths[i] + 2 * p.max_extension) + " residues, below the " +
            std::to_string(filt.minLen()) + " this database needs to beat chance, so it could "
            "never report a tag. Drop it from 'tag_length', raise 'extension', or set "
            "'fasta_min_length'.");
    try
    {
      filt.build(lengths.front(), max_len);
    }
    catch (const Exception::InvalidParameter&)
    {
      // With several lengths only the size cap gets here (the floor is
      // checked above). One index serves them all, so it can outgrow the
      // cap where each length's own run fits: say so before build()'s text.
      if (lengths.size() > 1)
        OPENMS_LOG_ERROR << "One FASTA index serves every length in tag_length, so it covers "
                         << "tags of " << std::max(lengths.front(), filt.minLen()) << " to "
                         << max_len << " residues at once; split the lengths across runs "
                         << "to fit the limit." << std::endl;
      throw;
    }
    OPENMS_LOG_INFO << "Filter index: " << filt.indexedKeys() << " keys" << std::endl;

    OPENMS_LOG_INFO << "Filter: " << filt.sequenceCount() << " sequences, "
                    << filt.residueCount() << " residues; minimum tag length " << filt.minLen()
                    << (filt.minLenAuto() ? " (derived)" : " (set)")
                    << "; " << filt.collapseRules() << " isobaric rules" << std::endl;
    if (!filt.minLenAuto() && filt.minLen() < filt.autoMinLen())
    {
      OPENMS_LOG_WARN << "fasta_min_length " << filt.minLen() << " is below the derived floor "
                      << filt.autoMinLen() << "; about " << 100 * filt.chanceRate(filt.minLen())
                      << "% of random tags that length occur in this database by chance."
                      << std::endl;
    }

    if (entrap_on)
    {
      // Identical settings to the target filter -- same orientation, same
      // collapse rules, same length range, and the TARGET's length floor
      // (its own would differ with database size and skew the accounting).
      std::vector<FASTAFile::FASTAEntry> eentries;
      FASTAFile().load(entrap_fasta, eentries);
      std::string eerr;
      if (!entrap.load(eentries, &eerr))
      {
        OPENMS_LOG_ERROR << "Entrapment FASTA: " << eerr << std::endl;
        return INPUT_FILE_EMPTY;
      }
      entrap.setMinLen(filt.minLen());
      if (iso_tol > 0) entrap.deriveCollapses(iso_tol, fixed_deltas);
      entrap.build(lengths.front(), max_len);
      OPENMS_LOG_INFO << "Entrapment: " << entrap.sequenceCount() << " sequences, "
                      << entrap.residueCount() << " residues, "
                      << entrap.indexedKeys() << " keys" << std::endl;
      if (fasta_proteins > 0)
      {
        db_entrap_index.build(eentries, fixed_deltas, iso_tol, indexPartLimit_());
        warnRepeatedIdentifiers_(eentries, "-entrapment_fasta");
        const std::vector<std::string> affixes = FASTag::Shortlist::defaultDecoyAffixes();
        for (const auto& e : eentries)
        {
          db_entrap_genes.push_back(FASTag::fastaGeneName(e.description));
          db_entrap_decoy.push_back(FASTag::Shortlist::isDecoy(e.identifier, affixes) ? 1 : 0);
        }
      }
    }
    if (fasta_proteins > 0)
    {
      // The -recon_out index serves when it was built from this -fasta (same
      // fixed modifications and isobaric tolerance, database order).
      if (place_on && recon_db == fasta && !alkylation_only_db && pindex.proteinCount() == entries.size())
        db_index = &pindex;
      else
      {
        db_index_own.build(entries, fixed_deltas, iso_tol, indexPartLimit_());
        db_index = &db_index_own;
      }
      warnRepeatedIdentifiers_(entries, "-fasta");
      const std::vector<std::string> affixes = FASTag::Shortlist::defaultDecoyAffixes();
      for (const auto& e : entries)
      {
        db_genes.push_back(FASTag::fastaGeneName(e.description));
        db_decoy.push_back(FASTag::Shortlist::isDecoy(e.identifier, affixes) ? 1 : 0);
      }
      OPENMS_LOG_INFO << "Protein index: " << db_index->proteinCount() << " proteins"
                      << (db_index == &pindex ? " (the reconciliation index)" : "") << std::endl;
    }
  }

  // ---- phase 4: opening the input and choosing the reader ----------------

  // Input readers. mzML: every one reads a spectrum at a time from an
  // indexed file, so memory is O(threads), not O(file), and each worker
  // gets its own copy (none is thread-safe):
  //   .mzML    IndexedMzMLReader, which needs no up-front metadata parse;
  //            else OnDiscMSExperiment (-out_spectra needs its run-level
  //            metadata); else, with no usable index, a full load.
  //   .mzpeak  MzPeakStream: OpenMS's MzPeakFile reads the archive once,
  //            in file order, and the workers take the spectra from it;
  //            above 8 threads (not under -subsample) MzPeakRandomAccess,
  //            each worker by index through its own reader, where the build
  //            has it (below).
  //   .mgf     MgfReader: one parallel scan finds every block, then each
  //            worker reads blocks at random, like the mzML index.
  //   .d       Bruker timsTOF (DDA-PASEF) through OpenMS's BrukerTimsFile
  //   .d.zip   (src/BrukerInput.h): the MS2 spectra, one per precursor,
  //            loaded into memory (MS1 frames are not decoded); a .d.zip is
  //            unpacked into OPENMS_TMPDIR for the read. dia-PASEF is
  //            refused from analysis.tdf before anything is decoded.
  //   .raw     Thermo, through OpenMS's OnDiscThermoRawExperiment
  //            (src/ThermoInput.h): scan headers indexed once, each worker
  //            decodes the scans it tags through its own clone, like the
  //            mzML index; vendor-centroided (Thermo's peak picking).
  //   .mzML.gz, .mgf.gz (1.24): streamed through zlib, never held whole
  //            and never written to disk (src/GzipInput.h). One pass front
  //            to back checks the file and keeps an access point every few
  //            MiB (Gzip::Index); then the readers a plain file gets
  //            (IndexedMzMLReader, MgfReader, and for -out_spectra or an mzML
  //            that reader cannot read the OnDiscMSExperiment equivalent
  //            Gzip::OnDiscMzML) read the decompressed bytes at the plain
  //            file's offsets, each copy through a cursor of its own that
  //            decompresses from the nearest access point. An mzML without
  //            an index OpenMS reads is loaded whole, as a plain one is.
  // Other compressed input (.bz2, .zip, and .gz of anything else) is
  // refused. A zipped Bruker run (.d.zip) is the exception: the reader
  // unpacks it.
  // -out_spectra's writer follows ITS extension, so mzML->mzpeak and
  // mzpeak->mzML both work as a side effect of tagging.
  const auto has_ext = [](const std::string& p, const char* ext) {
    return StringUtils::hasSuffix(StringUtils::toLowered(p), ext);
  };
  const auto is_mzpeak = [](const std::string& p) {
    return FileHandler::getTypeByFileName(p) == FileTypes::MZPEAK || MzPeakFile::isMzPeak(p);
  };
  const auto is_mzml = [&](const std::string& p) { return has_ext(p, ".mzml"); };
  // getTypeByFileName sees through a compression suffix (x.mgf.gz is MGF),
  // so the suffix is checked first.
  const auto is_mgf = [](const std::string& p) {
    return FileHandler::getTypeByFileName(p) == FileTypes::MGF;
  };
  // Before the input is first opened: which file the run reads (main_() checks it at the end).
  pinInput_(in);
  const bool bruker_in = FASTag::Bruker::isBrukerPath(in);
  if (bruker_in && !FASTag::Bruker::supported())
  {
    OPENMS_LOG_ERROR << "Input '" << in << "' is a Bruker timsTOF run, which this build cannot read: "
                        "the OpenMS it uses was built without WITH_OPENTIMS. Convert the run to mzML "
                        "or mzPeak, or use a FASTag built against OpenMS with WITH_OPENTIMS=ON."
                     << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // Compression (src/GzipInput.h): gzip of an mzML or MGF is read, every
  // other compressed input is refused here. x.mzpeak.gz is refused too
  // (getTypeByFileName sees through ".gz"; before 1.24 the mzPeak reader
  // then failed on it with "Not a zip archive").
  bool gz_in = false;
  if (!bruker_in)
  {
    const FASTag::Gzip::Verdict gz = FASTag::Gzip::classify(in, is_mzpeak(in));
    if (!gz.refusal.empty())
    {
      OPENMS_LOG_ERROR << gz.refusal << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    gz_in = gz.gzip;
  }
  const bool thermo_in = FASTag::Thermo::isThermoPath(in);
  if (thermo_in && !FASTag::Thermo::supported())
  {
    OPENMS_LOG_ERROR << "Input '" << in << "' is a Thermo .raw file, which this build cannot read: "
                        "the OpenMS it uses was built without WITH_THERMO_RAW. Convert it to mzML "
                        "(ThermoRawFileParser), or use a FASTag built against OpenMS with "
                        "WITH_THERMO_RAW=ON." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // The reader's managed files and .NET runtime, before any output is opened;
  // -probe_input gives the same message and exit code.
  if (const std::string missing = thermo_in ? FASTag::Thermo::readerMissing() : std::string(); !missing.empty())
  {
    OPENMS_LOG_ERROR << missing << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!bruker_in && !thermo_in && !gz_in && !is_mzpeak(in) && !is_mzml(in) && !is_mgf(in))
  {
    OPENMS_LOG_ERROR << "Input '" << in << "' is neither .mzML, .mzpeak, .mgf, a Thermo .raw nor a Bruker "
                        "timsTOF .d directory or .d.zip archive (.mzML and .mgf may be gzip-compressed: "
                        ".mzML.gz, .mgf.gz)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  const bool mzpeak_in = !bruker_in && !thermo_in && !gz_in && is_mzpeak(in);
  const bool mgf_in = !bruker_in && !thermo_in && !mzpeak_in && is_mgf(in_name);
  // gzip input says how it was read once, on stderr (stdout's summary is
  // digested), as the vendor readers do, and only once the read succeeded.
  const auto say_gz = [&](const std::string& how) {
    std::cerr << "gzip input: '" << in << "' " << how << " The run is named '" << File::basename(in_name) << "'."
              << std::endl;
  };
  // Filled in below, once the index pass has read the file.
  std::shared_ptr<const FASTag::Gzip::Index> gz_index;
  const auto gz_streamed = [&](const std::string& reader) {
    std::ostringstream o;
    o << "is streamed through zlib (" << std::round(static_cast<double>(gz_index->size()) / 1e5) / 10.0
      << " MB decompressed, never held whole; " << gz_index->pointCount() << " access points, one every "
      << gz_index->span() / (std::uint64_t{1} << 20) << " MiB) and read by " << reader << ", as the plain file is.";
    return o.str();
  };
  // 1.13 item 15: the auto probe reads spectra by index before the tagging
  // pass; FASTag does not measure the window on mzPeak input (streamed, it is
  // read once, in file order).
  bool compl_auto = compl_window_.kind == FASTag::Cli::ComplementWindow::Kind::AUTO || compl_auto_by_unit_;
  if (compl_auto && mzpeak_in && compl_auto_by_unit_)
  {
    // change A is a default, not a request: mzPeak keeps the Da window.
    compl_auto = false;
    compl_auto_by_unit_ = false;
  }
  if (compl_auto && mzpeak_in)
  {
    OPENMS_LOG_ERROR << "-complement_window auto needs mzML or MGF input; FASTag does not measure the window "
                        "on mzPeak input. Give -complement_window <x>Da or <k>fragment." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // #9: what the mzPeak reader does with profile MS2 (src/Centroid.h;
  // MzPeakStream and MzPeakRandomAccess centroid). mzML and MGF are tagged
  // as read.
  namespace FC = FASTag::Centroid;
  const FC::Policy pick_mzpeak = FC::policyFor(pick_mode, FC::Input::MZPEAK);
  const bool mzpeak_out = !out_spectra.empty()
      && FileHandler::getTypeByFileName(out_spectra) == FileTypes::MZPEAK;
  if (!out_spectra.empty() && !mzpeak_out && !is_mzml(out_spectra))
  {
    OPENMS_LOG_ERROR << "-out_spectra '" << out_spectra
                     << "' must end in .mzML or .mzpeak." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if ((mzpeak_in || mzpeak_out) && !MzPeakFile::isSupported())
  {
    OPENMS_LOG_ERROR << "This build has no mzPeak support: the OpenMS it uses was built "
                        "without it (OPENMS_ENABLE_MZPEAK). Supply mzML."
                     << std::endl;
    return ILLEGAL_PARAMETERS;
  }

  // Make sure this process may open the files the readers are about to.
  //
  // Every decoding thread of the mzPeak reader opens its own handles to the
  // archive's members, about six descriptors per thread, and MzPeakFile
  // caps its threads by the soft limit. The usual soft limit of 1024
  // therefore caps the decoding at roughly 110 threads.
  //
  // Raising the SOFT limit toward the hard one needs no privileges; it is
  // what the hard limit is for. Only raise, never lower, and stay quiet
  // unless it cannot be done.
#ifndef _WIN32
  {
    struct rlimit lim{};
    if (getrlimit(RLIMIT_NOFILE, &lim) == 0)
    {
      const rlim_t want = static_cast<rlim_t>(omp_get_max_threads()) * 16 + 1024;
      if (lim.rlim_cur < want && lim.rlim_cur < lim.rlim_max)
      {
        const rlim_t before = lim.rlim_cur;
        lim.rlim_cur = std::min(want, lim.rlim_max);
        if (setrlimit(RLIMIT_NOFILE, &lim) != 0)
        {
          OPENMS_LOG_WARN << "could not raise the open-file limit from " << before
                          << "; a large -threads may read the input with fewer threads."
                          << std::endl;
        }
      }
    }
  }
#endif

  // The tagging loop's dynamic chunks, here because the mzPeak window is
  // sized by them.
  constexpr int CHUNK = 256, TAIL_CHUNK = 16;
  constexpr int LIVE_CHUNK = 32;  // live gzip input (the loop)
  constexpr Size NO_PACE = std::numeric_limits<Size>::max();  // IndexedMzMLReader::paceAt(): reads nothing now
  const int read_threads = std::max(1, omp_get_max_threads());
  // Decoding threads for mzPeak. Where CMake finds the stand-in for an
  // OpenMS that keeps each decoding thread's reader across batches
  // (FASTAG_HAVE_MZPEAK_PERSISTENT_READERS, which tests
  // MzPeakFile::setSpectrumIndices; on today's OpenMS branches that only
  // comes after 79ddabaf59, which keeps the readers): -threads, at most 64.
  // Otherwise at most 8, as before. That is right for an OpenMS that sets up
  // each thread's reader anew for every batch (CI's and the releases' pin
  // up to 1.23.0, efc0382897), where more threads cost more than they decode (4-16 were
  // alike at 64 tagging threads, 1.0-1.2 s on a 27k-spectrum run; 64 took
  // 2.2 s; dax, 166,697 spectra, 64 threads: cap 64 10.7 s, cap 8 4.4 s), and
  // only cautious for an OpenMS that keeps the readers without the method.
  // With kept readers and 8, the tagging loop waited for the stream
  // from about 32 threads on. dax, 166,697-spectrum point archive, caps 8 /
  // 16 / 32 / 64: 2.63 / 2.40 / 2.20 / 2.02 s at 64 threads, 2.73 / 2.36 /
  // 2.24 / 1.94 s at 128 (the chunked archive alike); 30k spectra at 64
  // threads 0.76 / 0.70 / 0.71 / 0.71 s; 16 threads alike at caps 8 and 16.
  // The decoding threads run beside the tagging ones: where those fill the
  // processors this process may use (-threads 0 takes half the logical
  // cores), the decoders get what is left, but at least half the tagging
  // threads and at least 8. dax, the run on 64 cores at -threads 64: caps 8 /
  // 32 / 64 1.99 / 1.80 / 1.96 s (point), 2.04 / 1.78 / 1.98 s (chunked);
  // on 16 cores at -threads 16: caps 8 and 16 alike.
#ifdef FASTAG_HAVE_MZPEAK_PERSISTENT_READERS
  const int mzpeak_decode_threads =
      std::min({read_threads, 64, std::max({8, read_threads / 2, omp_get_num_procs() - read_threads})});
#else
  const int mzpeak_decode_threads = std::min(read_threads, 8);
#endif

  // Subsampling selection. The mask is exact for every input -- it is built
  // over the spectrum indices up front. The count over ALL input spectra,
  // not MS2 only: the fast reader does not know the MS level up front, and
  // a fraction is proportional regardless.
  const size_t subsample_n = subsample_.count;
  const double subsample_frac = subsample_.fraction;
  const uint32_t subsample_seed = static_cast<uint32_t>(getIntOption_("subsample_seed"));
  const bool subsampling = subsample_n > 0 || subsample_frac > 0.0;
  FASTag::SampleMask sample_mask;
  // The spectra the tolerance probe (phase 5) reads. Its only outcome is a
  // warning, which -tolerance_by_analyzer on withholds for every input but
  // MGF: then it draws and reads none (for mzPeak: no copies kept, and by
  // index none read after the loop).
  const bool tol_probe_on = !by_analyzer || mgf_in;
  std::set<Size> probe_idx;
  // Both depend on the run's size and the options only, and are drawn once,
  // as soon as the size is known: for mzPeak at the open, so the stream
  // starts reading at once (below).
  const auto draw_run_samples = [&](size_t n) {
    if (subsampling)
      sample_mask = subsample_n > 0 ? FASTag::sampleByCount(n, subsample_n, subsample_seed)
                                    : FASTag::sampleByFraction(n, subsample_frac, subsample_seed);
    // 64 samples: the test is coarse (does the tightest spacing anywhere
    // exceed 20x the tolerance?), and every sample costs a read -- on a
    // profile archive a CENTROIDING too.
    //
    // In a few CLUSTERS of consecutive spectra across the run: a run changes
    // over its gradient, and the probe wants the file's TIGHTEST peak
    // spacing, not a typical one.
    constexpr Size CLUSTERS = 8;  // 8 spectra each
    const Size probe_want = tol_probe_on ? std::min<Size>(n, 64) : 0;
    const Size per_cluster = std::max<Size>(1, probe_want / CLUSTERS);
    const Size cluster_step = std::max<Size>(1, n / CLUSTERS);
    for (Size c = 0; c < CLUSTERS && probe_want > 0; ++c)
      for (Size k = 0; k < per_cluster && c * cluster_step + k < n; ++k)
        probe_idx.insert(c * cluster_step + k);
  };
  t_step = step_("setup", t_step);
  // mzPeak input is read by index (MzPeakRandomAccess, with an OpenMS that
  // has OnDiscMzPeakExperiment) or streamed (MzPeakStream): the same spectra
  // either way. By index, every tagging thread reads the spectra it tags
  // through a reader of its own, as with the mzML index, and the reads
  // before the loop (the acquisition probe, the probe's candidates, the
  // copies the tolerance probe reads) read only the spectra they need
  // instead of passes over the whole archive: the loop starts sooner and
  // the run takes less CPU time (kim, 1.23.1, the runs below: 11-48 % less
  // at 8-128 threads; at 192, 15-23 % less, the 32,513-spectrum gate run
  // 15 % more), but in the loop a read by index costs the tagging thread
  // more than taking a spectrum the stream's decoding threads read ahead.
  // The default reads by index above 8 tagging threads, where the build can,
  // and streams otherwise. Under -subsample it streams at any count:
  // streamed, every spectrum's peaks are decoded, by index only the sampled
  // spectra's, so an archive whose peaks are damaged only outside the mask
  // can exit 0 by index where 1.23.1 exited 3 (the stream holds only the
  // sampled spectra it reads ahead). Above 8 the stream reads ahead (below)
  // and holds what it read until the loop takes it (72-86k of 166,697 spectra
  // at 192 threads on a point archive), and on Linux the padded glibc arenas
  // of its decoding threads keep that memory after the spectra are tagged; by
  // index nothing is read ahead. Measured on Linux only (kim, 1.23.1), by
  // index minus stream at 16 / 64 / 192 threads, medians of 3 runs (166,697
  // spectra) or 2 (PXD047793, 3.1 M MS2), the same tags: 166,697, point:
  // -321 / -447 / -509 MiB peak RSS, -0.065 / -0.093 / -0.045 s; chunked:
  // +9 / -166 / -204 MiB, -0.09 / -0.05 / -0.01 s; PXD047793, point: -1716 /
  // -2208 / -1396 MiB, +2.4 / +0.4 / -0.1 s; chunked: -1579 / -1748 / -134
  // MiB, +4.2 / +0.5 / -1.8 s. By index the peak grows with the threads (a reader
  // each): on the chunked PXD047793 archive about 12.5 MiB per thread from
  // 128 to 192, the stream's about 0.6, a trend that reaches the stream's
  // peak near 200 threads; more than 192 were not measured, and
  // FASTAG_MZPEAK_PATH=stream keeps the stream. At 8 and fewer the stream does
  // not read ahead, and by index changed the peak by -192 to +42 MiB and took
  // up to 9.3 % longer. FASTAG_MZPEAK_PATH=stream|random forces a path.
  constexpr int MZPEAK_READ_AHEAD_ABOVE = 8;  // tagging threads; above: the stream reads ahead, the default by index
  // -out_spectra .mzML writes a spectrum's parameters in the order in which the process first met their names
  // (OpenMS's MetaInfoRegistry numbers a name when it first meets it). Both paths meet them on several threads at
  // once (the stream's decoding threads and its metadata pass, the reads by index), so a name that comes later in
  // the archive could be met first and the order changed from run to run: an archive whose MS2 carry a parameter
  // only some of them have, first met after the first 64 spectra, came out in either order by index at 16 threads
  // and streamed at 4 and 16. By index, the reads that skip spectra (the probe's MS2, the screen's draw) could also
  // meet the names of an MS2 past the first 64 spectra before those of an MS1 ahead of it, in every run and at
  // -threads 1 too. With -out_spectra .mzML every spectrum's metadata is therefore read once, in file order, on this
  // thread before any other read (meetMzPeakNamesInFileOrder()), so the order is the file's at every thread count.
  // Only there: no other output depends on it, and the read costs time on one thread, 0.46 s at 64 threads (by index,
  // 5.94 -> 6.40 s) and 0.36 s at 8 (streamed, 8.94 -> 9.30 s) on a 166,697-spectrum point archive with -out_spectra
  // .mzML (dax, 2026-12-19, medians of 5; the same tags and export, the same peak RSS within 2 %).
  const bool mzpeak_names_in_order = mzpeak_in && !out_spectra.empty() && !mzpeak_out;
  std::unique_ptr<FASTag::MzPeakInput> mzs;
  // The reader by index is not destroyed when run_() returns: it is kept to the end of the process, which follows at
  // once (main_() returns, main() commits the outputs and returns; main() runs the tool again only after a gzip mzML
  // read live, never after mzPeak input). Destroying it frees its metadata map, the readers of every thread and the
  // decoded row groups, block by block on one thread, after every output was written and before main() commits them.
  // FASTAG_TIMING teardown on kim (2026-12-16, 1.23.2's source, medians at 16-128 threads): 0.65-1.15 s on PXD047793
  // (3.1 M MS2 spectra) and 0.07-0.08 s on PXD064064 (166,697 spectra), against 0.02-0.04 s on PXD064064's mzML. The
  // system takes the memory back when the process ends. Nothing in main() uses the reader.
  // Only the reader by index, and only when its archive has a spectrum. The stream is destroyed as before: its
  // destructor joins its reader thread. OnDiscMzPeakExperiment::openFile() starts a read of the spectrum extras on a
  // thread of its own (std::async) that can outlast the open, and the archive's shared state waits for it when it is
  // destroyed. MzPeakRandomAccess's constructor then reads the metadata of the first spectra (up to 64, every one
  // under -out_spectra .mzML): the first of them waits for that read and takes its result, even a failed one. So
  // when the archive has a spectrum, that thread is done before run_() returns, and keeping the reader skips no wait.
  struct KeepToExit
  {
    std::unique_ptr<FASTag::MzPeakInput>& in;
    ~KeepToExit()
    {
      if (in && std::strcmp(in->name(), "random") == 0 && in->size() > 0) g_mzpeak_kept_to_exit = in.release();
    }
  } keep_mzs_to_exit{mzs};
  bool mzpeak_random = false;
  if (mzpeak_in)
  {
    const char* path_env = std::getenv("FASTAG_MZPEAK_PATH");
    const std::string path_choice = path_env ? path_env : "";
    if (path_choice == "stream") mzpeak_random = false;
    else if (path_choice == "random")
    {
      if (!FASTag::mzPeakRandomAccessSupported())
        OPENMS_LOG_WARN << "FASTAG_MZPEAK_PATH=random: this build cannot read mzPeak by index (its OpenMS has no "
                           "OnDiscMzPeakExperiment); streaming the archive." << std::endl;
      mzpeak_random = FASTag::mzPeakRandomAccessSupported();
    }
    else
    {
      if (!path_choice.empty())
        OPENMS_LOG_WARN << "FASTAG_MZPEAK_PATH='" << path_choice << "' is neither 'stream' nor 'random'; ignored."
                        << std::endl;
      mzpeak_random = read_threads > MZPEAK_READ_AHEAD_ABOVE && !subsampling && FASTag::mzPeakRandomAccessSupported();
    }
  }
  // The QC monitor reads the MS1 of an mzPeak run from the stream: the by-index reader gives them without peaks.
  if (monitor_on) mzpeak_random = false;
  if (mzpeak_in && mzpeak_random)
  {
#ifdef FASTAG_HAVE_MZPEAK_RANDOM_ACCESS
    try
    {
      const auto a = std::chrono::steady_clock::now();
      mzs = std::make_unique<FASTag::MzPeakRandomAccess>(in, read_threads, mzpeak_names_in_order);
      draw_run_samples(mzs->size());
      mzs->start(sample_mask, probe_idx, pick_mzpeak);
      g_t_open = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
    }
    catch (const Exception::BaseException& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_CORRUPT;
    }
#endif
  }
  else if (mzpeak_in)
  {
    try
    {
      const auto a = std::chrono::steady_clock::now();
      // The window: every thread's chunk, plus 4,096 spectra of slack. It
      // bounds what the stream holds once the tagging loop has taken what
      // the read-ahead (below) held: from then on at most window untaken
      // spectra, plus the decode batch MzPeakFile holds beside it while it
      // waits (2,048 spectra, MS1 with their peaks). Until then the stream
      // holds up to the read-ahead budget (all 166,697 spectra of a point
      // archive at 64 threads, against a window of 20,480). It is not a
      // bound for the process: the stream also keeps the tolerance probe's
      // copies (up to 64), and the probe's candidate pass, while it runs,
      // holds a decode batch of its own and the accepted candidates (held).
      //
      // Started right away, the stream reads while the acquisition check and
      // the probes read the archive in passes of their own (about 2 s on a
      // 166,697-spectrum archive). Bounded by the window, it stopped after
      // the first 20,000-40,000 spectra and waited for the loop; it now reads
      // ahead on a memory budget (MzPeakStream::readAheadBudget(): 1/8 of
      // the memory, at most 2 GiB), with half its decoding threads, until
      // the loop's first take(), and so reads most or all of such a run
      // before the loop starts. Only above 8 threads: at 1 and 8, tagging,
      // not reading, bounds the loop, and the memory bought nothing (spock,
      // point and chunked archives). Above 8 the default reads by index
      // (above), so this is -subsample, FASTAG_MZPEAK_PATH=stream or a build
      // without it.
      const std::size_t read_ahead =
          read_threads > MZPEAK_READ_AHEAD_ABOVE ? FASTag::MzPeakStream::readAheadBudget() : 0;
      // -out_spectra .mzML: the names in file order first (mzpeak_names_in_order, above). What that read opened is
      // held until the stream has opened the archive (size() waits for it): the stream then shares the archive's
      // index, metadata map and spectrum extras, which are not read again.
      std::shared_ptr<void> names_read = mzpeak_names_in_order ? FASTag::meetMzPeakNamesInFileOrder(in) : nullptr;
      mzs = std::make_unique<FASTag::MzPeakStream>(
          in, mzpeak_decode_threads, static_cast<size_t>(read_threads) * CHUNK + 4096, read_ahead,
          monitor_on, ms1_ref > 0 || qc_only);
      draw_run_samples(mzs->size());
      names_read.reset();
      mzs->start(sample_mask, probe_idx, pick_mzpeak);
      g_t_open = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
    }
    catch (const Exception::BaseException& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_CORRUPT;
    }
  }
  // MGF: the block scan checks the whole file's structure (its markers)
  // here, before any output is opened, and names the lowest bad block. A
  // block's content is parsed when it is read. Also with
  // -out_spectra: the reader is random access and carries the run-level
  // settings an MGF supports (its SourceFile).
  // A gzip-compressed MGF or mzML (1.24): one pass front to back checks every
  // member and keeps the access points every reader copy decompresses from
  // (src/GzipInput.h). A truncated or damaged stream fails here, before any
  // output is opened.
  //
  // 1.24.x: an mzML.gz is tagged while that pass runs (gz_live): the pass
  // runs on a thread of its own and the reader (IndexedMzMLReader::openLive)
  // finds the spectra in the text as it comes, so a spectrum is tagged as
  // soon as the pass has passed it. The run must read what the reader of the
  // complete file reads: the pass checks that at its end (liveAgrees()), and
  // a run that did not is read again without the overlap (main(); its
  // outputs are staged and discarded). What needs the whole run before the
  // loop keeps the pass ahead of the loop: -complement_window auto and
  // -ion_series auto (whole-run probes), -out_spectra (the export's reader);
  // the ion-trap probe of -tolerance_by_analyzer runs beside the loop
  // (ion-trap MS2 wait for it), the tolerance probe after it. Also off when
  // the ion-trap tolerance fails -isotope_error's resolution check (that
  // refusal comes before any output) and under FASTAG_GZ_OVERLAP=0. Off as
  // well when an output is written directly (a device or pipe such as
  // /dev/stdout, OutputGuard.h): what it got could not be taken back for
  // the second reading.
  //
  // The run's outputs with the default report paths resolved, in the order
  // the path guard checks them (phase 5).
  const auto run_outputs = [&] {
    std::vector<std::pair<const char*, std::string>> o{
        {"out", out}, {"out_spectra", out_spectra}, {"recon_out", recon_out}, {"delta_out", delta_out},
        {"delta_spectra_out", delta_spectra_out}, {"delta_counts_out", delta_counts_out},
        {"recon_id_out", recon_id_out}, {"digest_out", digest_out}, {"label_out", label_out},
        {"massgap_out", massgap_out}};
    if (hdr_check_on) o.emplace_back("check_header_out", check_header_out);
    o.emplace_back("glyco_out", reportPath_("glyco_out", out, ".glyco.tsv"));
    o.emplace_back("species_out", reportPath_("species_out", out, ".species.tsv"));
    // Each 1.12 cluster adds its rows at its own anchor.
    // ---- 1.12 E: output paths ----
    // ---- 1.12 A: output paths ----
    o.emplace_back("shortlist_out", shortlist_out);
    o.emplace_back("fasta_out", fasta_out);
    o.emplace_back("search_config_out", search_config_out);
    // ---- 1.12 D: output paths ----
    o.emplace_back("alkylation_out", alkylation_out);
    // ---- 1.12 F: output paths ----
    if (censusOn_())
    {
      o.emplace_back("census_out", censusPath_("census_out", out, ".census.tsv"));
      if (getFlag_("census_score")) o.emplace_back("census_sorted_out", getStringOption_("census_sorted_out"));
      o.emplace_back("census_summary_out", censusPath_("census_summary_out", out, ".census_summary.tsv"));
    }
    // ---- 1.16 QC: output paths ----
    o.emplace_back("qc_dips_out", getStringOption_("qc_dips_out"));
    o.emplace_back("qc_out", getStringOption_("qc_out"));
    o.emplace_back("params_out", getStringOption_("params_out"));  // 1.20.1 (G14)
    return o;
  };
  const char* gz_overlap_env = std::getenv("FASTAG_GZ_OVERLAP");
  bool gz_live = gz_in && !mgf_in && out_spectra.empty() && !compl_auto &&
                 ion_mode != FASTag::IonSeries::Mode::AUTO && !g_gz_live_off.load() &&
                 !(gz_overlap_env && std::strcmp(gz_overlap_env, "0") == 0) &&
                 (!by_analyzer || FASTag::Hyp::validate(hyp_param, itms_tol, false).empty());
  if (gz_live)
    for (const auto& o : run_outputs()) gz_live = gz_live && !FASTag::Outputs::writtenDirectly(o.second);
  // The pass's failure, as the pass before the run reports it.
  const auto gz_failure = [&](const std::string& what) {
    OPENMS_LOG_ERROR << what << " No output was written." << std::endl;
    gz_failure_said_ = true;
    return INPUT_FILE_CORRUPT;
  };
  std::unique_ptr<FASTag::IndexedMzMLReader> gz_live_reader;
  if (gz_live)
  {
    try
    {
      gz_live_reader = FASTag::IndexedMzMLReader::openLive(in, gz_index);
    }
    catch (const Exception::FileNotReadable& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_NOT_READABLE;
    }
    // Not to be read live (no spectrumList count, no spectrum, no MS2 with a
    // precursor in reach): after the pass, as without the overlap.
    if (!gz_live_reader->ok() || !gz_live_reader->reportsSpectrumMetadata())
    {
      gz_live_reader.reset();
      gz_live = false;
    }
    else gz_live_index_ = gz_index;
  }
  // Live with -tolerance_by_analyzer: the ion-trap probe runs beside the loop (see itms_probe).
  const bool itms_beside = by_analyzer && gz_live;
  if (gz_in)
  {
    try
    {
      if (!gz_index) gz_index = FASTag::Gzip::Index::build(in);
      else if (!gz_live) gz_index->wait();
    }
    catch (const Exception::FileNotReadable& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_NOT_READABLE;
    }
    catch (const Exception::BaseException& e)
    {
      return gz_failure(e.what());
    }
  }
  std::unique_ptr<FASTag::MgfReader> mgf;
  if (mgf_in)
  {
    try
    {
      const auto a = std::chrono::steady_clock::now();
      mgf = std::make_unique<FASTag::MgfReader>(in, gz_index);
      g_t_open = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
      if (gz_index) say_gz(gz_streamed("FASTag's MGF reader"));
    }
    catch (const FASTag::InputChanged&)
    {
      throw;  // main_() says what changed, once
    }
    catch (const Exception::FileEmpty&)
    {
      OPENMS_LOG_ERROR << "'" << in << "' contains no BEGIN IONS block; is it an MGF file?" << std::endl;
      return INPUT_FILE_EMPTY;
    }
    catch (const Exception::FileNotReadable& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_NOT_READABLE;
    }
    catch (const Exception::BaseException& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    if (mgf->hasBom())
      OPENMS_LOG_WARN << "'" << in << "' starts with a UTF-8 byte-order mark; skipped it." << std::endl;
    // Text outside BEGIN IONS ... END IONS is ignored, as in OpenMS; what
    // looks like a lost spectrum there is said, with where it starts.
    const FASTag::MgfReader::Blocks& mb = mgf->blocks();
    if (mb.stray_ends > 0)
      OPENMS_LOG_WARN << "'" << in << "': " << mb.stray_ends << " END IONS line(s) outside any "
                         "block (the first ends at byte " << mb.first_stray_end << "). Each "
                         "ends a block whose BEGIN IONS line is missing; that spectrum is "
                         "ignored." << std::endl;
    if (mb.loose_regions > 0)
      OPENMS_LOG_WARN << "'" << in << "': " << mb.loose_regions << " stretch(es) of text outside "
                         "BEGIN IONS ... END IONS look like spectra (a peak line, PEPMASS=, "
                         "TITLE=, RTINSECONDS= or SCANS=; the first at byte " << mb.first_loose
                      << ") and were ignored." << std::endl;
    if (mgf->headerBytes() > FASTag::MgfReader::HEADER_SCAN)
      OPENMS_LOG_WARN << "'" << in << "': " << mgf->headerBytes() << " bytes before the first "
                         "BEGIN IONS were ignored (only the first "
                      << FASTag::MgfReader::HEADER_SCAN << " were looked at for a CHARGE= default)."
                      << std::endl;
    // -out_spectra .mzML: TITLE and SCANS (Scan_ID) in the order of the first block that carries either, as for
    // mzPeak (mzpeak_names_in_order, above). The serial reads before the loop (the acquisition probe's first MS2,
    // the tolerance probe's clusters) meet them first when they reach such a block, at any thread count, but not
    // always the first one; past their reach the parallel reads met them, in either order from run to run (a
    // crafted MGF, 2026-12-19). Usually this reads one block.
    if (!out_spectra.empty() && !mzpeak_out) mgf->meetNamesInFileOrder();
  }
  // A random-access vendor reader (Thermo .raw): its scan headers are
  // indexed here, before any output is opened, so an unreadable file or a
  // missing .NET runtime is said up front. Each tagging thread reads
  // through its own clone(), as with OnDiscMSExperiment below. Tagging
  // reads Thermo's centroids (src/ThermoInput.h: set explicitly, the
  // reader's default is profile).
  std::unique_ptr<IMSExperimentRandomAccess> vra;
  std::future<std::unique_ptr<IMSExperimentRandomAccess>> vprof_open;  // -qc_out: the PROFILE reader
  if (thermo_in)
  {
    try
    {
      const auto a = std::chrono::steady_clock::now();
      vra = FASTag::Thermo::open(in, FASTag::Thermo::Representation::CENTROID);
      g_t_open = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
      std::cerr << "Thermo .raw input: " << vra->getNrSpectra() << " scans indexed in "
                << std::round(g_t_open * 10.0) / 10.0
                << " s (OpenMS OnDiscThermoRawExperiment; vendor centroiding on)" << std::endl;
      // -qc_out measures resolution on scans read as acquired, through a
      // second reader (Representation::PROFILE) whose open indexes every
      // scan header again: about as long as the open above. With more than
      // one thread it is opened now, on a thread of its own, while the
      // probes and the tagging loop run (the runtime is up: the open above
      // started it), and taken after the loop; a failed open is reported
      // there, as before. The future waits for the open on every path out
      // of main_(). With -threads 1 it is opened after the loop, as before.
      // A thread that cannot be started leaves the open to after the loop
      // (it is optional: the input is open and fine).
      if (!getStringOption_("qc_out").empty() && read_threads > 1)
      {
        try
        {
          vprof_open = std::async(std::launch::async, [path = in, read_threads] {
#ifdef _OPENMP
            // The reader sizes its read-ahead by the calling thread's OpenMP
            // budget: -threads, as on the main thread.
            omp_set_num_threads(read_threads);
#else
            static_cast<void>(read_threads);
#endif
            return FASTag::Thermo::open(path, FASTag::Thermo::Representation::PROFILE);
          });
        }
        catch (const std::exception&)
        {
          vprof_open = {};
        }
      }
    }
    catch (const Exception::FileNotFound& e)
    {
      OPENMS_LOG_ERROR << e.what() << std::endl;
      return INPUT_FILE_NOT_FOUND;
    }
    catch (const Exception::BaseException& e)
    {
      OPENMS_LOG_ERROR << "Cannot read '" << in << "': " << e.what() << std::endl;
      if (const std::string hint = FASTag::Thermo::runtimeHint(e.what()); !hint.empty())
        OPENMS_LOG_ERROR << hint << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    catch (const std::exception& e)
    {
      OPENMS_LOG_ERROR << "Cannot read '" << in << "': " << e.what() << std::endl;
      if (const std::string hint = FASTag::Thermo::runtimeHint(e.what()); !hint.empty())
        OPENMS_LOG_ERROR << hint << std::endl;
      return INPUT_FILE_CORRUPT;
    }
  }
  // The fast mzML path: our own index-driven reader, which fills the
  // metadata OpenMS's per-spectrum decoder drops and so needs no serial
  // up-front metadata parse (see IndexedMzMLReader.h).
  //
  // Only when -out_spectra is off: writing needs run-level settings
  // (instrument, source files), which this reader deliberately does not
  // read, and getting them means the very pre-pass being avoided.
  //
  // Probed before it is trusted: a reader reporting no MS2-with-precursor
  // in the first spectra is not used, so a file it cannot understand falls
  // back instead of producing a confident nothing. The fallback,
  // OnDiscMSExperiment, loads all spectrum metadata up front: a serial pass
  // that is slow on a large file, but correct.
  // Bruker timsTOF: the facts of analysis.tdf first (SQL only; for a .d.zip
  // that member alone is extracted), so dia-PASEF is refused before the run
  // is unpacked or decoded, then the MS2 spectra into memory. The refusal
  // follows -acquisition_check as the probe below does for other input.
  PeakMap exp;
  if (bruker_in)
  {
    namespace BR = FASTag::Bruker;
    const BR::TdfFacts tdf = BR::facts(in);
    if (!tdf.ok)
    {
      OPENMS_LOG_ERROR << tdf.error << std::endl;
      return tdf.tsf ? INCOMPATIBLE_INPUT_DATA : INPUT_FILE_CORRUPT;
    }
    // stderr, as the acquisition check's own line: stdout's summary is digested.
    std::cerr << "Bruker timsTOF input (analysis.tdf): " << tdf.frames << " frames, " << tdf.ms1_frames
              << " MS1, " << tdf.pasef_frames << " DDA-PASEF MS/MS, " << tdf.dia_frames
              << " dia-PASEF MS/MS; " << tdf.precursors << " precursors, " << tdf.precursors_no_charge
              << " without a charge" << std::endl;
    const std::string acq_check = getStringOption_("acquisition_check");
    if (tdf.dia() && acq_check != "off")
    {
      if (acq_check == "refuse")
      {
        OPENMS_LOG_ERROR << BR::diaRefusalMessage(tdf, in) << std::endl;
        std::cerr << BR::diaRefusalSentinel(tdf) << std::endl;
        return INCOMPATIBLE_INPUT_DATA;
      }
      OPENMS_LOG_WARN << "'" << in << "' is dia-PASEF (" << tdf.dia_windows << " isolation windows); "
                         "tagged anyway as -acquisition_check warn asks: flanks and complements "
                         "will be wrong." << std::endl;
    }
    std::string tmp_dir;
    std::uintmax_t tmp_free = 0;
    if (const std::string err = BR::checkTempSpace(in, tmp_dir, tmp_free); !err.empty())
    {
      OPENMS_LOG_ERROR << err << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    try
    {
      const BR::LoadStats ls = BR::loadMs2(in, exp);
      g_t_open = ls.seconds;
      std::cerr << "Bruker timsTOF input: " << ls.spectra << " MS2 spectra (one per precursor, "
                << "centroided by OpenMS BrukerTimsFile; MS1 frames not decoded) in "
                << std::round(ls.seconds * 10.0) / 10.0 << " s";
      if (!File::isDirectory(BR::normalizePath(in)))
        std::cerr << ", unpacked under " << tmp_dir << " (" << std::round(tmp_free / 1e8) / 10.0
                  << " GB free before)";
      std::cerr << std::endl;
      // Charge 0 stays unknown: -unknown_charge decides how such a spectrum
      // is tagged, and the charge source is reported per spectrum (and the
      // count after the loop, as for any input).
      if (ls.charge_unknown > 0)
        std::cerr << "Bruker timsTOF input: " << ls.charge_unknown << " of " << ls.spectra
                  << " MS2 spectra have no precursor charge (no monoisotopic peak found; their m/z is "
                     "that of the most intense isotope peak); tagged per -unknown_charge "
                  << getStringOption_("unknown_charge") << std::endl;
    }
    catch (const Exception::BaseException& e)
    {
      OPENMS_LOG_ERROR << "Cannot read '" << in << "': " << e.what() << std::endl;
      return INPUT_FILE_CORRUPT;
    }
  }

  std::unique_ptr<FASTag::IndexedMzMLReader> fastmz;
  if (!mzpeak_in && !mgf_in && !bruker_in && !vra && out_spectra.empty())
  {
    const auto opened = std::chrono::steady_clock::now();
    // Live: what the reader says of the stream and of its index comes once the pass has checked the run (after the loop).
    auto candidate = gz_live ? std::move(gz_live_reader) : std::make_unique<FASTag::IndexedMzMLReader>(in, gz_index);
    if (candidate->ok() && (gz_live || candidate->reportsSpectrumMetadata())) fastmz = std::move(candidate);
    if (fastmz && gz_index && !gz_live) say_gz(gz_streamed("FASTag's mzML reader"));
    if (fastmz && !gz_live && fastmz->indexRebuilt())
    {
      const double secs =
          std::chrono::duration<double>(std::chrono::steady_clock::now() - opened).count();
      OPENMS_LOG_WARN << "'" << in << "' has no index, or one that no longer matches the file "
                         "(edited after it was written?); found its "
                      << fastmz->getNrSpectra() << " spectra by scanning it instead ("
                      << std::round(secs * 100.0) / 100.0
                      << " s). Re-index it, e.g. with FileConverter, to skip the scan."
                      << std::endl;
    }
  }

  // OnDiscMSExperiment over an indexed mzML; over a gzip-compressed one, its
  // streamed equivalent (src/GzipMzML.h), which gives the same spectra. Each
  // thread reads through a clone(); the metadata is shared.
  std::unique_ptr<IMSExperimentRandomAccess> ondisc;
  std::shared_ptr<PeakMap> ondisc_meta;
  bool streaming = false;
  // An mzML that FASTag's own reader does not read (under -out_spectra, or
  // turned down above) is read by OpenMS: every spectrum's metadata, or the
  // whole file without a usable index. Since OpenMS/OpenMS#11046 OpenMS
  // refuses a file in which a userParam NAME holds a non-ASCII character (a
  // ParseError, exit 3). Under -out_spectra the error is reported as TOPPBase
  // reports it, then the way out: without -out_spectra FASTag's own reader
  // reads the file. Any other ParseError, and this one where that advice
  // would be wrong (no -out_spectra, or a file FASTag's reader turns down,
  // e.g. a truncated one, which OpenMS reads again without -out_spectra),
  // reaches TOPPBase unchanged.
  try
  {
    if (!mzpeak_in && !mgf_in && !bruker_in && !vra && !fastmz)
    {
      if (gz_in)
      {
        auto od = std::make_unique<FASTag::Gzip::OnDiscMzML>();
        if ((streaming = od->openFile(in, gz_index)))
        {
          ondisc_meta = od->getMetaData();
          ondisc = std::move(od);
          say_gz(gz_streamed(std::string("an OnDiscMSExperiment equivalent (") +
                             (out_spectra.empty() ? "FASTag's mzML reader cannot read it" : "-out_spectra") + ")"));
        }
      }
      else
      {
        auto od = std::make_unique<OnDiscMSExperiment>();
        if ((streaming = od->openFile(in)))
        {
          ondisc_meta = od->getMetaData();
          ondisc = std::move(od);
        }
      }
    }
    if (!streaming && !mzpeak_in && !mgf_in && !bruker_in && !vra && !fastmz)
    {
      OPENMS_LOG_WARN << "'" << in << "' has no usable index; reading it entirely "
                         "into memory. Run FileConverter to write an indexed mzML "
                         "if the file is large." << std::endl;
      FileHandler().loadExperiment(in, exp, {FileTypes::MZML});
      // gzip: OpenMS's XML layer decompresses the file as it parses.
      if (gz_in) say_gz("has no index OpenMS reads, so OpenMS loaded it whole, as it loads such a plain mzML.");
    }
  }
  catch (const Exception::ParseError& e)
  {
    if (out_spectra.empty() || !isNonAsciiMetaName_(e.what())) throw;
    // The test a run without -out_spectra makes above (it throws only InputChanged,
    // the input replaced meanwhile, which main_() reports; a .mzML.gz is read
    // through its gzip index, as there).
    if (FASTag::IndexedMzMLReader own(in, gz_index); !own.ok() || !own.reportsSpectrumMetadata()) throw;
    writeLogError_(std::string("Error: Unable to read file (") + e.what() + ")");
    writeLogError_("-out_spectra reads the input through OpenMS, which refuses an mzML with a non-ASCII "
                   "character in a userParam name. Run FASTag again without -out_spectra: it then reads "
                   "the file with its own mzML reader, which accepts such names. To write the spectra as "
                   "well, replace those characters in the userParam names first.");
    return INPUT_FILE_CORRUPT;
  }
  // Spectrum i of an mzML input: the per-spectrum reader or the fully
  // loaded map. For the SERIAL callers only; the tagging loop gives each
  // thread its own reader. (mzPeak is read through mzs, MzPeakInput.)
  auto read_spectrum = [&](Size i) -> MSSpectrum {
    if (mgf) return mgf->getSpectrum(i);
    if (vra) return vra->getSpectrum(i);
    if (fastmz)
      return fastmz->getSpectrum(i, by_analyzer ? FASTag::IndexedMzMLReader::ALL_FIELDS |
                                                      FASTag::IndexedMzMLReader::STEP0_SCAN_EXTRAS
                                                : FASTag::IndexedMzMLReader::ALL_FIELDS);
    return streaming ? ondisc->getSpectrum(i) : exp[i];
  };
  size_t n_total = streaming ? ondisc->getNrSpectra() : exp.size();
  if (mzs) n_total = mzs->size();
  if (fastmz) n_total = fastmz->getNrSpectra();
  if (mgf) n_total = mgf->getNrSpectra();
  if (vra) n_total = vra->getNrSpectra();

  t_step = step_("open", t_step);
  // The analyzer of each spectrum (RunQC::factsOf): -qc_out counts MS2 per
  // analyzer and, 1.15.5, -tolerance_by_analyzer picks each MS2 spectrum's
  // tolerance from it. Built from the run's header once, by the function
  // -dump_spectrum builds its map with (Probe::analyzerMap, #182).
  FASTag::RunQC::InstrumentMap run_imap;
  if (by_analyzer || !getStringOption_("qc_out").empty() || silac3_on)
  {
    const Instrument* run_instrument = nullptr;
    std::shared_ptr<const ExperimentalSettings> vra_settings;
    if (mzs) run_instrument = &mzs->settings().getInstrument();
    else if (vra)  // Thermo .raw: the reader's run settings (no mzML header to read)
    {
      if ((vra_settings = vra->getExperimentalSettings())) run_instrument = &vra_settings->getInstrument();
    }
    else if (bruker_in) run_instrument = &exp.getInstrument();
    else if (!mgf_in && !fastmz && !streaming) run_instrument = &exp.getInstrument();
    const bool mzml_head = !mzs && !vra && !bruker_in && !mgf_in;
    run_imap = FASTag::Probe::analyzerMap(mzml_head ? in : std::string(), run_instrument);
  }
  // Is MS2 spectrum @p s ion trap? (filter string, then the scan's or the
  // run's instrument configuration; RunQC::isIonTrap, as -dump_spectrum)
  const auto is_itms = [&run_imap](const MSSpectrum& s) { return FASTag::RunQC::isIonTrap(s, run_imap); };

  // The complement probes' candidates (scan_candidates, below): a uniform
  // draw of 4x the probe size over all spectra, made here because an mzPeak
  // run screens it in the acquisition check's pass.
  const bool probe_candidates = compl_auto || by_analyzer;
  const Size compl_probe_want = static_cast<Size>(FASTag::Cli::Fixed::COMPLEMENT_PROBE);
  const FASTag::SampleMask probe_cand =
      probe_candidates ? FASTag::sampleByCount(n_total, std::min<Size>(n_total, 4 * compl_probe_want), 0x434F4D50u)
                       : FASTag::SampleMask();
  // mzPeak: which drawn candidates a probe can accept, from their metadata
  // alone, in one metadata-only pass: the acquisition check's when it runs,
  // else one of its own (scan_candidates). Only those are then decoded with
  // peaks. It accepts what scan_candidates(compl_auto, by_analyzer) accepts
  // but for the emptiness test, which needs the peaks (and is made on the
  // full read). Empty after a failed pass, whose error is not reported: the
  // reads the pass replaces (the acquisition check's own probe, every drawn
  // candidate with peaks) then run, and report what they find as they did
  // without it.
  std::optional<FASTag::MzPeakScreen> mzpeak_screen;
  bool mzpeak_screened = false;
  double mzpeak_pass_s = 0;  // the screen and the candidates' peak pass
  const auto screen_mzpeak = [&](const FASTag::Acquisition::ProbeLimits* limits) {
    const auto a = std::chrono::steady_clock::now();
    mzpeak_screened = true;
    try
    {
      // Test hook (test/mzpeak_passes_test.sh, test/acquisition_cli_test.sh,
      // with FASTAG_TEST_HOOKS=1): the pass fails, before it opens the archive.
      const char* hooks = std::getenv("FASTAG_TEST_HOOKS");
      if (hooks && std::strcmp(hooks, "1") == 0 && std::getenv("FASTAG_TEST_FAIL_MZPEAK_SCREEN"))
        throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, in,
                                    "FASTAG_TEST_FAIL_MZPEAK_SCREEN: the metadata pass fails");
      // (random access: the keep test runs on several threads at once; is_itms reads run_imap only)
      mzpeak_screen = mzs->screen(
          mzpeak_decode_threads, probe_cand,
          [&](const MSSpectrum& s) {
            return s.getMSLevel() == 2 && !s.getPrecursors().empty() && (compl_auto || (by_analyzer && is_itms(s)));
          },
          limits);
    }
    catch (const Exception::BaseException&)
    {
      mzpeak_screen.reset();
    }
    mzpeak_pass_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
  };

  t_step = step_("run_header", t_step);
  // ---- 1.12 E: acquisition check (#7) ------------------------------------

  // Raw DIA is refused HERE: after the reader is chosen and before any
  // output is opened, so a refused run leaves every file that existed
  // before it untouched. A metadata-only probe over the first MS2, through
  // the reader the run uses (the export's reader under -out_spectra, so
  // nothing new is read from the spectra it writes), then the pure
  // classifier of src/Acquisition.h. -stream is not checked (returned
  // above). The thresholds are frozen (validation-registry.tsv E7-09).
  {
    namespace Acq = FASTag::Acquisition;
    const std::string acq_check = getStringOption_("acquisition_check");
    if (acq_check != "off")
    {
      // The probe itself (reader, header provenance, limits) is
      // Acq::probeRun(), shared with probeFile() for callers without a
      // FASTag run; only the decision is made here.
      Acq::ProbeSource src;
      src.mzpeak = mzpeak_in;
      src.mzpeak_threads = mzpeak_decode_threads;
      src.mzpeak_input = mzs.get();
      src.mgf = mgf.get();
      src.fastmz = fastmz.get();
      src.ra = vra.get();
      src.bruker = bruker_in;
      if (streaming) src.ondisc_meta = ondisc_meta.get();
      else src.exp = &exp;
      src.n_total = n_total;
      const auto probe_spectra = static_cast<size_t>(getIntOption_("acquisition_probe_spectra"));
      // mzPeak with a complement probe ahead: one metadata pass collects
      // this probe's MS2 (as probeMzPeakMetadata() does) and screens the
      // probe's candidates. It reads every spectrum, where this probe stops
      // after its MS2, so when it fails this probe reads the run itself:
      // the call, the refusal or the error are then the probe's own.
      Acq::ProbeResult probe;
      if (mzs && probe_candidates)
      {
        const Acq::ProbeLimits lim = Acq::probeLimits(probe_spectra);
        screen_mzpeak(&lim);
      }
      if (mzpeak_screen)
      {
        probe.ms2 = mzpeak_screen->ms2;
        probe.call = Acq::classifyAcquisition(probe.ms2);
      }
      else probe = Acq::probeRun(in, src, probe_spectra);
      if (probe.input_changed) std::rethrow_exception(probe.input_changed);  // main_() says what changed, once
      if (!probe.ok && gz_live && gz_index->failed()) return gz_failure(gz_index->error());
      if (!probe.ok)
      {
        OPENMS_LOG_ERROR << probe.error << std::endl;
        return INPUT_FILE_CORRUPT;
      }
      const Acq::AcqCall& call = probe.call;
      run_meta.acquisition = Acq::modeName(call);
      run_meta.acquisition_why = call.why;
      // INFO on stderr only: nothing new may reach stdout or match the
      // summary line the gate digests.
      std::cerr << Acq::infoLine(call) << std::endl;
      if (call.mode == Acq::Mode::DIA)
      {
        if (acq_check == "refuse")
        {
          OPENMS_LOG_ERROR << Acq::refusalMessage(call, in) << std::endl;
          std::cerr << Acq::refusalSentinel(call) << std::endl;
          return INCOMPATIBLE_INPUT_DATA;
        }
        OPENMS_LOG_WARN << Acq::taggedAnywayMessage(call, in) << std::endl;
      }
      else if (call.warn)
      {
        OPENMS_LOG_WARN << Acq::warningMessage(call, in) << std::endl;
      }
    }
  }

  t_step = step_("acq_check", t_step);
  // #15 phase B: whether the tag TSV and the census carry an ion_series
  // column. Under cz always; under auto when some MS2 of the run is
  // electron activated -- found by a metadata-only scan here, before any
  // output opens, that stops at the first one -- so a collisional run
  // under auto writes exactly what by writes. MGF and mzPeak carry no
  // activation (IonSeries.h): auto reads them as b/y, without the column.
  bool ion_column = ion_mode == FASTag::IonSeries::Mode::CZ;
  if (ion_mode == FASTag::IonSeries::Mode::AUTO && FASTag::IonSeries::autoReadsActivation(mzpeak_in, mgf_in))
  {
    std::shared_ptr<PeakMap> od_meta;
    if (!fastmz && streaming) od_meta = ondisc_meta;
    FASTag::IonSeries::ActivationCounts scan;
    for (size_t i = 0; i < n_total && scan.of(FASTag::IonSeries::Activation::ELECTRON) == 0
                       && !(hybrid_both && scan.of(FASTag::IonSeries::Activation::HYBRID) > 0); ++i)
    {
      MSSpectrum head;
      // Activation and filter string only (1.12.2): all activationClass() reads.
      if (fastmz) head = fastmz->getSpectrumMetadata(i, FASTag::IndexedMzMLReader::ACTIVATION_FIELDS);
      else if (vra) head = FASTag::Thermo::ms2Metadata(*vra, i);
      else if (od_meta) { if (i < od_meta->size()) head = (*od_meta)[i]; }
      else if (i < exp.size()) head = exp[i];
      if (head.getMSLevel() == 2) scan.add(FASTag::IonSeries::activationClass(head));
    }
    ion_column = FASTag::IonSeries::seriesColumn(ion_mode, scan, hybrid_both);
  }
  // The census layout of this run (Census::header() reads it; so does
  // -census_ids, which takes that header as the table's layout).
  FASTag::Census::runColumns().ion_series = ion_column;
  t_step = step_("ion_scan", t_step);
  // 1.16 item 4: -census_score adds the pre-filter columns (and, after the
  // run, ident_score).
  const bool census_score_on = censusOn_() && getFlag_("census_score");
  FASTag::Census::runColumns().score = census_score_on;
  // -census_mirror_check (opt-in): fold a spectrum whose database-oriented
  // tags place the same residues as mirror images (Census::mirrorConflict).
  // Without -fasta no tag has a database orientation: the switch is not read
  // (the ignored-option warning says so) and adds no summary row.
  const bool census_mirror_on = censusOn_() && getFlag_("census_mirror_check") && !getStringOption_("fasta").empty();

  // Subsampling selection and the tolerance probe's spectra (draw_run_samples
  // above; mzPeak drew them at its open).
  if (!mzs) draw_run_samples(n_total);
  if (subsampling)
  {
    OPENMS_LOG_INFO << "Subsampling: tagging "
                    << std::count(sample_mask.begin(), sample_mask.end(), char(1)) << " of " << n_total
                    << " input spectra (seed " << subsample_seed << ")" << std::endl;
  }

  // ---- phase 5: tolerance probe and output collision check --------------

  // Warn when the fragment tolerance looks far too tight for the data.
  //
  // A high-resolution tolerance on low-resolution data is silent, and looks
  // exactly like a bad file. Measured on an ion-trap MS2 run: 3,007 tags at
  // 20 ppm against 824,959 at 0.3 Da -- a factor of 274, with nothing in the
  // output to suggest the setting was at fault rather than the spectra.
  //
  // The analyser is not read from run-level metadata, because the fast reader
  // path deliberately does not load it. Infer resolution from the peaks
  // instead: an ion trap cannot place two peaks closer than roughly 0.2-0.3 Th,
  // while an Orbitrap or TOF routinely does. If the closest pair anywhere in
  // the sample is still many times the tolerance, no real fragment can be
  // matched at that tolerance either. The sample is probe_idx
  // (draw_run_samples).
  auto tolerance_probe = [&](auto&& read)
  {
    // The FIRST closest pair, in cluster order.
    double tightest = std::numeric_limits<double>::max();
    double at_mz = 0;
    for (const Size i : probe_idx)
    {
      MSSpectrum s = read(i);
      if (s.getMSLevel() != 2 || s.size() < 8) continue;
      s.sortByPosition();
      for (Size j = 1; j < s.size(); ++j)
      {
        const double d = s[j].getMZ() - s[j - 1].getMZ();
        if (d > 0 && d < tightest) { tightest = d; at_mz = s[j].getMZ(); }
      }
    }
    if (at_mz > 0)
    {
      const double tol = p.tol_ppm ? at_mz * p.frag_tol * 1e-6 : p.frag_tol;
      // 1.15.5: under -tolerance_by_analyzer on, ion-trap spectra with
      // analyzer information get their own tolerance; MGF carries none.
      if (tol > 0 && tightest > 20.0 * tol && tol_probe_on)
      {
        OPENMS_LOG_WARN
          << "No two peaks anywhere in this file are closer than " << tightest
          << " Th, yet the fragment tolerance is " << tol << " Th near m/z "
          << at_mz << ". That is what low-resolution (ion trap) MS2 read with a "
                      "high-resolution tolerance looks like, and it yields almost "
                      "no tags for a reason the output cannot show. If the MS2 is "
                      "ion trap, try -fragment_tolerance 0.3 "
                      "-fragment_tolerance_unit Da." << std::endl;
      }
    }
  };
  const auto t_probe_a = std::chrono::steady_clock::now();
  // mzPeak input runs its probe after the loop, on copies the reader keeps
  // aside (probe_idx, given at the open: streamed, copied as the stream
  // passes them; by index, read on request when the loop did not take them).
  // Without tol_probe_on nothing is read for it.
  if (!mzs && tol_probe_on && !gz_live) tolerance_probe(read_spectrum);
  t_step = step_("tol_probe", t_step);

  // 1.13 item 15: -complement_tolerance_unit auto (src/ComplementTol.h).
  // A probe of up to -complement_probe MS2 spectra, drawn uniformly over
  // the run with a fixed seed and read as the tagging pass reads them, is
  // tagged at seed length ComplTol::AUTO_PROBE_LENGTH with the default
  // preprocessing and search settings (ComplTol::probeParam: one file, one
  // window, whatever -tag_length or -no_deisotope) and the complement
  // window set to the whole measurement window, at the header charge (the precursor
  // hypotheses of -unknown_charge and -isotope_error are not probed);
  // the rank-1 tags at or below ComplTol::AUTO_MAX_EVALUE give the signed
  // complement errors, and their floor-corrected median and MAD give the
  // window (|median| + 1.96 x 1.4826 x MAD). Too few
  // pairs keep -complement_tolerance (Da). Not reached under Da or fragment.
  // The complement errors of a probe, tagged with ComplTol::probeParam of
  // @p by_base (and @p cz_base for spectra the tagging pass reads as
  // c/z-dot): the estimate and the number of confident probe spectra.
  // Shared by the run's auto window and, 1.15.5, the ion-trap window of
  // -tolerance_by_analyzer.
  struct ComplProbe
  {
    FASTag::ComplTol::Estimate est;
    Size n_conf = 0;
  };
  // The probes read through readers of their own, one per OpenMP thread,
  // made on first use and dropped after the probes (as the tagging loop
  // gives each thread its own reader): the main reader stays as it was.
  // Thermo .raw: one clone of the input's reader per thread.
  std::vector<std::unique_ptr<IMSExperimentRandomAccess>> thermo_probe_readers(static_cast<size_t>(read_threads));
  const auto thermo_probe_reader = [&]() -> IMSExperimentRandomAccess& {
    std::unique_ptr<IMSExperimentRandomAccess>& r = thermo_probe_readers.at(static_cast<size_t>(omp_get_thread_num()));
    if (!r) r = vra->clone();
    return *r;
  };
  std::vector<std::unique_ptr<FASTag::IndexedMzMLReader>> probe_freaders(static_cast<size_t>(read_threads));
  std::vector<std::unique_ptr<FASTag::MgfReader>> probe_mreaders(static_cast<size_t>(read_threads));
  std::vector<std::unique_ptr<IMSExperimentRandomAccess>> probe_oreaders(static_cast<size_t>(read_threads));
  // Spectrum i as read_spectrum() reads it, from inside a parallel region
  // (not mzPeak, which the probes read in a pass of their own).
  const auto probe_read = [&](Size i) -> MSSpectrum {
    const size_t t = static_cast<size_t>(omp_get_thread_num());
    if (mgf)
    {
      std::unique_ptr<FASTag::MgfReader>& r = probe_mreaders.at(t);
      if (!r) r = std::make_unique<FASTag::MgfReader>(*mgf);
      return r->getSpectrum(i);
    }
    if (vra) return thermo_probe_reader().getSpectrum(i);
    if (fastmz)
    {
      std::unique_ptr<FASTag::IndexedMzMLReader>& r = probe_freaders.at(t);
      if (!r) r = std::make_unique<FASTag::IndexedMzMLReader>(*fastmz);
      return r->getSpectrum(i, by_analyzer ? FASTag::IndexedMzMLReader::ALL_FIELDS |
                                                 FASTag::IndexedMzMLReader::STEP0_SCAN_EXTRAS
                                           : FASTag::IndexedMzMLReader::ALL_FIELDS);
    }
    if (streaming)
    {
      std::unique_ptr<IMSExperimentRandomAccess>& r = probe_oreaders.at(t);
      if (!r) r = ondisc->clone();
      return r->getSpectrum(i);
    }
    return exp[i];
  };
  // The probe readers' direct decoding, handed back to the main reader as
  // its own serial reads of the same spectra would have left it (speed
  // only: both decoders give the same spectrum bit for bit).
  const auto settle_probe_readers = [&]() {
    if (!fastmz) return;
    std::size_t n_direct = 0, n_openms = 0;
    for (const auto& r : probe_freaders)
      if (r)
      {
        n_direct += r->directDecoded();
        n_openms += r->openmsDecoded();
      }
    if (n_direct == 0 && n_openms >= FASTag::IndexedMzMLReader::DIRECT_PROBE) fastmz->setDirectDecoding(false);
  };
  // Thermo .raw: a picked scan is read in full (with its parent MS1 for the
  // precursor intensity) only now, while the candidate pass read its
  // metadata and peaks. As the probe read every picked scan in full before
  // anything else used it, so does this, right after the pick (in parallel,
  // the first failure in probe order rethrown): a scan whose full read fails
  // stops the run here, as before, also when no measurement follows (a
  // given complement window) and before the ion-trap checks. Other readers
  // read a picked spectrum as the candidate pass did.
  const auto check_picked = [&](const std::vector<Size>& picked) {
    if (!vra) return;
    const int team = read_threads;
    static_cast<void>(team);  // used by the pragma only
    std::vector<std::exception_ptr> failed(picked.size());
#pragma omp parallel for schedule(dynamic, 1) num_threads(team)
    for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(picked.size()); ++k)
    {
      try
      {
        static_cast<void>(thermo_probe_reader().getSpectrum(picked[static_cast<Size>(k)]));
      }
      catch (...)
      {
        failed[static_cast<Size>(k)] = std::current_exception();
      }
    }
    for (const std::exception_ptr& e : failed)
      if (e) std::rethrow_exception(e);
  };
  // A probe's spectra, by index into the run: read (and sorted) by the
  // thread that tags each one, so no more than one spectrum per thread is
  // held at a time. mzPeak input: the copies its probe pass keeps (held).
  // The first failure in probe order is rethrown after the loop.
  std::map<Size, MSSpectrum> held;  // mzPeak: the accepted candidates, as read
  const auto measure_complement = [&](const std::vector<Size>& picked, const FASTag::Param& by_base,
                                      const FASTag::Param* cz_base, double window) {
    namespace CT = FASTag::ComplTol;
    const int team = read_threads;
    static_cast<void>(team);  // used by the pragma only
    const FASTag::Param probe_by = CT::probeParam(by_base, window);
    const FASTag::Tables probe_tab_by(probe_by);
    const bool any_cz = cz_base != nullptr;
    const FASTag::Param probe_cz = any_cz ? CT::probeParam(*cz_base, window) : probe_by;
    const FASTag::Tables probe_tab_cz(probe_cz);
    std::vector<std::vector<double>> per_spec(picked.size());
    std::vector<char> confident(picked.size(), 0);
    // An exception must not leave the OpenMP region (std::terminate): each
    // iteration stores its own and the first is rethrown after the loop.
    std::vector<std::exception_ptr> probe_failed(picked.size());
#pragma omp parallel for schedule(dynamic, 1) num_threads(team)
    for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(picked.size()); ++k)
    {
      try
      {
        const Size idx = picked[static_cast<Size>(k)];
        MSSpectrum s = mzs || itms_beside ? held.at(idx) : probe_read(idx);
        s.sortByPosition();
        const Precursor& pc = s.getPrecursors().front();
        // The series rule of the tagging pass (IonSeries::seriesInRun).
        const FASTag::IonSeries::Series sr =
            FASTag::IonSeries::seriesInRun(ion_mode, FASTag::IonSeries::activationClass(s), ion_column);
        const bool cz = any_cz && sr == FASTag::IonSeries::Series::CZ;
        const FASTag::Param& pp = cz ? probe_cz : probe_by;
        const std::vector<FASTag::Tag> tg =
            FASTag::tagSpectrum(s, pc.getMZ(), pc.getCharge(), pp, cz ? probe_tab_cz : probe_tab_by);
        if (tg.empty() || !(tg.front().evalue <= CT::AUTO_MAX_EVALUE)) continue;
        confident[static_cast<Size>(k)] = 1;
        const MSSpectrum prep = FASTag::preparedPeaks(s, pc.getMZ(), pc.getCharge(), pp);
        CT::collectErrors(prep, pc.getMZ(), pc.getCharge(), tg.front(), FASTag::ComplementSpec::fromParam(pp),
                          window, per_spec[static_cast<Size>(k)]);
      }
      catch (...)
      {
        probe_failed[static_cast<Size>(k)] = std::current_exception();
      }
    }
    for (const std::exception_ptr& e : probe_failed)
      if (e) std::rethrow_exception(e);
    std::vector<double> errors;
    for (const auto& v : per_spec) errors.insert(errors.end(), v.begin(), v.end());
    ComplProbe r;
    r.est = CT::estimate(errors, window);
    r.n_conf = static_cast<Size>(std::count(confident.begin(), confident.end(), char(1)));
    return r;
  };
  // The probe draws: a uniform draw of 4x the probe size over all spectra
  // (MS1 included; the level is known only once read), every one read; of
  // the MS2 among them that a probe accepts, a second uniform draw keeps the
  // probe size (ComplTol::pickProbe), so the probe spans the whole run.
  // The run's auto window accepts every MS2 with peaks and a precursor, the
  // ion-trap window those of them that are ion trap: both draw the same
  // candidates (same size, same seed), so one pass reads them for both, in
  // parallel; the first failure in index order is rethrown, as the serial
  // read would. mzPeak input reads the candidates before the loop
  // (mzs->read(): streamed, in a pass of its own, readMzPeakSpectra; by
  // index, only them; centroided as the loop centroids) and keeps the
  // accepted ones, so the probe is the one the same run read as mzML
  // draws. Its wall time, with the screen's, goes to mzpeak_pass_s.
  struct ProbeCandidates
  {
    std::vector<Size> all;   ///< accepted for the run's auto window
    std::vector<Size> itms;  ///< accepted for the ion-trap window
  };
  const auto scan_candidates = [&](bool want_all, bool want_itms) {
    // A local for the num_threads clauses: MSVC's OpenMP does not resolve a
    // captured variable there. Beside the loop (itms_beside) one thread: it
    // reads the candidates in order as the pass reaches them, and keeps the
    // accepted ones (held), so the measurement reads none again.
    const int team = itms_beside ? 1 : read_threads;
    static_cast<void>(team);  // used by the pragmas only
    const FASTag::SampleMask& cand = probe_cand;
    const auto base = [](const MSSpectrum& s) {
      return s.getMSLevel() == 2 && !s.empty() && !s.getPrecursors().empty();
    };
    ProbeCandidates out;
    std::vector<Size> cand_idx;
    if (mzs)
    {
      // Only the candidates the screen kept are read (the pass still
      // decodes the whole archive). When it kept none -- the ion-trap probe
      // of a run without ion-trap MS2 -- there is no pass, as under
      // -uniform_tolerance: a corrupt peak array is then found by the
      // tagging stream, after the outputs are staged. The run still exits
      // INPUT_FILE_CORRUPT and drops its outputs, but a refusal checked in
      // between (a -census_ids file refused on load, an argument refusal, an
      // output that cannot be written, the per-peak ion-mobility refusal of
      // -out_spectra .mzpeak) may be reported first. Without a screen (its
      // pass failed) every candidate is read, and this pass reports the
      // error.
      if (!mzpeak_screened) screen_mzpeak(nullptr);
      const auto a = std::chrono::steady_clock::now();
      if (mzpeak_screen) cand_idx = std::move(mzpeak_screen->kept);
      else
        for (Size i = 0; i < n_total; ++i)
          if (cand[i]) cand_idx.push_back(i);
      if (mzpeak_screen && cand_idx.empty()) return out;
      Size k = 0;
      mzs->read(
          mzpeak_decode_threads, cand_idx,
          [&](MSSpectrum& s) {
            const Size i = cand_idx[k++];
            if (!base(s)) return;
            const bool all = want_all;
            const bool it = want_itms && is_itms(s);
            if (!all && !it) return;
            if (all) out.all.push_back(i);
            if (it) out.itms.push_back(i);
            held.emplace(i, std::move(s));
          },
          pick_mzpeak);
      mzpeak_pass_s += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
      return out;
    }
    // Per candidate: 1 accepted by the auto window, 2 by the ion-trap window.
    std::vector<char> passed;
    std::vector<std::exception_ptr> failed;
    if (vra)
    {
      // Thermo .raw: what the acceptance reads but the peaks is in the scan
      // header (the MS level is indexed; precursors, filter string and
      // instrument configuration come with the metadata, which decodes no
      // peaks -- and, unlike a full read, no parent MS1 for the precursor
      // intensity). Only a scan a probe still wants has its peaks read
      // (alone) for the emptiness test, so a run whose MS2 no probe wants
      // decodes nothing. The decision is the one on the scan as read.
      for (Size i = 0; i < n_total; ++i)
        if (cand[i] && vra->getSpectrumMSLevel(i) == 2) cand_idx.push_back(i);
      passed.assign(cand_idx.size(), 0);
      failed.resize(cand_idx.size());
#pragma omp parallel for schedule(dynamic, 16) num_threads(team)
      for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(cand_idx.size()); ++k)
      {
        const Size uk = static_cast<Size>(k);
        try
        {
          IMSExperimentRandomAccess& r = thermo_probe_reader();
          const MSSpectrum head = FASTag::Thermo::ms2Metadata(r, cand_idx[uk]);
          if (head.getMSLevel() != 2 || head.getPrecursors().empty()) continue;
          const char m = static_cast<char>((want_all ? 1 : 0) | (want_itms && is_itms(head) ? 2 : 0));
          if (m == 0) continue;
          passed[uk] = r.getSpectrumPeaks(cand_idx[uk]).empty() ? 0 : m;
        }
        catch (...)
        {
          failed[uk] = std::current_exception();  // an exception must not leave the region
        }
      }
    }
    else
    {
      for (Size i = 0; i < n_total; ++i)
        if (cand[i]) cand_idx.push_back(i);
      passed.assign(cand_idx.size(), 0);
      failed.resize(cand_idx.size());
#pragma omp parallel for schedule(dynamic, 4) num_threads(team)
      for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(cand_idx.size()); ++k)
      {
        const Size uk = static_cast<Size>(k);
        try
        {
          MSSpectrum s = probe_read(cand_idx[uk]);
          if (!base(s)) continue;
          passed[uk] = static_cast<char>((want_all ? 1 : 0) | (want_itms && is_itms(s) ? 2 : 0));
          if (itms_beside && (passed[uk] & 2)) held.emplace(cand_idx[uk], std::move(s));  // (one thread)
        }
        catch (...)
        {
          failed[uk] = std::current_exception();  // an exception must not leave the region
        }
      }
    }
    for (Size k = 0; k < cand_idx.size(); ++k)
    {
      if (failed[k]) std::rethrow_exception(failed[k]);
      if (passed[k] & 1) out.all.push_back(cand_idx[k]);
      if (passed[k] & 2) out.itms.push_back(cand_idx[k]);
    }
    if (!gz_live) t_step = step_("probe_scan", t_step);  // live: beside the main thread's steps
    return out;
  };
  // Live with -tolerance_by_analyzer: the ion-trap probe draws its candidates beside the loop (itms_beside, below).
  const ProbeCandidates probe_cands =
      probe_candidates && !itms_beside ? scan_candidates(compl_auto, by_analyzer) : ProbeCandidates();
  if (compl_auto)
  {
    namespace CT = FASTag::ComplTol;
    const double window = CT::measurementWindow(p.frag_tol, p.tol_ppm);
    const std::vector<Size> probe_specs = CT::pickProbe(probe_cands.all, compl_probe_want, 0x50524F42u);
    check_picked(probe_specs);
    const ComplProbe cp =
        measure_complement(probe_specs, len_params.front(), len_params_cz.empty() ? nullptr : &len_params_cz.front(),
                           window);
    const CT::Estimate& est = cp.est;
    const Size n_conf = cp.n_conf;
    // -complement_tolerance is the fallback and the lower bound
    // (ComplTol::inForce): auto only widens the window.
    const double fallback = p.complement_tol;
    const double in_force = CT::inForce(est, fallback);
    const bool raised = est.ok && in_force > est.tol;
    const std::string source = !est.ok ? "fallback" : raised ? "lower_bound" : "measured";
    if (in_force != fallback)
    {
      p.complement_tol = in_force;
      for (FASTag::Param& lp : len_params) lp.complement_tol = in_force;
      for (FASTag::Param& lp : len_params_cz) lp.complement_tol = in_force;
      p_cz.complement_tol = in_force;
      hyp_cs = FASTag::ComplementSpec::fromParam(p);
      hyp_cs_cz = FASTag::ComplementSpec::fromParam(p_cz);
    }
    // stderr, not stdout (nothing new may reach stdout or the gate's
    // summary line); the same values go to every Versioned run report
    // (format 6 rows) and to the -out_spectra mzML provenance below. The
    // window in force at full precision, so it can be given back as
    // -complement_tolerance and reproduce the run.
    const auto full = [](double v) {
      std::ostringstream o;
      o << std::setprecision(17) << v;
      return o.str();
    };
    const std::string tol_txt = full(in_force);
    std::ostringstream probe_txt;
    probe_txt << probe_specs.size() << " MS2, " << n_conf << " confident tags, " << est.n << " pairs within "
              << window << " Da (signal " << std::lround(est.signal);
    if (est.ok) probe_txt << ", median error " << est.median << " Da, MAD " << est.mad << " Da";
    probe_txt << ")";
    std::cerr << "Complement tolerance (auto): ";
    if (!est.ok) std::cerr << "not measured, using the fallback " << tol_txt << " Da";
    else
      std::cerr << "measured " << full(est.tol) << " Da, in force " << tol_txt << " Da"
                << (raised ? " (not below the floor of -complement_window auto)" : "");
    std::cerr << "; probe " << probe_txt.str() << (est.ok ? std::string() : "; " + est.why) << std::endl;
    run_meta.complement_tol_auto = true;
    run_meta.complement_tol_measured = est.ok;
    run_meta.complement_tol = in_force;
    run_meta.complement_tol_source = source;
    run_meta.complement_tol_measured_value = est.ok ? est.tol : 0.0;
    run_meta.complement_tol_window = window;
    run_meta.complement_probe_ms2 = probe_specs.size();
    run_meta.complement_probe_confident = n_conf;
    run_meta.complement_probe_pairs = est.n;
    run_meta.complement_probe_signal = est.signal;
    run_meta.complement_probe_median = est.median;
    run_meta.complement_probe_mad = est.mad;
    run_meta.complement_tol_why = est.why;
    compl_auto_rec_.on = true;
    compl_auto_rec_.tol = tol_txt;
    compl_auto_rec_.source = source;
    compl_auto_rec_.measured = est.ok ? full(est.tol) : std::string();
    compl_auto_rec_.probe = probe_txt.str() + (est.ok ? std::string() : "; " + est.why);
  }

  t_step = step_("compl_probe", t_step);
  // 1.15.5 change B (-tolerance_by_analyzer on): ion-trap MS2 spectra are
  // tagged with -fragment_tolerance_itms (Da). Their complement window
  // follows change A: a complement option given on the command line is kept;
  // otherwise the window is measured (auto) on a probe of the run's
  // ion-trap spectra only, so a mixed run measures each analyzer class on
  // its own spectra. A run whose probe draw has no ion-trap spectrum keeps
  // every Param as before (byte-identical tags); an ion-trap spectrum found
  // later in such a run still gets the ion-trap tolerance, with the
  // -complement_tolerance window. Not under -stream. mzPeak input draws the
  // same probe and reads it before the loop (scan_candidates: streamed, in a
  // pass of its own; by index, only the candidates); an
  // archive without filter strings or analyzer metadata (OpenMS before
  // OpenMS/OpenMS#10955 drops the filter string) finds no ion-trap MS2 and
  // keeps its tags.
  //
  // 1.24.x, live gzip input (itms_beside): the probe runs on a thread of its
  // own beside the loop, from the candidates' scan on, and builds the
  // ion-trap tables; an ion-trap MS2 waits for them (itms_wait, in the
  // loop), every other spectrum is tagged meanwhile. Its line is printed
  // after the loop. The resolution check cannot refuse there: gz_live is
  // off when it would.
  itms_on_ = false;
  const auto itms_probe = [&](const ProbeCandidates& cands) -> ExitCodes {
    namespace CT = FASTag::ComplTol;
    const std::vector<Size> it_specs = CT::pickProbe(cands.itms, compl_probe_want, 0x50524F42u);
    check_picked(it_specs);
    if (!itms_beside) t_step = step_("itms_draw", t_step);
    // 1.20.1 (G3): -isotope_error's resolution check (Hyp::validate, phase 1)
    // saw -fragment_tolerance only; the run's ion-trap MS2 are tagged at
    // -fragment_tolerance_itms. Refused when the probe finds them, before
    // any output is opened.
    if (!it_specs.empty())
    {
      if (const std::string herr = FASTag::Hyp::validate(hyp_param, itms_tol, false); !herr.empty())
      {
        OPENMS_LOG_ERROR << herr << " Its ion-trap MS2 are tagged at -fragment_tolerance_itms (the per-analyser tolerance, the "
                                    "default): give -fragment_tolerance_itms below 0.05, or -uniform_tolerance."
                         << std::endl;
        return ILLEGAL_PARAMETERS;
      }
    }
    // (std::cerr's precision is restored: every number printed after this
    // line had 2 significant digits, the run's "Tolerance by analyzer: ...
    // tagged at" line and the FASTAG_TIMING lines included)
    if (mzs)
    {
      const std::streamsize precision = std::cerr.precision();
      std::cerr << "Tolerance by analyzer: mzPeak probe pass " << std::fixed << std::setprecision(2) << mzpeak_pass_s
                << std::defaultfloat << std::setprecision(precision) << " s" << std::endl;
    }
    FASTag::Param base_it = len_params.front();
    base_it.frag_tol = itms_tol;
    base_it.tol_ppm = false;
    // 1.20.1 (G4): -complement_tolerance_unit auto given explicitly means
    // what the default auto means: the ion-trap window is measured on the
    // ion-trap probe (-complement_tolerance the fallback and lower bound),
    // not taken from the window measured at -fragment_tolerance.
    const bool compl_given = compl_window_.kind == FASTag::Cli::ComplementWindow::Kind::DA ||
                             compl_window_.kind == FASTag::Cli::ComplementWindow::Kind::FRAGMENT;
    double it_compl = p.complement_tol;   // a given -complement_window (Da) or the run's auto window
    std::string it_source = compl_given ? "given" : "fallback";
    if (!compl_given)
    {
      // As ComplTol::inForce: -complement_tolerance is the fallback and lower bound.
      it_compl = compl_window_.da;
      base_it.complement_tol_mode = FASTag::ComplementTolMode::DA;
      base_it.complement_tol = it_compl;
      if (!it_specs.empty())
      {
        const double window = CT::measurementWindow(itms_tol, false);
        FASTag::Param cz_it;
        if (!len_params_cz.empty())
        {
          cz_it = len_params_cz.front();
          cz_it.frag_tol = itms_tol;
          cz_it.tol_ppm = false;
        }
        const ComplProbe cp = measure_complement(it_specs, base_it, len_params_cz.empty() ? nullptr : &cz_it, window);
        it_compl = CT::inForce(cp.est, it_compl);
        it_source = !cp.est.ok ? "fallback" : it_compl > cp.est.tol ? "lower_bound" : "measured";
        itms_log_ = "probe " + std::to_string(it_specs.size()) + " ion-trap MS2, " + std::to_string(cp.n_conf) +
                    " confident tags, " + std::to_string(cp.est.n) + " pairs";
      }
    }
    {
      len_params_it = len_params;
      for (FASTag::Param& lp : len_params_it)
      {
        lp.frag_tol = itms_tol;
        lp.tol_ppm = false;
        if (!compl_given)
        {
          lp.complement_tol_mode = FASTag::ComplementTolMode::DA;
          lp.complement_tol = it_compl;
        }
      }
      len_params_cz_it = len_params_cz;
      for (FASTag::Param& lp : len_params_cz_it)
      {
        lp.frag_tol = itms_tol;
        lp.tol_ppm = false;
        if (!compl_given)
        {
          lp.complement_tol_mode = FASTag::ComplementTolMode::DA;
          lp.complement_tol = it_compl;
        }
      }
      if (!itms_beside) itms_on_ = true;  // beside: set before the loop
    }
    std::ostringstream o;
    o << "Tolerance by analyzer: ion-trap MS2 at " << itms_tol << " Da, complement window " << it_compl << " Da ("
      << it_source << (itms_log_.empty() ? "" : "; " + itms_log_) << "); other MS2 at " << p.frag_tol
      << (p.tol_ppm ? " ppm" : " Da") << ". The probe draw found " << it_specs.size() << " ion-trap MS2.";
    itms_log_ = o.str();
    if (!itms_beside) std::cerr << itms_log_ << std::endl;
    return EXECUTION_OK;
  };
  if (by_analyzer && !itms_beside)
    if (const ExitCodes rc = itms_probe(probe_cands); rc != EXECUTION_OK) return rc;

  // Beside the loop, the probe's readers stay until it is joined.
  const auto drop_probe_readers = [&] {
    settle_probe_readers();
    thermo_probe_readers.clear();
    probe_freaders.clear();
    probe_mreaders.clear();
    probe_oreaders.clear();
    held.clear();
  };
  if (!itms_beside) drop_probe_readers();
  t_step = step_("itms_probe", t_step);
  const auto t_tables_a = std::chrono::steady_clock::now();
  g_t_probe = std::chrono::duration<double>(t_tables_a - t_probe_a).count();
  const std::vector<FASTag::Tables> tables = build_tables();
  // #15 phase B: the c/z-dot tables (empty under by).
  const std::vector<FASTag::Tables> tables_cz =
      cz_tables ? build_tables(FASTag::IonSeries::Series::CZ) : std::vector<FASTag::Tables>();
  // 1.15.5 change B: the tables of ion-trap spectra (empty when off), and
  // the complement test their precursor hypotheses count with.
  // Beside the loop (itms_beside): built by the probe's thread before itms_wait() lets an ion-trap MS2 read them.
  std::vector<FASTag::Tables> tables_it, tables_cz_it;
  FASTag::ComplementSpec hyp_cs_it = hyp_cs, hyp_cs_cz_it = hyp_cs_cz;
  const auto build_itms_tables = [&] {
    tables_it = build_tables(FASTag::IonSeries::Series::BY, true);
    if (cz_tables) tables_cz_it = build_tables(FASTag::IonSeries::Series::CZ, true);
    hyp_cs_it = FASTag::ComplementSpec::fromParam(len_params_it.front());
    if (!len_params_cz_it.empty()) hyp_cs_cz_it = FASTag::ComplementSpec::fromParam(len_params_cz_it.front());
  };
  if (itms_on_) build_itms_tables();
  std::atomic<size_t> n_ms2_itms{0}, n_ms2_other{0};
  // The probe beside the loop: its thread, and the gate an ion-trap MS2 waits at until the tables are built.
  std::mutex itms_m;
  std::condition_variable itms_cv;
  bool itms_done = false;                  // (itms_m)
  std::atomic<bool> itms_ready{false};     // its lock-free copy
  std::exception_ptr itms_error;           // the probe's failure (set before itms_done)
  std::thread itms_thread;
  // On any way out with the thread still running: it is joined (its reads end with the pass, which main_()
  // waits for then anyway; the loop's readers, made after it, have gone and hold the pass back no more).
  struct JoinItms
  {
    std::thread& t;
    ~JoinItms()
    {
      if (t.joinable()) t.join();
    }
  } join_itms{itms_thread};
  if (itms_beside)
  {
    itms_on_ = true;
    itms_thread = std::thread([&] {
      try
      {
        itms_probe(scan_candidates(false, true));
        build_itms_tables();
      }
      catch (...)
      {
        itms_error = std::current_exception();
      }
      {
        std::lock_guard<std::mutex> lock(itms_m);
        itms_done = true;
      }
      itms_ready.store(true, std::memory_order_release);
      itms_cv.notify_all();
    });
  }
  // An ion-trap MS2 beside the probe: waits for its tables; its failure fails the spectrum.
  const auto itms_wait = [&] {
    if (!itms_ready.load(std::memory_order_acquire))
    {
      std::unique_lock<std::mutex> lock(itms_m);
      itms_cv.wait(lock, [&] { return itms_done; });
    }
    if (itms_error) std::rethrow_exception(itms_error);
  };
  // 1.13 #22: the alkylation shadow pass (-alkylation_out), one Param and one set of
  // tables per seed length (AlkylationTags::shadowParam); empty when off.
  std::vector<FASTag::Alkylation::Form> alkt_cands;
  std::vector<FASTag::Param> alkt_params;
  std::vector<FASTag::Tables> alkt_tables;
  std::vector<std::string> alkt_dropped;
  // The shadow alphabet's other residue steps, for the twin and alias checks.
  std::vector<FASTag::AlkylationTags::Step> alkt_alpha;
  // Review n1/n2: the per-vote checks (aliases against the spectrum, the
  // twin windows at the C edge's m/z).
  FASTag::AlkylationTags::VoteContext alkt_ctx;
  const char* const alkt_opt = "-alkylation_out";
  if (alkylation_shadow_on)
  {
    try { alkt_cands = FASTag::AlkylationTags::candidates(FASTag::Alkylation::forms()); }
    catch (const std::exception& e)
    {
      OPENMS_LOG_ERROR << alkt_opt << ": " << e.what() << "." << std::endl;
      return INTERNAL_ERROR;
    }
    for (const FASTag::Param& lp : len_params)
      alkt_params.push_back(FASTag::AlkylationTags::shadowParam(lp, alkt_cands, alkt_params.empty() ? &alkt_dropped : nullptr));
    // The tagger indexes its alphabet with 8 bits; the five alternatives
    // must not push a large -variable_modifications list past it.
    if (FASTag::AlkylationTags::alphabetSize(alkt_params.front().mods) > 255)
    {
      OPENMS_LOG_ERROR << alkt_opt << ": the variable modifications and the five C alternatives make more "
                          "than 255 residue entries; give fewer -variable_modifications." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    alkt_alpha = FASTag::AlkylationTags::alphabet(alkt_params.front().mods);
    alkt_ctx = FASTag::AlkylationTags::voteContext(alkt_params.front(), alkt_cands, &alkt_alpha);
    alkt_tables.reserve(alkt_params.size());
    for (const FASTag::Param& lp : alkt_params) alkt_tables.emplace_back(lp);
  }
  g_t_tables = std::chrono::duration<double>(std::chrono::steady_clock::now() - t_tables_a).count();
  // mzPeak output cannot store an ion mobility per peak: refuse before any
  // work. For mzML the first MS2 is checked here; an mzPeak input is read
  // once, in the tagging loop, which stops at its first such MS2.
  const auto refuse_im = [&]()
  {
    OPENMS_LOG_ERROR << "Not writing " << out_spectra << ": the input's MS2 spectra have an "
                        "ion mobility per peak, which mzPeak output cannot store yet. Write "
                        "-out_spectra as .mzML instead." << std::endl;
    return INCOMPATIBLE_INPUT_DATA;
  };
  // MGF carries no per-peak ion mobility: nothing to check.
  if (mzpeak_out && !mzpeak_in && !mgf_in)
  {
    const Size n_check = vra ? vra->getNrSpectra() : streaming ? ondisc->getNrSpectra() : exp.size();
    for (Size i = 0; i < n_check; ++i)
    {
      const MSSpectrum sp = read_spectrum(i);
      if (sp.getMSLevel() != 2) continue;
      if (sp.containsIMData()) return refuse_im();
      break;
    }
  }
  // No output may be an input the run consumes or another output, by any
  // name (a symlink or hard link included). Opening an output truncates
  // it: -out_spectra equal to -in destroyed the raw file before it was
  // re-read, and -species_out equal to -out replaced the finished tag
  // table. Checked before the first output is opened, with the default
  // report paths resolved as below (FASTag::PathGuard, OutputGuard.h).
  {
    FASTag::PathGuard guard;
    guard.input("in", in);
    guard.input("fasta", fasta);
    guard.input("recon_fasta", reconFasta_());  // a shipped proteome's name is no file (its path: below)
    for (const char* opt : {"entrapment_fasta", "digest_models", "taxdb", "taxonomy_nodes", "taxonomy_names"})
      guard.input(opt, getStringOption_(opt));
    // ---- 1.12 E: guarded inputs ----
    // ---- 1.12 A: guarded inputs ----
    guard.input("shortlist_background", getStringOption_("shortlist_background"));
    guard.input("search_config_template", getStringOption_("search_config_template"));
    // ---- 1.12 D: guarded inputs ----
    guard.input("species_call_params", species_call_params_path);
    // 1.20.1 (G1): -qc_out could overwrite the lab table it reads.
    for (const auto& ref : getStringList_("qc_dip_refs")) guard.input("qc_dip_refs", ref);
    guard.input("qc_psm_calibration", getStringOption_("qc_psm_calibration"));
    // A named proteome (bundled:<name>) is read as much as a given one.
    if (!alk_db.empty()) guard.input("alkylation_proteome", alk_db);
    if (!alk_manifest.empty()) guard.input("alkylation_proteome", alk_manifest);
    // -recon_fasta's shipped file (its manifest is alk_manifest above).
    if (!recon_prot_path.empty()) guard.input("recon_fasta (shipped)", recon_prot_path);
    // Inputs resolved from defaults: the shipped digest tables loaded above,
    // and the bundled taxonomy -species reads when no -taxdb set is given.
    for (const auto& ri : resolved_inputs) guard.input(ri.first.c_str(), ri.second);
    if (want_species && getStringOption_("taxdb").empty() && getStringOption_("taxonomy_nodes").empty()
        && getStringOption_("taxonomy_names").empty())
    {
      const std::string tdir = taxonomyDir_();
      if (!tdir.empty())
      {
        const std::string tdb = FASTag::TaxIndex::findInDir(tdir);
        if (!tdb.empty()) guard.input("taxdb (bundled)", tdb);
        for (const auto& tf : {std::make_pair("taxonomy_nodes (bundled)", "/nodes.dmp"),
                               std::make_pair("taxonomy_names (bundled)", "/names.dmp")})
          if (File::exists(tdir + tf.second)) guard.input(tf.first, tdir + tf.second);
      }
    }
    // ---- 1.12 F: guarded inputs ----
    if (censusOn_()) guard.input("census_ids", getStringOption_("census_ids"));
    // Outputs are checked in this order (run_outputs, phase 4).
    std::vector<std::string> direct;
    for (const auto& o : run_outputs())
    {
      guard.output(o.first, o.second);
      if (FASTag::Outputs::writtenDirectly(o.second)) direct.push_back(o.second);
    }
    const std::string collision = guard.check();
    if (!collision.empty())
    {
      OPENMS_LOG_ERROR << collision << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    // A device or pipe (OutputGuard.h) keeps what it got, however the run ends: main_() names it.
    direct_outputs_ = std::move(direct);
  }

  // -census_ids (#11 phase B): read and checked before any output is
  // opened; the join itself runs on the finished census table (phase 8).
  const std::string census_ids = censusOn_() ? getStringOption_("census_ids") : std::string();
  const bool census_ids_on = !census_ids.empty();
  const double census_ids_fdr = getDoubleOption_("census_ids_fdr");
  const double census_triage_evalue = getDoubleOption_("census_triage_evalue");
  FASTag::CensusIds::Index census_ids_index;
  FASTag::CensusIds::Loaded census_ids_loaded;
  std::string census_ids_run_check;
  bool census_ids_refused = false;  ///< the census was withheld after the run (foreign references)
  const bool census_ids_exact = census_ids_on && getFlag_("census_ids_exact");  // 1.16 item 4
  if (census_ids_exact && subsampling)
  {
    OPENMS_LOG_ERROR << "-census_ids_exact needs every spectrum read: it cannot be combined with subsampling."
                     << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  census_ids_index.setExact(census_ids_exact);
  if (census_ids_on)
  {
    census_ids_loaded = FASTag::CensusIds::load(census_ids, census_ids_fdr, census_ids_index,
                                                FASTag::CensusIds::acceptOf(getStringOption_("census_ids_accept")));
    if (!census_ids_loaded.refusal.empty())
    {
      OPENMS_LOG_ERROR << census_ids_loaded.refusal << std::endl;
      return INCOMPATIBLE_INPUT_DATA;
    }
    census_ids_run_check = FASTag::CensusIds::runCheck(census_ids_loaded, in);
    if (census_ids_exact)
    {
      // The checks that need no spectrum: before any output is opened.
      const std::string why = FASTag::CensusIds::exactRefusal(census_ids_loaded, census_ids_index,
                                                              FASTag::CensusIds::Index::Counts{},
                                                              census_ids_run_check);
      if (!why.empty())
      {
        OPENMS_LOG_ERROR << why << std::endl;
        return INCOMPATIBLE_INPUT_DATA;
      }
    }
    if (census_ids_run_check == "mismatch")
      OPENMS_LOG_WARN << "Warning: -census_ids names the run '" << census_ids_loaded.runs.front() << "', -in is '"
                      << FASTag::CensusIds::runStem(in) << "'; the spectrum references are matched anyway."
                      << std::endl;
    using FASTag::CensusIds::Accept;
    OPENMS_LOG_INFO << "Census ids: " << census_ids_loaded.n_accepted << " of " << census_ids_loaded.n_ids
                    << " spectrum identifications ";
    if (census_ids_loaded.accept == Accept::QVALUE) OPENMS_LOG_INFO << "pass q <= " << census_ids_fdr;
    else if (census_ids_loaded.accept == Accept::THRESHOLD)
      OPENMS_LOG_INFO << "hold a target hit that passes the file's own threshold (-census_ids_accept threshold, no FDR)";
    else OPENMS_LOG_INFO << "hold a target hit (-census_ids_accept all, no FDR)";
    OPENMS_LOG_INFO << " (" << census_ids << ")" << std::endl;
    if (census_ids_loaded.n_ref_title > 0)
      OPENMS_LOG_INFO << "Census ids: " << census_ids_loaded.n_ref_title
                      << " of them name their spectrum by the NativeID in the spectrum title." << std::endl;
  }

  // 1.16.6: every output goes to a temporary file beside it, renamed onto
  // its name when the run has succeeded (FASTag::Outputs, OutputGuard.h);
  // -out, the tag table, is renamed last.
  const std::string tsv_path = qc_only ? std::string() : FASTag::Outputs::stage(out, /*last=*/true);
  std::ofstream tsv;
  if (!qc_only) tsv.open(tsv_path.c_str());
  if (!tsv)
  {
    OPENMS_LOG_ERROR << "Cannot open output file " << out << " for writing." << std::endl;
    return CANNOT_WRITE_OUTPUT_FILE;
  }
  // The staged tag table goes to the disk while the loop writes it, so the
  // end of the run (close, commit) does not wait for all of it (Linux).
  FASTag::Outputs::WriteBehind tsv_behind(tsv_path != out ? tsv_path : std::string());
  const bool want_proforma = column_("proforma");
  if (!qc_only) tsv << tagHeader_(want_proforma, p.per_residue_conf, !usi_prefix.empty(), hyp_on, ion_column, terminus_on,
                    fasta_proteins > 0);
  // -terminus: the run's termini (its terminal modifications, residues and
  // precursor isotope offsets).
  std::vector<std::string> mod_names = getStringList_("fixed_modifications");
  for (const std::string& nm : getStringList_("variable_modifications")) mod_names.push_back(nm);
  const FASTag::Terminus::Termini termini = terminus_on
      ? FASTag::Terminus::terminiOfRun(p.mods, mod_names, hyp_param.isotope_errors)
      : FASTag::Terminus::Termini();

  std::ofstream rtsv;
  if (recon_on)
  {
    rtsv.open(FASTag::Outputs::stage(recon_out).c_str());
    if (!rtsv)
    {
      OPENMS_LOG_ERROR << "Cannot open output file " << recon_out << " for writing." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    rtsv << "spectrum\ttag\tprotein\tpeptide\tpos\treversed\tnterm_match\tcterm_match"
            "\tdelta_mass\tregion\tdelta_interp"
         << (recon_loc ? "\tloc_site\tloc_score\tloc_ties" : "")
         << (recon_loc_detail ? "\tloc_evidence\tloc_sites\tpep_start" : "") << "\n";
  }


  const bool glyco_on = glycoOn_();
  const double glyco_min_fraction = getDoubleOption_("glyco_min_fraction");
  const std::string glyco_out = reportPath_("glyco_out", out, ".glyco.tsv");
  std::ofstream gtsv;
  if (glyco_on)
  {
    gtsv.open(FASTag::Outputs::stage(glyco_out).c_str());
    if (!gtsv)
    {
      OPENMS_LOG_ERROR << "Cannot open output file " << glyco_out << " for writing." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    gtsv << "spectrum\tn_oxonium\toxonium_frac\tglyco\tions\n";
  }

  // -census (#11): staged like every output; a failed run leaves neither.
  const bool census_on = censusOn_();
  const std::string census_out = censusPath_("census_out", out, ".census.tsv");
  const std::string census_summary_out = censusPath_("census_summary_out", out, ".census_summary.tsv");
  FASTag::PartFile census_part(census_out);
  std::ofstream ctsv;
  if (census_on)
  {
    if (!census_part.open(ctsv, std::ios::out | std::ios::binary))
    {
      OPENMS_LOG_ERROR << census_part.error() << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    if (census_ids_on && census_part.direct())
    {
      OPENMS_LOG_ERROR << "-census_ids needs -census_out to be a regular file (" << census_out
                       << " is not): the ids are joined to the finished table." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    ctsv << FASTag::Census::header();
  }

  // -qc_out (1.16, src/RunQC.h): collected in the tagging loop from every
  // spectrum read; resolution from a sample of profile spectra afterwards.
  const bool qc_on = !qc_out.empty();
  // -qc_out (phase 2; a TSV name too since qc_version 5, 1.18): also the
  // injection time of every scan and the peak counts, TIC and S/N of every MS2
  // (src/MzQC.h; the TSV's run-level rows).
  const bool qc_mzqc = qc_on && FASTag::MzQC::isMzQCPath(qc_out);
  const double ms2_ref = getDoubleOption_("qc_ms2_ref");
  std::unique_ptr<FASTag::RunQC::Monitor> monitor;
  const std::string dip_path = getStringOption_("qc_dips_out");
  const double dip_min = getDoubleOption_("qc_dip_min_s");
  const double dip_trim = getDoubleOption_("qc_dip_trim_pct");
  if ((!monitor_on && (!dip_path.empty() || !getStringList_("qc_dip_refs").empty() || dip_min != 2 || dip_trim != 5)) ||
      !std::isfinite(dip_min) || dip_min < 0 || !std::isfinite(dip_trim) || dip_trim < 0 || dip_trim >= 50)
  {
    OPENMS_LOG_ERROR << "Dip options require -qc_monitor, nonnegative -qc_dip_min_s and -qc_dip_trim_pct in [0,50)." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (monitor_on)
  {
    if (!qc_on || (qc_mzqc && !qc_only) || subsampling || !std::isfinite(ms1_ref) || !std::isfinite(ms2_ref) ||
        ms1_ref < 0 || ms2_ref < 0)
    {
      OPENMS_LOG_ERROR << "QC monitoring requires a full run and finite nonnegative reference masses. For mzQC monitoring omit -out." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    monitor = std::make_unique<FASTag::RunQC::Monitor>(n_total, ms1_ref, ms2_ref);
    for (const auto& ref : getStringList_("qc_dip_refs"))
    {
      if (!monitor->addReference(ref))
      {
        OPENMS_LOG_ERROR << "Invalid, duplicate or unreadable -qc_dip_refs event TSV: " << ref << std::endl;
        return ILLEGAL_PARAMETERS;
      }
    }
  }
  const unsigned qc_fields = (qc_on || by_analyzer ? FASTag::IndexedMzMLReader::STEP0_SCAN_EXTRAS : 0u) |
                             (qc_on ? FASTag::IndexedMzMLReader::STEP0_MZQC : 0u);
  std::unique_ptr<FASTag::RunQC::Collector> qc;
  // 1.18: the mzQC text, for embedding in an -out_spectra mzPeak archive of this run.
  std::string qc_mzqc_doc;
  if (qc_on)
  {
    namespace QC = FASTag::RunQC;
    qc = std::make_unique<QC::Collector>(n_total, QC::InstrumentMap(run_imap), static_cast<size_t>(read_threads),
                                         p.frag_tol, p.tol_ppm);
    qc->setExtras(true, qc_mzqc);  // a TSV report needs only the MS2 peak counts and empty flags
    // -qc_psm_calibration <file> (opt-in): the PSM estimate from the user's own table, e.g. from a few
    // searched runs of the same lab and instrument (tools/psm_anchor.py); its columns decide v1 or v2.
    // (1.21: -qc_psm_estimate and -qc_psm_estimate_v2, the shipped development calibrations, were removed:
    // the level does not carry over between labs.)
    const std::string psm_user = getStringOption_("qc_psm_calibration");
    if (!psm_user.empty())
    {
      QC::PsmCalibration cal = QC::loadPsmCalibration(psm_user);
      if (!cal.error.empty())
        OPENMS_LOG_WARN << "-qc_psm_calibration: " << cal.error << "; the estimate is reported n/a." << std::endl;
      qc->setPsmEstimate(std::move(cal), bruker_in, psm_user);
    }
  }

  const std::string proforma_fixed =
      want_proforma ? buildProformaPrefix_(p.mods) : std::string();

  PeakMap kept;
  if (mzs) kept.getExperimentalSettings() = mzs->settings();
  else if (mgf) kept.getExperimentalSettings() = mgf->settings();
  else if (vra)
  {
    if (auto meta = vra->getExperimentalSettings()) kept.getExperimentalSettings() = *meta;
  }
  else if (streaming)
  {
    if (ondisc_meta) kept.getExperimentalSettings() = *ondisc_meta;
  }
  else kept.getExperimentalSettings() = exp.getExperimentalSettings();

  // -qc_out: instrument model, serial number and acquisition start, from the
  // run settings OpenMS's readers fill. The fast mzML reader skips the
  // header, so it is read alone (parsing stops at the spectrumList).
  if (qc)
  {
    if (mgf_in) qc->setRunInfo({}, "MGF carries no run metadata");
    else if (fastmz)
    {
      try
      {
        PeakMap head;
        MzMLFile mf;
        mf.getOptions().setMetadataOnly(true);
        mf.load(in, head);
        qc->setRunInfo(FASTag::RunQC::runInfoOf(head.getExperimentalSettings()));
      }
      catch (const Exception::BaseException& e)
      {
        OPENMS_LOG_WARN << "-qc_out: could not read the run header of " << in << " (" << e.what()
                        << "); instrument and start time are reported n/a." << std::endl;
        qc->setRunInfo({}, "the run header could not be read");
      }
    }
    else qc->setRunInfo(FASTag::RunQC::runInfoOf(kept.getExperimentalSettings()));
  }

  // ---- phase 6: the tagging loop -----------------------------------------

  size_t n_ms2 = 0, n_tags = 0, n_reported = 0, n_subsumed = 0;
  size_t n_untaggable_msn = 0;  // 1.16: MS2 without peaks or a precursor, and non-MS2 with a precursor
  size_t n_glyco = 0, n_glyco_scanned = 0;
  std::map<int, std::pair<size_t, size_t>> by_len;   // length -> (seen, matched)

  // Parallel over spectra, which is the only safe level: each spectrum is
  // independent, `tables` and `filt` are immutable once built, and per-spectrum
  // work is ~60 us -- far too little to amortise a fork/join inside the tagger.
  //
  // Results are collected per BLOCK of spectra and written in input order as
  // each block finishes, so the output is identical whatever -threads is set
  // to while TSV memory stays bounded by three blocks (being written, being
  // finished, being started), not the run.
  const SignedSize n_spec = static_cast<SignedSize>(n_total);
  constexpr size_t BLOCK = 65536;
  // One block's results at block-local indices. There are RING of them: the
  // writer thread empties one while the team finishes one and starts the
  // next (see the loop).
  struct Block
  {
    size_t base = 0;                 ///< input index of slot 0
    std::vector<std::string> rows;
    std::vector<std::string> recon_rows;  ///< recon rows (recon_on only)
    std::vector<std::vector<PeptideIdentification>> recon_id_lists;  ///< (recon_ids_on only)
    std::vector<std::string> glyco_rows;  ///< glyco rows (glyco_on only)
    std::vector<std::vector<std::pair<double, bool>>> row_meta;  ///< (entrap_on only)
    /// Per spectrum, per written tag row in row order: 1 when the row may be
    /// species evidence (#6: its hypothesis is the selected one); hyp_on &&
    /// want_species only. A flag beside the rows, never a column read back
    /// off them, so adding TSV columns cannot change it.
    std::vector<std::vector<char>> row_species;
    /// -species: per spectrum, every row incl. the ones -subsume_tags left
    /// out of -out (SpecResult::sbuf), when it left any out; else empty.
    std::vector<std::string> species_rows;
    std::vector<char> keep, keep_target;
    /// #15 phase B: per spectrum, whether its rows were read as c/z-dot
    /// ions (SpecResult::cz); every row of a spectrum shares its series.
    /// -species leaves these rows out and counts them; no reader finds the
    /// ion_series column by position.
    std::vector<char> row_cz;
    /// 1.13 item 10: per row, for a two-pass hybrid spectrum only (empty
    /// otherwise): 1 for a c/z-dot row, which -species leaves out.
    std::vector<std::vector<char>> row_series;
    FASTag::ClusterAcc::ClusterBlock acc;  ///< 1.12 per-cluster slots (src/ClusterAcc.h)
  };
  // Three: a fourth only helped within noise, for another block of rows
  // held in memory.
  constexpr size_t RING = 3;
  Block blocks[RING];
  // 1.24.x, gzip input: the tag rows recorded but not yet written are
  // bounded (ROWS_WAITING bytes). Past it, a thread does not start a
  // spectrum more than ROWS_MARGIN spectra past the writer's next one
  // until the writer has caught up: the spectra the writer waits for are
  // never held back. Plain input is as before.
  const bool rows_bound = gz_in;
  constexpr size_t ROWS_WAITING = size_t(64) << 20;
  std::atomic<size_t> rows_waiting{0};
  std::atomic<size_t> written_next{0};  ///< the writer's next spectrum
  for (Block& b : blocks) b.acc.f.census = census_on;
  // Two-pass -out_spectra, whatever the formats: record kept INPUT indices
  // during tagging, re-read and stream them to the writer at the end. Every
  // reader here is indexed, so nothing is held during tagging.
  const bool want_out = !out_spectra.empty();
  std::vector<Size> kept_idx;
  // One spectrum's delta sample: its placement's gap and interpretation.
  struct DeltaSample
  {
    double delta = 0.0;
    std::string interp;
    // 1.16 (-delta_out only): whether the placement has a gap to localize,
    // its site class (ShiftSurvey::siteKey; empty = unlocalized) and the
    // peptide's mass (the ppm scale of the name tolerance).
    bool gap = false;
    std::string site;
    double pep_mass = 0.0;
    // -delta_spectra_out only: the spectrum, the placement and the site.
    size_t index = 0;
    std::string native_id, peptide;
    int site_pos = -1;  ///< 0-based in peptide, -1 = none
    int loc_evidence = 0;
    double evalue = 0.0;
    // 1.16b provenance and classes (-delta_out; the strings only with
    // -delta_spectra_out). The site above follows -delta_loc_model and
    // -delta_loc_min_evidence.
    bool region_gap = false;       ///< a gap with residues between the tag and the terminus
    bool precursor_flank = false;  ///< the gap's flank is the precursor less a fragment
    bool charge_assumed = false;   ///< the precursor gave no charge; tagged and localized as 2+
    bool exact_vs_gapped = false;  ///< the selected tag also has an exact (or a gapped) placement
    std::uint8_t loc_class = 0;    ///< ShiftSurvey::LocClass
    std::uint8_t obs_class = 0;    ///< ShiftSurvey::ObsClass
    std::string tag, protein, placements, obs_detail, charge_src, null_class;
    char gap_side = '-';
    bool reversed = false;
    int pos = 0, region_lo = 0, region_hi = -1, charge = 2, prec_iso = 0;
    int loc_score = 0, loc_ties = 0, loc_excluded = 0, null_evidence = 0;
    int n_placements = 0, n_exact = 0, n_gapped = 0, n_peptides = 0, tag_support = 0, tags_placed = 0;
    // 1.21.6 (-delta_out): the residues the gap may sit on and the termini it
    // reaches (ShiftCompose::Region; bits 1 N-term, 2 C-term, 4 protein
    // N-term, 8 protein C-term), for the families' sited counts.
    std::string gap_residues;
    std::uint8_t gap_ends = 0;
  };
  // Per-thread accumulators, summed after the loop. One cache-line-aligned
  // struct per thread, so neighbouring threads' counters never share a line.
  struct alignas(64) PerThread
  {
    std::map<int, std::pair<size_t, size_t>> len;  ///< length -> (seen, matched)
    size_t ms2 = 0, tags = 0, reported = 0, subsumed = 0;
    std::vector<float> qc_intensities;  ///< -qc_out: an MS1's intensities, reused (1.18)
    size_t untaggable_msn = 0;  ///< spectra not tagged although MS2 or with a precursor
    size_t no_charge = 0;  ///< MS2 whose precursor carries no charge (tagged as 2+)
    size_t multi_charge = 0;  ///< ... of them, those listing several possible charges
    size_t mz0_target = 0;  ///< OpenMS-read spectra whose selected-ion m/z 0 became the isolation target
    // Entrapment-calibration accumulators (entrap_on only): target E-values,
    // and entrapment E-values with their tag length -- the key spaces are
    // per-length, so each entrapment event is weighted by 1/r_len later.
    std::vector<double> target_e;
    std::vector<std::pair<double, int>> entrap_e;
    // -delta_out accumulators: one sample per spectrum -- the best-E-value
    // tag's smallest-|delta| placement -- so 50 correlated tags cannot
    // flood a bin. Clamped-flank placements are excluded and counted: a
    // flank clamped to 0 (FASTagger's max(0,.)) makes its delta bogus.
    std::vector<DeltaSample> delta;
    size_t delta_clamped = 0;
    // 1.16b -delta_counts_out: MS2 with a selected-hypothesis tag that
    // reached placement, and of them those with at least one placement.
    size_t delta_tagged = 0, delta_placed = 0;
    // -digest_out / -label_out: tag-end counts, and the MS2 metadata the
    // no-call rules read.
    FASTag::Digest::TerminusCounter digest;
    std::vector<double> first_peak, scan_low;
    size_t ms2_meta = 0, im_vssc = 0, im_drift = 0, im_faims = 0, im_other = 0;
    FASTag::Digest::RunMeta frag;  ///< 1.12 D #3c: MS2 fragmentation counts only (addFragmentation)
    size_t peaks = 0, peaks_whole = 0;
    // FASTAG_TIMING only, thread-seconds: reading (getSpectrum), of that in
    // reads slower than 1 ms (a wait for the mzPeak reader, for one),
    // tagging (tag_one + record), waiting for a ring buffer, and idle after
    // the last chunk.
    double s_read = 0, s_slow = 0, s_tag = 0, s_ring = 0, s_idle = 0;
    size_t n_slow = 0;
    FASTag::ClusterAcc::ClusterThread acc;  ///< 1.12 per-cluster accumulators (src/ClusterAcc.h)
    // 1.13 -check_header_charge: verdict counts, and (-check_header_out)
    // one row per header-charged MS2 spectrum, sorted by index at the end.
    FASTag::Hyp::HeaderCheckCounts hdr;
    struct HdrRow
    {
      size_t index = 0;
      std::string native_id;
      double mz = 0;
      FASTag::Hyp::HeaderCheckResult r;
    };
    std::vector<HdrRow> hdr_rows;
    // -check_header_charge: spectra ms1_lo..ms1_hi are known to hold no MS1
    // scan; with ms1_has, the scan at ms1_lo - 1 is one and is kept in ms1.
    MSSpectrum ms1;
    size_t ms1_lo = 1, ms1_hi = 0;
    bool ms1_has = false;
    // FASTAG_LABEL_FORMAT=5 (SilacPairs): the MS2 precursors, and the MS1 spectra (retention time, index).
    std::vector<FASTag::SilacPairs::Query> s3q;
    size_t s3_no_charge = 0;
    std::vector<std::pair<double, size_t>> s3_ms1;
  };
  // One per thread of the tagging loop's team (num_threads(read_threads)), not omp_get_max_threads(): with MSVC's
  // OpenMP (2.0) omp_set_num_threads() sets the count for the whole process, and the mzPeak stream's reader thread
  // sets its decoding threads (MzPeakStream::run_()), so here it could be 4 at -threads 16. The loop's threads above
  // it then counted into entries past the end, and the run's counts missed theirs: "0 MS2 spectra", exit 13, on a
  // valid archive (windows-x64, 2026-12-19).
  std::vector<PerThread> per_thread(static_cast<size_t>(read_threads));
  for (PerThread& q : per_thread) q.digest = FASTag::Digest::TerminusCounter(digest_settings.window, silac3_on);
  // 1.12 D #3g: -alkylation_out's Cys forms and settings; placements are
  // read for every tag only when another reader needs them all.
  const bool place_every = recon_on || handoff_on || delta_on;
  std::vector<FASTag::Alkylation::Form> alk_forms;
  FASTag::Alkylation::Settings alk_settings;
  if (alkylation_on)
  {
    try { alk_forms = FASTag::Alkylation::forms(); }
    catch (const std::exception& e)
    {
      OPENMS_LOG_ERROR << "-alkylation_out: " << e.what() << "." << std::endl;
      return INTERNAL_ERROR;
    }
    const double w = FASTag::Cli::Fixed::ALKYLATION_WINDOW;
    alk_settings.window = w > 0.0 ? w : (p.tol_ppm ? 0.02 : 0.5);
    alk_settings.min_spectra = static_cast<std::uint64_t>(FASTag::Cli::Fixed::ALKYLATION_MIN_SPECTRA);
    alk_settings.min_share = FASTag::Cli::Fixed::ALKYLATION_MIN_SHARE;
    for (const auto& [res, delta] : fixed_deltas)
      if (res == 'C') alk_settings.fixed_c += delta;
    // A fixed N-/C-terminal label (TMT, iTRAQ) is in the spectrum flank,
    // not the database prefix, as the reconciler is told (setFixedTermMods).
    alk_settings.fixed_term_n = fixed_term_n;
    alk_settings.fixed_term_c = fixed_term_c;
    alk_settings.met_oxidation = ModificationsDB::getInstance()->getModification("Oxidation (M)")->getDiffMonoMass();
    alk_settings.residue_mass = FASTag::Alkylation::residueMasses(fixed_deltas);
  }

  // The per-spectrum work, shared by every input path.
  //
  // Takes its thread id rather than calling omp_get_thread_num() internally,
  // and returns its rows rather than writing them: the caller owns where a
  // result lands. Returns the tag rows and (when -recon_out) the
  // reconciliation rows for one spectrum -- one result type, so the two
  // files can never desynchronize their ordering.
  struct SpecResult
  {
    std::string buf, rbuf;
    /// Per reported row, in row order: (evalue, is_entrapment) -- the
    /// material the q_db post-pass consumes without ever reparsing a
    /// serialized %g evalue back off the TSV.
    std::vector<std::pair<double, bool>> meta;
    bool any_target = false;  ///< at least one non-entrapment tag the filter keeps (written or subsumed)
    /// -species when -subsume_tags dropped rows of the spectrum: every row,
    /// written or not, in row order (Block::species_rows); empty otherwise,
    /// and then the species pass reads the written rows (buf).
    std::string sbuf;
    /// Per row the species pass reads (sbuf when set, else buf): may it be
    /// species evidence (Block::row_species).
    std::vector<char> row_species;
    /// -recon_id_out: the spectrum's identification, when it placed anything.
    std::vector<PeptideIdentification> ids;
    /// -census: the spectrum's census row (an MS2 spectrum read, census_on only).
    bool census = false;
    FASTag::Census::Row census_row;
    /// #15 phase B: the rows were read as c/z-dot ions (Block::row_cz).
    bool cz = false;
    /// 1.13 item 10: per written row of a two-pass hybrid spectrum, 1 for a
    /// c/z-dot row (Block::row_series); empty for every other spectrum.
    std::vector<char> row_series;
    /// -qc_out (1.16): the best reported tag of the selected hypothesis, as
    /// the census takes it (Census::bestTag); infinity when none.
    double qc_best_e = std::numeric_limits<double>::infinity();
    std::string qc_best_tag;
    /// FASTAG_LABEL_FORMAT=5: the counted tags' K/R ends (SilacPairs::EndFlags).
    std::uint8_t s3_ends = 0;
    /// ... and bit l when a counted tag ends in SilacPairs::labels()[l]'s heavy residue (K+4, R+6, K+8, R+10).
    std::uint8_t s3_heavy = 0;
  };

  // 1.13 -check_header_charge: the MS1 scan before spectrum @p index, at
  // most MS1_BACK spectra back, else nullptr. The answer depends on the
  // file only, never on which thread asks or what it read before.
  constexpr size_t MS1_BACK = 512;
  std::function<MSSpectrum(size_t tid, size_t j, bool peaks)> ms1_read;  // set once the readers exist
  auto ms1_for = [&](size_t tid, size_t index) -> const MSSpectrum*
  {
    if (!ms1_read) return nullptr;
    PerThread& q = per_thread[tid];
    const size_t stop = index > MS1_BACK ? index - MS1_BACK : 0;
    for (size_t j = index; j-- > stop;)
    {
      if (j >= q.ms1_lo && j <= q.ms1_hi)  // scanned before: skip to its lower end
      {
        if (!q.ms1_has) { j = q.ms1_lo; continue; }
        q.ms1_hi = std::max(q.ms1_hi, index);
        return q.ms1_lo - 1 >= stop ? &q.ms1 : nullptr;
      }
      if (ms1_read(tid, j, false).getMSLevel() != 1) continue;
      try { q.ms1 = ms1_read(tid, j, true); }
      catch (const Exception::BaseException&) { q.ms1 = MSSpectrum(); }  // unreadable MS1: no MS1 evidence
      q.ms1_lo = j + 1; q.ms1_hi = index; q.ms1_has = true;
      return &q.ms1;
    }
    q.ms1_lo = stop; q.ms1_hi = index; q.ms1_has = false;
    return nullptr;
  };

  // @p index is the spectrum's position in the input, for a USI that cannot
  // name a scan.
  auto tag_one = [&](const MSSpectrum& spec, size_t tid, size_t index) -> SpecResult
  {
    SpecResult res;
    std::string& buf = res.buf;
    // -census: the facts of every MS2 spectrum read, taken beside the
    // tagging below and never steering it (src/Census.h).
    FASTag::Census::Row& crow = res.census_row;
    FASTag::Census::Facts cfacts;
    if (census_on && spec.getMSLevel() == 2)
    {
      res.census = true;
      crow.index = index;
      crow.rt = spec.getRT();
      cfacts.empty = spec.empty();
      cfacts.has_precursor = crow.has_precursor = !spec.getPrecursors().empty();
      if (crow.has_precursor)
      {
        const Precursor& pc = spec.getPrecursors().front();
        cfacts.precursor_mz = crow.precursor_mz = pc.getMZ();
        crow.charge_given = std::max(0, pc.getCharge());
        crow.charge_used = pc.getCharge() > 0 ? pc.getCharge() : 2;
      }
      const FASTag::Census::Signal sig = FASTag::Census::signal(spec);
      cfacts.n_peaks = crow.n_peaks = sig.n_peaks;
      crow.has_gini = sig.has_gini;
      crow.gini = sig.gini;
      crow.tic = sig.tic;
      crow.has_xrea = sig.has_xrea;
      crow.xrea = sig.xrea;
    }
    if (spec.getMSLevel() != 2 || spec.empty() || spec.getPrecursors().empty())
    {
      if (spec.getMSLevel() == 2 || !spec.getPrecursors().empty()) ++per_thread[tid].untaggable_msn;
      if (res.census)
      {
        crow.status = FASTag::Census::classify(cfacts);
        per_thread[tid].acc.f.census.add(crow);
      }
      return res;
    }
    PerThread& pt = per_thread[tid];
    ++pt.ms2;
    // ---- 1.12 E: per-spectrum counters ----
    const FASTag::IonSeries::Activation act = FASTag::IonSeries::activationClass(spec);
    pt.acc.e.activation.add(act);  // #15 phase A
    // #15 phase B: the series this spectrum is read as (by under by): c/z
    // only in a run that writes the ion_series column, the one rule both
    // decisions share (IonSeries::seriesInRun).
    const FASTag::IonSeries::Series read_series = FASTag::IonSeries::seriesInRun(ion_mode, act, ion_column);
    const bool read_cz = read_series == FASTag::IonSeries::Series::CZ;
    // 1.15.5 change B: an ion-trap spectrum takes the ion-trap Params.
    const bool spec_itms = itms_on_ && is_itms(spec);
    (spec_itms ? n_ms2_itms : n_ms2_other).fetch_add(1, std::memory_order_relaxed);
    const FASTag::ComplementSpec& cs_by = spec_itms ? hyp_cs_it : hyp_cs;
    const FASTag::ComplementSpec& cs_cz = spec_itms ? hyp_cs_cz_it : hyp_cs_cz;
    // 1.13 item 10: a hybrid spectrum under auto + -ion_series_hybrid both
    // (read_series is b/y) gets a second, c/z-dot pass; its rows keep their
    // series (Tag::ion_series) in every consumer below.
    const bool read_hybrid = FASTag::IonSeries::hybridTwoPass(ion_mode, act, ion_column, hybrid_both);
    if (read_cz) ++pt.acc.e.series.ms2_cz;
    else if (read_hybrid) ++pt.acc.e.series.ms2_hybrid;
    else ++pt.acc.e.series.ms2_by;
    res.cz = read_cz;
    if (read_series == FASTag::IonSeries::Series::BY
        && FASTag::IonSeries::seriesFor(ion_mode, act) == FASTag::IonSeries::Series::CZ)
      ++pt.acc.e.series.auto_by_no_column;
    if (digest_on)
    {
      ++pt.ms2_meta;
      double first = std::numeric_limits<double>::infinity();
      for (const auto& pk : spec)
      {
        first = std::min(first, pk.getMZ());
        // Ion counts (timsTOF) are whole numbers; Orbitrap intensities are not.
        // Zero-intensity peaks (profile data, padding) carry no ion count and
        // would read as whole, so only peaks above 0 count.
        const float in = pk.getIntensity();
        if (!std::isfinite(in) || in <= 0.0f) continue;
        ++pt.peaks;
        if (std::floor(in) == in) ++pt.peaks_whole;
      }
      pt.first_peak.push_back(first);
      const auto& wins = spec.getInstrumentSettings().getScanWindows();
      if (!wins.empty())
      {
        double b = std::numeric_limits<double>::infinity();
        for (const auto& w : wins) b = std::min(b, w.begin);
        pt.scan_low.push_back(b);
      }
      // 1.12 D #3c: fragmentation and MS2 analyzer, for the detection class.
      {
        using AM = Precursor::ActivationMethod;
        const auto& am = spec.getPrecursors().front().getActivationMethods();
        FASTag::Digest::Fragmentation fr = FASTag::Digest::Fragmentation::UNKNOWN;
        if (am.count(AM::HCD) || am.count(AM::HCID)) fr = FASTag::Digest::Fragmentation::BEAM;
        else if (am.count(AM::CID) || am.count(AM::TRAP) || am.count(AM::PQD) || am.count(AM::LCID))
          fr = FASTag::Digest::Fragmentation::RESONANCE;
        const std::string filter =
            spec.metaValueExists("filter string") ? std::string(spec.getMetaValue("filter string").toString()) : std::string();
        FASTag::Digest::addFragmentation(pt.frag, fr, filter);
      }
      bool has_im = false;
      DriftTimeUnit unit = DriftTimeUnit::NONE;
      if (spec.containsIMData()) { has_im = true; unit = spec.getIMData().second; }
      else if (spec.getDriftTime() != IMTypes::DRIFTTIME_NOT_SET) { has_im = true; unit = spec.getDriftTimeUnit(); }
      if (has_im)
      {
        if (unit == DriftTimeUnit::VSSC) ++pt.im_vssc;
        else if (unit == DriftTimeUnit::MILLISECOND) ++pt.im_drift;
        else if (unit == DriftTimeUnit::FAIMS_COMPENSATION_VOLTAGE) ++pt.im_faims;
        else ++pt.im_other;
      }
    }

    const auto& prec = spec.getPrecursors().front();
    if (prec.getCharge() <= 0)
    {
      ++pt.no_charge;
      if (!prec.getPossibleChargeStates().empty()) ++pt.multi_charge;
    }
    // 1.12 #6: the precursor hypotheses (src/PrecursorHypotheses.h). At the
    // defaults there is one, the 1.11 one (the header charge, <= 0 tagged
    // as 2+, the given m/z, multiplicity 1), and the loop below is 1.11's.
    // Otherwise every hypothesis is tagged with its E-values multiplied by
    // H, the rows are merged by E-value and capped, and every consumer that
    // aggregates over spectra reads the selected hypothesis' rows only
    // (PLAN-INTEGRATION 2.3 contract 1): digest/label counts, delta and
    // massgap samples, the shortlist evidence (#5), the census row (#11)
    // and, through a per-row flag (Block::row_species), the species evidence. The
    // TSV, -recon_out and -recon_id_out keep every row at its hypothesis'
    // charge.
    // 1.13 (backlog #14) -check_header_charge: a header charge is put to the
    // MS1 isotope spacing and the infer call; under both a disagreeing one
    // is tagged at the check's charge as well.
    // Off (the default): nothing here runs.
    FASTag::Hyp::HeaderCheckResult hdr_res;
    const bool hdr_this = hdr_check_on && prec.getCharge() > 0;
    if (hdr_this)
    {
      hdr_res = FASTag::Hyp::checkHeaderCharge(spec, prec, hyp_param, read_cz ? cs_cz : cs_by,
                                               ms1_for(tid, index));
      pt.hdr.add(hdr_res, hyp_param.header_check == FASTag::Hyp::HeaderCheck::BOTH);
      if (!check_header_out.empty()) pt.hdr_rows.push_back({index, spec.getNativeID(), prec.getMZ(), hdr_res});
    }
    const std::vector<FASTag::Hyp::Hypothesis> hyps = FASTag::Hyp::precursorHypotheses(
        spec, prec, hyp_param, read_cz ? cs_cz : cs_by, nullptr, hdr_this ? &hdr_res : nullptr);
    if (hyp_on) pt.acc.e.hyp.add(hyps);
    FASTag::SpectrumDiag cdiag;
    std::vector<FASTag::Tag> tags;
    std::vector<std::uint8_t> tag_hyp;  // per row: its hypothesis (hyp_on only)
    size_t sel_found = 0;                // rows of the selected hypothesis
    // The one place a hypothesis is tagged: its m/z and charge, the
    // multiplicity H (1 = the 1.11 call), the census diagnostics only for
    // the selected one. #15 phase B: the ion series (read_cz, decided once
    // per spectrum above) picks the tables, for every hypothesis alike.
    // 1.13 item 10: a two-pass hybrid spectrum is tagged as b/y (with the
    // census diagnostics) and as c/z-dot, each at H x HYBRID_PASSES, and
    // the rows merged under the cap one pass has (mergeSeriesPasses).
    const auto tag_at = [&](const FASTag::Hyp::Hypothesis& hy, double H, FASTag::SpectrumDiag* diag) {
      if (read_hybrid)
      {
        const double Hh = H * FASTag::IonSeries::HYBRID_PASSES;
        const size_t cap = p.max_tag_count > 0 ? static_cast<size_t>(p.max_tag_count) * lengths.size() : 0;
        return FASTag::mergeSeriesPasses(
            tag_all(spec, hy.mz, hy.charge, spec_itms ? tables_it : tables, diag, Hh, FASTag::IonSeries::Series::BY,
                    spec_itms),
            tag_all(spec, hy.mz, hy.charge, spec_itms ? tables_cz_it : tables_cz, nullptr, Hh,
                    FASTag::IonSeries::Series::CZ, spec_itms),
            cap);
      }
      return tag_all(spec, hy.mz, hy.charge,
                     read_cz ? (spec_itms ? tables_cz_it : tables_cz) : (spec_itms ? tables_it : tables), diag, H,
                     read_series, spec_itms);
    };
    if (hyps.size() == 1)
    {
      tags = tag_at(hyps[0], 1.0, res.census ? &cdiag : nullptr);
      sel_found = tags.size();
    }
    else
    {
      const double H = static_cast<double>(hyps.size());
      std::vector<std::vector<FASTag::Tag>> per(hyps.size());
      for (size_t h = 0; h < hyps.size(); ++h)
      {
        per[h] = tag_at(hyps[h], H, res.census && hyps[h].selected ? &cdiag : nullptr);
        if (hyps[h].selected) sel_found = per[h].size();
      }
      // The cap over all hypotheses: -max_tags per seed length, as one
      // hypothesis reports at most.
      const size_t cap = p.max_tag_count > 0 ? static_cast<size_t>(p.max_tag_count) * lengths.size() : 0;
      auto merged = FASTag::Hyp::mergeHypotheses(std::move(per), cap);
      tags.reserve(merged.size());
      tag_hyp.reserve(merged.size());
      for (auto& m : merged)
      {
        tags.push_back(std::move(m.first));
        tag_hyp.push_back(m.second);
      }
    }
    const auto hyp_of = [&](size_t i) -> const FASTag::Hyp::Hypothesis& {
      return hyps[tag_hyp.empty() ? 0 : tag_hyp[i]];
    };
    // 1.13 #22: the alkylation shadow pass (-alkylation_out), on the selected
    // hypothesis with the run's multiplicity. Its tags are counted, never
    // written; a spectrum read as c/z is not shadow-tagged. Also for
    // -alkylation_out, whose default call it is.
    if (alkylation_shadow_on)
    {
      if (read_cz) ++pt.acc.d.alkt.spectra_cz;
      else
        for (const FASTag::Hyp::Hypothesis& hy : hyps)
        {
          if (!hy.selected) continue;
          const double H = static_cast<double>(hyps.size());
          const std::vector<FASTag::Tag> st = alkt_params.size() == 1
              ? FASTag::tagSpectrum(spec, hy.mz, hy.charge, alkt_params[0], alkt_tables[0], nullptr, H)
              : FASTag::mergeLengths(FASTag::tagSpectrum(spec, hy.mz, hy.charge, alkt_params, alkt_tables, nullptr, H));
          // The alias check reads the peaks the tagger read (only when a
          // tag holds a C).
          static thread_local OpenMS::MSSpectrum alkt_peaks;
          alkt_peaks.clear(true);
          for (const FASTag::Tag& t : st)
            if (t.seq.find('C') != std::string::npos)
            {
              alkt_peaks = FASTag::preparedPeaks(spec, hy.mz, hy.charge, alkt_params[0]);
              break;
            }
          const int alkt_z = hy.charge > 0 ? hy.charge : 2;
          // Release-gate review n1: the immonium check reads the spectrum as
          // read (the peak selection may drop the low m/z ions), m/z sorted.
          const MSSpectrum* alkt_raw = &spec;
          static thread_local MSSpectrum alkt_sorted;
          if (!alkt_peaks.empty() && !spec.isSorted())
          {
            alkt_sorted = spec;
            alkt_sorted.sortByPosition();
            alkt_raw = &alkt_sorted;
          }
          const FASTag::AlkylationTags::SpectrumPeaks alkt_sp{
              &alkt_peaks, (hy.mz - OpenMS::Constants::PROTON_MASS_U) * alkt_z, alkt_raw};
          FASTag::AlkylationTags::Vote v;
          for (const FASTag::Tag& t : st) pt.acc.d.alkt.addTag(v, t, alkt_ctx, alkt_sp);
          pt.acc.d.alkt.addSpectrum(v);
          break;
        }
    }
    pt.tags += tags.size();
    // -census: the reported rows (scratch reused per thread) and placements.
    static thread_local std::vector<FASTag::Census::TagView> ctags;
    ctags.clear();
    // census 2: max_len and the residues of the reported tags (res_cover).
    static thread_local std::vector<std::pair<double, double>> cres;
    cres.clear();
    bool cres_exact = true;   // census 3: every orientation known and every residue placed (res_cover_exact)
    bool cres_folded = false;  // census 3: some orientation unresolved, so every span is folded
    // census 3: each tag's span block [first, last) in cres and its mirror
    // axis (tags of different hypotheses have different axes), folded at
    // the end when any orientation is unresolved.
    static thread_local std::vector<FASTag::Census::SpanBlock> cres_blk;
    cres_blk.clear();
    size_t cmax_len = 0;
    size_t cplaced = 0;
    const auto census_view = [](const FASTag::Tag& t) {
      FASTag::Census::TagView v;
      v.evalue = t.evalue;
      v.low_mz = t.low_mz;
      v.high_mz = t.high_mz;
      v.n_res = t.n_res;
      v.min_conf = t.min_conf;
      v.mean_conf = t.mean_conf;
      v.peak_tic = t.peak_tic;
      v.cz = t.ion_series == FASTag::IonSeries::Series::CZ;
      return v;
    };
    // -census_score (1.16 item 4): every tag of the selected hypothesis
    // BEFORE any database filter, so the score's features do not depend on
    // -fasta (the rows above are the reported ones, after it).
    static thread_local std::vector<FASTag::Census::TagView> cpre;
    cpre.clear();
    if (res.census && census_score_on)
      for (size_t ti = 0; ti < tags.size(); ++ti)
        if (hyp_of(ti).selected) cpre.push_back(census_view(tags[ti]));

    // Reserve once so the per-field appends below do not repeatedly realloc.
    // ~80 bytes/row covers the fixed columns and a typical native ID; the
    // append path just grows past it for the rare long one.
    buf.reserve(tags.size() * 80);
    // One -delta_out sample per spectrum: the placed tag with the lowest
    // E-value. Each length's tags arrive sorted best first, so with one
    // length this is simply the first placed tag.
    bool delta_have = false, delta_clamped = false, delta_tagged = false;
    double delta_e = 0.0;
    DeltaSample delta_sample;
    // 1.16b: the placed tags a sample is chosen from. The tag with the
    // lowest E-value (the first on a tie) and its placements; with
    // -delta_spectra_out every placed tag's (for the sample's support).
    struct DeltaCand
    {
      size_t ti = 0;
      double evalue = 0.0;
      std::vector<FASTag::Reconciliation> places;
      std::vector<std::string> folded;  ///< the placements' peptides, I folded to L
      bool modded = false, cz = false;
      std::vector<double> shift;
    };
    DeltaCand delta_best;
    std::vector<DeltaCand> delta_all;
    const bool delta_keep_all = delta_per_spectrum;
    FASTag::Alkylation::Vote alk_vote;  // 1.12 D #3g
    const std::string usi = usi_prefix.empty() || tags.empty()
        ? std::string()
        : usi_prefix + (mgf_in ? FASTag::usiIndexMgf(spec.metaValueExists("Scan_ID")
                                                       ? StringUtils::toStr(spec.getMetaValue("Scan_ID"))
                                                       : std::string(),
                                                   spec.getNativeID(), index)
                               : FASTag::usiIndex(spec.getNativeID(), index));
    std::vector<PeptideHit> id_hits;  // -recon_id_out

    // -recon_localize matches against the spectrum's own peaks: every
    // positive one, m/z sorted (the tagger's peak selection is its own).
    MSSpectrum loc_peaks;
    if ((recon_loc || delta_sites) && !tags.empty())
    {
      for (const auto& pk : spec)
        if (pk.getIntensity() > 0 && std::isfinite(pk.getMZ())) loc_peaks.push_back(pk);
      loc_peaks.sortByPosition();
    }

    // -subsume_tags: the rows of -out that lie wholly in another written row
    // of the spectrum (FASTag::subsumedTags), from the final list (after
    // every merge and cap), among the rows the -fasta filter would write.
    // They are dropped from -out and from what follows it row by row (q_db,
    // the reported counts) only: the filter, digest, label, alkylation,
    // census tag statistics, placements, -qc_out, the -species evidence and
    // the -out_spectra target flag still see every row.
    std::vector<char> drop;
    if (subsume_on && tags.size() > 1)
    {
      std::vector<char> eligible;
      if (filtering)
      {
        eligible.resize(tags.size());
        for (size_t ti = 0; ti < tags.size(); ++ti)
        {
          // The row's hit class, attributed target-first as the row loop
          // does: 1 target, 2 entrapment only, 0 dropped by the filter. A
          // row is only subsumed by a row of its own class, so a target row
          // never gives way to a known-false entrapment row.
          const std::string base = FASTag::baseSequence(tags[ti].seq);
          if (filt.match(base) != FASTag::FastaFilter::Hit::NONE) eligible[ti] = 1;
          else if (entrap_on && entrap.match(base) != FASTag::FastaFilter::Hit::NONE) eligible[ti] = 2;
        }
      }
      drop = FASTag::subsumedTags(tags, tag_hyp, eligible);
    }
    // -species counts every row: when rows are dropped, its pass reads them
    // all from sbuf (the written ones copied, the dropped ones formatted).
    const bool species_all = want_species && std::find(drop.begin(), drop.end(), 1) != drop.end();
    res.sbuf.clear();
    size_t census_dropped = 0;  // dropped rows among ctags (census n_reported counts written rows)

    for (size_t ti = 0; ti < tags.size(); ++ti)
    {
      const FASTag::Tag& t = tags[ti];
      const FASTag::Hyp::Hypothesis& hy = hyp_of(ti);
      const bool sel = hy.selected;  // always true at the defaults
      const bool written = drop.empty() || !drop[ti];
      const char* hit = "-";
      bool row_entrap = false;
      if (filtering)
      {
        ++pt.len[static_cast<int>(t.n_res)].first;
        const auto h = filt.match(FASTag::baseSequence(t.seq));
        if (h == FASTag::FastaFilter::Hit::NONE)
        {
          // Target-first attribution: only a tag the TARGET rejects may
          // count as entrapment evidence (a tag hitting both is a target
          // match -- exclusive attribution matches the exclusive key space
          // the r_len correction is computed over).
          if (!entrap_on) continue;
          const auto he = entrap.match(FASTag::baseSequence(t.seq));
          if (he == FASTag::FastaFilter::Hit::NONE) continue;
          row_entrap = true;
          hit = (he == FASTag::FastaFilter::Hit::FORWARD) ? "efwd" : "erev";
          pt.entrap_e.emplace_back(t.evalue, static_cast<int>(t.n_res));
        }
        else
        {
          ++pt.len[static_cast<int>(t.n_res)].second;
          // A reverse-only match identifies the ion series: the tag was read off
          // the b series, so its flanking masses carry a one-water offset.
          hit = (h == FASTag::FastaFilter::Hit::FORWARD) ? "fwd" : "rev";
          if (entrap_on) pt.target_e.push_back(t.evalue);
        }
      }
      if (qc_on && sel && t.evalue < res.qc_best_e)  // -qc_out tag yield (1.16)
      {
        res.qc_best_e = t.evalue;
        res.qc_best_tag = t.seq;
      }
      if (res.census && sel)
      {
        ctags.push_back(census_view(t));
        if (!written) ++census_dropped;
        cmax_len = std::max(cmax_len, t.n_res);
        // census 3: a -fasta match in one orientation only tells the read's
        // orientation (fwd: a y or z-dot read, rev: a b or c read; match()
        // says FORWARD when both hit, so a forward hit is checked reversed
        // too). Otherwise the tag is folded and res_cover is the lower bound
        // (res_cover_exact 0). The mirror axis is the hypothesis' neutral
        // mass less H2O plus the series' reversed-read offset, the tagger's
        // precursor mass (charge <= 0 tagged as 2).
        using Orient = FASTag::Census::Orientation;
        const bool tfwd = std::strcmp(hit, "fwd") == 0, efwd = std::strcmp(hit, "efwd") == 0;
        Orient orient = (tfwd || efwd) ? Orient::Forward
                      : (std::strcmp(hit, "rev") == 0 || std::strcmp(hit, "erev") == 0) ? Orient::Reversed
                                                                                        : Orient::Unresolved;
        if (orient == Orient::Forward)
        {
          std::string rs = FASTag::baseSequence(t.seq);
          std::reverse(rs.begin(), rs.end());
          if ((efwd ? entrap : filt).match(rs) == FASTag::FastaFilter::Hit::FORWARD) orient = Orient::Unresolved;
        }
        if (orient == Orient::Unresolved)
        {
          cres_exact = false;
          cres_folded = true;
        }
        static const double WATER_MONO = EmpiricalFormula("H2O").getMonoWeight();
        const int zc = hy.charge > 0 ? hy.charge : 2;
        const double axis = hy.mz * zc - zc * Constants::PROTON_MASS_U - WATER_MONO
                          + FASTag::IonSeries::ionPair(t.ion_series).reversedOffset();
        const std::size_t cfirst = cres.size();
        // Codex6 review n7: a gap's residues add no span; res_cover is a lower bound then.
        if (!FASTag::Census::addResidueSpans(cres, t.nterm_mass, t.path_mz, t.step_res, t.charge, t.n_res, t.res_mass,
                                             orient, axis))
          cres_exact = false;
        FASTag::Census::SpanBlock blk;
        blk.first = cfirst;
        blk.last = cres.size();
        blk.axis = axis;
        blk.known = orient != Orient::Unresolved;
        if (census_mirror_on)
        {
          const FASTag::Param& tp = params_of(t.ion_series, spec_itms).front();
          blk.tol = FASTag::Census::boundaryTolerance(tp.frag_tol, tp.tol_ppm, axis, t.charge);
        }
        cres_blk.push_back(blk);
      }
      if (!row_entrap) res.any_target = true;
      if (qc_only) ++pt.reported;
      else if (written)
      {
        if (entrap_on) res.meta.emplace_back(t.evalue, row_entrap);
        ++pt.reported;
        FASTag::Terminus::Call term;
        if (terminus_on)
        {
          // The row's precursor (its hypothesis) and its series' tolerance.
          const FASTag::Param& tp = params_of(t.ion_series, spec_itms).front();
          FASTag::Terminus::Peaks tpk;
          if (hy.mz > 0 && std::isfinite(hy.mz)) tpk.precursor = hy.mz;
          tpk.charge = hy.charge > 0 ? hy.charge : 2;
          tpk.tolerance = tp.frag_tol;
          tpk.ppm = tp.tol_ppm;
          tpk.isotope = hy.iso;
          term = FASTag::Terminus::seriesCall(t, tpk, termini);
        }
        // -fasta_proteins: the proteins of the database that matched, in the
        // orientation the filter reported (it tries forward first).
        std::string db_cells;
        if (db_index)
        {
          const bool rev = hit[0] == 'r' || (hit[0] == 'e' && hit[1] == 'r');
          const FASTag::ProteomeIndex& ix = row_entrap ? db_entrap_index : *db_index;
          std::vector<FASTag::ProteomeIndex::ProteinHit> ph;
          ix.proteinHits(FASTag::baseSequence(t.seq), rev, row_entrap ? db_entrap_decoy : db_decoy, ph);
          db_cells = FASTag::dbProteinCells(ix, row_entrap ? db_entrap_genes : db_genes, ph,
                                            static_cast<size_t>(fasta_proteins));
        }
        const size_t row_start = buf.size();
        appendTagRow_(buf, t, spec.getNativeID(), hit, want_proforma, proforma_fixed,
                     p.per_residue_conf, usi, hyp_on ? &hy : nullptr, ion_column, terminus_on ? &term : nullptr,
                     db_index ? &db_cells : nullptr);
        if (species_all) res.sbuf.append(buf, row_start, std::string::npos);
      }
      else
      {
        ++pt.subsumed;
        // Only the species pass reads this copy (readSpeciesFields_: the
        // leading columns), so the -terminus columns are left off.
        if (species_all)
          appendTagRow_(res.sbuf, t, spec.getNativeID(), hit, want_proforma, proforma_fixed,
                        p.per_residue_conf, usi, hyp_on ? &hy : nullptr, ion_column, nullptr);
      }
      if (written || species_all)
      {
        if (species_sel_on) res.row_species.push_back(sel ? 1 : 0);
        // 1.13 item 10: a two-pass hybrid spectrum's rows differ in series.
        if (read_hybrid) res.row_series.push_back(t.ion_series == FASTag::IonSeries::Series::CZ ? 1 : 0);
      }
      // The tags the digest and label reports count: every written row that
      // is ungapped with E <= 1 (of the selected hypothesis, #6). A c/z tag
      // (#15 phase B) with its series' reversed-read offset.
      const bool tag_cz = t.ion_series == FASTag::IonSeries::Series::CZ;
      if (count_on && sel && !t.gapped && t.evalue <= 1.0)
      {
        if (tag_cz) pt.digest.add(t.nterm_mass, t.cterm_mass, FASTag::baseSequence(t.seq), cz_pair.reversedOffset());
        else pt.digest.add(t.nterm_mass, t.cterm_mass, FASTag::baseSequence(t.seq));
        // FASTAG_LABEL_FORMAT=5: which residue the spectrum's tags end in (y route: cterm_mass; b route: nterm_mass
        // less H2O). K, K+4, K+8; R, R+6. R+10 is left out of the K/R ends: its end mass is A+L less H2O as well.
        if (silac3_on && !tag_cz)
        {
          static const double H2O = EmpiricalFormula("H2O").getMonoWeight();
          const auto& k2 = FASTag::Digest::silac2Keys();
          const double w = digest_settings.window;
          auto at = [&](std::size_t k) {
            return std::fabs(t.cterm_mass - k2[k].mass) <= w || std::fabs(t.nterm_mass - H2O - k2[k].mass) <= w;
          };
          if (at(0) || at(1) || at(2)) res.s3_ends |= FASTag::SilacPairs::END_K;
          if (at(3) || at(4)) res.s3_ends |= FASTag::SilacPairs::END_R;
          // the heavy residue per label (Lys4 K+4, Arg6 R+6, Lys8 K+8, Arg10 R+10), for the MS1 check of a
          // heavy-only call (R+10 included here: the check reads the precursors, not the end mass)
          if (at(1)) res.s3_heavy |= 1u;
          if (at(4)) res.s3_heavy |= 2u;
          if (at(2)) res.s3_heavy |= 4u;
          if (at(5)) res.s3_heavy |= 8u;
        }
        // 1.16.3: a tag of a spectrum tagged at a Da tolerance (an ion-trap
        // MS2 under -tolerance_by_analyzer on); FD::reportSettings() reads it.
        if (!params_of(t.ion_series, spec_itms).front().tol_ppm) ++pt.digest.tags_da;
      }
      // 1.12 D #3g: the tags -alkylation_out reads (as the digest report),
      // of the selected hypothesis only (#6, PLAN-INTEGRATION 2.4). A c/z
      // tag (#15 phase B) is not placed for the call: the Cys form rules
      // are b/y-only, so it is counted in Tally::excludeNonBy() instead
      // (PLAN-INTEGRATION 2.3 contract 2; doc/ALKYLATION-REPORT.md).
      const bool alk_counted = alk_place && sel && FASTag::Alkylation::countsTag(t.gapped, t.evalue);
      const bool alk_tag = alk_counted && !tag_cz;
      if (alk_counted && tag_cz) pt.acc.d.alk.excludeNonBy();
      if (place_on && !row_entrap && (place_every || alk_tag))  // known-false rows must not place or bin
      {
        // The tag's own variable mods go on the localization ladder.
        const bool tag_modded = t.seq.find('[') != std::string::npos;
        const std::vector<double> tag_shift =
            tag_modded ? FASTag::variableModShifts(t.seq, p.mods) : std::vector<double>();
        const auto places = recon.reconcile(FASTag::baseSequence(t.seq),
                                            t.nterm_mass, t.cterm_mass,
                                            recon_loc ? &loc_peaks : nullptr,
                                            hy.charge,
                                            tag_modded ? &tag_shift : nullptr,
                                            tag_cz ? &cz_pair : nullptr);
        if (res.census && recon_on && sel) cplaced += places.size();
        // -recon_out rows: one per placement.
        if (recon_on)
        {
          for (const auto& pl : places)
          {
            std::string prot = pl.protein;
            for (char& ch : prot) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
            appendField_(res.rbuf, spec.getNativeID()); res.rbuf += '\t';
            res.rbuf += t.seq;             res.rbuf += '\t';
            res.rbuf += prot;              res.rbuf += '\t';
            res.rbuf += pl.peptide;        res.rbuf += '\t';
            FASTag::appendNum(res.rbuf, pl.pos); res.rbuf += '\t';
            res.rbuf += pl.reversed ? '1' : '0';    res.rbuf += '\t';
            res.rbuf += pl.nterm_match ? '1' : '0'; res.rbuf += '\t';
            res.rbuf += pl.cterm_match ? '1' : '0'; res.rbuf += '\t';
            FASTag::appendNum(res.rbuf, pl.delta_mass, std::chars_format::fixed, 4);
            res.rbuf += '\t';
            if (pl.region_hi >= pl.region_lo)
            {
              FASTag::appendNum(res.rbuf, pl.region_lo); res.rbuf += '-';
              FASTag::appendNum(res.rbuf, pl.region_hi);
            }
            res.rbuf += '\t';
            res.rbuf += pl.delta_interp;
            if (recon_loc)
            {
              res.rbuf += '\t';
              if (pl.loc_pos >= 0)
              {
                res.rbuf += pl.peptide[static_cast<size_t>(pl.loc_pos)];
                FASTag::appendNum(res.rbuf, pl.loc_site);
              }
              res.rbuf += '\t';
              if (pl.loc_pos >= 0) FASTag::appendNum(res.rbuf, pl.loc_score);
              res.rbuf += '\t';
              if (pl.loc_pos >= 0) FASTag::appendNum(res.rbuf, pl.loc_ties);
              if (recon_loc_detail)
              {
                // loc_evidence: the best less the best rival (shared ions
                // cancel); loc_sites: every site sharing loc_score.
                res.rbuf += '\t';
                if (pl.loc_pos >= 0) FASTag::appendNum(res.rbuf, pl.loc_evidence);
                res.rbuf += '\t';
                if (pl.loc_pos >= 0)
                  for (size_t k = 0; k < pl.loc_tied.size(); ++k)
                  {
                    const int j = pl.loc_tied[k];
                    if (k) res.rbuf += ';';
                    res.rbuf += pl.peptide[static_cast<size_t>(j)];
                    FASTag::appendNum(res.rbuf, pl.loc_site + static_cast<size_t>(j - pl.loc_pos));
                  }
                // pep_start (F5 follow-up): the peptide's first residue,
                // 1-based in the protein, so loc_site - pep_start is the
                // 0-based peptide index (as region) without the FASTA.
                res.rbuf += '\t';
                FASTag::appendNum(res.rbuf, pl.start + 1);
              }
            }
            res.rbuf += '\n';
          }
        }
        if (recon_ids_on) FASTag::addReconHits(id_hits, places, t.seq, t.evalue, hy.charge, id_fixed);
        // ---- 1.12 A: per-tag placement records ----
        if (handoff_on && sel)
        {
          // #5: the spectra the protease check counts (once each), and the
          // qualifying placements of the shortlist.
          FASTag::ClusterAcc::ThreadA& a = pt.acc.a;
          if (!t.gapped && t.evalue <= 1.0 && a.last_counted != index)
          {
            ++a.protease_spectra;
            a.last_counted = index;
          }
          // 1.13 item 20: windows by flank mass, kept by the cleavage
          // rule after the run (Cleavage::WindowFilter).
          std::vector<FASTag::Reconciliation> sl_by_mass;
          if (sl_nontryptic && shortlist_on && t.evalue <= sl_settings.max_evalue)
            sl_by_mass = recon.reconcileByMass(FASTag::baseSequence(t.seq), t.nterm_mass, t.cterm_mass,
                                               tag_cz ? &cz_pair : nullptr);
          if (shortlist_on && t.evalue <= sl_settings.max_evalue)
            for (const auto& pl : (sl_nontryptic ? sl_by_mass : places))
            {
              double flank = 0.0;
              if (!pl.nterm_match) flank = pl.reversed ? t.cterm_mass : t.nterm_mass;
              else if (!pl.cterm_match) flank = pl.reversed ? t.nterm_mass : t.cterm_mass;
              const double tol_da = p.tol_ppm ? flank * p.frag_tol * 1e-6 : p.frag_tol;
              const auto cls = FASTag::Shortlist::classifyPlacement(pl.nterm_match, pl.cterm_match, pl.delta_mass,
                                                                    fixed_term_n, fixed_term_c, tol_da);
              if (cls == FASTag::Shortlist::Placement::GAPPED && !sl_settings.gapped) continue;
              FASTag::Shortlist::Evidence ev;
              ev.spectrum = static_cast<std::uint32_t>(index);
              ev.protein = pl.protein_index;
              ev.evalue = static_cast<float>(t.evalue);
              ev.window_start = static_cast<std::uint32_t>(pl.start);
              ev.window_len = static_cast<std::uint16_t>(std::min<std::size_t>(pl.peptide.size(), 65535));
              ev.exact = cls != FASTag::Shortlist::Placement::GAPPED;
              a.sl.push_back(ev);
            }
        }
        // ---- 1.12 D: per-tag placement records ----
        if (alk_tag)  // #3g
          FASTag::Alkylation::addTag(pt.acc.d.alk, alk_vote, places, t.evalue, alk_settings, alk_forms);
        // A candidate for the spectrum's -delta_out sample (chosen after
        // the loop): this tag's placements.
        if (delta_on && sel) delta_tagged = true;
        if (delta_on && sel && !places.empty())
        {
          const bool better = !delta_have || t.evalue < delta_e;
          if (better || delta_keep_all)
          {
            DeltaCand c;
            c.ti = ti;
            c.evalue = t.evalue;
            c.places = places;
            c.modded = tag_modded;
            c.cz = tag_cz;
            if (tag_modded) c.shift = tag_shift;
            if (delta_keep_all)
            {
              c.folded.reserve(places.size());
              for (const auto& pl : places)
              {
                std::string f = pl.peptide;
                for (char& ch : f) if (ch == 'I') ch = 'L';
                c.folded.push_back(std::move(f));
              }
            }
            if (better) delta_best = c;
            if (delta_keep_all) delta_all.push_back(std::move(c));
          }
          if (better) delta_e = t.evalue;
          delta_have = true;
        }
      }
    }
    if (delta_tagged) ++pt.delta_tagged;
    if (delta_have)
    {
      ++pt.delta_placed;
      // ---- the spectrum's -delta_out sample ----
      // min_delta (1.15): the lowest-E-value tag (the first on a tie) and
      // its smallest-|delta| placement (the first on a tie). Its support
      // (-delta_spectra_out): the placed tags that agree with it (the same
      // peptide, I/L folded, and a gap within DELTA_CONSENSUS_DA).
      constexpr double DELTA_CONSENSUS_DA = 0.05;
      auto support = [&](const std::string& pep, double d) {
        int n = 0;
        for (const DeltaCand& c2 : delta_all)
          for (size_t k = 0; k < c2.places.size(); ++k)
            if (c2.folded[k] == pep && std::fabs(c2.places[k].delta_mass - d) <= DELTA_CONSENSUS_DA) { ++n; break; }
        return n;
      };
      const DeltaCand* selc = &delta_best;
      size_t selk = 0;
      int sel_support = 0;
      for (size_t k = 1; k < selc->places.size(); ++k)
        if (std::fabs(selc->places[k].delta_mass) < std::fabs(selc->places[selk].delta_mass)) selk = k;
      if (delta_per_spectrum)
      {
        std::string f = selc->places[selk].peptide;
        for (char& ch : f) if (ch == 'I') ch = 'L';
        sel_support = support(f, selc->places[selk].delta_mass);
      }
      const FASTag::Tag& t = tags[selc->ti];
      const FASTag::Hyp::Hypothesis& hy = hyp_of(selc->ti);
      const FASTag::Reconciliation* best = &selc->places[selk];
      const std::vector<double>* tshift = selc->modded ? &selc->shift : nullptr;
      const FASTag::IonSeries::IonPair* tser = selc->cz ? &cz_pair : nullptr;
      // The delta lives on the mismatched side; the spectrum flank that
      // fed it is nterm/cterm swapped for reversed placements. A 0.0
      // there is indistinguishable from FASTagger's negative-flank clamp,
      // so the sample is excluded either way and counted.
      double side_flank = 0.0;
      if (!best->nterm_match) side_flank = best->reversed ? t.cterm_mass : t.nterm_mass;
      else if (!best->cterm_match) side_flank = best->reversed ? t.nterm_mass : t.cterm_mass;
      delta_clamped = std::fabs(best->delta_mass) > 1e-6 && side_flank == 0.0;
      delta_sample.delta = best->delta_mass;
      delta_sample.interp = best->delta_interp;
      delta_sample.charge = hy.charge > 0 ? hy.charge : 2;
      delta_sample.charge_assumed = hy.charge <= 0 || hy.src == FASTag::Hyp::ChargeSource::ASSUMED;
      delta_sample.gap_side = !best->nterm_match ? 'N' : !best->cterm_match ? 'C' : '-';
      // The precursor-derived flank: the N-side of a forward (y-read)
      // placement, the C-side of a reversed one (TagReconciler::tryPlace_).
      delta_sample.precursor_flank = delta_sample.gap_side != '-' && ((delta_sample.gap_side == 'N') != best->reversed);
      for (const auto& pl : selc->places)
      {
        if (std::fabs(pl.delta_mass) <= 1e-6) ++delta_sample.n_exact;
        else ++delta_sample.n_gapped;
      }
      delta_sample.exact_vs_gapped = delta_sample.n_exact > 0 && delta_sample.n_gapped > 0;
      if (delta_sites)
      {
        // The placement selected, localized on this spectrum's peaks with
        // -delta_loc_model (COUNT: as -recon_localize does).
        FASTag::Reconciliation chosen = *best;
        chosen.loc_pos = -1; chosen.loc_score = 0; chosen.loc_ties = 0; chosen.loc_evidence = 0;
        chosen.loc_alternatives = 0; chosen.loc_excluded = 0; chosen.loc_site = 0; chosen.loc_tied.clear();
        recon.localize(chosen, loc_peaks, hy.charge, tshift, tser, delta_loc_model);
        delta_sample.gap = chosen.region_hi >= chosen.region_lo && std::fabs(chosen.delta_mass) > 1e-6;
        delta_sample.region_gap = delta_sample.gap;
        const FASTag::ShiftSurvey::LocClass lc = FASTag::ShiftSurvey::locClass(chosen, delta_loc_min_evidence);
        delta_sample.loc_class = static_cast<std::uint8_t>(lc);
        FASTag::ShiftSurvey::Site site;
        const bool localized = delta_sample.gap && FASTag::ShiftSurvey::siteOf(chosen, site, delta_loc_min_evidence);
        delta_sample.site = localized ? FASTag::ShiftSurvey::siteKey(site) : std::string();
        delta_sample.pep_mass = chosen.pep_mass;
        // The observation class, before any catalogue name.
        if (std::fabs(chosen.delta_mass) > 1e-6)
        {
          namespace SS = FASTag::ShiftSurvey;
          SS::Observation ob;
          ob.delta = chosen.delta_mass;
          ob.tol_da = survey_ppm ? survey_tol * chosen.pep_mass * 1e-6 : survey_tol;
          ob.precursor_flank = delta_sample.precursor_flank;
          ob.interp = chosen.delta_interp;
          const uint32_t L = static_cast<uint32_t>(chosen.win_end - chosen.win_start);  // a peptide window
          const FASTag::ProteomeIndex::Pos pstart = chosen.win_start - chosen.start;
          const FASTag::ProteomeIndex::Pos pend = pstart + pindex.proteinLength(chosen.protein_index);
          for (uint32_t k = 1; k <= 3; ++k)
          {
            if (delta_sample.gap_side == 'N' && chosen.win_start >= pstart + k)
              ob.beyond.push_back(pindex.massBetween(chosen.win_start - k, chosen.win_start));
            if (delta_sample.gap_side == 'C' && chosen.win_end + k <= pend)
              ob.beyond.push_back(pindex.massBetween(chosen.win_end, chosen.win_end + k));
          }
          if (delta_sample.gap)
          {
            const uint32_t n_reg = static_cast<uint32_t>(chosen.region_hi - chosen.region_lo + 1);
            for (uint32_t k = 1; k <= 3 && k <= n_reg; ++k)
            {
              if (delta_sample.gap_side == 'N') ob.inside.push_back(pindex.massBetween(chosen.win_start, chosen.win_start + k));
              else ob.inside.push_back(pindex.massBetween(chosen.win_end - k, chosen.win_end));
            }
            ob.region = chosen.peptide.substr(static_cast<size_t>(chosen.region_lo), n_reg);
          }
          ob.localized = localized;
          if (localized) ob.sites.push_back(site);
          else if (delta_sample.gap)
            for (int j = chosen.region_lo; j <= chosen.region_hi; ++j)
            {
              SS::Site st;
              st.residue = chosen.peptide[static_cast<size_t>(j)];
              if (delta_sample.gap_side == 'N' && j == 0) { st.kind = 'N'; st.protein_term = chosen.protein_nterm; }
              else if (delta_sample.gap_side == 'C' && j == static_cast<int>(L) - 1) { st.kind = 'C'; st.protein_term = chosen.protein_cterm; }
              ob.sites.push_back(st);
            }
          else if (!chosen.peptide.empty())
          {
            // No residue between the tag and the terminus: the gap is on the terminus.
            SS::Site st;
            st.kind = delta_sample.gap_side == 'N' ? 'N' : 'C';
            st.residue = st.kind == 'N' ? chosen.peptide.front() : chosen.peptide.back();
            st.protein_term = st.kind == 'N' ? chosen.protein_nterm : chosen.protein_cterm;
            ob.sites.push_back(st);
          }
          delta_sample.obs_class = static_cast<std::uint8_t>(
              SS::observationClass(ob, survey_unimod, survey_fixed, delta_per_spectrum ? &delta_sample.obs_detail : nullptr));
          // 1.21.6: the region (or, for a gap with no residue between the tag
          // and the terminus, that terminal residue) for the sited counts.
          if (!chosen.peptide.empty())
          {
            const bool nside = delta_sample.gap_side == 'N';
            if (delta_sample.gap)
            {
              delta_sample.gap_residues = ob.region;
              if (nside && chosen.region_lo == 0) delta_sample.gap_ends |= chosen.protein_nterm ? 5 : 1;
              if (!nside && chosen.region_hi == static_cast<int>(L) - 1) delta_sample.gap_ends |= chosen.protein_cterm ? 10 : 2;
            }
            else
            {
              delta_sample.gap_residues = std::string(1, nside ? chosen.peptide.front() : chosen.peptide.back());
              delta_sample.gap_ends = nside ? (chosen.protein_nterm ? 5 : 1) : (chosen.protein_cterm ? 10 : 2);
            }
          }
        }
        if (delta_per_spectrum)
        {
          delta_sample.index = index;
          delta_sample.native_id = spec.getNativeID();
          delta_sample.peptide = chosen.peptide;
          delta_sample.site_pos = delta_sample.gap ? chosen.loc_pos : -1;
          delta_sample.loc_evidence = chosen.loc_evidence;
          delta_sample.loc_score = chosen.loc_pos >= 0 ? chosen.loc_score : 0;
          delta_sample.loc_ties = chosen.loc_pos >= 0 ? chosen.loc_ties : 0;
          delta_sample.loc_excluded = chosen.loc_excluded;
          delta_sample.evalue = t.evalue;
          delta_sample.tag = t.seq;
          delta_sample.protein = chosen.protein;
          for (char& ch : delta_sample.protein) if (ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
          delta_sample.reversed = chosen.reversed;
          delta_sample.pos = static_cast<int>(chosen.pos);
          delta_sample.region_lo = chosen.region_lo;
          delta_sample.region_hi = chosen.region_hi;
          delta_sample.prec_iso = hy.iso;
          {
            using CS = FASTag::Hyp::ChargeSource;
            delta_sample.charge_src = hy.charge <= 0 || hy.src == CS::ASSUMED ? "assumed"
                                    : hy.src == CS::HEADER ? "given" : "inferred";
          }
          delta_sample.n_placements = static_cast<int>(selc->places.size());
          delta_sample.tag_support = sel_support;
          delta_sample.tags_placed = static_cast<int>(delta_all.size());
          {
            std::vector<std::string> peps;
            char num[40];
            for (const auto& pl : selc->places)
            {
              std::string f = pl.peptide;
              for (char& ch : f) if (ch == 'I') ch = 'L';
              peps.push_back(f);
              if (!delta_sample.placements.empty()) delta_sample.placements += ';';
              std::string prot = pl.protein;
              for (char& ch : prot) if (ch == '\t' || ch == '\n' || ch == '\r' || ch == ';' || ch == '|') ch = ' ';
              std::snprintf(num, sizeof num, "|%zu|%c|%.6f", pl.pos + 1, pl.reversed ? 'r' : 'f', pl.delta_mass);
              delta_sample.placements += prot + '|' + pl.peptide + num;
            }
            std::sort(peps.begin(), peps.end());
            delta_sample.n_peptides = static_cast<int>(std::unique(peps.begin(), peps.end()) - peps.begin());
          }
          if (delta_loc_null > 0.0 && delta_sample.gap)
          {
            // The null: the same placement on the spectrum's peaks moved by
            // -delta_loc_null in m/z (the same peak density, no ladder).
            FASTag::Reconciliation nul = *best;
            nul.loc_pos = -1; nul.loc_score = 0; nul.loc_ties = 0; nul.loc_evidence = 0;
            nul.loc_alternatives = 0; nul.loc_excluded = 0; nul.loc_site = 0; nul.loc_tied.clear();
            MSSpectrum moved = loc_peaks;
            for (auto& pk : moved) pk.setMZ(pk.getMZ() + delta_loc_null);
            recon.localize(nul, moved, hy.charge, tshift, tser, delta_loc_model);
            delta_sample.null_class = FASTag::ShiftSurvey::locClassName(FASTag::ShiftSurvey::locClass(nul, delta_loc_min_evidence));
            delta_sample.null_evidence = nul.loc_alternatives > 0 ? nul.loc_evidence : 0;
          }
        }
      }
      if (delta_clamped) ++pt.delta_clamped;
      else pt.delta.push_back(std::move(delta_sample));
    }
    FASTag::Alkylation::addSpectrum(pt.acc.d.alk, alk_vote);  // 1.12 D #3g
    if (!id_hits.empty())
      res.ids.push_back(FASTag::reconSpectrum(spec.getNativeID(), spec.getRT(), prec.getMZ(),
                                              std::move(id_hits)));
    if (res.census)
    {
      // The selected hypothesis' facts (#6; all rows at the defaults).
      for (const auto& h : hyps)
        if (h.selected) crow.charge_used = h.charge > 0 ? h.charge : 2;
      cfacts.enough_peaks = cdiag.enough_peaks;
      cfacts.n_found = sel_found;
      cfacts.n_reported = ctags.size() - census_dropped;
      cfacts.n_placed = cplaced;
      cfacts.count_placements = recon_on;
      crow.status = FASTag::Census::classify(cfacts);
      crow.prepared = cdiag.prepared;
      crow.n_kept = cdiag.n_kept;
      crow.n_edges = cdiag.n_edges;
      crow.n_compl = cdiag.n_compl;
      crow.n_found = sel_found;
      crow.n_reported = ctags.size() - census_dropped;
      const size_t best = FASTag::Census::bestTag(ctags);
      if (best != FASTag::Census::NO_INDEX)
      {
        crow.has_best = true;
        crow.best = ctags[best];
        crow.tag_cover = FASTag::Census::tagCoverOf(ctags);
        crow.max_len = cmax_len;
        // While any orientation is unresolved every residue is folded (known
        // tags after their exact placement), each on its own, so a known and
        // an unresolved read of one stretch, and overlapping tags, count each
        // residue once; folding a folded span changes nothing. The longest
        // tag is the other lower bound.
        // -census_mirror_check: two database orientations that place the
        // same residues as mirror images cannot both be right; the spectrum
        // is folded as if an orientation were unresolved, and res_cover is
        // never above its count as placed (Census::mirrorFoldedCover).
        if (census_mirror_on && !cres_folded && FASTag::Census::mirrorConflict(cres, cres_blk))
        {
          crow.res_cover = FASTag::Census::mirrorFoldedCover(cres, cres_blk, cmax_len);
          crow.mirror_folded = true;
          cres_exact = false;
        }
        else
        {
          if (cres_folded)
            for (const FASTag::Census::SpanBlock& b : cres_blk)
              FASTag::Census::foldResidueSpans(cres, b.first, b.last, b.axis);
          crow.res_cover = FASTag::Census::resCoverLowerBound(cres, cmax_len);
        }
        crow.res_cover_exact = cres_exact;
      }
      const size_t pre = FASTag::Census::bestTag(cpre);
      if (census_score_on && pre != FASTag::Census::NO_INDEX)
      {
        crow.has_pre = true;
        crow.pre_best = cpre[pre];
        crow.pre_tag_cover = FASTag::Census::tagCoverOf(cpre);
      }
      pt.acc.f.census.add(crow);
    }
    return res;
  };

  // Per-row (evalue, is_entrapment) in FILE order, appended spectrum by
  // spectrum in write_row -- the q_db post-pass walks the written TSV and this
  // vector in lockstep. ~17 bytes/row: the cost of a whole-run calibration
  // curve.
  std::vector<std::pair<double, bool>> row_meta;
  // -recon_id_out, in input order: OpenMS's writers take the whole run, so
  // the identifications are held until the end; memory grows with the
  // placements written.
  PeptideIdentificationList recon_ids;

  // Record one spectrum's result at its BLOCK-LOCAL index. The index is the
  // caller's, so output order never depends on scheduling.
  auto record = [&](Block& b, size_t idx, SpecResult&& r, const MSSpectrum& spec)
  {
    // Glyco covers every spectrum the tagger PROCESSED (MS2, non-empty,
    // precursor-bearing) -- BEFORE the empty-buf gate: glyco spectra are
    // exactly the tag-poor ones the gate would drop. The raw peak list is
    // scanned so peak budgets can never eat the oxonium region.
    if (glyco_on && spec.getMSLevel() == 2 && !spec.empty() && !spec.getPrecursors().empty())
    {
      const MSSpectrum* sp = &spec;
      MSSpectrum sorted_copy;
      if (!spec.isSorted())
      {
        sorted_copy = spec;
        sorted_copy.sortByPosition();
        sp = &sorted_copy;
      }
      const auto g = FASTag::scanOxonium(*sp, p.frag_tol, p.tol_ppm, glyco_min_fraction);
      std::string& gr = b.glyco_rows[idx];
      gr.clear();
      appendField_(gr, spec.getNativeID());
      gr += '\t';
      FASTag::appendNum(gr, g.n_matched); gr += '\t';
      FASTag::appendNum(gr, g.frac, std::chars_format::fixed, 3); gr += '\t';
      gr += g.glyco ? '1' : '0';           gr += '\t';
      gr += g.ions;
      gr += '\n';
    }
    // -census: every MS2 spectrum read has a row, tagged or not.
    if (r.census)
    {
      std::string& cr = b.acc.f.census_rows[idx];
      cr.clear();
      FASTag::Census::appendRow(cr, r.census_row, spec.getNativeID(), ion_column, census_score_on);
    }
    if (r.buf.empty()) return;  // rbuf is only ever non-empty alongside buf
    b.rows[idx].swap(r.buf);
    if (rows_bound) rows_waiting.fetch_add(b.rows[idx].size(), std::memory_order_relaxed);
    if (recon_on) b.recon_rows[idx].swap(r.rbuf);
    if (recon_ids_on) b.recon_id_lists[idx].swap(r.ids);
    if (entrap_on) b.row_meta[idx].swap(r.meta);
    if (species_sel_on) b.row_species[idx].swap(r.row_species);
    if (hybrid_both) b.row_series[idx].swap(r.row_series);
    if (want_species) b.species_rows[idx].swap(r.sbuf);
    b.row_cz[idx] = r.cz ? 1 : 0;
    b.keep[idx] = 1;
    // A spectrum whose only reported tags are entrapment matches is
    // calibration material, not a hit -- keep it out of -out_spectra.
    if (want_out) b.keep_target[idx] = r.any_target ? 1 : 0;
  };

  // Size a block's buffers (capacity is recycled across blocks) and reset
  // its keep flags. Callers must not resize a block while it is being
  // tagged or written.
  auto prep_block = [&](Block& b, size_t base, size_t n_used)
  {
    b.base = base;
    if (b.rows.size() < n_used)
    {
      b.rows.resize(n_used);
      if (recon_on) b.recon_rows.resize(n_used);
      if (recon_ids_on) b.recon_id_lists.resize(n_used);
      if (glyco_on) b.glyco_rows.resize(n_used);
      if (entrap_on) b.row_meta.resize(n_used);
      if (species_sel_on) b.row_species.resize(n_used);
      if (hybrid_both) b.row_series.resize(n_used);
      if (want_species) b.species_rows.resize(n_used);
    }
    b.keep.assign(n_used, 0);
    b.row_cz.assign(n_used, 0);
    if (want_out) b.keep_target.assign(n_used, 0);
    b.acc.prepare(n_used);
  };

  // -species consumes (spectrum id, tag) pairs from the REPORTED rows,
  // collected in write_row as each row is written: id + tag is far smaller
  // than the rows, which are recycled per block.
  const bool species_use_gapped = getFlag_("species_use_gapped");
  // Per spectrum: (tag, E-value) of every row that may count, in row order.
  std::map<std::string, std::vector<std::pair<std::string, double>>> by_spec;
  // #15 phase B: -species counts b/y tags only (PLAN-INTEGRATION 2.3,
  // contract 2); the c/z rows it leaves out (writer thread only).
  size_t species_cz_excluded = 0;

  // Write one recorded spectrum's rows and recycle its buffers (write_row),
  // and empty the chunks at the end of each block (end_block).
  //
  // Runs on the writer thread, spectrum by spectrum in input order (see the
  // loop), so everything it appends to -- the streams, the glyco counters,
  // row_meta, by_spec, kept_idx -- is touched by one thread only and read
  // after the last write is joined.
  //
  // Rows go to the files in chunks of a few MB, not one stream insertion per
  // spectrum. libstdc++'s filebuf hands any insertion of 1 KiB or more to a
  // write(2) of its own, whatever its buffer size, and one spectrum's rows
  // are ~1.7 KB at benchmark settings: one system call per spectrum, enough
  // to make the writer hold the loop back through the block ring at high
  // thread counts. 4 MB, emptied at the end of every block; larger only
  // holds more memory.
  constexpr size_t WRITE_CHUNK = size_t(4) << 20;
  std::string tsv_pending, rtsv_pending, ctsv_pending;
  auto drain = [](std::ofstream& os, std::string& pending)
  {
    if (pending.empty()) return;
    os.write(pending.data(), static_cast<std::streamsize>(pending.size()));
    pending.clear();
  };
  auto put_rows = [&](std::ofstream& os, std::string& pending, const std::string& text)
  {
    pending += text;
    if (pending.size() >= WRITE_CHUNK) drain(os, pending);
  };
  auto write_row = [&](Block& b, size_t i)
  {
    if (glyco_on && !b.glyco_rows[i].empty())
    {
      gtsv << b.glyco_rows[i];
      // 4th field is the 0/1 flag; count flagged spectra for the summary.
      size_t tp = b.glyco_rows[i].find('\t');
      for (int f = 0; f < 2 && tp != std::string::npos; ++f)
        tp = b.glyco_rows[i].find('\t', tp + 1);
      if (tp != std::string::npos && b.glyco_rows[i].compare(tp + 1, 1, "1") == 0) ++n_glyco;
      ++n_glyco_scanned;
      b.glyco_rows[i].clear();
    }
    if (census_on && !b.acc.f.census_rows[i].empty())
    {
      put_rows(ctsv, ctsv_pending, b.acc.f.census_rows[i]);
      b.acc.f.census_rows[i].clear();
    }
    if (!b.keep[i]) return;
    if (!qc_only) put_rows(tsv, tsv_pending, b.rows[i]);
    if (rows_bound) rows_waiting.fetch_sub(b.rows[i].size(), std::memory_order_relaxed);
    if (recon_on && !b.recon_rows[i].empty()) { put_rows(rtsv, rtsv_pending, b.recon_rows[i]); b.recon_rows[i].clear(); }
    if (recon_ids_on)
    {
      for (PeptideIdentification& id : b.recon_id_lists[i]) recon_ids.push_back(std::move(id));
      b.recon_id_lists[i].clear();
    }
    if (entrap_on)
    {
      row_meta.insert(row_meta.end(), b.row_meta[i].begin(), b.row_meta[i].end());
      b.row_meta[i].clear();
    }
    if (want_species)
    {
      // Every row of the spectrum: the written ones, or all of them when
      // -subsume_tags left some out of -out (Block::species_rows).
      const std::string& r = b.species_rows[i].empty() ? b.rows[i] : b.species_rows[i];
      size_t start = 0, row = 0, rix = 0;
      // 1.13 item 10: per-row series of a two-pass hybrid spectrum.
      const std::vector<char>* rser =
          hybrid_both && !b.row_series[i].empty() ? &b.row_series[i] : nullptr;
      std::string id, tag;
      bool gapped = false;
      double evalue = 0;
      while (start < r.size())
      {
        size_t nl = r.find('\n', start);
        if (nl == std::string::npos) nl = r.size();
        const bool row_is_cz = rser && rix < rser->size() && (*rser)[rix];
        ++rix;
        // #6: a row of a losing precursor hypothesis is no species
        // evidence (the per-row flag from tag_one, not a TSV column).
        if (species_sel_on && !b.row_species[i][row++]) { start = nl + 1; continue; }
        // #15 phase B: a c/z row (Block::row_cz, one flag per spectrum,
        // every row of it alike) is left out and counted.
        if (b.row_cz[i] || row_is_cz) ++species_cz_excluded;
        else if (readSpeciesFields_(r, start, nl, id, tag, gapped, evalue))
        {
          // Skip GAPPED tags unless asked for. A gap spells two residues
          // from one summed mass -- an inference, not a read -- and an
          // exact k-mer lookup cannot tell the difference, so a gapped tag
          // matches taxa it never evidenced. Measured on PXD000001: with
          // gapped tags admitted, the true genus falls from rank 1 to rank
          // 20 and cereal genomes take the top of the table.
          if (species_use_gapped) gapped = false;
          if (!gapped) by_spec[std::move(id)].emplace_back(std::move(tag), evalue);
        }
        start = nl + 1;
      }
    }
    b.rows[i].clear();
    if (want_species) b.species_rows[i].clear();
    if (want_out && b.keep_target[i]) kept_idx.push_back(static_cast<Size>(b.base + i));
  };
  auto end_block = [&]()
  {
    if (!qc_only) drain(tsv, tsv_pending);
    if (recon_on) drain(rtsv, rtsv_pending);
    if (census_on) drain(ctsv, ctsv_pending);
  };

  // Progress reporting (opt-in via -progress), shared across both input paths.
  // One atomic counter; the single thread that observes each step boundary
  // emits one line under a critical section, so lines never interleave.
  const bool emit_progress = getFlag_("progress_events");
  std::atomic<long long> progress_done{0};
  const long long progress_total = static_cast<long long>(n_spec);
  std::atomic<int> progress_pct{-1};
  std::atomic<long long> progress_ms{0};
  const auto progress_t0 = std::chrono::steady_clock::now();
  auto elapsed_ms = [&progress_t0]() {
    return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - progress_t0).count());
  };

  // At most ONE line per whole percent, and at least one every 5 s.
  //
  // "At most one per percent", not "one for every percent": the emitting
  // thread reports the counter's CURRENT value, which other threads have
  // advanced past, so a busy run legitimately jumps 5% -> 8%. That is right
  // for a progress bar and wrong to describe as per-percent.
  //
  // Percent alone goes quiet for minutes on a slow file, which reads as a
  // hung GUI; a pure time interval spams a fast run. Together the line rate
  // is bounded by ~101 + elapsed/5s regardless of file size or speed.
  auto tick = [&]()
  {
    if (!emit_progress) return;
    const long long d = ++progress_done;
    const int pct = progress_total > 0 ? static_cast<int>((d * 100) / progress_total) : -1;
    // 100% is NOT emitted here. The loop finishing is not the tool finishing --
    // species classification and -out_spectra still run -- so the completion
    // line is reserved for the end of main_(). Without this the last percent
    // and the completion line print the same text twice.
    bool want = (d == 1) || (pct < 100 && pct > progress_pct.load(std::memory_order_relaxed));
    // The clock is read on EVERY tick: sampling it would break the 5 s
    // guarantee exactly on slow spectra, and steady_clock::now() is tens of
    // nanoseconds against microseconds-to-seconds of tagging per spectrum.
    if (!want && elapsed_ms() - progress_ms.load(std::memory_order_relaxed) >= 5000)
    {
      want = true;
    }
    if (!want) return;
#pragma omp critical(fastag_progress)
    {
      // Re-check under the lock: several threads can decide to emit at once,
      // and without this they each print a line for the same percent.
      const long long dd = progress_done.load();
      const long long tt = progress_total;
      const int pp = tt > 0 ? static_cast<int>((dd * 100) / tt) : -1;
      const long long now = elapsed_ms();
      if (dd == 1 || (pp < 100 && pp > progress_pct.load())
          || (pp < 100 && now - progress_ms.load() >= 5000))
      {
        progress_pct.store(pp);
        progress_ms.store(now);
        std::cerr << "FASTAG_PROGRESS done=" << dd << " total=" << tt << std::endl;
      }
    }
  };

  // FASTAG_TIMING=1 breaks the run into phases on stderr. Diagnostic only:
  // wall time that no phase claims is the thing worth chasing.
  const bool timing = std::getenv("FASTAG_TIMING") != nullptr;
  using Clock = std::chrono::steady_clock;
  const auto t_loop_start = Clock::now();
  double t_readers = 0, t_prep = 0, t_parallel = 0, t_write = 0, t_write_busy = 0;
  auto secs = [](Clock::time_point a, Clock::time_point b)
  { return std::chrono::duration<double>(b - a).count(); };

  // One reader per thread, built before the loop; for mzPeak a picker per
  // thread (profile MS2 is centroided on the reading thread).
  std::vector<std::unique_ptr<IMSExperimentRandomAccess>> readers(read_threads);
  std::vector<std::unique_ptr<FASTag::IndexedMzMLReader>> freaders(read_threads);
  std::vector<std::unique_ptr<FASTag::MgfReader>> mreaders(read_threads);
  std::vector<std::unique_ptr<IMSExperimentRandomAccess>> vreaders(read_threads);
  std::vector<std::unique_ptr<PeakPickerHiRes>> pickers(read_threads);
  // Test hook (test/input_identity_cli_test.sh, with FASTAG_TEST_HOOKS=1): another file is renamed
  // onto the input here, after the run opened it and before each thread's reader opens it again.
  if (const char* hooks = std::getenv("FASTAG_TEST_HOOKS"); hooks && std::strcmp(hooks, "1") == 0)
    if (const char* other = std::getenv("FASTAG_TEST_RENAME_ONTO_INPUT"); other && *other)
    {
      std::error_code ec;
      std::filesystem::rename(other, in, ec);
      std::cerr << "FASTAG_TEST renamed onto the input" << (ec ? ": failed, " + ec.message() : std::string())
                << std::endl;
    }
  const auto t_readers_a = Clock::now();
  for (int t = 0; t < read_threads; ++t)
  {
    // Copy-constructed (clone()), not assigned: OnDiscMSExperiment's
    // operator= is private. Each copy keeps its own open streams and is used
    // by one thread only, which is what both readers document as required.
    if (streaming) readers[t] = ondisc->clone();
    if (fastmz) freaders[t] = std::make_unique<FASTag::IndexedMzMLReader>(*fastmz);
    if (gz_live) freaders[t]->paceFor(static_cast<std::size_t>(t));  // where each thread reads holds the pass back
    if (mgf) mreaders[t] = std::make_unique<FASTag::MgfReader>(*mgf);
    if (vra) vreaders[t] = vra->clone();
    if (mzs) pickers[t] = std::make_unique<PeakPickerHiRes>();
  }
  t_readers = secs(t_readers_a, Clock::now());
  // 1.13 -check_header_charge: MS1 access for the formats that keep MS1
  // scans (indexed or in-memory mzML); MGF and mzPeak have none here.
  if (hdr_check_on && !mgf && !mzs)
    ms1_read = [&](size_t tid, size_t j, bool peaks) -> MSSpectrum {
      if (freaders[tid]) return peaks ? freaders[tid]->getSpectrumAnyLevel(j) : freaders[tid]->getSpectrumMetadata(j);
      if (vreaders[tid]) return peaks ? vreaders[tid]->getSpectrum(j) : vreaders[tid]->getSpectrumMetadata(j);
      if (readers[tid]) return peaks ? readers[tid]->getSpectrum(j) : ondisc_meta->operator[](j);
      if (peaks) return exp[j];
      MSSpectrum m;
      m.setMSLevel(exp[j].getMSLevel());
      return m;
    };

  // ONE parallel region over the whole run. Blocks only bound the memory the
  // results take; a writer thread empties them in input order. A region per
  // block would put a barrier at every block end; with one region the
  // stragglers of one block overlap the start of the next instead.
  //
  // A ring of RING buffers. Chunks are handed out in index order
  // (monotonic), so a thread reaching block k knows every earlier chunk is
  // taken; it waits only while block k's buffer still holds block k - RING,
  // which the writer is then writing. That cannot deadlock: the oldest block
  // that is still open is held only by threads that are not waiting. Three
  // buffers: one being written, one being finished by the stragglers, one
  // taking the frontier.
  //
  // The writer is a plain thread, not a team member, and the team waits for
  // it on a condition variable: nobody spins while a block is written
  // (spinning team members steal enough bandwidth from the writer to cost
  // more than the single region saves).
  //
  // The writer writes each spectrum as soon as it and every spectrum before
  // it are recorded, not once its whole block is: writing a block only when
  // its last spectrum was recorded left the last block (up to BLOCK spectra
  // of rows, a fifth of the output on a run of 166,697 spectra) to be written
  // after the loop, 0.2-0.3 s at 64-128 threads while the team stood idle.
  // When it has caught up with the team, the writer sleeps WRITER_NAP and
  // looks again (at most ~1,000 wake-ups a second, whatever the thread
  // count, and at most that long after the loop); the team does nothing for
  // it but mark each spectrum recorded.
  const size_t n_blocks = static_cast<size_t>((n_spec + static_cast<SignedSize>(BLOCK) - 1)
                                              / static_cast<SignedSize>(BLOCK));
  auto block_size = [&](size_t k)
  { return static_cast<size_t>(std::min<SignedSize>(n_spec - static_cast<SignedSize>(k * BLOCK),
                                                    static_cast<SignedSize>(BLOCK))); };
  // Per spectrum: 1 once its slot is final (recorded, or skipped). Released
  // by the team, acquired by the writer.
  const size_t n_flags = std::max<size_t>(static_cast<size_t>(n_spec), 1);
  std::unique_ptr<std::atomic<unsigned char>[]> recorded(new std::atomic<unsigned char>[n_flags]);
  for (size_t i = 0; i < n_flags; ++i) recorded[i].store(0, std::memory_order_relaxed);
  constexpr std::chrono::milliseconds WRITER_NAP{1};
  std::mutex ring_mutex;
  std::condition_variable ring_cv;
  size_t open_upto = std::min(RING, n_blocks);  ///< blocks below have a prepared buffer (ring_mutex)
  std::atomic<size_t> open_hint{open_upto};      ///< its lock-free copy, for the common case
  bool write_abort = false;                      ///< the writer failed (ring_mutex)
  std::atomic<bool> abort_hint{false};
  std::exception_ptr write_failed;
  std::exception_ptr work_failed;                ///< first reader/tagger failure (ring_mutex)

  const auto t_prep_a = Clock::now();
  for (size_t k = 0; k < open_upto; ++k) prep_block(blocks[k % RING], k * BLOCK, block_size(k));
  t_prep = secs(t_prep_a, Clock::now());

  // FASTAG_TIMING: each thread's exit from its last chunk. Allocated before
  // the writer starts: a throw between its start and join() would destroy a
  // joinable std::thread (std::terminate).
  std::vector<Clock::time_point> t_done(static_cast<size_t>(read_threads));
  std::thread writer([&]
  {
    try
    {
      for (size_t k = 0; k < n_blocks; ++k)
      {
        auto a = Clock::now();
        Block& b = blocks[k % RING];
        const size_t n = block_size(k);
        for (size_t i = 0; i < n; ++i)
        {
          if (!recorded[k * BLOCK + i].load(std::memory_order_acquire))
          {
            t_write_busy += secs(a, Clock::now());
            while (!recorded[k * BLOCK + i].load(std::memory_order_acquire))
              std::this_thread::sleep_for(WRITER_NAP);
            a = Clock::now();
          }
          write_row(b, i);
          if (rows_bound) written_next.store(k * BLOCK + i + 1, std::memory_order_relaxed);
        }
        end_block();
        if (k + RING < n_blocks) prep_block(b, (k + RING) * BLOCK, block_size(k + RING));
        t_write_busy += secs(a, Clock::now());
        {
          std::lock_guard<std::mutex> guard(ring_mutex);
          open_upto = std::min(n_blocks, k + RING + 1);
          open_hint.store(open_upto, std::memory_order_release);
        }
        ring_cv.notify_all();
      }
    }
    catch (...)
    {
      write_failed = std::current_exception();
      {
        std::lock_guard<std::mutex> guard(ring_mutex);
        write_abort = true;
        abort_hint.store(true);
      }
      ring_cv.notify_all();
      if (mzs) mzs->abort();
    }
  });

  // Live gzip input (1.24.x): chunks of LIVE_CHUNK, so the spectra the
  // threads hold at a time lie close together behind the pass (the text it
  // has just decompressed, which a read then copies).
  const int chunk = gz_live ? LIVE_CHUNK : CHUNK;
  const auto t_par_a = Clock::now();
#pragma omp parallel num_threads(read_threads)
  {
    const size_t tid = static_cast<size_t>(omp_get_thread_num());
    IMSExperimentRandomAccess* reader = readers[tid].get();
    FASTag::IndexedMzMLReader* freader = freaders[tid].get();
    FASTag::MgfReader* mreader = mreaders[tid].get();
    IMSExperimentRandomAccess* vreader = vreaders[tid].get();
    PeakPickerHiRes* picker = pickers[tid].get();
    auto work = [&](SignedSize i, Block& blk, size_t idx)
    {
      if (!sample_mask.empty() && !sample_mask[static_cast<size_t>(i)])
      {
        tick();
        return;
      }
      const Clock::time_point ta = timing ? Clock::now() : Clock::time_point();
      MSSpectrum loaded;
      bool loaded_here = false;
      if (mzs) { loaded = mzs->take(static_cast<size_t>(i), *picker); loaded_here = true; }
      if (!loaded_here && mreader) { loaded = mreader->getSpectrum(static_cast<Size>(i)); loaded_here = true; }
      // Thermo: the peaks of other levels are not decoded here (the loop
      // tags MS2; -check_header_charge reads MS1 through ms1_read).
      if (!loaded_here && vreader)
      {
        const Size si = static_cast<Size>(i);
        loaded = vreader->getSpectrumMSLevel(si) == 2 ? vreader->getSpectrum(si) : vreader->getSpectrumMetadata(si);
        loaded_here = true;
      }
      // The step-0 fields the loop reads, no more (1.12.2; IndexedMzMLReader::TAGGING_FIELDS).
      if (!loaded_here && freader)
      {
        if (gz_live) freader->paceAt(static_cast<Size>(i));
        loaded = freader->getSpectrum(static_cast<Size>(i), FASTag::IndexedMzMLReader::TAGGING_FIELDS | qc_fields);
        loaded_here = true;
        // Read: the pass need keep only what this thread reads next (the next spectrum of its chunk).
        if (gz_live) freader->paceAt((i + 1) % chunk == 0 ? NO_PACE : static_cast<Size>(i + 1));
      }
      if (!loaded_here && reader) { loaded = reader->getSpectrum(static_cast<Size>(i)); loaded_here = true; }
      // A selected-ion m/z of 0 next to an isolation target, as OpenMS reads
      // it (OnDiscMSExperiment, in-memory mzML, mzPeak): the target instead,
      // as the indexed reader reads the same precursor. MGF has no target.
      if (!freader && !mreader && FASTag::needsSelectedIonTarget(loaded_here ? loaded : exp[static_cast<Size>(i)]))
      {
        if (!loaded_here) { loaded = exp[static_cast<Size>(i)]; loaded_here = true; }
        // mzQC (MS:4000225 counts stated selected-ion m/z only): mark the precursors the target stands in for.
        if (qc_mzqc)
          for (Precursor& pc : loaded.getPrecursors())
            if (!(std::isfinite(pc.getMZ()) && pc.getMZ() > 0)) pc.setMetaValue(FASTag::SELECTED_ION_ABSENT, 1);
        FASTag::useSelectedIonTarget(loaded);
        ++per_thread[tid].mz0_target;
      }
      const MSSpectrum& spec = loaded_here ? loaded : exp[static_cast<Size>(i)];
      if (mzpeak_out && spec.getMSLevel() == 2 && spec.containsIMData()) throw IonMobilityRefused{};
      // Live gzip input: an ion-trap MS2 waits for the ion-trap probe beside the loop (not holding the pass back).
      if (itms_beside && spec.getMSLevel() == 2 && is_itms(spec))
      {
        if (!itms_ready.load(std::memory_order_acquire) && freader) freader->paceAt(NO_PACE);
        itms_wait();
      }
      const Clock::time_point tb = timing ? Clock::now() : ta;
      SpecResult result = tag_one(spec, tid, static_cast<size_t>(i));
      if (silac3_on)  // FASTAG_LABEL_FORMAT=5: the MS2 precursors and the MS1 spectra
      {
        PerThread& q3 = per_thread[tid];
        if (spec.getMSLevel() == 1) q3.s3_ms1.emplace_back(spec.getRT(), static_cast<size_t>(i));
        else if (spec.getMSLevel() == 2 && !spec.getPrecursors().empty())
        {
          const Precursor& pc = spec.getPrecursors().front();
          // a precursor without a charge is looked up too (its charge is inferred from MS1)
          if (pc.getCharge() >= 0 && std::isfinite(pc.getMZ()) && pc.getMZ() > 0)
          {
            FASTag::SilacPairs::Query sq;
            sq.mz = pc.getMZ();
            sq.z = pc.getCharge();
            sq.rt = spec.getRT();
            if (spec.getDriftTime() != IMTypes::DRIFTTIME_NOT_SET && spec.getDriftTimeUnit() == DriftTimeUnit::VSSC &&
                spec.getDriftTime() > 0)
              sq.im = spec.getDriftTime();
            else if (pc.getDriftTime() > 0 && pc.getDriftTimeUnit() == DriftTimeUnit::VSSC)
              sq.im = pc.getDriftTime();
            sq.ends = result.s3_ends;
            sq.heavy = result.s3_heavy;
            // v6 (a): an ion-trap MS2 does not vote in the y1 check (its peaks are too coarse for a 20 ppm y1)
            sq.lowres = is_itms(spec);
            {
              // y1 ions of the MS2 as read (centroided input; profile MS2 are tagged after picking, which this does not repeat)
              std::vector<double> ym(spec.size());
              std::vector<float> yi(spec.size());
              for (size_t k = 0; k < spec.size(); ++k) { ym[k] = spec[k].getMZ(); yi[k] = spec[k].getIntensity(); }
              if (!std::is_sorted(ym.begin(), ym.end()))
              {
                std::vector<size_t> o(ym.size());
                for (size_t k = 0; k < o.size(); ++k) o[k] = k;
                std::sort(o.begin(), o.end(), [&](size_t a, size_t b) { return ym[a] < ym[b]; });
                std::vector<double> m2(o.size());
                std::vector<float> i2(o.size());
                for (size_t k = 0; k < o.size(); ++k) { m2[k] = ym[o[k]]; i2[k] = yi[o[k]]; }
                ym.swap(m2);
                yi.swap(i2);
              }
              // Profile MS2: points are not peaks, so no y1 evidence (the y1 check then says few).
              if (spec.getType(false) != SpectrumSettings::SpectrumType::PROFILE)
                sq.y1 = FASTag::SilacPairs::y1Flags(ym.data(), yi.data(), ym.size());
            }
            q3.s3q.push_back(sq);
          }
          else ++q3.s3_no_charge;
        }
      }
      if (qc)  // -qc_out (1.16): metadata of every spectrum read, the MS2 as read
      {
        qc->scan(tid, static_cast<size_t>(i), spec);
        if (spec.getMSLevel() == 2)
        {
          qc->ms2(tid, static_cast<size_t>(i), spec, result.qc_best_e, result.qc_best_tag);
          if (monitor) monitor->observe(i, spec, result.qc_best_e <= FASTag::RunQC::TAG_EVALUE);
        }
        else if (mzs)
        {
          if (qc_only)
          {
            qc->peaks(i, spec);
            if (spec.getMSLevel() == 1) monitor->observe(i, spec);
          }
          else if (monitor && spec.getMSLevel() == 1) monitor->observeMzPeakMs1(i, spec);
        }
        else
        {
          if (monitor && ms1_ref == 0 && spec.getMSLevel() == 1) monitor->observe(i, spec);
          // qc_version 4: the MS1 (and MSn) peaks for the ion current. The
          // fast mzML reader and the Thermo reader give them without peaks
          // here, so they are read again with them; the tagging pass itself is
          // unchanged.
          try
          {
            if (monitor && ms1_ref > 0 && spec.getMSLevel() == 1)
            {
              auto record = [&](const MSSpectrum& full) {
                qc->peaks(i, full);
                monitor->observe(i, full);
              };
              if (spec.empty() && freader) record(freader->getSpectrumAnyLevel(i));
              else if (spec.empty() && vreader) record(vreader->getSpectrum(i));
              else record(spec);
            }
            else if (spec.empty() && freader)
            {
              // 1.18: the intensities alone (the m/z array is not decoded), bit for bit as before.
              std::vector<float>& buf = per_thread[tid].qc_intensities;
              freader->getIntensities(static_cast<Size>(i), buf);
              qc->peaks(static_cast<size_t>(i), buf);
            }
            else if (spec.empty() && vreader) qc->peaks(static_cast<size_t>(i), vreader->getSpectrum(static_cast<Size>(i)));
            else qc->peaks(static_cast<size_t>(i), spec);
          }
          catch (const Exception::BaseException&)
          {
            // Not read: the every-spectrum ion current is then n/a (spectra_unreadable), not silently partial.
          }
        }
      }
      record(blk, idx, std::move(result), spec);
      tick();
      if (timing)
      {
        PerThread& q = per_thread[tid];
        const double r = secs(ta, tb);
        q.s_read += r;
        q.s_tag += secs(tb, Clock::now());
        if (r > 1e-3) { ++q.n_slow; q.s_slow += r; }
      }
    };
    // Dynamic chunks, one schedule for both formats.
    //
    // A static split is the wrong shape: it hands every thread the same
    // COUNT of spectra, which cost different amounts, so the fast threads
    // sit in the join barrier. Dynamic chunks let a thread that finishes
    // early take more.
    //
    // MONOTONIC, which the ring above depends on, and so not guided: guided
    // over the whole run would hand its first, largest chunks out across
    // every block at once. 256 was best or tied at every thread count in a
    // sweep of 64/128/256/512.
    //
    // Except for the last threads x 256 spectra, which go out 16 at a
    // time: the job guided's shrinking chunks did. Where spectra are heavy
    // (timsTOF, ~3 ms each) one last chunk of 256 is a tail of its own. The
    // second loop keeps the hand-out monotonic: a thread only reaches it
    // once every chunk of the first has been handed out.
    const SignedSize tail_from =
        std::max<SignedSize>(0, n_spec - static_cast<SignedSize>(read_threads) * chunk);
    const size_t rows_margin = static_cast<size_t>(read_threads) * static_cast<size_t>(chunk);
    auto one = [&](SignedSize i)
    {
      const size_t k = static_cast<size_t>(i) / BLOCK;
      if (rows_bound && rows_waiting.load(std::memory_order_relaxed) > ROWS_WAITING &&
          static_cast<size_t>(i) > written_next.load(std::memory_order_relaxed) + rows_margin)
      {
        if (freader) freader->paceAt(NO_PACE);
        const Clock::time_point tw = timing ? Clock::now() : Clock::time_point();
        while (rows_waiting.load(std::memory_order_relaxed) > ROWS_WAITING &&
               static_cast<size_t>(i) > written_next.load(std::memory_order_relaxed) + rows_margin &&
               !abort_hint.load(std::memory_order_relaxed))
          std::this_thread::sleep_for(WRITER_NAP);
        if (timing) per_thread[tid].s_ring += secs(tw, Clock::now());
      }
      if (k >= open_hint.load(std::memory_order_acquire))
      {
        if (freader) freader->paceAt(NO_PACE);
        const Clock::time_point tw = timing ? Clock::now() : Clock::time_point();
        std::unique_lock<std::mutex> lock(ring_mutex);
        ring_cv.wait(lock, [&] { return k < open_upto || write_abort; });
        if (timing) per_thread[tid].s_ring += secs(tw, Clock::now());
      }
      if (!abort_hint.load(std::memory_order_relaxed))
      {
        // An exception must not leave the parallel region: that is
        // std::terminate, an abort instead of an error message. Keep the
        // first, let every thread skip the rest, rethrow after the join.
        try
        {
          work(i, blocks[k % RING], static_cast<size_t>(i) - k * BLOCK);
        }
        catch (...)
        {
          {
            std::lock_guard<std::mutex> guard(ring_mutex);
            if (!work_failed) work_failed = std::current_exception();
            abort_hint.store(true);
          }
          // A thread waiting for a spectrum the reader will not reach.
          if (mzs) mzs->abort();
        }
      }
      recorded[static_cast<size_t>(i)].store(1, std::memory_order_release);
    };
#pragma omp for schedule(FASTAG_MONOTONIC dynamic, chunk) nowait
    for (SignedSize i = 0; i < tail_from; ++i) one(i);
#pragma omp for schedule(FASTAG_MONOTONIC dynamic, TAIL_CHUNK) nowait
    for (SignedSize i = tail_from; i < n_spec; ++i) one(i);
    if (freader) freader->paceAt(NO_PACE);  // done: holds the pass back no more
    if (timing) t_done[tid] = Clock::now();
  }
  const auto t_write_a = Clock::now();
  t_parallel = secs(t_par_a, t_write_a);
  if (timing)
    for (int t = 0; t < read_threads; ++t)
      per_thread[static_cast<size_t>(t)].s_idle += secs(t_done[static_cast<size_t>(t)], t_write_a);
  // write= is only what the loop waits for; write_busy= is the writer's own.
  writer.join();
  t_write = secs(t_write_a, Clock::now());
  tsv_behind.stop();
  // The writer's failure is the cause when both are set: it aborts the
  // mzPeak stream, and a worker blocked in take() then fails with
  // "mzPeak read stopped", which would otherwise be reported instead.
  // Partial reports are no result, whatever stopped the loop: drop the
  // ones opened before it (the others are written after it). An MGF block's
  // content is only parsed here, so a bad block outside the tolerance probe
  // fails after these files exist, and the rows before it look complete.
  // Their temporary files go; a file an earlier run left at the path stays
  // (1.16.6; before, it was removed with the partial one). A device such as
  // /dev/null is only closed.
  const auto drop_partial = [&]
  {
    const auto drop = [](std::ofstream& os, const std::string& path)
    {
      os.close();
      FASTag::Outputs::drop(path);
    };
    if (!qc_only) drop(tsv, out);
    if (recon_on) drop(rtsv, recon_out);
    if (glyco_on) drop(gtsv, glyco_out);
    if (census_on)
    {
      ctsv.close();
      census_part.discard();
    }
  };
  // Live gzip input: the ion-trap probe beside the loop ends, then the
  // pass. Its failure is the run's, reported as the pass before the run
  // reports it (a spectrum read past the damage failed for it). A run that
  // did not read what the reader of the complete file reads is read again
  // without the overlap (main(); nothing of this run is kept), also when a
  // spectrum failed: its bytes may not be the ones that run reads.
  if (gz_live)
  {
    if (itms_thread.joinable()) itms_thread.join();
    std::string pass_error;
    try
    {
      gz_index->wait();
    }
    catch (const Exception::BaseException& e)
    {
      pass_error = e.what();
    }
    if (!pass_error.empty())
    {
      drop_partial();
      return gz_failure(pass_error);
    }
    if (!fastmz->liveAgrees())
    {
      drop_partial();
      OPENMS_LOG_WARN << "'" << in << "': the spectra found while it was decompressed are not the ones its "
                         "spectrumList count and index give; it is read again, after decompressing it once more "
                         "(nothing of this run is kept)." << std::endl;
      g_gz_live_rerun.store(true);
      return EXECUTION_OK;
    }
  }
  if (work_failed)
  {
    drop_partial();
    try
    {
      std::rethrow_exception(work_failed);
    }
    catch (const IonMobilityRefused&)
    {
      return refuse_im();
    }
    catch (...)
    {
      if (write_failed) std::rethrow_exception(write_failed);
      throw;
    }
  }
  if (write_failed)
  {
    drop_partial();
    std::rethrow_exception(write_failed);
  }
  // Live: what the run says before the loop without the overlap, now that the pass has checked it.
  if (gz_live)
  {
    if (itms_error)
    {
      drop_partial();
      std::rethrow_exception(itms_error);
    }
    drop_probe_readers();
    if (itms_beside) std::cerr << itms_log_ << std::endl;
    say_gz(gz_streamed("FASTag's mzML reader while it was decompressed"));
    if (fastmz->indexRebuilt())
      OPENMS_LOG_WARN << "'" << in << "' has no index, or one that no longer matches the file "
                         "(edited after it was written?); found its "
                      << fastmz->getNrSpectra() << " spectra by scanning it instead, as it was decompressed. "
                         "Re-index it, e.g. with FileConverter, to skip the scan." << std::endl;
    if (tol_probe_on) tolerance_probe(read_spectrum);
  }

  // ---- SILAC MS1 pairs (FASTAG_LABEL_FORMAT=5; formats 3 and 4 until 1.20): the MS1 pass (SilacPairs) ----
  // After the tagging loop, with its readers: the MS1 spectra in retention
  // time order past the MS2 precursors. Bruker runs stream their MS1 frames
  // in a read of their own (the loop loaded MS2 only). Only -label_out reads it.
  namespace SP = FASTag::SilacPairs;
  std::vector<SP::Evaluated> s3_ev;
  SP::Call s3_head;  // queries, no_charge, ms1, ms1_im, ms1_source
  bool s3_ms1_read = false;
  if (silac3_on)
  {
    const auto t_s3 = Clock::now();
    std::vector<SP::Query> qs;
    std::vector<std::pair<double, size_t>> ms1_idx;
    for (PerThread& pt : per_thread)
    {
      qs.insert(qs.end(), pt.s3q.begin(), pt.s3q.end());
      s3_head.no_charge += pt.s3_no_charge;
      ms1_idx.insert(ms1_idx.end(), pt.s3_ms1.begin(), pt.s3_ms1.end());
      std::vector<SP::Query>().swap(pt.s3q);
      std::vector<std::pair<double, size_t>>().swap(pt.s3_ms1);
    }
    std::sort(ms1_idx.begin(), ms1_idx.end());
    const size_t n_queries = qs.size();
    SP::Finder finder(std::move(qs), s3_settings);
    size_t s3_unreadable = 0;
    s3_head.low_charge = finder.lowCharge() + finder.badRt();
    s3_head.no_charge += finder.chargeless();  // format 4: looked up at candidate charges, counted as no_charge too
    s3_head.queries = n_queries - s3_head.low_charge;
    std::vector<double> f_mz;
    std::vector<float> f_in, f_im;
    std::vector<size_t> f_ord;
    auto feed = [&](const MSSpectrum& sp)
    {
      const size_t n = sp.size();
      const float* imv = nullptr;
      const OpenMS::DataArrays::FloatDataArray* ima = nullptr;
      if (sp.containsIMData())
      {
        const auto imd = sp.getIMData();
        if (imd.second == DriftTimeUnit::VSSC && sp.getFloatDataArrays()[imd.first].size() == n)
          ima = &sp.getFloatDataArrays()[imd.first];
      }
      f_ord.resize(n);
      for (size_t k = 0; k < n; ++k) f_ord[k] = k;
      if (!sp.isSorted())
        std::stable_sort(f_ord.begin(), f_ord.end(), [&](size_t a, size_t b) { return sp[a].getMZ() < sp[b].getMZ(); });
      f_mz.resize(n);
      f_in.resize(n);
      if (ima) f_im.resize(n);
      for (size_t k = 0; k < n; ++k)
      {
        f_mz[k] = sp[f_ord[k]].getMZ();
        f_in[k] = sp[f_ord[k]].getIntensity();
        if (ima) f_im[k] = (*ima)[f_ord[k]];
      }
      if (ima) imv = f_im.data();
      finder.addMs1(sp.getRT(), f_mz.data(), f_in.data(), imv, n);
    };
    if (bruker_in)
    {
      // A second read of the run (MS1 frames only); a .d.zip is unpacked again. Its failure
      // costs the format-3 rows their evidence (no_ms1), never the run or its other outputs.
      // BrukerTimsFile::transform hands the spectra over one after the other (one thread).
      std::string tmp_dir;
      std::uintmax_t free_bytes = 0;
      const std::string space = FASTag::Bruker::checkTempSpace(in, tmp_dir, free_bytes);
      if (!space.empty())
      {
        s3_head.ms1_source = "bruker_tmp_space";
        OPENMS_LOG_WARN << "FASTAG_LABEL_FORMAT=5: the MS1 frames are not read: " << space << std::endl;
      }
      else
      {
        try
        {
          FASTag::Bruker::streamMs1(in, feed);
          s3_head.ms1_source = "bruker_ms1_frames";
          s3_ms1_read = true;
        }
        catch (const std::exception& e)
        {
          s3_head.ms1_source = "bruker_ms1_unreadable";
          OPENMS_LOG_WARN << "FASTAG_LABEL_FORMAT=5: the MS1 frames could not be read (" << e.what()
                          << "); no MS1 pair evidence." << std::endl;
        }
      }
    }
    else if (mzs || mgf)
      s3_head.ms1_source = mzs ? "mzpeak_input" : "mgf_input";  // the loop reads no MS1 from these
    else
    {
      s3_head.ms1_source = vra ? "thermo_raw" : "mzml";
      s3_ms1_read = true;
      auto rd = [&](size_t tid, size_t j) -> MSSpectrum
      {
        if (freaders[tid]) return freaders[tid]->getSpectrumAnyLevel(j);
        if (vreaders[tid]) return vreaders[tid]->getSpectrum(j);
        if (readers[tid]) return readers[tid]->getSpectrum(j);
        return exp[j];
      };
      const size_t B = static_cast<size_t>(std::max(1, read_threads)) * 4;
      std::vector<MSSpectrum> buf;
      for (size_t b0 = 0; b0 < ms1_idx.size(); b0 += B)
      {
        const size_t nb = std::min(B, ms1_idx.size() - b0);
        buf.assign(nb, MSSpectrum());
        std::vector<char> ok(nb, 1);
#pragma omp parallel for num_threads(read_threads) schedule(dynamic, 1)
        for (SignedSize k = 0; k < static_cast<SignedSize>(nb); ++k)
        {
          const size_t tid = static_cast<size_t>(omp_get_thread_num());
          try { buf[static_cast<size_t>(k)] = rd(tid, ms1_idx[b0 + static_cast<size_t>(k)].second); }
          catch (...) { ok[static_cast<size_t>(k)] = 0; }  // unreadable (or any failure inside the parallel region)
        }
        for (size_t k = 0; k < nb; ++k)
        {
          if (!ok[k]) { ++s3_unreadable; continue; }  // left out, not a scan of zeros
          buf[k].setRT(ms1_idx[b0 + k].first);
          feed(buf[k]);
        }
      }
    }
    finder.finish();
    // Without an MS1 read (MGF, mzPeak, a failed Bruker read) nothing of the finder is used: noMs1 in phase 9.
    s3_head.ms1 = s3_ms1_read ? finder.ms1() : 0;
    s3_head.ms1_im = s3_ms1_read ? finder.ms1Im() : 0;
    if (s3_ms1_read) s3_ev = finder.evaluated();
    OPENMS_LOG_INFO << "SILAC MS1 pairs (FASTAG_LABEL_FORMAT=5): " << s3_head.ms1 << " MS1 spectra ("
                    << s3_head.ms1_source << "), " << s3_head.queries << " precursors, "
                    << secs(t_s3, Clock::now()) << " s" << std::endl;
    if (s3_unreadable)
      OPENMS_LOG_WARN << "SILAC MS1 pairs: " << s3_unreadable << " MS1 spectra could not be read and were left out." << std::endl;
    if (const char* dp = std::getenv("FASTAG_SILAC3_DUMP"))
      if (!SP::dump(dp, s3_ev, s3_settings)) OPENMS_LOG_WARN << "FASTAG_SILAC3_DUMP: cannot write " << dp << std::endl;
    if (const char* dp = std::getenv("FASTAG_SILAC4_FEATURES"))  // development only: one row per feature
      if (!SP::dumpFeatures(dp, s3_ev, s3_settings)) OPENMS_LOG_WARN << "FASTAG_SILAC4_FEATURES: cannot write " << dp << std::endl;
  }

  if (mgf)
  {
    // Counted by the workers' copies, which parse every tagged block once
    // (the serial reads of the probe and -out_spectra are not counted).
    size_t no_pepmass = 0, sanitised = 0, scans_sanitised = 0, rt_not_finite = 0, no_charge_key = 0;
    for (const auto& r : mreaders)
    {
      if (!r) continue;
      no_pepmass += r->counts().no_pepmass;
      sanitised += r->counts().titles_sanitised;
      scans_sanitised += r->counts().scans_sanitised;
      rt_not_finite += r->counts().rt_not_finite;
      no_charge_key += r->counts().no_charge_key;
    }
    if (no_pepmass > 0)
      OPENMS_LOG_WARN << no_pepmass << " MGF blocks have no usable PEPMASS (missing, zero or not "
                         "finite); they count as MS2 and yield no tags." << std::endl;
    if (sanitised > 0)
      OPENMS_LOG_WARN << sanitised << " MGF TITLEs carry control bytes or invalid UTF-8, replaced "
                         "by '?'." << std::endl;
    if (scans_sanitised > 0)
      OPENMS_LOG_WARN << scans_sanitised << " MGF SCANS values carry control bytes or invalid "
                         "UTF-8, replaced by '?'." << std::endl;
    if (rt_not_finite > 0)
      OPENMS_LOG_WARN << rt_not_finite << " MGF blocks have an RTINSECONDS that is not finite "
                         "(nan or inf); their retention time is left unset." << std::endl;
    // Only when it matters: OpenMS's own MGF writer puts CHARGE= in the
    // header of files whose every block has its own.
    if (mgf->headerCharge() && no_charge_key > 0)
      OPENMS_LOG_WARN << "'" << in << "' has a file-level CHARGE= before its first block. It is "
                         "not applied (as in OpenMS): " << no_charge_key << " block(s) without "
                         "their own CHARGE were tagged as 2+." << std::endl;
  }
  if (mzs)
  {
    // The reader's own error, if any (a short or corrupt archive), and then
    // the tolerance probe over the copies it kept. Read by index, a copy of
    // a spectrum the loop did not take is read here, and its error fails
    // the run as the stream's would have.
    try
    {
      mzs->finish();
      if (tol_probe_on) tolerance_probe([&](Size i) { return mzs->copy(i); });
    }
    catch (...)
    {
      drop_partial();
      throw;
    }
  }
  if (timing)
  {
    const double total = secs(t_loop_start, Clock::now());
    std::cerr << "FASTAG_TIMING open=" << g_t_open << " probe=" << g_t_probe
              << " tables=" << g_t_tables
              << " pre_loop=" << secs(g_t_program, t_loop_start)
              << " readers=" << t_readers << " prep=" << t_prep
              << " parallel=" << t_parallel << " write=" << t_write
              << " write_busy=" << t_write_busy
              << " loop_total=" << total
              << " unaccounted_in_loop="
              << (total - t_readers - t_prep - t_parallel - t_write)
              << " since_program_start=" << secs(g_t_program, Clock::now());
    std::cerr << std::endl;
    double s_read = 0, s_slow = 0, s_tag = 0, s_ring = 0, s_idle = 0;
    size_t n_slow = 0;
    for (const PerThread& q : per_thread)
    { s_read += q.s_read; s_slow += q.s_slow; s_tag += q.s_tag; s_ring += q.s_ring; s_idle += q.s_idle; n_slow += q.n_slow; }
    // Where the team's thread-seconds went: the split that locates this
    // loop's scaling limits (read waits, barriers, lock convoys) when the
    // phase timings cannot.
    std::cerr << "FASTAG_THREADS threads=" << read_threads << " read=" << s_read
              << " slow_reads=" << n_slow << " slow_read=" << s_slow << " tag=" << s_tag
              << " ring_wait=" << s_ring << " idle=" << s_idle;
    std::cerr << std::endl;
    // Live gzip input: when the index pass ended (seconds since the program start).
    if (gz_live)
    {
      const FASTag::Gzip::Index::LiveTimes lt = gz_index->liveTimes();
      std::cerr << "FASTAG_GZ_LIVE pass_end=" << secs(g_t_program, gz_index->endedAt()) << " held=" << lt.held
                << " holds=" << lt.holds << " sink=" << lt.sink << std::endl;
    }
    // Where the mzPeak stream stood when it reached its read-ahead budget, when
    // the loop took its first spectrum and when it ended (seconds since the
    // program start; -1: did not happen).
    if (const auto* stream = dynamic_cast<const FASTag::MzPeakStream*>(mzs.get()))
    {
      const FASTag::MzPeakStream::Progress p = stream->progress();
      const auto at = [](const std::optional<Clock::time_point>& t) {
        return t ? std::chrono::duration<double>(*t - g_t_program).count() : -1.0;
      };
      std::cerr << "FASTAG_MZPEAK_STREAM budget_at=" << at(p.budget) << " budget_held=" << p.budget_held
                << " first_take_at=" << at(p.first_take) << " first_take_produced=" << p.first_take_produced
                << " first_take_held=" << p.first_take_held << " read_done_at=" << at(p.done) << std::endl;
    }
  }
  t_step = std::chrono::steady_clock::now();
  // Once, at the end. Profile MS2 is a property of the archive the user
  // cannot see and would otherwise only notice as an unexplained tag count.
  const auto log_picked = [](const char* reader, size_t picked, size_t failed)
  {
    OPENMS_LOG_INFO << reader << ": centroided " << picked << " profile spectra on read"
                    << (failed > 0 ? " (" + std::to_string(failed) + " kept as profile: picking yielded nothing)"
                                   : std::string())
                    << std::endl;
  };
  if (mzs && mzs->picked() > 0) log_picked("mzPeak", mzs->picked(), mzs->pickFailed());

  size_t n_no_charge = 0, n_multi_charge = 0;
  // Selected-ion m/z 0 (or below, or not finite): counted by the indexed
  // reader's per-thread copies, or by the loop for spectra OpenMS read.
  size_t n_mz0 = 0, n_mz0_target = 0;
  for (const auto& r : freaders)
    if (r)
    {
      n_mz0 += r->invalidSelectedMz();
      n_mz0_target += r->invalidSelectedMzFromTarget();
    }
  FASTag::ClusterAcc::ClusterThread run_acc;  // the per-cluster accumulators, summed in thread order
  FASTag::Hyp::HeaderCheckCounts hdr_counts;  // 1.13 -check_header_charge
  for (const PerThread& pt : per_thread)
  {
    run_acc.merge(pt.acc);
    hdr_counts.merge(pt.hdr);
    n_no_charge += pt.no_charge;
    n_multi_charge += pt.multi_charge;
    n_mz0 += pt.mz0_target;
    n_mz0_target += pt.mz0_target;
    n_ms2 += pt.ms2;
    n_untaggable_msn += pt.untaggable_msn;
    n_tags += pt.tags;
    n_reported += pt.reported;
    n_subsumed += pt.subsumed;
    for (const auto& kv : pt.len)
    {
      by_len[kv.first].first += kv.second.first;
      by_len[kv.first].second += kv.second.second;
    }
  }
  // ---- 1.12 E: run-level facts from the loop ----
  {
    // #9: picking counts (RunMeta Versioned rows); only mzPeak picks.
    run_meta.pick_profile = getStringOption_("pick_profile");
    run_meta.pick_picked = mzs ? mzs->picked() : 0;
    run_meta.pick_failed = mzs ? mzs->pickFailed() : 0;
    // #15 phase A: activation counts (RunMeta Versioned rows only).
    using FASTag::IonSeries::Activation;
    const auto& act = run_acc.e.activation;
    run_meta.activation_collisional = act.of(Activation::COLLISIONAL);
    run_meta.activation_electron = act.of(Activation::ELECTRON);
    run_meta.activation_hybrid = act.of(Activation::HYBRID);
    run_meta.activation_unknown = act.of(Activation::UNKNOWN);
    // #6: where the selected hypotheses' charges came from (RunMeta
    // Versioned rows; zero at the defaults, where no hypothesis step runs).
    using FASTag::Hyp::ChargeSource;
    const FASTag::Hyp::SourceCounts& hc = run_acc.e.hyp;
    const auto sel_of = [&](ChargeSource s) { return hc.selected[static_cast<size_t>(s)]; };
    run_meta.unknown_charge = getStringOption_("unknown_charge");
    run_meta.isotope_error.clear();
    for (const int k : hyp_param.isotope_errors)
      run_meta.isotope_error += (run_meta.isotope_error.empty() ? "" : ",") + std::to_string(k);
    run_meta.charge_header = sel_of(ChargeSource::HEADER);
    run_meta.charge_possible = sel_of(ChargeSource::POSSIBLE);
    run_meta.charge_inferred = sel_of(ChargeSource::INFERRED);
    run_meta.charge_ambiguous = sel_of(ChargeSource::AMBIGUOUS);
    run_meta.charge_assumed = sel_of(ChargeSource::ASSUMED);
    run_meta.charge_enumerated = sel_of(ChargeSource::ENUMERATED);
    // 1.13 -check_header_charge (rows only when it is on).
    run_meta.check_header_charge = getStringOption_("check_header_charge");
    run_meta.header_checked = hdr_counts.checked;
    run_meta.header_agree = hdr_counts.verdict[static_cast<size_t>(FASTag::Hyp::HeaderVerdict::AGREE)];
    run_meta.header_disagree = hdr_counts.verdict[static_cast<size_t>(FASTag::Hyp::HeaderVerdict::DISAGREE)];
    run_meta.header_ambiguous = hdr_counts.verdict[static_cast<size_t>(FASTag::Hyp::HeaderVerdict::AMBIGUOUS)];
    run_meta.header_nocall = hdr_counts.verdict[static_cast<size_t>(FASTag::Hyp::HeaderVerdict::NO_CALL)];
    run_meta.header_both = hdr_counts.both;
    run_meta.iso_shifted = hc.iso_shifted;
    run_meta.multi_hypothesis = hc.multi;
    // #15 phase B: the series per tagged MS2.
    run_meta.ion_series = FASTag::IonSeries::modeName(ion_mode);
    run_meta.ion_series_ms2_by = run_acc.e.series.ms2_by;
    run_meta.ion_series_ms2_cz = run_acc.e.series.ms2_cz;
    // 1.13 item 10: the hybrid rows only under auto + -ion_series_hybrid both.
    run_meta.ion_series_ms2_hybrid = run_acc.e.series.ms2_hybrid;
    run_meta.ion_series_hybrid_row = hybrid_both;
  }
  // ---- 1.12 D: the alkylation call (#3g), once, right after the merge ----
  // Before the hand-off exports, so a reader of the call there sees the
  // same Call that -alkylation_out writes after phase 9.
  FASTag::Alkylation::Call alk_call;
  if (alk_place)
  {
    alk_call = FASTag::Alkylation::callAlkylation(run_acc.d.alk, alk_settings);
    // 1.13 (#24): on a shipped proteome, say when the tags were too short to place.
    if (alk_shipped.entries > 0) FASTag::Alkylation::markTagsTooShort(alk_call, max_len, recon_min_len);
  }
  if (!qc_only) tsv.close();  // flushes; a failed write anywhere leaves the stream failed
  if (tsv.fail())
  {
    OPENMS_LOG_ERROR << "Failed writing " << out << " (disk full?)." << std::endl;
    return CANNOT_WRITE_OUTPUT_FILE;
  }

  // ---- phase 7: q_db, entrapment-calibrated false-match q-values --------
  //
  // Post-pass over the finished TSV: build the weighted target/decoy curve
  // from the in-memory E-values (never reparsing the serialized %g values),
  // then stream-rewrite <out> appending the q_db column. Atomic via rename.
  if (entrap_on)
  {
    std::vector<double> target_e;
    std::vector<std::pair<double, int>> entrap_e;
    for (const PerThread& pt : per_thread)
    {
      target_e.insert(target_e.end(), pt.target_e.begin(), pt.target_e.end());
      entrap_e.insert(entrap_e.end(), pt.entrap_e.begin(), pt.entrap_e.end());
    }

    // Per-length effective ratio r_len = exclusive entrapment keys over
    // target keys, orientation-closed. The key spaces are per-length, so a
    // single pooled scalar would miscalibrate a curve mixing lengths.
    std::map<int, double> r_len;
    double worst_r = std::numeric_limits<double>::max();
    for (int len = filt.minLen(); len <= FASTag::MAX_FILTER_LEN; ++len)
    {
      const size_t tk = filt.keyCount(len);
      const size_t ek = entrap.keyCount(len);
      if (tk > 0 && ek == 0)
        OPENMS_LOG_WARN << "Entrapment len " << len << ": target keys exist but "
                           "the entrapment database has none -- events at this "
                           "length carry no calibration evidence." << std::endl;
      if (tk == 0 || ek == 0) continue;
      const size_t shared = entrap.sharedKeyCount(filt, len);
      const double r = static_cast<double>(ek - shared) / static_cast<double>(tk);
      r_len[len] = r;
      if (r > 0) worst_r = std::min(worst_r, r);
      OPENMS_LOG_INFO << "Entrapment len " << len << ": " << ek << " keys, "
                      << shared << " shared with target (closed), r=" << r << std::endl;
    }

    std::vector<std::pair<double, double>> wdecoys;
    size_t dropped = 0;
    for (const auto& de : entrap_e)
    {
      const auto it = r_len.find(de.second);
      if (it == r_len.end() || it->second <= 0) { ++dropped; continue; }
      wdecoys.emplace_back(de.first, 1.0 / it->second);
    }
    if (dropped)
      OPENMS_LOG_WARN << dropped << " entrapment events at lengths with no "
                         "exclusive entrapment key space were dropped from "
                         "the curve." << std::endl;
    bool any_exclusive = false;
    for (const auto& kv : r_len) any_exclusive = any_exclusive || kv.second > 0;
    // Also with ZERO events: with target-first attribution an entrapment
    // database inside the target's key space (identical to -fasta, a subset,
    // or its reverse) can produce no event at all, and the test below then
    // never fired -- every q_db came out 0 with no evidence.
    if (!any_exclusive || (!entrap_e.empty() && wdecoys.empty()))
    {
      // Every event dropped: the entrapment database's (orientation-closed)
      // key space sits entirely inside the target's. An all-zero q_db here
      // would read as "perfect" while carrying zero evidence -- exactly the
      // failure mode TagFDR's contract tells the caller to prevent.
      OPENMS_LOG_ERROR << "The entrapment database shares its entire key "
                          "space with the target at every matched length; "
                          "q_db cannot be calibrated. Choose a more distant "
                          "entrapment proteome." << std::endl;
      // 1.16.6: a failed run keeps none of its outputs (the earlier files
      // stay as they were); before, the tag table was kept without q_db.
      return UNEXPECTED_RESULT;
    }
    if (entrap_e.size() < 200)
      OPENMS_LOG_WARN << "Only " << entrap_e.size() << " entrapment events -- "
                         "the q_db curve is step-noisy below ~200; consider a "
                         "larger entrapment database." << std::endl;
    if (!target_e.empty() && worst_r != std::numeric_limits<double>::max())
      OPENMS_LOG_INFO << "q_db resolution floor ~" << (1.0 / worst_r) / target_e.size()
                      << " (one event at the TIGHTEST length over "
                      << target_e.size() << " target matches; other lengths "
                         "resolve coarser). q_db 0 below it means 'under the "
                         "resolution', not 'zero risk'." << std::endl;

    const size_t n_curve_events = wdecoys.size();
    const FASTag::TagFDR fdr(std::move(target_e), std::move(wdecoys));

    // From -out's temporary file to a second one that replaces it (or, for
    // -out written directly, <out>.qtmp renamed onto it).
    const std::string cur = FASTag::Outputs::current(out);
    std::string tmp = FASTag::Outputs::next(out);
    const bool staged_tmp = !tmp.empty();
    if (!staged_tmp)
    {
      // Not staged: -out is a device or FIFO, which cannot be read back (and
      // a rename would replace the device node); or no second temporary
      // file can be made.
      OPENMS_LOG_ERROR << "Failed appending q_db to " << out
                       << (cur == out ? ": -out is not a regular file, so the q_db column cannot be added."
                                      : ": no second temporary file can be created beside it.")
                       << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    std::ifstream in_tsv(cur.c_str());
    std::ofstream out_tsv(tmp.c_str());
    std::string line;
    size_t ri = 0;
    bool first = true, ok = static_cast<bool>(in_tsv) && static_cast<bool>(out_tsv);
    while (ok && std::getline(in_tsv, line))
    {
      if (first) { out_tsv << line << "\tq_db\n"; first = false; continue; }
      if (ri >= row_meta.size()) { ok = false; break; }
      out_tsv << line << '\t';
      if (!row_meta[ri].second)  // entrapment rows get an empty q_db
      {
        char qn[32];
        std::snprintf(qn, sizeof qn, "%.3g", fdr.qOf(row_meta[ri].first));
        out_tsv << qn;
      }
      out_tsv << '\n';
      ++ri;
    }
    ok = ok && ri == row_meta.size() && !in_tsv.bad();
    out_tsv.flush();
    ok = ok && static_cast<bool>(out_tsv);
    in_tsv.close();
    out_tsv.close();
    std::error_code rc_ec;
    if (ok && staged_tmp) ok = FASTag::Outputs::adopt(out, tmp);
    else if (ok)
    {
      // std::filesystem::rename replaces an existing destination on every
      // platform; C rename() refuses to on Windows.
      std::filesystem::rename(tmp.c_str(), cur.c_str(), rc_ec);
    }
    if (!ok || rc_ec)
    {
      OPENMS_LOG_ERROR << "Failed appending q_db to " << out
                       << " (row/meta mismatch or write failure); the TSV is "
                          "left WITHOUT the column." << std::endl;
      if (!staged_tmp) std::remove(tmp.c_str());
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    OPENMS_LOG_INFO << "q_db: " << row_meta.size() << " rows calibrated against "
                    << n_curve_events << " entrapment events ("
                    << entrap_e.size() << " observed) -> " << out << std::endl;
    OPENMS_LOG_INFO << "q_db calibration envelope (measured 2026-09): conservative "
                       "at q_db <= 0.02; UNDERESTIMATES the false-match rate ~1.6x "
                       "at 0.05-0.1. Use tight thresholds, and read q_db as DB-match "
                       "spuriousness, never as read correctness." << std::endl;
  }

  // ---- phase 8: glyco summary and reconciliation outputs ----------------

  if (glyco_on)
  {
    gtsv.close();
    if (gtsv.fail())
    {
      OPENMS_LOG_ERROR << "Failed writing " << glyco_out << " (disk full?)." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    OPENMS_LOG_INFO << "Glyco: " << n_glyco << " of " << n_glyco_scanned
                    << " processed MS2 spectra carry oxonium evidence -> "
                    << glyco_out << std::endl;
  }

  t_step = step_("post_merge", t_step);
  // -census (#11): the table is complete; the summary starts with the run
  // rows (format Versioned: a new 1.12 report) and adds section `census`.
  FASTag::CensusIds::JoinTally ids_tally;
  FASTag::CensusIds::Index::Counts ids_counts;
  FASTag::CensusScore::Tally score_tally;
  if (census_on)
  {
    ctsv.close();
    std::string census_head = FASTag::Census::header();
    census_head.pop_back();  // the newline
    // -census_score (1.16 item 4): ident_score from the finished table, to
    // a second temporary file that replaces it; before the join, so
    // identified and triage stay the last two columns.
    if (census_score_on && !ctsv.fail())
    {
      const std::string scored = census_part.next();
      std::string err;
      if (scored.empty()
          || !FASTag::CensusScore::scoreTableAs(census_head, census_part.writePath(), scored,
                                                FASTag::CensusScore::model(), score_tally, err)
          || !census_part.adopt(scored))
      {
        OPENMS_LOG_ERROR << "Failed scoring " << census_out << ": " << (err.empty() ? census_part.error() : err)
                         << std::endl;
        census_part.discard();
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      census_head += FASTag::CensusScore::SCORE_COLUMN;
    }
    // -census_ids: the join, from the finished table to a second
    // temporary file that replaces it before the commit.
    if (census_ids_on && !ctsv.fail())
    {
      const std::string joined = census_part.next();
      std::string err;
      if (joined.empty()
          || !FASTag::CensusIds::joinTableAs(census_head, census_part.writePath(), joined,
                                             census_ids_index, census_triage_evalue, ids_tally, err)
          || !census_part.adopt(joined))
      {
        OPENMS_LOG_ERROR << "Failed joining -census_ids to " << census_out << ": "
                         << (err.empty() ? census_part.error() : err) << std::endl;
        census_part.discard();
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      ids_counts = census_ids_index.counts();
      const std::string exact_why = census_ids_exact
          ? FASTag::CensusIds::exactRefusal(census_ids_loaded, census_ids_index, ids_counts, census_ids_run_check)
          : std::string();
      // Foreign references: only known when every spectrum was read.
      const double share = ids_counts.refs ? static_cast<double>(ids_counts.unmatched) /
                                                 static_cast<double>(ids_counts.refs)
                                           : 0.0;
      if (!exact_why.empty())
      {
        OPENMS_LOG_ERROR << exact_why << " No census was written; the other outputs are complete." << std::endl;
        census_part.discard();
        census_ids_refused = true;
      }
      else if (!subsampling && share > FASTag::CensusIds::REFUSE_UNMATCHED)
      {
        OPENMS_LOG_ERROR << "-census_ids: " << ids_counts.unmatched << " of " << ids_counts.refs
                         << " spectrum references match no spectrum of -in (more than "
                         << FASTag::CensusIds::REFUSE_UNMATCHED * 100
                         << "%): the file belongs to another run, or names spectra by an id FASTag cannot "
                            "match. No census was written; the other outputs are complete." << std::endl;
        census_part.discard();
        census_ids_refused = true;
      }
      else if (!subsampling && share > FASTag::CensusIds::WARN_UNMATCHED)
        OPENMS_LOG_WARN << "Warning: -census_ids: " << ids_counts.unmatched << " of " << ids_counts.refs
                        << " spectrum references match no spectrum of -in." << std::endl;
    }
  }
  if (census_on && !census_ids_refused)
  {
    if (ctsv.fail() || !census_part.commit())
    {
      OPENMS_LOG_ERROR << "Failed writing " << census_out << " (disk full?)"
                       << (census_part.error().empty() ? std::string() : ": " + census_part.error()) << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    const FASTag::Census::Tally& tally = run_acc.f.census;
    std::vector<FD::Row> rows = FASTag::RunReport::runRows(run_meta, FASTag::RunReport::Emit::VERSIONED);
    rows.push_back(FASTag::Census::maxTagsRow(p.max_tag_count, lengths.size()));  // census 2
    for (FD::Row& r : FASTag::Census::summaryRows(tally, static_cast<std::uint64_t>(n_total), subsampling))
      rows.push_back(std::move(r));
    if (census_mirror_on) rows.push_back(FASTag::Census::mirrorFoldedRow(tally));
    if (census_ids_on)
      for (FD::Row& r : FASTag::CensusIds::summaryRows(census_ids_loaded, ids_counts, ids_tally, census_ids,
                                                       census_ids_run_check, census_ids_fdr,
                                                       census_triage_evalue, !subsampling, census_ids_exact))
        rows.push_back(std::move(r));
    if (census_score_on)
      for (FD::Row& r : FASTag::CensusScore::summaryRows(FASTag::CensusScore::model(), score_tally))
        rows.push_back(std::move(r));
    FASTag::PartFile summary_part(census_summary_out);
    if (!summary_part.begin() || !FD::writeReport(summary_part.writePath(), rows) || !summary_part.commit())
    {
      OPENMS_LOG_ERROR << "Failed writing " << census_summary_out
                       << (summary_part.error().empty() ? std::string() : ": " + summary_part.error()) << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    // -census_sorted_out: the finished table, ordered by ident_score.
    const std::string census_sorted_out = census_score_on ? getStringOption_("census_sorted_out") : std::string();
    if (!census_sorted_out.empty())
    {
      FASTag::PartFile sorted_part(census_sorted_out);
      std::string err;
      if (!sorted_part.begin() || !FASTag::CensusScore::writeSorted(census_part.writePath(), sorted_part.writePath(), err)
          || !sorted_part.commit())
      {
        OPENMS_LOG_ERROR << "Failed writing " << census_sorted_out << ": "
                         << (err.empty() ? sorted_part.error() : err) << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
    }
    const auto count = [&](FASTag::Census::Status st) { return tally.by_status[static_cast<size_t>(st)]; };
    OPENMS_LOG_INFO << "Census: " << tally.ms2_seen << " MS2 spectra read, "
                    << count(FASTag::Census::Status::TAGGED) + count(FASTag::Census::Status::PLACED)
                    << " with a reported tag ("
                    << count(FASTag::Census::Status::PLACED) << " placed), "
                    << count(FASTag::Census::Status::NO_TAGS) << " no_tags -> " << census_out
                    << ", summary -> " << census_summary_out << std::endl;
    if (census_ids_on)
      OPENMS_LOG_INFO << "Census ids: " << ids_tally.by_ident[1] << " identified, " << ids_tally.by_ident[0]
                      << " not, " << ids_tally.by_ident[2] << " unknown; " << ids_tally.triage
                      << " triage candidates (best_evalue <= " << census_triage_evalue << ")" << std::endl;
    if (tally.n_processed() != n_ms2)
      OPENMS_LOG_WARN << "Census: " << tally.n_processed() << " processed spectra, but " << n_ms2
                      << " MS2 spectra were tagged; please report this." << std::endl;
  }

  t_step = step_("census", t_step);
  // -qc_out (1.16): merge, measure resolution on the sampled profile
  // spectra (read with their peaks, before any centroiding), write.
  if (qc)
  {
    const auto qa = std::chrono::steady_clock::now();
    qc->finish();
    t_step = step_("qc_finish", t_step);
    if (mzs)
    {
      qc->setProfileUnavailable("mzpeak_input");
      if (!qc_only) qc->setMs1PeaksUnavailable("mzpeak_input");
    }
    else if (bruker_in) qc->setMs1PeaksUnavailable("bruker_input");  // its reader loads the MS2 frames only
    else
    {
      // Thermo .raw: the tagging loop read vendor-centroided scans; the
      // resolution is measured on the same scans read again as acquired
      // (Representation::PROFILE), so the sample may include them.
      std::unique_ptr<IMSExperimentRandomAccess> vprof;
      if (vra)
      {
        try
        {
          // Opened beside the probes and the loop (above, after the input).
          vprof = vprof_open.valid() ? vprof_open.get()
                                     : FASTag::Thermo::open(in, FASTag::Thermo::Representation::PROFILE);
        }
        catch (const std::exception& e)
        {
          OPENMS_LOG_WARN << "-qc_out: '" << in << "' could not be reopened for profile scans (" << e.what()
                          << "); resolution is not measured." << std::endl;
        }
        if (!vprof) qc->setProfileUnavailable("thermo_profile_unavailable");
      }
      t_step = step_("qc_profile_open", t_step);
      const std::vector<size_t> samples =
          vra ? (vprof ? qc->profileSamples(/*include_centroid=*/true) : std::vector<size_t>{}) : qc->profileSamples();
      if (vprof)
      {
        // Read and measured in parallel, thread 0 through the reader, the
        // others each through a clone, and counted in sample order, as one
        // thread would. Only
        // the peaks are read (the measurement reads nothing else; a full
        // read of an MS2 would also decode its parent MS1 for the
        // precursor intensity).
        std::vector<FASTag::RunQC::Collector::ProfileMeasure> measured(samples.size());
        std::vector<std::exception_ptr> failed(samples.size());
        std::vector<std::unique_ptr<IMSExperimentRandomAccess>> prof_readers(static_cast<size_t>(read_threads));
#pragma omp parallel for schedule(dynamic, 1) num_threads(read_threads)
        for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(samples.size()); ++k)
        {
          const size_t uk = static_cast<size_t>(k);
          try
          {
            // Thread 0 reads through the reader itself (as with -threads 1
            // before), the others through clones of it.
            const int tid = omp_get_thread_num();
            auto& c = prof_readers[static_cast<size_t>(tid)];
            if (tid != 0 && !c) c = vprof->clone();
            IMSExperimentRandomAccess& r = tid == 0 ? *vprof : *c;
            measured[uk] = qc->measureProfile(samples[uk], r.getSpectrumPeaks(samples[uk]));
          }
          catch (...)
          {
            failed[uk] = std::current_exception();  // an exception must not leave the region
          }
        }
        for (size_t k = 0; k < samples.size(); ++k)
        {
          if (!failed[k])
          {
            qc->addProfile(samples[k], measured[k]);
            continue;
          }
          try
          {
            std::rethrow_exception(failed[k]);
          }
          catch (const Exception::BaseException& e)
          {
            OPENMS_LOG_WARN << "-qc_out: spectrum " << samples[k] << " could not be read for the resolution ("
                            << e.what() << "); it is skipped." << std::endl;
          }
        }
      }
      for (const size_t i : vprof ? std::vector<size_t>{} : samples)
      {
        try
        {
          if (fastmz) qc->profile(i, fastmz->getSpectrumAnyLevel(i));
          else if (mgf) qc->profile(i, mgf->getSpectrum(i));
          else if (streaming) qc->profile(i, ondisc->getSpectrum(i));
          else if (i < exp.size()) qc->profile(i, exp[i]);
        }
        catch (const Exception::BaseException& e)
        {
          OPENMS_LOG_WARN << "-qc_out: spectrum " << i << " could not be read for the resolution ("
                          << e.what() << "); it is skipped." << std::endl;
        }
      }
    }
    t_step = step_("qc_profile_read", t_step);
    // The label mass of the tag ends (the -label_out call) decides the kit family.
    if (count_on)
    {
      FD::TerminusCounter qc_tc(digest_settings.window);
      for (const PerThread& pt : per_thread) qc_tc.merge(pt.digest);
      qc->setLabelEvidence(FASTag::RunQC::labelEvidence(qc_tc, digest_settings));
      // qc_version 6: the K/R share of the same tag ends (the -digest_out share.kr).
      qc->setCleavageEvidence(FASTag::RunQC::cleavageEvidence(qc_tc, digest_settings));
    }
    std::vector<FD::Row> rows = FASTag::RunReport::runRows(run_meta, FASTag::RunReport::Emit::VERSIONED);
    t_step = step_("qc_label", t_step);
    for (FD::Row& r : qc->rows(subsampling)) rows.push_back(std::move(r));
    if (qc_only)
      rows.push_back({"qc", "tag_count", std::to_string(n_tags), std::to_string(n_ms2),
                      "Tags generated before output-only subsumption"});
    if (monitor)
    {
      FASTag::PartFile dips(dip_path);
      std::ofstream events;
      if (!dip_path.empty() && !dips.open(events, std::ios::out | std::ios::binary))
      {
        OPENMS_LOG_ERROR << "Cannot open " << dip_path << ": " << dips.error() << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      monitor->append(qc->facts(), qc->peakStats(), rows, dip_path.empty() ? nullptr : &events, dip_min, dip_trim);
      if (!dip_path.empty() && (events.close(), events.fail() || !dips.commit()))
      {
        OPENMS_LOG_ERROR << "Cannot write " << dip_path << ": " << dips.error() << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
    }
    t_step = step_("qc_rows", t_step);
    FASTag::PartFile qc_part(qc_out);
    if (qc_mzqc)
    {
      // -qc_out <name>.mzQC: the same rows as mzQC 1.0.0 (src/MzQC.h), staged
      // like every output (written to a temporary file, renamed on success).
      namespace MQ = FASTag::MzQC;
      MQ::Run run;
      run.path = in;
      run.format = bruker_in ? MQ::Format::BRUKER_TDF
                   : thermo_in ? MQ::Format::THERMO_RAW
                   : mzpeak_in ? MQ::Format::MZPEAK
                   : mgf_in    ? MQ::Format::MGF
                               : MQ::Format::MZML;
      // The representation every spectrum states, from a full read of an mzML only.
      if (run.format == MQ::Format::MZML && !subsampling) run.representation = MQ::representationOf(qc->facts());
      run.full_report = qc_only;
      run.rows = rows;
      run.facts = &qc->facts();
      run.ms2 = &qc->ms2Extras();
      run.native_ids = &qc->nativeIds();
      run.selected_ion_keys = &qc->selectedIonKeys();
      const FASTag::RunQC::Collector::IonCurrent qc_ion = qc->ionCurrent(subsampling);
      run.ion = &qc_ion;
      run.peak_stats = &qc->peakStats();
      std::string why;
      const std::string doc = MQ::document({run}, FASTAG_VERSION, MQ::creationDate(), why);
      qc_mzqc_doc = doc;
      if (doc.empty())
      {
        OPENMS_LOG_ERROR << "Cannot write " << qc_out << " as mzQC: " << why
                         << "; write the TSV report instead (-qc_out <name>.tsv)." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      std::ofstream qos;
      if (!qc_part.open(qos, std::ios::out | std::ios::binary) || !(qos << doc) || (qos.close(), qos.fail()) ||
          !qc_part.commit())
      {
        OPENMS_LOG_ERROR << "Failed writing " << qc_out
                         << (qc_part.error().empty() ? std::string() : ": " + qc_part.error()) << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
    }
    else if (!qc_part.begin() || !FD::writeReport(qc_part.writePath(), rows) || !qc_part.commit())
    {
      OPENMS_LOG_ERROR << "Failed writing " << qc_out
                       << (qc_part.error().empty() ? std::string() : ": " + qc_part.error()) << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    t_step = step_("qc_write", t_step);
    OPENMS_LOG_INFO << "QC report -> " << qc_out << " ("
                    << std::round(std::chrono::duration<double>(std::chrono::steady_clock::now() - qa).count() * 100.0) / 100.0
                    << " s after the tagging loop)" << std::endl;
  }

  // Report close, then placement processing, then the exports that read
  // it: -recon_out is closed under recon_on; the delta histogram, the gap
  // result and every placement reader run under place_on, whether or not
  // -recon_out is written.
  if (recon_on)
  {
    rtsv.close();
    if (rtsv.fail())
    {
      OPENMS_LOG_ERROR << "Failed writing " << recon_out << " (disk full?)." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
  }

  // ---- placement processing (place_on) ----
  if (place_on)
  {
    // The histogram rows as gaps (gap_needed only: the gap as parsed and as
    // printed) and the one gap result every gap reader shares.
    std::vector<FD::GapRow> gap_rows;
    std::vector<std::string> gap_keys;
    FD::GapResult gap_result;
    // -delta_out: aggregate the per-spectrum samples into a histogram.
    // 0.0005 Da bins, adjacent-bin local-max grouping into peaks; each row
    // reports the peak center, its spectrum count, and the most frequent
    // interpretations. Candidates, not identifications -- the README says so.
    if (delta_on)
    {
      std::map<int64_t, std::pair<uint64_t, std::map<std::string, uint64_t>>> bins;
      // 1.16 survey columns, per bin: sites of the localized gaps, the
      // unlocalized gaps, and the peptide masses (the ppm scale).
      struct SiteBin
      {
        std::map<std::string, uint64_t> sites;
        uint64_t unloc = 0;
        std::vector<double> masses;
        // 1.16b: evidence classes, flank, charge and observation classes.
        uint64_t frag = 0, seq = 0, ambiguous = 0, nonzero = 0, prec_flank = 0, charge_assumed = 0;
        std::map<std::string, uint64_t> classes;
      };
      std::map<int64_t, SiteBin> site_bins;
      size_t clamped = 0, samples = 0, survey_loc = 0, survey_unloc = 0;
      // 1.16b -delta_counts_out: the run's reconciliation, MS2 to rows.
      namespace SSc = FASTag::ShiftSurvey;
      size_t c_tagged = 0, c_placed = 0, c_exact = 0, c_region = 0, c_terminal = 0, c_frag = 0, c_seq = 0,
             c_amb = 0, c_unloc = 0, c_assumed = 0, c_assumed_gap = 0, c_prec = 0, c_evg = 0, c_zero_gap = 0;
      std::map<std::string, size_t> c_classes;
      for (const PerThread& pt : per_thread)
      {
        clamped += pt.delta_clamped;
        c_tagged += pt.delta_tagged;
        c_placed += pt.delta_placed;
        for (const auto& d : pt.delta)
        {
          ++samples;
          const int64_t bin_key = static_cast<int64_t>(std::llround(d.delta / 0.0005));
          auto& b = bins[bin_key];
          ++b.first;
          if (!d.interp.empty()) ++b.second[d.interp];
          const bool nonzero = std::fabs(d.delta) > 1e-6;
          if (!nonzero) ++c_exact;
          else if (d.region_gap) ++c_region;
          else ++c_terminal;
          if (nonzero && bin_key == 0) ++c_zero_gap;
          if (d.charge_assumed) { ++c_assumed; if (nonzero) ++c_assumed_gap; }
          if (nonzero && d.precursor_flank) ++c_prec;
          if (d.exact_vs_gapped) ++c_evg;
          if (delta_sites)
          {
            SiteBin& sb = site_bins[bin_key];
            sb.masses.push_back(d.pep_mass);
            if (d.charge_assumed) ++sb.charge_assumed;
            if (nonzero)
            {
              ++sb.nonzero;
              if (d.precursor_flank) ++sb.prec_flank;
              const char* cn = SSc::obsClassName(static_cast<SSc::ObsClass>(d.obs_class));
              ++sb.classes[cn];
              ++c_classes[cn];
            }
            if (!d.gap) continue;
            switch (static_cast<SSc::LocClass>(d.loc_class))
            {
              case SSc::LocClass::FRAGMENT_LOCALIZED: ++sb.frag; ++c_frag; break;
              case SSc::LocClass::SEQUENCE_CONSTRAINED: ++sb.seq; ++c_seq; break;
              case SSc::LocClass::AMBIGUOUS: ++sb.ambiguous; ++c_amb; break;
              default: ++c_unloc; break;
            }
            if (d.site.empty()) { ++sb.unloc; ++survey_unloc; }
            else { ++sb.sites[d.site]; ++survey_loc; }
          }
        }
      }
      // Local-max grouping: a bin whose count is not exceeded by either
      // neighbor becomes a peak and absorbs its (strictly smaller) neighbors.
      // Each row goes to -delta_out and, as -massgap_out reads the file,
      // with its gap as printed, to the mass-gap report.
      const bool write_delta = !delta_out.empty();
      std::ofstream dtsv;
      if (write_delta)
      {
        dtsv.open(FASTag::Outputs::stage(delta_out).c_str());
        if (!dtsv)
        {
          OPENMS_LOG_ERROR << "Cannot open output file " << delta_out << " for writing." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        dtsv << "delta\tspectra\ttop_interps\tlocalized\tresidues\tunlocalized\tunimod\tpsimod\tisotope_error"
                "\tfragment_localized\tsequence_constrained\tambiguous\tprecursor_flank\tcharge_assumed\tclass\tisobars"
                // 1.21.6 (#314-#316), appended: the columns before them are 1.21's, byte for byte.
                "\tcomposition\tcomposition_error\tfamily\tisotope_of\tisotope_spectra\n";
      }
      // Rows (ShiftSurvey::groupBins): -delta_group > 0 groups the bins
      // around the most populated ones, every bin in one row; 0 keeps the
      // 1.15 local-maximum rows.
      namespace SS = FASTag::ShiftSurvey;
      std::map<int64_t, uint64_t> bin_counts;
      for (const auto& kv : bins) bin_counts[kv.first] = kv.second.first;
      const std::vector<SS::BinGroup> groups = SS::groupBins(bin_counts, delta_group_bins);
      std::map<int64_t, int64_t> row_of;  // bin -> its row's center (-delta_spectra_out)
      size_t n_rows = 0;
      uint64_t rows_sum = 0, rows_zero_gap = 0;
      // 1.21.6: the rows are written after ShiftCompose has read all of them:
      // each row's 1.21 columns, its delta as printed, its median peptide
      // mass (the ppm scale) and what compose() reads; bin -> row index.
      namespace SC = FASTag::ShiftCompose;
      std::vector<std::string> d_lines, d_keys;
      std::vector<double> d_ref;
      std::vector<SC::RowIn> d_in;
      std::map<int64_t, size_t> bin_row;
      for (const SS::BinGroup& g : groups)
      {
        const auto& kv = *bins.find(g.center);
        uint64_t count = 0;
        std::map<std::string, uint64_t> interps;
        SiteBin row_sites;
        for (int64_t key : g.bins)
        {
          const auto& b = bins.at(key);
          count += b.first;
          for (const auto& ip : b.second) interps[ip.first] += ip.second;
          if (delta_per_spectrum) row_of[key] = g.center;
          if (write_delta) bin_row[key] = d_lines.size();
          if (!delta_sites) continue;
          const auto it = site_bins.find(key);
          if (it == site_bins.end()) continue;
          for (const auto& sc : it->second.sites) row_sites.sites[sc.first] += sc.second;
          row_sites.unloc += it->second.unloc;
          row_sites.masses.insert(row_sites.masses.end(), it->second.masses.begin(), it->second.masses.end());
          for (const auto& sc : it->second.classes) row_sites.classes[sc.first] += sc.second;
          row_sites.frag += it->second.frag;
          row_sites.seq += it->second.seq;
          row_sites.ambiguous += it->second.ambiguous;
          row_sites.nonzero += it->second.nonzero;
          row_sites.prec_flank += it->second.prec_flank;
          row_sites.charge_assumed += it->second.charge_assumed;
        }
        ++n_rows;
        rows_sum += count;
        if (g.center == 0)
          for (int64_t key : g.bins)
          {
            const auto it = site_bins.find(key);
            if (it != site_bins.end()) rows_zero_gap += it->second.nonzero;
          }
        // top 3 interpretations by count, deterministic tie-break on name
        std::vector<std::pair<uint64_t, std::string>> ranked;
        for (const auto& ip : interps) ranked.emplace_back(ip.second, ip.first);
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
          return a.first != b.first ? a.first > b.first : a.second < b.second;
        });
        char dnum[48];
        std::snprintf(dnum, sizeof dnum, "%.4f\t%llu\t", kv.first * 0.0005,
                      static_cast<unsigned long long>(count));
        if (gap_needed)
        {
          const std::string key(dnum, std::strchr(dnum, '\t'));
          gap_rows.push_back({std::strtod(key.c_str(), nullptr), count});
          gap_keys.push_back(key);
        }
        if (!write_delta) continue;
        std::ostringstream dline;
        dline << dnum;
        for (size_t r = 0; r < ranked.size() && r < 3; ++r)
        {
          if (r) dline << ';';
          dline << ranked[r].second << ':' << ranked[r].first;
        }
        if (ranked.empty()) dline << '-';
        {
          // 1.16 survey columns. Names only for a localized site; the
          // tolerance in ppm is of the row's median peptide mass.
          uint64_t nloc = 0;
          std::vector<SS::Site> sites;
          std::vector<uint64_t> support;
          for (const auto& sc : row_sites.sites)
          {
            nloc += sc.second;
            SS::Site st;
            if (SS::parseSiteKey(sc.first, st)) { sites.push_back(st); support.push_back(sc.second); }
          }
          double ref = 0.0;
          if (!row_sites.masses.empty())
          {
            std::vector<double>& m = row_sites.masses;
            std::sort(m.begin(), m.end());
            ref = m.size() % 2 ? m[m.size() / 2] : 0.5 * (m[m.size() / 2 - 1] + m[m.size() / 2]);
          }
          const double tol_da = survey_ppm ? survey_tol * ref * 1e-6 : survey_tol;
          const double row_delta = kv.first * 0.0005;
          constexpr size_t NAME_CAP = 5;
          // Uncapped for the isotope reading (a better-supported name past the cap counts too).
          auto um = SS::match(survey_unimod, row_delta, tol_da, sites, survey_fixed, SIZE_MAX, &support);
          // 1.16b: an isotope error is a precursor's, so the reading needs
          // at least half of the row's gaps on the precursor-derived flank.
          const bool iso_flank = row_sites.nonzero > 0 && 2 * row_sites.prec_flank >= row_sites.nonzero;
          const std::string iso =
              iso_flank ? SS::isotopeError(row_delta, tol_da, um, nloc, survey_ppm ? ref : 0.0) : std::string("-");
          const std::string isobars = SS::isobarClass(row_delta, um, sites, survey_fixed, delta_isobar_tol);
          // 1.15.5: a two-modification reading that fits the localized site goes first
          // (Acetyl+Oxidation on a protein N-terminal Met, not Carboxymethyl@N-term).
          const std::string combo = SS::siteCombination(row_delta, um, sites, &support, survey_unimod, survey_fixed,
                                                        delta_isobar_tol, survey_ppm ? ref : 0.0);
          // 1.21.6: what ShiftCompose reads of the row (the isotope veto's names
          // as isotopeError() reads them: uncapped, residue-specific, no labels).
          {
            SC::RowIn in;
            in.delta = row_delta;
            in.spectra = count;
            in.tol_da = tol_da;
            in.gapped = row_sites.nonzero;
            in.prec_flank = row_sites.prec_flank;
            for (const char* c : {"extension", "truncation"})
            {
              const auto it = row_sites.classes.find(c);
              if (it != row_sites.classes.end()) in.ext_trunc += it->second;
            }
            in.localized = nloc;
            for (const SS::Match& m : um)
              if (m.entry && !m.entry->label && m.entry->origin != 'X') in.names.push_back({m.error, m.support});
            d_in.push_back(std::move(in));
            d_ref.push_back(ref);
            d_keys.emplace_back(dnum, std::strchr(dnum, '\t'));
          }
          if (um.size() > NAME_CAP) um.resize(NAME_CAP);
          const auto pm = SS::match(survey_psimod, row_delta, tol_da, sites, survey_fixed, NAME_CAP, &support);
          dline << '\t' << nloc << '\t' << SS::formatSites(row_sites.sites) << '\t' << row_sites.unloc << '\t'
               << (combo.empty() ? SS::format(um, false, survey_ppm ? ref : 0.0)
                                 : um.empty() ? combo : combo + ";" + SS::format(um, false, survey_ppm ? ref : 0.0))
               << '\t'
               << SS::format(pm, true, survey_ppm ? ref : 0.0) << '\t' << iso;
          // The observation classes, most frequent first (three at most).
          std::vector<std::pair<uint64_t, std::string>> cls;
          for (const auto& c : row_sites.classes) cls.emplace_back(c.second, c.first);
          std::sort(cls.begin(), cls.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first > b.first : a.second < b.second;
          });
          std::string ccell;
          for (size_t i = 0; i < cls.size() && i < 3; ++i)
            ccell += (i ? "," : "") + cls[i].second + ":" + std::to_string(cls[i].first);
          dline << '\t' << row_sites.frag << '\t' << row_sites.seq << '\t' << row_sites.ambiguous << '\t'
                << row_sites.prec_flank << '\t' << row_sites.charge_assumed << '\t' << (ccell.empty() ? "-" : ccell)
                << '\t' << isobars;
        }
        d_lines.push_back(dline.str());
      }
      // ---- 1.21.6 (#314-#316): isotope variants, compositions, families ----
      SC::Result comp;
      // Families and credits (by modification index): spectra, sited spectra, and by units.
      std::map<int, uint64_t> fam_n, fam_sited, cred_n, cred_sited;
      std::map<int, std::map<int, uint64_t>> fam_units;
      uint64_t comp_rows = 0, comp_spectra = 0, amb_rows = 0, amb_spectra = 0, iso_rows = 0, iso_spectra = 0,
               iso_sum = 0, fam_rows_sum = 0;
      if (write_delta)
      {
        SC::Settings cs;
        cs.max_members = FASTag::Cli::Fixed::MASSGAP_MAX_MODS;
        cs.seen_min = std::max<uint64_t>(static_cast<uint64_t>(FASTag::Cli::Fixed::MASSGAP_MIN_SPECTRA),
                                         static_cast<uint64_t>(std::ceil(FASTag::Cli::Fixed::MASSGAP_MIN_SHARE *
                                                                         static_cast<double>(samples))));
        cs.label_share = FASTag::Cli::Fixed::DELTA_LABEL_SHARE;
        cs.iso_cap = FASTag::Cli::Fixed::DELTA_ISO_CAP;
        cs.shift_min = FASTag::Cli::Fixed::DELTA_SHIFT_MIN;
        std::vector<bool> is_label;
        for (const FD::GapMod& m : compose_mods)
          is_label.push_back(m.name == "TMT6plex" || m.name == "TMTpro" || m.name == "iTRAQ4plex");
        // Proof hook (PREREG-delta-shifts, like FASTAG_SPECIES_DUMP): FASTAG_DELTA_ISO_STEPS adds fake steps to
        // the isotope chance control, recorded only; FASTAG_DELTA_ISO_DUMP writes every grouping run. No output changes.
        if (const char* st = std::getenv("FASTAG_DELTA_ISO_STEPS"))
        {
          std::stringstream ss(st);
          std::string x;
          while (std::getline(ss, x, ',')) if (!x.empty()) cs.control_steps.push_back(std::strtod(x.c_str(), nullptr));
        }
        comp = SC::compose(d_in, compose_mods, is_label, cs);
        if (const char* dp = std::getenv("FASTAG_DELTA_ISO_DUMP"))
        {
          std::ofstream dump(dp);
          dump << "parent_min\tstep\trows\tspectra\tchosen\n";
          for (const SC::ControlRow& c : comp.control)
          {
            char num[32];
            std::snprintf(num, sizeof num, "%.6f", c.step);
            dump << c.parent_min << '\t' << num << '\t' << c.rows << '\t' << c.spectra << '\t'
                 << (c.parent_min == comp.iso_parent_min ? 1 : 0) << '\n';
          }
        }
        const size_t nr = d_lines.size();
        for (size_t i = 0; i < nr; ++i)
        {
          const SC::RowOut& o = comp.rows[i];
          if (o.parent >= 0) { ++iso_rows; iso_spectra += d_in[i].spectra; }
          iso_sum += o.isotope_spectra;
          if (o.family >= 0) fam_rows_sum += d_in[i].spectra;
          if (o.parent >= 0 || o.readings.empty()) continue;
          if (o.readings.size() == 1) { ++comp_rows; comp_spectra += d_in[i].spectra + o.isotope_spectra; }
          else { ++amb_rows; amb_spectra += d_in[i].spectra + o.isotope_spectra; }
        }
        // Per sample: its row, the row's parent's single reading, and whether
        // the sample's gap region can carry every unit of it.
        for (const PerThread& pt : per_thread)
          for (const auto& d : pt.delta)
          {
            const auto br = bin_row.find(static_cast<int64_t>(std::llround(d.delta / 0.0005)));
            if (br == bin_row.end()) continue;
            const SC::RowOut& o = comp.rows[br->second];
            const size_t root = o.parent >= 0 ? static_cast<size_t>(o.parent) : br->second;
            const std::vector<SC::Reading>& rd = comp.rows[root].readings;
            if (rd.size() != 1) continue;
            std::vector<int> units = rd[0].members;
            for (int u = 0; u < rd[0].label_units; ++u) units.push_back(comp.label);
            std::vector<const std::vector<SC::SiteSpec>*> specs;
            for (int m : units)
            {
              const auto it = compose_sites.find(compose_mods[static_cast<size_t>(m)].name);
              specs.push_back(it == compose_sites.end() ? nullptr : &it->second);
            }
            SC::Region reg;
            reg.residues = d.gap_residues;
            reg.nterm = d.gap_ends & 1;
            reg.cterm = d.gap_ends & 2;
            reg.prot_nterm = d.gap_ends & 4;
            reg.prot_cterm = d.gap_ends & 8;
            const bool sited = !reg.residues.empty() && SC::carries(reg, specs);
            std::vector<int> distinct = units;
            std::sort(distinct.begin(), distinct.end());
            distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
            for (int m : distinct)
            {
              ++cred_n[m];
              if (sited) ++cred_sited[m];
            }
            if (o.family >= 0)
            {
              ++fam_n[o.family];
              if (sited) ++fam_sited[o.family];
              ++fam_units[o.family][o.family_units];
            }
          }
        // The rows: 1.21's columns, then the five 1.21.6 cells.
        for (size_t i = 0; i < nr; ++i)
        {
          const SC::RowOut& o = comp.rows[i];
          dtsv << d_lines[i] << '\t';
          if (o.parent >= 0 || o.readings.empty()) dtsv << "-\t-";
          else
          {
            for (size_t k = 0; k < o.readings.size(); ++k)
              dtsv << (k ? ";" : "") << SC::formatReading(o.readings[k], comp.label, compose_mods);
            char num[48];
            const double e = o.readings[0].error;
            if (d_ref[i] > 0) std::snprintf(num, sizeof num, "%+.1fppm", e / d_ref[i] * 1e6);
            else std::snprintf(num, sizeof num, "%+.1fmDa", e * 1e3);
            dtsv << '\t' << num;
          }
          dtsv << '\t' << (o.family >= 0 ? SC::modName(compose_mods[static_cast<size_t>(o.family)]) : std::string("-"))
               << '\t';
          if (o.parent >= 0) dtsv << d_keys[static_cast<size_t>(o.parent)] << ":13C+" << o.step;
          else dtsv << '-';
          dtsv << '\t' << o.isotope_spectra << '\n';
        }
      }
      if (delta_per_spectrum)
      {
        // One line per sampled spectrum, in input order; a spectrum in a
        // bin no 1.15 row took (-delta_group 0) has row "-".
        std::vector<const DeltaSample*> all;
        all.reserve(samples);
        for (const PerThread& pt : per_thread)
          for (const auto& d : pt.delta) all.push_back(&d);
        std::sort(all.begin(), all.end(), [](const DeltaSample* a, const DeltaSample* b) { return a->index < b->index; });
        std::ofstream stsv(FASTag::Outputs::stage(delta_spectra_out).c_str());
        if (!stsv)
        {
          OPENMS_LOG_ERROR << "Cannot open output file " << delta_spectra_out << " for writing." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        stsv << "spectrum\tdelta\trow\tinterp\tpeptide\tsite\tsite_pos\tlocalized\tloc_evidence\tevalue"
                "\tdelta_full\ttag\tprotein\tpos\torientation\tgap_side\tflank\tregion\tcharge\tcharge_source"
                "\tprecursor_isotope\tloc_class\tloc_score\tloc_ties\tloc_excluded\tnull_class\tnull_evidence"
                "\tobs_class\tobs_detail\tn_placements\tn_exact\tn_gapped\tn_peptides\ttag_support\ttags_placed"
                "\tplacements\n";
        char num[64];
        for (const DeltaSample* d : all)
        {
          const int64_t key = static_cast<int64_t>(std::llround(d->delta / 0.0005));
          const auto r = row_of.find(key);
          stsv << d->native_id << '\t';
          std::snprintf(num, sizeof num, "%.6f\t", d->delta);
          stsv << num;
          if (r != row_of.end())
          {
            std::snprintf(num, sizeof num, "%.4f", r->second * 0.0005);
            stsv << num;
          }
          else stsv << '-';
          stsv << '\t' << (d->interp.empty() ? "-" : d->interp) << '\t' << d->peptide << '\t';
          if (d->site_pos >= 0 && d->site_pos < static_cast<int>(d->peptide.size()))
            stsv << d->peptide[static_cast<size_t>(d->site_pos)] << '\t' << d->site_pos + 1;
          else stsv << "-\t-";
          std::snprintf(num, sizeof num, "%.3g", d->evalue);
          stsv << '\t' << (d->site.empty() ? "-" : d->site) << '\t' << d->loc_evidence << '\t' << num;
          std::snprintf(num, sizeof num, "%.10g", d->delta);
          stsv << '\t' << num << '\t' << d->tag << '\t' << d->protein << '\t' << d->pos + 1 << '\t'
               << (d->reversed ? "reversed" : "forward") << '\t' << d->gap_side << '\t'
               << (d->gap_side == '-' ? "-" : d->precursor_flank ? "precursor" : "fragment") << '\t';
          if (d->region_hi >= d->region_lo) stsv << d->region_lo + 1 << '-' << d->region_hi + 1;
          else stsv << '-';
          stsv << '\t' << d->charge << '\t' << d->charge_src << '\t' << d->prec_iso << '\t'
               << SSc::locClassName(static_cast<SSc::LocClass>(d->loc_class)) << '\t' << d->loc_score << '\t'
               << d->loc_ties << '\t' << d->loc_excluded << '\t' << (d->null_class.empty() ? "-" : d->null_class)
               << '\t' << d->null_evidence << '\t' << SSc::obsClassName(static_cast<SSc::ObsClass>(d->obs_class))
               << '\t' << (d->obs_detail.empty() ? "-" : d->obs_detail) << '\t' << d->n_placements << '\t'
               << d->n_exact << '\t' << d->n_gapped << '\t' << d->n_peptides << '\t' << d->tag_support << '\t'
               << d->tags_placed << '\t' << (d->placements.empty() ? "-" : d->placements) << '\n';
        }
        stsv.close();
        if (stsv.fail())
        {
          OPENMS_LOG_ERROR << "Failed writing " << delta_spectra_out << "." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
      }
      if (!delta_counts_out.empty())
      {
        // 1.16b: every MS2 to the rows, with the sums that must hold.
        size_t ms2 = 0;
        for (const PerThread& pt : per_thread) ms2 += pt.ms2;
        std::ofstream ctsv(FASTag::Outputs::stage(delta_counts_out).c_str());
        if (!ctsv)
        {
          OPENMS_LOG_ERROR << "Cannot open output file " << delta_counts_out << " for writing." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        const auto ok = [](bool b) { return b ? "ok" : "FAIL"; };
        ctsv << "key\tvalue\n"
             << "ms2_read\t" << ms2 << "\n"
             << "ms2_tagged\t" << c_tagged << "\n"
             << "ms2_placed\t" << c_placed << "\n"
             << "clamped_excluded\t" << clamped << "\n"
             << "samples\t" << samples << "\n"
             << "samples_exact\t" << c_exact << "\n"
             << "samples_gap_region\t" << c_region << "\n"
             << "samples_gap_terminal\t" << c_terminal << "\n"
             << "gap_fragment_localized\t" << c_frag << "\n"
             << "gap_sequence_constrained\t" << c_seq << "\n"
             << "gap_ambiguous\t" << c_amb << "\n"
             << "gap_unlocalized\t" << c_unloc << "\n"
             << "gap_precursor_flank\t" << c_prec << "\n"
             << "samples_charge_assumed\t" << c_assumed << "\n"
             << "gaps_charge_assumed\t" << c_assumed_gap << "\n"
             << "samples_exact_vs_gapped\t" << c_evg << "\n"
             << "gaps_in_zero_bin\t" << c_zero_gap << "\n"
             << "gaps_in_zero_row\t" << rows_zero_gap << "\n";
        for (const auto& c : c_classes) ctsv << "class_" << c.first << "\t" << c.second << "\n";
        ctsv << "rows\t" << n_rows << "\n"
             << "rows_spectra_sum\t" << rows_sum << "\n"
             << "check_tagged_le_ms2\t" << ok(c_tagged <= ms2) << "\n"
             << "check_placed_le_tagged\t" << ok(c_placed <= c_tagged) << "\n"
             << "check_placed_eq_samples_plus_clamped\t" << ok(c_placed == samples + clamped) << "\n"
             << "check_samples_eq_exact_region_terminal\t" << ok(samples == c_exact + c_region + c_terminal) << "\n"
             << "check_region_eq_classes\t" << ok(c_region == c_frag + c_seq + c_amb + c_unloc) << "\n"
             << "check_rows_sum_eq_samples\t" << ok(rows_sum == samples) << "\n";
        // 1.21.6 (#314-#316), appended: 1.21's file is a prefix of this one.
        // Counts of spectra, not fractions of the sample: a shift is seen only
        // where the placed tag leaves the modified residues in the gap.
        ctsv << "shifted_samples\t" << comp.shifted << "\n"
             << "labels\t" << (comp.label >= 0 ? SC::modName(compose_mods[static_cast<size_t>(comp.label)]) : "-")
             << "\n"
             << "composition_rows\t" << comp_rows << "\n"
             << "composition_spectra\t" << comp_spectra << "\n"
             << "composition_ambiguous_rows\t" << amb_rows << "\n"
             << "composition_ambiguous_spectra\t" << amb_spectra << "\n"
             << "isotope_variant_rows\t" << iso_rows << "\n"
             << "isotope_variant_spectra\t" << iso_spectra << "\n"
             << "isotope_parent_min\t" << comp.iso_parent_min << "\n"
             << "isotope_chance_spectra\t" << comp.iso_chance << "\n";
        // Families and credits by spectra (most first), then name.
        const auto by_count = [&](const std::map<int, uint64_t>& m) {
          std::vector<std::pair<uint64_t, std::string>> v;
          for (const auto& kv : m) v.emplace_back(kv.second, SC::modName(compose_mods[static_cast<size_t>(kv.first)]));
          std::vector<int> idx;
          for (const auto& kv : m) idx.push_back(kv.first);
          std::vector<size_t> o(v.size());
          std::iota(o.begin(), o.end(), size_t{0});
          std::sort(o.begin(), o.end(), [&](size_t a, size_t b) {
            return v[a].first != v[b].first ? v[a].first > v[b].first : v[a].second < v[b].second;
          });
          std::vector<std::pair<int, std::string>> out;
          for (size_t k : o) out.emplace_back(idx[k], v[k].second);
          return out;
        };
        uint64_t fam_total = 0, sited_bad = 0;
        for (const auto& [m, name] : by_count(fam_n))
        {
          fam_total += fam_n[m];
          if (fam_sited[m] > fam_n[m]) ++sited_bad;
          ctsv << "family_" << name << "_spectra\t" << fam_n[m] << "\n"
               << "family_" << name << "_sited\t" << fam_sited[m] << "\n";
          for (const auto& u : fam_units[m]) ctsv << "family_" << name << "_n" << u.first << "\t" << u.second << "\n";
        }
        for (const auto& [m, name] : by_count(cred_n))
        {
          if (cred_sited[m] > cred_n[m]) ++sited_bad;
          ctsv << "credit_" << name << "_spectra\t" << cred_n[m] << "\n"
               << "credit_" << name << "_sited\t" << cred_sited[m] << "\n";
        }
        bool parents_ok = true;
        for (const SC::RowOut& o : comp.rows)
          if (o.parent >= 0 && comp.rows[static_cast<size_t>(o.parent)].parent >= 0) parents_ok = false;
        ctsv << "check_isotope_parents_are_roots\t" << ok(parents_ok) << "\n"
             << "check_isotope_sum\t" << ok(iso_sum == iso_spectra) << "\n"
             << "check_family_sum_eq_rows\t" << ok(fam_total == fam_rows_sum) << "\n"
             << "check_family_sum_le_samples\t" << ok(fam_total <= samples) << "\n"
             << "check_sited_le_spectra\t" << ok(sited_bad == 0) << "\n";
        ctsv.close();
        if (ctsv.fail())
        {
          OPENMS_LOG_ERROR << "Failed writing " << delta_counts_out << "." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
      }
      if (write_delta)
      {
        OPENMS_LOG_INFO << "Delta counts: " << c_placed << " MS2 placed of " << c_tagged << " tagged; " << samples
                        << " samples (" << c_exact << " exact, " << c_region << " gapped, " << c_terminal
                        << " terminal gaps); gaps " << c_frag << " fragment-localized, " << c_seq
                        << " sequence-constrained, " << c_amb << " ambiguous, " << c_unloc << " unlocalized; "
                        << rows_sum << " in " << n_rows << " rows" << std::endl;
        dtsv.close();
        if (dtsv.fail())
        {
          OPENMS_LOG_ERROR << "Failed writing " << delta_out << "." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        OPENMS_LOG_INFO << "Delta histogram: " << samples << " spectra sampled"
                        << (clamped ? ", " + std::to_string(clamped) + " excluded (clamped flank)" : std::string())
                        << " -> " << delta_out << std::endl;
        {
          std::string fams;
          size_t shown = 0;
          std::vector<std::pair<uint64_t, int>> fv;
          for (const auto& kv : fam_n) fv.emplace_back(kv.second, kv.first);
          std::sort(fv.begin(), fv.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first > b.first : a.second < b.second;
          });
          for (const auto& [cnt, m] : fv)
          {
            if (shown++ == 5) break;
            fams += (fams.empty() ? "" : ", ") + SC::modName(compose_mods[static_cast<size_t>(m)]) + " " +
                    std::to_string(cnt);
          }
          OPENMS_LOG_INFO << "Delta compositions: " << comp_rows << " rows named (" << comp_spectra << " spectra), "
                          << amb_rows << " ambiguous; isotope variants: " << iso_rows << " rows (" << iso_spectra
                          << " spectra); families: " << (fams.empty() ? std::string("none") : fams) << std::endl;
        }
        OPENMS_LOG_INFO << "Delta sites: " << survey_loc << " gaps localized, " << survey_unloc
                        << " unlocalized; names from " << survey_unimod.size() << " Unimod and "
                        << survey_psimod.size() << " PSI-MOD entries" << std::endl;
      }
      // One gap result for every gap reader (FD::gapResult): -massgap_out
      // and the 1.12 readers see the same peaks on the same rows.
      if (gap_needed) gap_result = FD::gapResult(gap_rows, gap_mods, gap_combos, gap_settings);
      if (massgap_on)
      {
        std::vector<FD::Row> rows = run_rows();
        const auto more = FD::massgapRows(gap_rows, gap_keys, gap_mods, cys_alkylations, gap_settings, gap_result);
        rows.insert(rows.end(), more.begin(), more.end());
        if (!FD::writeReport(FASTag::Outputs::stage(massgap_out), rows))
        {
          OPENMS_LOG_ERROR << "Failed writing " << massgap_out << "." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        OPENMS_LOG_INFO << "Mass gaps: " << gap_rows.size() << " histogram rows -> " << massgap_out << std::endl;
      }
    }
    // ---- 1.12 A: placement processing and hand-off exports ----
    // #5, in order: protease check, shortlist, reduced FASTA, engine
    // configuration. The FASTA and the configuration are written only when
    // the placement's tryptic windows fit the run (or -shortlist_force).
    if (handoff_on)
    {
      FD::TerminusCounter sl_tc(digest_settings.window);
      for (const PerThread& pt : per_thread) sl_tc.merge(pt.digest);
      const FD::Classification sl_cls = FD::classify(sl_tc.cterm(), sl_tc.nterm(), sl_models,
                                                     sl_digest.background_share, sl_digest.tag_min);
      using Verdict = FASTag::Shortlist::ProteaseVerdict;
      const Verdict verdict = FASTag::Shortlist::proteaseVerdict(sl_cls, !p.tol_ppm, run_acc.a.protease_spectra);
      const bool force = getFlag_("shortlist_force");
      const char* kind = verdict.kind == Verdict::Kind::COMPATIBLE ? "compatible"
                       : verdict.kind == Verdict::Kind::NON_TRYPTIC ? "non_tryptic"
                                                             : "inconclusive";
      // 1.13 item 20: the rule the placements are kept by.
      FASTag::Cleavage::Choice sl_choice;
      std::string sl_withheld;  // what the placement check withheld, for the TSV header
      if (sl_nontryptic)
      {
        // post-1.13.1 (aspn): an Asp-N call under `auto` is semi-specific
        // unless the user chose the specificity (on the command line, or a
        // value other than the default from an INI).
        sl_choice = FASTag::Cleavage::choose(sl_protease, sl_spec, verdict,
                                             optionGiven_("shortlist_specificity"));
        std::string withheld;
        if (!fasta_out.empty()) withheld = "-fasta_out";
        if (!search_config_out.empty()) withheld += (withheld.empty() ? "" : " or ") + std::string("-search_config_out");
        OPENMS_LOG_INFO << "Shortlist protease check: " << kind << " (" << verdict.reason << ")." << std::endl;
        if (!sl_choice.refuse && sl_choice.mismatch)
          OPENMS_LOG_WARN << "Shortlist placement: " << sl_choice.rule->name << ", "
                          << FASTag::Cleavage::specificityName(sl_choice.specificity) << " specificity ("
                          << sl_choice.reason << "); the engine searches the named rule, not the call."
                          << std::endl;
        else if (!sl_choice.refuse)
          OPENMS_LOG_INFO << "Shortlist placement: " << sl_choice.rule->name << ", "
                          << FASTag::Cleavage::specificityName(sl_choice.specificity) << " specificity ("
                          << sl_choice.reason << ")." << std::endl;
        else if (force)
          OPENMS_LOG_WARN << "Shortlist placement: " << sl_choice.reason
                          << "; -shortlist_force writes the hand-off outputs anyway." << std::endl;
        else if (withheld.empty())
          OPENMS_LOG_WARN << "Shortlist placement: " << sl_choice.reason
                          << ", so the shortlist may not describe this run (the call is in its header)." << std::endl;
        else
          OPENMS_LOG_ERROR << "Shortlist placement: " << sl_choice.reason
                           << ", so the shortlist may not describe this run. Not writing " << withheld
                           << " (-shortlist_force overrides)." << std::endl;
        if (sl_choice.auto_unspecific)
          OPENMS_LOG_WARN << "Shortlist export: the tag ends call no protease (unspecific), so the shortlist and "
                             "the exported search are unspecific. An unspecific search of the shortlist can take "
                             "longer and more memory than a full search with the true protease; if the protease "
                             "is known, name it with -shortlist_protease (and -shortlist_specificity semi)."
                          << std::endl;
        handoff_refused = sl_choice.refuse && !force && !withheld.empty();
        if (handoff_refused) sl_withheld = withheld;
        sl_plan.enzyme = FASTag::Cleavage::engineEnzyme(*sl_choice.rule, sl_choice.specificity);
        if (shortlist_on)
        {
          auto& ev = run_acc.a.sl;
          const std::size_t n_all = ev.size();
          std::stable_sort(ev.begin(), ev.end(),
                           [](const FASTag::Shortlist::Evidence& x, const FASTag::Shortlist::Evidence& y) {
                             return x.protein < y.protein;
                           });
          const FASTag::Cleavage::WindowFilter wf(*sl_choice.rule, sl_choice.specificity,
                                                  recon_mc);
          std::string prot;
          std::uint32_t cur = std::numeric_limits<std::uint32_t>::max();
          std::size_t w = 0;
          for (std::size_t i = 0; i < n_all; ++i)
          {
            if (ev[i].protein != cur)
            {
              cur = ev[i].protein;
              prot = pindex.proteinText(cur);
            }
            if (wf.accepts(prot, ev[i].window_start, ev[i].window_len)) ev[w++] = ev[i];
          }
          ev.resize(w);
          OPENMS_LOG_INFO << "Shortlist placement: " << w << " of " << n_all
                          << " placements by flank mass fit the rule." << std::endl;
        }
      }
      else if (verdict.kind == Verdict::Kind::COMPATIBLE)
        OPENMS_LOG_INFO << "Shortlist protease check: " << verdict.reason << "." << std::endl;
      else if (verdict.kind == Verdict::Kind::INCONCLUSIVE)
        OPENMS_LOG_WARN << "Shortlist protease check inconclusive: " << verdict.reason
                        << "; the placement assumes trypsin." << std::endl;
      else
      {
        // Refused only when something is withheld: a run asking for the
        // shortlist alone gets it, with the call in its header, and exits 0.
        std::string withheld;
        if (!fasta_out.empty()) withheld = "-fasta_out";
        if (!search_config_out.empty()) withheld += (withheld.empty() ? "" : " or ") + std::string("-search_config_out");
        if (force)
          OPENMS_LOG_WARN << "Shortlist protease check: " << verdict.reason
                          << "; -shortlist_force writes the hand-off outputs anyway." << std::endl;
        else if (withheld.empty())
          OPENMS_LOG_WARN << "Shortlist protease check: " << verdict.reason
                          << "; the placement windows are tryptic, so the shortlist does not describe this run "
                             "(the call is in its header)." << std::endl;
        else
          OPENMS_LOG_ERROR << "Shortlist protease check: " << verdict.reason
                           << "; the placement windows are tryptic, so the shortlist does not describe this run. "
                              "Not writing " << withheld << " (-shortlist_force overrides)." << std::endl;
        handoff_refused = !force && !withheld.empty();
      }

      std::vector<bool> keep(sl_proteins.size(), false);
      if (shortlist_on)
      {
        auto rows = FASTag::Shortlist::rankProteins(run_acc.a.sl, sl_proteins, sl_settings);
        std::size_t n_kept = 0, n_target = 0;
        for (const auto& r : rows)
        {
          if (r.rank) ++n_target;
          if (r.kept)
          {
            keep[r.ordinal] = true;
            ++n_kept;
          }
        }
        // The background is always kept, also where it duplicates a database
        // entry the selection left out.
        const std::size_t n_bg_db = FASTag::Shortlist::keepBackgroundTwins(sl_bg_twins, sl_proteins, keep, rows);
        if (n_bg_db > 0)
          OPENMS_LOG_INFO << "Shortlist background: " << n_bg_db
                          << " database entries not selected are kept as background." << std::endl;
        if (n_kept == 0)
          OPENMS_LOG_WARN << "Shortlist: no protein has " << sl_settings.min_spectra << " qualifying spectra"
                          << (fasta_out.empty() || handoff_refused || sl_background.empty()
                                  ? ""
                                  : "; -fasta_out holds the background only")
                          << "." << std::endl;
        if (!shortlist_out.empty())
        {
          const char* pars[] = {"none", "subset", "greedy"};
          const auto shortest = [](double v) {
            std::string t;
            FASTag::appendShortest(t, v);
            return t;
          };
          std::vector<std::string> header = {
              "FASTag " FASTAG_VERSION " protein shortlist: a search-space reduction from tag placements, "
              "NOT an identification, NOT protein inference and NOT FDR-controlled.",
              "input: " + File::basename(in_name) + "; database: " + File::basename(recon_db),
              "settings: max_evalue " + shortest(sl_settings.max_evalue) + ", min_spectra " +
                  std::to_string(sl_settings.min_spectra) + ", gapped " + (sl_settings.gapped ? "yes" : "no") +
                  ", parsimony " + pars[static_cast<int>(sl_settings.parsimony)] + ", top " +
                  std::to_string(sl_settings.top),
              std::string("protease: ") + kind + (verdict.model.empty() ? "" : " " + verdict.model) + " (" +
                  verdict.reason + ")",
              "proteins: " + std::to_string(n_target) + " with evidence, " + std::to_string(n_kept) +
                  " kept" + (n_bg_db ? ", " + std::to_string(n_bg_db) + " database entries kept as background"
                                     : std::string()) +
                  "; decoy entries in the database: " + std::to_string(sl_decoys)};
          if (sl_nontryptic)
            header.insert(header.begin() + 4,
                          "placement: " + sl_choice.rule->name + ", " +
                              FASTag::Cleavage::specificityName(sl_choice.specificity) + " specificity, " +
                              (sl_choice.rule->unspecific() || sl_choice.specificity ==
                                                                   FASTag::Cleavage::Specificity::NONE
                                   ? std::string("no missed-cleavage limit")
                                   : "missed cleavages <= " + std::to_string(recon_mc)) +
                              ", windows by flank mass (" + sl_choice.reason + ")" +
                              (sl_withheld.empty() ? std::string() : "; " + sl_withheld + " withheld"));
          if (!preset_applied_.empty())
            header.push_back("preset " + getStringOption_("preset") + " (doc/SHORTLIST.md): " + preset_applied_);
          if (subsampling) header.push_back("counts are over the -subsample spectra only");
          if (filtering) header.push_back("-fasta filtered the tags before placement");
          std::string err;
          if (!FASTag::Shortlist::writeShortlist(shortlist_out, header, rows, sl_background, &err))
          {
            OPENMS_LOG_ERROR << "Failed writing " << shortlist_out << ": " << err << std::endl;
            return CANNOT_WRITE_OUTPUT_FILE;
          }
          OPENMS_LOG_INFO << "Shortlist: " << n_kept << " of " << n_target
                          << " proteins with evidence kept, not FDR-controlled -> " << shortlist_out << std::endl;
        }
      }
      // 1.14: a reduced database without a protein (the shortlist kept none
      // and there is no background) lets the engine search nothing. Neither
      // it nor the configuration naming it is written and the run ends with
      // UNEXPECTED_RESULT. 1.16.6: like every failed run it keeps none of
      // its outputs and leaves the earlier files, those at these two paths
      // included (before, they were removed and the other outputs kept).
      if (!handoff_refused && !fasta_out.empty() &&
          static_cast<std::size_t>(std::count(keep.begin(), keep.end(), true)) + sl_background.size() == 0)
      {
        empty_database = true;
        OPENMS_LOG_ERROR << "Reduced FASTA: no protein has " << sl_settings.min_spectra
                         << " qualifying spectra and there is no -shortlist_background, so the reduced database "
                            "would be empty. Not writing -fasta_out"
                         << (search_config_out.empty() ? "" : " and -search_config_out")
                         << ". Search the full database; if the protease is not trypsin, name it with "
                            "-shortlist_protease."
                         << std::endl;
      }
      // The engine configuration's text is made before -fasta_out is
      // written: a rule the engine cannot express (1.13 item 20: 'auto'
      // calling a protease without a Comet enzyme entry) writes neither.
      std::string sc_text;
      if (!handoff_refused && !empty_database && !search_config_out.empty())
      {
        std::string err;
        if (search_engine == "sage") sc_text = FASTag::SearchConfig::renderSage(sl_plan);
        else if (search_engine == "msfragger") sc_text = FASTag::SearchConfig::renderMSFragger(sl_plan, &err);
        else if (sl_template.empty()) sc_text = FASTag::SearchConfig::renderComet(sl_plan, &err);
        else
        {
          std::vector<std::pair<std::string, std::string>> keys;
          err = FASTag::SearchConfig::cometKeys(sl_plan, keys);
          if (err.empty())
          {
            const auto m = sl_nontryptic
                               ? FASTag::SearchConfig::mergeKeyValueTemplate(sl_template, keys, sl_plan.enzyme)
                               : FASTag::SearchConfig::mergeKeyValueTemplate(sl_template, keys);
            for (const std::string& w : m.warnings) OPENMS_LOG_WARN << "-search_config_template: " << w << "." << std::endl;
            err = m.error;
            sc_text = m.text;
          }
        }
        if (!err.empty())
        {
          OPENMS_LOG_ERROR << "-search_config_out: " << err << (sl_nontryptic ? " (the placement rule " + sl_plan.enzyme.name + ")" : std::string())
                           << ". Neither " << (fasta_out.empty() ? std::string() : "-fasta_out nor ")
                           << "-search_config_out written." << std::endl;
          return ILLEGAL_PARAMETERS;
        }
      }
      if (!handoff_refused && !empty_database && !fasta_out.empty())
      {
        // 1.13 #18: MSFragger generates no decoys; its -fasta_out gets reversed ones.
        const auto res = FASTag::Shortlist::writeReducedFasta(recon_db, keep, sl_background, fasta_out,
                                                              msfragger_on ? msfragger_prefix : std::string());
        if (!res.ok)
        {
          OPENMS_LOG_ERROR << "Failed writing " << fasta_out << ": " << res.error
                           << "; -search_config_out not written." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        if (res.decoys > 0)
          OPENMS_LOG_INFO << "Reduced FASTA: " << res.entries << " entries and " << res.decoys
                          << " reversed decoys ('" << msfragger_prefix << "', for MSFragger) -> " << fasta_out
                          << std::endl;
        else
          OPENMS_LOG_INFO << "Reduced FASTA: " << res.entries << " entries (no decoys) -> " << fasta_out << std::endl;
      }
      if (!handoff_refused && !empty_database && !search_config_out.empty())
      {
        std::string err;
        FASTag::PartFile pf(search_config_out);
        std::ofstream cf;
        if (!pf.open(cf, std::ios::out | std::ios::binary)) err = pf.error();
        if (err.empty())
        {
          cf << sc_text;
          cf.close();
          if (cf.fail()) err = "write failed (disk full?)";
          else if (!pf.commit()) err = pf.error();
        }
        if (!err.empty())
        {
          OPENMS_LOG_ERROR << "Failed writing " << search_config_out << ": " << err << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        OPENMS_LOG_INFO << "Search configuration (" << search_engine << ", database " << sl_plan.database
                        << ") -> " << search_config_out << std::endl;
      }
    }
  }

  // -recon_id_out: the placements as identifications.
  if (recon_ids_on)
  {
    size_t n_hits = 0;
    for (const PeptideIdentification& id : recon_ids) n_hits += id.getHits().size();
    // The mzIdentML schema requires at least one identification (and
    // OpenMS's reader refuses a file without one); idXML and mzTab may be empty.
    // A 0-byte file still marks the output as produced, for workflow
    // engines that require every declared output, and replaces whatever an
    // earlier run left at that path.
    if (recon_ids.empty() && FileHandler::getTypeByFileName(recon_id_out) == FileTypes::MZIDENTML)
    {
      if (!std::ofstream(FASTag::Outputs::stage(recon_id_out).c_str(), std::ios::trunc))
      {
        OPENMS_LOG_ERROR << "Cannot write " << recon_id_out << "." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      OPENMS_LOG_WARN << "Recon identifications: no placements, and mzIdentML cannot hold an "
                         "empty result; " << recon_id_out << " written empty (0 bytes)." << std::endl;
    }
    else
    {
      const std::string id_dest = FASTag::Outputs::stage(recon_id_out);
      if (id_dest.empty())
      {
        OPENMS_LOG_ERROR << "Cannot write " << recon_id_out << "." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      try
      {
        FASTag::storeReconIds(recon_id_out, in, FASTAG_VERSION, id_params, recon_ids, id_dest);
      }
      catch (const Exception::BaseException& e)
      {
        OPENMS_LOG_ERROR << "Failed writing " << recon_id_out << ": " << e.what() << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      OPENMS_LOG_INFO << "Recon identifications: " << n_hits << " hits on " << recon_ids.size()
                      << " spectra, not FDR-controlled -> " << recon_id_out << std::endl;
    }
  }

  // ---- phase 9: digest and label reports ---------------------------------

  // -digest_out and -label_out, from the tag ends counted in the loop.
  if (count_on)
  {
    FD::TerminusCounter tc(digest_settings.window);
    for (const PerThread& pt : per_thread) tc.merge(pt.digest);
    if (digest_on)
    {
      FD::RunMeta meta;
      for (const PerThread& pt : per_thread)
      {
        meta.ms2 += pt.ms2_meta;
        meta.im_vssc += pt.im_vssc;
        meta.im_drift += pt.im_drift;
        meta.im_faims += pt.im_faims;
        meta.im_other += pt.im_other;
        meta.peaks += pt.peaks;
        meta.peaks_whole += pt.peaks_whole;
        meta.ms2_beam += pt.frag.ms2_beam;
        meta.ms2_resonance += pt.frag.ms2_resonance;
        meta.ms2_itms += pt.frag.ms2_itms;
        meta.ms2_ftms += pt.frag.ms2_ftms;
        meta.first_peak.insert(meta.first_peak.end(), pt.first_peak.begin(), pt.first_peak.end());
        meta.scan_low.insert(meta.scan_low.end(), pt.scan_low.begin(), pt.scan_low.end());
      }
      // Run-level metadata: the archive's settings for mzPeak; for mzML
      // the run header alone (the fast reader skips it), parsing stops at
      // the spectrumList.
      ExperimentalSettings es;
      if (mzs) es = mzs->settings();
      else if (mgf_in)
      {
        // An MGF names no instrument, scan window or native-ID format, and
        // FASTag reads no ion mobility from it: all of it is absent. The
        // native-ID format stays empty on purpose (MS:1000774 would make
        // the timsTOF rule read "no", which the file cannot support).
        meta.im_unread = true;
      }
      else if (vra)
      {
        // Thermo: the reader's run-level settings (instrument, analyzers,
        // the Thermo native-ID format MS:1000768).
        if (auto rs = vra->getExperimentalSettings()) es = *rs;
      }
      else if (bruker_in)
      {
        // Bruker .d / .d.zip: the settings BrukerTimsFile read from
        // analysis.tdf (instrument, the Bruker TDF native-ID format
        // MS:1002818). The path is no mzML: parsing it as one failed, and on
        // Linux a .d directory threw std::ios_base::failure ("Is a
        // directory"), which ended the run with exit 8.
        es = exp.getExperimentalSettings();
      }
      else
      {
        try
        {
          PeakMap head;
          MzMLFile mf;
          mf.getOptions().setMetadataOnly(true);
          mf.load(in, head);
          es = head.getExperimentalSettings();
        }
        catch (const Exception::BaseException& e)
        {
          OPENMS_LOG_WARN << "-digest_out: could not read the run header of " << in << " (" << e.what()
                          << "); instrument and native ID format are reported absent." << std::endl;
        }
      }
      meta.instrument_name = es.getInstrument().getName();
      meta.instrument_model = es.getInstrument().getModel();
      for (const MassAnalyzer& ma : es.getInstrument().getMassAnalyzers())
      {
        using AT = MassAnalyzer::AnalyzerType;
        const AT at = ma.getType();
        if (at == AT::ORBITRAP) meta.analyzer_orbitrap = true;
        else if (at == AT::PAULIONTRAP || at == AT::RADIALEJECTIONLINEARIONTRAP || at == AT::AXIALEJECTIONLINEARIONTRAP ||
                 at == AT::IT || at == AT::LIT)
          meta.analyzer_iontrap = true;
      }
      for (const SourceFile& sf : es.getSourceFiles())
        if (!sf.getNativeIDTypeAccession().empty()) { meta.native_id_type = sf.getNativeIDTypeAccession(); break; }
      std::vector<FD::Row> rows = run_rows();
      const auto more = FD::digestRows(tc, protease_models, meta, digest_settings);
      rows.insert(rows.end(), more.begin(), more.end());
      // 1.13 digqual: the quality rows, after every 1.12 row.
      if (!digest_quality.empty())
      {
        const FD::Quality qual = FD::reportQuality(tc, protease_models, more, digest_quality, digest_settings);
        const auto qrows = FD::qualityRows(qual, FD::reportSettings(digest_settings, tc));
        rows.insert(rows.end(), qrows.begin(), qrows.end());
      }
      if (!FD::writeReport(FASTag::Outputs::stage(digest_out), rows))
      {
        OPENMS_LOG_ERROR << "Failed writing " << digest_out << "." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      std::string status;
      for (const FD::Row& r : more)
        if (r.section == "call" && (r.key == "model" || r.key == "reason")) status = r.key + " " + r.value;
      OPENMS_LOG_INFO << "Digest: " << tc.tags << " filtered tags, " << status << " -> " << digest_out << std::endl;
    }
    if (label_on)
    {
      std::vector<FD::Row> rows = run_rows();
      const auto more = FD::labelRows(tc, digest_settings);
      rows.insert(rows.end(), more.begin(), more.end());
      // ---- 1.12 D: label_call (#3a) ----
      // Appended after the 1.11 rows, which stay a byte prefix.
      const auto call = FD::labelCallRows(FD::labelCall(tc, digest_settings), tc, digest_settings);
      rows.insert(rows.end(), call.begin(), call.end());
      // ---- FASTAG_LABEL_FORMAT=5: the tag-end SILAC rows (format 2), then the MS1 pairs; after every 1.16 row ----
      if (digest_settings.label_format == 5)
      {
        const FD::Silac2Call c2 = FD::silac2Call(tc, digest_settings);
        const auto s2 = FD::silac2Rows(c2, tc, digest_settings);
        rows.insert(rows.end(), s2.begin(), s2.end());
        SP::Call c3 = (!s3_ms1_read || s3_head.ms1 == 0)
                          ? SP::noMs1(s3_head.ms1_source.empty() ? "no_ms1_spectra" : s3_head.ms1_source)
                          : SP::summarise(s3_ev, s3_settings, &c2);
        if (s3_ms1_read && s3_head.ms1 == 0) c3.ms1_source = s3_head.ms1_source;
        c3.queries = s3_head.queries;
        c3.no_charge = s3_head.no_charge;
        c3.format = digest_settings.label_format;
        c3.low_charge = s3_head.low_charge;
        c3.ms1 = s3_head.ms1;
        c3.ms1_im = s3_head.ms1_im;
        if (c3.ms1_source.empty()) c3.ms1_source = s3_head.ms1_source;
        const auto s3 = SP::rows(c3, s3_settings);
        rows.insert(rows.end(), s3.begin(), s3.end());
      }
      if (!FD::writeReport(FASTag::Outputs::stage(label_out), rows))
      {
        OPENMS_LOG_ERROR << "Failed writing " << label_out << "." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      OPENMS_LOG_INFO << "Labels: " << tc.tags << " filtered tags -> " << label_out << std::endl;
    }
  }

  // ---- 1.12 D: -alkylation_out (#3g); format 2 (feedback 202dbcf4): the
  // tag-only call, refined by the placements when there is a database ----
  const double alkt_tol_da = alkylation_shadow_on ? FASTag::AlkylationTags::edgeToleranceDa(len_params.front()) : 0.0;
  FASTag::AlkylationTags::ReportInfo alkt_info;
  if (alkylation_shadow_on)
  {
    alkt_info.tol_da = alkt_tol_da;
    alkt_info.tol_ppm = len_params.front().tol_ppm;
    alkt_info.resolved_below_mz = alkt_ctx.resolved_below_mz;
    alkt_info.dropped = alkt_dropped;
    alkt_info.alpha = alkt_alpha;
    for (int L : lengths) alkt_info.lengths += (alkt_info.lengths.empty() ? "" : ",") + std::to_string(L);
  }
  if (alkylation_on)
  {
    const FASTag::AlkylationTags::Tally& tt = run_acc.d.alkt;
    // Codex7 review n1: the tag call never names a form with an exact alias
    // (aliasGuard); the placements on a database can confirm it. With
    // the run-level alias budget (the default since 1.21.3; off with
    // -alkylation_alias_needs_database) replaces the guard (callBudget).
    const FASTag::AlkylationTags::Budget alk_budget = FASTag::AlkylationTags::aliasBudget(
        tt, alkt_ctx,
        getFlag_("alkylation_alias_needs_database") ? 0.0 : FASTag::AlkylationTags::ALIAS_BUDGET_KAPPA);
    FASTag::AlkylationTags::Gate alk_gate;
    const FASTag::Alkylation::Call tag_call = FASTag::AlkylationTags::immoniumGate(
        FASTag::AlkylationTags::callBudget(tt, alk_settings, alkt_ctx, alk_budget), tt, alkt_cands,
        getDoubleOption_("alkylation_immonium_gate"), &alk_gate);
    const FASTag::Alkylation::Call call = FASTag::Alkylation::combineCalls(tag_call, alk_place ? &alk_call : nullptr);
    std::vector<FD::Row> rows = FASTag::RunReport::runRows(run_meta, FASTag::RunReport::Emit::VERSIONED);
    if (alk_place)
    {
      FASTag::Alkylation::ReportInfo info;
      info.database = recon_db;
      info.database_source = alk_db_source;
      if (alk_shipped.entries > 0)
      {
        info.database_release = FASTag::Alkylation::shippedRelease(alk_shipped);
        info.min_tag_length = recon_min_len;
        info.longest_tag = max_len;
      }
      for (const auto& m : p.mods)
        if (!m.variable && m.residue == 'C') info.reagent_note += (info.reagent_note.empty() ? "" : "+") + m.name;
      for (FD::Row& r : FASTag::Alkylation::alkylationRows(run_acc.d.alk, alk_call, alk_settings, alk_forms, info))
        rows.push_back(std::move(r));
    }
    else
      for (FD::Row& r : FASTag::Alkylation::tagOnlyRunRows(alk_settings)) rows.push_back(std::move(r));
    for (FD::Row& r : FASTag::AlkylationTags::rows(tt, tag_call, alk_settings, alkt_cands, alkt_info,
                                                   alk_budget.on ? &alk_budget : nullptr, alk_gate.on ? &alk_gate : nullptr))
      rows.push_back(std::move(r));
    for (FD::Row& r : FASTag::Alkylation::callRows("alkylation_call", call, alk_settings, alk_forms,
                                                   call.source == "placement" ? "binned spectra" : "votes", true))
      rows.push_back(std::move(r));
    FASTag::PartFile alk_part(alkylation_out);
    if (!alk_part.begin() || !FD::writeReport(alk_part.writePath(), rows) || !alk_part.commit())
    {
      OPENMS_LOG_ERROR << "Failed writing " << alkylation_out
                       << (alk_part.error().empty() ? std::string() : ": " + alk_part.error()) << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    OPENMS_LOG_INFO << "Alkylation: " << tt.spectra << " of " << tt.spectra_tagged << " spectra vote from their tags"
                    << (alk_place ? ", " + std::to_string(run_acc.d.alk.spectra) + " have a single-Cys placement" : std::string())
                    << ", " << (call.called ? std::string("call ") + FASTag::Alkylation::className(call.cls)
                                            : "no_call " + call.reason +
                                                  (call.reason == FASTag::Alkylation::ALIAS_NEEDS_DATABASE
                                                       ? std::string(" (candidate ") + FASTag::Alkylation::className(call.cls) +
                                                             ", needs a protein database to confirm)"
                                                       : std::string()))
                    << " (" << call.source << ") -> " << alkylation_out << std::endl;
  }

  // ---- phase 10: species detection ---------------------------------------
  if (const std::optional<ExitCodes> rc = detectSpecies_(want_species, species_orient, species_both, species_call_on,
                                                         species_call_params, species_call_params_path, in, out,
                                                         lengths, length_opt, by_spec))
    return *rc;

  OPENMS_LOG_INFO << n_ms2 << " MS2 spectra, " << n_tags << " tags";
  if (filtering) OPENMS_LOG_INFO << " -> " << n_reported << " after filtering";
  OPENMS_LOG_INFO << std::endl;
  if (subsume_on) OPENMS_LOG_INFO << "Subsumed tags dropped: " << n_subsumed << std::endl;
  // 1.15.5 change B: stderr only (stdout's summary line is read by gates).
  if (itms_on_)
    std::cerr << "Tolerance by analyzer: " << n_ms2_itms.load() << " ion-trap MS2 tagged at " << itms_tol
              << " Da, " << n_ms2_other.load() << " other MS2 at " << p.frag_tol << (p.tol_ppm ? " ppm" : " Da")
              << std::endl;
  // 1.16: a run with spectra but nothing to tag must not pass for a run
  // without tags. Spectra that are MS2, or carry a precursor, yet none could
  // be tagged mean the MS/MS was not read (SCIEX MS Data Converter mzML read
  // as all MS1 before 1.16): refused after the run, exit 13, so (1.16.6)
  // main() keeps none of the outputs. With no sign of MS/MS at all the run is
  // MS1-only and FASTag only warns.
  const bool no_ms2_read = n_total > 0 && n_ms2 == 0 && n_untaggable_msn > 0;
  if (no_ms2_read)
    OPENMS_LOG_ERROR << "None of the " << n_total << " spectra of '" << in
                     << "' is an MS2 spectrum with peaks and a precursor, although " << n_untaggable_msn
                     << " of them are MS2 or carry a precursor: FASTag did not read the run's MS/MS spectra "
                        "(for example, MS levels it cannot find in the mzML), and the run keeps none of its "
                        "outputs. Rewriting the file with OpenMS FileConverter may help; please report it."
                     << std::endl;
  else if (n_total > 0 && n_ms2 == 0)
    OPENMS_LOG_WARN << "Warning: none of the " << n_total << " spectra of '" << in
                    << "' is an MS2 spectrum (no precursor either): an MS1-only run has nothing to tag, "
                       "and the outputs hold no tags." << std::endl;
  if (n_no_charge > 0 && hyp_on)
  {
    // 1.12 #6: the uncharged precursors were tagged under -unknown_charge.
    using FASTag::Hyp::ChargeSource;
    const FASTag::Hyp::SourceCounts& hc = run_acc.e.hyp;
    const auto sel_of = [&](ChargeSource s) { return hc.selected[static_cast<size_t>(s)]; };
    OPENMS_LOG_WARN << n_no_charge << " of " << n_ms2 << " MS2 spectra carry no precursor charge"
                    << (n_multi_charge > 0 ? " (" + std::to_string(n_multi_charge)
                                                 + " of them list several possible charges)"
                                           : std::string())
                    << "; under -unknown_charge " << getStringOption_("unknown_charge") << " their reports use "
                    << sel_of(ChargeSource::INFERRED) << " inferred, " << sel_of(ChargeSource::AMBIGUOUS)
                    << " ambiguous (better of two), " << sel_of(ChargeSource::POSSIBLE) << " listed, "
                    << sel_of(ChargeSource::ENUMERATED) << " enumerated and " << sel_of(ChargeSource::ASSUMED)
                    << " assumed (2+, or the lowest candidate when 2 is none) charges; " << hc.multi << " spectra were tagged under several "
                    << "hypotheses, with their E-values multiplied by the number tagged." << std::endl;
  }
  else if (n_no_charge > 0)
    OPENMS_LOG_WARN << n_no_charge << " of " << n_ms2 << " MS2 spectra carry no precursor "
                       "charge"
                    << (n_multi_charge > 0 ? " (" + std::to_string(n_multi_charge)
                                                 + " of them list several possible charges)"
                                           : std::string())
                    << " and were tagged as 2+: their peaks above the 2+ precursor "
                       "mass are dropped, and their nterm_mass flanks assume charge 2 (wrong "
                       "for a 3+ or higher precursor)." << std::endl;
  if (n_mz0 > 0)
    OPENMS_LOG_WARN << n_mz0 << " spectra have a selected ion m/z of 0 (or below 0, or not a number): "
                       "the converter wrote m/z 0 for precursors it had no m/z for. "
                    << n_mz0_target << " of them were tagged at their isolation window target m/z instead, "
                       "as if the selected ion m/z were missing (OpenMS MzMLFile keeps the 0)"
                    << (n_mz0 > n_mz0_target ? "; the other " + std::to_string(n_mz0 - n_mz0_target)
                                                   + " have no isolation target and yield no tags."
                                             : std::string("."))
                    << std::endl;
  // ---- 1.13: -check_header_charge summary and -check_header_out ----
  if (hdr_check_on)
  {
    using FASTag::Hyp::HeaderVerdict;
    using FASTag::Hyp::CallBasis;
    const auto v = [&](HeaderVerdict x) { return hdr_counts.verdict[static_cast<size_t>(x)]; };
    const auto by = [&](CallBasis b) { return hdr_counts.disagree_by[static_cast<size_t>(b)]; };
    const bool both = hyp_param.header_check == FASTag::Hyp::HeaderCheck::BOTH;
    std::string moves;
    for (int a = 1; a <= FASTag::Hyp::CHARGE_LIMIT; ++a)
      for (int b = 1; b <= FASTag::Hyp::CHARGE_LIMIT; ++b)
        if (hdr_counts.moves[a][b] > 0)
          moves += (moves.empty() ? "" : ", ") + std::to_string(a) + "+ -> " + std::to_string(b) + "+: "
                 + std::to_string(hdr_counts.moves[a][b]);
    std::ostringstream m;
    m << "Header charge check (-check_header_charge " << getStringOption_("check_header_charge") << "): "
      << hdr_counts.checked << " of " << n_ms2 << " MS2 spectra carry a precursor charge; " << v(HeaderVerdict::AGREE)
      << " agree with their charge evidence, " << v(HeaderVerdict::DISAGREE) << " disagree ("
      << by(CallBasis::MS1_ISOTOPE) << " by MS1 isotope spacing, " << by(CallBasis::COMPLEMENT) << " by complement pairs, "
      << by(CallBasis::ONE_PLUS) << " by the 1+ test" << (moves.empty() ? std::string() : "; " + moves) << "), "
      << v(HeaderVerdict::AMBIGUOUS) << " ambiguous and " << v(HeaderVerdict::NO_CALL) << " without evidence; "
      << (both ? std::to_string(hdr_counts.both) + " disagreeing spectra were tagged under both charges."
               : std::string("every spectrum was tagged at its header charge."));
    if (v(HeaderVerdict::DISAGREE) > 0) OPENMS_LOG_WARN << m.str() << std::endl;
    else OPENMS_LOG_INFO << m.str() << std::endl;
    if (!check_header_out.empty())
    {
      std::vector<const PerThread::HdrRow*> rows;
      for (const PerThread& pt : per_thread)
        for (const auto& r : pt.hdr_rows) rows.push_back(&r);
      std::sort(rows.begin(), rows.end(), [](const auto* a, const auto* b) { return a->index < b->index; });
      FASTag::PartFile part(check_header_out);
      std::ofstream os;
      if (!part.open(os))
      {
        OPENMS_LOG_ERROR << "Failed writing " << check_header_out << ": " << part.error() << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      std::string buf = "index\tnative_id\tprecursor_mz\theader_charge\tcall_charge\tcall_src\tbasis\trunner_up"
                        "\theader_excess\tcall_excess\theader_ruled_out\theader_peaks_above\tms1_charge\tms1_peaks\tflag_basis"
                        "\tflag_charge\tverdict\ttagged_charge\n";
      for (const auto* r : rows)
      {
        const auto& h = r->r;
        FASTag::appendNum(buf, r->index); buf += '\t';
        buf += r->native_id; buf += '\t';
        FASTag::appendNum(buf, r->mz, std::chars_format::fixed, 5); buf += '\t';
        FASTag::appendNum(buf, h.header); buf += '\t';
        FASTag::appendNum(buf, h.call.charge); buf += '\t';
        buf += FASTag::Hyp::sourceName(h.call.src); buf += '\t';
        buf += FASTag::Hyp::basisName(h.call.basis); buf += '\t';
        FASTag::appendNum(buf, h.call.runner_up); buf += '\t';
        FASTag::appendNum(buf, h.header_excess, std::chars_format::fixed, 3); buf += '\t';
        FASTag::appendNum(buf, h.call_excess, std::chars_format::fixed, 3); buf += '\t';
        buf += h.header_ruled_out ? '1' : '0'; buf += '\t';
        FASTag::appendNum(buf, h.header_peaks_above); buf += '\t';
        FASTag::appendNum(buf, h.ms1_charge); buf += '\t';
        FASTag::appendNum(buf, h.ms1_peaks); buf += '\t';
        buf += FASTag::Hyp::basisName(h.flag_basis); buf += '\t';
        FASTag::appendNum(buf, h.flag_charge); buf += '\t';
        buf += FASTag::Hyp::verdictName(h.verdict); buf += '\t';
        // Under both, a flagged spectrum's two charges, ascending.
        const int z = both ? h.replacement() : h.header;
        if (z >= 1 && z <= FASTag::Hyp::CHARGE_LIMIT && z != h.header)
        {
          FASTag::appendNum(buf, std::min(z, h.header)); buf += ',';
          FASTag::appendNum(buf, std::max(z, h.header));
        }
        else FASTag::appendNum(buf, h.header);
        buf += '\n';
      }
      os << buf;
      os.close();
      if (os.fail() || !part.commit())
      {
        OPENMS_LOG_ERROR << "Failed writing " << check_header_out
                         << (part.error().empty() ? std::string() : ": " + part.error()) << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      OPENMS_LOG_INFO << "Header charge check: " << rows.size() << " rows -> " << check_header_out << std::endl;
    }
  }
  // ---- 1.12 E: end-of-run warnings ----
  // #15 phase A: under -ion_series by tagging reads b/y ions; warn (stderr)
  // when more than 1% of the MS2 spectra are electron or hybrid activated.
  // Phase B: under auto and cz, one INFO line with the spectra per series
  // (stderr), and a warning for what the mode reads as the other series.
  {
    namespace IS = FASTag::IonSeries;
    const IS::ActivationCounts& act = run_acc.e.activation;
    if (ion_mode == IS::Mode::BY)
    {
      if (act.warnUnderBy()) OPENMS_LOG_WARN << IS::byModeWarning(act) << std::endl;
    }
    else
    {
      std::cerr << IS::seriesInfo(ion_mode, run_acc.e.series, act, hybrid_both) << std::endl;
      // 1.13 item 10: under -ion_series_hybrid both the hybrid spectra are
      // read as both series, so the 1.12 hybrid WARN does not apply.
      if (ion_mode == IS::Mode::AUTO && !hybrid_both && IS::warnHybridUnderAuto(act))
        OPENMS_LOG_WARN << IS::hybridAutoWarning(act) << std::endl;
      if (ion_mode == IS::Mode::CZ && IS::warnCollisionalUnderCz(act))
        OPENMS_LOG_WARN << IS::collisionalCzWarning(act) << std::endl;
    }
    if (species_cz_excluded > 0) OPENMS_LOG_WARN << IS::speciesExcludedWarning(species_cz_excluded) << std::endl;
    if (run_acc.e.series.auto_by_no_column > 0)
      OPENMS_LOG_WARN << IS::autoNoColumnWarning(run_acc.e.series.auto_by_no_column) << std::endl;
  }

  // ---- phase 11: filter summary and -out_spectra writing ----------------

  // Report matches beside the number expected by chance, so a count is never
  // mistaken for signal: below the derived floor the filter passes almost
  // everything.
  if (filtering && !by_len.empty())
  {
    char line[160];
    std::snprintf(line, sizeof line, "%5s %12s %12s %12s %10s",
                  "len", "tags", "matched", "by chance", "enrichment");
    OPENMS_LOG_INFO << line << std::endl;
    for (const auto& kv : by_len)
    {
      const size_t seen = kv.second.first, hit = kv.second.second;
      if (seen == 0) continue;
      const double expect = filt.chanceRate(kv.first) * static_cast<double>(seen);
      // Only a length that actually matched something can be uninformative;
      // zero matches is simply no evidence either way.
      const char* note = "";
      if (hit > 0 && static_cast<double>(hit) <= 2.0 * expect) note = "  <- at chance";
      char enr[24] = "-";
      if (hit > 0) std::snprintf(enr, sizeof enr, "%.1fx",
                                 expect > 0 ? hit / expect : 999.0);
      std::snprintf(line, sizeof line, "%5d %12zu %12zu %12zu %10s%s",
                    kv.first, seen, hit, static_cast<size_t>(expect + 0.5), enr, note);
      OPENMS_LOG_INFO << line << std::endl;
    }
  }

  if (want_out)
  {
    if (kept_idx.empty())
    {
      // 1.16.6: a failed run keeps none of its outputs and leaves the
      // earlier files, one at this path included (before, it was removed
      // and the other outputs kept).
      OPENMS_LOG_ERROR << "No spectrum carried a reported tag; not writing " << out_spectra << std::endl;
      return UNEXPECTED_RESULT;
    }
    // An MGF input names itself as the source file (MgfReader::settings());
    // give it the SHA-1 FileConverter writes for it, at the cost of one more
    // read of the file.
    if (mgf_in && !kept.getExperimentalSettings().getSourceFiles().empty())
    {
      try
      {
        kept.getExperimentalSettings().getSourceFiles()[0].setChecksum(FileHandler::computeFileHash(in),
                                                                       SourceFile::ChecksumType::SHA1);
      }
      catch (const Exception::BaseException& e)
      {
        OPENMS_LOG_WARN << "-out_spectra: no SHA-1 for " << in << " (" << e.what() << ")." << std::endl;
      }
    }
    // The kept spectra, in input order, to @p sink: re-read one at a time
    // from an mzML input, or in one more pass over an mzPeak archive.
    // Per-spectrum sourceFile/dataProcessing references are cleared so the
    // run-level metadata cannot dangle.
    const auto prepare = [](MSSpectrum& sp)
    {
      sp.setSourceFile(SourceFile());
      sp.setDataProcessing({});
      FASTag::useSelectedIonTarget(sp);
    };
    const auto each_kept = [&](const std::function<void(MSSpectrum&)>& sink)
    {
      const auto clean = [&](MSSpectrum& sp)
      {
        prepare(sp);
        sink(sp);
      };
      if (mzpeak_in)
      {
        mzs->read(mzpeak_decode_threads, kept_idx, clean, pick_mzpeak);
        return;
      }
      for (const Size i : kept_idx)
      {
        MSSpectrum sp = read_spectrum(i);
        clean(sp);
      }
    };
    if (mzpeak_out)
    {
#ifndef FASTAG_HAVE_MZPEAK_STORE_STREAMING
      // Older OpenMS requires a complete experiment.
      PeakMap out_map;
      out_map.getExperimentalSettings() = kept.getExperimentalSettings();
      each_kept([&out_map](MSSpectrum& sp) { out_map.addSpectrum(std::move(sp)); });
      size_t with_im = 0;
      for (const MSSpectrum& sp : out_map) with_im += sp.containsIMData();
      if (with_im > 0)
      {
        OPENMS_LOG_ERROR << "Not writing " << out_spectra << ": " << with_im
                         << " of the spectra to write have an ion mobility per peak, which "
                            "mzPeak output cannot store yet. Write -out_spectra as .mzML instead."
                         << std::endl;
        return INCOMPATIBLE_INPUT_DATA;
      }
#endif
      // OpenMS builds the archive as <file>.tmp-<unique> and
      // renames it: in a temporary folder of its own, so that a signal or a
      // failure leaves at most that hidden folder (removed with the run's
      // temporaries) and the rename lands inside it. An archive cannot go to
      // a device or another non-regular file.
      const std::filesystem::path sp(out_spectra);
      const std::string sp_dir = sp.parent_path().empty() ? std::string(".") : sp.parent_path().string();
      const std::string sp_folder = FASTag::Outputs::stageInFolder(sp_dir, sp.filename().string());
      if (sp_folder == sp_dir)
      {
        OPENMS_LOG_ERROR << "Failed writing " << out_spectra << ": an mzPeak -out_spectra must be a regular file in "
                         << "an existing folder." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      const std::string spectra_dest = (std::filesystem::path(sp_folder) / sp.filename()).string();
#ifdef FASTAG_HAVE_MZPEAK_STORE_STREAMING
      std::exception_ptr input_error;
      bool refused_im = false;
      // Preserve the selected mzPeak reader and its centroiding policy. Other
      // inputs are already indexable, so pull them on the writer thread.
      std::optional<FASTag::SpectrumPull> source;
      if (mzpeak_in) source.emplace(each_kept);
      auto index = kept_idx.begin();
      MSSpectrum current;
      const auto next = [&]() -> const MSSpectrum*
      {
        try
        {
          const MSSpectrum* spectrum = nullptr;
          if (source) spectrum = source->next();
          else if (index != kept_idx.end())
          {
            current = read_spectrum(*index++);
            prepare(current);
            spectrum = &current;
          }
          if (spectrum && spectrum->containsIMData())
          {
            refused_im = true;
            throw std::runtime_error("per-peak ion mobility");
          }
          return spectrum;
        }
        catch (...)
        {
          // OpenMS may wrap callback exceptions as file creation failures.
          input_error = std::current_exception();
          throw;
        }
      };
#endif
      try
      {
#ifdef FASTAG_HAVE_MZPEAK_STORE_STREAMING
        MzPeakFile().storeStreaming(spectra_dest, kept.getExperimentalSettings(), next);
#else
        MzPeakFile().store(spectra_dest, out_map);
#endif
      }
      catch (const std::exception& e)
      {
#ifdef FASTAG_HAVE_MZPEAK_STORE_STREAMING
        if (refused_im) return refuse_im();
        if (input_error) std::rethrow_exception(input_error);
#endif
        OPENMS_LOG_ERROR << "Failed writing " << out_spectra << ": " << e.what() << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      // 1.18: the run's mzQC (-qc_out <name>.mzQC) as the member run.mzQC of
      // the archive just written (still staged; src/MzPeakEmbed.h).
      if (!qc_mzqc_doc.empty())
      {
        if (!FASTag::MzPeakEmbed::available())
        {
          // kimi #210 r1: an archive without the requested member must not be committed as if complete.
          OPENMS_LOG_ERROR << "Cannot embed the mzQC in " << out_spectra << ": this build has no ZIP library (libzip). "
                           << "Write the mzQC on its own (leave out -out_spectra or name it .mzML)." << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        if (const std::string why = FASTag::MzPeakEmbed::addMember(spectra_dest, "run.mzQC", qc_mzqc_doc,
                                                                        "MS:1003160", "mzQC format");
                 !why.empty())
        {
          OPENMS_LOG_ERROR << "Failed embedding the mzQC in " << out_spectra << ": " << why << std::endl;
          return CANNOT_WRITE_OUTPUT_FILE;
        }
        else
          OPENMS_LOG_INFO << "Embedded the mzQC as run.mzQC in " << out_spectra << std::endl;
      }
      OPENMS_LOG_INFO << "Wrote " << kept_idx.size() << " spectra to " << out_spectra << std::endl;
    }
    else
    {
      // The consumer never checks its stream: no staged file, no write.
      const std::string spectra_dest = FASTag::Outputs::stage(out_spectra);
      if (spectra_dest.empty())
      {
        OPENMS_LOG_ERROR << "Failed writing " << out_spectra << " (truncated or unwritable)." << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      {
        // Scoped: the destructor writes footer + index. The count is known
        // exactly BEFORE the first consume, where the header bakes it in.
        // The header is built from the run-level settings alone; the
        // FILTERING processing step is declared for every spectrum.
        PlainMSDataWritingConsumer consumer(spectra_dest);
        consumer.setExperimentalSettings(kept.getExperimentalSettings());
        consumer.setExpectedSize(kept_idx.size(), 0);
        consumer.addDataProcessing(outSpectraProcessingInfo_());
        each_kept([&consumer](MSSpectrum& sp) { consumer.consumeSpectrum(sp); });
      }
      // The consumer never checks its stream; verify the artifact instead.
      std::ifstream chk(spectra_dest.c_str(), std::ios::ate | std::ios::binary);
      bool ok = chk.good() && chk.tellg() > 0;
      if (ok)
      {
        const auto sz = chk.tellg();
        const std::streamoff back = std::min<std::streamoff>(sz, 256);
        chk.seekg(-back, std::ios::end);
        std::string tail(static_cast<size_t>(back), '\0');
        chk.read(&tail[0], back);
        ok = tail.find("</indexedmzML>") != std::string::npos;
      }
      if (!ok)
      {
        OPENMS_LOG_ERROR << "Failed writing " << out_spectra << " (truncated or unwritable)."
                         << std::endl;
        return CANNOT_WRITE_OUTPUT_FILE;
      }
      OPENMS_LOG_INFO << "Wrote " << kept_idx.size() << " spectra to " << out_spectra
                      << " (two-pass, O(1) memory)" << std::endl;
    }
  }
  // 1.20.1 (G14): -params_out, the parameters in force (opt-in; the tag
  // table itself keeps its 1.20.0 bytes).
  if (const std::string params_out = getStringOption_("params_out"); !params_out.empty())
  {
    const std::string dest = FASTag::Outputs::stage(params_out);
    if (dest.empty() || !writeParamsOut_(dest))
    {
      OPENMS_LOG_ERROR << "Failed writing " << params_out << "." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    OPENMS_LOG_INFO << "Wrote the parameters in force to " << params_out << std::endl;
  }
  // Completion, emitted once everything the run promised has actually been
  // written: tags, species report and -out_spectra. total is the LARGER of the
  // announced and counted spectra, so it never shrinks.
  if (emit_progress)
  {
    const long long dd = progress_done.load();
    const long long tt = std::max(dd, progress_total);
    std::cerr << "FASTAG_PROGRESS done=" << tt << " total=" << tt << std::endl;
  }

  g_t_main_end = std::chrono::steady_clock::now();
  step_("post_rest", t_step);
  if (std::getenv("FASTAG_TIMING"))
  {
    std::cerr << "FASTAG_TIMING_STEPS";
    for (const auto& [name, secs] : g_steps) std::cerr << ' ' << name << '=' << secs;
    std::cerr << std::endl;
    // How often the archive was opened and how many of those passes decoded
    // peaks (test/mzpeak_passes_test.sh holds them to the expected counts).
    if (mzpeak_in)
    {
      const FASTag::MzPeakPasses passes = FASTag::mzPeakPasses();
      std::cerr << "FASTAG_MZPEAK opens=" << passes.opens << " peak_passes=" << passes.peak_passes << std::endl;
      std::cerr << "FASTAG_MZPEAK_MS1 with_peaks=" << passes.ms1_with_peaks << std::endl;
      std::cerr << "FASTAG_MZPEAK_PATH " << (mzs ? mzs->name() : "none") << std::endl;
    }
  }
  // 1.16.6: the exit codes below fail the run, so main() keeps none of its
  // outputs and the earlier files stay (before, they were replaced).
  // #5: a confidently non-tryptic run withheld the FASTA or the
  // configuration it was asked for (a shortlist-only run is not refused).
  if (handoff_refused) return ILLEGAL_PARAMETERS;
  // 1.14: the reduced FASTA would have held no protein and was not written.
  if (empty_database) return UNEXPECTED_RESULT;
  // #11B: -census_ids named mostly foreign spectra; the census was withheld.
  if (census_ids_refused) return INCOMPATIBLE_INPUT_DATA;
  // 1.16: spectra with MS/MS signs, but no MS2 could be tagged.
  if (no_ms2_read) return UNEXPECTED_RESULT;
  return EXECUTION_OK;
}

namespace
{
// ---------------------------------------------------------------------------
// -write_ctd / -write_cwl / -write_json
// ---------------------------------------------------------------------------
// TOPPBase writes the descriptors from OpenMS's own ParamCTDFile / ParamCWLFile
// over getDefaultParameters_(); FASTag composes no XML of its own, so the
// descriptor cannot drift from the parameter contract.
//
// KNOWN LIMITATION, upstream: ParamCTDFile renders float bounds with
// std::to_string, i.e. six decimals, so -fragment_tolerance's minimum of 1e-9
// appears in the CTD as restrictions="0.000000:" while the INI writer prints
// "1.0e-09:". The emitted bound is therefore too permissive: a workflow system
// will accept -fragment_tolerance 0 and FASTag will refuse it at run time with
// a clear message.

/// Which of TOPPBase's descriptor branches this command line will actually
/// take, mirroring TOPPBase::main's own precedence:
/// write_ini wins over everything, then ctd, then the two cwl spellings, then
/// the two json spellings. Whichever comes first returns before the rest run.
enum class DescriptorRequest
{
  NONE,
  INI,
  CTD,
  CWL_OR_JSON
};

DescriptorRequest requestedDescriptor(int argc, const char** argv)
{
  // TOPPBase::parseCommandLine_ matches option tokens by exact string ("-" +
  // registered name), so "--write_ctd",
  // "-write_ctd=DIR" and abbreviations are unknown options to it too; a literal
  // comparison here recognises exactly what it recognises. Options supplied
  // through -ini cannot reach these branches either -- the dispatch reads
  // param_cmdline_, before any INI is loaded.
  auto given = [argc, argv](const char* opt) {
    for (int i = 1; i < argc; ++i)
    {
      if (std::strcmp(argv[i], opt) == 0) return true;
    }
    return false;
  };
  if (given("-write_ini")) return DescriptorRequest::INI;
  if (given("-write_ctd")) return DescriptorRequest::CTD;
  if (given("-write_nested_cwl") || given("-write_cwl") || given("-write_nested_json") || given("-write_json"))
  {
    return DescriptorRequest::CWL_OR_JSON;
  }
  return DescriptorRequest::NONE;
}

} // namespace

int main(int argc, const char** argv)
{
  // OpenMS asks its REST server whether a newer OPENMS exists. For a tool that
  // is not OpenMS the answer is not actionable, and when the request fails --
  // offline, behind a proxy, or sandboxed inside an .app -- Qt prints
  // "QIODevice::read (QNetworkReplyHttpImpl): device not open" to stderr, which
  // reads like a FASTag error and was reported as one.
  //
  // Set only if the user has NOT: exporting it yourself still wins, in both
  // directions, so the check can be turned back on.
#ifdef _WIN32
  size_t sz = 0;
  if (getenv_s(&sz, nullptr, 0, "OPENMS_DISABLE_UPDATE_CHECK") != 0 || sz == 0)
    _putenv_s("OPENMS_DISABLE_UPDATE_CHECK", "ON");
#else
  ::setenv("OPENMS_DISABLE_UPDATE_CHECK", "ON", 0);
#endif
  // Thermo .raw: the .NET runtime the release bundles ship beside the
  // executable, unless the user's DOTNET_ROOT names another (1.15.2).
  FASTag::Thermo::useBundledRuntime();
#ifdef FASTAG_MIMALLOC
  // Which heap this process allocates from. The redirection has to cover the
  // DLLs (libxml2, OpenMS), so it is only real when mimalloc-redirect.dll
  // loaded and patched the CRT; MIMALLOC_DISABLE_REDIRECT=1 switches it off.
  // test/mimalloc_redirect_test.sh and the Windows bundle check read this.
  if (std::getenv("FASTAG_TIMING"))
    std::cerr << "FASTAG_ALLOC allocator=mimalloc version=" << mi_version()
              << " redirected=" << (mi_is_redirected() ? 1 : 0) << std::endl;
#endif
  // -threads defaults to 0 (half the cores; see main_). TOPPBase registers
  // that option itself, with default 1, AFTER registerOptionsAndFlags_ and
  // offers no hook to change it, so the default is applied here, to argv,
  // before TOPPBase parses it. Left alone when the user passes -threads, and
  // when they pass -ini: the command line outranks the INI, so an injected
  // value would silently override a threads= line in the file.
  std::vector<const char*> args(argv, argv + argc);
  bool explicit_threads = false;
  bool help = false;
  for (int i = 1; i < argc; ++i)
  {
    if (std::strcmp(argv[i], "-threads") == 0 || std::strcmp(argv[i], "-ini") == 0) explicit_threads = true;
    if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "--helphelp") == 0) help = true;
    // -name and --name (TOPPBase takes both) are the same option given.
    if (argv[i][0] == '-') g_cli_options.insert(argv[i] + (argv[i][1] == '-' ? 2 : 1));
  }
  // ...and not for a bare `FASTag` either: with no arguments TOPPBase prints
  // the usage, and an injected pair would turn that into "in and out are
  // required".
  if (!explicit_threads && argc > 1)
  {
    args.push_back("-threads");
    args.push_back("0");
  }
  // --version / -version: the version line alone (TOPPBase has no such flag;
  // its --help prints the same text after "Version:"), with the notice of
  // every component whose licence asks for one in the About text.
  if (argc == 2 && (std::strcmp(argv[1], "--version") == 0 || std::strcmp(argv[1], "-version") == 0))
  {
    std::cout << "FASTag " FASTAG_VERSION " (OpenMS " << VersionInfo::getVersion() << ")\n";
    if (FASTag::Thermo::supported())
      std::cout << "Thermo .raw input: " << FASTag::Thermo::copyrightNotice() << "\n";
    return TOPPBase::EXECUTION_OK;
  }
  // 1.21: a removed option name or value (data/cli/removed-options.tsv) on
  // the command line or in the -ini file stops the run here, before
  // TOPPBase's parse (which has no hook and would only say "unknown"), with
  // exit code 6 and a message naming the replacement. Every one is listed,
  // so that a saved INI is fixed in one pass.
  // 1.21.3 (owner 2026-12-07): a row with ini_at_default "ignore" (-alkylation_alias_budget) is not refused in an
  // XML -ini file when the item holds the option's old default: a warning, and TOPPBase reads a temporary copy
  // of the file without that item (it stops on any name it does not know). The user's file is not changed.
  struct TempIni
  {
    std::string path;
    ~TempIni()
    {
      std::error_code ec;
      if (!path.empty()) std::filesystem::remove(path, ec);
    }
  } temp_ini;
  std::string filtered_ini;  // the copy's text (kept: a run read again reads the copy again, below)
  // Fills the new file @p f at @p p (opened "wbx") with the copy, readable by the user only, and closes it.
  const auto fill_ini_copy = [&](std::FILE* f, const std::filesystem::path& p) {
    std::error_code ec;
    std::filesystem::permissions(p, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
    const bool ok = std::fwrite(filtered_ini.data(), 1, filtered_ini.size(), f) == filtered_ini.size();
    return std::fclose(f) == 0 && ok;
  };
  {
    std::vector<std::string> messages;
    std::vector<std::string> warnings;
    try
    {
      FASTag::Removed::check(std::vector<std::string>(argv + 1, argv + argc), messages, warnings, filtered_ini);
    }
    catch (const std::exception& e)
    {
      std::cerr << "Error: " << e.what() << std::endl;
      return TOPPBase::INTERNAL_ERROR;
    }
    if (!messages.empty())
    {
      for (const std::string& m : messages) std::cerr << "Error: " << m << std::endl;
      std::cerr << "Error: " << messages.size() << (messages.size() == 1 ? " option was" : " options were")
                << " removed; see the CHANGELOG, \"Removed\". Nothing was run." << std::endl;
      return TOPPBase::ILLEGAL_PARAMETERS;
    }
    for (const std::string& w : warnings) std::cerr << "Warning: " << w << std::endl;
    if (!filtered_ini.empty())
    {
      // The last -ini is the one TOPPBase reads (and the one check() read).
      size_t at = 0;
      for (size_t i = 1; i + 1 < args.size(); ++i)
        if (std::strcmp(args[i], "-ini") == 0 || std::strcmp(args[i], "--ini") == 0) at = i + 1;
      // A new file (exclusive create: never an existing one), readable by the user only, with the original's
      // extension (TOPPBase picks the parser by it).
      std::error_code ec;
      const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
      std::random_device rd;
      std::filesystem::path tmp;
      std::FILE* f = nullptr;
      for (int attempt = 0; !ec && at != 0 && !f && attempt < 16; ++attempt)
      {
        tmp = dir / ("FASTag-ini-" + std::to_string(rd()) + "-" + std::to_string(rd()) +
                     std::filesystem::path(args[at]).extension().string());
        f = std::fopen(tmp.string().c_str(), "wbx");
      }
      bool ok = f != nullptr;
      if (f)
      {
        temp_ini.path = tmp.string();
        ok = fill_ini_copy(f, tmp);
      }
      if (!ok)
      {
        std::cerr << "Error: cannot write a copy of the -ini file without its ignored items to " << dir.string()
                  << std::endl;
        return TOPPBase::CANNOT_WRITE_OUTPUT_FILE;
      }
      g_temp_ini = temp_ini.path;
      args[at] = temp_ini.path.c_str();
    }
  }
  const DescriptorRequest descriptor = requestedDescriptor(argc, argv);
  const bool want_descriptor =
      !help && (descriptor == DescriptorRequest::CTD || descriptor == DescriptorRequest::CWL_OR_JSON);

#ifndef ENABLE_TDL
  // ENABLE_TDL is a PUBLIC compile definition on OpenMS's exported CMake target
  // (src/openms/CMakeLists.txt), so it reaches this file exactly when the
  // OpenMS being linked can write CWL/JSON at all -- bioconda 3.5.0 has it on,
  // a default develop build has it off. Refuse here rather than letting
  // ParamCWLFile::store() open (and therefore TRUNCATE) the target file before
  // throwing a std::runtime_error from a depth TOPPBase does not catch: that
  // would replace an existing, good descriptor with an empty one.
  if (want_descriptor && descriptor == DescriptorRequest::CWL_OR_JSON)
  {
    std::cerr << "FASTag: -write_cwl and -write_json need an OpenMS built with ENABLE_TDL=ON;\n"
                 "        the OpenMS this binary links has it off. Use -write_ctd instead."
              << std::endl;
    return TOPPBase::UNKNOWN_ERROR;
  }
#endif

  // 1.16.6: every file the run writes goes to a temporary file beside it
  // and is renamed onto its name only when the run has succeeded
  // (FASTag::Outputs, OutputGuard.h). TOPPBase writes -write_ini and the
  // tool descriptions itself: they are pointed at a temporary file (for a
  // description, a temporary folder holding FASTag<ext>) here, and renamed
  // with the others.
  FASTag::Outputs::start();
  // Windows: the app's Cancel names an event to set instead of a SIGTERM
  // (#173); nothing elsewhere.
  FASTag::Outputs::watchStopRequest();
  std::vector<std::string> staged_args;  // owns the rewritten values
  staged_args.reserve(args.size());
  // Each is a file in a temporary folder of its own, so that one TOPPBase
  // does not write (--help, a repeated option: only the last one counts) is
  // not committed. A description option without a value writes to the
  // current folder: "." is put in. A value that starts with '-' and a digit
  // is a value (TOPPBase reads it as one), any other '-' word the next option.
  // TOPPBase's rule (parseCommandLine_): an option is '-' or '--' followed
  // by a letter; anything else ("-", "-1", "-_x.ini") is a value.
  const auto is_option = [](const char* a) {
    const auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; };
    return a[0] == '-' && (letter(a[1]) || (a[1] == '-' && letter(a[2])));
  };
  staged_args.reserve(2 * args.size());
  std::vector<const char*> rewritten{args.front()};
  bool writes_export = false;  // a -write_ini or description option (TOPPBase writes it)
  for (size_t i = 1; i < args.size(); ++i)
  {
    const std::string opt = args[i];
    rewritten.push_back(args[i]);
    const char* ext = opt == "-write_ini" ? ""
                      : opt == "-write_ctd" ? ".ctd"
                      : (opt == "-write_cwl" || opt == "-write_nested_cwl") ? ".cwl"
                      : (opt == "-write_json" || opt == "-write_nested_json") ? ".json"
                                                                              : nullptr;
    if (!ext) continue;
    writes_export = true;
    const bool has_value = i + 1 < args.size() && !is_option(args[i + 1]);
    const std::string v = has_value ? std::string(args[i + 1]) : std::string();
    if (has_value) ++i;
    if (opt == "-write_ini")
    {
      // "" fails TOPPBase's own check; "-" is stdout to OpenMS's INI writer.
      if (v.empty() || v == "-")
      {
        if (has_value) rewritten.push_back(args[i]);
        continue;
      }
      const std::filesystem::path p(v);
      const std::string dir = p.parent_path().empty() ? std::string(".") : p.parent_path().string();
      const std::string folder = FASTag::Outputs::stageInFolder(dir, p.filename().string());
      staged_args.push_back(folder == dir ? v : (std::filesystem::path(folder) / p.filename()).string());
    }
    else
    {
      // A folder that cannot be staged is given as a path that does not
      // exist (stageInFolder): TOPPBase fails only if it uses the option.
      const std::string d = v.empty() ? std::string(".") : v;
      staged_args.push_back(FASTag::Outputs::stageInFolder(d, std::string("FASTag") + ext));
    }
    // A rewritten path TOPPBase would read as an option (a relative link
    // target "-archive/…") is spelled "./-archive/…".
    if (staged_args.back().size() > 1 && staged_args.back()[0] == '-' && staged_args.back() != v)
      staged_args.back() = "./" + staged_args.back();
    rewritten.push_back(staged_args.back().c_str());
  }
  args = rewritten;

  TOPPBase::ExitCodes rc;
  // A -write_ini or tool description export: TOPPBase checks its path itself (File::writable, not through
  // TOPPFASTag's getters), so the whole export is one held option read (Windows: a stop request waits for it).
  std::optional<FASTag::Outputs::OptionRead> export_read;
  if (writes_export) export_read.emplace("-write_ini");
  // TOPPBase::main catches OpenMS's own exceptions only. Anything else -- a
  // standard library error from a reader, bad_alloc -- would reach
  // std::terminate: an abort, no exit code, the message buried in a runtime
  // banner.
  //
  // 1.24.x: a gzip mzML read while its index pass ran that did not read what
  // the reader of the complete file reads (main_() says so) is run again,
  // without the overlap; nothing of the first run is kept, nor its "FASTag
  // took ..." line on stdout (g_gz_rerun_untimed).
  for (;;)
  {
    TOPPFASTag tool;
    try
    {
      rc = tool.main(static_cast<int>(args.size()), args.data());
    }
    catch (const std::exception& e)
    {
      std::cerr << (want_descriptor ? "FASTag: tool description export failed: " : "Error: ") << e.what()
                << std::endl;
      rc = TOPPBase::UNKNOWN_ERROR;
    }
    g_gz_rerun_untimed.reset();
    if (!g_gz_live_rerun.exchange(false)) break;
    FASTag::Outputs::discard();
    g_gz_live_off.store(true);
    g_steps.clear();
    FASTag::Outputs::start();
    // run_() removed the -ini copy once TOPPBase had read it: written again (the same name) for this reading.
    if (!temp_ini.path.empty())
    {
      std::FILE* f = std::fopen(temp_ini.path.c_str(), "wbx");
      if (!f || !fill_ini_copy(f, temp_ini.path))
      {
        std::cerr << "Error: cannot write a copy of the -ini file without its ignored items to " << temp_ini.path
                  << std::endl;
        rc = TOPPBase::CANNOT_WRITE_OUTPUT_FILE;
        break;
      }
    }
  }
  export_read.reset();
  // The outputs: renamed onto their names when the run succeeded (exit
  // code 0); after any other exit code their temporary files are removed
  // and the files an earlier run left stay as they were.
  if (rc == TOPPBase::EXECUTION_OK)
  {
    // Test hook (test/atomic_outputs_cli_test.sh, with FASTAG_TEST_HOOKS=1):
    // wait here, every output staged, for the test's signal.
    const char* hooks = std::getenv("FASTAG_TEST_HOOKS");
    const char* hold = hooks && std::strcmp(hooks, "1") == 0 ? std::getenv("FASTAG_TEST_HOLD_BEFORE_COMMIT") : nullptr;
    if (hold)
    {
      std::cerr << "FASTAG_TEST hold_before_commit" << std::endl;
      std::this_thread::sleep_for(std::chrono::seconds(std::atoi(hold)));
    }
    std::string err;
    bool committed = false;
    try
    {
      committed = FASTag::Outputs::commit(err);
    }
    catch (const std::exception& e)
    {
      err = e.what();
    }
    if (!committed)
    {
      std::cerr << "Error: " << err << std::endl;
      FASTag::Outputs::discard();
      rc = TOPPBase::CANNOT_WRITE_OUTPUT_FILE;
    }
  }
  else
    FASTag::Outputs::discard();
  // What the run's own FASTAG_TIMING line cannot see: destroying main_()'s
  // state and TOPPBase's epilogue. Wall time past since_program_start is the
  // loader, the libraries' static initialisers, and the kernel's exit.
  if (std::getenv("FASTAG_TIMING") && g_t_main_end.time_since_epoch().count() != 0)
  {
    const auto now = std::chrono::steady_clock::now();
    std::cerr << "FASTAG_TIMING teardown=" << std::chrono::duration<double>(now - g_t_main_end).count()
              << " since_program_start=" << std::chrono::duration<double>(now - g_t_program).count()
              << std::endl;
  }
  // The same missing hook leaves --help printing TOPPBase's own -threads line,
  // "(0 = all available cores) (default: '1')" -- wrong for FASTag on both
  // counts and not editable from a tool: printUsage_ is not virtual, and it
  // wraps at the console width, so patching the captured text would be
  // fragile. TOPPBase prints help to stderr and returns EXECUTION_OK, so the
  // correction follows on the same stream, and only when help was really
  // printed (a bad value next to --help dumps the usage with
  // ILLEGAL_PARAMETERS instead). Nothing parses this: the GUI manifest comes
  // from -write_ini, and the GUI's probe and CI look for "Version:" only.
  if (help && rc == TOPPBase::EXECUTION_OK && FASTag::Thermo::supported())
    std::cerr << "This build reads Thermo .raw files with Thermo's RawFileReader:\n  "
              << FASTag::Thermo::copyrightNotice() << "\n";
  // Windows: a run stopped on request ends as one ended by SIGTERM does
  // elsewhere (the watcher ends the process with this code too; whichever
  // comes first). A run that committed before the request succeeded.
  if (rc != TOPPBase::EXECUTION_OK && FASTag::Outputs::stopRequested()) return FASTag::Outputs::STOP_EXIT_CODE;
  if (help && rc == TOPPBase::EXECUTION_OK)
  {
    std::cerr << "Note: in FASTag, -threads defaults to 0 = half the logical cores (at least 1);\n"
                 "      the -threads line above is OpenMS's and shows OpenMS's own default.\n"
                 "      With -ini, the file's threads value applies (1 if it has none) unless\n"
                 "      -threads is also given on the command line.\n"
              << std::endl;
  }
  return rc;
}
