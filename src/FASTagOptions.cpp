// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
//
// --------------------------------------------------------------------------
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
// --------------------------------------------------------------------------

// TOPPFASTag: option registration, removed options and option queries.

#include "FASTagTool.h"

#include <OpenMS/FORMAT/ParamXMLFile.h>

using namespace OpenMS;

bool TOPPFASTag::isRemovedOption_(const std::string& name)
{
  for (const RemovedOption& r : REMOVED_OPTIONS)
    if (name == r.name) return true;
  return false;
}

bool TOPPFASTag::isRemovedValue_(const std::string& name) const
{
  for (const RemovedValue& r : REMOVED_VALUES)
    if (name == r.option && getStringOption_(name) == r.value) return true;
  return false;
}

std::string TOPPFASTag::stringOption_(const std::string& name) const
{
  return isRemovedValue_(name) ? static_cast<std::string>(findEntry_(name).default_value) : getStringOption_(name);
}

void TOPPFASTag::warnRemoved_() const
{
  for (const RemovedOption& r : REMOVED_OPTIONS)
  {
    const ParameterInformation& e = findEntry_(r.name);
    const bool given = g_cli_options.count(r.name) > 0
        || (e.type == ParameterInformation::FLAG ? getFlag_(r.name) : getParam_().getValue(r.name) != e.default_value);
    if (given)
      OPENMS_LOG_WARN << "-" << r.name << " was removed in 1.14 (" << r.why << "); it has no effect." << std::endl;
  }
  for (const RemovedValue& r : REMOVED_VALUES)
    if (*r.option && getStringOption_(r.option) == r.value)
      OPENMS_LOG_WARN << "-" << r.option << " " << r.value << " was removed in 1.14 (" << FAILED_HELD_OUT
                      << "); it has no effect: -" << r.option << " " << stringOption_(r.option) << " is used."
                      << std::endl;
}

TOPPFASTag::TOPPFASTag()
  : TOPPBase("FASTag", "Infers partial sequence tags from MS/MS spectra.",
             {{"Tabb DL, Ma ZQ, Martin DB, Ham AJ, Chambers MC",
               "DirecTag: accurate sequence tags from peptide MS/MS through statistical scoring",
               "J Proteome Res 2008; 7(9): 3838-46", "10.1021/pr800154p"}},
             false)
{
  // TOPPBase prints the OpenMS version when version_ is empty, which is
  // right for a tool shipped inside OpenMS and wrong for this one.
  // FASTAG_VERSION comes from project(FASTag VERSION ...).
  version_ = FASTAG_VERSION;
  verboseVersion_ = std::string(FASTAG_VERSION) + " (OpenMS " + VersionInfo::getVersion() + ")";
  // A build that reads .raw includes Thermo's RawFileReader, whose licence
  // asks for its notice in the About text: on the help's Version line (the
  // GUI reads only the first word after "Version:") and in --version.
  if (FASTag::Thermo::supported())
    verboseVersion_ += std::string("; ") + FASTag::Thermo::copyrightNotice();
}

void TOPPFASTag::registerOptionsAndFlags_()
{
  // No setValidFormats_ on the two spectrum files: main_ decides by type
  // and refuses an unsupported one with its own message.
  registerInputFile_("in", "<file>", "", "Input spectra (mzML, mzpeak, MGF; Thermo .raw or a Bruker timsTOF .d directory or .d.zip in a build with that vendor's support)", /*required=*/false);
  registerOutputFile_("out", "<file>", "", "Tag list (tab-separated)", /*required=*/false);
  setValidFormats_("out", ListUtils::create<std::string>("tsv"));

  registerInputFile_("fasta", "<file>", "", "Report only tags occurring in these sequences", false);
  setValidFormats_("fasta", ListUtils::create<std::string>("fasta"));
  registerOutputFile_("out_spectra", "<file>", "",
                      "Write spectra carrying a reported tag here (mzML or "
                      "mzpeak). Note this path holds one slot per input "
                      "spectrum, so unlike the default it needs memory "
                      "proportional to the FILE, not to the thread count", false);

  registerIntOption_("tag_length", "<n>", FASTag::Cli::TAG_LENGTH, "Seed tag length in residues", false);
  setMinInt_("tag_length", 1);
  // Several seed lengths over ONE read of the input. A separate list, not a
  // widened -tag_length, so that option and every INI that sets it are
  // unchanged.
  registerIntList_("tag_lengths", "<n>", IntList(),
                   "Seed tag lengths to run in one pass, replacing -tag_length. "
                   "Each length is tagged, scored and capped (-max_tags) exactly "
                   "as on its own; a spectrum's rows are those runs' rows in "
                   "ascending length, except that a tag several lengths report "
                   "is kept only from the length with its lowest E-value", false);
  setMinInt_("tag_lengths", 1);
  registerIntOption_("extension", "<n>", FASTag::Cli::EXTENSION,
                     "Maximum residues appended per terminus; 0 disables extension", false);
  setMinInt_("extension", 0);
  // tag_length + 2*extension is computed as int and indexes the null tables.
  // Unbounded, --extension 1073741824 overflows and aborts with std::length_error.
  setMaxInt_("extension", (FASTag::MAX_FILTER_LEN - 1) / 2);
  registerStringOption_("extension_da_stop", "<on|off>", FASTag::Cli::EXTENSION_DA_STOP,
                        "Opt-in. With -extension, for MS2 tagged at a Da fragment tolerance (ion trap): stop "
                        "extending a tag at a step that more than one residue mass fits within the tolerance (each "
                        "residue reaching its nearest peak), or whose peak has no complementary ion. off (the "
                        "default) appends the closest fit, as 1.19.0 and earlier, which at 0.5 Da often appends "
                        "wrong residues; ppm MS2 are not affected. A default change awaits a preregistered "
                        "held-out test", false, true);
  setValidStrings_("extension_da_stop", ListUtils::create<std::string>("on,off"));
  registerIntOption_("gaps", "<n>", FASTag::Cli::GAPS,
                     "Allow a tag to cross one missing peak, spelling the two "
                     "residues either side of it from their summed mass; "
                     "0 disables", false);
  setMinInt_("gaps", 0);
  // One gap only. Each additional gap multiplies the branching and asserts
  // another unobserved split, and a two-gap tag would be mostly inference.
  setMaxInt_("gaps", 1);
  registerStringOption_("gaps_da", "<on|off>", FASTag::Cli::GAPS_DA,
                        "Gaps (-gaps) also for MS2 tagged at a Da fragment tolerance (ion trap, "
                        "-fragment_tolerance_unit Da or -tolerance_by_analyzer). off tags them without "
                        "gaps, which lowers their E-values (fewer candidates): more pass a fixed cutoff; "
                        "ppm spectra keep -gaps. on is the tagging of 1.16.5 and earlier", false);
  setValidStrings_("gaps_da", ListUtils::create<std::string>("on,off"));
  registerStringOption_("gap_groups", "<on|off>", FASTag::Cli::GAP_GROUPS,
                        "Keep isobaric gap spellings whole: a gap's two residues are spelled with at most 8 "
                        "spellings, and off can keep one of two equal-mass pairs (AD) and drop the other (GE); "
                        "on keeps both (up to 10 spellings). Matters only for wide gap windows (-gaps_da on, "
                        "or ppm at high m/z and fragment charge 2+)", false, true);
  setValidStrings_("gap_groups", ListUtils::create<std::string>("on,off"));
  registerStringOption_("tmt_pseudo_filter", "off|auto|on", "off",
                        "Experimental TMT6/10 G/A pseudo-residue filter before the tag cap; auto probes "
                        "N-terminal and lysine mass signatures, on asserts TMT6/10 labeling", false);
  setValidStrings_("tmt_pseudo_filter", ListUtils::create<std::string>("off,auto,on"));
  registerFlag_("tmt_reporter_filter", "Also reject b/y tags anchored on singly charged TMT6/10 "
                "reporter ions; requires tmt_pseudo_filter auto or on and the same active TMT gate", false);
  // Negated, because a TOPP flag is false unless given and deisotoping is on
  // by default. `-no_deisotope` follows TOPPBase's own `-no_progress`.
  registerFlag_("no_deisotope",
                "Do not collapse isotope clusters to their monoisotopic peak, and "
                "do not move multiply-charged fragments onto the singly-charged "
                "scale, before peak selection", false);

  registerDoubleOption_("fragment_tolerance", "<value>", FASTag::Cli::FRAGMENT_TOLERANCE, "Fragment mass tolerance", false);
  // Without a floor a negative or zero tolerance matches nothing and the run
  // reports zero tags with no indication why. The floor stays in the INI/CTD
  // (restrictions="1.0e-09:") for KNIME/Galaxy validators; main_ also refuses
  // NaN, which TOPPBase's range check lets through.
  setMinFloat_("fragment_tolerance", 1e-9);
  registerStringOption_("fragment_tolerance_unit", "<unit>", FASTag::Cli::FRAGMENT_TOLERANCE_UNIT, "Tolerance unit", false);
  setValidStrings_("fragment_tolerance_unit", ListUtils::create<std::string>("ppm,Da"));
  // 1.15.5 (PREREG-lowres-defaults, change B): the tolerance follows each MS2
  // spectrum's analyzer. off reproduces 1.15.4 exactly.
  registerStringOption_("tolerance_by_analyzer", "<on|off>", "on",
                        "Tag each MS2 spectrum with the tolerance of its analyzer: ion-trap (ITMS) spectra with "
                        "-fragment_tolerance_itms (Da) and a complement window measured on the run's ion-trap "
                        "spectra; Orbitrap, FT-ICR and TOF spectra, and spectra without analyzer information, with "
                        "-fragment_tolerance. It changes the tags only; placement, mass-shift and other reports use "
                        "-fragment_tolerance. off: every spectrum with -fragment_tolerance, as before 1.15.5",
                        false);
  setValidStrings_("tolerance_by_analyzer", ListUtils::create<std::string>("on,off"));
  registerDoubleOption_("fragment_tolerance_itms", "<Da>", 0.5,
                        "Fragment tolerance (Da) of ion-trap MS2 spectra under -tolerance_by_analyzer on", false, true);
  setMinFloat_("fragment_tolerance_itms", 1e-9);

  registerIntOption_("max_peaks", "<n>", FASTag::Cli::MAX_PEAKS,
                     "Peaks kept per spectrum, at most 1024; 0 means 1024, not "
                     "unlimited. Higher values use more memory. Also caps "
                     "-peaks_per_window", false);
  setMinInt_("max_peaks", 0);
  setMaxInt_("max_peaks", 1024);
  registerIntOption_("peaks_per_window", "<n>", FASTag::Cli::PEAKS_PER_WINDOW,
                     "Keep this many peaks per 100 Da window instead of the "
                     "strongest -max_peaks overall; 0 disables. Scales the "
                     "effective peak budget with the spectrum's m/z range, so "
                     "dense spectra are not starved and sparse ones not padded", false);
  setMinInt_("peaks_per_window", 0);
  registerIntOption_("max_tags", "<n>", FASTag::Cli::MAX_TAGS, "Tags reported per spectrum; 0 = unlimited", false);
  setMinInt_("max_tags", 0);

  // Random subsampling of input spectra. For a taxon call (or a quick preview)
  // a run does not need every spectrum -- a uniformly random subset gives the
  // same lowest-common-ancestor at a fraction of the cost. Selection is seeded
  // (-subsample_seed) so a run is reproducible. 0 / 0.0 disables. If both are
  // set, the absolute count wins.
  registerIntOption_("subsample_spectra", "<n>", 0,
                     "Tag only this many randomly chosen input spectra; 0 = all. "
                     "Takes precedence over -subsample_fraction", false);
  setMinInt_("subsample_spectra", 0);
  registerDoubleOption_("subsample_fraction", "<f>", 0.0,
                        "Tag only this random fraction (0..1] of input spectra; 0 = all. "
                        "Ignored when -subsample_spectra is set", false);
  setMinFloat_("subsample_fraction", 0.0);
  setMaxFloat_("subsample_fraction", 1.0);

  // Accepted so that existing command lines and INI files keep working; the
  // mzPeak reader has no decode cache to size any more.
  registerIntOption_("mzpeak_read_memory", "<MB>", 0,
                     "Ignored; mzPeak is read in file order without a decode cache", false, true);
  setMinInt_("mzpeak_read_memory", 0);
  registerIntOption_("subsample_seed", "<n>", 1, "Seed for -subsample_* selection", false);
  setMinInt_("subsample_seed", 0);

  // Machine-readable progress for a GUI/pipeline driving FASTag. Off by
  // default so the CLI stays quiet; when set, emit periodic lines to stderr:
  //   FASTAG_PROGRESS done=<n> total=<n>
  // total is the input's spectrum count (every reader is indexed).
  // Emitted from a single thread per update, so lines never interleave.
  registerFlag_("progress", "Emit 'FASTAG_PROGRESS done=<n> total=<n>' lines to stderr for a GUI progress bar");

  // Low-latency resident mode for instrument control: read line-oriented
  // spectrum blocks from stdin, write TSV rows + a sentinel per block to
  // stdout, flushed. Protocol per block:
  //   spectrum <id> <precursor_mz> <charge>     (charge <= 0 -> treated as 2)
  //   <mz> <intensity>                          (one peak per line)
  //   <blank line>                              (ends the block)
  // Output: the TSV header once at startup, then per block its rows and
  //   #end <id> <n_tags>
  // Malformed input yields '#error <id> <msg>' and a resync to the next
  // blank line -- the process never exits mid-stream. Diagnostics stay on
  // stderr. Fixed costs (process start, table build) are paid once; steady
  // state is sub-millisecond per spectrum at defaults.
  registerFlag_("stream",
                "Resident single-spectrum mode: spectrum blocks on stdin, TSV "
                "rows + '#end' sentinels on stdout. Core tagging only (refuses "
                "-fasta, -entrapment_fasta, -species, -species_out, -taxdb, -glyco, "
                "-recon_out, -recon_id_out, -out_spectra, -delta_out, -digest_out, "
                "-label_out, -massgap_out, -usi_collection, -terminus); parameter changes need a restart");

  registerFlag_("diversity",
                "On spectra with more tags than -max_tags, prefer tags built from "
                "different peaks over near-copies of a tag already kept. Changes "
                "which tags fill the slots, not how many");

  // Subsumed tags: a row whose peaks lie in a longer row of the same spectrum
  // that reads the row's residues on them (same charge, series and precursor hypothesis) with an
  // E-value at most its own is not written to -out (FASTag::subsumedTags).
  // Every other consumer sees all rows.
  registerStringOption_("subsume_tags", "<on|off>", "on",
                        "Leave out of -out a tag whose peaks are a run of another tag's that reads the same "
                        "residues on them, in the same spectrum (same fragment charge, ion series and precursor "
                        "hypothesis), when that tag is at least "
                        "as significant (E-value <= its own; a longer tag with a worse E-value keeps the shorter "
                        "one; of two identical tags the one with the lower E-value is kept). Only the -out rows "
                        "change; reports, placements and calibrations count every tag. off: every tag is "
                        "written, as before",
                        false);
  setValidStrings_("subsume_tags", ListUtils::create<std::string>("on,off"));

  // -terminus: which series a terminally anchored tag was read off (src/Terminus.h).
  registerFlag_("terminus",
                "Append series and terminus columns: each tag read as written (y, or z under c/z) and "
                "reversed (b, or c), each reading's flanks tested against the peptide termini (one residue "
                "at most, e.g. a low peak that is y1 of a C-terminal K); terminus lists every token found "
                "(N, C, C+K, N,C+R; y:..;b:.. when both readings are anchored, '-' if none); series is the "
                "one reading anchored through a kind that decides it (any N-side token, C, y1 of a "
                "C-terminal K or R, a C-terminal set holding K or R such as C+[KQ]; not a lone K or R from "
                "the precursor, b(n-1), nor another C-terminal residue): b or y, '-' if none or both, "
                "'-' above 25 ppm or 0.02 Da fragment tolerance, and '-' on c/z rows (c/z anchors were not "
                "measured; terminus still lists their tokens). Not with -stream");

  // ProForma 2.0 rendering of each tag, appended as a trailing column. Off by
  // default so the TSV schema is unchanged unless asked for. See Proforma.h.
  registerFlag_("proforma", "Append a ProForma 2.0 column ([+nterm]-SEQ-[+cterm]) for each tag");

  registerFlag_("res_conf",
                "Append a res_conf column: a confidence from 0 to 100 for each "
                "residue, N to C, space-separated (a gap's two residues share one "
                "score). Used for de novo assembly export (see README, Assembly export)");

  registerStringOption_("usi_collection", "<id>", "",
                        "Append a usi column: each tag's spectrum as a HUPO-PSI "
                        "Universal Spectrum Identifier, mzspec:<id>:<run>:scan:<n> (or "
                        "the nativeId/index form USI 1.0 prescribes), where <run> is "
                        "the input file name without its extension (an MGF keeps its .mgf) and <id> the "
                        "dataset's PXD/MSV/RPXD/RMSV/PXL identifier, or USI000000 "
                        "until it has one", false);

  // Entrapment-calibrated q-values for the -fasta membership filter.
  // Adds a q_db column: the estimated FALSE-MATCH rate of accepting every
  // tag at or below a row's E-value -- i.e. how often a tag this good hits
  // the database by chance, calibrated by sequences the sample cannot
  // contain. q_db is NOT the probability the tag misreads its precursor: a
  // correct ladder read of a co-isolated chimeric peptide legitimately
  // matches the target database and is not false under this null (which is
  // why this null works where single-spectrum decoys measure an empty one).
  registerInputFile_("entrapment_fasta", "<file>", "",
                     "Entrapment database (foreign species the sample cannot "
                     "contain; phylogenetically distant, e.g. archaea for a "
                     "mammalian sample). Requires -fasta. Appends a q_db "
                     "column and marks entrapment-only matches efwd/erev "
                     "in fasta_hit", false);
  setValidFormats_("entrapment_fasta", ListUtils::create<std::string>("fasta"));

  // Which -fasta proteins a matching tag occurs in, and where. Opt-in: the
  // three columns change -out's format, and the locate index costs ~6.5
  // bytes per database residue (shared with -recon_out's when that reads
  // the same -fasta).
  registerIntOption_("fasta_proteins", "<n>", 0,
                     "Name up to <n> of the -fasta proteins each matching tag occurs in. "
                     "Appends the columns db_proteins (identifier@start-end, 1-based, "
                     "';'-separated), db_genes (the GN= of each) and db_protein_count "
                     "(all of them); entrapment matches name entrapment proteins. "
                     "0 writes none. Requires -fasta", false);
  setMinInt_("fasta_proteins", 0);

  // Tag reconciliation (placement plus gap interpretation, after TagRecon)
  // at proteome scale: place each reported tag onto tryptic windows of a
  // database by its flanking masses and localize/interpret the single mass
  // gap the flanks imply. Runs on a
  // per-run suffix-array index (ProteomeIndex, ~1.4 s to build on one thread
  // for a human reference proteome) -- deliberately DECOUPLED from -fasta:
  // filtering builds a per-length k-mer membership index whose memory grows
  // with (residues x lengths), while reconciliation needs only the ~75 MB
  // locate index, so a proteome-scale -recon_fasta must not force the
  // filter's build.
  registerOutputFile_("recon_out", "<file>", "",
                      "Reconcile reported tags against a protein database and write "
                      "one row per placement (protein, peptide, position, flank "
                      "agreement, mass gap + interpretation). Uses -recon_fasta, "
                      "or -fasta when that is not given", false);
  setValidFormats_("recon_out", ListUtils::create<std::string>("tsv"));
  registerInputFile_("recon_fasta", "<file>", "",
                     "Protein database for -recon_out. Default: the -fasta file", false);
  setValidFormats_("recon_fasta", ListUtils::create<std::string>("fasta"));
  // Feedback 422372a2: a shipped proteome as the database of -recon_out, so
  // a mass-shift survey of a common organism needs no FASTA of one's own.
  registerStringOption_("recon_proteome", "<name>", "",
                        "Shipped proteome for -recon_out when -recon_fasta is not given: human, mouse, yeast "
                        "or ecoli (the UniProt reference proteomes of share/FASTag/alkylation). Used before "
                        "-fasta. Tags place on them from 8 residues (human, mouse) or 7 (yeast, ecoli)", false);
  setValidStrings_("recon_proteome", ListUtils::create<std::string>(",human,mouse,yeast,ecoli"));
  registerIntOption_("recon_missed_cleavages", "<n>", 1,
                     "Missed tryptic cleavages allowed in reconciliation windows (at most 10)", false);
  setMinInt_("recon_missed_cleavages", 0);
  setMaxInt_("recon_missed_cleavages", 10);
  registerIntOption_("recon_min_length", "<n>", 0,
                     "Shortest tag worth reconciling; 0 derives it from database size "
                     "(the length where chance matches fall below 5%). Overridable "
                     "because the floor is a noise gate, not a correctness rule", false);
  setMinInt_("recon_min_length", 0);
  registerFlag_("recon_localize",
                "Localize each -recon_out mass gap to one residue of its region: the "
                "site whose shifted b/y fragments match the most peaks within "
                "-fragment_tolerance. Appends loc_site (residue + 1-based protein "
                "position; the first on a tie), loc_score (b/y ion/charge matches) and "
                "loc_ties (sites sharing that score; 1 = unique)");
  registerFlag_("recon_loc_detail",
                "With -recon_localize: also append loc_evidence (loc_score less the best "
                "score of any other site of the region: 0 on a tie or a one-residue "
                "region), loc_sites (every site sharing loc_score, residue + 1-based "
                "protein position, ';'-separated, the first = loc_site) and pep_start (the peptide's "
                "first residue, 1-based in the protein) to -recon_out. "
                "Same b/y ion/charge count as loc_score", true);
  // 1.20.1 (G12): pep_start (F5 follow-up) named in the help, as in the README.
  registerFlag_("recon_loc_neutral_loss",
                "With -recon_localize: a phosphorylation gap (+79.966 Da within "
                "-fragment_tolerance of its flank) also counts, for a site on S "
                "or T, each b/y ion it shifts at that ion's mass less H3PO4 (97.977 Da). "
                "loc_score and loc_evidence then count these ions too. Changes the loc_* "
                "columns of those gaps only; -delta_out is not affected", true);
  registerOutputFile_("delta_out", "<file>", "",
                      "Aggregated mass-shift histogram over the reconciliations "
                      "(requires the placements of -recon_out, -shortlist_out, -fasta_out or "
                      "-search_config_out): delta, spectrum count, top "
                      "interpretations. Region-level candidates, NOT localized "
                      "identifications and NOT FDR-controlled", false);
  setValidFormats_("delta_out", ListUtils::create<std::string>("tsv"));
  registerOutputFile_("recon_id_out", "<file>", "",
                      "The -recon_out placements as identifications (requires "
                      "-recon_out), as idXML, mzid or mzTab by extension: one hit per "
                      "placement with its proteins, the database peptide carrying only "
                      "the fixed residue modifications, scored by the tag's E-value (lower is "
                      "better), the mass gap as metadata. NOT FDR-controlled", false);
  setValidFormats_("recon_id_out", ListUtils::create<std::string>("idXML,mzid,mzTab"));

  // Taxonomic / species detection: throw the tags at a prebuilt tag->taxon
  // index (buildtaxdb) and infer the taxa present by lowest-common-ancestor
  // over the tag hits. A reduced reference set gives honest genus/family
  // resolution; short peptide tags cannot resolve species. Pair with
  // -subsample_* for a fast call on a large run.
  // The switch. Off by default -- loading the ~1 GB memory-mapped index is
  // work no plain tagging run should pay for. With it on, the three inputs
  // below default to the taxonomy bundled beside the binary, so `-species` on
  // its own is a complete request.
  registerFlag_("species", "Infer which taxa are present from the tags. Uses the bundled "
                           "taxonomy unless -taxdb/-taxonomy_* are given, and writes "
                           "<out> with its extension replaced by .species.tsv unless "
                           "-species_out is given");

  // Glycopeptide spectrum flag: oxonium-ion detection per MS2 spectrum,
  // written to its own TSV (see Glyco.h for why it is not a tag column).
  registerFlag_("glyco",
                "Flag oxonium-bearing MS2 spectra (glycopeptide/glycan "
                "evidence, NOT an identification) to <out> with its extension "
                "replaced by .glyco.tsv (tags.tsv -> tags.glyco.tsv), or to -glyco_out");
  registerOutputFile_("glyco_out", "<file>", "",
                      "Per-spectrum oxonium report. Default: <out> with its "
                      "extension replaced by .glyco.tsv", false);
  setValidFormats_("glyco_out", ListUtils::create<std::string>("tsv"));
  registerDoubleOption_("glyco_min_fraction", "<f>", 0.10,
                        "Minimum summed oxonium intensity as a fraction of the "
                        "base peak (MSFragger-Glyco's diagnostic filter)", false);
  setMinFloat_("glyco_min_fraction", 0.0);

  // Digest, label and mass-gap reports: measurements from the reported
  // tags, long-form TSV (section, key, value, n, description). Opt-in; the
  // other outputs are the same with or without them.
  registerOutputFile_("digest_out", "<file>", "",
                      "Report the terminal residues of the tags (ungapped, E-value <= 1) and "
                      "the protease call they support, with its margin or the reason for no call", false);
  setValidFormats_("digest_out", ListUtils::create<std::string>("tsv"));
  registerOutputFile_("label_out", "<file>", "",
                      "Report N-terminal isobaric label gaps (TMT, TMTpro, iTRAQ4) and the heavy "
                      "Lys8/Arg10 shares of the tag ends", false);
  setValidFormats_("label_out", ListUtils::create<std::string>("tsv"));
  // 1.14: -label_discovery_* removed (failed its held-out tests); the
  // names stay without effect (REMOVED_OPTIONS).
  registerOutputFile_("label_discovery_out", "<file>", "", REMOVED_HELP, false, true);
  registerDoubleOption_("label_discovery_max_flank", "<Da>", 700.0, REMOVED_HELP, false, true);
  registerIntOption_("label_discovery_depth", "<n>", 2, REMOVED_HELP, false, true);
  registerIntOption_("label_discovery_min_spectra", "n", 20, REMOVED_HELP, false, true);
  registerDoubleOption_("label_discovery_min_share", "<f>", 0.005, REMOVED_HELP, false, true);
  registerDoubleOption_("label_discovery_window_n", "<Da>", 0.0, REMOVED_HELP, false, true);
  registerDoubleOption_("label_discovery_window_c", "<Da>", 0.0, REMOVED_HELP, false, true);
  registerIntOption_("label_discovery_unimod_top", "<n>", 3, REMOVED_HELP, false, true);
  registerOutputFile_("massgap_out", "<file>", "",
                      "Report the -delta_out mass-gap distribution (requires the placements of -recon_out, "
                      "-shortlist_out, -fasta_out or -search_config_out): Cys "
                      "alkylation counts, gap peaks explained as combinations of Unimod "
                      "modifications, and SILAC labels among them", false);
  setValidFormats_("massgap_out", ListUtils::create<std::string>("tsv"));
  registerInputFile_("digest_models", "<file>", "",
                     "Protease model table for -digest_out (columns model, class, end, residue, "
                     "freq). Default: the shipped cleavage-rule models", false);
  setValidFormats_("digest_models", ListUtils::create<std::string>("tsv"));
  registerIntOption_("digest_tag_min", "<n>", 100,
                     "Tag ends needed for a protease call; the N-terminal ends count from as many", false, true);
  setMinInt_("digest_tag_min", 1);
  registerDoubleOption_("digest_window", "<Da>", 0.008,
                        "Mass window around a residue or label mass at the tag ends", false, true);
  setMinFloat_("digest_window", 0.0);
  registerDoubleOption_("digest_background_share", "<f>", 0.05,
                        "Share of the background mixed into every protease model (below 1)", false, true);
  setMinFloat_("digest_background_share", 0.0);
  setMaxFloat_("digest_background_share", 1.0);
  registerIntOption_("digest_silac_min", "<n>", 50,
                     "K- and R-terminal tag ends each before -label_out's heavy shares are gated in", false, true);
  setMinInt_("digest_silac_min", 0);
  // 1.17 silac2: format 2 appends the route-split SILAC rows after
  // label_call (src/Digest.h). Off by default; format 1 is the 1.16 report
  // byte for byte. Not validated on held-out data.
  registerStringOption_("label_format", "<n>", "1",
                        "Format of -label_out: '1' (1.16) or '2', which appends the y1-anchored and reversed-b "
                        "routes of the K/R tag ends, their dipeptide aliases (Arg10 = A+L) and a call per SILAC "
                        "label (Lys4, Arg6, Lys8, Arg10) with a Wilson 95% interval; '3' appends to that SILAC "
                        "pairs of MS1 isotope envelopes at the MS2 precursors (n x the label mass / charge, "
                        "co-eluting, same shape and ion mobility) with decoy shifts and a call per label; '4' as '3' "
                        "with the charge of a precursor that states none inferred from its MS1 envelope and Arg6 pairs "
                        "that look like heavy proline made from Arg10 counted apart, and a heavy-only call by tag "
                        "ends made only with MS1 support (light partners or label-enrichment peaks at the precursors "
                        "of the heavy-end spectra). Experimental: formats 2, 3 and 4 each failed their preregistered held-out test",
                        false, true);
  setValidStrings_("label_format", ListUtils::create<std::string>("1,2,3,4"));
  // 1.14: -label_call_min_tags removed (0 failed its held-out test); 175 is a constant again.
  registerIntOption_("label_call_min_tags", "<n>", 175, REMOVED_HELP, false, true);
  registerDoubleOption_("massgap_window", "<Da>", 0.02,
                        "Gap window of -massgap_out on a ppm run", false, true);
  setMinFloat_("massgap_window", 0.0);
  registerDoubleOption_("massgap_window_da", "<Da>", 0.5,
                        "Gap window of -massgap_out on a run with a Da fragment tolerance", false, true);
  setMinFloat_("massgap_window_da", 0.0);
  registerIntOption_("massgap_min_spectra", "<n>", 20, "Spectra a gap peak needs", false, true);
  setMinInt_("massgap_min_spectra", 0);
  registerDoubleOption_("massgap_min_share", "<f>", 0.005,
                        "Share of the placed spectra a gap peak needs", false, true);
  setMinFloat_("massgap_min_share", 0.0);
  registerIntOption_("massgap_min_bin", "<n>", 2,
                     "Spectra a -delta_out row needs to take part in the gap peaks", false, true);
  setMinInt_("massgap_min_bin", 1);
  registerIntOption_("massgap_max_mods", "<n>", 3,
                     "Modifications combined to explain a gap", false, true);
  setMinInt_("massgap_max_mods", 1);
  setMaxInt_("massgap_max_mods", 4);
  registerIntOption_("massgap_top", "<n>", 5, "Modifications listed by share", false, true);
  setMinInt_("massgap_top", 0);
  registerDoubleOption_("massgap_silac_share", "<f>", 0.08,
                        "Share of the shifted spectra a SILAC label needs", false, true);
  setMinFloat_("massgap_silac_share", 0.0);
  registerIntOption_("massgap_silac_min", "<n>", 500,
                     "Shifted spectra a SILAC call needs", false, true);
  setMinInt_("massgap_silac_min", 0);

  registerInputFile_("taxdb", "<file>", "", "Tag->taxon index (built by buildtaxdb). Default: the bundled tax_k7.taxdb", false);
  registerInputFile_("taxonomy_nodes", "<file>", "", "NCBI taxonomy nodes.dmp. Default: the bundled nodes.dmp", false);
  registerInputFile_("taxonomy_names", "<file>", "", "NCBI taxonomy names.dmp. Default: the bundled names.dmp", false);
  registerOutputFile_("species_out", "<file>", "", "Ranked taxa TSV. Default: <out> with its extension replaced by .species.tsv", false);
  setValidFormats_("species_out", ListUtils::create<std::string>("tsv"));
  registerIntOption_("species_min_len", "<n>", 0,
                     "Ignore tags shorter than this for taxonomy; 0 uses the index k", false);
  setMinInt_("species_min_len", 0);
  // Near-neighbour control. Both filters are identities at their defaults.
  registerDoubleOption_("species_max_kmer_share", "<f>", 1.0,
                        "Ignore k-mers carried by more than this fraction of the indexed taxa: "
                        "a k-mer in most of the reference cannot tell taxa apart. 1 keeps all", false);
  setMinFloat_("species_max_kmer_share", 0.0);
  setMaxFloat_("species_max_kmer_share", 1.0);
  registerDoubleOption_("species_min_margin", "<f>", 0.0,
                        "Require a tag's best taxa to carry this fraction more of its k-mers than "
                        "the runner-up, else the tag is too generic to be evidence. 0 keeps all", false);
  setMinFloat_("species_min_margin", 0.0);
  setMaxFloat_("species_min_margin", 1.0);
  registerFlag_("species_use_gapped",
                "Let gapped tags contribute taxonomic evidence. Off because a gap is an "
                "inferred residue pair, and an exact k-mer lookup cannot tell an inferred "
                "residue from an observed one", false);
  // OPT-IN, on measured evidence rather than preference. On PXD000001 the
  // correction is decisive: the near-neighbour tail turns from Oryza/Zea/Danio
  // into Dickeya/Yersinia/Serratia, which are Pectobacterium's actual
  // relatives. On a human run it is a wash -- Macaca at 93% of Homo is
  // replaced by Chlamydomonas at 92% -- and it drives spiked contaminants
  // down (Sus 1176 -> 0.0, Bos 1199 -> 8.2) that the sample really contains.
  // A default flip needs evidence that holds on both, and this does not.
  registerFlag_("species_deconvolve",
                "Correct taxon counts for sequence shared between taxa, so a near neighbour "
                "cannot rank on a relative's evidence. Helps most when the true taxon's "
                "relatives are in the reference; can suppress genuine low-abundance taxa", false);
  // BEST by default, on measured evidence (48 public runs, FASTag 1.9.0): the
  // union over every reported tag let each wrong tag add the taxa its 7-mer
  // hits by chance, so taxon counts tracked how many low-ranked tags were
  // reported. See SpeciesEvidence.h.
  registerStringOption_("species_evidence", "<mode>", "best",
                        "Which of a spectrum's tags make it count for a taxon: 'best' = the taxa of its "
                        "lowest-E-value tag that maps into the index (ties united); 'all' = the union "
                        "over every reported tag (more chance hits)", false);
  setValidStrings_("species_evidence", ListUtils::create<std::string>("best,all"));
  registerStringOption_("species_rank", "<rank>", "genus",
                        "Report taxa at this NCBI rank (genus, family, ...)", false);
  registerDoubleOption_("max_evalue", "<value>", FASTag::Cli::MAX_EVALUE, "E-value cutoff; 0 disables", false);
  setMinFloat_("max_evalue", 0.0);
  registerDoubleOption_("gap_penalty", "<value>", FASTag::Cli::GAP_PENALTY,
                        "Rank gapped tags as if their E-value were this many times "
                        "worse. Never removes a tag at the -max_evalue cutoff (applied "
                        "to the unpenalised value), but under -max_tags it decides which "
                        "tags fill the capped slots, and a gapped row's printed evalue "
                        "includes it. 1 disables", false);
  setMinFloat_("gap_penalty", 1.0);

  registerDoubleOption_("isobaric_tolerance", "<value>", 0.04,
                        "When matching against -fasta or reconciling against -recon_fasta, "
                        "treat a residue as interchangeable "
                        "with an isobaric residue pair within this tolerance; 0 requires "
                        "exact strings", false);
  setMinFloat_("isobaric_tolerance", 0.0);
  registerIntOption_("min_filter_length", "<n>", 0,
                     "Ignore tags shorter than this when matching against -fasta; "
                     "0 derives a floor from the database size", false);
  setMinInt_("min_filter_length", 0);
  registerStringOption_("orientation", "<mode>", "both",
                        "Match a tag as written, or also reversed, against -fasta and in "
                        "-recon_fasta reconciliation. Tags are stored N->C under a "
                        "y-ion assumption, so b-derived tags read reversed", false);
  setValidStrings_("orientation", ListUtils::create<std::string>("both,forward"));

  // Modifications, resolved through OpenMS ModificationsDB so any UniMod name
  // works, not a fixed list. Fixed mods shift a residue's mass and are not
  // annotated (the shift is implicit, as carbamidomethyl-C conventionally is);
  // variable mods add a modified alternative that is written inline in the tag
  // as X[Name] (e.g. S[Phospho]). Residue-specific mods only -- a terminal mod
  // shifts the whole precursor and so is already carried in the flanking
  // masses, with nothing per-residue to annotate.
  registerStringList_("fixed_modifications", "<mods>",
                      ListUtils::create<std::string>(FASTag::Cli::FIXED_MODIFICATIONS),
                      "Fixed modifications by OpenMS/UniMod name, e.g. "
                      "'Carbamidomethyl (C)' 'TMT6plex (K)'. Shift residue masses; "
                      "not annotated in the tag", false);
  registerStringList_("variable_modifications", "<mods>", ListUtils::create<std::string>(""),
                      "Variable modifications by OpenMS/UniMod name, e.g. "
                      "'Phospho (S)' 'Phospho (T)' 'Phospho (Y)' 'Formyl (K)'. "
                      "Add a modified alternative, written inline as X[Name]", false);

  // 1.12 options, one anchored block per cluster in the fixed order E, A, D,
  // F (E data types and acquisition, A identification and search hand-off,
  // D organism and run chemistry, F quality control). A cluster registers
  // its options only inside its own block. The blocks come after every
  // option above, so the order of the existing options, the CTD and the
  // -write_ini output stays as it was. Every new option also reaches the
  // -out_spectra mzML as a "parameter:" userParam.
  // ---- 1.12 E: options ----
  // #7: raw DIA (MS2 whose "precursor" is an isolation window) is refused
  // by default; the probe reads metadata only, before any output opens.
  registerStringOption_("acquisition_check", "<mode>", "refuse",
                        "Check the acquisition before tagging. Raw DIA, whose MS2 'precursors' are "
                        "isolation windows holding several peptides, is refused with exit code 11 "
                        "(refuse), tagged anyway with a warning as before 1.12 (warn), or not "
                        "checked (off). Tag DIA through pseudo-DDA spectra instead: run DIAspeXtract "
                        "(or diaTracer for .d) first. The revised 1.13 check passed its second held-out "
                        "test on Thermo files: 0 of 58 non-DIA and 35 of 37 DIA files refused. A third "
                        "test on Astral, timsTOF and SCIEX files refused 0 of 75 non-DIA and 60 of 60 DIA "
                        "files; it is inconclusive because it had only 3 Astral DDA files and no "
                        "closed-window DIA file. A fourth test refused 0 of 86 non-DIA files (12 Astral DDA) "
                        "and 70 of 71 DIA files; it is also inconclusive, with only 1 closed-window DIA "
                        "file. If a known DDA file is refused, "
                        "inspect the acquisition metadata before choosing warn or off", false);
  setValidStrings_("acquisition_check", ListUtils::create<std::string>("refuse,warn,off"));
  registerIntOption_("acquisition_probe_spectra", "<n>", 4000,
                     "MS2 spectra the acquisition check reads (metadata only) from the start of "
                     "the run, reading at most ten times as many spectra in all; a mixed file is "
                     "judged on these", false, /*advanced=*/true);
  setMinInt_("acquisition_probe_spectra", 1);
  // #9: centroiding of profile MS2 (src/Centroid.h).
  registerStringOption_("pick_profile", "<mode>", FASTag::Centroid::MODE_DEFAULT,
                        "Centroid profile MS2 (MS:1000128) with OpenMS PeakPickerHiRes before tagging: "
                        "'legacy' on mzPeak input only (as FASTag 1.11), 'off' never ('auto' was removed "
                        "in 1.14 and is read as legacy). Centroided MS2 are never re-picked; "
                        "-out_spectra writes the spectra as they were tagged", false);
  setValidStrings_("pick_profile", ListUtils::create<std::string>(FASTag::Centroid::MODE_VALUES));
  registerFlag_("pick_unknown_type", REMOVED_HELP, true);  // 1.14: removed with -pick_profile auto
  // E2: complement-ion rules across fragment charges, tolerance tied to the
  // run. Defaults are FASTag 1.11 (src/CliParam.h); validation decides any
  // other default.
  registerStringOption_("complement_rule", "<rule>", FASTag::Cli::COMPLEMENT_RULE,
                        "Which fragment pairs count as complements in the complement "
                        "subscore: same_charge (both at the fragment charge z, partner "
                        "at M/z + 2p - m), precursor (the partner carries the precursor's "
                        "remaining c - z charges, at (M + c*p - z*m)/(c - z)), or both "
                        "(either rule)", false, true);
  setValidStrings_("complement_rule", ListUtils::create<std::string>("same_charge,precursor,both"));
  registerDoubleOption_("complement_tolerance", "<value>", FASTag::Cli::COMPLEMENT_TOLERANCE,
                        "Window for a complement partner in Da (used with "
                        "-complement_tolerance_unit Da)", false, true);
  setMinFloat_("complement_tolerance", 1e-9);
  // Its own option, not -complement_tolerance read as k: one value with one
  // default would make "-complement_tolerance_unit fragment" alone run at
  // k = 0.02. The name keeps the --helphelp column at the 1.11 width.
  registerDoubleOption_("complement_tol_factor", "<k>", FASTag::Cli::COMPLEMENT_TOL_FACTOR,
                        "Factor k of the complement window k*(fragment tolerance at the "
                        "peak + at the partner) (used with -complement_tolerance_unit "
                        "fragment)", false, true);
  setMinFloat_("complement_tol_factor", 1e-9);
  // "<u>", not "<unit>": the longest option-and-argument column of the
  // --helphelp listing must stay the 1.11 width, or every line reflows.
  registerStringOption_("complement_tolerance_unit", "<u>", FASTag::Cli::COMPLEMENT_TOLERANCE_UNIT,
                        "Da: the window is -complement_tolerance. fragment: "
                        "-complement_tol_factor scales the run's -fragment_tolerance at "
                        "both partners. auto (validated: its third held-out test passed, +3.3 points of correct rank-1 tags on ion trap, not worse on timsTOF; the first, with an earlier estimator, failed, the second was inconclusive): the window is measured on the run, "
                        "from the complement pairs of high-confidence tags in a probe of "
                        "-complement_probe MS2 spectra; -complement_tolerance when too few pairs. "
                        "Since 1.15.5 auto is the default when -fragment_tolerance_unit is Da and no complement "
                        "option is given (not under -stream or with mzPeak input)",
                        false, true);
  setValidStrings_("complement_tolerance_unit", ListUtils::create<std::string>("Da,fragment,auto"));
  // 1.13 item 15 (src/ComplementTol.h): the probe size of
  // -complement_tolerance_unit auto. Read only under auto.
  registerIntOption_("complement_probe", "<n>", 500,
                     "MS2 spectra the -complement_tolerance_unit auto probe tags to measure "
                     "the complement window; also the size of the ion-trap probe of "
                     "-tolerance_by_analyzer on", false, true);
  setMinInt_("complement_probe", 1);
  registerFlag_("complement_midp",
                "Score complements with DirecTag's hypergeometric mid-p P(X>c) + P(X=c)/2 "
                "for tags with 0 or 1 complemented peaks; 2 or more keep P(X>=c)", true);
  // #6: precursor charge and isotope hypotheses (src/PrecursorHypotheses.h).
  // Defaults are FASTag 1.11: uncharged precursors are tagged as 2+, no
  // isotope offset; validation decides any other default.
  registerStringOption_("unknown_charge", "<mode>", FASTag::Hyp::MODE_DEFAULT,
                        "How a precursor without a charge is tagged: assume2 (as 2+, as before "
                        "1.12), enumerate (at each listed possible charge, else at every charge "
                        "-charge_min..-charge_max) or infer (at the charge its complement pairs "
                        "support; both of two close calls; 1+ when 1 is a candidate and almost no "
                        "intensity lies above the precursor; without evidence 2+, or the lowest "
                        "candidate when 2 is none). Every charge tagged is a listed possible charge, "
                        "else one of -charge_min..-charge_max. With several, E-values are multiplied "
                        "by their number and the reports count the charge-evidence choice only. A "
                        "header charge is never replaced (-check_header_charge both tags a flagged "
                        "spectrum under the flagged charge as well)", false);
  setValidStrings_("unknown_charge", ListUtils::create<std::string>(FASTag::Hyp::MODE_VALUES));
  registerIntOption_("charge_min", "<n>", FASTag::Hyp::CHARGE_MIN_DEFAULT,
                     "Lowest charge -unknown_charge enumerate or infer tries (1 enables infer's "
                     "1+ test)", false);
  setMinInt_("charge_min", 1);
  setMaxInt_("charge_min", FASTag::Hyp::CHARGE_LIMIT);
  registerIntOption_("charge_max", "<n>", FASTag::Hyp::CHARGE_MAX_DEFAULT,
                     "Highest charge -unknown_charge enumerate or infer tries", false);
  setMinInt_("charge_max", 1);
  setMaxInt_("charge_max", FASTag::Hyp::CHARGE_LIMIT);
  registerDoubleOption_("charge_infer_margin", "<value>", FASTag::Hyp::INFER_MARGIN_DEFAULT,
                        "Complement-pair excess by which the inferred charge must beat the "
                        "runner-up to be tagged alone; closer, both are tagged (ambiguous). Any "
                        "excess above 0 is a call", false, true);
  setMinFloat_("charge_infer_margin", 0.0);
  registerIntList_("isotope_error", "<k>", ListUtils::create<Int>("0"),
                   "Precursor isotope offsets (-1..3) to consider: the precursor mass is "
                   "lowered by k x 1.00336 Da, for every precursor; each charge is tagged at "
                   "the offset its complement pairs support best. Needs a fragment tolerance "
                   "below 0.05 Da", false, true);
  setMinInt_("isotope_error", FASTag::Hyp::ISOTOPE_MIN);
  setMaxInt_("isotope_error", FASTag::Hyp::ISOTOPE_MAX);
  // 1.13 (backlog #14): re-check header charges against the infer call.
  registerStringOption_("check_header_charge", "<mode>", FASTag::Hyp::HEADER_CHECK_DEFAULT,
                        "Check every precursor charge the file gives against the isotope spacing "
                        "of the precursor in the preceding MS1 scan and, where that gives no "
                        "charge, against the charge its complement pairs support (the "
                        "-unknown_charge infer call over -charge_min..-charge_max and the header "
                        "charge, with 1+/(z-1)+ pairs for z >= 3): off (the default), warn (count "
                        "and report disagreements, tag at the header charge) or both (tag a "
                        "disagreeing spectrum under its header charge and under the charge the "
                        "check found, charge_src 'check_call'; the header charge stays the "
                        "selected one). Experimental", false, true);
  setValidStrings_("check_header_charge", ListUtils::create<std::string>(FASTag::Hyp::HEADER_CHECK_VALUES));
  registerDoubleOption_("check_header_margin", "<value>", FASTag::Hyp::HEADER_MARGIN_DEFAULT,
                        "Complement-pair excess by which the supported charge must beat the header "
                        "charge's own for -check_header_charge to call a disagreement", false, true);
  setMinFloat_("check_header_margin", 0.0);
  registerOutputFile_("check_header_out", "<file>", "",
                      "-check_header_charge: one row per header-charged MS2 spectrum (header "
                      "charge, MS1 charge, call, evidence, verdict)", false, true);
  setValidFormats_("check_header_out", ListUtils::create<std::string>("tsv"));
  // #15 phase B: c/z-dot ions for electron activation (src/IonSeries.h).
  // Default by is FASTag 1.11; validation decides any other default.
  registerStringOption_("ion_series", "<mode>", FASTag::IonSeries::MODE_DEFAULT,
                        "Ion series the MS2 spectra are read as: by (b/y ions, as before 1.12), cz "
                        "(c/z-dot ions of electron transfer or capture dissociation, ETD/ECD), or auto "
                        "(c/z-dot for spectra whose activation is ETD or ECD, b/y for all others, hybrid "
                        "EThcD/ETciD included). Under cz and auto the tag TSV gains an ion_series column when some "
                        "spectrum can be read as c/z. ax was removed in 1.14 (failed its held-out test); it is "
                        "read as by", false);
  setValidStrings_("ion_series", ListUtils::create<std::string>(FASTag::IonSeries::MODE_VALUES));
  // 1.14: -ion_series_photo removed (a/x failed its held-out test); the
  // name stays without effect (REMOVED_OPTIONS).
  registerStringOption_("ion_series_photo", "<series>", "by", REMOVED_HELP, false, true);
  // 1.13 backlog item 10: hybrid EThcD/ETciD read as b/y and c/z-dot; experimental.
  registerStringOption_("ion_series_hybrid", "<series>", FASTag::IonSeries::HYBRID_DEFAULT,
                        "Under -ion_series auto: how hybrid-activated spectra (EThcD, ETciD) are read: by (b/y "
                        "ions, as before 1.13) or both (tagged twice, as b/y and as c/z-dot ions; the rows of "
                        "both passes merged by E-value under one -max_tags cap, every E-value multiplied by 2, "
                        "each row with its ion_series). mzML input only. "
                        "Experimental; passed its held-out test (5 projects: +43 points of identified spectra with a correct tag, 1.6x CPU time)", false, true);
  setValidStrings_("ion_series_hybrid", ListUtils::create<std::string>(FASTag::IonSeries::HYBRID_VALUES));
  // ---- 1.12 A: options ----
  // #5: ranked protein shortlist, reduced FASTA and a search-engine
  // configuration from the tag placements. A search-space reduction, NOT an
  // identification, NOT protein inference and NOT FDR-controlled. Every
  // option is empty or off by default; without the three outputs nothing
  // below runs.
  registerOutputFile_("shortlist_out", "<file>", "",
                      "Ranked protein shortlist from the tag placements on -recon_fasta (or -fasta): "
                      "spectra, peptides, shared-spectrum weight and best E-value per protein, and "
                      "whether it is kept. A search-space reduction, NOT FDR-controlled", false);
  setValidFormats_("shortlist_out", ListUtils::create<std::string>("tsv"));
  registerOutputFile_("fasta_out", "<file>", "",
                      "Reduced FASTA: the shortlisted proteins of the database (no decoys; let the "
                      "search engine generate them), then -shortlist_background. When it would hold no "
                      "protein, neither it nor -search_config_out is written and FASTag exits with code 13",
                      false);
  setValidFormats_("fasta_out", ListUtils::create<std::string>("fasta"));
  registerInputFile_("shortlist_background", "<file>", "",
                     "Proteins always appended to -fasta_out (host proteome, contaminants); decoys "
                     "and entries already in the database are left out", false);
  setValidFormats_("shortlist_background", ListUtils::create<std::string>("fasta"));
  // 1.15.4: the shortlist recipe as the default of every tryptic shortlist run;
  // 'plain' restores the 1.15.3 defaults (also the only way to turn
  // -shortlist_gapped off again, since a flag cannot be given as off).
  registerStringOption_("shortlist_defaults", "<set>", "recipe",
                        "Defaults of a tryptic shortlist run (-shortlist_out, -fasta_out or -search_config_out): "
                        "'recipe' (doc/SHORTLIST.md) sets -tag_length 4, -extension 6, -shortlist_gapped, "
                        "-shortlist_max_evalue 10, -shortlist_min_spectra 1, -recon_min_length 6 and "
                        "-recon_missed_cleavages 2 unless given; 'plain' keeps every option at its own default",
                        false, true);
  setValidStrings_("shortlist_defaults", ListUtils::create<std::string>("recipe,plain"));
  registerDoubleOption_("shortlist_max_evalue", "<f>", 0.1,
                        "E-value a tag needs for its placements to count for the shortlist. 10 by "
                        "the shortlist recipe default: with -shortlist_out, -fasta_out or -search_config_out and -shortlist_protease trypsin (doc/SHORTLIST.md), unless given on the command line, or in an INI with a value other than 0.1. For a "
                        "metaproteome database use 100 (held-out PASS on PXD045390: 96% of the full-search peptides "
                        "kept with 23% of an 870k-protein database)",
                        false, true);
  setMinFloat_("shortlist_max_evalue", 0.0);
  registerIntOption_("shortlist_min_spectra", "<n>", 2,
                     "Spectra a protein needs to be kept. 1 by the shortlist recipe default: with -shortlist_out, -fasta_out or -search_config_out and -shortlist_protease trypsin", false, true);
  setMinInt_("shortlist_min_spectra", 1);
  registerFlag_("shortlist_gapped",
                "Let placements with one mismatched flank (a mass gap) count for the shortlist; "
                "by default only exact ones count (a gap equal to a fixed terminal label is exact). On by "
                "the shortlist recipe default: with -shortlist_out, -fasta_out or -search_config_out and -shortlist_protease trypsin");
  // 1.14: -shortlist_exact_only (added in 1.13.3) removed, failed its
  // held-out test; the name stays without effect (REMOVED_OPTIONS).
  registerFlag_("shortlist_exact_only", REMOVED_HELP, true);
  registerStringOption_("shortlist_parsimony", "<mode>", "none",
                        "'none' keeps every protein above -shortlist_min_spectra; 'subset' drops a "
                        "protein whose spectra a higher-ranked kept one has; 'greedy' keeps a greedy "
                        "set cover of the spectra", false);
  setValidStrings_("shortlist_parsimony", ListUtils::create<std::string>("none,subset,greedy"));
  registerIntOption_("shortlist_top", "<n>", 0,
                     "Keep at most this many proteins, ties at the cut kept; 0 = no cap", false, true);
  setMinInt_("shortlist_top", 0);
  registerStringList_("shortlist_decoy_affix", "<list>",
                      ListUtils::create<std::string>("DECOY_,decoy_,rev_,REV_,reverse_,XXX_,shuffled_,random_,_DECOY,_rev"),
                      "Accession prefixes (ending in _) and suffixes (starting with _) that mark a decoy "
                      "entry, case-insensitive; decoys never enter the shortlist or -fasta_out", false, true);
  registerFlag_("shortlist_force",
                "Write -fasta_out and -search_config_out although the tag ends call a protease the "
                "tryptic placement does not fit", true);
  // ---- 1.13 item 20: protease-aware shortlist placement (experimental) ----
  registerStringOption_("shortlist_protease", "<protease>", "trypsin",
                        "Cleavage rule of the shortlist's placements and of -search_config_out. 'trypsin': "
                        "tryptic windows, a confidently non-tryptic run is refused (FASTag 1.12). 'auto': the "
                        "protease the tag ends call (trypsin when inconclusive). A protease name, or "
                        "'unspecific': that rule. Except for 'trypsin', windows are found by flank mass and "
                        "kept by the rule and -shortlist_specificity; only exact placements count. "
                        "Experimental; auto passed its held-out test (9 runs, 5 proteases: median protein recall 0.25 against the full search, +0.12 over the trypsin shortlist); a named rule and unspecific have no held-out test. After 1.13.1 an Asp-N call of 'auto' is exported semi-specific unless -shortlist_specificity is given; not validated: its held-out test failed on one criterion only, an empty trypsin comparison export (+0.37 protein recall over the trypsin shortlist, Asp-N called in 11 of 12 Asp-N runs)", false, true);
  setValidStrings_("shortlist_protease",
                   ListUtils::create<std::string>("trypsin,auto,unspecific,lys-c,arg-c,asp-n,glu-c,chymotrypsin,lys-n"));
  registerStringOption_("shortlist_specificity", "<mode>", "full",
                        "With -shortlist_protease other than trypsin: 'full' both window ends at a cleavage "
                        "site (or a protein terminus), 'semi' at least one, 'none' any window. When it is "
                        "not given and -shortlist_protease auto calls Asp-N, 'semi' is used (not validated: "
                        "its held-out test failed, see -shortlist_protease); a named asp-n stays 'full'",
                        false, true);
  setValidStrings_("shortlist_specificity", ListUtils::create<std::string>("full,semi,none"));
  registerOutputFile_("search_config_out", "<file>", "",
                      "Search-engine configuration for -fasta_out (or the input database): Sage JSON, "
                      "Comet parameters (merged into -search_config_template when given), or a complete "
                      "MSFragger fragger.params", false);
  registerStringOption_("search_engine", "<engine>", "sage",
                        "Engine of -search_config_out; msfragger (MSFragger 4.4.1, experimental) needs decoys in "
                        "the database: -fasta_out then appends reversed ones. The shortlist recipe (since 1.15.4 the default "
                        "of every tryptic shortlist run, any engine: -tag_length 4, -extension 6, -shortlist_gapped, "
                        "-shortlist_max_evalue 10, -shortlist_min_spectra 1, -recon_min_length 6, "
                        "-recon_missed_cleavages 2, each unless given) is not validated: they passed the second held-out test (kept share 0.83-0.98 of "
                        "a full MSFragger search, 9 runs) and failed the third (8 new runs: kept share 0.53 in one "
                        "run, entrapment FDP 2.12% in another); the first test, with the 1.13 shortlist, FAILED at "
                        "0.49-0.73", false);
  setValidStrings_("search_engine", ListUtils::create<std::string>("sage,comet,msfragger"));
  registerInputFile_("search_config_template", "<file>", "",
                     "Comet only: a `comet -p` parameter file the managed keys are merged into", false);
  registerDoubleOption_("search_precursor_tolerance", "<f>", -1.0,
                        "Precursor tolerance written to -search_config_out; -1 = by engine: 10, or 20 ppm "
                        "(MSFragger's own default) for msfragger", false);
  setMinFloat_("search_precursor_tolerance", -1.0);
  registerStringOption_("search_precursor_unit", "<unit>", "ppm",
                        "Unit of -search_precursor_tolerance", false);
  setValidStrings_("search_precursor_unit", ListUtils::create<std::string>("ppm,Da"));
  registerIntOption_("search_isotope_errors", "<n>", -1,
                     "Precursor isotope errors 0..n the engine searches; 0 = none; -1 = by engine: none for "
                     "Sage and Comet, 0..3 (MSFragger's own default) for msfragger", false);
  setMinInt_("search_isotope_errors", -1);
  setMaxInt_("search_isotope_errors", 3);
  registerIntOption_("search_missed_cleavages", "<n>", -1,
                     "Missed cleavages the engine searches; -1 = by engine: -recon_missed_cleavages for Sage "
                     "and Comet and with -shortlist_protease other than trypsin, 2 (MSFragger's own default) "
                     "for msfragger", false);
  setMinInt_("search_missed_cleavages", -1);
  setMaxInt_("search_missed_cleavages", 10);
  registerStringOption_("search_nterm_acetyl", "<mode>", "engine",
                        "Add 'Acetyl (Protein N-term)' to the variable modifications of -search_config_out; "
                        "'engine' = yes for msfragger (its own default), no for Sage and Comet", false);
  setValidStrings_("search_nterm_acetyl", ListUtils::create<std::string>("engine,yes,no"));
  registerStringOption_("search_decoy_prefix", "<s>", "",
                        "Decoy prefix the engine generates; empty = rev_ (Sage, MSFragger) or DECOY_ (Comet)", false);
  // 1.14: -search_shifts and its options removed (#17, failed both
  // held-out tests); the names stay without effect (REMOVED_OPTIONS).
  registerStringOption_("search_shifts", "<mode>", "none", REMOVED_HELP, false, true);
  registerOutputFile_("search_shifts_out", "<file>", "", REMOVED_HELP, false, true);
  registerIntOption_("shift_max_variable", "<n>", 3, REMOVED_HELP, false, true);
  registerIntOption_("shift_max_offsets", "<n>", 10, REMOVED_HELP, false, true);
  registerFlag_("shift_expand_sites", REMOVED_HELP, true);
  registerDoubleOption_("shift_site_min_share", "<f>", 0.2, REMOVED_HELP, false, true);
  registerIntOption_("shift_site_min_count", "<n>", 10, REMOVED_HELP, false, true);
  registerIntOption_("shift_site_min_ions", "<n>", 2, REMOVED_HELP, false, true);
  // ---- 1.12 D: options ----
  // #1 calibrated species presence or abstention (src/SpeciesCall.h). Off
  // by default: at 'none' nothing of it runs and the report is 1.11's. A
  // default flip needs the held-out acceptance and a user decision.
  registerStringOption_("species_call", "<mode>", "none",
                        "Call each taxon of the -species report present, no_call or not_detected: "
                        "'decoy' tests its count against a null of decoy tags (looked up like the "
                        "tags) plus the spill expected from stronger related taxa, and appends the "
                        "columns call, call_reason, decoy_spectra, decoy_expected, decoy_qvalue, "
                        "share and lod. 'none' = the ranked report only. 'explain' was removed in 1.14 "
                        "(failed its held-out test); it is read as none", false, true);
  setValidStrings_("species_call", ListUtils::create<std::string>("none,decoy,explain"));
  // 1.14: -species_reagents removed (read only by -species_call explain,
  // which failed its held-out test); the name stays without effect
  // (REMOVED_OPTIONS) and the file is never opened.
  registerInputFile_("species_reagents", "<file>", "", REMOVED_HELP, false, true);
  registerInputFile_("species_call_params", "<file>", "",
                     "Decision parameters of -species_call decoy (alpha, tau, n_min). Default: "
                     "species_call.tsv in the taxonomy directory", false, true);
  setValidFormats_("species_call_params", ListUtils::create<std::string>("tsv"));
  registerIntOption_("species_call_min_units", "<n>", 200,
                     "Fewer spectra with taxon evidence than this make -species_call decoy a "
                     "run-level no_call (few_spectra)", false, true);
  setMinInt_("species_call_min_units", 0);
  registerIntOption_("species_call_decoys", "<n>", 5,
                     "Decoy tags per tag for -species_call decoy", false, true);
  setMinInt_("species_call_decoys", 1);
  setMaxInt_("species_call_decoys", 100);
  registerDoubleOption_("species_pi0", "<f>", 1.0,
                        "Proportion of null taxa for the -species_call q-values: 1 = "
                        "Benjamini-Hochberg; 0 estimates it from the run (Storey)", false, true);
  setMinFloat_("species_pi0", 0.0);
  setMaxFloat_("species_pi0", 1.0);
  // #10 species lookup in both tag orientations (SpeciesEvidence.h
  // combineOrientations). Forward by default: the report is 1.11's. Not
  // coupled to -orientation (default both), which would change it.
  registerStringOption_("species_orientation", "<mode>", "forward",
                        "Which readings of a tag -species looks up: 'forward' = as written; 'both' = "
                        "also reversed (a tag read from b ions is written reversed), using the one "
                        "informative reading, or the taxa both share; a tag whose two readings share "
                        "none is skipped. Independent of -orientation, which applies to -fasta and "
                        "-recon_fasta only. Under 'both' the analytic log_pvalue and qvalue columns are NA "
                        "(no analytic background follows). The optional decoy_qvalue and call from "
                        "-species_call decoy are experimental and not calibrated", false, true);
  setValidStrings_("species_orientation", ListUtils::create<std::string>("forward,both"));
  // #3c-#3f chemistry v2 for -digest_out (src/Digest.h). Off by default: at
  // these defaults -digest_out is 1.11's. Not validated on held-out data;
  // the shipped v2 table and calibration are unfitted priors until the DEV
  // regeneration on the release candidate.
  registerStringOption_("digest_models_version", "<v>", "shipped",
                        "Shipped protease models of -digest_out: 'shipped' (1.11) or 'v2' (detection, "
                        "LysargiNase and Asp-N_ambic rows, pooled specificity; not validated on held-out data)",
                        false, true);
  setValidStrings_("digest_models_version", ListUtils::create<std::string>("shipped,v2"));
  registerStringOption_("digest_detection", "<mode>", "none",
                        "Per-instrument detection weights of -digest_out from the model table: 'shipped' "
                        "applies them and calls timsTOF runs instead of withholding them (needs a v2 table; "
                        "not validated on held-out data); 'none' = 1.11",
                        false, true);
  setValidStrings_("digest_detection", ListUtils::create<std::string>("none,shipped"));
  registerStringOption_("digest_flank2", "<mode>", "off",
                        "Two-residue flank model of -digest_out: 'auto' scores the flank sums m(P2) + m(P1) when "
                        "the P1 counts are too few or y1 is cut off (not validated on held-out data); 'off' = 1.11",
                        false, true);
  setValidStrings_("digest_flank2", ListUtils::create<std::string>("off,auto"));
  registerDoubleOption_("digest_min_confidence", "<f>", 0.0,
                        "Withhold a -digest_out call whose calibrated p_correct is below this (no_call "
                        "low_confidence); 0 = off. Not validated on held-out data", false, true);
  setMinFloat_("digest_min_confidence", 0.0);
  setMaxFloat_("digest_min_confidence", 1.0);
  registerInputFile_("digest_calibration", "<file>", "",
                     "Calibration of p_correct for -digest_out (columns feature, coef). Default: the shipped "
                     "digest_calibration.tsv when p_correct is written", false, true);
  setValidFormats_("digest_calibration", ListUtils::create<std::string>("tsv"));
  // 1.13 digqual (backlog 23): digestion quality rows of -digest_out. Off by
  // default: without it -digest_out is the 1.12 report byte for byte.
  registerStringOption_("digest_quality", "<enzyme>", "",
                        "Append missed-cleavage and non-specific-end measurements for this enzyme to -digest_out: "
                        "a model name of the protease table (e.g. Trypsin) or 'auto' (the report's call). "
                        "Experimental; empty = off",
                        false, true);
  // #3g the alkylation call. Since feedback 202dbcf4 read off the tags
  // alone (src/AlkylationTags.h, no database); the reconciler's placements
  // (src/AlkylationCall.h) refine it when there is a database. Opt-in; every
  // other output is the same with or without it.
  registerOutputFile_("alkylation_out", "<file>", "",
                      "Report which reagent alkylated the cysteines (or none). No database is needed: the call is "
                      "read off the C residues in the tags (a second tagging pass with unmodified C and one C edge "
                      "per reagent). With -recon_fasta, -fasta or -alkylation_proteome the placements of single-Cys "
                      "peptides on that database are added. A reagent whose C has the mass of two residues "
                      "(Carbamidomethyl = C + G, Propionamide = A + C) is only a candidate from the tags (no_call "
                      "alias_needs_database) and is called when those placements agree. Votes per C form and the call; "
                      "give -extension (tested with -tag_length 4 -extension 6), without it few spectra vote",
                      false);
  setValidFormats_("alkylation_out", ListUtils::create<std::string>("tsv"));
  registerStringOption_("alkylation_proteome", "<name>", "auto",
                        "Database that -alkylation_out places single-Cys peptides on, to refine the tag call. auto: "
                        "-recon_fasta or -fasta when given, else none (tags only). A FASTA file (.gz allowed), or "
                        "human, mouse, yeast, ecoli for the shipped UniProt reference proteomes (reviewed entries; "
                        "share/FASTag/alkylation, release in its proteomes.tsv). Tags place on those from 8 residues "
                        "(human, mouse) or 7 (yeast, ecoli): give -tag_length 8 or 7",
                        false, true);
  registerIntOption_("alkylation_min_spectra", "<n>", 10,
                     "Spectra (votes, or binned placements) an alkylation call needs, in total and for the called class", false, true);
  setMinInt_("alkylation_min_spectra", 1);
  registerDoubleOption_("alkylation_min_share", "<f>", 0.6,
                        "Share of the votes (or binned placements) an alkylation call needs", false, true);
  setMinFloat_("alkylation_min_share", 0.0);
  setMaxFloat_("alkylation_min_share", 1.0);
  registerDoubleOption_("alkylation_window", "<Da>", 0.0,
                        "Window of the -alkylation_out placements around each Cys form mass (with a database only); "
                        "0 = 0.02 Da on a ppm run, 0.5 Da on a run with a Da fragment tolerance", false, true);
  setMinFloat_("alkylation_window", 0.0);
  // 1.13 #22: the database-free alkylation call (src/AlkylationTags.h),
  // from a second, unwritten tagging pass with alternative C edges.
  // Opt-in; every other output is the same with or without it.
  registerOutputFile_("alkylation_tags_out", "<file>", "",
                      "Experimental (held-out test passed at the margin: 40 of 57 runs called, 37 right; "
                      "unalkylated runs are rarely called): report which reagent alkylated the cysteines (or none) without a database, "
                      "from a second tagging pass with unmodified C and one alternative C edge per reagent "
                      "(Carbamidomethyl, Propionamide, Nethylmaleimide, Methylthio, Carboxymethyl): votes per "
                      "C form inside tags and the call. Use with -extension (measured with -tag_length 4 -extension 6): "
                      "without it few spectra vote",
                      false, true);
  setValidFormats_("alkylation_tags_out", ListUtils::create<std::string>("tsv"));
  // Wave 2026-12-02 (alkylation-dbfree): the run-level alias budget of the
  // database-free call (src/AlkylationTags.h, Budget). Opt-in; 0 = off, and
  // every output is the same as without the option.
  registerDoubleOption_("alkylation_alias_budget", "<kappa>", 0.0,
                        "Experimental, opt-in (preregistered held-out test passed 2026-12-05; not a default): let the "
                        "database-free alkylation "
                        "call name Carbamidomethyl or Propionamide, whose edges an unmodified C plus G or A reads exactly. "
                        "Such an alias needs unmodified cysteines, which vote for themselves: readings of the form above "
                        "<kappa> times the unmodified-C votes (over the background of the other forms) count. Only "
                        "aliases with an unmodified C are bounded (at ppm tolerances); a run without unmodified-C votes "
                        "gets a budget of 1 (almost every reading counts). 0 = off "
                        "(the form stays a candidate that needs a database); 0.5 is the value tried on development data",
                        false, true);
  setMinFloat_("alkylation_alias_budget", 0.0);
  // Wave 2026-12-02 phase 2: two more opt-in rules of the database-free call.
  registerStringOption_("alkylation_resolved_alias", "<on|off>", "off",
                        "Experimental, opt-in (held-out test inconclusive: too few public NEM runs): a C-form vote whose "
                        "edge a pair alias also reads "
                        "(N + N, M + P for Nethylmaleimide) counts when the form's immonium ion is in the spectrum and "
                        "the pair's internal a-ion, which the tolerance resolves from it, is not; off, the pair's own "
                        "immonium ions must be seeable and absent, which a scan from 100 m/z cannot show for N or P",
                        false, true);
  setValidStrings_("alkylation_resolved_alias", ListUtils::create<std::string>("on,off"));
  registerDoubleOption_("alkylation_immonium_gate", "<rho>", 0.0,
                        "Experimental, opt-in (held-out: no right call lost): a database-free reagent call needs at least "
                        "<rho> of "
                        "the form's readings whose spectrum could hold its C immonium ion to hold it (judged from 20 "
                        "such readings, and only when at least 20 readings could show the F or Y immonium ion and 0.1 "
                        "of those show one; else, e.g. timsTOF or scans above the ion, the call is left as it is); "
                        "else no_call immonium_absent. 0 = off",
                        false, true);
  setMinFloat_("alkylation_immonium_gate", 0.0);
  setMaxFloat_("alkylation_immonium_gate", 1.0);
  // ---- 1.12 F: options ----
  // #11 phase A: the per-spectrum census. Opt-in; every other output is
  // the same with or without it (src/Census.h).
  registerFlag_("census",
                "Write a census: one row per MS2 spectrum read (status, peak and tag "
                "facts, tagged or not) to <out> with its extension replaced by "
                ".census.tsv, and a run summary to .census_summary.tsv. A status "
                "is not a quality call. Subsampling counts input spectra of all "
                "MS levels");
  registerOutputFile_("census_out", "<file>", "",
                      "Per-spectrum census table. Default: <out> with its "
                      "extension replaced by .census.tsv", false);
  setValidFormats_("census_out", ListUtils::create<std::string>("tsv"));
  registerOutputFile_("census_summary_out", "<file>", "",
                      "Census run summary (section, key, value, n, description). "
                      "Default: <out> with its extension replaced by "
                      ".census_summary.tsv", false);
  setValidFormats_("census_summary_out", ListUtils::create<std::string>("tsv"));
  // #11 phase B: the ids join (src/CensusIds.h). Without -census_ids the
  // census is phase A's, byte for byte.
  registerInputFile_("census_ids", "<file>", "",
                     "Identifications of -in (idXML or mzid) for -census: adds the columns identified "
                     "(1, 0, empty = unknown) and triage, and a census_ids section to the summary. A "
                     "spectrum is identified by a target hit whose q-value passes -census_ids_fdr; a "
                     "file without q-values is refused (filter it with IDFilter first)", false);
  setValidFormats_("census_ids", ListUtils::create<std::string>("idXML,mzid"));
  // 1.16: files without q-values (Mascot mzid: homology threshold, no decoys).
  registerStringOption_("census_ids_accept", "<rule>", "qvalue",
                        "Which hits of -census_ids identify their spectrum: qvalue (a target hit with a q-value "
                        "<= -census_ids_fdr), threshold (a target hit the file marks as passing its own "
                        "threshold, mzid passThreshold; no FDR is estimated) or all (every target hit in the file)",
                        false, true);
  setValidStrings_("census_ids_accept", ListUtils::create<std::string>("qvalue,threshold,all"));
  registerDoubleOption_("census_ids_fdr", "<f>", FASTag::CensusIds::DEFAULT_FDR,
                        "q-value a target hit of -census_ids needs to identify its spectrum", false, true);
  setMinFloat_("census_ids_fdr", 0.0);
  setMaxFloat_("census_ids_fdr", 1.0);
  registerDoubleOption_("census_triage_evalue", "<f>", FASTag::CensusIds::DEFAULT_TRIAGE_EVALUE,
                        "best_evalue at or below which an unidentified tagged or placed spectrum is a "
                        "triage candidate (an E-value threshold, not a quality call)", false, true);
  setMinFloat_("census_triage_evalue", 0.0);
  // ---- 1.16 QC: options ----
  // Item 2: the run QC report (src/RunQC.h). Opt-in; every other output is
  // the same with or without it.
  registerOutputFile_("qc_out", "<file>", "",
                      "Write a run QC report (section, key, value, n, description): spectra per MS level and "
                      "analyzer class (ITMS/FTMS/TOF), resolution stated by the file or measured as m/z / FWHM on "
                      "profile spectra, precursor charge histogram, isobaric reporter kits (TMT, iTRAQ: present, "
                      "absent, not assessable), tag yield (E <= 0.01) and MS2 redundancy. A name ending in "
                      ".mzQC writes the metrics with a PSI-MS term as mzQC 1.0.0 instead", false);
  setValidFormats_("qc_out", ListUtils::create<std::string>("tsv,mzqc"));
  // 1.20.1 (G14, owner Q28): the parameters in force, as an INI (opt-in).
  registerOutputFile_("params_out", "<file>", "",
                      "Write the parameters this run used as an INI (TOPP ParamXML, with the FASTag version): "
                      "every option's value, with the shortlist recipe's values filled in and -shortlist_defaults "
                      "plain, so that -ini <file> repeats the run's results (its shortlist header then lists the "
                      "recipe's values as given). An INI cannot mark a value equal to the default as "
                      "given: where FASTag decides by that (the automatic complement window, -shortlist_specificity "
                      "with -shortlist_protease auto), give that option on the command line too. Not with -stream or "
                      "the modes that tag nothing (-probe_input, -dump_spectrum, -data_paths, -qc_read, -qc_merge)",
                      false, true);
  setValidFormats_("params_out", ListUtils::create<std::string>("ini"));
  // 1.16 item 4: a one-to-one label join (src/CensusIds.h, exact mode).
  // 1.18: the PSM estimate (src/RunQC.h psmEstimate()), opt-in, TSV only.
  registerFlag_("qc_psm_estimate",
                "With -qc_out: also estimate the identified MS2 (two-bin: tagged and untagged MS2 times the "
                "identification rates of the run's analyser class, FTMS, ITMS or timsTOF, from the shipped "
                "development calibration) with a 90 % interval. Not validated yet: a planning figure",
                true);
  // wave 2026-12-02: the PSM estimate v2 (src/RunQC.h psmEstimate(), data/digest/psm_calibration_v2.tsv).
  registerFlag_("qc_psm_estimate_v2",
                "With -qc_out: the PSM estimate v2 instead (implies -qc_psm_estimate): MS2 with fewer than 15 "
                "peaks get their own identification rate (0), and a run whose tag yield (of the other MS2) lies far "
                "below its class's development range (no fragment signal) is reported as "
                "qc_failure instead of a number. Development calibration, not validated: a planning figure; the level "
                "does not carry over between labs (anchor it with -qc_psm_calibration)",
                true);
  registerInputFile_("qc_psm_calibration", "<file>", "",
                     "With -qc_out: the PSM estimate from this calibration table instead of the shipped one "
                     "(implies -qc_psm_estimate; a table with p_sparse is a v2 table), e.g. one made by "
                     "tools/psm_anchor.py from a few searched runs of the same lab and instrument: the shipped "
                     "level does not carry over between labs. TSV only (not in an .mzQC report)",
                     false, true);
  setValidFormats_("qc_psm_calibration", ListUtils::create<std::string>("tsv"));
  // 1.18: reading mzQC (src/MzQCRead.h, OpenMS's MzQCFile::load). Two modes that tag nothing.
  registerInputFileList_("qc_merge", "<files>", StringList(),
                         "Combine the run QC of several runs: read these mzQC files (e.g. FASTag's -qc_out "
                         "<name>.mzQC) and write -qc_merge_out and/or -qc_merge_tsv; tags nothing, needs no -in "
                         "or -out. At least two runs; each run once",
                         false);
  setValidFormats_("qc_merge", ListUtils::create<std::string>("mzqc"));
  registerOutputFile_("qc_merge_out", "<file>", "",
                      "With -qc_merge: one mzQC file with every run's runQuality as read and a setQuality with the "
                      "five-number summary (min, Q1, median, Q3, max) across the runs of each PSI-MS metric that "
                      "is a single number",
                      false);
  setValidFormats_("qc_merge_out", ListUtils::create<std::string>("mzqc"));
  registerOutputFile_("qc_merge_tsv", "<file>", "",
                      "With -qc_merge: a comparison table, one row per summarised metric (accession, name, unit), "
                      "one column per run, then n, min, q1, median, q3 and max",
                      false);
  setValidFormats_("qc_merge_tsv", ListUtils::create<std::string>("tsv"));
  registerInputFile_("qc_read", "<file>", "",
                     "Print the run QC of this mzQC file (one runQuality) as the rows of the -qc_out TSV that its "
                     "PSI-MS metrics give back, and exit (the desktop app reads .mzQC reports with it); needs no "
                     "-in or -out",
                     false, true);
  setValidFormats_("qc_read", ListUtils::create<std::string>("mzqc"));
  registerFlag_("census_ids_exact",
                "Join -census_ids one-to-one: native ids only (no scan-number fallback); refuse the file when "
                "any reference names no MS2 spectrum of -in, a spectrum has two identifications, a hit has no "
                "target/decoy annotation, or the file names no run or another run than -in", true);
  // 1.16 item 4: the identifiability score (src/CensusScore.h).
  registerFlag_("census_score",
                "Add an identifiability score to the census: the columns pre_best_evalue, pre_best_len, "
                "pre_best_mean_conf and pre_tag_cover (the best tag before any database filter) and "
                "ident_score, a frozen logistic model on per-run ranks of census features that orders the "
                "MS2 spectra by how likely a standard database search identifies them (a ranking, not a "
                "probability or a quality call). Defined for every census status");
  registerOutputFile_("census_sorted_out", "<file>", "",
                      "With -census_score: the census rows ordered by ident_score, highest first, with a "
                      "leading ident_rank column", false);
  setValidFormats_("census_sorted_out", ListUtils::create<std::string>("tsv"));
  // Opt-in (wave 2026-12-02, backlog "census res_cover on near-palindromes"): src/Census.h mirrorConflict.
  registerFlag_("census_mirror_check",
                "Census res_cover with -fasta: when two tags of a spectrum whose orientation comes from the "
                "database place the same residues as mirror images (a near-palindromic stretch, read as a y "
                "ion series by one tag and as a b series by the other), fold the spectrum's tags as if an "
                "orientation were unresolved: res_cover is then a lower bound and res_cover_exact 0. Off: "
                "every database orientation is trusted, and such a spectrum can count residues twice",
                true);
  // ---- 1.12 G: options ----
  // G1: the two machine interfaces of the desktop GUI (src/InputProbe.h).
  // Each prints JSON lines to stdout, writes no file and exits without
  // tagging; the GUI finds them in --helphelp. Empty (the default) runs
  // FASTag as before.
  registerInputFile_("probe_input", "<file>", "",
                     "Print the metadata of this spectra file (mzML, mzpeak or MGF) as JSON lines "
                     "and exit: instrument and MS2 analyzer, activation, spectrum counts, "
                     "centroid/profile, mzML index state, the acquisition check's call and, with "
                     "-fasta, its protein and decoy counts. A FASTA file (.fasta, .fa, .faa, .fas) alone gives "
                     "only those counts. Reads metadata only; needs no -in or -out",
                     false, true);
  registerStringOption_("dump_spectrum", "<nativeId>", "",
                        "Print the peaks FASTag tags of the spectrum of -in with this native ID (after "
                        "centroiding, the precursor cut, deisotoping and the peak budget, under the "
                        "options given) as JSON lines and exit; needs no -out. Prepares the "
                        "given precursor at its charge (or 2+) only",
                        false, true);
  // The desktop app's capability check: its presence in --helphelp says this
  // FASTag reports its data folders and reads -alkylation_proteome auto as
  // no database (the GUI's check before a run follows what it prints).
  registerFlag_("data_paths",
                "Print, as one JSON line, the folders this FASTag reads its shipped data from (digest "
                "data, alkylation proteomes; after FASTAG_DIGEST_DIR and FASTAG_ALKYLATION_DIR), the "
                "digest folders looked in, the shipped proteomes present, and what -alkylation_proteome "
                "auto reads without a database (none), and exit; needs no -in or -out",
                true);
  // ---- 1.16: options ----
  // Mass-shift survey: -delta_out's site and name columns.
  registerDoubleOption_("delta_name_tolerance", "<tol>", 10.0,
                        "Tolerance of the -delta_out unimod and psimod columns: a catalogue entry names a row "
                        "when its mass is within this of the row's delta (on a residue the row's spectra "
                        "localized); in -delta_name_tolerance_unit",
                        false, true);
  setMinFloat_("delta_name_tolerance", 0.0);
  registerStringOption_("delta_name_tolerance_unit", "<unit>", "ppm",
                        "Unit of -delta_name_tolerance: ppm of the median peptide mass of the row's spectra "
                        "(a gap carries the error of a flank, on the peptide's mass scale), or Da",
                        false, true);
  setValidStrings_("delta_name_tolerance_unit", ListUtils::create<std::string>("ppm,Da"));
  registerDoubleOption_("delta_group", "<Da>", 0.004,
                        "Group -delta_out's 0.5 mDa bins into rows: the most populated bin takes every bin "
                        "within this many Da, then the next, without chaining, so one shift is one row and "
                        "every sampled spectrum is counted in exactly one row. 0 = the 1.15 rows (a local "
                        "maximum and its two smaller neighbours)",
                        false, true);
  setMinFloat_("delta_group", 0.0);
  registerOutputFile_("delta_spectra_out", "<file>", "",
                      "The -delta_out sample of every spectrum (requires -delta_out): native ID, its gap, "
                      "the row it is counted in, the interpretation, the placement's peptide, the site "
                      "and whether it is localized. Candidates, NOT identifications",
                      false, true);
  setValidFormats_("delta_spectra_out", ListUtils::create<std::string>("tsv"));
  registerDoubleOption_("recon_sub_tolerance", "<tol>", 5.0,
                        "Tolerance of a substitution reading (sub:X->Y) of a reconciled gap, never looser "
                        "than -fragment_tolerance: residue mass differences are dense at the mDa scale. "
                        "In -recon_sub_tolerance_unit; 0 = -fragment_tolerance (1.15)",
                        false, true);
  setMinFloat_("recon_sub_tolerance", 0.0);
  registerStringOption_("recon_sub_tolerance_unit", "<unit>", "ppm",
                        "Unit of -recon_sub_tolerance: ppm of the flank the gap is on (as the "
                        "modification reading), or Da",
                        false, true);
  setValidStrings_("recon_sub_tolerance_unit", ListUtils::create<std::string>("ppm,Da"));
  // 1.16b survey rules (README "Mass-shift survey").
  registerStringOption_("delta_select", "<rule>", "min_delta",
                        "How a spectrum's -delta_out sample is chosen: min_delta (the lowest-E-value placed tag's "
                        "smallest-|delta| placement, 1.15) or consensus (the placement the most placed tags agree "
                        "with: same peptide, gap within 0.05 Da)",
                        false, true);
  setValidStrings_("delta_select", ListUtils::create<std::string>("min_delta,consensus"));
  registerStringOption_("delta_loc_model", "<model>", "strict",
                        "How -delta_out localizes a sample's gap: count (every matched ion and charge, 1.16a), "
                        "unique (a site's distinct matched peaks) or strict (unique, and a shifted ion's peak "
                        "that is an H2O/NH3 loss satellite of an observed unshifted ion does not count)",
                        false, true);
  setValidStrings_("delta_loc_model", ListUtils::create<std::string>("count,unique,strict"));
  registerIntOption_("delta_loc_min_evidence", "<n>", 2,
                     "Site-determining evidence (the lead over the best rival site, in ions or, under unique "
                     "and strict, peaks) a -delta_out gap needs to be fragment-localized; below it, ambiguous. "
                     "1 = 1.16a",
                     false, true);
  setMinInt_("delta_loc_min_evidence", 1);
  registerDoubleOption_("delta_loc_null", "<Th>", 0.0,
                        "-delta_spectra_out null_class / null_evidence: also localize each sample's gap on the "
                        "spectrum's peaks moved by this many Th (the false-localization null); 0 = off",
                        false, true);
  setMinFloat_("delta_loc_null", 0.0);
  registerStringOption_("delta_isotope_flank", "<flank>", "precursor",
                        "-delta_out's isotope_error reading: precursor (only on rows with at least half of their "
                        "gaps on the precursor-derived flank, where a precursor isotope error lands) or any "
                        "(1.16a)",
                        false, true);
  setValidStrings_("delta_isotope_flank", ListUtils::create<std::string>("precursor,any"));
  registerDoubleOption_("delta_isobar_tolerance", "<Da>", 0.001,
                        "-delta_out's isobars column: the members (catalogue names, substitutions on the row's "
                        "sites, sums of two common modifications) within this many Da of the row's best name",
                        false, true);
  setMinFloat_("delta_isobar_tolerance", 0.0);
  registerOutputFile_("delta_counts_out", "<file>", "",
                      "The run's survey reconciliation (requires -delta_out): MS2 read, tagged, placed, "
                      "clamped, samples exact / gapped / terminal, localization and observation classes, rows "
                      "and the sums that must hold, as key/value TSV",
                      false, true);
  setValidFormats_("delta_counts_out", ListUtils::create<std::string>("tsv"));
}

bool TOPPFASTag::optionNonDefault_(const std::string& name) const
{
  const ParameterInformation& e = findEntry_(name);
  switch (e.type)
  {
    case ParameterInformation::FLAG: return getFlag_(name);
    case ParameterInformation::INT: return getIntOption_(name) != static_cast<int>(e.default_value);
    case ParameterInformation::DOUBLE: return getDoubleOption_(name) != static_cast<double>(e.default_value);
    case ParameterInformation::INTLIST: return getIntList_(name) != e.default_value.toIntVector();
    // 1.18: -qc_merge is the first input-file list.
    case ParameterInformation::STRINGLIST:
    case ParameterInformation::INPUT_FILE_LIST:
    case ParameterInformation::OUTPUT_FILE_LIST: return getStringList_(name) != e.default_value.toStringVector();
    case ParameterInformation::DOUBLELIST: return getDoubleList_(name) != e.default_value.toDoubleVector();
    default: return stringOption_(name) != static_cast<std::string>(e.default_value);
  }
}

int TOPPFASTag::intOption_(const std::string& name) const
{
  const auto it = recipe_int_.find(name);
  return it != recipe_int_.end() ? it->second : getIntOption_(name);
}

bool TOPPFASTag::writeParamsOut_(const std::string& path) const
{
  const std::string loc = getIniLocation_();  // "FASTag:1:"
  const Param& in_force = getParam_();
  Param ini;
  for (auto it = in_force.begin(); it != in_force.end(); ++it)
  {
    const std::string name = it.getName();
    // TOPP's own file actions are not run parameters.
    if (name == "ini" || name == "write_ini" || name == "write_ctd" || name == "write_cwl" || name == "write_json"
        || name == "params_out")
      continue;
    ini.setValue(loc + name, it->value, it->description, std::vector<std::string>(it->tags.begin(), it->tags.end()));
    if (!it->valid_strings.empty()) ini.setValidStrings(loc + name, it->valid_strings);
  }
  if (in_force.exists("params_out")) ini.setValue(loc + "params_out", "", in_force.getDescription("params_out"),
                                                   std::vector<std::string>{"advanced", "output file"});
  // The shortlist recipe's values, and plain: -ini then gives them as set.
  if (recipe_on_)
  {
    for (const auto& [name, v] : recipe_int_) ini.setValue(loc + name, v, in_force.getDescription(name));
    if (recipe_gapped_) ini.setValue(loc + "shortlist_gapped", "true", in_force.getDescription("shortlist_gapped"));
    if (recipe_evalue_) ini.setValue(loc + "shortlist_max_evalue", 10.0, in_force.getDescription("shortlist_max_evalue"));
    ini.setValue(loc + "shortlist_defaults", "plain", in_force.getDescription("shortlist_defaults"));
  }
  // As -write_ini: the tool's version beside its instance.
  const std::string tool = loc.substr(0, loc.find(':'));
  ini.setValue(tool + ":version", version_, "Version of the tool that wrote this file (-params_out).");
  try
  {
    ParamXMLFile().store(path, ini);
  }
  catch (const Exception::BaseException&)
  {
    return false;
  }
  return true;
}

bool TOPPFASTag::optionGiven_(const std::string& name) const
{
  return g_cli_options.count(name) > 0 || optionNonDefault_(name);
}

bool TOPPFASTag::registeredNonDefault_(const std::string& name) const
{
  const ParameterInformation* e = nullptr;
  try { e = &findEntry_(name); }
  catch (const Exception::UnregisteredParameter&) { return false; }
  if (e->type == ParameterInformation::INTLIST) return getIntList_(name) != e->default_value.toIntVector();
  return optionNonDefault_(name);
}

bool TOPPFASTag::resolveMods_(const StringList& names, bool variable, std::vector<FASTag::ModSpec>& out,
                  StringList& kept, double* term_n, double* term_c)
{
  bool all_known = true;
  // Fetched on the first name, not up front: building the database parses
  // all of UniMod, 0.04 s of serial start-up that a run naming no
  // modification (-fixed_modifications "") never uses.
  const ModificationsDB* db = nullptr;
  for (const std::string& nm : names)
  {
    if (nm.empty()) continue;
    if (!db) db = ModificationsDB::getInstance();
    const ResidueModification* mod = nullptr;
    try { mod = db->getModification(nm); }
    catch (Exception::BaseException&)
    {
      OPENMS_LOG_ERROR << "Unknown modification '" << nm << "' (not in OpenMS's "
                          "ModificationsDB; names look like 'Oxidation (M)')." << std::endl;
      all_known = false;
      continue;
    }
    if (!mod) continue;
    if (mod->getTermSpecificity() != ResidueModification::ANYWHERE)
    {
      OPENMS_LOG_INFO << "Modification '" << nm << "' is terminal; it is absorbed "
                         "into the reported flanking masses and not annotated "
                         "per-residue." << std::endl;
      if (term_n && mod->getOrigin() == 'X')
      {
        if (mod->getTermSpecificity() == ResidueModification::N_TERM)
          *term_n += mod->getDiffMonoMass();
        else if (mod->getTermSpecificity() == ResidueModification::C_TERM)
          *term_c += mod->getDiffMonoMass();
      }
      continue;
    }
    const char origin = mod->getOrigin();
    if (origin < 'A' || origin > 'Z')
    {
      OPENMS_LOG_WARN << "Modification '" << nm << "' has no single-residue origin; "
                         "ignoring." << std::endl;
      continue;
    }
    FASTag::ModSpec ms;
    ms.residue = (origin == 'I') ? 'L' : origin;  // I is folded to L in the alphabet
    ms.delta = mod->getDiffMonoMass();
    ms.name = mod->getId();
    ms.variable = variable;
    out.push_back(ms);
    kept.push_back(mod->getFullId());
  }
  return all_known;
}
