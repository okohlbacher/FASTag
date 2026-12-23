# FASTag test specification

Status: 2026-11-30, FASTag 1.16.6. This is the human half of the spec. The
machine half is [test/spec/matrix.yaml](../test/spec/matrix.yaml): every item
below has an ID there, with the tests that cover it.
[test/spec/coverage.py](../test/spec/coverage.py) checks each of those
references and reports the IDs that nothing covers. `ctest -R spec_coverage_test`
fails when an item of the matrix has no row here or this document names an ID
the matrix lacks.

Goal: every mode, every input and every output of the CLI is tested against a
stated oracle, on every platform FASTag ships for. The GUI must show every
result a run writes, and every number it shows must equal the file.

## 1. Scope and rules

- **What is tested.** The CLI (`FASTag`) has 203 options in 30 groups
  (`gui/src/params.generated.json`, `gui/src/paramLayout.ts` SECTIONS), 7
  workflows and 5 auxiliary modes. The desktop app has 4 Setup steps, 10
  Results tabs with their sub-views, History, Batch, Help and Feedback, in
  2 themes and at several window sizes.
- **Public data only.** Small fixtures live in the repository
  (`test/fixtures`, see its README). Larger files are pinned by URL and sha256
  (section 3). No private or vendor-confidential file is used.
- **CI runs on GitHub-hosted runners only.** There are three tiers (6.6):
  - **Pull requests.** The fast tier runs inside ctest
    (`spec_fast_test`, about 10 s, offline).
  - **The CLI matrix.** `.github/workflows/test-matrix.yml` runs on four
    platforms, nightly and on dispatch.
  - **The GUI matrix.** `.github/workflows/gui-matrix.yml` runs the real app
    on Linux and Windows and the replay on macOS. It is a target of its own:
    a release candidate (dispatch with `candidate=true`), a pull request
    labelled `gui-full-test`, or a dispatch. It never runs nightly or on
    every pull request.

  The CLI matrix gates no release. The GUI matrix does since 2026-12-04 (owner
  decision, "Release gates: GUI only"): a tag is published only after the
  candidate's GUI matrix passed on its tree (doc/CI.md, "The GUI release gate").
- **Test changes and fixes are kept apart.** A defect the new tests find is
  not fixed on the test branch. It goes to `output/test-spec/DEFECTS.md`
  with a repro, and the test marks it as a known defect: `xfail` in the
  matrix, `test.fail` in Playwright, or `KNOWN_GAPS` in the oracle. The test
  then fails as soon as the defect is fixed, so the marker is removed together
  with the fix.

## 2. Oracles

Every item names what decides pass or fail:

| Oracle | What it checks | Where |
|---|---|---|
| **byte identity** | Two runs that must agree write the same bytes, after masking timing and thread rows. Examples: the same run twice, `-threads 1` against `-threads 4`, `-write_ini` then `-ini`, the GUI's run against the CLI running the GUI's argv, the release baseline. | `same_as` in the matrix, `contracts.compare`; `baseline_identity_test`, `score_identity_test`, `prune_selftest_test` (the pruned seed walk against the unpruned one in the same build, not against a baseline) |
| **contract** | An output file on its own. It parses. Its header is the documented one, including the columns that the run's options add, in the CLI's order (`src/FASTagReports.cpp` `tagHeader_`). Its values are in their domains. Examples: confidences in [0,1], `res_conf` with one value per residue, a ProForma string spelling the tag (I/L as J), an E-value at or below `-max_evalue` (with the gap penalty taken off for gapped rows), at most `-max_tags` tags per spectrum, tag lengths within seed + 2 × extension, every `check_*` row `ok`. | `test/spec/contracts.py` `CONTRACTS`, `TABLES` |
| **invariant** | A relation between outputs, or between an output and stdout. The tag count on stdout, minus the subsumed tags, equals the rows of `-out`. The census has one row per MS/MS spectrum (`ms2_total`), and its status counts equal the summary's `count_*`. The ranking is a permutation of the census with ranks 1..N. Glyco rows match the `Glyco:` line. Every placed spectrum carries a reported tag (and with `-keep_subsumed_tags`, every placed tag). Every kept shortlist protein is in the reduced FASTA, which the engine configuration names. `-out_spectra` holds exactly the spectra with tags. Every `-> file` on stdout exists. | `contracts.INVARIANTS` |
| **error contract** | A refusal or failure. It gives the documented exit code (README "Exit codes": 1, 2, 3, 4, 5, 6, 11, 13) and names the reason, and the fix where the CLI gives one, on stderr. A refusal before tagging leaves no output behind (`no_files`). A failed run writes nothing (from 1.16.6): exit 13 (an empty shortlist) leaves no output at all, and the case asserts exactly that. | `expect.exit`, `stderr`, `no_files`, `absent` |
| **alternatives** | Builds differ in what they can read: a Thermo `.raw` needs the .NET runtime, a Bruker `.d` needs OpenTIMS. Such a case passes only if it ends in one of its documented branches (read, or the named refusal). The branch taken goes to `_branch.txt` and the results JSON. A refusal branch marked `unless_capability` is not acceptable when the runner is told that the build has that reader (`--capability thermo --capability bruker`). test-matrix.yml passes both for every bundle, because they all ship the readers, so a broken reader fails. | `expect.alternatives` |
| **CLI = GUI** | Each workflow has a CLI reference case (`gui_ref` in the matrix). The argv the GUI starts for that workflow must give the CLI the same settings as that case. `oracle.normalizeArgv` decides this:<br>• it leaves out `-out`, `-threads`, `-progress_events`, `-data_paths` and options at their CLI default;<br>• a repeated option counts by its last value;<br>• an option the manifest does not know stays in, marked `?`;<br>• input files, `-in` included, are compared by their content hash on the real app, and by name in the replay, whose paths are virtual.<br>On macOS the argv comes from the shipped Rust `build_args`, built in gui-matrix.yml. Only the workflows' default settings are compared: a changed Settings value relies on `cli-consistency.test.tsx` (open gap). The live replay (macOS) checks this on the request the GUI sends. The real-app specs (Linux, Windows) check it on the argv History recorded. Both also check that the same outputs are asked for, option by option. A GUI run, re-run on the CLI from its History argv, writes byte-identical TSV, JSON and FASTA files. | `replay.spec.ts` (live), `visibility.test.mjs`, `cli-consistency.test.tsx` |
| **visibility** | Every output of a run can be reached in Results, as a view or as a file row with Reveal and Open. A file row needs both buttons for that very path. A disclosure needs rows once it is open. A segment needs to select. The probe waits until the selected tab's panel has settled. The real-app spec also fails when the run wrote a file that no option of its argv names, so the oracle cannot miss it. | `gui/e2e-real/oracle.mjs` |
| **number equality** | The totals the GUI shows equal the files:<br>• "Showing X of Y": Y equals the tag rows.<br>• "N rows" of the shortlist, triage, glyco, placement and mass-shift tables equals the file rows. The count is read from the selected segment's own table. The mass-shift tables list shifts of 0.5 Da or more (`results/unshifted.tsx`), and the line under each table must count the rest.<br>• The QC page shows `count_ms2` and the instrument, matched as whole tokens: 139 does not match 1,139.<br>• The species ranking has one row per file row. The top taxon (or "No single leader" on a tie) and its spectra are those of the file.<br>• The Overview shows the log's MS/MS count.<br>A file that cannot be read is a failure, not an empty comparison. | `oracle.numbers`, `compareNumbers` |
| **metamorphic** | Relations that hold without a known answer. Tag filters commute. Raising the E-value cutoff only adds rows. An export holds what the view shows. | `pw:p3.spec.ts` |

## 3. Fixtures

All of them are public. The table lists the ones the spec runner uses. In-repo
files are described in `test/fixtures/README.md`.

| ID (matrix `fixtures`) | Source | Use |
|---|---|---|
| ecoli-mzml, ecoli-mgf | `test/fixtures/Ecoli_MS2_small.{mzML,mgf}`, 139 MS2 spectra (OpenMS example data; LTQ Orbitrap XL, ITMS MS2) | every workflow; the format equivalence check |
| ecoli-fasta, shortlist-fasta | `test/fixtures/Ecoli_MS2_small.fasta`, `Ecoli_shortlist.fasta` | filter, placement, shortlist, background |
| shortlist-fasta-rev | derived: every sequence reversed | entrapment database |
| ecoli-mzml-gz, ecoli-mgf-gz, shortlist-fasta-gz | derived: gzip with mtime 0 | gzip-compressed spectra read; the FASTA.gz refusal |
| ecoli-mzml-odd-name | derived: a copy named `E coli run (copy) é.mzML` | paths with spaces and non-ASCII characters |
| ecoli-mzml-truncated, ecoli-mzml-gz-truncated, ecoli-mzml-bz2, empty-mzml | derived | corrupt, compressed and empty inputs |
| census-edge, dia-like, profile-ms2, prm-like, ddapasef-empty, sciex-mzml, sciex-mzid | `test/fixtures` | census statuses, the DIA refusal, profile MS2, PRM, a run with no MS2, SCIEX metadata and its deposited Mascot mzid |
| bruker-d, bruker-dzip | `test/fixtures/bruker/PXD040281_SA_02_trim.d`, and a zip of it | timsTOF input |
| mzpeak-small | OpenMS `MzPeakFile_small.mzpeak` at the commit ci.yml pins, sha256 `5af157f1…` | mzPeak input (34 MS2 spectra) |
| thermo-raw | OpenMS `ginkgotoxin-ms-switching.raw` at the same commit, sha256 `ad87e208…` | Thermo input |
| taxonomy index | release `taxonomy-k7-20260901`, `FASTag-taxonomy-k7.tar.gz`, sha256 `520d9322…` | Species and Characterize. test-matrix.yml downloads it beside a CLI that carries none. The spec runner does not download it: locally, set `FASTAG_TAXONOMY_DIR`, or the Species cases skip with that reason. |

Downloads land in `--cache` (default `$TMPDIR/fastag-spec-cache`) and are
checked against their sha256 on every use. A failed download is retried
three times. A wrong checksum, a download that keeps failing, or an in-repo
fixture that is missing fails the case; it is not skipped. Only `--offline`
(ctest) skips the cases that need a download.

## 4. The CLI

### 4.1 Modes and workflows

The workflows are the GUI's seven (doc/GUI-WORKFLOWS.md 1), run with the
values the GUI sends (tasks.ts), so every CLI case of a workflow is also the
reference for its GUI run (7.4). The auxiliary modes are `-probe_input`,
`-dump_spectrum`, `-write_ini`/`-ini`, `-write_ctd`, `--help`/`-version` and
`-stream`.

| ID | Item |
|---|---|
| CLI-M-01 | Tagging (Generate tags, W1): tags table, per-residue confidence |
| CLI-M-02 | Run QC (W2): -qc_out |
| CLI-M-03 | Mass-shift survey (W3) on a FASTA: placements, mass-shift table, per-spectrum, accounting, mass gaps, identifications |
| CLI-M-04 | Mass-shift survey on a shipped proteome (-recon_fasta <name>) |
| CLI-M-05 | Species (W4): -species_out auto ranking from the bundled index |
| CLI-M-06 | Database reduction (W5): shortlist, reduced FASTA, Sage/Comet/MSFragger configuration |
| CLI-M-07 | Identifiability triage (W6) without identifications: census, summary, ranking |
| CLI-M-08 | Triage with identifications (-census_ids idXML/mzid, accept rules) |
| CLI-M-09 | Characterize a run (W7): digest, label, alkylation, glyco, species |
| CLI-M-10 | Database filter (-fasta, -entrapment_fasta, -fasta_proteins) |
| CLI-M-11 | -probe_input metadata probe (JSON lines) |
| CLI-M-12 | -dump_spectrum (JSON), peaks as the tagger sees them |
| CLI-M-13 | -write_ini and -ini |
| CLI-M-14 | -write_ctd |
| CLI-M-15 | --help, --helphelp, -version; README option table |
| CLI-M-16 | Several seed lengths (-tag_length with several lengths) |
| CLI-M-17 | Precursor charge check (-check_header_charge, -check_header_out) |
| CLI-M-18 | Spectra with tags (-out_spectra mzML / mzPeak) |
| CLI-M-19 | Subsampling (-subsample/-subsample_seed) |
| CLI-M-20 | Ion series c/z, a/x, hybrid (ETD, EThcD) |
| CLI-M-22 | Species presence call (-species_call decoy/explain) |
| CLI-M-23 | Resident stream mode (-stream) |

### 4.2 Inputs

Each spectra format runs either against its contract or into its documented
refusal. Of compressed spectra, gzip-compressed mzML and MGF (`.mzML.gz`,
`.mgf.gz`) are read, with the outputs of the decompressed file; every other
compressed input is refused with a reason. A `.gz` is streamed through zlib:
one checking pass keeps access points (a 32 KiB window about every MiB),
the readers then decompress from the point before what they read, each
through a cursor with a ring of its own (1 MiB while the 1 MiB rings in use
stay within 32 MiB, else 64 KiB; random reads are checked through both);
neither the whole text nor an uncompressed copy is held
(`gz_input_cli_test`, `gzip_input_test`, and `test/gz_identity_sweep.sh` by
hand).

| ID | Item |
|---|---|
| CLI-IN-01 | mzML (indexed, Thermo-converted) |
| CLI-IN-02 | MGF |
| CLI-IN-03 | mzPeak (pinned OpenMS archive; FASTag's own archive) |
| CLI-IN-04 | Thermo .raw (pinned OpenMS third-party file) |
| CLI-IN-05 | Bruker timsTOF .d |
| CLI-IN-06 | Bruker .d.zip [the tags of the .d; a stored archive whose text names diaTracer is not read as an mzML header: DDA, not pseudo-DDA] |
| CLI-IN-07 | mzML.gz is read, with the tags of the mzML |
| CLI-IN-08 | MGF.gz is read, with the tags of the MGF |
| CLI-IN-09 | FASTA (filter, entrapment, placement, shortlist background) |
| CLI-IN-10 | FASTA.gz is refused with its reason |
| CLI-IN-11 | Shipped proteomes (human, mouse, yeast, E. coli) |
| CLI-IN-12 | Identifications as idXML (-census_ids) |
| CLI-IN-13 | Identifications as mzIdentML (-census_ids) |
| CLI-IN-14 | Profile-mode MS2 (-pick_profile) |
| CLI-IN-15 | PRM/targeted acquisitions |
| CLI-IN-16 | Raw DIA (refused, exit 11) and pseudo-DDA |
| CLI-IN-17 | SCIEX mzML (paramgroup-only metadata, CR index) |
| CLI-IN-18 | Custom taxonomy (-taxdb, -taxonomy_nodes, -taxonomy_names) |
| CLI-IN-19 | Search-engine template (-search_config_template) |
| CLI-IN-20 | Digest models input (-digest_models; -digest_calibration until 1.20) |
| CLI-IN-21 | Species call parameters (-species_call_params) |

A spectra input (`-in`) that is a regular file (mzML, MGF, their `.gz`,
mzPeak, Thermo .raw, Bruker .d.zip) and changes while a run reads it, by
another file renamed onto it or a write to it, fails the run: CLI-E-16 to
CLI-E-20 (4.5, which says which of these formats are tested). A Bruker .d
folder is not checked: a change to it during the run does not fail the run.
Neither does a change to any other input (FASTA, identifications, taxonomy,
models, parameter files), which nothing checks.

### 4.3 Outputs and their contracts

The contract of each output, in brackets, is defined in `contracts.py`. The
long-form reports (digest, label, alkylation, alkylation from tags, mass gap,
QC, census summary) share one: five columns, `run/version` equal to the CLI's
`-version`, `run/input` equal to the input's name, and the sections the report
must have.

| ID | Item |
|---|---|
| CLI-OUT-01 | Tags table -out [tags] |
| CLI-OUT-02 | res_conf column [tags] |
| CLI-OUT-03 | proforma column [tags] |
| CLI-OUT-04 | usi column [tags] |
| CLI-OUT-05 | db_proteins/db_genes/db_protein_count and series/terminus columns [tags] |
| CLI-OUT-06 | -out_spectra mzML [mzml; spectra_out_count] |
| CLI-OUT-07 | -qc_out [longform; count_ms2 = stdout] |
| CLI-OUT-08 | -recon_out [table recon; recon_subset_of_tags] |
| CLI-OUT-09 | -delta_out [table delta] |
| CLI-OUT-10 | -delta_spectra_out [table delta_spectra] |
| CLI-OUT-11 | -delta_counts_out [keyvalue; every check_* ok] |
| CLI-OUT-12 | -massgap_out [longform] |
| CLI-OUT-13 | -recon_id_out mzTab [mztab] |
| CLI-OUT-14 | -recon_id_out idXML [xml] |
| CLI-OUT-15 | -recon_id_out mzIdentML [xml] |
| CLI-OUT-16 | -species_out [table species] |
| CLI-OUT-17 | -shortlist_out [table shortlist] |
| CLI-OUT-18 | -fasta_out [fasta; shortlist_fasta] |
| CLI-OUT-19 | -search_config_out Sage JSON [json; names the reduced FASTA] |
| CLI-OUT-20 | -search_config_out Comet .params [params] |
| CLI-OUT-21 | -search_config_out MSFragger .params [params] |
| CLI-OUT-22 | -census_out [table census; rows = MS2] |
| CLI-OUT-23 | -census_summary_out [longform; census_consistent] |
| CLI-OUT-24 | -census_sorted_out [table census_sorted; a permutation, ranks 1..N] |
| CLI-OUT-25 | -digest_out [longform] |
| CLI-OUT-26 | -label_out [longform] |
| CLI-OUT-27 | -alkylation_out [longform] |
| CLI-OUT-28 | Tag-based alkylation rows (alkt_*, alkylation_tags_call) in -alkylation_out [longform] (-alkylation_tags_out until 1.20) |
| CLI-OUT-29 | -glyco_out [table glyco; count = stdout] |
| CLI-OUT-30 | -check_header_out [table check_header; rows = MS2] |
| CLI-OUT-31 | -write_ini [ini; every manifest option] |
| CLI-OUT-32 | -write_ctd [xml] |
| CLI-OUT-33 | -probe_input JSON lines |
| CLI-OUT-34 | -dump_spectrum JSON |
| CLI-OUT-35 | stdout summary lines; every '-> file' exists |
| CLI-OUT-36 | stderr progress lines (-progress_events, FASTAG_PROGRESS) the GUI parses |
| CLI-OUT-37 | -qc_out <name>.mzQC [mzQC 1.0.0: pymzqc schema v1.0.0 and semantic check; every value = the TSV's] |
| CLI-OUT-38 | -qc_out <name>.mzQC ID-free metrics (peak density, precursor intensity, S/N, injection time, TIC, RT) [values = an independent reading of every mzML/MGF fixture] |
| CLI-OUT-39 | -qc_out ion current (qc_version 4: TIC areas, base peak, half-TIC; mzQC MS:4000029/30/155/156/202/203/068) [values = an independent reading; runs without -qc_out unchanged] |
| CLI-OUT-40 | -qc_read <file.mzQC> [the -qc_out TSV rows its PSI-MS metrics give back = the run's TSV report, every fixture; stdout only the TSV] |
| CLI-OUT-41 | -qc_merge -qc_merge_out/-qc_merge_tsv [every runQuality as read + a setQuality of five-number summaries; pymzqc schema and semantic check; set metrics and table = an independent computation; clashing names made unique; refusals and atomic outputs] |
| CLI-OUT-42 | -qc_psm_calibration PSM estimate rows in the -qc_out TSV [v1 table: seven rows, two-bin value and interval from ms2_tagged_e001; v2 table: five more, the near-empty bin and the QC-failure flag; n/a for MGF and unreadable tables; a UTF-8 BOM and whitespace-only lines are skipped (the report equals the clean table's); an interval end that is not finite is n/a, never inf (TSV and app); psm_anchor.py tables; timsTOF class for Bruker .d; other rows and the tag TSV unchanged; ignored with an .mzQC -qc_out] |
| CLI-OUT-43 | -qc_out qc_version 5 run-level rows (run_duration, ms2_rate, empty_ms2, peak_density_median_ms2, injection_time_median_ms1/ms2, cycle_time_median_ms1) [values = an independent reading of every mzML/MGF fixture; subsampled: the four run-wide rows n/a, the medians the sample's; a TSV-only run collects only what they read] |
| CLI-OUT-44 | -out_spectra <name>.mzpeak with -qc_out <name>.mzQC: the run.mzQC member [stored at the root, listed in the index (other, MS:1003160), bytes = the -qc_out file; the other members unchanged; the archive still tags] |
| CLI-OUT-45 | -qc_out qc_version 6 tag_end_kr_share (TSV only, no PSI-MS term) [= -digest_out share.kr with four decimals, n = its n; n/a on a Da tolerance and when most tags are Da-tagged; after cycle_time_median_ms1, before the optional PSM estimate rows; thread independent; the earlier rows unchanged] |

### 4.4 Parameter groups

There is one item per GUI group. `coverage.py` also lists every option that no
test sets: the spec cases, the generators and the ctest scripts are searched
for `-<option>`. On 1.16.6 all 194 options are set by at least one test; with `-census_mirror_check` (1.17), `-gap_groups` (removed in 1.22.0), the alkylation alias budget (until 1.21) and `-recon_loc_detail` (F5) 198, and with `-recon_loc_neutral_loss` (F5 follow-ups, set by `recon_loc_detail_cli_test`) 199. Since 1.21.3 `alkylation_tags_cli_test` sets `-alkylation_alias_needs_database`, the budget's off-switch. The
one-at-a-time family (5.5) covers the options no other test sets.

| ID | Item |
|---|---|
| CLI-P-common | Common: fragment tolerance and unit, fixed modifications |
| CLI-P-tagging | Tagging: tag_length, extension, max_evalue, max_tags, res_conf |
| CLI-P-tag-columns | Tag columns and files: proforma, terminus, subsume_tags, usi_collection, out_spectra |
| CLI-P-tagging-advanced | Tagging, advanced: tag_lengths, gaps, gaps_da, gap_penalty, diversity, orientation, isobaric_tolerance |
| CLI-P-gaps-da | gaps_da (1.16.6, PREREG-gaps-da): MS2 tagged at a Da tolerance (by analyser or a Da run) get no gap edges by default, the same output as `-gaps 0`; ppm MS2 are byte-identical whatever its value; `-gaps_da on` keeps the gapped tags of 1.16.5 |
| CLI-P-db-filter | Keep only tags found in a database: fasta, min_filter_length, entrapment_fasta |
| CLI-P-run-qc | Run QC: qc_out |
| CLI-P-sampling | Sampling and checks: subsample_*, acquisition_check, acquisition_probe_spectra, check_header_* |
| CLI-P-placement | Placement on the database: recon_fasta, recon_missed_cleavages, recon_out, recon_id_out |
| CLI-P-placement-advanced | Placement, advanced: recon_proteome, recon_localize, recon_loc_detail, recon_loc_neutral_loss, recon_min_length, recon_sub_tolerance(_unit) |
| CLI-P-mass-shift | Mass-shift survey: delta_out, delta_spectra_out, delta_counts_out, massgap_out |
| CLI-P-mass-shift-advanced | Mass-shift survey, advanced: delta_select, delta_group, delta_isobar_tolerance, delta_isotope_flank, delta_loc_*, delta_name_tolerance(_unit) |
| CLI-P-mass-gap | Mass-gap report: massgap_* |
| CLI-P-species | Species: species, species_out, species_rank, species_call |
| CLI-P-species-advanced | Species, advanced: species_evidence, species_min_len, species_use_gapped, species_deconvolve, species_* |
| CLI-P-taxonomy | Taxonomy: taxdb, taxonomy_nodes, taxonomy_names |
| CLI-P-shortlist | Shortlist: shortlist_out, fasta_out, search_config_out, shortlist_background, shortlist_protease, search_engine |
| CLI-P-shortlist-advanced | Shortlist, advanced: shortlist_min_spectra, top, parsimony, specificity, gapped, max_evalue, force, decoy_affix |
| CLI-P-search-config | Search configuration: search_config_template, search_decoy_prefix, search_isotope_errors, search_missed_cleavages, search_nterm_acetyl, search_precursor_* |
| CLI-P-identifiability | Identifiability: census, census_score, census_*_out, census_ids, census_ids_fdr, census_triage_evalue |
| CLI-P-identifiability-advanced | Identifiability, advanced: census_ids_accept, census_ids_exact |
| CLI-P-digest | Digest and labels: digest_*, label_out |
| CLI-P-alkylation | Alkylation: alkylation_out, alkylation_tags_out, alkylation_proteome, alkylation_min_*, alkylation_window |
| CLI-P-glyco | Glycopeptides: glyco, glyco_out, glyco_min_fraction |
| CLI-P-performance | Performance: threads (byte identity at 1 and 4 threads) |
| CLI-P-tolerance-by-analyzer | Fragment tolerance by analyzer: tolerance_by_analyzer, fragment_tolerance_itms |
| CLI-P-peaks | Peaks: no_deisotope, max_peaks, peaks_per_window, pick_profile |
| CLI-P-charge | Charge and ions: ion_series(_hybrid), unknown_charge, charge_min/max, charge_infer_margin, isotope_error |
| CLI-P-complement | Complement pairs: complement_* |
| CLI-P-modifications | Modifications: variable_modifications |

### 4.5 Errors and refusals

| ID | Item |
|---|---|
| CLI-E-01 | Missing input: exit 1, 'could not be found', nothing written |
| CLI-E-02 | Invalid value or choice: exit 6 and the option named |
| CLI-E-03 | Unknown option: exit 6 |
| CLI-E-04 | Raw DIA refused: exit 11, FASTAG_REFUSED line; -acquisition_check warn tags it |
| CLI-E-05 | Compressed spectra other than gzip refused (exit 6), a truncated .gz fails (exit 3), each with the reason |
| CLI-E-06 | Compressed FASTA refused with the reason |
| CLI-E-07 | Unwritable output: exit 5 |
| CLI-E-08 | Bruker input without OpenTIMS: the documented refusal |
| CLI-E-09 | Thermo input without the reader (no WITH_THERMO_RAW, or its managed files or .NET runtime missing): exit 6, "this build cannot read Thermo .raw files", from -probe_input and the run alike; the runtime is looked for as OpenMS's bridge looks (hostfxr in DOTNET_ROOT first), so a stale DOTNET_ROOT_<ARCH> beside a good DOTNET_ROOT is accepted and one alone is refused, naming the variable |
| CLI-E-10 | Empty or truncated spectra file: a clear error, no output |
| CLI-E-11 | A run with no MS2: an empty table or a refusal, never a crash |
| CLI-E-12 | Identifications without q-values: exit 11 with the accept options named |
| CLI-E-13 | Filter database the tags cannot beat: exit 6 with the fix named |
| CLI-E-14 | Corrupt mzPeak archive (truncated; its peak member damaged): exit 3, the archive named, no output and no temporary left, also when the tagging stream finds the damage after the outputs were staged (the ion-trap screen kept no candidate, so no peak pass ran before) |
| CLI-E-15 | mzML with a non-ASCII userParam name, which OpenMS refuses since OpenMS/OpenMS#11046: tagged without -out_spectra (the tags of the same file with ASCII names); with -out_spectra exit 3, OpenMS's message on the `Error: Unable to read file (` line, then the hint to run again without -out_spectra, no output; another ParseError, and this one for a file FASTag's reader turns down, without the hint |
| CLI-E-16 | An input replaced during the run (POSIX: another file renamed onto it after the run opened it, before each thread's reader opens it again; hook `FASTAG_TEST_RENAME_ONTO_INPUT`), for mzML, MGF, .mzML.gz while its index pass runs and after it (`FASTAG_GZ_OVERLAP=0`), .mgf.gz, and mzML with -out_spectra: exit 2, "Input '…' changed while FASTag was reading it: another file has taken its name." once, ending "No output was written."; the earlier -out keeps its bytes, nothing is left behind, and the same run without the hook exits 0. In each case the run's last check (`TOPPFASTag::main_`) reports the change: a reader copy or a gzip cursor may refuse the other file first (CLI-E-19, CLI-E-20), OpenMS's copies (-out_spectra) open the path unchecked, and the live .mzML.gz read does not refuse it |
| CLI-E-17 | The rename inside a reader's first open, between the open and its reads by the path (POSIX, hook `FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN`), mzML and MGF: the reader refuses the open (InputChanged) instead of pairing the other file's index or blocks with the first file's handle, and the open without the hook succeeds; a run with the hook fails as in CLI-E-16 |
| CLI-E-18 | An mzML input replaced during a run with -out /dev/stdout and -out_spectra (POSIX, hook `FASTAG_TEST_RENAME_ONTO_INPUT`; the other file a byte-identical copy, so OpenMS's copies read on): exit 2 after more than 100 rows reached stdout; the message ends "No output file was written; do not use what was written to '/dev/stdout'." and does not say "No output was written."; no file is left, the -out_spectra included |
| CLI-E-19 | A reader copy opens the file its original opened, or fails: an IndexedMzMLReader or MgfReader copy made after the input was appended to (every platform) or another file was renamed onto it (POSIX) throws InputChanged (a FileNotReadable: exit 2) naming the change ("its size changed from …", "another file has taken its name"). A copy made before any change reads one spectrum (from the middle of the file) with the original's peaks (every platform); after the rename (POSIX) the original still reads that spectrum with the same peaks. After the append only the copy's refusal is checked. The identity compared is the device and inode, the size and the modification time of a regular file; a folder, a missing file and an empty path have none |
| CLI-E-20 | A gzip cursor whose index's file was replaced by a file of the same size, or only got a new modification time, fails ("changed after it was indexed") instead of decompressing it (every platform) |

CLI-E-16 to CLI-E-20 (1.26, #414, `src/FileIdentity.h`): the readers pin the
input's identity at their first open and compare every later open with it, and
the run checks the input's path once more when it ends. `input_identity_test`
checks the readers and the gzip cursors (CLI-E-17's open, CLI-E-19, CLI-E-20).
`input_identity_cli_test` (CLI-E-16 to CLI-E-18) checks the run's outcome,
which the last check decides, so it passes also when no reader or cursor
refuses the other file. Its CLI-E-16 and CLI-E-17 cases also assert what
CLI-X-21 asks of a failed run (an earlier -out keeps its bytes), and all its
cases what CLI-X-22 asks (no file left). The cases marked POSIX need a rename
onto an input that a reader holds open. Windows refuses that rename, because
FASTag's readers hold the input without `FILE_SHARE_DELETE`
(`src/ReplaceFile.h`); no test checks that refusal. So the CLI test skips (77)
on Windows, and `input_identity_test` runs there without its POSIX cases,
which leaves the rest of CLI-E-19 and CLI-E-20; windows.yml requires it to
pass. An mzPeak archive, a Thermo .raw and a Bruker .d.zip are checked only
by the run's last check (their readers do not compare their opens), and no
test changes one during a run. A Bruker .d folder is not checked at all: only
a regular file has an identity, so a .d changed during the run does not fail
it. No input other than `-in` is checked.

### 4.6 Cross-cutting properties

| ID | Item |
|---|---|
| CLI-X-01 | Determinism: the same run twice writes the same bytes |
| CLI-X-02 | Thread invariance: -threads 1 and 4 byte-identical, every workflow |
| CLI-X-03 | Format equivalence: mzML and MGF of the same spectra give the same tags at a fixed tolerance |
| CLI-X-04 | mzPeak round trip: an archive FASTag wrote reads back |
| CLI-X-05 | INI round trip: -write_ini then -ini gives the same outputs |
| CLI-X-06 | CLI and GUI argv agree: build_args of each workflow's request runs the CLI with the argv the CLI case uses |
| CLI-X-07 | Version stamp: every long-form report names the CLI's -version and the input |
| CLI-X-08 | Every '-> file' on stdout exists |
| CLI-X-09 | A refused or failed run leaves no output |
| CLI-X-10 | Paths with spaces and non-ASCII characters |
| CLI-X-11 | Byte identity against the released baseline (gate) |
| CLI-X-12 | Windows line endings and paths (the same contracts on windows-x64) |
| CLI-X-13 | Shipped data present in every install layout |
| CLI-X-14 | Pairwise tagging option interactions (12 factors) |
| CLI-X-15 | Pairwise report interactions (9 reports on/off) |
| CLI-X-16 | Exhaustive workflow x spectra format (6 x 3) |
| CLI-X-17 | GUI manifest equals the CLI's option list (params.generated.json vs -write_ini) |
| CLI-X-20 | Removed options and values (data/cli/removed-options.tsv) stop a run with exit 6 and an error that names the replacement, on the command line and in an INI file (1.21) |
| CLI-X-19 | Run time stays bounded on the fixture for any option values the GUI allows (no cutoff, no cap) |
| CLI-X-18 | Every CLI option is set to a non-default value by some test (computed; coverage.py lists the rest) |
| CLI-X-24 | The tests that compare with a baseline release pass against the pinned one (1.26.0) and, at the legacy defaults, against 1.11.0 (#178) |
| CLI-X-25 | Shell tests do not depend on the caller's locale: each one that sorts or compares lines sets the C locale |
| CLI-X-27 | mzPeak input reads its archive as few times as stated (FASTAG_TIMING's `FASTAG_MZPEAK opens= peak_passes=`, a peak pass counted when a pass hands out a spectrum with peaks). Streamed (`FASTAG_MZPEAK_PATH=stream`, the default at up to 8 threads and under `-subsample`): an Orbitrap run 2 opens and 1 peak pass, an ion-trap run 3 and 2, `-uniform_tolerance` no screen, `-out_spectra` one more peak pass; a failed metadata pass (hook `FASTAG_TEST_FAIL_MZPEAK_SCREEN`) falls back to the acquisition check's own probe (the same call, and on raw DIA the same refusal) and a peak pass over every drawn candidate (3 and 2; on the ion-trap archive the same measured window and tags); the tags, QC and digest reports the same on every path, the tags equal to the mzML's, the `-out_spectra` export equal to the baseline release's (the mzML's time stamps, checksum, index offsets and FASTag version masked); the probe's limits reach the metadata pass (`-acquisition_probe_spectra 5`: undetermined, as `-uniform_tolerance`). By index (`FASTAG_MZPEAK_PATH=random`, and the default above 8 threads without `-subsample` in a build with `OnDiscMzPeakExperiment`): 1 open and 1 peak pass on every path, the same outputs and lines; without the variable, `-threads 8` streams and `-threads 9` and `-threads 16` read by index (exit 0; 9 threads counted where the build runs more than one), with the stream's tags; `-subsample 50%` at `-threads 16` streams, with the stream's tags; `FASTAG_MZPEAK_PATH=stream` at `-threads 16` (the read-ahead) gives the tags of `-threads 4`; on a copy of the Orbitrap fixture with one Parquet row group per spectrum and the last spectrum's m/z damaged (pyarrow), `-subsample 10` at `-threads 16` exits 3 streamed and without the variable (the stream's `error reading mzPeak spectra:`, nothing left behind) and 0 by index (the damaged spectrum is not read); a copy of the Orbitrap fixture with a chromatogram member that cannot be read (python3) exits 3 streamed, by index and without the variable at `-threads 16` (`error reading mzPeak chromatograms:`, nothing left behind); on a copy of the Orbitrap fixture with trailer parameters whose first spectra are MS1 (python3 with pyarrow), `-out_spectra .mzML` writes the parameters in file order by index at `-threads 16` and streamed at `-threads 4` and 16 (defaults, `-acquisition_check off`, and that with `-uniform_tolerance`; 2 runs each), and so does it on a copy whose names are first met after the first 64 spectra (an MS2 slow to convert carries one name, every later MS2 another ahead of it; defaults and `-acquisition_check off -uniform_tolerance`); such a run reads every spectrum's metadata in file order first: by index in its one open, streamed in one more open (`opens=4 peak_passes=2` with the export). The pyarrow cases are skipped without python3 or pyarrow; any other failure to make their archives fails the test |
| CLI-X-28 | The mzPeak metadata-only pass (the acquisition check's probe and the ion-trap probe's candidate screen) classes every spectrum as a full read does (MS level, precursor, ion-trap class), keeps exactly the drawn spectra its predicate accepts (a sparse draw), and collects exactly the acquisition probe's MS2; after an abort the mzPeak reader ends the read at the next spectrum it is handed, also outside the subsampling mask (it stops within the decode batch it is in, at most 2,048 spectra), and a take() blocked when the abort comes returns |
| CLI-X-29 | Platform code does not spread: no source in src/ has more operating-system or compiler branches than test/platform_code_test.sh lists, and none parses numbers with a platform's own locale calls |

#### Comparisons with a baseline release (#178)

`FASTAG_BASELINE_BIN` names a released FASTag. The node gate
(`tools/gate_job.sh`, `tools/baseline_identity_gate.sh`) pins **1.26.0**: the
linux-x64 release bundle in `/ceph/ibmi/abi/oliver/opt/fastag-1.26.0`
(sha256 of the asset as on GitHub) and a `buildtaxdb` built from the v1.26.0
tree in `fastag-1.26.0-tools` (the bundles ship none). Until 1.16.6 the pin
was 1.11.0. On main, six of the tests below failed against it
(`baseline_identity_test`, `recon_ids_test`, `shortlist_cli_test`,
`charge_cli_test_defaults`, `species_call_cli_test`,
`species_orientation_cli_test`), for two reasons.
First, the tests pass options that 1.11.0 does not have
(`-complement_tolerance_unit`, `-shortlist_defaults`, `-tolerance_by_analyzer`,
`-subsume_tags`, `-gaps_da`). Second, defaults have changed by design since
1.11.0: the ion-trap tolerance and the measured complement window in 1.15.5,
subsumed tags in 1.16.0, and gaps at Da off in 1.16.6. The mzid ids were not
volatile. The ids that differed are content hashes, and they differed because
the tags did. Against 1.16.6, four tests failed on main
(`charge_cli_test_defaults`, `species_call_cli_test`, `ion_series_cli_test`,
`complement_cli_test`), because they gave the baseline other arguments than
the candidate. `score_identity_test` failed too, with 1.16.6 as its score
baseline.

1.17.0 changed the `-qc_out` description by design, so against 1.16.6
`baseline_identity_test`'s interface case (`--help`, `--helphelp`, CTD, INI)
failed on main, and the pin moved to 1.18.1, the current release
(2026-12-03). On main (164c1aea, macOS arm64), all 12 tests of step 3 and
`score_identity_test` pass against the 1.18.1 bundle and a `buildtaxdb` built
from its tree. `baseline_identity_test` makes 126 comparisons there: 123 SAME
and 3 ADDED (the `--helphelp`, CTD and INI blocks of `-recon_loc_neutral_loss`,
which came after 1.18.1).

1.21.3 changed a default by design (the alkylation alias budget), so the pins
moved to it on 2026-12-07 (owner): the node gate (bundle, buildtaxdb,
`refs-1.21.3`, `tools/gate-1.12/refs-dev`) and the CI score pin
(`.github/env/score-baseline`, until then 1.20.1). Against 1.21.3 the helper
adds and removes nothing: its `-alkylation_alias_needs_database` row, which
made the candidate run the 1.21 call against 1.20.1, acts only for an
explicitly older baseline. On main (f15e0c6d, built on dax against OpenMS
685e0290) against the 1.21.3 bundle: `score_identity_test` 274 comparisons
SAME (scope all; its delegated `baseline_identity_test` 126 SAME),
`baseline_identity_test` on its own 126 SAME with the 1.21.3 `buildtaxdb`
(2 .taxdb equal), and `tools/gate_job.sh` GATE JOB PASS (gate.sh 9 cases
against `refs-1.21.3`, `baseline_identity_gate.sh` 60 SAME, the 12 ctest
tests with the baseline required); `tools/gate_new_cases.sh` 7 cases PASS
against the new `refs-dev`. No run got a compatibility argument.

1.22.0 removed `-gap_groups`, carries the `-delta_out` columns that 1.21.6
appended, and moved OpenMS to efc0382897, so the pins moved to it on 2026-12-09
(owner): the node gate (bundle, `buildtaxdb` built against
`opt/openms-develop-efc03828-vendor`, `refs-1.22.0`, `tools/gate-1.12/refs-dev`)
and the CI score pin (`.github/env/score-baseline`, whose OpenMS identity is
main's again, so CI compares at scope `all`). Against 1.21.3, main's interface
case differed by the removed `-gap_groups` line (`--helphelp`, CTD, INI). The
node gate failed on those rows. CI's `score_identity_test` only reported them,
and from #342 on, at scope `scoring`, it left the interface out. Against 1.22.0
they are SAME. The appended-columns rules (`bc_appended_file`, gate.sh's
`bc_digest_appended`) accept nothing against 1.22.0 and act only for an older
baseline. The branch that moved the pins was built on dax against OpenMS
efc0382897 and compared with the 1.22.0 bundle, at 1975fe09 and again at its
head, which changes only this text:
- `score_identity_test`: 274 comparisons SAME (scope `all`; its delegated
  `baseline_identity_test` 126 SAME, no interface row reported).
- `baseline_identity_test` on its own: 126 SAME with the 1.22.0 `buildtaxdb`
  (2 .taxdb equal).
- `tools/gate_job.sh`: GATE JOB PASS (gate.sh 9 cases against `refs-1.22.0`,
  `baseline_identity_gate.sh` 60 SAME, the 12 ctest tests with the baseline
  required).
- `tools/gate_new_cases.sh`: 7 cases PASS against the new `refs-dev`.

gate.sh and `gate_new_cases.sh` pass with `GATE_APPENDED=0` too. No run got a
compatibility argument.

1.25.0 is the first release that carries #400's deliberate output change
(index masses summed per range), so the pins moved to it on 2026-12-18: the CI
score pin, suspended from #400's merge until then, and the node gate (bundle,
`buildtaxdb` built from the v1.25.0 tree against
`opt/openms-pr11233-cabcbfec-vendor`, `refs-1.25.0`,
`tools/gate-1.12/refs-dev`); `tools/gate_job.sh` lists the other changes by
design since 1.22.0. Against `refs-1.22.0`, 7 of the 9 gate.sh cases are the
same. In `fasta_recon`, `delta_mass` moves by 0.0001 Da in 20 of the 46,157
`recon.tsv` rows, and one of the 1,840 `delta.tsv` rows moves to the next
0.0005 Da bin (1526.8840 to 1526.8845); the tags are unchanged. In
`out_spectra_mzpeak` only the content of `mzpeak_index.json` differs, by the
OpenMS version string (3.7.0-pre-HEAD-2026-12-08 to -2026-12-14, 1.23.1's pin
move); the Parquet members are byte-identical. The branch that moved the pins
was built on dax against OpenMS cabcbfec42 and compared with the 1.25.0
bundle at 793716cc, in two runs with the same results (the commit that adds
this text changes only docs):
- `score_identity_test`: 274 comparisons SAME (full precision, 1 and 8
  threads, scope `all`; its delegated `baseline_identity_test` 126 SAME, no
  interface row reported).
- `baseline_identity_test` on its own: 126 SAME (86 mzML, 40 MGF) with the
  1.25.0 `buildtaxdb` (2 .taxdb equal).
- `tools/gate_job.sh`: GATE JOB PASS (gate.sh 9 cases against `refs-1.25.0`,
  `baseline_identity_gate.sh` 60 SAME, the 13 ctest tests with the baseline
  required).
- `tools/gate_new_cases.sh`: 7 cases PASS against the new `refs-dev`. The
  branch's script, run with the 1.25.0 bundle, writes the 7 digests again with
  the same non-info lines.

gate.sh and `gate_new_cases.sh` accept no line under the appended-columns rule
and pass with `GATE_APPENDED=0` too. No run got a compatibility argument.

1.26.0 changed an output by design (#413: `-out_spectra .mzML` from mzPeak
writes the parameters in the archive's order at every thread count), so the
pins moved to it on 2026-12-19: the CI score pin (whose OpenMS identity is
main's again: conda-forge's packages had moved under the same OpenMS tree on
2026-12-19, and main ran at scope `scoring` against 1.25.0 since) and the node
gate (bundle, `buildtaxdb` built from the v1.26.0 tree against
`opt/openms-pr11233-cabcbfec-vendor`, `refs-1.26.0`,
`tools/gate-1.12/refs-dev`), all made on node data. No gate case writes
`.mzML` from mzPeak, so `refs-1.26.0` equal `refs-1.25.0` in all 9 cases (only
`out_spectra_mzml`'s info line `software_version` moves), and the 7 new-case
digests equal the 1.25.0 set, info lines included. 1.26.0's `--helphelp` is
1.25.0's but for the version, and the data-built `buildtaxdb` is byte for byte
the dax-built 1.25.0 one. Before anything was written, the 1.25.0 bundle on
data passed against `refs-1.25.0` (9 cases) and the 1.25.0 `refs-dev` (7
cases), both written on dax, with the appended-columns rule off. The branch
that moved the pins was built on data against OpenMS cabcbfec42 and compared
with the 1.26.0 bundle at f362b7ce, in two runs with the same results (the
commit that adds this text changes only docs):
- `score_identity_test`: 274 comparisons SAME (full precision, 1 and 8
  threads, scope `all`; its delegated `baseline_identity_test` 126 SAME, no
  interface row reported).
- `baseline_identity_test` on its own: 126 SAME (86 mzML, 40 MGF) with the
  1.26.0 `buildtaxdb` (2 .taxdb equal).
- `tools/gate_job.sh`: GATE JOB PASS (gate.sh 9 cases against `refs-1.26.0`,
  `baseline_identity_gate.sh` 60 SAME, the 13 ctest tests with the baseline
  required).
- `tools/gate_new_cases.sh`: 7 cases PASS against the new `refs-dev`. The
  branch's script, run with the 1.26.0 bundle, writes the 7 digests again with
  the same non-info lines.

gate.sh and `gate_new_cases.sh` accept no line under the appended-columns rule
and pass with `GATE_APPENDED=0` too. No run got a compatibility argument.

A newer pin tests today's default paths; 1.11.0 tested only the legacy ones.
The pin moves to the newest release when a release changes outputs or option
descriptions by design. An older baseline still works:
`tools/baseline_compat.sh` lists each default change since 1.11.0. Against a
baseline without the option, the candidate's compared runs get the legacy
value, and the baseline's arguments lose the option. A test may give such an
option only at its legacy value, and an option the baseline does not know at
all is an error, not a silent drop. On the fixture, the candidate at the
legacy values writes 1.11.0's tags byte for byte, and without any one of them
it does not. The 1.15.5 measured complement window applies only to a run at
`-fragment_tolerance_unit Da`, and only there does a 1.12 to 1.15.4 baseline
get `-complement_tolerance_unit Da` added. An `-ini` is not read. Two changes
have no option to undo them, and the rules for them apply only to a baseline
older than 1.16.0 (one without `-subsume_tags`). `-delta_out` appended columns
in 1.15.2, so only the baseline's columns are compared (PREFIX). `-glyco_out`
counts the HexNAc fragment ions only with HexNAc 204.087 since 1.16.0, so it is
not compared (INFO). Against 1.16.6, 1.18.1, 1.21.3, 1.22.0, 1.25.0 and 1.26.0 the helper adds and
removes nothing, and every file is compared in full. On the gate's PXD inputs
(`tools/baseline_identity_gate.sh`), 1.11.0 at the legacy values writes the
same tags in every case. Its placement interpretations differ by design,
though: for example, it writes `?` where the candidate reads `sub:A->Q`, which
shows in `recon.tsv`, `delta.tsv`, `massgap.tsv` and the identification files.
That is a further reason to pin a recent release (1.16.6, 1.18.1, 1.21.3, 1.22.0, 1.25.0, now 1.26.0). The
fixture tests above pass against 1.11.0.

| Test | Decision |
|---|---|
| `baseline_identity_test`, `tools/baseline_identity.sh` | Pinned 1.26.0. The harness's `auto` candidate arguments come from `baseline_compat.sh`, per case. Against a baseline older than 1.16.0, three items are limited. The interface case (`--help`, `--helphelp`, CTD, INI) is reported as INFO and not compared, because 1.15.x changed option descriptions by design (for example `-in` in 1.15.2 and the complement window in 1.15.5). `glyco.tsv` is INFO too. For `delta.tsv`, the baseline's columns are compared. The `label_call` PREFIX rule applies only to a baseline older than 1.12. A run in which nothing was compared fails. `-ini` cannot be compared against a baseline that lacks a table option |
| `recon_ids_test` | Pinned 1.26.0, with legacy values for an older baseline. No masking added: the mzid ids that differed against 1.11.0 (`OpenMS_…`, `SIL_…`) are content hashes, and they are equal once both binaries make the same run |
| `shortlist_cli_test` | Restricted to the options the baseline has. `-shortlist_defaults plain`, which pins the pre-recipe defaults, is dropped for a baseline without it, because that baseline behaves as plain. Against a baseline older than 1.16.0, `d.tsv` (`-delta_out`) is compared in the baseline's columns |
| `charge_cli_test_defaults` | The baseline now makes the candidate's run: `COMMON` and `-subsume_tags off`, filtered. The stored 1.11.0 sha256 digests stay as the legacy anchor. The test fails if `COMMON` stops pinning a changed default. Against 1.16.0 or later, `delta.tsv` and `label.tsv` are compared in full; against an older baseline, only their 1.11 parts are |
| `species_orientation_cli_test`, `species_call_cli_test` | Same arguments for both binaries, filtered. Against an older baseline, the candidate's forward (absent) run is repeated at the legacy values and compared. With `FASTAG_BASELINE_REQUIRED=1`, a missing baseline now fails the test, as in the others |
| `ion_series_cli_test` | `runb`'s own options (without `-ion_series by`, which equals the option absent) go to both binaries. The old baseline call used the defaults, which differ from `runb`'s on 1.16.6 |
| `complement_cli_test` | The baseline gets `run()`'s `-tolerance_by_analyzer off` (dropped for a baseline without it). The old call used the baseline's defaults |
| `profile_cli_test` | Comparison unchanged (it passes against 1.11.0 and 1.16.6). With `FASTAG_BASELINE_REQUIRED=1`, a missing baseline now fails it |
| `mzpeak_passes_test` | Both binaries export the same two fixture archives with `-out_spectra` (`.mzpeak` members compared byte for byte; the `.mzML` with the completion time, checksum, index offsets and FASTag's version masked) and must exit the same on the corrupt archives. Pinned 1.26.0 only: the mzPeak export records OpenMS's version, so a baseline on another OpenMS differs. The archives carry no spectrum parameter but the filter string, so the 1.23.0 parameter order (CHANGELOG) is not reached here; CLI-X-27 checks it on both paths on patched copies. With `FASTAG_BASELINE_REQUIRED=1`, a missing baseline or python3 fails it |
| `score_identity_test` (`FASTAG_SCORE_BASELINE_BIN`) | Both binaries run the same options. Until 1.20 the gapped-cutoff probe and its cases ran at `-gaps_da on` when the score baseline had the option; 1.21 removed `-gaps_da`, so the cutoff cases read the gapped rows of the ppm fixture |

Step 1 (`gate.sh`) compares with `refs-1.26.0`, the digests of the same 1.26.0
bundle, written on node data with `gate.sh --refs` (as `refs-1.16.6` was, and
`refs-1.25.0`, `refs-1.22.0` and `refs-1.21.3` on dax, with pyarrow 25.0.1). A
candidate is built against the OpenMS of the pinned release
(`opt/openms-pr11233-cabcbfec-vendor`, OpenMS cabcbfec42, for 1.23.1 to 1.26.0;
`opt/openms-develop-efc03828-vendor` for 1.22.0):
the mzPeak export records OpenMS's version and terms, so `out_spectra_mzpeak`
differs on another OpenMS. `gate.sh` gives a binary whose `--helphelp` lists
`-columns` (1.21 and later) the 1.21 spelling of its cases (`-columns proforma
res_conf`, `-species_out` without `-species`); older binaries keep the old one. The
1.10.0 refs differed in 5 of 9 cases on 1.16.x, because defaults changed by
design. From 1.23.2, `mzpeak_point` and `mzpeak_chunked` (`-threads 32`, no
`-subsample`) read their archive by index in a build with
`OnDiscMzPeakExperiment`. The 1.25.0 and 1.26.0 bundles are such builds
(their candidate runs' linux-x64 builds found the class, as the v1.25.0 build
on dax and the v1.26.0 build on data against the same OpenMS do), so
`refs-1.25.0` and `refs-1.26.0` hold the by-index outputs, and their `wall_s`
and `maxrss_kb` (recorded, not judged) are by-index values as a candidate's
are. `refs-1.22.0` hold the stream's: on dax `mzpeak_chunked` took 3.41 s and
1,252,204 KB there and 0.67 s and 900,932 KB in `refs-1.25.0` (0.68 s and
896,144 KB in `refs-1.26.0` on data), `mzpeak_point` 1.36 s and 0.58 s (0.59 s),
with the same digests. The stream above 8
threads (its read-ahead) is no longer in the gate (`gate.sh` sets no
`FASTAG_MZPEAK_PATH`); `mzpeak_passes_test` checks it on the fixture (`FASTAG_MZPEAK_PATH=stream`, `-threads 16`). With
`GATE_JOB_BUILD` set, `tools/gate_job.sh` step 3 runs every test in this
table that reads `FASTAG_BASELINE_BIN`: all but `score_identity_test`, with
the charge test in its four parts. Before, it ran only `baseline_identity_test`
and `recon_ids_test`. The tests run with `FASTAG_BASELINE_REQUIRED=1`, and the
step passes only when all 13 run and pass and none skips.

### 4.7 Atomic writes

The CLI writes every output under a temporary name beside it and renames it
into place only when the run succeeds (track F4, PR #168, `src/OutputGuard.h`).
The cases `cli.x.atomic-*` enforce it; `atomic_outputs_cli_test` (ctest)
covers the commit's failure, signal and rollback paths in more depth.

- **Existing outputs survive.** An output that exists before a run keeps
  its bytes when the run is refused (`cli.x.atomic-fail`, raw DIA), fails
  after tagging (`cli.x.atomic-fail-late`, exit 13 with no tagged spectrum for
  `-out_spectra`: a CLI that writes in place has rewritten `-out` by then), fails at
  the commit (`cli.x.atomic-fail-commit`, a refused rename by the test hook),
  or is ended by SIGTERM or SIGKILL with every output staged
  (`cli.x.atomic-term`, `cli.x.atomic-kill`, the hold-before-commit hook;
  not on Windows).
- **No temporaries remain.** After a success, a refusal, a failed commit or a
  SIGTERM, no temporary (`.fastag-tmp-`, `.fastag-bak-`, `.part`) is left. A
  SIGKILL leaves the hidden temporaries by design; the GUI removes those of a
  child it killed by the process id in their names.
- **The stop request (#173).** A stop before the commit (every output staged),
  during it (after several renames, `FASTAG_TEST_STOP_AT_RENAME`) and right
  after it (`FASTAG_TEST_STOP_AFTER_COMMIT`) ends the run with 143, the
  earlier outputs unchanged, or (after the commit) with 0, every output new;
  never a mix, nothing left (`stop_request_cli_test`). The stop is SIGTERM on
  macOS and Linux and the event `FASTAG_STOP_EVENT` names on Windows, where
  the test also sets it before the CLI watches (143, nothing written) and
  gives a name that cannot be opened (a warning, the run goes on). Required on
  Windows (windows.yml).
- **Final names only.** Engine configurations and reports name the final
  output paths, never a temporary (`no_temp_names` and `config_names_fasta`
  in `cli.x.atomic-ok`).

Cases that need the hooks set `FASTAG_TEST_HOOKS=1`; a build ignores the hook
variables without it.

| ID | Item |
|---|---|
| CLI-X-21 | An existing output survives a run that fails or is killed (F4) |
| CLI-X-22 | No temporary file remains after a success, a failure or a SIGTERM (F4) |
| CLI-X-23 | Configurations and reports name the final output paths (F4) |
| CLI-X-26 | A stop request before, during or after the commit: 143 with the earlier outputs, or 0 with all new; Windows: the stop event (#173) |

The GUI depends on the same property. A cancelled run deletes nothing at an
output path and removes only the child's own temporaries (GUI-S-CANCELLED,
`app.test.mjs` cancel).

## 5. Combinations

The option space is far too large for a full product, so the generators of
the matrix reduce it. The reduction is stated per family:

| Family | Mode | Factors (levels) | Cases | Exhaustive? |
|---|---|---|---|---|
| 5.1 `cli.gen.wf-x-format` | full product | spectra format (mzML, MGF, mzPeak) x workflow (W1, W2, W3, W5, W6, W7) | 18 | **yes**: every workflow on every in-repo or pinned spectra format. Species (W4) is in 4.1 on mzML, since it needs the index. Thermo and Bruker are 4.2 cases, because the build decides whether they can be read. |
| `cli.gen.threads` | full product | workflow (W1 to W7, with every report of each) x threads (1, 4). Each 4-thread case compares every file it wrote with its 1-thread case (`same_as files: "*"`, masked as `contracts.canon`). | 14 | **yes**: every workflow |
| 5.2 `cli.gen.pw-tagging` | pairwise | tag length (3, 4, 5), extension (0, 2, 3), tolerance (20 ppm, 0.5 Da), tolerance by analyser (on, off), max tags (0, 5, 50), max E-value (20, 1, 0), deisotoping, unknown charge (assume2, infer, enumerate), orientation, subsume, complement rule (3), diversity | 17 | **pairwise**: every pair of levels of any two factors, except (max tags 0, E-value 0), which reports every candidate (once minutes, D-03; about 3 s since 1.16.10): `cli.x.unbounded` runs it apart with a 120 s limit |
| 5.3 `cli.gen.pw-reports` | pairwise | 9 reports, each on or off (QC, placements + mass shifts + mass gaps, census, digest + label, alkylation, glyco, header check, spectra, extra columns) | 10 | **pairwise**: each two reports occur together and apart |
| 5.4 `cli.gen.pw-shortlist` | pairwise | engine (3), protease (trypsin, unspecific, auto), parsimony (3), specificity (2), gapped (2) | 10 | **pairwise** |
| 5.5 `cli.gen.oat` | one at a time | each option no other test sets, at one non-default value, with the report it shapes | 12 | per option, not interactions. These cases check that the run succeeds and its reports meet their contracts, not that the option changes the result: an option the CLI ignored would pass (open gap) |

Each pairwise family is generated deterministically by `specrun.pairwise`, a
greedy all-pairs construction that honours `forbid` pairs.
`specrun.py --list` prints the cases.

## 6. Harnesses and platforms

### 6.1 The spec runner (`test/spec/specrun.py`)

`specrun.py` reads `matrix.yaml`, or the generated `matrix.json` where PyYAML
is missing, expands the generators and runs FASTag in a fresh folder per case.
For each case it checks the exit code, stdout and stderr, the contract of each
output, the invariants, and the byte identity with the cases named in
`same_as`. A case that needs another case's output (`{case:<id>/<file>}`) runs
that case first.

```
python3 test/spec/specrun.py --fastag build/FASTag --tier fast        # the ctest subset
python3 test/spec/specrun.py --fastag build/FASTag --json r.json --junit r.xml --replay-out /tmp/replay
python3 test/spec/specrun.py --list                                    # the cases and the IDs they cover
python3 test/spec/specrun.py --export-json                             # after editing matrix.yaml
```

Exit codes: 0 when every case run passed, 1 when a case failed or a known
defect passed (`xpass`), 77 when no case could run. A known defect is
`xfail: {id, match}`: only an error matching `match` is the expected
failure. Any other error fails the case. An output that crashes a contract
fails its own case; the run goes on. `--fastag`, `--work` and `--cache` may be
relative paths. A case's folder keeps
`_argv.json`, `_stdout.txt`, `_stderr.txt` and its outputs. On a failure the
workflow uploads them.

### 6.2 The real app on Linux and Windows (`gui/e2e-real/visibility.test.mjs`)

The visibility specs drive the app through tauri-driver: WebKitWebDriver on
Linux, msedgedriver matched to the WebView2 runtime on Windows. The app runs
its real CLI:

- **Linux.** The app is built in debug from the ref under test. Its CLI is
  the portable linux-x64 CLI of the newest green ci.yml run, through
  `FASTAG_BIN`, with the taxonomy index copied beside it. Script:
  `e2e-real/run-linux.sh`.
- **Windows.** The test installs the app per user with the NSIS installer
  (`/S /CurrentUser`) and runs its bundled CLI. In a candidate run the
  installer is that commit's windows.yml candidate build. Otherwise it is the latest release (or
  `release_tag`): ci.yml and windows.yml build a Windows installer only for
  tags and dry runs, so a branch is tested on Windows against the release.
  Script: `e2e-real/run-windows.ps1`. On a workstation it leaves FASTag's
  settings and History alone, and `-Fresh`, which CI passes, empties them
  first. It stops only the processes it started.

Each workflow is run through Setup as a user runs it: the task tile,
Continue, Choose file…, and the database typed into its field. The test then
reads the run's History record and checks four things:

1. Every output file named in the argv, and every report derived from it,
   exists.
2. The oracle finds each output in Results and compares the numbers.
3. The recorded argv, run again on the CLI into another folder, writes
   byte-identical files.
4. A raw DIA input is blocked or refused, with its reason, and writes no
   tags.

The results go to `visibility-<platform>.json`, which coverage.py reads.

### 6.3 macOS: real-output replay (`gui/e2e-real/replay.spec.ts`)

WKWebView has no WebDriver, so on macOS the views are checked on the e2e build
(Playwright, Chromium and WebKit), but against files the real CLI wrote on the
same runner. `specrun.py --replay-out` keeps every passed case marked
`replay:` (one per workflow, plus `cli.out.extras`) with a `replay.json`:
workflow, argv and outputs by option. Two modes use them:

- **History replay.** Each run becomes a record of the simulated backend
  whose files are the real ones. History › Open shows it the way the app shows
  a finished run (`useRun.showRecord`). The record carries the snapshot of
  the input check the app keeps when a run starts (`inputCheck`, #172), built from the real CLI's `-probe_input` of the run's input
  (kept as `_probe.jsonl`). The oracle then checks visibility and
  numbers, in Chromium and WebKit, in dark and light, and at 960×600. It also
  checks that every control in Results has an accessible name.
- **Live replay.** The workflow is started in Setup (task tile, Choose file…,
  Run) on `?fixture=slow`, a simulated CLI that never ends a run on its own.
  The test checks that the outputs the GUI asks for, option by option, are
  those the CLI case wrote. It then plays the real stderr and stdout lines and
  the end of the run, and puts the real files where the run reply names them.
  This checks the Overview's log figures as well as every view.

Scope: the visibility and number checks run for every replayed run in
Chromium and in WebKit. Three narrower checks run on one run each: both
themes on the mass-shift run, 960×600 on the triage run, and accessible names
on the database-reduction run. The live replay runs every workflow that has a
`gui_ref` case (all seven). Mass-shift survey and Database reduction type the
database into its field.

The macOS job also runs the whole `gui/e2e-web` suite on macOS, which ui.yml
runs only in a Linux container. It allows one retry, and Playwright reports a
pass on retry as flaky. On 2026-11-29 one existing test,
`setup.spec.ts` "the action bar wraps the plan … and toasts sit above it",
failed on macOS Chromium: its toast did not appear within 5 s.

<a id="real-window-macos"></a>
### 6.4 The real macOS window (manual procedure)

No automated test drives the real WKWebView window. Before a release, run this
on a Mac with the Accessibility and Screen Recording grants (System
Settings › Privacy & Security) for the terminal:

1. Build or install the app, then start it with a throwaway home so the
   owner's data stays untouched:
   `HOME=$(mktemp -d) open -n /Applications/FASTag.app`. The webview's
   localStorage, which holds the theme, still lives in the real
   `~/Library/WebKit/de.openms.fastag`, so do not toggle the theme blindly.
2. Run `python3 test/spec/specrun.py --fastag /Applications/FASTag.app/Contents/Resources/resources/fastag/bin/FASTag --tier fast --replay-out /tmp/replay`.
   This gives the reference outputs for each workflow.
3. Run each workflow of 7.1 in the app on `test/fixtures/Ecoli_MS2_small.mzML`
   (Mass-shift survey and Database reduction with `Ecoli_shortlist.fasta`).
   Then compare each Results view with the oracle's expectations
   (`node -e "import('./gui/e2e-real/oracle.mjs').then(o => console.log(o.expectedViews({...})))"`)
   and the numbers with the files of step 2.
4. Help › Send Feedback saves a screenshot and `report.json`, with the
   workflow and every form value, under the app's feedback folder: attach them.
5. With the screen locked, menus can still be driven through AX `AXMenuBar`
   and keys through CGEvent `postToPid`, but not native Open/Save panels.
   Esc during a run cancels it. Helpers: `work/ui-test/lanes/A-1165/`
   (outside the repository).

The app's own self-test (`FASTAG_SELFTEST_OUT=<file>`) and the bundled CLI
under the spec runner are the automated real-binary checks on macOS.

### 6.5 Platform matrix

| | macOS arm64 | Linux x64 | Linux arm64 | Windows x64 |
|---|---|---|---|---|
| Runner | macos-15 | ubuntu-24.04 (CLI), ubuntu-22.04 (GUI) | ubuntu-24.04-arm | windows-2022 |
| CLI under test | ci.yml bundle `FASTag-bundle-macos-arm64` (or the release dmg) | ci.yml `FASTag-linux-x64-portable` (or the release tarball) | ci.yml `FASTag-linux-arm64-portable` (or the release tarball) | release zip |
| CLI spec cases | full tier | full tier | full tier | full tier |
| ctest (PRs, ci.yml/windows.yml) | `spec_fast_test`, `spec_coverage_test` | same | same | same (skips without python3) |
| GUI (gui-matrix.yml only) | e2e suite + replay (Chromium, WebKit), argv from the Rust `build_args` | real app built from the ref, WebKitGTK, tauri-driver, real CLI | none (PLAT-LNX-04 open) | installed app (the commit's windows.yml release candidate in a candidate run, else a branch dispatch or the release), WebView2, tauri-driver |
| Real window | manual (6.4) | automated | — | automated |

| ID | Item |
|---|---|
| PLAT-MAC-01 | macOS arm64: CLI spec suite (full) |
| PLAT-MAC-02 | macOS arm64: Playwright e2e build (Chromium, WebKit) |
| PLAT-MAC-03 | macOS arm64: real-output replay (outputs made on the runner) |
| PLAT-MAC-04 | macOS arm64: the real window (manual procedure) |
| PLAT-LNX-01 | Linux x64: CLI spec suite |
| PLAT-LNX-02 | Linux arm64: CLI spec suite |
| PLAT-LNX-03 | Linux x64: real app (WebKitGTK) + real CLI via tauri-driver |
| PLAT-LNX-04 | Linux arm64: real app via tauri-driver |
| PLAT-WIN-01 | Windows x64: CLI spec suite (release zip) |
| PLAT-WIN-02 | Windows x64: installed app (WebView2) + bundled CLI via tauri-driver |
| PLAT-ALL-01 | Coverage report as a CI artifact (test-matrix.yml for the CLI, gui-matrix.yml for the GUI) |
| PLAT-ALL-02 | The GUI matrix is a target of its own: release candidates (dispatch, `candidate=true`; it gates the release), PRs labelled gui-full-test, dispatch; never nightly or on every PR; locally `npm run test:gui-matrix` |

### 6.6 The workflows, and when to run what

| What | When | Where |
|---|---|---|
| fast spec tier and traceability check | ctest `spec_fast_test`, `spec_coverage_test`: in ci.yml's test jobs, which run on pull requests and pushes to main; in windows.yml's, which run on pushes to main and tags (no pull_request trigger) | ci.yml, windows.yml (unchanged jobs) |
| CLI matrix: the full tier on four platforms, coverage report `coverage` | nightly (02:17 UTC) and `workflow_dispatch` (`cli_source`, `cli_ref`, `release_tag`, `tier`) | `test-matrix.yml` |
| GUI matrix: real app on Linux and Windows, replay and the e2e suite on macOS, coverage report `coverage-gui` | a **release candidate** (`workflow_dispatch` with `candidate=true` on the release branch, every release including patch releases; `tools/release-preflight.sh --dispatch`); a pull request **labelled `gui-full-test`** (each push while the label is on); `workflow_dispatch` (`platforms`: all, macos, linux, windows) | `gui-matrix.yml` |
| the same GUI matrix on one machine | before a feature release, after a large GUI change | `cd gui && npm run test:gui-matrix -- [--fastag <CLI>] [--app <app>] [--species]` (`gui/e2e-real/gui-matrix.mjs`): the macOS replay (needs cargo for the Rust `build_args` and a CLI with the taxonomy index); the Linux real app (rebuilt only when missing: delete `src-tauri/target/debug/fastag` after GUI changes); the Windows installed app (settings and History kept) |

A release candidate's GUI matrix (dispatch with `candidate=true` on the
release branch) waits for that commit's ci.yml and windows.yml candidate runs
(the Linux and macOS CLI, the Windows installer); `tools/fetch_test_cli.sh`
fetches them with `CLI_SHA` and `CLI_SHA_EVENT=workflow_dispatch`. Its job
"gui release gate" passes only when every part passed, and ci.yml publishes
the tag of that tree only then (doc/CI.md, "The GUI release gate"). A tag no
longer runs the matrix itself: it would test the same tree again. For a large GUI
change, label the pull request or dispatch the workflow.

**What each GUI leg tests.**

| Event | macOS and Linux | Windows |
|---|---|---|
| release candidate (`candidate=true`) | the commit's own ci.yml release candidate (a dispatch run whose "release candidate" job passed) | the commit's own windows.yml release candidate |
| labelled pull request | the pull request's own ci.yml CLI build (waited for). The Linux app is built from the pull request. | windows.yml builds no installer for a pull request. The leg uses a green `gui_dry_run` dispatch of windows.yml on the branch when there is one. Without one it installs the latest release, so it checks the released app and does **not** test the pull request's Windows code. The job summary names the app under test. |
| dispatch | the newest green build of `cli_ref` | the latest release, or `release_tag` |

A candidate run waits for its commit's ci.yml and windows.yml candidate runs
to finish (GUI jobs may take up to 330 minutes, which includes this waiting).
A tag no longer runs the matrix: the candidate's run on the same tree is the
release gate.

Neither workflow builds FASTag, and neither writes a cache. The Linux leg
builds the app (debug) from the ref. The CLI comes from
the newest green ci.yml run, or from the commit's own candidate run, or from a
release. tauri-driver is restored from the caches ci.yml and windows.yml keep,
and built when missing. A pull request without the label runs only job plan
(seconds), unless it touches the GUI, the CLI's option declarations or the
OpenMS pin: then plan picks mode pr, which runs gui-linux and gui-webkit (the
e2e suite in WebKit on macOS) and nothing else (doc/CI.md, "GUI checks on
pull requests").

## 7. The GUI

### 7.1 Workflow × Setup step

There is one item per workflow (TAGS, QC, SHIFT, SPECIES, DBRED, TRIAGE,
CHAR) and step: Task, Inputs, Settings, Outputs, then a real run (RUN) and
its Results (RESULTS). The steps are covered by the existing e2e and Vitest
suites. RUN and RESULTS are the new real-output tests.

| ID | Item |
|---|---|
| GUI-W-TAGS-TASK | Generate tags: Task tile, detail, Continue |
| GUI-W-TAGS-INPUTS | Generate tags: Inputs (one file, optional FASTA/entrapment) |
| GUI-W-TAGS-SETTINGS | Generate tags: Settings basic fields and Advanced |
| GUI-W-TAGS-GAPS-DA | Gaps at a Da tolerance (`-gaps_da`, removed in 1.21): not in the form or a run; the Ion trap CID preset leaves gaps alone; Help (Gapped tags, Instrument presets, E-value) says what the default does to ion-trap tags and E-values |
| GUI-W-TAGS-OUTPUTS | Generate tags: products (ProForma, USI, spectra) |
| GUI-W-TAGS-RUN | Generate tags: a real run of the real CLI from the GUI |
| GUI-W-TAGS-RESULTS | Generate tags: every output visible, numbers equal the files |
| GUI-W-QC-TASK | Run QC: Task |
| GUI-W-QC-INPUTS | Run QC: Inputs |
| GUI-W-QC-SETTINGS | Run QC: Settings (Spectra to read) |
| GUI-W-QC-OUTPUTS | Run QC: products |
| GUI-W-QC-RUN | Run QC: a real run |
| GUI-W-QC-RESULTS | Run QC: every output visible, numbers equal |
| GUI-W-SHIFT-TASK | Mass-shift survey: Task |
| GUI-W-SHIFT-INPUTS | Mass-shift survey: Inputs (FASTA or shipped proteome, none) |
| GUI-W-SHIFT-SETTINGS | Mass-shift survey: Settings |
| GUI-W-SHIFT-OUTPUTS | Mass-shift survey: products and their wiring (needs recon) |
| GUI-W-SHIFT-RUN | Mass-shift survey: a real run |
| GUI-W-SHIFT-RESULTS | Mass-shift survey: every output visible, numbers equal |
| GUI-W-SPECIES-TASK | Species: Task |
| GUI-W-SPECIES-INPUTS | Species: Inputs |
| GUI-W-SPECIES-SETTINGS | Species: Settings (rank, spectra to read) |
| GUI-W-SPECIES-OUTPUTS | Species: products |
| GUI-W-SPECIES-RUN | Species: a real run (needs the taxonomy index) |
| GUI-W-SPECIES-RESULTS | Species: every output visible, numbers equal |
| GUI-W-DBRED-TASK | Database reduction: Task |
| GUI-W-DBRED-INPUTS | Database reduction: Inputs (FASTA required, background) |
| GUI-W-DBRED-SETTINGS | Database reduction: Settings (engine, protease, variable mods) |
| GUI-W-DBRED-OUTPUTS | Database reduction: products (engine extension) |
| GUI-W-DBRED-RUN | Database reduction: a real run |
| GUI-W-DBRED-RESULTS | Database reduction: every output visible (FASTA and config as file rows) |
| GUI-W-TRIAGE-TASK | Triage: Task |
| GUI-W-TRIAGE-INPUTS | Triage: Inputs (identifications optional) |
| GUI-W-TRIAGE-SETTINGS | Triage: Settings (q-value, triage E-value) |
| GUI-W-TRIAGE-OUTPUTS | Triage: products (census wiring) |
| GUI-W-TRIAGE-RUN | Triage: a real run |
| GUI-W-TRIAGE-RESULTS | Triage: every output visible, numbers equal |
| GUI-W-CHAR-TASK | Characterize: Task |
| GUI-W-CHAR-INPUTS | Characterize: Inputs |
| GUI-W-CHAR-SETTINGS | Characterize: Settings |
| GUI-W-CHAR-OUTPUTS | Characterize: products (alkylation raise) |
| GUI-W-CHAR-RUN | Characterize: a real run |
| GUI-W-CHAR-RESULTS | Characterize: every output visible, numbers equal |
| GUI-W-EXTRA-RESULTS | Outputs no workflow writes by default (precursor charge check, alkylation from tags, spectra with tags) are visible |

### 7.2 Results tabs and sub-views

| ID | Item |
|---|---|
| GUI-R-OVERVIEW | Overview: tiles, Main result, Key figures, Calls, Checks, 'Asked for, but not written' |
| GUI-R-OVERVIEW-LINKS | Overview tiles open their tab and section |
| GUI-R-TAGS | Tags: grid, 'Showing X of Y' = file rows |
| GUI-R-TAGS-FILTERS | Tags: filters commute, E-value monotone |
| GUI-R-TAGS-EXPORT | Tags: export shown rows (TSV/CSV), Stitch/ALPS reads |
| GUI-R-TAGS-DBHIT | Tags: database hit column and protein positions |
| GUI-R-SPECTRUM | Spectrum: ladder on the dumped peaks, navigation, zoom |
| GUI-R-SPECTRUM-ALIGN | Spectrum: alignment on the database |
| GUI-R-QC | QC: summary tiles, sections, the file's MS/MS count and instrument shown |
| GUI-R-QC-MZQC | QC report saved as .mzQC: read through the CLI (-qc_read); Overview tiles and the QC page show its values, missing tiles say the run wrote mzQC |
| GUI-R-SHIFT-PLACEMENTS | Mass shifts › Placements = recon rows |
| GUI-R-SHIFT-TABLE | Mass shifts › Mass-shift table = delta rows |
| GUI-R-SHIFT-RESIDUE | Mass shifts › By residue (matrix, pooled tables, export) |
| GUI-R-SHIFT-IDS | Mass shifts › Identifications (mzTab); idXML/mzid as file rows |
| GUI-R-SHIFT-GAPS | Mass shifts: mass-gap chart (view, range, UniMod marks) |
| GUI-R-SHIFT-SPECTRA | Mass shifts: Spectra per mass shift, Mass-shift accounting |
| GUI-R-SPECIES | Species: Taxon ranking = file rows |
| GUI-R-SHORTLIST | Shortlist: table = file rows, files reduced FASTA and engine configuration |
| GUI-R-TRIAGE | Triage: overview charts, filter, export, run summary |
| GUI-R-DIGEST | Digest: Protease, Labels, Alkylation, Precursor mass gaps |
| GUI-R-GLYCO | Glyco: table and filters |
| GUI-R-SCANLINKS | Scan cells open the Spectrum tab (Glyco, Triage, Mass shifts) |
| GUI-R-OPEN | Open tags… / Open report… on a file from disk (sniffers) |

### 7.3 States

The states are empty, running, success, partial, failure, cancelled, huge and
withheld. Each is told apart in the DOM, and each has a fixture of the e2e
bridge (`slow`, `batch-fail`, `dia-refusal`, `big`, `existing`,
`interrupted`).

| ID | Item |
|---|---|
| GUI-S-EMPTY | Empty: 'No results yet' and the empty states of every tab |
| GUI-S-RUNNING | Running: progress, run pill, locked actions |
| GUI-S-SUCCESS | Success: toast, tabs of the workflow, checks after the run |
| GUI-S-PARTIAL | Partial: 'Reports may be partial', 'Asked for, but not written', batch with failures |
| GUI-S-FAILURE | Failure: banner with FASTag's reason, log, copy command; refusal (exit 11) |
| GUI-S-CANCELLED | Cancelled: SIGTERM first (Windows: the run's stop event, #173; ended at once when the CLI does not listen), CLI ended, earlier outputs unchanged, only its temporary files removed, History status; on Windows `windows.test.mjs` cancel (exit 143, "Stopped on request", the earlier tags table unchanged) |
| GUI-S-VERSION | Another CLI version: the app runs only the FASTag program of exactly its own version (x.y.z and any suffix equal, build metadata ignored); another one, or one that does not say its version, is refused with one message naming both versions and the fix; Run, the batch, a History Re-run, the input check, the Spectrum tab and Export INI start nothing |
| GUI-S-HUGE | Huge table: 10M rows, at most 200 in the DOM; 1M rows first-rows time on the real backend |
| GUI-S-WITHHELD | Withheld: Outdated, Incomplete, Removed, Outputs overwritten |

### 7.4 Invariants: visibility and numbers

**Every output the CLI writes for a run is visible in the GUI, as a view or
as a file row with Reveal and Open.** `oracle.mjs` `OUTPUT_VIEWS` maps every
output option to its place:

| Output option | Place in Results |
|---|---|
| `out` | Tags |
| `qc_out` | QC |
| `recon_out` | Mass shifts › Placements |
| `delta_out` | Mass shifts › Mass-shift table |
| `recon_id_out` (mzTab) | Mass shifts › Identifications (mzTab) |
| `recon_id_out` (idXML, mzid) | Mass shifts, as a file row |
| `delta_spectra_out` | Mass shifts › Spectra per mass shift |
| `delta_counts_out` | Mass shifts › Mass-shift accounting |
| `massgap_out` | Digest › #dg-gap |
| `species_out` | Species |
| `shortlist_out` | Shortlist |
| `fasta_out`, `search_config_out` | Shortlist, as file rows |
| `census_out`, `census_sorted_out` | Triage |
| `census_summary_out` | Triage › Run summary |
| `digest_out` | Digest › #dg-digest |
| `label_out` | Digest › #dg-label |
| `alkylation_out` | Digest › #dg-alk |
| `glyco_out` | Glyco |
| `alkylation_tags_out`, `check_header_out`, `out_spectra` | anywhere, as a view or a file row |

`oracle.test.mjs` fails when an output option of the manifest, or a file
product of `setup/products.ts`, has no entry. When a run also writes the
ranking (`census_sorted_out`), its census table (`census_out`) has no view of
its own. The ranking shows the same rows, and the CLI cases check that it
does (`census_consistent`). The removed options
`label_discovery_out` and `search_shifts_out` write nothing.

**Every number the GUI shows equals the file.** Section 2 lists the number
checks. The probe (`oracle.PROBE`) is one script that both drivers run in the
page: Playwright's `evaluate` and WebDriver's `execute/async`. So the e2e
build, WebKitGTK and WebView2 are judged by the same code.

| ID | Item |
|---|---|
| GUI-V-01 | Every output the CLI writes for a run is visible: a view, or a file row with Reveal/Open |
| GUI-V-02 | The oracle knows every output option of the manifest |
| GUI-V-03 | Precursor charge check (`-check_header_out`) has its own Digest section (PR #164) |
| GUI-V-04 | Alkylation from tags (`-alkylation_tags_out`) has its own Digest section (PR #164) |
| GUI-N-01 | Tags: 'Showing X of Y' total = rows of the tags file |
| GUI-N-02 | QC: the tiles show the file's values (`count_ms2`, instrument, whole tokens) |
| GUI-N-03 | Tables (shortlist, triage, placements, mass-shift, glyco): 'N rows' = file rows |
| GUI-N-04 | Species: ranking rows and top taxon = file |
| GUI-N-05 | Overview figures = the reports (MS2 count, tags, calls) |
| GUI-N-06 | GUI run equals the CLI run: History argv re-run on the CLI gives byte-identical outputs |

### 7.5 Round trips

| ID | Item |
|---|---|
| GUI-RT-01 | Presets: save, load, diff over the workflow |
| GUI-RT-02 | Export INI… writes the request; the CLI runs it |
| GUI-RT-03 | Import settings from an INI (PR #165) restores the form |
| GUI-RT-04 | History: Re-run sends the recorded params; Settings into form |
| GUI-RT-05 | Copy command line = the argv Run starts = History argv |
| GUI-RT-06 | Last-used session offered at start |
| GUI-RT-07 | History Re-run repeats Setup's checks on the files as they are now: unchanged inputs start; a missing input, a block of the input check or settings FASTag refuses start nothing and History says why with Open its settings in Setup; red flags (ion trap), D-03 and outputs to overwrite are asked again, never answered from the original run; a batch job's row is checked on its own file |

### 7.6 Keyboard, accessibility, themes, window sizes

The app window defaults to 1200×800 with a minimum of 960×600
(`tauri.conf.json`); a window larger than its monitor's work area opens
shrunk to it, not below the minimum, and on Windows one that sticks out of
it opens moved inside (`window_fit.rs`, unit-tested). The theme cycles
System › Light › Dark through `<html data-theme>`.

| ID | Item |
|---|---|
| GUI-K-01 | Keyboard: views (Cmd/Ctrl+1..4), parameter search (Cmd/Ctrl+K, /), Help (F1), Escape |
| GUI-K-02 | Keyboard: tabs (arrows, Home, End), table rows, Enter opens Spectrum |
| GUI-A11Y-01 | Roles and names: every control named, landmarks, live regions |
| GUI-TH-01 | Light theme: every view renders |
| GUI-TH-02 | Dark theme: every view renders, colours only change |
| GUI-WS-01 | Minimum window 960x600: no sideways scroll, tabs reachable |
| GUI-WS-02 | Default 1200x800 and large 1440x900+ |

### 7.7 Other flows

| ID | Item |
|---|---|
| GUI-B-01 | Batch: add files/folder, run, summary table = per-file reports |
| GUI-B-02 | Batch with an SDRF: comparison states |
| GUI-B-03 | Batch on the real CLI (two files, one refused) |
| GUI-X-01 | Release build carries no mock or fixture code |
| GUI-X-02 | Drops, native menu, close guard while busy |
| GUI-X-03 | Pre-run checks (probe) and after-run checks |
| GUI-X-04 | Help and documentation match the app |
| GUI-X-05 | Feedback report |

### 7.8 GUI decisions

These GUI decisions are part of the spec:

- **Species.** The ranking has one display rule, the 200-spectrum cutoff of
  the CLI species call. Below it the ranking reads "too little evidence". No
  search database is ever suggested from a ranking.
- **Run QC.** The page gives no verdict, and it says whether the spectra are
  profile or centroided.
- **`fasta_proteins`** stays at 3 in the GUI.
- **CLI output** is identical to main.
- **Spelling.** These texts use Oxford spelling ("analyser", "colour") except
  in option and control names, which keep their spelling.

`oracle.mjs` `PENDING_DECISIONS` names the decisions a tree does not
implement yet. While a decision is pending, the decisions test in
`replay.spec.ts` records what the page shows as an annotation instead of
failing. Since the integration branch of #163–#169 the species decisions
are enforced (the decisions tests, the species number check, and the unit
tests of the one species rule, `results/speciesRule.ts`, imported by Results
and Setup), and so is "no verdict". Since #172 (1.16.7) none is pending:
for mzML and MGF input, where the CLI counts no profile MS2 (it does so only
for mzPeak with Profile picking), the QC page and the Overview's QC note say
the spectrum types of the input check the run was started with, a snapshot
its record keeps ("Centroided (input check at run start)"),
and "not counted for this run" for a run without one.

| ID | Item |
|---|---|
| GUI-D-01 | Species ranking display: one rule, the CLI call's 200-spectrum cutoff; below it "too little evidence" |
| GUI-D-02 | No search database suggested from a species ranking |
| GUI-D-03 | Run QC: no verdict; profile or centroided stated |
| GUI-D-04 | `fasta_proteins` stays 3 in the GUI |
| GUI-D-05 | CLI output identical to main |

## 8. Traceability and the coverage report

- **IDs.** Area, group and item: `CLI-M-01`, `GUI-W-QC-RESULTS`,
  `PLAT-WIN-02`. An ID is never reused. A removed item is deleted from both
  this document and the matrix.
- **The matrix.** `items[].tests` maps each ID to its tests: spec cases by
  regex, ctest names, Playwright, replay, tauri-driver, Vitest, Node and Cargo
  files (optionally with a text the file must hold), workflow steps, and
  manual procedures. `pending:` marks planned work and counts as uncovered.
- **What counts as covered.** An item is **covered** when a reference
  pins its assertion:
  - spec cases by regex;
  - a ctest by name;
  - a replay or tauri-driver test by its title;
  - a file reference with `#<text>` that the file must hold.

  A whole-file reference without a text (`pw:setup.spec.ts`) says only that
  the file exists, so it counts as **file-level**. The report lists these
  separately, so a test suite that merely exists is not read as coverage.
  With results, an item is verified only when no platform failed it. The
  report gives the result per platform for the spec cases.
- **What a result says.**
  - **Known defect or pending decision.** A test that passed only because
    of a known defect (a `KNOWN_GAPS` output, an `xfail` case) or a pending
    decision is reported as **xfail**, not as a pass, and so is the
    item.
  - **Platforms.** `--expect-platforms` (test-matrix.yml lists the four)
    makes a case reference **incomplete** unless every platform passed it.
    Each test workflow reports its own part: the CLI items in test-matrix.yml,
    the GUI items in gui-matrix.yml.
  - **Option count.** The count of options set separates those a spec case
    runs from those only named in a ctest script.
- **The report.** `python3 test/spec/coverage.py [--results 'spec-*.json']
  [--pw-json replay-results.json e2e-results.json] [--node-json
  'visibility-*.json'] --md coverage.md --json coverage.json`. For every ID
  it gives covered, manual or uncovered and, with results, pass, fail, xfail
  or not run. It also lists the CLI options no test sets. `--check` (ctest
  `spec_coverage_test`) fails on a broken reference, an item of the matrix
  without a table row in this document (an ID named only in prose does not
  count), an ID this document names that the matrix lacks, or a stale
  `matrix.json`.

## 9. Known defects, open gaps, follow-ups

- Defects found by these tests are in `output/test-spec/DEFECTS.md`, outside
  the repository. They are marked in the tests as described in section 1.
- Open gaps are the `pending:` items and the IDs the coverage report lists as
  uncovered. They include the Linux arm64 real app (PLAT-LNX-04), a batch run
  on the real app (GUI-B-03) and the variable-modification levels
  (CLI-P-modifications). INI import (GUI-RT-03) points at PR #165's tests.
- Done on the integration branch of #163–#169: `check_header_out` and
  `alkylation_tags_out` have their Digest sections in `OUTPUT_VIEWS`,
  `KNOWN_GAPS` is empty (D-01 fixed by #164), the reopened run's Overview
  reads its kept log lines (D-02 fixed by #165), the atomic-write items are
  enforced (#168), and `PENDING_DECISIONS` is false but for
  `qcProfileCentroid` (mzML), which #172 (1.16.7) made false too.
- Follow-ups:
  - **#165.** Re-run `oracle.test.mjs` and the live replay after any change
    to `products.ts`, `tasks.ts` or the bridges, because the workflow
    outputs are compared option by option.
  - **e2eBridge.ts.** A `?fixture=replay` that loads a REPLAY_DIR itself would
    replace the page-side injection of `replay.spec.ts`.
