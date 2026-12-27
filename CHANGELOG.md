# Changelog

## Unreleased

### Changed

- **Citation metadata (FAIR4RS).** `CITATION.cff` and `codemeta.json` carry the Software Heritage release
  identifier of v1.29.1 (`swh:1:rel:6c205cce135a678bfbaaafe44ae236d2ecd9f94a`) next to the origin identifier;
  the OpenMS 3 reference lists all 32 authors with volume and pages instead of "et al."; the publication dates
  of the DirecTag and OpenMS references in `codemeta.json` are their real ones (2008-07-17, 2024-02-16), not
  an old release date; `codemeta.json` adds `readme`, `buildInstructions`, `contIntegration`,
  `copyrightHolder` and a link to the benchmark harness. `LICENSES/OpenMS-BSD-3-Clause.txt` holds the OpenMS
  licence text. No change to the program.
- **Licence: BSD 3-Clause, the licence of OpenMS, instead of MIT.** `LICENSE`, every SPDX header, `CITATION.cff`,
  `codemeta.json`, the GUI and benchmark-package metadata, the installer licence page, the About dialog and the
  notices name BSD-3-Clause. Third-party components keep their own licences. Releases up to 1.29.1 stay available
  under MIT.

### Fixed

- **CHANGELOG 1.29.1.** The identity check of the SILAC speed fix covered 46 runs of 43 distinct files with one
  SILAC RAW (PXD000044), not 46 files; the 1.29.1 entry now says so.

## 1.29.1 (2026-12-26)

The SILAC call of the run QC no longer slows FASTag down with more threads, and -qc_no_silac leaves it out where its
extra MS1 pass costs too much. Output is unchanged.
A patch the day after 1.29.0 on the owner's order: it adds an option (doc/RELEASING.md rule 14 would make that a
minor version) and is a speed fix (rule 2 would have it wait for the weekly release).

### Added

- **`-qc_no_silac`** leaves out the experimental SILAC call of `-qc_out`: its
  rows read n/a and the second pass over the MS1 spectra does not run. That
  pass costs about 1.1 s per QC4Life Orbitrap RAW file at 3 threads (20 files:
  107 s with the call). Default unchanged. With FASTAG_LABEL_FORMAT=5 the pass
  still runs for `-label_out`, but the QC report has no call. Without a report
  that holds the call (no `-qc_out`, an `.mzQC` beside `-out`, `-subsample`)
  the flag warns that it is ignored. In the app: Run QC, Leave out the SILAC call.

### Changed

- **The SILAC call no longer slows down with more threads.** Its MS1 pass
  opened a parallel region for every MS1 spectrum, and at many threads waking
  and parking them cost more than the work (PXD000865, 40 files: 10.6 s at 24
  threads, 25.2 s at 96). The scans are now summed in batches, one parallel
  region per batch: 5.3 and 5.2 s. The call, the tags and every report row are
  unchanged (46 runs of 43 files: mzML, Thermo RAW, timsTOF and one SILAC RAW). A run without
  MS1 spectra no longer evaluates its precursors against none.

## 1.29.0 (2026-12-25)

QC monitoring: time-resolved tagging, MS1 TIC dips and gaps in the run QC report, and QC without a tag table.
Clean-up of experimental options: one removed (`-delta_loc_model`), species call and SILAC detector reworked.

### Added

- **QC monitoring.** `-qc_monitor` appends a `monitor` section to the QC TSV:
  tagging and MS2 intensity per retention-time window, MS1 acquisition gaps,
  MS1 TIC dips, and the mass error of an MS1 and an MS2 reference ion
  (`-qc_ms1_ref`, `-qc_ms2_ref`). `-qc_dips_out` writes the filtered TIC
  events with the tag yield beside each (`-qc_dip_min_s`, `-qc_dip_trim_pct`),
  and `-qc_dip_refs` marks sustained events that recur in other runs of the
  same method. The row `tic_drop_alert` is 1 for two or more retained drops or
  one of at least 120 s. The thresholds are exploratory. Tags and the existing
  QC rows are unchanged. See doc/QC-MONITOR.md.
- **QC monitoring in the app.** Run QC has the setting Acquisition monitor;
  the reference ions and the drop settings are under Advanced, Run QC. The QC
  tab shows the monitor's rows in an Acquisition monitor section, with the tag
  yield per minute as a chart. `-qc_dips_out` and `-qc_dip_refs` remain
  command-line only.
- **QC without a tag table.** `-qc_out` without `-out` counts tags
  (`tag_count`) without writing them and runs the full monitor. An `.mzQC`
  name then also carries every report row as the table `FASTAG:0000001`, with
  its vocabulary embedded. Before, a run without `-out` was refused.
- **SILAC labels in the run QC (experimental).** `-qc_out` now runs the
  reworked SILAC detector (below) and reports its call in two new rows at the
  end, `silac` and `silac_unconfirmed` (`qc_version` 7); the app shows it as a
  tile on the Overview and the QC tab and as a column of the batch table. `n/a`,
  with the reason, for MGF and mzPeak input and with `-subsample`; an `.mzQC`
  report beside `-out` has no such rows. No other output changes. It costs a
  second pass over MS1: 2.5 to 4.3 s in place of 1.7 to 2.9 s on three
  Orbitrap files, 52 s in place of 16 s and 3.7 GB in place of 2.0 GB on a
  timsTOF run (16 threads).

### Changed

- **`-species_call decoy` (opt-in) tests the spectra a taxon explains alone.**
  Before, the spectra a taxon shares with a stronger relative were predicted
  from the k-mer overlap of the index, which was too low: a human run had ten
  genera `present`. Now the shared spectra are counted in the run and a taxon
  is tested on the rest, in one pass (Bonferroni instead of
  Benjamini-Hochberg; the reason `unstable` is gone). On the 37 Orbitrap runs
  of the species benchmark, genera called that are not in the truth went from
  384 to 30, and truth genera found from 53 to 52 of 56. `share` is now the
  exclusive spectra over the run's spectra with taxon evidence, `decoy_expected`
  the shared spectra plus the random part, and the shipped `tau` is 0.01
  (was 0). Still not tested on held-out data. The report without
  `-species_call` is unchanged. See doc/SPECIES-DETECTOR.md.
- mzML input: the total ion current an MS1 spectrum states (MS:1000285) is
  read for the monitor. mzPeak input: a monitored run reads the archive as a
  stream at every thread count, and keeps the MS1 peaks the monitor needs.
- An empty `DOTNET_ROOT` counts as not set on macOS and Linux too, so the .NET
  runtime beside the executable is used for Thermo .raw input.
- **Experimental SILAC detection, reduced.** The run QC reports its call
  (above); its full rows still need `FASTAG_LABEL_FORMAT=5` with `-label_out`
  (development only). The detector claims less:
  - A label that the MS1 pairs support is `present` only when its y1 check,
    its tag-end check or the new contrast check passes; before, the pairs were
    enough. Otherwise it gets the new call value `unconfirmed`. The
    run section `silac5` lists them in a new row `unconfirmed`; `silac` lists
    the present labels only. A failed tag-end check is no veto.
  - The contrast check (rows `contrast_check`, `ends_light`, `y1_light`): the heavy tag end must be at least 5 standard
    errors more frequent in the MS2 of the heavy forms than in the MS2 of the
    light forms, which cannot show it. On ion-trap tags a heavy end counts
    within 0.3 Da. A failed y1 check rejects a label only when no check
    confirms it.
  - The y1 and tag-end checks read the heavy form of a pair and give one vote per pair,
    however often it was fragmented. The y1 check: a pair with both y1 ions
    does not vote (it confirmed before), nor does an MS2 of an unknown
    analyzer. The tag-end check: the heavy form must have a tag ending in the
    heavy residue (K+4, R+6, K+8, R+10); it passed on any K or R end before,
    light ones included, as a label elsewhere on the peptide gives (ICPL,
    dimethyl). A spectrum with the a2 ion of A+L (157.1335) gives no R+10 y1
    and no R+10 end (that y1 is 6.7 ppm from the b2 of A+L).
  - The 6.0201 Da shift is `Arg6 or Lys6` (row keys `Arg6 or Lys6.*`, before
    `Arg6.*`): a Lys6 project had been called Arg6. It is judged as Arg6
    (R+6 y1 and ends) and as Lys6 (K+6 y1 and ends; new rows `lys6_y1_*`,
    `lys6_ends_*`); a new row `Arg6 or Lys6.residue` names the reading that
    passes (`Arg6`, `Lys6`, `Arg6+Lys6`), else `-`.
  - Removed: the heavy-only call by tag ends (basis `tag_ends`) with its
    enrichment-peak check and its Arg10 alias resolver (rows `<L>.heavy_ends`,
    `heavy_light_partner`, `heavy_light_decoys`, `heavy_enrichment`,
    `heavy_enrichment_decoys`, `ms1_check`), and the tag-end SILAC report it
    read (sections `route` and `silac2`). A heavy-only run is not called.
  - Removed: the development variables `FASTAG_SILAC3_SET`,
    `FASTAG_SILAC3_DUMP` and `FASTAG_SILAC4_FEATURES`; set, they do nothing.
  - Faster, with the same results: positions shared by several mass shifts are
    read once, and on timsTOF only the frame's peaks near the precursor's ion
    mobility.
  - Unchanged: the MS1 pair rule and its decoys, the 2 mDa median check,
    heavy proline set apart.

  On the 358 development runs (in-sample, descriptive), against 1.28: true
  Orbitrap labels called `present` 133 -> 127 of 134 (now 6 `unconfirmed`, 1
  `not_detected`), true timsTOF labels 6 -> 5 of 6, and labels the truth calls
  absent 3 -> 0 (now 3 `unconfirmed`). See doc/DESIGN-digest.md,
  "Experimental SILAC, reduced".
- FASTag builds against OpenMS develop at `191469db77` (before:
  `3f5f455274`), which bounds the cache of the mzPeak reader. Tags and mzPeak
  members are unchanged apart from the OpenMS version string; peak memory
  changed by less than 0.2% on two inputs. (#443)

### Removed

**Breaking on the command line:** this option there stops the run with exit code 6 and says why.

- `-delta_loc_model`: the mass-shift survey always localizes with the `strict` rule, the default since 1.16 (a
  shifted ion's peak that is an H2O or NH3 loss satellite of an observed unshifted ion does not count). The other
  value, `unique`, counted such peaks; a run that gave it may now leave some gaps unlocalized, among them -18.011 Da
  gaps on S or T. No replacement.
- **INI files keep working:** `delta_loc_model` at `strict` in an INI or CTD (`-write_ini`, `-params_out`) is
  ignored with one warning line, and the run goes on. `unique` in an INI, the item in a JSON `-ini` and the option
  on the command line stop with exit code 6. The app drops a saved value (its one-line summary names it at any
  value, `strict` too) and no longer shows "Localization evidence" (Mass-shift survey, advanced). The row of
  `data/cli/removed-options.tsv` for `-delta_loc_model count` (a removed value of 1.21) is replaced by the
  option's own row.

### Fixed

- A cancelled run no longer leaves the unpacked copy of a Bruker `.d.zip` in the temporary folder. On Windows it
  still does when it is cancelled while the copy is being written or read.

## 1.28.0 (2026-12-21)

### Changed

- **Lower memory use during mzPeak export.** FASTag uses OpenMS develop at
  `3f5f455274` to stream selected spectra to the mzPeak writer in input order.
  Median peak memory fell 26.9% and 34.7% on two RAW inputs. Median wall time
  rose 5.1% and 5.5%, respectively. Tag tables and uncompressed archive
  members matched the previous export path at the same OpenMS pin. Compared
  with 1.27.0, the cluster export case differed only in the OpenMS version
  string in `mzpeak_index.json`. (#437, #438)
- **Experimental SILAC detection.** With `FASTAG_LABEL_FORMAT=5` and
  `-label_out`, FASTag validates settings before processing input, applies
  consistent resolution and Pro6 separation rules to Arg6 evidence, and can
  recover heavy-only Arg10 when high-resolution fragment and precursor
  isotope evidence agree. On eight fresh acquisitions from one study,
  label recovery rose from 23/28 to 26/28. Six verified light-only controls
  produced no SILAC calls. (#435)

### Documentation and CI

- Corrected the reported glyco identification shares for PXD003531. (#436)
- Windows mzPeak regression failures now include the FASTag command logs. (#434)
- Updated the score and node baselines to 1.27.0. CI temporarily compares
  scoring outputs during the OpenMS transition. (#433, #439)

## 1.27.0 (2026-12-20)

### Changed

- **mzPeak export includes spectrum type.** FASTag now builds against OpenMS
  develop at `a37ab80b6c`. The mzPeak writer adds a nullable `spectrum_type`
  column to `spectra_metadata.parquet` and records its mapping, the updated
  member checksum, and the OpenMS version in `mzpeak_index.json`. In six
  comparisons on each of macOS arm64 and Linux arm64, tag tables, peak data,
  precursors, scans, and selected ions were byte-identical to 1.26.1. (#429)
- **Delta annotations can change with the OpenMS pin.** On the PXD014764 node
  gate sample, two `-delta_out` rows gained modification annotations or updated
  their classification. Tag and reconstruction tables were byte-identical.

## 1.26.1 (2026-12-20)

### Fixed

- **Windows mzPeak streaming.** Runs with more than 8 threads using `-subsample` or
  `FASTAG_MZPEAK_PATH=stream` could undercount spectra or fail with exit code 13 on valid archives.
  FASTag now allocates counters for every tagging thread, restoring complete run summaries and reports,
  including `q_db` when using `-entrapment_fasta`. (#426)
- **Exit code 13 diagnostics.** The error now says that the run discarded its outputs. (#426)
- **Spectrum plot.** Fast wheel events zoom around the pointer using the latest visible range.
  The page scrolls again when the plot reaches its zoom limit. (#421)
- **Gzip mzML retry.** When FASTag retries a read after an index or spectrum-count mismatch, stdout
  reports a single “FASTag took” line for the successful pass. Startup messages can appear twice. (#423)
- **MGF export.** mzML output from MGF and MGF.gz preserves the order in which TITLE and SCANS
  (`Scan_ID`) first appear in the input, regardless of thread count. (#425)

## 1.26.0 (2026-12-19)

### Changed

- **`-out_spectra .mzML` from mzPeak: the parameters come in the archive's order at every thread count (output
  change).** OpenMS writes the parameters of a spectrum (and of a precursor or a scan) in the order in which the
  process first met their names. Both mzPeak paths meet names on several threads at once, so on an archive whose
  spectra carry different parameters the order could differ from the file's and change from run to run (the values
  were the same). Streamed, an MS2's names could be met before those of the leading MS1. By index, a name first met
  after the first 64 spectra went to whichever parallel read met it first, and the reads that skip spectra (the
  acquisition probe's MS2, the screen's sample) could meet an MS2's names before those of an MS1 ahead of it, then in
  the same wrong order in every run. A run with `-out_spectra .mzML` now first reads the metadata of every spectrum
  once, in file order, on one thread, before any other read: by index, as the reader opens the archive; streamed, in
  an extra open (counted by `FASTAG_MZPEAK opens=` under `FASTAG_TIMING`), which the stream then shares, so the
  archive's index and metadata are not read again. The bytes change only where the order was not the file's; the
  OpenMS-written archives measured carry no spectrum parameter but the filter string and export the same bytes as
  before. The tags and every other output are unchanged, and so are runs without `-out_spectra` or with an `.mzpeak`
  one. On a streamed run, OpenMS's warning that the product of a chromatogram could not be read can print once more
  (it prints at every open of the archive). `mzpeak_passes_test` checks the order by index at 16 threads and streamed
  at 4 and 16.

- **An input replaced or written to during the run fails the run (exit code 2).** FASTag opens an input more than
  once: each thread's reader copy (mzML, MGF, and the cursors of a `.mzML.gz` or `.mgf.gz`) opens it again and reads
  at the byte offsets its original took from the first open, and some reads go by the path again (the run header,
  `-qc_out`'s run metadata, the SHA-1 of an MGF for `-out_spectra`, OpenMS's readers). On macOS and Linux nothing
  stops another program from renaming a different file onto the input meanwhile (a copy or download finishing, a sync
  client). Before, a reader copy then read the other file at the first file's offsets: wrong spectra or a parse error.
  The readers now note which file they first opened (device and inode, size and modification time; on Windows the
  volume serial number and file index) and refuse a later open that finds another file or the same file written to,
  and the run checks its input once more at the end. A run whose input file was replaced, written to (a new
  modification time is enough), moved away or deleted while FASTag read it now exits with code 2
  (INPUT_FILE_NOT_READABLE), writes no output file and says once: "Input '...' changed while FASTag was reading it:
  another file has taken its name. Run FASTag again on a file that stays unchanged until the run ends. No output was
  written." (or what else changed). An output written directly to a device or pipe such as `/dev/stdout` keeps what it
  already got, and the message names it ("do not use what was written to '/dev/stdout'"). On Windows the readers' open
  handles already refused such a rename; a write to the input is now caught there too. A folder input (a Bruker `.d`)
  and a pipe are not checked, and a file swapped away and back between two checks goes unnoticed. It changes no output
  of a run whose input stays unchanged.

### Fixed

- **GUI: a fast drag across the mass-shift chart zooms to where the button comes up** (GUI only, as the entry after
  it: the CLI and every file it writes are unchanged). The drag zoom (1.24.0) took the end of its range from the brush
  as last drawn. React, the app's interface library, draws a pointer move in a task of its own, so when the button
  came up before the last moves were drawn, the zoom ended short of the drag: a drag from -30 to +40 Da could zoom to
  -30 to +4.9 Da. The zoom now ends where the button comes up.

- **GUI: a fast stroke in the Feedback mark-up editor keeps its end.** The same race lost the pointer moves, and the
  release, that came before the editor had drawn them: a pen stroke dropped its last points, and a rectangle, arrow
  or redaction ended where it was last drawn, not where the button came up. A pen stroke now keeps every point, and
  every shape ends where the button comes up.

## 1.25.0 (2026-12-18)

### Added

- **Run QC qc_version 6: the tag-end K/R share in the TSV** (`-qc_out <name>.tsv`). The QC report gains a row:
  after the run-level rows comes `tag_end_kr_share`, which needs no database: the share of the
  tag ends matching a residue that are K or R (the `-digest_out` `share.kr` of the same run, with four decimals like
  the other shares; n = those ends), a tag-based cleavage specificity: 0.89-0.97 on 22 tryptic PXD000561 runs, about
  0.11 for ends at random residues; `n/a` on a Da fragment tolerance and when most tags come from MS2 tagged at a Da
  tolerance (ion trap). The optional PSM estimate rows (`-qc_psm_calibration`) still come last, after it. No PSI-MS
  term exists for the row, so the mzQC file holds the same metrics as before; its description names qc_version 6
  and the new TSV-only row. The row is not an identification metric and was not tested against identification
  rates. The earlier rows, the tags and every other output are unchanged by it; the GUI lists the row under Run QC,
  All values, Tags. The identity gate (`tools/baseline_identity.sh`) accepts a qc_version 5 report against a 6 one
  with or without the PSM estimate rows.

- `-extension_ppm_stop` (advanced, opt-in; app: Tagging, advanced, "Careful extension in ppm"): with `-extension`,
  MS2 tagged at a ppm fragment tolerance (Orbitrap, TOF) stop extending at a step that more than one residue mass
  fits, or whose peak has no complementary ion: the rule `-extension_da_stop` applies at a Da tolerance. Off by
  default; runs without it, and MS2 tagged in Da, are not affected. It changes the shortlist recipe
  (`-preset db_reduction`, `-extension 6`) on Orbitrap data when given, so a default change awaits a preregistered
  held-out test (acceptance/1.22/PREREG-extension-ppm-stop.md, a draft).

### Changed

- **Databases above 4 GiB of text are indexed in parts.** The suffix-array index of `-recon_out`, the shortlist
  outputs and `-fasta_proteins` refused a database whose text (each protein plus one separator, plus one) exceeded
  4,294,967,295 characters, with "Unexpected internal error (the value '...' was used but is not valid; Database
  exceeds the index's 4 GiB text limit.)" and exit 8. Real databases do: the target-decoy UniProt bacteria database of
  2016 (6.79 billion characters) and KEGG's prokaryote genes of 2021 (7.68 billion). Such a database is now split into
  parts of whole consecutive proteins, each with its own 32-bit suffix array, addressed with 64-bit positions, so every
  output is the one a single index over the whole database would give, however it is split, as long as that single
  index would stay within its per-tag search budget (`LOCATE_BUDGET`, 10,000 refinement steps; only a pathological set
  of collapse rules exhausts it, and then the parts can find more occurrences). A database below the limit is one
  part, built and queried as before (its masses: see the next entry). Memory grows with the database, 8 to 9 bytes
  per character at the peak in the runs measured, the database as read included: on Linux (32 threads, the run of
  the next entry) the 6.79-billion-character database, in two parts, took 3 min 38 s and peaked at 59.2 GB
  (55.1 GiB). Only a single protein of more than 4 GiB is refused, now naming the limit (exit 6). The membership
  filter of `-fasta` keeps its own limit (4 GB projected) and refuses such databases first; give them as
  `-recon_fasta`. `FASTAG_INDEX_PART_LIMIT=<n>` (characters per part) splits a small database the same way, for tests.

- **Masses taken from the database no longer depend on where its protein lies (output change).** The index of
  `-recon_out` took every mass over the database (a placement's flanks, its peptide mass, the fragment ladders of
  `-recon_localize`, the neighbouring residues of the mass-shift survey) as the difference of one double running sum
  over the whole concatenated database. That sum's rounding grew with the position: in the UniProt bacteria database
  of 2016 (3.39 billion characters) printed masses moved by up to 0.5 mDa, in its target-decoy version (6.79 billion)
  by up to 0.7 mDa (about 1 mDa at worst), and the same decoy placement printed a different `delta_mass` in the
  target-decoy run than in a run on the decoys alone (51 of 104 rows, up to 0.6 mDa). Each mass is now summed
  from the residues of its own window, so it is good to about 1e-11 Da wherever its protein is, and a database split
  into parts (above 4 GiB) still gives the masses of one index, bit for bit. The index no longer keeps prefix-mass
  checkpoints (8 bytes per 32 characters). Measured on Linux against the code before this change (c4215c6b), the
  139-spectrum E. coli fixture at 32 threads with `-extension 3 -recon_min_length 7 -recon_localize`:
  - target-decoy bacteria (two parts): 3,500 of 11,509 `-recon_out` rows print a different `delta_mass`, 3,411 of them
    0.0001 Da apart and 89 more (at most 0.0007 Da); no placement, `nterm_match`, `cterm_match` or other column
    changes. 5 of 37 `-delta_out` rows move to the next 0.0005 Da bin. The decoy rows are now byte-identical to the
    decoy-only run, the target rows (as before) to the target-only run. Peak memory 59.2 GB (55.1 GiB) instead of
    60.9 GB (56.7 GiB).
  - bacteria, targets only (one part): 3,449 of 11,405 rows (at most 0.0005 Da); 3 of 33 `-delta_out` rows;
    29.5 GB instead of 30.3 GB.
  - human reference proteome (PXD014764 f008, 16 threads, every output): 20 of 46,289 `-recon_out` rows, each by
    0.0001 Da; one of 1,840 `-delta_out` rows (and its `-massgap_out` histogram line) moves to the next 0.0005 Da bin;
    in `-recon_id_out` (mzIdentML) 32,464 of 39,069 full-precision `delta_mass` values move by at most 1.9e-6 Da,
    nothing else; `-out`, `-shortlist_out` and `-fasta_out` are byte-identical.
  - the test fixtures: every table is byte-identical at the precision it prints; only full-precision values move,
    `delta_mass` in idXML, mzIdentML and mzTab (84 values, at most 4e-11 Da) and `delta_full` of `-delta_spectra_out`
    (10 significant digits; 4 rows, at most 1.5e-10 Da).

- **-out_spectra and a non-ASCII userParam name: a hint.** Since 1.22.0 (OpenMS/OpenMS#11046), a run with
  `-out_spectra` stops with exit code 3 on an mzML (or, read since 1.24.0, an `.mzML.gz`) in which a userParam name
  holds a non-ASCII character (`Column temperature (°C)`, say): it reads the input through OpenMS, which refuses such
  a file. OpenMS's message on the `Error: Unable to read file (...)` line is unchanged; a second line now says to run
  FASTag again without `-out_spectra` (FASTag's own mzML reader accepts such names) or, to write the spectra as well,
  to replace those characters first. The exit code (3) and the outputs (none) are as before. Unlike before, stdout
  now ends with TOPPBase's `FASTag took ...` timing line, as it does after FASTag's other handled read errors (a `.d`
  without analysis.tdf, say). Every other read error is reported exactly as before (stdout, stderr and exit code),
  and so is this one where the advice would not help (a file FASTag's own reader turns down, e.g. a truncated one).
  OpenMS keeps the rule (OpenMS/OpenMS#11073, closed 2026-12-09). Tested by `nonascii_userparam_cli_test` on a new
  6-spectrum fixture; `bruker_cli_test` now also checks that a stored `.d.zip` whose text names diaTracer is still
  called DDA (its bytes are not read as an mzML header, #322).

- **mzPeak input read by index: the reader is kept to the end of the process.** It is no longer destroyed when the
  run is done (its metadata map, the reader of every thread and the decoded row groups, freed block by block on one
  thread after every output was written); the process ends right after the run and the system takes its memory back.
  Streamed archives (up to 8 threads, `-subsample`, `FASTAG_MZPEAK_PATH=stream`) are unchanged. It changes no
  output; the `FASTAG_TIMING` teardown line no longer includes the reader.

- **Windows: the installer names OpenMS as publisher.** Settings > Apps showed "openms": with no publisher set, Tauri
  takes the second part of the identifier `de.openms.fastag`. `bundle.publisher` is now "OpenMS". The installer also
  keeps the install folder and the installer language under `Software\<publisher>\FASTag` (HKCU or HKLM); registry
  names ignore case, so an upgrade from 1.24.x or earlier reads the same key and keeps the install folder. The Apps
  entry (`...\Uninstall\FASTag`) and the app data folders do not depend on the publisher.

### Fixed

- **GUI on Linux: Undo and Redo in text fields.** Ctrl+Z and Ctrl+Shift+Z did nothing in the text fields of the
  Linux app, because WebKitGTK binds no key to undo and redo. They now undo and redo in a text field, and the Linux
  Edit menu has Undo and Redo, as on macOS; they run WebKitGTK's own undo and redo. The Edit items show their
  shortcuts but take no key from the window, so the Feedback mark-up editor keeps Ctrl+Z for its shapes and the
  Results table keeps Ctrl+C for the row. macOS and Windows are unchanged.

### Documentation

- **`-recon_out`: `protein` and `pep_start` described as written.** `protein` is the database entry's identifier,
  the first word of its FASTA header (the README said "accession line"). `pep_start` (with `-recon_loc_detail`)
  counts the protein's letters only, as `loc_site` does, so a `*` in a FASTA sequence is skipped; a peptide found in
  several proteins, or twice in one, gives one row per occurrence with that occurrence's `protein`, `peptide`
  spelling and `pep_start`. Pinned by a new test (`recon_pep_start_cli_test`); it changes no output.

- **Reference labels of PXD020401 and PXD003531.** PXD020401 was blocked with N-ethylmaleimide and then
  carbamidomethylated, so it is not a Carbamidomethyl case; PXD003531 is TiO2 phospho-enriched and C-poor, with
  mixed C forms. The README's held-out numbers on PXD020401 (terminal anchors, tag subsumption, glyco flags) came
  from a search with Carbamidomethyl fixed and now also give the numbers with the C forms variable; none changes a
  conclusion. `acceptance/alkylation-label-corrections.tsv`, which doc/ALKYLATION-REPORT.md has named since
  2026-12-02, is now in the repository, with a column that says what each correction rests on: evidence independent
  of FASTag (2 of the 7), partly FASTag's own readings (2) or FASTag's readings only (3); four relabels are marked
  disputed between FASTag's readings and the record, PXD000900 among them. That report gives its two development
  results (the 1.13 database-free tag call and the alias budget) rescored with the independent corrections only,
  with the partly-FASTag ones added, and with all, and the 1.13 item 23 results carry an erratum. No output changes.

## 1.24.1 (2026-12-17)

### Changed

- **gzip mzML input: tagging beside the index pass.** For a `.mzML.gz` whose spectrumList states its count (at most
  one spectrum per 8 compressed bytes, more than real files hold), the tagging threads do not wait for the one-thread
  pass that checks the stream and keeps its access points: the pass
  finds each spectrum's start as it decompresses and keeps its last 32 MiB of text, a thread tags a spectrum as soon
  as the pass is past it, and the pass waits while the slowest thread's next spectrum is about to leave those 32 MiB.
  When the pass ends, the spectra found are checked against the file's index (without a usable one, against the
  count); when they differ, the outputs begun are dropped and the file is read once more, the pass first, with a WARN.
  A truncated or damaged file still exits 3 with no output. MGF, `-out_spectra`, `-complement_window auto` (which
  `-fragment_tolerance_unit Da` implies), `-ion_series auto` and an output that is a device or pipe (`/dev/stdout`, a
  FIFO: written directly, it could not be dropped) read after the pass; `FASTAG_GZ_OVERLAP=0` in the
  environment does so for every file. For any gzip input the rows waiting to be written in input order are held to
  about 64 MiB. Every output stays byte-identical to the plain file's (`test/gz_identity_sweep.sh` at 1, 8 and 32
  threads; the tags of PXD047793 at 8, 64 and 384). On PXD047793 (kim, default options, `/usr/bin/time`) the plain
  file peaked at 599, 590 and 251 MiB at 8, 64 and 384 threads and took 121.4, 15.5 and 5.4 s; the `.mzML.gz` peaked
  at 743, 746 and 575 MiB and took 122.9, 54.9 and 55.3 s, from 64 threads on about the time of the pass itself.

## 1.24.0 (2026-12-17)

### Added

- **gzip-compressed mzML and MGF input** (`.mzML.gz`, `.mgf.gz`; D. Tabb's usability report, 2026-12-16). `-in`,
  `-probe_input` and `-dump_spectrum` read them directly, streamed through zlib: neither the decompressed text nor an
  uncompressed copy is ever made. One pass decompresses the file front to back in one thread, checks every member (CRC
  and length; several members, as `pigz` or `bgzip` write them, are one stream) and keeps an access point about every
  MiB of text (the compressed position and the 32 KiB window before it, as zlib's `examples/zran.c`; at most 2,048
  points, 64 MiB, the span doubling for files above 2 GiB). The readers then read the text at the offsets a plain file
  has, by the same code as for the plain file (the mzML reader with the file's own index, the MGF reader, and for
  `-out_spectra` an OnDiscMSExperiment equivalent over OpenMS's spectrum decoder), each read decompressing from the
  access point before it, so every output is byte-identical to the plain file's at any `-threads` (checked on the
  mzML and MGF fixtures, PXD000001_01 and a 132 MB MGF at 1, 8 and 32 threads for tags, digest, label, alkylation,
  glyco, species, census, mzQC, run QC, recon and delta with a FASTA, `-out_spectra`, `-check_header_out` and
  `-params_out`: `test/gz_identity_sweep.sh`), except where the file's own name or path is recorded. Memory: the plain
  file's, plus the windows (at most 64 MiB), plus per thread a reader copy of about 130 KiB (zlib's state, a 32 KiB
  buffer and a 64 KiB ring; the first copies take a 1 MiB ring, at most 32 MiB of them in all). On PXD047793 (a
  24.7 GB diaTracer mzML, 8.57 GB as gzip; kim) the plain file peaked at 567, 663 and 284-287 MiB at 64, 192 and 384
  threads and took 15.6, 6.8 and 5.4 s; the `.mzML.gz` peaked at 703, 745 and 909-974 MiB and took 66.8, 58.1 and
  55.2 s, most of it the one-thread pass; the tags were identical. At 384 threads the gap is mostly rows the tagging
  loop holds to write them in input order while the compressed reads, slower there, catch up: with `-max_tags 1` it
  was 287 against 347 MiB. On an Apple M4 Max, 8 threads, tags only, medians of 5 runs: PXD000001_01.mzML (118 MB;
  36 MB as gzip) took 0.23 s and peaked at 113 MiB plain, 0.52 s and 125 MiB as `.mzML.gz`; an MGF of 100 copies of
  the Ecoli_MS2_small fixture (132 MB; 53 MB as gzip) took 0.97 s and 124 MiB plain, 1.40 s and 137 MiB as
  `.mgf.gz`. An MGF (its block scan), an mzML with no index or a
  stale one (the offset scan) and the run metadata of `-out_spectra` (OpenMS parses the file once more, streaming it)
  read the text a second time, as for the plain file; an mzML neither FASTag's reader nor OpenMS's index can read is
  loaded whole by OpenMS, as such a plain file is. The log says once, on stderr, that the file was streamed, with its
  decompressed size and access points. Names drop `.gz` (the `-usi_collection` run, the mzQC label, the run metadata,
  the shortlist header); paths that must find the file keep it (the mzQC `inputFiles` entry, `-recon_id_out`'s
  spectra data, the recorded parameters, the source file `-out_spectra` records for MGF input). A truncated or
  damaged file exits 3 in the first pass, before any output is opened ("the gzip stream ends early: the file is
  truncated", "the gzip data are damaged"). Files above 4 GiB decompressed read as any other. `-probe_input`
  decompresses only as far as the spectra it reads (the acquisition probe's, and for mzML at least the first 5,000):
  when the file has more, `spectra` gives `ms1` and `ms2` as null with `"whole_file":false` and `"spectra_read"`, and
  `index` is `"not_checked"` (on the PXD047793 `.mzML.gz`: 0.84 s and 125 MiB; the plain probe, which counts all
  3.1 million spectra, 20.5 s and 259 MiB). A file that ends earlier is probed as the plain file, its spectrum heads
  read a second time in parallel through the access points (PXD000001, 450 MB of text: 1.7 s on an Apple M4 Max; the
  plain file 0.24 s). The probe record of a compressed file adds `"compression":"gzip"`.
- **Mass-shift survey: decoys and the derived floor are said.** With a `-recon_fasta` (or `-fasta`) that holds
  decoys (by `-shortlist_decoy_affix`) and no search hand-off, one warning gives their number, says they are placed
  like targets, and gives the shortest placed tag derived from the database size with and without them. A database
  large enough to derive a floor above 8 under `-recon_min_length 0` (9 above 54.5 M residues, 10 above 801 M) gets a
  warning too. Log text only: every output is unchanged. The FAQ has an entry on both warnings.
- **GUI: `.mzML.gz` and `.mgf.gz` inputs** (D. Tabb's notes on 1.23.2). The file dialog, drag and drop, Add folder
  and Add files take gzip-compressed mzML and MGF, which FASTag streams (see above; `run.mzML.gz` writes
  `run.tags.tsv`). Another compressed spectra file (`.bz2`, a zipped mzML, MGF or `.raw`, `.mzpeak.gz`) is named
  with its compression and "decompress it first" instead of "Not a file FASTag opens"; a batch pick names the files
  it does not add.
- **GUI: where DIAspeXtract comes from** (D. Tabb's notes on 1.23.2). The raw-DIA block, the exit-11 banner and the
  FAQ link its GitHub releases (command-line program, and desktop installers for Windows, macOS and Linux) with an
  **Open download page** button.
- **GUI: decoys and a large database before a Mass-shift survey** (D. Tabb's notes on 1.23.2). The checks before the
  run count the FASTA tags are placed on and warn when it holds decoys (placed like targets; the shortest placed tag
  with and without them) or more than 54.5 million residues (the derived floor rises from 8 to 9 residues, and to 10
  above about 801 million). The wording follows the command line's warnings (above). Warnings only; no setting
  changes.

### Changed

- **`-probe_input` on vendor input.** A Thermo `.raw` or Bruker `.d` / `.d.zip` that this build can read now exits 0
  with the probe record (`"status":"not_probed"`, a `reason`), the `fasta` record with `-fasta`, and `end`; its
  spectra are not read. What the name promises is checked by the layout alone: a `.raw` must start with the Thermo
  RAW header, a `.d` or `.d.zip` must hold an `analysis.tdf`; a Waters `.raw` folder, an Agilent `.d` or a file
  that is no Thermo RAW exits 3 with the reason, as the run does. A build that cannot read the format exits 6 with a
  message that starts "this build cannot read". Before, all of them exited 6.
- **A Thermo reader without its managed files or .NET runtime** (`openms_thermo_bridge/managed` not where OpenMS and
  the bridge look, or no .NET 8 or newer runtime where the bridge looks: hostfxr in `DOTNET_ROOT`, else where the .NET
  host looks, `DOTNET_ROOT_<ARCH>`, else `DOTNET_ROOT`, else the install locations; the runtime in `DOTNET_ROOT` when
  that is a folder, else beside hostfxr; so a stale `DOTNET_ROOT_<ARCH>` beside a good `DOTNET_ROOT` is no refusal)
  is found before the file is opened: `-probe_input` on a `.raw` and a run on one exit 6
  (ILLEGAL_PARAMETERS) with the same message, "this build cannot read Thermo .raw files: ..." saying what is missing
  and where it was looked for. Before, the run exited 3 when it tried to start the runtime.
- **A gzip file under a plain `.mzML` or `.mgf` name** is detected by its content and read as a `.mzML.gz` or
  `.mgf.gz` is, so its outputs are those of the decompressed file. Before, OpenMS loaded such an mzML whole, and some
  outputs differed from the plain file's (on the ddapasef_empty fixture: 55 MS2 spectra instead of 53, and the digest
  row `ms2_first_peak` `yes` instead of `no`; on census_edge, a `precursor_mz` of `nan` instead of `0` in `-census_out`); such an MGF
  exited 4 (no `BEGIN IONS`).
- **Compressed input refusals.** `.bz2` and `.zip` of mzML and MGF are still refused (exit 6), now with "FASTag reads
  compressed spectra only as gzip-compressed mzML or MGF (.mzML.gz, .mgf.gz). Decompress it first."; a `.mzpeak.gz`
  gets the same message instead of the mzPeak reader's "Not a zip archive", and a `.gz` name whose content is not
  gzip is refused as such. The message for an unsupported input keeps its wording and adds the gzip forms.
- **GUI: the mass-shift chart can be zoomed, and its marks and labels are easier to read** (D. Tabb's notes on the
  1.23.2 Windows app, items 7-11). Desktop app only: every FASTag output is unchanged.
  - Drag across the chart to zoom in on a gap range; double-click, Reset zoom or `0` resets it. The plot group keys
    `+` and `-` zoom about the selected row, Shift with the arrows pans, and a range bar under the axis (a slider:
    arrows, Page Up/Down, Home/End, or drag) moves the window and announces the range shown. A ±25 Da button zooms to
    small shifts. The zoom also applies on the Bins view, which then lists only the rows in the range; two fields
    there set the range by number, as typed. The range bar spans every gap, or the range chosen when that is wider.
  - Central 98 % now takes the 1-99 % quantiles of the shifted spectra (|gap| ≥ 0.5 Da) within ±650 Da, so far gaps
    no longer widen it past ±650 Da; only when no shift lies within ±650 Da does it take every shifted spectrum (its
    tooltip says so). The y axis scales to the shifted rows, so only an unshifted row (the zero bin above all) is cut.
  - The bronze marks are drawn over the gray sticks, and labels of cut sticks no longer print over each other.
  - The legend names what a line is: a known mass (bundled list) within ±W Da of a row with ≥ 2 spectra; a dotted
    line is an isotope error or missed-cleavage residue, not a modification; no line means the mass is not in the
    bundled list (see Best name in the Mass-shift table).
  - The window comes from the report; without a mass-gap report it comes from the fragment tolerance unit of the run
    shown (0.02 Da for ppm, 0.5 Da for Da), as FASTag sets it. Only a mass-shift table opened on its own, whose run
    the app does not know, still assumes 0.5 Da, and the caption says so.
  - Hover and the keyboard pick the tallest row within 3 px, a shift before the zero bin (at ±650 Da deamidation
    shares its pixels), and say how many rows and unshifted spectra share that spot. The tooltip shows the best name,
    Localized and the sites. Range buttons are announced to screen readers as the zoom is.
  - Labels use the report's best name, else a reading most spectra of the row share; a minority `sub:` reading never
    labels a stick. Exact isobars are named together (`Dehydrated (S, T) / Glu->pyro-Glu (N-term E)`) on the chart,
    on Bins and in the Mass-shift table.
  - Bins: every column header has a tooltip that ends with its source, as in the Mass-shift table; "Unimod delta
    within window" is now "Nearest known mass (usual site, not observed)", the Mass-shift table's name for the same
    column. Bins lists the rows of a zoom (a drag, the zoom buttons or keys, ±25 Da, its range fields), not of a range
    button (±650 Da, Central 98 %, All gaps).
  - Tests: `massGapZoom.test.tsx` (geometry, picking, labels, legend, zoom, the window) on a new fixture,
    `gui/src/fixtures/cli-1.23/pxd045734-s4_93-survey` (FASTag 1.23.2 survey outputs of a public PXD045734 run;
    development data, not for a preregistration), and the Playwright spec `mass-shift-zoom.spec.ts` (drag, keys,
    hover).
- **GUI: Overview › Suggested search settings** (GUI only, as the three entries after it: the CLI and every file it
  writes are unchanged). The variable-modification row reads "Variable modifications: Oxidation (M) only" with
  "default, not measured; FASTag does not suggest modifications from data", in the panel and in Copy as text.
  Without a mass-shift survey, the row offers the Mass shifts tab's own action (Choose a FASTA and run again, or
  Write these reports and run again).
- **GUI: Mass shifts › Mass-shift table.** Sites and Localized stand next to Best name; the bundled-list column is now
  "Nearest known mass (usual site, not observed)"; the table's "Export shown rows…" follows both (column order and header).
  Every header's tooltip names its source (the survey's localization, the survey on the localized sites, the
  placements' interpretations, the bundled list or the mass-gap report); Best name says that a name without sites comes
  from the mass alone, so a row without localized spectra can have one. In every sortable table of the app, a
  heading's tooltip is also the description of its sort button, for the keyboard and screen readers.
- **GUI: Mass shifts › By residue.** The summary gives the localized share of all shifted spectra (for example 419 of
  3,042, 14 %) and the localized spectra with a gap under 0.5 Da that the matrix leaves out. When the run's
  `-delta_counts_out` lies beside its `-delta_out` and agrees with it, a funnel shows the survey's count from placed
  spectra to localized, ambiguous and unlocalized ones, with its breakdowns in a line under it. "Pool rows by family"
  pools the rows of one `family`; pooled tables merge by mass first, so a table without the column (1.21.5 or older)
  joins the family at its mass. A table without a shift of 0.5 Da or more says so.
- **GUI Help and FAQ.** A section "Reading the mass-shift chart and tables" describes the chart as it now works
  (sticks and cut sticks, the lines and the legend, the matching window, labels, picking, the ranges, zoom, and which
  rows Bins lists), the four name sources and why the tables differ, and residues from localized spectra only;
  "Working with mass gaps and reconciliation" points to it. The Help said the Bins table lists the plotted bins; it
  lists every bin with a shift. FAQ entries on the chart's lines (a tall peak with no line, or a dotted one) and on
  dehydroalanine and dehydrobutyrine (beta-elimination) in the Mass-shift survey.
- **GUI: the overwrite question names the earlier run** that wrote each file (when, on which input, which workflow),
  says that its other files stay but no longer match, and offers **Run under a new name** (`<run>.<workflow>`, the
  first free name; D. Tabb's notes on 1.23.2).

### Fixed

- **GUI: the first window fits small screens.** The window opens at 1200x800 (a frame of 1202x832 on Windows at
  100 %), and Windows keeps a new window on the screen but not clear of the taskbar, so on small screens the Setup
  page's footer with "Continue with Generate tags" opened under the taskbar until the window was maximised. Where
  the screen is less than about 880 px high after scaling (1024x768, 1366x768, or 1920x1080 at 125 % or more), the
  frame is taller than the work area (the screen without the taskbar): at 1024x768 and 1366x768, 61 px of it lay
  under the taskbar. At 1440x900 and 1600x900 it fits, but Windows placed it 61 px down, and 41 px lay under the
  taskbar. A window larger than its monitor's work area is now shrunk to fit, but not below its minimum size of
  960x600, and moved inside it (to its left edge if it was too wide, to its top edge if it was too tall), on every
  platform. On Linux, where the window's position is not known yet when it opens, the content is fitted to the work
  area (a title bar the window manager draws comes on top), and the window usually opens at the work area's top-left
  corner, also on an axis where it fits, instead of where the window manager would place it. On Windows, a window
  that fits but sticks out of the work area is moved inside it too. A window inside the work area opens as before.
- **GUI: vendor input is "Not checked before the run", not a red flag** (D. Tabb's notes on 1.23.2). The input check
  (`-probe_input`) does not read the spectra of a Thermo `.raw` or a timsTOF `.d` / `.d.zip`. 1.23.2 showed "FASTag
  could not read this file" for them, with TOPP's timing line as the reason, although the run reads them. The app now
  says "Not checked before the run", holds nothing, and takes both 1.23's refusal (exit 6) and the
  `"status":"not_probed"` record of this version (see Changed). A FASTag that cannot read the file ("this build
  cannot read", exit 6: built without the vendor reader, or a Thermo reader without its managed files or .NET
  runtime) keeps a red flag with the command line's reason; a run stops with the same message. The reason of a failed
  check is never the timing line, and exit 5 no longer reads as "cannot read". Batch checks list the files not
  checked.
- **GUI: Run never ignores a click** (D. Tabb's notes on 1.23.2). Run no longer waits for the check of the files on
  disk that runs when the window gets the focus back (a run looks for its files as it starts). A held Run, and a
  batch's Run n files and Retry failed, take the click: the tooltip and a line in the bar say why, and focus moves
  there (to the red flag on Inputs). A held Overview action, or Re-run to add Residue conf., opens Setup at the
  reason. Every Run click, shortcut or Overview action that did nothing is logged with its reason for feedback
  reports.

### Documentation

- **Preregistration drafts for three survey changes** (`acceptance/1.24/`; not frozen, not reviewed, no data
  selected): a targets-only placement index for the Mass-shift survey (decoys by affix not placed, tag floor from
  target residues), −18.011 localized on Ser/Thr read as Dehydrated rather than a water loss, and variable
  modifications suggested from the survey's sited families. The third states that the similar `-search_shifts`
  failed two held-out tests, and it keeps the entrapment-FDP criterion that failed as its primary safety endpoint.
  Each pool is built only by its frozen selection script, under the owner's rule of 2026-12-16: the PRIDE fields a
  frozen rule reads keep a PXD eligible, while reading its result or search files, or browsing it by hand (an agent
  too), spends it. No output or default changes.
- **Pro+16 development note** (`acceptance/1.24/PRO16-DEV.md`, development data only). Why the survey localized
  none of a closed search's proline oxidations on the aged-lens run: most of those sites are not proline. A wider
  closed search with Tyr, Phe and His oxidation moves about half of them off proline, and the placed tags often
  contradict the proline site. For the rest, the fragments do not tell proline from its neighbours. No
  proline-specific change is proposed, and no preregistration.

## 1.23.2 (2026-12-15)

mzPeak input above 8 threads is read by index by default (not under `-subsample`), which needed less memory there in
nearly every case measured, on Linux (node kim): at 64 threads a 166,697-spectrum archive peaks 447 MiB lower, and an
archive of PXD047793 (about 3.1 million MS2 spectra) peaks 2,208 MiB lower but is tagged 0.399 s slower (point
archives). At 16 threads, the PXD047793 archives took 4.6-8.2 % longer by index (2.4-4.2 s) while peaking
1,579-1,716 MiB lower (see Changed, which also has the other cases where it is not better). macOS and
Windows were not measured. The tags and every other output are byte-identical to 1.23.1; where 1.23.1 itself could
order an exported spectrum's parameters differently from run to run (`-out_spectra .mzML` from an archive whose MS2
carry a parameter the MS1 lack), reading by index meets the names in the first 64 spectra in file order in every run,
as the stream meets them. stderr differs on a damaged archive and under `FASTAG_TIMING` (see Changed). Read by index,
an archive whose chromatograms cannot be read now exits 3, as streamed (see Fixed).

### Changed

- **mzPeak input: read by index above 8 threads.** With more than 8 tagging threads (`-threads`; `-threads 0`, which
  the desktop app passes, takes half the logical cores), FASTag now reads an mzPeak archive by index, as
  `FASTAG_MZPEAK_PATH=random` has done since 1.23.1, where its OpenMS has `OnDiscMzPeakExperiment` (the OpenMS FASTag
  builds against since 1.23.1 has it). At up to 8 threads, with `-subsample`, and in a build without it, the archive
  is streamed as before: streamed, every spectrum's peaks are decoded, by index only those of the spectra a run reads,
  so an archive whose peaks are damaged only in spectra outside a `-subsample` mask can exit 0 by index where 1.23.1
  exits 3. `FASTAG_MZPEAK_PATH=stream` keeps the stream at any thread count, and `random` reads by index at any thread
  count, `-subsample` included. Above 8 threads the stream reads ahead (1.23.1) and holds what it read until the
  tagging loop takes it (of the 166,697 spectra of the point archive below, 72,193-86,232 at 192 threads; of its
  chunked archive, at most 2,048 at 64-192 threads, which still peaked 166-241 MiB higher), and on Linux the padded
  glibc arenas of its decoding threads keep that memory after the spectra are tagged; by index nothing is read ahead.
  Measured on Linux, node kim (384 logical CPUs: `-threads 0` is 192), with the 1.23.1 release binary, whose reading
  by index lacks this release's reads at the open (the first 64 spectra's metadata, the chromatograms), FASTag
  defaults, each path set with `FASTAG_MZPEAK_PATH`, the two paths alternating, one run at a time; medians of 3 runs
  per path (PXD064064 `1st_DDA_phospho_0_4`, 166,697 spectra) or of 2 runs per path (the gate run, 32,513 spectra;
  PXD047793, about 3.1 million MS2 spectra); peak RSS sampled every 20 ms; stream / by index (by index minus stream,
  taken from the unrounded medians):

  | input | threads | peak RSS MiB | wall s |
  |---|---|---|---|
  | 166,697 spectra, point | 16 | 2376 / 2055 (-321) | 2.279 / 2.214 (-0.065) |
  | 166,697 spectra, point | 64 | 2740 / 2293 (-447) | 0.977 / 0.884 (-0.093) |
  | 166,697 spectra, point | 192 | 2902 / 2392 (-509) | 0.819 / 0.774 (-0.045) |
  | 166,697 spectra, chunked | 16 | 2528 / 2537 (+9) | 2.310 / 2.217 (-0.093) |
  | 166,697 spectra, chunked | 64 | 2753 / 2586 (-166) | 1.022 / 0.974 (-0.048) |
  | 166,697 spectra, chunked | 192 | 2891 / 2688 (-204) | 0.860 / 0.848 (-0.012) |
  | gate run, point | 16 | 780 / 763 (-17) | 0.887 / 0.901 (+0.014) |
  | gate run, point | 64 | 915 / 840 (-74) | 0.450 / 0.440 (-0.010) |
  | gate run, point | 192 | 1036 / 944 (-92) | 0.391 / 0.428 (+0.037) |
  | PXD047793, point | 16 | 7309 / 5593 (-1716) | 51.175 / 53.539 (+2.364) |
  | PXD047793, point | 64 | 8124 / 5916 (-2208) | 15.122 / 15.521 (+0.399) |
  | PXD047793, point | 192 | 8364 / 6968 (-1396) | 8.557 / 8.441 (-0.116) |
  | PXD047793, chunked | 16 | 9290 / 7710 (-1579) | 51.227 / 55.434 (+4.206) |
  | PXD047793, chunked | 64 | 10414 / 8666 (-1748) | 15.681 / 16.151 (+0.470) |
  | PXD047793, chunked | 192 | 10594 / 10460 (-134) | 10.596 / 8.823 (-1.773) |

  The tags were identical: each data set gave one md5 over all its runs, both paths and every thread count, its point
  and chunked archives and its mzML alike (the gate run: its point archive only). Reading by index is not better in
  every case: over every input and thread count above 8 measured (9-192), it changed the peak by -2,208 to +9 MiB (the
  chunked 166,697-spectrum archive at 16 threads: +9) and the wall time by -1.773 to +4.206 s; on the chunked
  PXD047793 archive at 16 threads the run took 4.206 s (8.2 %) longer, though its peak was 1,579 MiB lower. By index
  each tagging thread reads through a reader of its own, so the peak grows with the threads: on that archive the
  saving fell from 1,748 MiB at 64 threads to 134 MiB (1.3 %) at 192, the peak by index growing about 12.5 MiB per
  thread from 128 to 192 threads and the stream's about 0.6, a trend that reaches the stream's peak near 200 threads;
  more than 192 threads were not measured. `FASTAG_MZPEAK_PATH=stream` keeps the stream. At 8 threads and fewer,
  where the stream does not read ahead, reading by index changed the peak by -192 to +42 MiB and took up to 9.3 %
  longer (the chunked PXD047793 archive at 8 threads: 107.719 instead of 98.541 s), so the stream stays there.

  The tags and every other output are byte-identical, `-out_spectra .mzML` included: OpenMS writes a spectrum's
  parameters in the order in which the process first met their names (CHANGELOG 1.23.0), and by index the first reads
  were the acquisition probe's, MS2 only, so an archive whose MS2 carry a parameter the MS1 lack ahead of one they
  share (`mzpeak-convert`, Thermo trailer extras) wrote them in 1.22.0's order by index and in the stream's order
  streamed. The reader now first reads the metadata of the run's first 64 spectra in file order, on one thread, as the
  stream meets them. Checked on macOS (the laptop), with a build of this change, on a copy of the gate run with such
  parameters at 16 and 64 threads, defaults, `-acquisition_check off` and with `-uniform_tolerance` too: stream, by
  index and the default gave the same bytes in every run (3 each). On such an archive the stream itself can meet an
  MS2's names first (seen on a 139-spectrum archive at 4 and 16 threads, 1.23.1 as well); by index the names met in
  the first 64 spectra are met in file order in every run (a name first met after them, by whichever read meets it
  first).

  What now applies by default above 8 threads (CHANGELOG 1.23.1): a damaged peak array is reported on stderr as `error
  reading mzPeak spectrum:` instead of `error reading mzPeak spectra:` (exit 3 either way); warnings OpenMS prints on
  every read of an archive (CHANGELOG 1.23.0) come at most once, as the archive is opened once and its chromatograms
  are read once (from the code; no archive that prints them was run), so OpenMS's `<...> occurred N times` counts differ too;
  and under `FASTAG_TIMING` the run reports `FASTAG_MZPEAK opens=1 peak_passes=1` and `FASTAG_MZPEAK_PATH random`, no
  `FASTAG_MZPEAK_STREAM` line, and `FASTAG_THREADS read=` the time the tagging threads spent reading by index rather
  than waiting for the stream. The refusal of `-complement_window auto` on mzPeak input now gives as its
  reason that FASTag does not measure the window on mzPeak input (it said the archive is read in one pass, no longer
  so by index); the desktop app's preflight note says the same. Tests: `mzpeak_passes_test` checks that a run without
  `FASTAG_MZPEAK_PATH` reads by index at `-threads 9` and 16 and streams at 4 and 8 (the path expected from the
  threads the run counted) and with `-subsample` at 16, each with the stream's tags; that the stream at `-threads 16`
  (`FASTAG_MZPEAK_PATH=stream`, so with its read-ahead) gives the same tags; that an archive with damaged peaks exits
  3 under `-subsample` at `-threads 16`, streamed, also where by index it can exit 0 (the damage outside the mask; 0 on macOS, 3 on Linux); that a
  copy with a chromatogram member that cannot be read exits 3 on every path, the default at `-threads 16` included
  (`mzpeak_random_test`: the reader's constructor throws); and,
  with python3 and pyarrow, the parameter order of `-out_spectra .mzML` by index on a copy of its archive with such
  parameters (an error making that copy fails the test; only a missing python3 or pyarrow skips it). CI requires
  `mzpeak_random_test` to pass, so a build that cannot read by index fails there instead of quietly streaming. The
  release gate's two mzPeak cases (`mzpeak_point`, `mzpeak_chunked`, `-threads 32`) now read by index in such a build
  and compare their outputs with the 1.22.0 references; the memory and wall time the gate records for them move
  accordingly.

### Fixed

- **mzPeak input read by index: an archive whose chromatograms cannot be read exits 3.** Read by index
  (`FASTAG_MZPEAK_PATH=random` in 1.23.1), FASTag never read an archive's chromatograms, so a damaged chromatogram
  member went unnoticed (exit 0, with tags), where the stream, which reads the chromatograms before any spectrum,
  exits 3. Reading by index now reads them once at the open, before any output is opened: exit 3
  (`INPUT_FILE_CORRUPT`) with the stream's `error reading mzPeak chromatograms:`. Reproduced with OpenMS's
  `MzPeakFile_small.mzpeak`, 2,645 bytes in the middle of its `chromatograms_data.parquet` overwritten,
  `-acquisition_check off`: 1.23.1 exits 0 by index and 3 streamed; this build 3 on both paths. The chromatograms
  are held once, as streamed: the readers of the tagging threads share them. On the laptop, with that archive's
  chromatogram replaced by one of 4 million points, the peak by index was 308-317 MiB at 1-16 threads (91-93 MiB
  without reading it; the stream at 16 threads: 302-307 MiB); the intact archive gave the same tags as before.

## 1.23.1 (2026-12-15)

mzPeak input is faster, most of all at many threads: on node dax, a 166,697-spectrum archive is tagged in 1.05 s
instead of 5.43 s at 64 threads, and in 26.5 instead of 29.9 s at 1 thread (see Changed). FASTag now builds against OpenMS at the head of
OpenMS/OpenMS#11233 (`cabcbfec42`), whose mzPeak reading changes let FASTag's own mzPeak changes below work in the
release builds. The tags and every other output are byte-identical to 1.23.0, except the OpenMS version an
`-out_spectra` mzPeak archive records in `mzpeak_index.json` (as at every move of the OpenMS pin; its Parquet members
are identical).

### Changed

- **OpenMS pin: the head of OpenMS/OpenMS#11233 (`cabcbfec42`), not yet merged.** Develop `867bb4a556` (11 develop
  commits after the previous pin `efc0382897`) plus that pull request's mzPeak reading changes: the next batch is
  decoded while the consumer takes one; each decoding thread keeps its reader across batches; reads of one archive
  share its open index; the spectrum extras and the run settings are read beside the metadata map, which is built
  faster (its first pass in four row ranges); `MetaInfoRegistry` looks up registered names without a lock; the
  decode pool grows large blocks with `mremap`; spectra can be read by position (`MzPeakFile::setSpectrumIndices`,
  `OnDiscMzPeakExperiment`); and chosen MS levels can be read without peaks
  (`PeakFileOptions::setSkipPeaksMSLevels`, OpenMS/OpenMS#11084). With the FASTag changes below, measured on node dax
  (PXD064064 `1st_DDA_phospho_0_4`, 166,697 spectra; one warm-up, then 5 interleaved runs per arm, medians, 1 thread
  3 runs; 1.23.0 / 1.23.1):

  | input | threads | wall s | CPU-s | peak RSS GiB |
  |---|---|---|---|---|
  | mzPeak, point | 1 | 29.88 / 26.47 | 37.6 / 31.3 | 2.12 / 1.79 |
  | mzPeak, point | 8 | 7.13 / 4.16 | 49.8 / 40.2 | 2.43 / 1.87 |
  | mzPeak, point | 16 | 5.65 / 2.35 | 48.4 / 40.8 | 2.48 / 2.35 |
  | mzPeak, point | 64 | 5.43 / 1.05 | 69.0 / 52.5 | 2.59 / 2.39 |
  | mzPeak, point | 128 | 6.01 / 1.02 | 102.2 / 50.8 | 2.59 / 2.42 |
  | mzPeak, chunked | 1 | 30.28 / 26.48 | 40.9 / 31.7 | 2.17 / 2.05 |
  | mzPeak, chunked | 8 | 7.97 / 4.06 | 71.2 / 41.9 | 2.90 / 2.26 |
  | mzPeak, chunked | 16 | 8.24 / 2.32 | 75.7 / 43.3 | 2.91 / 2.52 |
  | mzPeak, chunked | 64 | 8.16 / 1.08 | 101.4 / 63.6 | 2.91 / 2.48 |
  | mzPeak, chunked | 128 | 8.81 / 1.09 | 135.3 / 61.7 | 3.35 / 2.43 |
  | mzML | 8 | 3.83 / 3.77 | 29.3 / 29.2 | 0.62 / 0.61 |
  | mzML | 64 | 0.90 / 0.73 | 30.5 / 30.1 | 0.62 / 0.62 |
  | mzPeak, point, 32,513 spectra | 64 | 0.90 / 0.47 | 15.6 / 16.1 | 0.78 / 0.67 |

  The mzML gain at 64 threads comes from the tag table's writer (below). Every `-out` was byte-identical (122 runs).
- **mzPeak input: MS1 spectra without peaks.** FASTag never reads MS1 peaks; the tagging stream and the spectrum
  reads now ask OpenMS for the MS1 spectra without peaks (CMake detects `PeakFileOptions::setSkipPeaksMSLevels`;
  without it, nothing changes). A corrupt MS1 peak array (e.g. m/z and intensity counts that differ) is no longer
  read, so an archive that is intact elsewhere no longer exits 3. Under `FASTAG_TIMING`, a pass that hands out only
  MS1 no longer counts in `FASTAG_MZPEAK peak_passes`, and a new line `FASTAG_MZPEAK_MS1 with_peaks=<n>` counts the
  MS1 spectra OpenMS handed out with peaks (0 with the option).
- **mzPeak input: the tagging stream reads ahead during the acquisition check.** It held at most threads x 256 +
  4,096 spectra, so it stopped after the first 20,000-40,000 and waited until the acquisition check's own pass was
  done. Above 8 threads it now reads on until tagging starts, with half the decoding threads, up to a memory budget:
  1/8 of the memory the process may use (the physical memory, or a lower cgroup or `SLURM_MEM_PER_NODE` limit), at
  most 2 GiB. A spectrum read wakes only the thread waiting for it. Under `FASTAG_TIMING`, a new line
  `FASTAG_MZPEAK_STREAM` says when the stream reached its budget, how far it had read when the tagging loop began, and
  when it ended.
- **mzPeak input: up to 64 decoding threads.** Every mzPeak pass of a tagging run (the stream, the metadata pass,
  the probe's peak pass, `-out_spectra`) decodes with `-threads` threads, at most 64 (`-probe_input` and
  `-dump_spectrum` keep 8). This needs an OpenMS whose `MzPeakFile` keeps each decoding thread's reader across
  batches; CMake checks for `MzPeakFile::setSpectrumIndices()`, which comes with it, sets
  `FASTAG_HAVE_MZPEAK_PERSISTENT_READERS` and prints the cap it chose; any other OpenMS keeps 8 (there more decoding
  threads read slower). Where the tagging threads fill the processors the process may use (its CPU affinity, e.g.
  `taskset` or a batch job's CPU set), the decoding threads get the processors left, but at least half of `-threads`
  and at least 8.
- **mzPeak input: the stream hands spectra over without a lock or an allocation per spectrum.** The reader moves
  each spectrum into a slot of a preallocated block of 256, a tagging thread claims its slot with one atomic
  exchange, and the lock is taken only to wait.
- **mzPeak input: reading by index, as an option (`FASTAG_MZPEAK_PATH=random`).** FASTag can read an mzPeak archive
  by index, as it reads an indexed mzML: each tagging thread reads the spectra it tags through a reader of its own
  (`OnDiscMzPeakExperiment`), and the reads before the loop (the acquisition check's probe, the ion-trap screen and
  its candidates' peaks, the tolerance probe's spectra) read only the spectra they need: a run opens its archive once
  and decodes its peaks once, `-out_spectra` included. The stream stays the default (`FASTAG_MZPEAK_PATH` unset or
  `stream`): by index the loop starts sooner and the run takes less CPU time, but the run as a whole is not faster.
  `FASTAG_MZPEAK_PATH=random` in a build without `OnDiscMzPeakExperiment` warns and streams; another value warns and
  is ignored. Under `FASTAG_TIMING`, a line `FASTAG_MZPEAK_PATH stream|random` names the path. stderr by index: a
  damaged peak array is reported as `error reading mzPeak spectrum:` where the stream says `error reading mzPeak
  spectra:` (exit 3 either way). By index a run decodes only the spectra it reads, so damage in the peaks of spectra
  outside a `-subsample` mask goes unnoticed, as with an indexed mzML. The tolerance probe reads nothing under
  `-tolerance_by_analyzer` (the default), whose per-analyser tolerance withholds its only outcome, a warning, for
  every input but MGF: the stream no longer keeps its 64 copies then.
- **Every input: the tag table is written while the run is tagged, not block by block.** The writing thread wrote a
  block of 65,536 spectra only once the last of them was tagged, so a run's last block was written after the
  tagging loop while every tagging thread waited. It now writes each spectrum's rows as soon as that spectrum and
  every one before it are tagged, and sleeps 1 ms when it has caught up. Under `FASTAG_TIMING`, `write=` (the
  loop's wait for the writing thread) drops accordingly.

### Fixed

- **stderr of an mzPeak run: numbers after the probe-pass line had 2 significant digits.** The line
  `Tolerance by analyzer: mzPeak probe pass <s> s` set `std::cerr` to 2 significant digits and did not set it back,
  so every number FASTag wrote to `std::cerr` directly after it had 2 too (OpenMS's log lines were not affected): the
  run's `Tolerance by analyzer: <n> ion-trap MS2 tagged at <x> Da, <m> other MS2 at <y> ppm` line
  (`-fragment_tolerance_itms 0.125` printed as `0.12`, `-fragment_tolerance 12.5` as `12`, 150 as `1.5e+02`) and
  every `FASTAG_TIMING` value. The precision is now restored after the line; `-out` and every output file are
  byte-identical. Test: `mzpeak_tolerance_by_analyzer` compares the summary line of an mzPeak run with 3-digit
  tolerances with the mzML run's.
- **mzPeak input: out of memory at the start of the stream.** If the stream's block table could not be allocated,
  FASTag crashed (SIGSEGV) instead of exiting 3; a failure to grow its list of retired blocks ended the process
  instead of failing the run.

## 1.23.0 (2026-12-14)

mzPeak input is faster, and tagging is faster on every input. Every output is byte-identical to 1.22.0 but one: in an `-out_spectra` `.mzML` written from
an mzPeak archive whose MS2 carry a parameter the MS1 lack ahead of one they share, the order of a spectrum's
parameters can differ (the content is the same; see Changed). A minor release, as output bytes change.

### Changed

- **mzPeak input: one metadata pass, no full decode for the ion-trap screen.** 1.22.0 opened an mzPeak archive
  three times before tagging (the tagging stream, the acquisition check, the per-analyser tolerance's ion-trap
  probe), and the probe's pass decoded the peaks of every spectrum, also on a run without ion-trap MS2. Now one
  metadata-only pass collects the acquisition check's MS2 and screens the probe's candidate draw by their metadata;
  the peak pass (which still decodes every spectrum, keeping the screened candidates) runs only when the screen keeps
  a candidate (an ion-trap MS2); and the tagging stream starts right after the open, while the check and the probe
  run. An Orbitrap run now opens its archive twice and decodes its
  peaks once, an ion-trap run three times and twice (`-out_spectra` adds its export pass, as before). Measured on node
  data against 1.22.0 (with the prototype of this change, PXD003531 point and chunked archives, 27,345 MS2, and
  PXD064064 `1st_DDA_phospho_0_4`, 166,697 spectra): wall time 7-12 % lower at 1 thread and 16-39 % lower at 16-128
  threads, peak memory 5-36 % lower, the tags byte-identical in all 312 runs. stderr: the
  `Tolerance by analyzer: mzPeak probe pass` seconds include the screen, also where it shares the acquisition
  check's pass; under `FASTAG_TIMING` a line `FASTAG_MZPEAK opens=<n> peak_passes=<m>` counts the passes. Warnings
  the readers print on every open of an archive (OpenMS's `MzPeakFile: the product of chromatogram ... could not be
  read` for an SRM/MRM chromatogram, the mzPeak library's notes on orphaned precursor, selected-ion or scan rows)
  now repeat as often as the archive is opened: twice instead of three times on an Orbitrap run, three times instead
  of twice on an ion-trap run under `-acquisition_check off`, once more when the metadata pass fails (so OpenMS's
  `<...> occurred N times` line counts differently).
- **`-out_spectra` `.mzML` from mzPeak: parameter order.** OpenMS writes a spectrum's parameters in the order in
  which the process first met their names. 1.22.0 met them first in the acquisition check's MS2-only probe, so an
  MS2's own parameters came first; now the tagging stream and the metadata pass read the run from its first
  spectrum, so a parameter the leading MS1 carry comes first. Example: a Thermo archive (converted with
  `mzpeak-convert`) whose MS2 carry `[Thermo Trailer Extra]Charge State:` and `Monoisotopic M/Z:` ahead of
  `Ion Injection Time (ms):`, which the MS1 carry too: 1.22.0 writes them in that order, 1.23.0 writes
  `Ion Injection Time (ms):` first. The values, the tags and every other output are unchanged; under
  `-acquisition_check off` (both releases met the names in the stream first) the bytes are equal. Not seen on the
  archives measured (PXD003531, PXD064064, the gate's mixed ThermoRawFileParser run), nor on archives OpenMS writes,
  which store no spectrum parameter but the filter string.
- **mzPeak errors.** When the screen keeps no candidate (a run without ion-trap MS2), no peak pass runs before
  tagging, as under `-uniform_tolerance` already: a damaged peak array is found by the tagging stream, after the
  outputs were staged. The run still exits 3 (INPUT_FILE_CORRUPT) and leaves no output, but a refusal checked in
  between can now be reported first: a `-census_ids` file refused on load or by `-census_ids_exact` (exit 11),
  clashing output paths or another argument refusal (exit 6), an output that cannot be written (exit 5), or, during
  tagging, the per-peak ion-mobility refusal of `-out_spectra` `.mzpeak` (exit 11). The metadata pass reads every
  spectrum, where the acquisition check stopped after its MS2; if it fails, the check reads the run on its own as
  before, so a raw-DIA run is still refused (exit 11, the same `Acquisition check:` line) and a read error is
  reported as before (exit 3), and the probe's peak pass then reads every candidate, as before. The mzPeak reader,
  now running from the open, stops within the decode batch it is in (at most 2,048 spectra) when the run is refused
  or fails, also among spectra outside the `-subsample` mask.
- **Faster tagging; on Linux, a heap pad for mzML and mzPeak input.** The tagger reuses its per-spectrum working
  memory per thread (about 69 fewer heap allocations per spectrum). On Linux, a run on mzML or mzPeak input with more than
  one thread sets glibc's top pad to 64 MiB and its mmap threshold to 32 MiB before its threads start, so each
  thread's heap is made writable in one step rather than page by page under the process's memory-map lock. Measured
  on node dax against the build without this change (PXD064064 `1st_DDA_phospho_0_4`, 155,126 MS2, 5 paired runs
  per cell; PXD028735 `Gamma_01` timsTOF and PXD046192 profile mzML, 3): wall time 6 % lower at 1 thread (mzML and
  mzPeak), 4-8 % at 8 threads, 5-9 % on mzPeak and 1-12 % on mzML at 64-128 threads (PXD064064 mzML at 128 threads:
  system time 10.1 → 2.1 s); chunked mzPeak unchanged within its run-to-run spread, no cell slower beyond it, peak
  memory not measurably higher, every output byte-identical (642 comparisons). The heap settings are skipped when any
  `MALLOC_*` variable or `glibc.malloc` tunable is set (the README's memory recipe works as before); with
  `FASTAG_TIMING=1` the line `FASTAG_ALLOC heap_pad=64MiB mmap_threshold=32MiB` says they are on. macOS and Windows
  get the tagger change only.

## 1.22.0 (2026-12-09)

Output changes only for `-qc_psm_calibration` tables that were refused before, for interval ends that read
`inf`, in the metadata of `-out_spectra` mzPeak archives, and for non-ASCII text in INI and mzML files (the OpenMS
pin, below); every other output is byte-identical to 1.21.6. The opt-in `-gap_groups` is removed (see Removed): a run
that gives it stops with exit code 6; an INI of 1.21 that holds it at its default loads with a warning.

### Changed

- **OpenMS pin: develop `efc0382897`** (2026-12-08, the merge of OpenMS/OpenMS#11069), was `685e029019`. An
  `-out_spectra` mzPeak archive's `mzpeak_index.json` now declares the data file content (MS:1000524: the
  spectrum types of the run, e.g. MSn spectrum) and OpenMS as the software (MS:1003430, a software term,
  MS:1000531), and names the new OpenMS version; mzPeakValidator's two warnings `filecontent_must` and
  `software_must` are gone. Peaks, spectrum metadata and every other output of ASCII text are unchanged (identity
  proof on node spock against this source on the old pin and the 1.21.3 and 1.21.6 releases). Non-ASCII text
  (OpenMS/OpenMS#11046): an INI that `-params_out` or `-write_ini` writes now holds a non-ASCII character as a
  numeric character reference (a path `dür/run.tsv` as `d&#252;r/run.tsv`), as the file's declared ISO-8859-1
  encoding requires, so `-ini` and the app read the path back as written; an INI of 1.21 with such a path was read
  back garbled (`dÃ¼r`) and still is. The same holds for non-ASCII native IDs and checksums in an `-out_spectra`
  mzML. An mzML whose userParam names hold non-ASCII characters now stops a run that loads the whole file through
  OpenMS (`-out_spectra`) with exit code 3 and OpenMS's message ("Meta value names must not contain non-ASCII
  characters"); 1.21 read such a name garbled. The same file without `-out_spectra` gives the same tags as
  before. OpenMS can now read SCIEX `.wiff` (TripleTOF); FASTag still refuses it as `-in`, as before. The macOS OpenMS build is relocatable (no absolute library paths of
  the build machine), so a test on the second Studio runner can no longer load the build runner's libraries
  (#340's cause). doc/CI.md "the OpenMS pin".
- `-qc_psm_calibration` accepts a table saved with a UTF-8 byte-order mark or with lines of only spaces or tabs:
  the mark and those lines are skipped, and the report is exactly the one of the same table without them. Before,
  such a table was refused (a warning, and the PSM estimate rows read n/a; 1.21.6 named the likely cause) (owner
  decision on #322, #332).
- `psm_estimate_high` (and `psm_estimate_low`) of the `-qc_out` TSV read `n/a` instead of `inf` when the value is
  not a finite number, which a class factor near the largest double gives; the description says why. The app shows
  the 90 % interval as n/a in that case (also for older reports that say `inf`) instead of leaving it out. An mzQC
  report, also inside an mzPeak archive, has no PSM estimate (owner decision on #322, #332).
- **CI: owner decisions of 2026-12-08 (#333).** On macOS, tests that were all killed by macOS for an invalid code
  signature (and nothing else failed) run once more in the same step, with a warning; any other failure stays one.
  The Windows backend tests are required through `merge gate (gui)`. The Studio runners' job-completed hook stops
  processes a job left running from its workspace before removing it. doc/CI.md.
- **CI: SignPath dropped (#336).** The dormant Windows signing path is removed; the Windows build is unsigned, as
  every release so far. Asset names and release-candidate fields are unchanged. doc/SIGNING-macos-gui.md.
- **App:** three changes from the owner's test of 1.21.6 on PXD000001 (owner feedback 2026-12-08, #343). The Spectrum tab's
  mass-error strip shows the step errors and summed line of every ladder line the plot draws (the b and the y line),
  each in its line's colour (the other line's dots hollow), also for a tag not on every peak, and its caption names
  each line as the plot does ("b", "as b?"); before, only the line of the tag drawn, and only when it lay on every
  peak. Mass shifts: the gap chart opens on **±650 Da** (−650 to +650 Da, replacing −150 to +400 Da, so 2 × TMTpro and
  2 × iTRAQ 8-plex at +608.4 Da are shown; Central 98 % when no gap lies there) whatever lies outside, and its caption
  counts the gap peaks and spectra outside the range shown and says to choose All gaps to see them; before, one gap
  beyond −150 to +400 Da opened it on every gap, and on PXD000001 a single placement at −4,778 Da squeezed the
  TMT6plex peak into a corner. Two peak labels too close for one row (TMT6plex and 2 × TMT6plex at ±650 Da) share the
  chart in two rows instead of one being dropped. Inputs (beside Protein database) and Help say why a mass shift needs
  a protein database: it is the precursor mass minus the mass of the database peptide the tags are placed on; Help
  adds that a tag spells only a few residues, so the database supplies the rest of the peptide and its mass, and that
  a shipped proteome works too. The command line and its outputs are unchanged.
- **Docs: DirecTag comparison on 12 public runs (#345).** README (Performance), doc/BENCHMARK-DirecTag.md and the
  project page now lead with the preregistered benchmark directag-bench-2 (amendment 1): on 12 selected public runs
  from five instrument classes, tagged from identical MGF files written before timing (conversion not timed), with
  DirecTag's settings and both tools on the same 128 cores of one node, the DirecTag 1.4.21142/FASTag 1.21.6
  wall-time ratio was 2.3× to 59× (median 27×) and the peak-memory ratio 0.84× to 14× (median 12×). On one core the
  wall-time ratio was 2.8× to 9.5× (median 4.7×). FASTag used more peak memory than DirecTag on two small runs, one
  at 128 threads and one at 32 and 128 threads. The former headline, that DirecTag took 92× the wall time and 146×
  the peak memory of FASTag on one run (PXD047793), stays only as an example for that run. The preregistration, its
  amendment, both sessions' records and summaries, and the staging logs are in bench/results/directag-bench-2.

### Removed

**Breaking on the command line:** this option there stops the run with exit code 6 and says why.

- `-gap_groups` (opt-in since 1.18.0, a flag since 1.21): never validated by a held-out test, and with the default
  chemistry it changes nothing at the default settings. It let a gap's spelling budget (8 spellings) grow to keep
  both pairs of an equal-mass group (AD and GE); at the default 20 ppm the budget splits such a group only from m/z
  x fragment charge of about 23,700, and at a Da tolerance there are no gapped tags. No replacement: every run is
  the run without the flag, so no output changes for a run that did not give it. A run that gave the flag at a wide
  ppm window (600 ppm, say) may now keep one pair of such a group where it kept both. **INI files of 1.21 keep
  working:** an INI or CTD written by FASTag 1.21 (`-write_ini`, `-params_out`) holds `gap_groups` at its default
  `false`; that item is ignored with one warning line, `Warning: -gap_groups is removed in 1.22.0: never validated,
  and no effect at the default settings; no replacement (ignored in <file>, which holds its old default false)`, and
  the run goes on (the file is not changed). `true` in an INI, the item in a JSON `-ini`, the `on`/`off` of an INI
  of 1.18 to 1.20 (as in 1.21) and the option on the command line stop with exit code 6. The app drops a saved value
  (one that was on is named in its one-line summary) and no longer shows "Keep equal-mass gap spellings together"
  under Tagging, advanced. The two rows of `data/cli/removed-options.tsv` for `-gap_groups on` and `off` (removed
  values of 1.21) are replaced by the option's own row.

## 1.21.6 (2026-12-08)

1.21.5 was tagged but not published (candidate lookup bug, fixed by #327); its changes are part of 1.21.6.

The opt-in `-delta_out` and `-delta_counts_out` reports gain columns and keys; existing columns, rows and keys are
unchanged, the tag output and every other report are byte-identical to 1.21.4, and no option or default changes.

### Added

- Mass-shift survey: `-delta_out` names combined shifts the way `-massgap_out` does (TMT6plex + Phospho at
  +309.129) and credits each modification of them (#314); groups 13C isotope peaks (parent + 1 or 2 x 1.00336 Da,
  all gaps on the precursor-derived flank, kept apart from deamidation's +0.984, the parent minimum set by each
  run's own chance control) with their parent as isotope variants (#315); and sums n x one modification, with the run's label, into one family (#316). Five columns are
  appended to `-delta_out` (`composition`, `composition_error`, `family`, `isotope_of`, `isotope_spectra`) and keys
  to `-delta_counts_out` (shifted samples, the run's label, composition and isotope-variant counts, per family and
  modification the spectra with that shift and the sited ones, five new `check_*` rows); existing columns, rows and
  keys are unchanged. The counts are spectra with a shift, not a share of the sample. The app's mass-shift table,
  By residue view and Overview name rows by their composition when no common Unimod name fits, and isotope
  variants after their parent (#324).

### Fixed

- `-qc_psm_calibration`: when the table cannot be read because it starts with a UTF-8 byte-order mark or holds a
  line of only spaces or tabs, the warning on stderr now says so. The table is refused as before and the report is
  unchanged (#322).
- A `-qc_out` TSV report no longer collects what only the mzQC document reads (native ids, selected-ion m/z, MS2
  TIC and signal-to-noise). The report does not change (#322).
- The acquisition check no longer reads a Bruker `.d` or `.d.zip` path as if it were an mzML header (#322).
- `buildtaxdb <proteomes> <out.taxdb>` writes the index beside the output and renames it into place, as `--pack` and
  `--unpack` do: a FASTag run that has the old index open no longer sees it truncated (Linux, macOS) or makes the
  build fail at the very end (Windows), and a full disk no longer leaves a half-written index. As for FASTag's own
  outputs, an output that is a symlink now replaces the file it points to (also for `--pack` and `--unpack`, which
  replaced the link), and a replaced file keeps its permissions (#320).
- Windows: when an output cannot replace the earlier file because another program keeps that file open, the error
  now says so and what to do, after the operating system's reason (#320).

### Documentation

- CI and release checks: the tag run's macOS install check runs on the project's own Mac in a clean room (#319);
  the release scripts treat a GitHub API error as unknown and retry instead of failing (#323); two flaky app tests
  are fixed (#321); Windows tests cover the output replacement (#320); doc/CI.md describes the Homebrew tap update
  (#318); the release lookup no longer refuses a candidate because of a skipped job (#327).

## 1.21.4 (2026-12-07)

Maintenance release. **Output is byte-identical to 1.21.3**; defaults and options are unchanged.

### Fixed

- Faster runs. The complement-window probe and the ion-trap tolerance probe now share one parallel pass over their
  candidate spectra instead of two serial ones (raw diaPASEF, PXD028735, 128 threads: 10.7 s to 4.7 s). On Linux a
  large tag table is written back to disk while the run writes it, so closing it no longer stalls (PXD047793, 4.1 GB
  of tags: 6.9 s to 5.7 s). The probes make the same decisions and the output does not change (#307).
- App: the Tags table's column headings wrap onto two lines, so Tag, E-value and the full Database hit fit a
  1200 px window; the Overview's Species card reads "q < 10⁻³⁰⁰" (was "q = < 10⁻³⁰⁰"); protease names such as
  Lys-C no longer break across lines; the labels in Settings › Extra columns no longer break inside a word on
  Linux (#306).
- App and docs: texts that still described Tolerance by analyser as a setting now name the 1.21 control, One
  tolerance for every analyser (off by default) (#305).

### Documentation

- The manual's screenshots are retaken from the current app (#308, #309); the project page's DirecTag comparison is
  re-measured with 1.21.3 (#303); docs and data-file comments are tidied (#299).
- CI and release checks: the release preflight warns when a patch release would change defaults, options or output
  (#300); the identity baselines are 1.21.3 (#301); macOS tests run on their own runner (#302); the release finish
  is more robust (#295, #298).

## 1.21.3 (2026-12-07)

One change of output: the `-alkylation_out` report calls Carbamidomethyl and Propionamide from the tags by default
(the alias budget, below; off with `-alkylation_alias_needs_database`). **Every other output is byte-identical to
1.21.2.** `-alkylation_alias_budget` is removed; old INI files that hold it at its default keep working.

### Changed default

- **The alkylation alias budget is the default.** The database-free call of
  `-alkylation_out` now names Carbamidomethyl and Propionamide from the tags when their readings exceed what the
  run's unmodified cysteines can give as exact aliases (C + G, A + C), at kappa 0.5. Until 1.21 such a form was
  only a candidate (`no_call` `alias_needs_database`) unless a database confirmed it. It passed a preregistered
  held-out test (2026-12-05, 104 runs of fresh public projects: right CAM + Propionamide
  calls 0 -> 30, 47 of 49 calls right, Wilson lower bound 0.863; doc/ALKYLATION-REPORT.md). **Only the
  `-alkylation_out` report changes**: its budget rows (`alkt_form alias_budget`, `budget.*`, `counted.*`,
  `abstained.*`, `immonium.*`), the count rows after the budget and, where the budget allows, the call (and the
  run log's `Alkylation:` line, which states the call). Every other output (tags, every other report, the
  `-out_spectra` export) is byte-identical to 1.21.2; the app's Characterize workflow writes that report and
  changes the same way. The option lists (`--help`, `-write_ini`, `-write_ctd`, and the `-params_out` INI, which
  records every option) name the new flag in place of the removed option.
- **Off-switch: `-alkylation_alias_needs_database`** (a flag, advanced) restores the 1.21 call; with it every
  output is that of 1.21.2, except that an `-out_spectra` mzML lists the flag among its parameters (as any option
  not at its default) and the `-params_out` INI records it. Without `-alkylation_out` the flag is ignored with a warning.

### Removed

**Breaking on the command line:** this option there, with any value, stops the run with exit code 6 and says what
to use instead.

- `-alkylation_alias_budget` (`<kappa>`, opt-in since 1.18.0): the budget is the default and kappa is fixed at 0.5.
  Use `-alkylation_alias_needs_database` for `-alkylation_alias_budget 0`. **Old INI files keep working:** an INI or
  CTD written by FASTag 1.18 to 1.21 (`-write_ini`, `-params_out`) holds the item at its default `0.0`; such an item
  is ignored with one warning line, `Warning: -alkylation_alias_budget is removed in 1.21.3: the alias budget is now
  the default; use -alkylation_alias_needs_database to turn it off (ignored in <file>, which holds its old default
  0.0)`, and the run goes on with the new default (the file is not changed). Any other
  value in an INI, the item in a JSON `-ini` (or in a UTF-16 INI, or as an ITEM with an end tag: forms `-write_ini`
  never writes) still stop with exit code 6. The list of removed options (`data/cli/removed-options.tsv`) marks
  such a row with its new column `ini_at_default` (`ignore`). The app drops the saved value from settings, presets,
  imported INIs and History re-runs and names it in its one summary line, also at `0.0`.

### Fixed

- Windows: replacing a file that another process is reading no longer fails at once. Every rename that publishes
  a finished file (the run's outputs and their rollback, the taxonomy index cache, `buildtaxdb --pack/--unpack`)
  goes through one helper that renames with POSIX semantics (the target is replaced while readers that allow it
  keep reading the old file), falls back to `MoveFileExW`, and retries about 1.5 s while the target is held open;
  the files FASTag reads for hashing and mapping now allow such a replace. Two `buildtaxdb --pack` runs onto one
  output failed intermittently ("cannot rename ... to two.ftz"); the message now says why. No output changes (#290).
- CI and release process: a release is tagged and published by CI once every release candidate has passed; the
  Homebrew tap and the website citation follow automatically, and a Software Heritage save request at most weekly
  (#281). Release waits fail fast, and the tag fails closed instead of rebuilding untested bytes;
  `codesign --timestamp` retries (#280). A release starts only from a green main (#283). macOS: one conda solve per
  run, shared by build and test (#288); notarization with an App Store Connect API key, the Apple ID as fallback
  (#289). The removed-option row, messages and docs of the alias budget name 1.21.3 (#285, #287).

## 1.21.2 (2026-12-06)

Maintenance release. **Output is byte-identical to 1.21.1** (every output file and stdout, CLI defaults and the
app's workflows), apart from the one warning text below.

### Changed

- The warning for c/z-dot tag rows the species report leaves out now names `-species_out` (it said `-species`, an
  option removed in 1.21): `... were left out of -species_out, which counts b/y tags only.` (#275).
- Code that the 1.21 option removals had made unreachable is gone: SILAC formats 2-4, the TMT filters, the digest
  v2 experiments, and the complement, mid-p, diversity, delta, `-unknown_charge infer`, species-evidence and
  alkylation-alias alternatives (#272, #275). The CLI binary is about 3 % smaller.

### Fixed

- Windows: a stop request no longer ends the CLI inside an option read, which could leave OpenMS's `.omswt`
  write probe behind in the output folder (#271).
- Documentation and benchmark scripts use the option names of 1.21 (TUTORIAL, BUILDING, TEST-DATA, README and the
  design notes); a test now fails when a removed name reappears in them (#269). The tutorial's numbers are those of
  FASTag 1.21.1 (#277).
- CI: the GUI release gate waits a bounded time for its candidate build and names the run when it gives up; the
  macOS signing runner checks that Apple's servers are reachable before signing (#270). Windows ctest and the
  real-output replay run on pull requests (#273). The Windows stop-request test no longer reports an empty exit
  code (#271, #276).

## 1.21.1 (2026-12-06)

**v1.21.0 was tagged but never published**, because of a defect in the release workflow: the re-run of its tag
build created a second draft release, which the Windows build's gate receipt did not name, so the release stayed a
draft. 1.21.1 contains everything listed under 1.21.0 below (the CLI simplification; default output unchanged
against 1.20.1 except the sanctioned removal of the implicit shortlist recipe; removed and renamed options stop with
exit code 6 and name the replacement) plus these fixes of the release and CI workflows. Program and app are as in
v1.21.0 apart from the version.

### Fixed

- Release workflow: the draft release of a tag is found by its tag or, as a draft, by its name, and never created
  twice (`.github/scripts/release-draft.sh`; #264): a re-run of the tag build reuses its draft, and the Windows
  build's receipt names that same draft. GitHub's API can list a draft's tag as `untagged-<hash>`.
- Release workflow: the lookup of a release candidate retries GitHub API calls and prints the API's error (#263).
- CI: steps of reused tests are skipped by condition, not ended with `exit 0`, which a login shell's `~/.bash_logout`
  turned into exit code 1 on the runner image (#263).
- CI: notarytool's credential check prints notarytool's own error and each try's exit code (#261).

## 1.21.0 (2026-12-05)

The CLI simplification (owner decisions of 2026-12-05, output/cli-review DECISIONS.md). **Default output is
unchanged against 1.20.1**, in the CLI and in every app workflow (the app also writes the run's parameters INI
beside the tags table, Q28), with one documented exception the owner sanctioned
(Q20): the implicit shortlist recipe is removed, so a tryptic shortlist run without `-preset db_reduction` now uses
each option's own default (see Changed). Options were **removed or renamed with no alias**: a removed or renamed
name or value on the command line or in an `-ini` file, old INIs included, stops the run with exit code 6 and an
error that names the replacement (README, "Removed options"). The names are declared once, in
`data/cli/removed-options.tsv`, which the CLI compiles in, the app maps saved settings, presets and History by, and
this section lists; the `-out_spectra` mzML keeps writing every parameter under its 1.20 name and value, so a run's
export equals that of its 1.20 spelling. The version is 1.21.0 by the owner's choice (the review proposed 2.0.0 for
the removals).

### Removed

**Breaking:** a command line or INI file with any of these stops with exit code 6 and says what to use instead.

- The options removed in 1.14 that were still accepted without effect: `-label_discovery_out`,
  `-label_discovery_max_flank`, `-label_discovery_depth`, `-label_discovery_min_spectra`,
  `-label_discovery_min_share`, `-label_discovery_window_n`, `-label_discovery_window_c`,
  `-label_discovery_unimod_top`, `-label_call_min_tags`, `-ion_series_photo`, `-species_reagents`,
  `-pick_unknown_type`, `-search_shifts`, `-search_shifts_out`, `-shift_max_variable`, `-shift_max_offsets`,
  `-shift_expand_sites`, `-shift_site_min_share`, `-shift_site_min_count`, `-shift_site_min_ions`,
  `-shortlist_exact_only`. Every `-write_ini` of 1.14 to 1.20 lists them: such an INI now stops with one message per
  name; delete those lines.
- `-mzpeak_read_memory` (no effect: mzPeak is read in file order without a decode cache). The `-out_spectra` mzML
  still lists it (value 0) in its frozen 1.11 parameter list, so the exported bytes do not change.
- The values removed in 1.14 that were read as the default: `-ion_series ax` (use `-ion_series by`),
  `-species_call explain` (use `none` or `decoy`), `-pick_profile auto` (use `legacy`).
- Failed or never validated experiments (owner decisions Q5-Q11), each opt-in and off by default, so no default run
  changes: `-label_format` (SILAC formats 2, 3 and 4 failed their held-out tests; the 1.16 report is the only
  format), `-qc_psm_estimate` and `-qc_psm_estimate_v2` (the shipped development calibration does not carry over
  between labs: give `-qc_psm_calibration <your lab's table>`), the digest experiments `-digest_models_version`,
  `-digest_detection`, `-digest_flank2`, `-digest_min_confidence` and `-digest_calibration` (`-digest_quality`
  stays), `-alkylation_resolved_alias`, `-tmt_pseudo_filter` and `-tmt_reporter_filter`, the scoring alternatives
  `-complement_rule`, `-complement_midp`, `-diversity` and `-delta_select` (today's defaults are fixed), the value
  `-unknown_charge infer` (failed its held-out test; the call stays inside `-check_header_charge`), and the "as
  before" switches `-gaps_da` (1.16.5 tagging), `-species_evidence` (the rule up to 1.9.0), `-delta_isotope_flank`
  and the value `-delta_loc_model count` (1.16a). The development override `FASTAG_SILAC3_SET` is gone with
  `-label_format`.
- `-alkylation_tags_out`: `-alkylation_out` writes the same `alkt_*` and `alkylation_tags_call` rows, with or without
  a database. The app maps a saved path to `-alkylation_out`.
- 30 internal thresholds are constants at their defaults (owner decision Q4): `-massgap_window`,
  `-massgap_window_da`, `-massgap_min_spectra`, `-massgap_min_share`, `-massgap_min_bin`, `-massgap_max_mods`,
  `-massgap_top`, `-massgap_silac_share`, `-massgap_silac_min`, `-digest_tag_min`, `-digest_window`,
  `-digest_background_share`, `-digest_silac_min`, `-alkylation_min_spectra`, `-alkylation_min_share`,
  `-alkylation_window`, `-charge_infer_margin`, `-check_header_margin`, `-complement_probe`,
  `-species_max_kmer_share`, `-species_min_margin`, `-species_call_min_units`, `-species_call_decoys`, `-species_pi0`,
  `-delta_name_tolerance`, `-delta_name_tolerance_unit`, `-delta_isobar_tolerance`, `-delta_group`,
  `-recon_sub_tolerance`, `-recon_sub_tolerance_unit`. `-delta_loc_null` stays an option. The `-out_spectra` mzML
  still lists the frozen ones (`-massgap_*`, `-digest_*`, `-species_max_kmer_share`, `-species_min_margin`,
  `-species_evidence`, `-diversity`) with their values, so its bytes do not change.

- Merged into one option each (owner decisions Q14-Q18; the CLI names the new spelling): `-tag_lengths` (use
  `-tag_length`, which takes one or more lengths; an INI's single-int `-tag_length` item stops with the pointing
  error too: write it as an ITEMLIST), `-subsample_spectra` and `-subsample_fraction` (use `-subsample <n>` or
  `-subsample <N>%`), `-complement_tolerance`, `-complement_tol_factor` and `-complement_tolerance_unit` (use
  `-complement_window`), the flags `-terminus`, `-proforma` and `-res_conf` (use `-columns terminus proforma
  res_conf`), `-recon_proteome` (use `-recon_fasta human|mouse|yeast|ecoli`). The `-out_spectra` mzML still lists the
  frozen `tag_length`, `tag_lengths`, `subsample_spectra`, `subsample_fraction`, `proforma` and `res_conf` with the
  values the 1.20 spelling of the same run wrote, and a merged option outside that list is listed under its 1.20 names
  and values, in 1.20's order (`-complement_window 2fragment` as `complement_tolerance_unit` `fragment` and
  `complement_tol_factor` `2`, `-columns terminus` as `terminus` `true`, `-recon_fasta human` as `recon_proteome`
  `human`): the mzML of a run equals that of its 1.20 spelling byte for byte. A share given as `-subsample
  N%` is read by moving the decimal point (`12.5%` reads as `0.125`), so it selects exactly the spectra
  `-subsample_fraction 0.125` selected.

- The report switches `-glyco`, `-species` and `-census` (owner decision Q13): an output path switches its report on,
  `auto` being the path derived from `-out` (`-glyco_out auto` was `-glyco`). A 1.20 path given without its flag was
  ignored; it now writes the report. The app maps a saved flag to `auto`, or clears a path 1.20 ignored; a 1.20
  report file literally named `auto` becomes `./auto`. The `-out_spectra` mzML lists the census as 1.20's `census`
  `true` (`auto` unlisted, a path given listed).
- `-shortlist_defaults` (Q12, Q20): the implicit shortlist recipe is gone; `-preset db_reduction` sets it. The flag
  `-shortlist_gapped` is now a choice, `recipe` (the default), `on` or `off`: an INI's `true`/`false` and a bare
  `-shortlist_gapped` stop with the pointing error (`-shortlist_gapped on`).

- Renamed (owner decision Q22; the old name stops with the pointing error, the app maps saved settings):
  `-progress` (use `-progress_events`), `-isotope_error` (use `-precursor_isotope_errors`), `-min_filter_length` (use
  `-fasta_min_length`), `-species_min_len` (use `-species_min_length`), `-orientation` (use `-db_orientation`).
- On/off strings made flags (Q21): `-tolerance_by_analyzer` (use `-uniform_tolerance` for `off`), `-subsume_tags` (use
  `-keep_subsumed_tags` for `off`), and the values `on`/`off` of `-extension_da_stop` and `-gap_groups` (now flags:
  give the flag for `on`, nothing for `off`).

### Changed

- **Breaking:** `-tag_length` is a list of one or more seed lengths (`-tag_length 3 4` was `-tag_lengths 3 4`).
- `-subsample <n|N%>`: a count of spectra or a share; empty or 0 = all (as both old options at 0). `-subsample_seed`
  stays.
- `-complement_window <w>`: `<x>Da`, `<k>fragment` or `auto[:<x>Da]` (measured; `<x>`, default 0.02 Da, the fallback
  and floor); empty, the default, keeps the context default: 0.02 Da, auto at a Da fragment tolerance, the ion-trap
  window measured on the ion-trap probe under `-tolerance_by_analyzer`. `-complement_window auto` given explicitly is
  that same auto (1.20.1, G4).
- `-columns <names>`: the extra tag TSV columns `terminus`, `proforma` and `res_conf`, written in that order
  whatever the order given.
- `-recon_fasta` also takes the name of a shipped proteome, `human`, `mouse`, `yeast` or `ecoli` (a file of that
  name in the working directory is refused as ambiguous, exit 6: `./human` names the file); the shortlist hand-off
  outputs still need a FASTA file.
  **Breaking:** a 1.20 `-recon_fasta human` that read a file named `human` in the working directory now stops with
  exit 6; give `-recon_fasta ./human`.

- **Breaking (output):** a tryptic shortlist run (`-shortlist_out`, `-fasta_out` or `-search_config_out`) without
  `-preset db_reduction` now uses each option's own default; until 1.20 the shortlist recipe (`-tag_length 4
  -extension 6 -shortlist_min_spectra 1 -shortlist_gapped -recon_min_length 6 -recon_missed_cleavages 2
  -shortlist_max_evalue 10`) applied to every option not given. The owner sanctioned this change (decision Q20); it
  is the one default-output change of 1.21. The app's Database reduction workflow sends its values explicitly, so its
  output is unchanged. `-preset db_reduction` sets `-shortlist_max_evalue 100` (the app's value, the one that passed
  its held-out test with Sage), not the old implicit 10. The app gives a record of an older app (History, presets,
  last-used settings, a 1.20 INI) of a tryptic shortlist run the recipe values that run used, so Re-run runs the old
  run. The `-out_spectra` mzML lists a preset's values as if given and never `preset`, `-shortlist_gapped on` as
  1.20's `shortlist_gapped` `true`, and a shortlist run as 1.20's `-shortlist_defaults plain`: a run's mzML equals
  that of its 1.20 spelling.
- An option given as `--name` counts as given (as `-name`) for `-preset`.
- `-glyco_out`, `-species_out`, `-census_out` and `-census_summary_out` switch their report on; `auto` derives the
  path from `-out` (either census path turns the census on, and the other one is derived).
- `-shortlist_gapped recipe|on|off`: recipe (the default) is on under `-preset db_reduction`, off otherwise.

- About 30 options stay in `--help` and a wrapper's main form (inputs, outputs, `-preset`, `-tag_length`,
  `-extension`, `-max_tags`, `-max_evalue`, `-fragment_tolerance`, `-fragment_tolerance_unit`,
  `-fixed_modifications`, `-variable_modifications`, `-ion_series`, `-subsample`, `-columns`, `-species_rank`,
  `-search_engine`); the others are advanced (`--helphelp`): `-gaps`, `-no_deisotope`, `-uniform_tolerance`,
  `-max_peaks`, `-peaks_per_window`, `-subsample_seed`, `-stream`, `-keep_subsumed_tags`, `-usi_collection`,
  `-entrapment_fasta`, `-fasta_proteins`, `-recon_missed_cleavages`, `-recon_min_length`, `-recon_localize`,
  `-recon_id_out`, `-glyco_min_fraction`, `-massgap_out`, `-digest_models`, `-taxdb`, `-taxonomy_nodes`,
  `-taxonomy_names`, `-species_min_length`, `-species_use_gapped`, `-species_deconvolve`, `-gap_penalty`,
  `-isobaric_tolerance`, `-fasta_min_length`, `-db_orientation`, `-acquisition_check`, `-pick_profile`,
  `-unknown_charge`, `-charge_min`, `-charge_max`, `-shortlist_background`, `-shortlist_gapped`,
  `-shortlist_parsimony`, `-search_config_template`, `-search_precursor_tolerance`, `-search_precursor_unit`,
  `-search_isotope_errors`, `-search_missed_cleavages`, `-search_nterm_acetyl`, `-search_decoy_prefix`,
  `-census_summary_out`, `-census_ids`, `-qc_merge`, `-qc_merge_out`, `-qc_merge_tsv`, `-census_score`,
  `-census_sorted_out`. Nothing else about them changes.
- File formats for wrappers on `-taxdb` (taxdb, ftz), `-taxonomy_nodes` and `-taxonomy_names` (dmp),
  `-search_config_out` (json, params) and `-search_config_template` (params); `-species_rank` takes a list of NCBI
  ranks (a free string until 1.20, checked against the taxonomy at run time, as it still is).

### Added

- CI gates for the simplification: each app workflow's argument set (the `gui_ref` cases of test/spec/matrix.yaml)
  is an identity case against the pinned release in `score_identity_test`, beside the defaults; `ctd_diff_test`
  fails on a CTD difference against that release that neither `data/cli/removed-options.tsv` nor this CHANGELOG
  declares; `golden_ini_cli_test` loads the `-write_ini` of every minor release from 1.11 to 1.20 and the 1.20.0 CTD
  (each loads or stops with the pointing errors only, and loads once mapped by the table) and round-trips this
  build's own INI and CTD as `-ini`; `removed_options_cli_test` checks every row on the command line, in an INI, a
  CTD and a JSON file.
- `-preset export_tags|species|mass_shift|db_reduction|characterize` (owner decision Q20): the settings of the app's
  workflows (data/cli/presets.tsv, which the app reads too), for each option the run does not give. A preset sets only
  numeric and enumerated options, never a flag or an output path. `-params_out` writes the values the preset set and
  no preset, so that `-ini` repeats the run (an option given at its default value then survives too, the G13 caveat of
  1.20.1).
- `-params_out` also names the shipped data files the run read for an option left empty (the taxonomy index and
  dumps, the species-call parameters), so the INI says which files those were and `-ini` reads the same ones. The app
  sets `-params_out` on every run (owner decision Q28): `<tags table>.params.ini` beside the tags table (with its
  extension replaced), removed with the other outputs of a run that fails. `-params_out` is not listed in the
  `-out_spectra` provenance (a side file, not a setting of the run).
- The app shows the CLI's "is only read for ...; it is ignored here" warnings as a check after the run, not only in
  the log. A test holds the app's help to the CLI's defaults (a switch said to be on or off by default).

### Fixed

- `-test` with `-out_spectra` (mzML) stopped with exit code 12 ("Request for unregistered parameter 'mode'"): the
  frozen parameter list looked up TOPPBase's test-mode entry as an option. Without `-test` nothing changes.

## 1.20.1 (2026-12-05)

Bug fixes from the CLI review (output/cli-review PROPOSAL.md, section G; no option renamed or removed). Default output
is the same as 1.20.0's, in the CLI and in every app workflow; the one changed line at defaults is the shortlist
recipe's log line (G13). Some inputs that ran with exit 0 before are now refused with exit 6 (ILLEGAL_PARAMETERS):
NaN or inf in any floating-point option (G2), `-qc_out` naming the `-qc_psm_calibration` table (G1),
`-isotope_error` other than 0 on ion-trap MS2 tagged at `-fragment_tolerance_itms` 0.5 Da (G3), `-stream` with
`-subsample_spectra` or `-subsample_fraction` (G7) and `-probe_input` with `-data_paths` (G8). One option is added,
`-params_out` (G14).

- **Output guard: `-qc_psm_calibration` (G1).** `-qc_out` naming the calibration table overwrote it with the QC
  report (exit 0). It is now refused, like every other output naming an input; a ctest checks that every input-file
  option is in the output guard.
- **NaN and inf in every floating-point option (G2).** The check covered a hand-kept list: `-fragment_tolerance_itms
  nan` tagged nothing, `-max_evalue nan` switched the cutoff off, and `-gap_penalty`, `-isobaric_tolerance`,
  `-glyco_min_fraction` and `-species_max_kmer_share` took NaN, all with exit 0. Every registered double is now
  checked (exit 6, the option named).
- **`-isotope_error` on ion-trap MS2 (G3).** Its high-resolution check read `-fragment_tolerance` only, so
  `-isotope_error 0 1` ran on ion-trap MS2 tagged at `-fragment_tolerance_itms` 0.5 Da. When the analyser probe finds
  ion-trap MS2 the run is refused; give `-fragment_tolerance_itms` below 0.05 Da or `-tolerance_by_analyzer off`. (The
  probe draws up to 4 x `-complement_probe` spectra over the run; a run whose few ion-trap MS2 it misses is not
  refused.)
- **An explicit `-complement_tolerance_unit auto` is the default's auto (G4).** It took the window measured at
  `-fragment_tolerance` for the ion-trap MS2 too (0.02 Da "given" instead of the measured 0.179 Da on the example file,
  6290 tags instead of 6028). The ion-trap window is now measured on the ion-trap probe, as at the defaults.
- **Shortlist recipe in the app (G5).** The app applied the recipe only with MSFragger and the search configuration;
  the CLI applies it to every tryptic shortlist run (shortlist, reduced FASTA or configuration) with any engine.
  Settings now shows the values FASTag uses there (E-value 10, 1 spectrum per protein, shortest tag 6, 2 missed
  cleavages, gapped placements on), and the gapped-placements note no longer says to choose another engine. Every
  workflow sends the same options as 1.20.0 at its defaults (engine Sage), and saving and loading a preset does not
  change what a run sends. Database reduction with MSFragger now also sends its
  recipe values (`-recon_min_length 6 -recon_missed_cleavages 2 -shortlist_gapped`), as it does with Sage and Comet:
  the results are the same, and the shortlist header's "shortlist recipe defaults" line lists only
  `-shortlist_max_evalue 10`.
- **Ignored options say so (G6, G9, G10).** `-qc_psm_estimate`, `-qc_psm_estimate_v2` and `-qc_psm_calibration`
  with an `.mzQC` `-qc_out` (the estimate is a row of the TSV report only); `-fragment_tolerance_itms` with
  `-tolerance_by_analyzer off`; the `-massgap_*` options without `-massgap_out`; and `-tag_length` beside
  `-tag_lengths` when given at its default value. Each now warns; the run is unchanged.
- **Refused mode combinations (G7, G8).** `-stream` ignored `-subsample_spectra` and `-subsample_fraction`, and
  `-probe_input` ignored `-data_paths`, both with exit 0; both are refused.
- **Help and README (G11, G12).** `-label_format`: the README row lists format 4 and says that formats 2, 3 and 4 each
  failed their held-out test (the help said "not validated"). `-delta_out` and `-massgap_out` need placements from
  `-recon_out` or a shortlist output, not `-recon_out` only (help, README and the refusal); `-recon_loc_detail`'s
  help names its `pep_start` column; `-complement_probe` also sizes the ion-trap probe of `-tolerance_by_analyzer`.
- **The shortlist recipe and INI files (G13).** An INI value equal to the option's default counts as not given, so
  the same `tag_length` 3 tags at 3 from the command line and at the recipe's 4 from an INI (every `-write_ini` file
  holds it). The log line said "an option given on the command line or in an INI wins"; it now says what an INI
  default does, and doc/SHORTLIST.md gives the example. The mechanism changes in 1.21 (`-preset`).
- **`-params_out <file>` (new, opt-in; G14).** Writes the parameters a run used as an INI (TOPP ParamXML, with the
  FASTag version): every option's value, with the shortlist recipe's values filled in and `-shortlist_defaults
  plain`, so that `-ini <file>` repeats the run's results (the shortlist header then lists the recipe's values as
  given). Where FASTag decides by whether an option equal to its default was given (the automatic complement window,
  `-shortlist_specificity` under `-shortlist_protease auto`), give that option on the command line again. The tag
  table records no parameters and keeps its 1.20.0 bytes. Refused with `-stream` and with the modes that tag
  nothing. The app does not set it yet (it keeps its own History record).

## 1.20.0 (2026-12-05)

Default output is the same as 1.19.0's, in the CLI and in every app workflow. The new options are opt-in, and no
held-out test changed a default: `-label_format 4` (SILAC) failed its test; the alkylation alias budget passed its
test but stays opt-in until the owner decides on a default; `-extension_da_stop on` (ion-trap extension) awaits a
preregistered held-out test. CI now compares the build's outputs with the 1.19.0 CLI (`score_identity_test`, below),
and a release is published only after the GUI matrix passed on its tree.

- **`-label_format 4` (experimental, opt-in; #218).** The format-3 SILAC report with three changes: a precursor
  without a stated charge is looked up at charges 2-5 and its MS1 envelope picks the charge; Arg6-window pairs that
  look like heavy proline made from Arg10 are counted apart (`Arg6.pro6`); and a heavy-only call by tag ends is made
  only with MS1 support (`<L>.ms1_check`: light partners, or an enrichment peak one isotope spacing below the heavy
  precursor, each against decoys). Formats 1-3 and every default output are unchanged. **Held-out result
  (PREREG-silac-v5, 195 runs of 34 fresh PXDs): Orbitrap recall 35/44 = 0.795 (passes the class threshold 0.70,
  misses the pooled 0.80), false labels 10/527 = 0.019 (pass), labelled runs correct 0.89 vs 0.16 for the 1.16 call,
  but false SILAC calls on light-only runs 5/124 vs 0/124 (+0.040, limit +0.02): fail; timsTOF inconclusive.** No
  call in the test went through the tag-end path. Format 4 stays opt-in; no default changes
  (`acceptance/1.19/silac-v5/RESULT-silac-v5.md`; the earlier v4 test also failed this criterion).

- **`-extension_da_stop on`: careful extension on ion-trap MS2 (opt-in, #151).** At a Da fragment tolerance
  (ion-trap MS2 tagged at 0.5 Da by `-tolerance_by_analyzer`, or `-fragment_tolerance_unit Da`) extension appends
  the closest-fitting peak at every step, and at 0.5 Da nearly every peak has a neighbour one residue away. With
  `-extension_da_stop on` extension there stops at a step that more than one residue mass fits within the
  tolerance, or whose peak has no complementary ion. Opt-in; improves best extended tag agreement on ion-trap MS2
  from 5 % to 53 % (CPTAC) and 4 % to 47 % (Kuster); a default change awaits a preregistered held-out test. The
  default (`off`) is the extension of 1.19.0, so every output is unchanged. The 1.20.0 GUI release gate showed why:
  with the stop on by default, the app's Species workflow (`-extension 2`) wrote no species on ion-trap data.
  Development numbers, best extended tag (`-extension 6`) in the PSM peptide,
  identified spectra (D. Tabb's MSFragger PSMs, 1 % FDR): CPTAC PXD001945, 143 ion-trap runs, 5.2 % -> 52.8 %
  (any of the best 5: 9.6 % -> 80.9 %); Kuster PXD000865 ion-trap runs, 25, not used to set the rule (not preregistered): 3.8 % -> 46.5 %; Pandey
  PXD000561, 221 Orbitrap runs: 63.1 %, output byte-identical. In the app under Tagging, advanced.
- **GUI: the Spectrum tab says which tag line is b and which is y (#127).** When a tag's b and y ladders both lie on
  the peaks, each gets its own line, as before, with a dashed drop line down to every peak and a residue step that
  picks out its two peaks. Each line's label now names the series it draws, in the line's colour: b or y when the
  series is sure, b? or y? when it is likely, and "as b?" or "as y?" when it cannot be told apart. Before, both lines
  read "b or y?" in that last case. The ladder caption and the Ladder column still say "b or y?" for the call.
- **GUI: values of Ion series in quotes (#175, C-m1).** The checks before and after a run, the Overview notes, the
  Species tab and the Hybrid ion series hint now quote the value they name (Ion series “auto”, “cz”, “by”; Hybrid
  ion series “both”), as the ion-trap check already did.

- **Alkylation without a database: two more rules (experimental, opt-in) and the held-out result of the alias
  budget.** `-alkylation_resolved_alias on` lets a Nethylmaleimide vote count when the spectrum holds the NEM
  immonium ion and not the internal a-ion of the N + N / M + P pair that could read the same edge (format 4 needed
  the N and P immonium ions to be visible, which a scan from 100 m/z cannot show). `-alkylation_immonium_gate
  <rho>` vetoes a reagent call whose readings rarely carry the reagent's C immonium ion (`no_call
  immonium_absent`); it judges only runs whose spectra show the F / Y immonium ions (not timsTOF). Both off by
  default; hidden in the GUI. **Held-out result** (preregistered, 104 runs of public projects not seen before,
  2026-12-05): `-alkylation_alias_budget 0.5` (1.18.0, experimental, opt-in) passed: right Carbamidomethyl /
  Propionamide calls 0 -> 30, 47 of 49 calls right (Wilson lower end 0.863); the resolved alias was
  inconclusive (only 5 public NEM runs; 3 called right, no false NEM call); the gate 0.15 lost no right call and
  removed one wrong one. No default changes: all three stay experimental and opt-in. With
  `-alkylation_alias_budget` alone, the diagnostic `immonium.<form>` rows can count fewer readings than in 1.19.0
  (a spectrum now needs a peak below the ion to count as able to show it). doc/ALKYLATION-REPORT.md.

- **CI: score baseline (#241, #244).** ctest's `score_identity_test` now runs in every linux-x64 test job against the
  pinned 1.19.0 CLI and compares every output at full precision, at 1 and 8 threads; a skip fails the job. Changed
  option texts (`--help`, CTD, INI) are reported, not failed on. doc/CI.md "Score baseline".
- **CI: GUI release gate (#242).** A tag is published only after a gui-matrix run passed on the release
  candidate's tree (macOS, Linux and Windows, against the candidate's own CLI and installer). doc/CI.md.
- **CI: hardening (#232, #234, #236).** Strict OpenMS release pins, a check of every Mach-O's deployment floor,
  verified test CLIs and OpenMS cache saves, pinned .NET bytes, no signing passwords on command lines, and the
  Studio runner's hook stops a refused job.
- **CI: Studio preflight and release preflight (#238, #239).** `tools/studio-preflight.sh` replays ci.yml's macOS
  jobs on the Studio over ssh; `tools/release-preflight.sh` checks versions, CHANGELOG, citation, OpenMS pins and
  the GUI oracle before the candidates are dispatched. The Studio runner now runs at the standard process type.

## 1.19.0 (2026-12-04)

- **Phosphorylation neutral loss in the site score (`-recon_loc_neutral_loss`, opt-in).** With `-recon_localize`, a
  +79.966 Da gap also counts, for a site on S or T, each b/y ion the gap shifts at that ion's mass less H3PO4
  (97.977 Da). Only the `loc_*` columns of phosphorylation gaps change, and `loc_score` / `loc_evidence` then count
  the loss ions too; the default output and `-delta_out` are unchanged. In the app under Placement, advanced.
  Development data (PXD003531, 3 phospho-enriched runs, Phospho not searched; not held out): unique calls rose from
  1269 to 1657 of 1771 spectra against Sage's site, site accuracy 0.916 to 0.932; against the spectra where Sage
  and OpenMS AScore (AScore >= 20) agree, 0.968 (962 calls) to 0.990 (1251 calls). In regions with two or more
  S/T/Y the accuracy stayed level (0.974 to 0.972) on 20 % more calls.

- **`pep_start` in `-recon_out` (with `-recon_loc_detail`).** A third detail column after `loc_sites`: the
  peptide's first residue, 1-based in its protein, on every row. `loc_site` less `pep_start` is the site's 0-based
  index in `peptide` (the scale of `pos` and `region`), so a site maps onto the peptide without the FASTA.
  Without `-recon_loc_detail` `-recon_out` is unchanged; a reader that reads 1.18's detail columns by name is
  unaffected.

- **Bruker `.d` with `-digest_out` (fix).** On Linux such a run ended with exit 8 ("basic_filebuf::underflow error
  reading the file: Is a directory"); on macOS the report stated no instrument. A `.d` / `.d.zip` now takes the
  report's instrument and native-ID rows from the Bruker reader (instrument model from analysis.tdf, native-ID
  format MS:1002818, Bruker TDF); its call is unchanged (`timstof`). Only `-digest_out` of Bruker input changes;
  other inputs write the same bytes.

- **OpenMS on develop.** The mzQC reader (OpenMS/OpenMS#11039) is merged upstream; FASTag now builds against its
  merge commit on develop, `685e029019` (2026-12-03), instead of the pull request's head `8024a93964`. Default
  outputs are unchanged.

## 1.18.1 (2026-12-03)

1.18.0 was tagged but not published (the Windows build could not be verified against the tested OpenMS); 1.18.1
contains all of 1.18.0.

- **PSM estimate on Bruker timsTOF `.d` (fix).** `-qc_psm_estimate`, `-qc_psm_estimate_v2` and
  `-qc_psm_calibration` gave no estimate for a Bruker `.d` (`psm_estimate_class` n/a, "the MS2 analyser class is not
  known"): the Bruker reader states no analyser for its MS2, and the class check stopped there before it looked at
  the input. A `.d`, or a run whose instrument model names timsTOF, now takes the timsTOF calibration whatever
  analyser its MS2 state (Astral excepted). Only the opt-in estimate rows change; the rest of the report is the
  same.

## 1.18.0 (2026-12-03)

- **macOS command-line tool: Thermo `.raw` from a Homebrew install (fix).** The `fastag-cli` cask (1.15.2 to
  1.17.0) could not read `.raw` on recent macOS: Homebrew quarantines every installed file, and Gatekeeper took the
  bundled .NET runtime's folder `dotnet/shared/Microsoft.NETCore.App` for an unsigned application bundle because
  of its `.App` ending. It refused to load the notarized `libhostpolicy.dylib` in it ("library load disallowed by
  system policy") and offered to move the folder to the Trash, after which every `.raw` read failed with "No
  frameworks were found". The CLI bundle now keeps the framework in `dotnet/netcore-app` behind a symlink of the
  old name, so Gatekeeper still checks every dylib's notarization but sees no bundle. The desktop app was not
  affected and is unchanged. Release CI now installs the notarized CLI image quarantined, as the cask does, and
  reads a `.raw` with it (`tools/macos_gatekeeper_check.sh`). For an older version: `brew reinstall --cask
  fastag-cli`, then, before the first `.raw`, `xattr -dr com.apple.quarantine
  "$(brew --prefix)/Caskroom/fastag-cli/<version>/FASTag"`.

- **Reading mzQC: `-qc_merge` and `-qc_read`** (OpenMS's `MzQCFile::load`). `-qc_merge a.mzQC b.mzQC ...
  -qc_merge_out set.mzQC -qc_merge_tsv set.tsv` combines the run QC of several runs: one mzQC file with every
  runQuality as read and a setQuality with the five-number summary (min, Q1, median, Q3, max) across the runs of
  each single-number PSI-MS metric, and a comparison table (one row per metric, one column per run). Files that
  are not valid mzQC, hold no run, or name the same run twice are refused with the file and the reason; clashing
  run labels and file names are made unique by their folders (a warning per run). `-qc_read file.mzQC` prints the
  `-qc_out` TSV rows the file's metrics give back (for a FASTag run, the TSV report's values byte for byte).
  Runs without these options are unchanged.

- **The desktop app shows Run QC reports saved as `.mzQC`.** The Overview tiles, the QC page and the batch
  summary read such a report through the CLI (`-qc_read`); what mzQC cannot hold (tag yield, redundancy, kit call,
  resolution) says so on its tile.

- **Built against OpenMS develop with the mzQC reader.** OpenMS moves from develop `70cebcd144` (2026-11-02) to
  develop `db4a504491` (2026-12-02) plus `MzQCFile::load` (OpenMS/OpenMS#11039, commit `8024a93964`). Tags, reports
  and every other output on mzML, MGF, Thermo `.raw` and Bruker `.d` input are byte-identical to a build of the same
  sources against `70cebcd144`, except for two OpenMS fixes: an mzPeak archive written with `-out_spectra` now keeps
  each spectrum's filter string (OpenMS/OpenMS#10955), so FASTag reads it like the mzML it came from (an ion-trap
  run is tagged at `-fragment_tolerance_itms`, as `-tolerance_by_analyzer` intends; archives written by 1.17 and
  earlier are read as before); and the mzIdentML of `-recon_id_out` spells a userParam's XML type in `type` instead
  of `unitName` and no longer repeats the spectrum identification item's rank as a 0-based `rank` userParam
  (OpenMS/OpenMS#10984, #10969). **For downstream parsers:** read a userParam's type from `type` (not `unitName`)
  and the rank from the SpectrumIdentificationItem's `rank` attribute; FASTag's own values are unchanged. **For
  mzPeak readers:** archives from `-out_spectra` carry the column `filter_string` in
  `spectra_metadata_scans.parquet`; every other member and column is as before.

- **Run QC tiles on the Overview tab** (GUI): a row of tiles from the run's QC report (share tagged, charge mix,
  instrument, spectrum type, ion current, kit, redundancy, PSM estimate).

- **Run QC qc_version 5: run-level rows in the TSV.** After the ion-current rows: `run_duration`, `ms2_rate`,
  `empty_ms2`, `peak_density_median_ms2`, `injection_time_median_ms1`/`_ms2` and `cycle_time_median_ms1`, the
  values the mzQC file holds (MS:4000067, 4000107, 4000100, 4000192; medians of 4000062, 4000131, 4000136). A TSV
  `-qc_out` now reads the injection times and MS2 peak counts as an `.mzQC` run does (about +1 % run time on
  PXD003531). The earlier rows are unchanged.

- **Run QC: faster MS1 reading.** With `-qc_out`, the MS1 spectra of an mzML, which the tagging pass does not read,
  are decoded for their intensities only; the m/z array is skipped, so a damaged m/z stream in such a spectrum no
  longer fails the run. Values and tags are identical to 1.17.0. PXD000001 mzML with profile MS1: 4.25 -> 3.24 s at
  1 thread, 1.00 -> 0.83 s at 6 threads (dax). Centroided mzML (PXD003531) and Thermo `.raw` take the same time as
  in 1.17.0; runs without `-qc_out` are unchanged.

- **mzQC inside the mzPeak archive.** A run with `-out_spectra <name>.mzpeak` and `-qc_out <name>.mzQC` adds the
  mzQC document to the archive as the member `run.mzQC` (root, stored, byte for byte the `-qc_out` file), listed in
  `mzpeak_index.json` with `entity_type`/`data_kind` "other", its SHA-512 checksum and [MS:1003160 mzQC format];
  the index stays the last member. Readers that ignore "other" members read the spectra as before (FASTag tags the
  archive as one without it; mzPeakValidator reports nothing new). A TSV `-qc_out` embeds nothing; inputs are never
  changed.

- **PSM estimate v2 (opt-in, `-qc_psm_estimate_v2`; development calibration, not validated) and your own
  calibration (`-qc_psm_calibration`, `tools/psm_anchor.py`).** The v1 estimate ranks runs of one analyser class
  well on new projects but its level can be 40-160 % off, so v2 does not promise counts across labs. It (a) gives
  near-empty MS2 (fewer than 15 peaks of positive intensity) the identification rate 0; (b) withholds the number
  (`qc_failure`) for a run whose tag yield lies far below its class's development range (an acquisition without
  fragment signal); and (c) can be anchored on a few searched runs of your own lab: `tools/psm_anchor.py` writes
  the table, `-qc_psm_calibration` reads it (development check: median error 18 % instead of 82 %). Shipped
  table `share/FASTag/digest/psm_calibration_v2.tsv` (`psmv2-dev-20261202-r3`). Rows: v1's seven, then
  `psm_estimate_model`, `_sparse_ms2`, `_qc`, `_qc_reasons`, `_unflagged`. In the GUI a withheld number reads n/a,
  with where the run lies (no verdict).

- **PSM estimate v1 (opt-in, `-qc_psm_estimate`, not validated).** With `-qc_out`, seven rows at the end of the qc
  section (`psm_estimate_class`, `psm_estimate`, `_low`, `_high`, `_fraction`, `_calibration`, `_validated`)
  estimate how many MS2 a database search would identify, from the tag yield: tagged x P(id | tagged) + untagged x
  P(id | untagged), with a 90 % interval, per analyser class from the shipped development calibration
  `share/FASTag/digest/psm_calibration.tsv` (FTMS, ITMS, timsTOF; Astral and others `n/a`). Every class is marked
  not validated (its held-out test failed on level). TSV only, never in the mzQC file. Without the flag the report
  is unchanged (`qc_version` does not count these rows). In the GUI under Run QC, marked experimental.

- **Mass-shift localization detail (`-recon_loc_detail`, opt-in).** With `-recon_localize`, `-recon_out` gains two
  columns after `loc_ties`: `loc_evidence`, the best site's lead over the best other site of the gap's region in
  matched b/y ions and charges (0 on a tie or when the region is one residue), and `loc_sites`, every site sharing
  `loc_score` (residue + 1-based protein position, `;`-separated, `loc_site` first), so a tie names its
  candidates. Same counting as `loc_score`. Without the option `-recon_out` is unchanged; with it the other columns
  are the same. In the app under Placement, advanced. Development data (PXD045734, PXD003531, not held out), against
  Sage's best isoform: unique calls put +15.995 on Sage's M in 0.945, +57.021 on its C in 0.971 and +79.966 on its
  S/T/Y in 0.916 of spectra; calls with `loc_evidence` 2 or more were right in 0.98-1.00.

- **Experimental `-label_format 3`: SILAC from MS1 precursor pairs** (opt-in; failed its preregistered held-out
  recall test, so it stays opt-in). Appends to `-label_out`, after the format-2 rows, sections `ms1pair` and
  `silac3`: per SILAC label (Lys4, Arg6, Lys8, Arg10) the pairs of co-eluting MS1 isotope envelopes one label mass
  apart at the MS2 precursors, decoys one isotope spacing away, the excess rate, heavy intensity fraction, measured
  mass difference, tag-end and y1 checks, and a call; Arg6 next to Arg10 is `not_assessable pro_conversion`. MS1 is
  read after the tagging loop (mzML, Thermo `.raw`, Bruker `.d`). `-label_format 2` (failed its held-out test) is
  available too. Formats 1 and 2 and every other output are unchanged. doc/DESIGN-digest.md, "Label report format
  3".

- **Alkylation without a database: alias budget (`-alkylation_alias_budget <kappa>`, opt-in, experimental,
  development result).** Carbamidomethyl (C + G) and Propionamide (A + C) have exact aliases, so the tags alone
  never called them (1.17.0 calls none of 74 CAM-annotated development runs CAM). With the option, readings above
  kappa times the unmodified-C votes (over the background of the other forms) count. kappa 0.5 on development data:
  40 of 74 CAM runs and 5 of 16 acrylamide runs called right, no CAM/Propionamide confusion. Off by default: every
  output is unchanged; on, the alkylation report gains budget rows and a per-form immonium-ion rate, and an
  `-out_spectra` mzML records the option. Hidden in the GUI. doc/ALKYLATION-REPORT.md, last section.

- **Census: `-census_mirror_check` (opt-in, experimental).** With `-fasta`, two tags of one spectrum can read the
  same residues as mirror images, one as a y and one as a b series (PXD000001 scan 5647, AALESTLAAITESLK:
  `res_cover` 16 for 15 residues). The switch folds such a spectrum's tags, so `res_cover` is a lower bound
  (`res_cover_exact` 0), and adds the summary row `mirror_folded`; it never raises `res_cover`. Off, every data
  output is byte-identical to 1.17.0. On the PXD000001 tutorial run it changed 459 of 6,103 census rows and cut
  identified spectra with `res_cover` above the peptide length from 139 to 54 of 2,004.

- **Gap spellings: keep isobaric groups whole (`-gap_groups`, opt-in).** A gap's two residues are spelled with at
  most 8 spellings, lightest composition first. On wide gap windows (a Da tolerance with `-gaps_da on`, or ppm at
  high m/z and fragment charge 2+) the budget could keep one composition of an equal-mass group (AD/GE, SL/VT,
  DQ/NE, 13 groups) and drop the other, which the spectrum cannot tell apart. `-gap_groups on` admits such a group
  whole once its first composition fits (up to 10 spellings at a gap). Off, the default, tags exactly as 1.17.0.
  Advanced option.

## 1.17.0 (2026-12-02)

- **mzQC on Windows.** The `creationDate` is computed without `gmtime_s`, which on Windows stops at the year 3000
  (a `SOURCE_DATE_EPOCH` up to 9999-12-31 now gives that date, not 1970). File URIs from Windows paths were already
  right (`file:///C:/...`, UNC `file://server/share/...`); `mzqc_test` had assumed POSIX paths and now checks the
  Windows spelling. The Windows CI test job installs uv and runs `mzqc_cli_test` (pymzqc validation and the
  independent read-back) instead of skipping it.

- **Run QC: the ion current (qc_version 4).** With `-qc_out` FASTag now also reads the peaks of every MS1 scan
  and reports, at the end of the TSV, `tic_area_ms1`, `tic_area_ms2`, `tic_area` (every spectrum together),
  `base_peak_intensity_max` and the median half-TIC per level (`half_tic_median_ms1/_ms2`); the mzQC file adds
  the matching PSI-MS terms MS:4000029, 4000030, 4000155, 4000156 (area per run quarter), 4000202, 4000203 (base
  peak maxima per run quarter) and 4000068 (half-TIC of every spectrum). `qc_version` is 4; the earlier rows are
  unchanged. Cost: the tagging pass skips MS1 peaks, so a `-qc_out` run reads them again: about +2 % on a Q
  Exactive mzML with centroided MS1 (PXD003531), about +75 % on an mzML with profile MS1 (PXD000001; 6 threads,
  other jobs running), about +19 % on a Thermo `.raw` (estimated). Runs without `-qc_out` read and write exactly
  as before. An mzPeak input keeps no MS1 peaks: its MS1 and combined values are `n/a`.

- **mzQC: ID-free metrics from the spectra read (phase 2a/2b).** With a `-qc_out <name>.mzQC` name the file also
  holds the MS2 peak density, precursor intensity and signal-to-noise distributions (quartiles, mean, sigma, Tukey
  outliers), empty MS2, run duration, distinct precursor m/z, isolation window width, MS2 frequency and quantile RT
  fraction per run quarter, the MS2 TIC table and its area, ion injection times (per-scan table and MS1/MS2
  distributions, from mzML MS:1000927 or the Thermo trailer) and the MS1 cycle time: 36 more PSI-MS terms
  (MS:4000030, 4000062, 4000067, 4000100, 4000105, 4000107, 4000112-4000120, 4000126-4000140, 4000160, 4000185,
  4000192, 4000212, 4000224, 4000225). The definitions (nearest-rank quantiles, sample sigma, Tukey fences, the
  median as noise estimate) are in the file's description. A TSV name reads and writes exactly as before; the
  `.mzQC` run takes the same time (PXD000001, 0.48 s). The metrics from MS1 peaks came with qc_version 4 (the
  entry above). The test reads every mzML and MGF fixture
  independently and requires the same values; all pass pymzqc 1.0.3.

- **Run QC as mzQC 1.0.0 (`-qc_out <name>.mzQC`).** A `-qc_out` name ending in `.mzQC` (any case) writes the run QC
  as an mzQC 1.0.0 file (HUPO-PSI) instead of the TSV, for QC pipelines that read mzQC. It holds the metrics that
  have a PSI-MS term (CV 4.2.18), with the TSV's values: the MS1 and MS2 spectrum counts (MS:4000059/60, left out
  when subsampled), the precursor charge fractions of the MS2 (MS:4000063, the row of 6 holding every higher
  charge, and MS:4000064 for charge 0), and the median, mean and 3+/2+ ratio of the charges (MS:4000175/173/169);
  the input's name, file URI and format, instrument model and serial number where stated, and centroid or
  profile when every spectrum of an mzML says so. Tag yield, redundancy, analyser classes, resolution and the
  kit call have no term yet and stay in the TSV. The file is staged and renamed like every output;
  `SOURCE_DATE_EPOCH` sets its `creationDate`. Every test file passes pymzqc 1.0.3 (schema v1.0.0 and the
  semantic check), and every value read back equals the TSV's. Any other name writes the TSV as before, byte
  for byte; every other output is unchanged. The desktop app offers `.mzQC` in the Run QC report's save dialog
  (from the CLI's format list), but its Results views read only the TSV.

## 1.16.10 (2026-12-01)

- **Desktop app: a History Re-run repeats Setup's checks (owner decision 20).** Before, a Re-run replayed the
  recorded run with only its files looked up. Now it goes through the checks of Setup's Run, on the recorded
  settings and on the files and the install as they are now: the input is there and readable, the input check
  runs again (ion-trap and analyser red flags, the raw DIA refusal, the FASTA), settings FASTag would refuse
  (a database the placements or the shortlist need, and the other combinations Setup holds Run for), the
  taxonomy index and the shipped data, D-03 (no E-value cutoff and no tag limit), and the version of the FASTag
  program (decision 19). A check that blocks starts nothing: History says why in one line and offers **Open its
  settings in Setup**. Red flags, D-03 and existing outputs are asked again in one question (other warnings are listed in it, as
  Setup shows them); no answer given for the original run is reused. An input that changes, or a FASTag program
  that is replaced, while the question is open starts nothing. The Re-run keeps the input check it was checked with as its Run QC snapshot
  (decision 18). It applies to every History row, a batch job's included. Output is unchanged.
- **Tests: no early-exit pipes under `pipefail` (#197).** `grep -q` closing a pipe early let the writer die of SIGPIPE,
  which read as "no match" and made `tolerance_by_analyzer_cli_test` flaky on macOS. The checks now use here-strings or
  `grep -c`. Output is unchanged.

## 1.16.9 (2026-12-01)

- **Desktop app: runs only the FASTag program of its own version (owner decision 19).** At start-up, and again
  whenever its window gets the focus, the app reads `FASTag --version` and requires exactly its own version: the
  same x.y.z and the same pre-release suffix when there is one (build metadata after `+` does not count), so a
  local build of the app and the CLI of one commit match. A program of another version (for example through
  `FASTAG_BIN`), or one that does not say its version, holds Run, batches, History Re-run and every check that
  starts the program; the title bar and the message above Run name both versions and the fix ("This app is
  FASTag 1.16.9; the FASTag program it found is 1.16.6 (FASTAG_BIN=…). … set FASTAG_BIN to a FASTag program of
  version 1.16.9."). The backend refuses such a program too, whatever asks it to start one. Help has a FAQ entry.
- **Desktop app: the code paths for older FASTag programs are removed.** With the version fixed, the app no
  longer leaves out options an older program lacks (Gaps at a Da tolerance, the proteins per database hit),
  records a run's settings as such a program ran them, or warns or holds a run for what it lacks (Gaps at a Da
  tolerance, shipped proteomes for the placements, how it reads Alkylation proteome auto). The Cancel, close and
  overwrite questions, Help and the failed-run text on Results no longer qualify their promise that earlier
  results stay unchanged for a program older than 1.16.6. A History Re-run sends the recorded settings as they
  are. History records and result tables written by earlier versions are read as before. Output is unchanged.

- **CI: a Mac Studio as a fallback macOS runner (#191).** When GitHub has no macOS runner, `tools/macos-fallback.sh` re-dispatches a run's
  macOS build and test jobs to a self-hosted runner (owner dispatch only, never for pull requests, pushes or tags). Signing,
  notarization and release candidates stay on GitHub-hosted runners; the candidate manifest refuses anything else. `doc/CI.md`.
- **CI: SignPath signing action 3.0 → 3.2 (#194).**
## 1.16.8 (2026-11-30)

- **Desktop app on Windows: Cancel and "Cancel run and quit" let the run roll back (#173).** On macOS and Linux
  Cancel sends SIGTERM first, so FASTag removes its temporary files and, inside its final renames, puts the earlier
  outputs back. On Windows the app ended the run's processes at once, so a Cancel that landed inside those renames
  could leave some outputs new and others old. The app now sets a stop event of the run's own (named in
  `FASTAG_STOP_EVENT`), on which FASTag does what it does on SIGTERM: before its renames it stops and removes its
  temporary files and ends with exit code 143 ("Stopped on request" in the log), during them it puts the earlier
  files back and ends with 143 (or, past its commit's last check, finishes), and a run whose commit has completed
  ends as finished (exit 0). The app ends the run only when it has not ended after 10 s, or 60 s once FASTag has said it
  is stopping (a rollback on a slow share), and at once a FASTag that does not watch the event (older than 1.16.8).
  "Cancel run and quit" waits for that end, and a second close or quit meanwhile no longer ends the app (and with
  it the run) before it; closing the window during a Cancel no longer cuts the grace short on Windows. A kill after
  those limits can still leave a mix (or record a finished run as cancelled), as SIGKILL can elsewhere. Output is
  unchanged.
- **Spectrum view and `-dump_spectrum`: a spectrum's analyser classed as the run classes it (#182).** Under
  `-tolerance_by_analyzer on` (the default) the dump now builds its analyser map with the same function as tagging
  and `-qc_out` (`Probe::analyzerMap`, `RunQC::isIonTrap`). It reads a scan's `instrumentConfigurationRef` from an
  indexed mzML, and an mzPeak archive's or fully loaded mzML's run instrument. Before, an MS2 marked ion trap only
  by its scan's configuration (or Orbitrap by it, under an ion-trap run default) was dumped at the other tolerance,
  so the Spectrum view could show peaks the tags were not made from. Tagging output is unchanged.
- **Desktop app: History Re-run checks what the FASTag program can take (#182).** History records the parameters
  as the FASTag program ran them: one without Gaps at a Da tolerance (before 1.16.6) is recorded as On, which is
  how it tags. A Re-run goes through the checks Setup raises before Run: a shipped proteome that program lacks
  does not start, and the Gaps at a Da tolerance warning is asked about first.
- **Desktop app: exports on exFAT and network drives documented (#174).** Where a drive has no rename that never
  replaces (exFAT, many FUSE mounts), an export is created under its new name and copied into; a crash during that
  copy can leave an incomplete file under the name. An existing file is never replaced. Help (FAQ) and
  gui/README say so.
- **Tests: p4c.spec.ts no longer races WebKit's focus scroll (#159).** The table is focused without the browser's
  own scroll into view, which WebKit can apply after the test has read the page position.

## 1.16.7 (2026-11-30)

- **Desktop app: fixes from the 1.16.5 UI retest (#170, #172, #175).**
  - **Parameter search on a fresh start (#170):** the search uses the form of the task tile it confirms.
  - **Run QC on mzML and MGF (#172):** shows whether the MS2 spectra were centroided or profile, from the input check
    recorded when the run started ("Centroided (input check at run start): …"). Runs without that record, such as
    those from older versions, say "not counted for this run".
  - **Retest findings (#175):**
    - Export shown rows on the Digest tab.
    - A hint and "Add Identifications" on the empty Identifiability triage Settings card.
    - Min./Mean conf. in percent; exports and Copy row keep the file's 0–1 values.
    - "input check" instead of "probe" in the check texts.
    - Common names for about 40 organisms.
    - ≤, "20 %" and plain timestamps in the QC tooltips.
    - The ProForma and USI columns described on screen.
  - **QC tooltips:** no command-line option names; the Settings labels are shown instead.
- **Tests: local Playwright runs on a Mac are Chromium only, 2 workers and 30 minutes (#184).** WebKit runs in CI;
  `E2E_WEBKIT=1` opts in locally. CI is unchanged.
- **Thermo .raw: peak memory back near the 1.16.5 level below 16 threads (#183).** 1.16.6 started the .NET runtime
  that hosts Thermo's reader with the server GC (min(4, threads) heaps) at any `-threads` above 1, which raised the
  peak memory of a .raw run by 0.3-0.6 GB (about 1.7x per run in the batch runs at 4 and 8 threads per run). The
  server GC now starts only from 16 threads on; with fewer, the workstation GC stays, as in 1.16.5. Output is
  byte-identical. Measured on one PXD001945 (CPTAC, LTQ Orbitrap Velos, ion-trap MS2) and one PXD000561 (Pandey,
  Orbitrap Elite) .raw with `-census -qc_out`, medians of 3 runs, 1.16.6 -> now: at 4 threads peak memory 1.63 ->
  1.06 GB (CPTAC) and 1.61 -> 1.20 GB (Pandey), CPU (user + system) 10.2 -> 9.4 s and 9.8 -> 8.5 s, wall time
  2.74 -> 2.83 s and 2.51 -> 2.85 s; at 8 threads 1.62 -> 1.06 GB and 1.60 -> 1.27 GB, CPU 11.0 -> 10.5 s and
  10.1 -> 9.9 s, wall 2.05 -> 2.15 s and 2.02 -> 2.34 s (1.16.5: 1.07 and 1.20 GB at both thread counts). In a batch that fills the cores the
  lower CPU per run wins; a single run at 4-8 threads takes 3-16 % longer. At 16 threads the server GC took 3-9 % less
  wall time for 0.28-0.54 GB more, at 32 threads 6-20 % less wall time and 12-22 % less CPU, so it stays there.
  `DOTNET_gcServer` (or `COMPlus_gcServer`) set by the user still decides, and a positive `DOTNET_GCHeapCount` (or
  `COMPlus_GCHeapCount`) set alone still gives the server GC with that many heaps with more than one thread, as in
  1.16.6 (0 or a malformed count, a heap per core to the runtime, no longer does). A bisect over the
  merges of 1.16.6 found no other change in peak memory: as mzML the same runs peak at 0.19-0.21 GB in 1.16.5 and
  1.16.6 alike.
- **Tests: the node gate compares with 1.16.6, and older baselines work again (#178).** The tests that compare with
  `FASTAG_BASELINE_BIN` failed on main against the 1.11.0 binary. That binary lacks options the tests pass, and
  defaults have changed by design since 1.11.0 (ion-trap tolerance and the measured complement window in 1.15.5,
  subsumed tags in 1.16.0, gaps at Da off in 1.16.6). `tools/gate_job.sh` now pins the 1.16.6 release (bundle and
  `buildtaxdb` on `/ceph`), and its `gate.sh` step compares with `refs-1.16.6`, digests of that bundle.
  `tools/baseline_compat.sh` lists the default changes since 1.11.0: against a baseline
  without such an option, the candidate's compared runs get its legacy value, and the baseline's arguments lose it.
  A baseline older than 1.16.0 is not compared on the interface or `-glyco_out`, and on `-delta_out` only in its
  own columns. `score_identity_test`'s gapped-cutoff probe runs at `-gaps_da on` when the score baseline has the
  option. The gate job's ctest step runs all 12 of these tests and requires all of them. With
  `FASTAG_BASELINE_REQUIRED=1`, the species and profile tests now fail without a baseline. FASTag's outputs are
  unchanged.
- **Tests: shell tests set the C locale.** `mgf_cli_test` failed under `en_US.UTF-8` (`sort` and `comm` disagreed on
  node kim). Every shell test that sorts or compares lines now exports `LC_ALL=C`, and the new `shell_locale_test`
  keeps it that way.

## 1.16.6 (2026-11-29)

- **Ion-trap MS2 without gaps by default (`-gaps_da`, new; default off).** MS2 tagged at a Da fragment tolerance
  (ion-trap MS2 under `-tolerance_by_analyzer`, or a run with `-fragment_tolerance_unit Da`) are tagged without gap
  edges, as `-gaps 0` would; MS2 at a ppm tolerance keep `-gaps`, byte for byte. `-gaps_da on` restores the tagging
  of 1.16.5 and earlier. At 0.5 Da almost every peak pair 114-372 Da apart is a gap edge and its spellings took
  half the CPU of an ion-trap run. Preregistered held-out test (bench harness PREREG-gaps-da, frozen before the
  held-out runs; development on 18 of 90 CPTAC patients): on 1,080 PXD001945 ion-trap runs (69 patients) top-1 and
  top-5 agreement with MSFragger PSMs rose by 0.0008 and 0.0015, P(identified) among the best-scoring spectra was
  unchanged at equal count (0.5932 -> 0.5933), the identification AUC of the best E-value fell by 0.0008, and CPU
  per run fell by 49 % (21.2 -> 10.9 s at 8 threads); on 35 ion-trap runs of five other projects (Sage truth) CPU
  fell by 68 % at the same agreement; 30 Orbitrap runs, 10 FTMS runs and the FTMS spectra of 16 mixed runs were
  byte-identical. **E-value scale at a Da tolerance:** with fewer candidate spellings the E-values of an ion-trap
  spectrum are lower, so more of them pass a fixed cut (E <= 0.01: 60 % instead of 43 % of the CPTAC MS2) and fewer
  of those are identified (59 % -> 51 %); thresholds tuned on ion-trap output of 1.16.5 or earlier need
  re-deriving, or use `-gaps_da on`. The complement-window probe keeps its gaps, so a run's measured window is
  unchanged. In a run that mixes ion-trap and ppm MS2 the ppm spectra keep their tags, but what is pooled over the
  run follows the ion-trap tags (the `q_db` of `-entrapment_fasta`, species, digest and label reports, census
  summary, `-qc_out`). Desktop app: Advanced › Tagging, advanced › Gaps at a Da tolerance (Off); Help explains it
  under Gapped tags, the Instrument presets (Ion trap CID tags without gaps) and the E-value. A FASTag set by
  `FASTAG_BIN` that has no `-gaps_da` is not given the option (it would abort on it) and the check before the run
  says that it tags spectra in Da with gaps. The identity harness (`tools/baseline_identity.sh`) runs the candidate
  with `-gaps_da on` only against a baseline that has no `-gaps_da`.
- **Faster tagging loop, same output.** The seed walk is pruned exactly. The seed count that multiplies every
  E-value is now counted first, from the spectrum's graphs, without walking or scoring; the walk then skips a
  partial path when no completion can be reported: none exists, or even its best case misses the E-value cutoff
  (the least intensity rank sum the walk can still reach, the most complemented peaks, the least m/z spread its
  peaks already have). Pruned paths are exactly those the cutoff would drop, so the seed count, every E-value
  and every row are unchanged; on the ion-trap CPTAC runs 94 % of the seeds are no longer scored. Without a
  cutoff (`-max_evalue 0`) the walk is unpruned, as before. Gap edges are found with a moving window start
  instead of a search per peak pair, and a candidate's tag is built only when the selection reaches it (most
  never are), with `-subsume_tags` keeping its scratch in two flat buffers: 36 % fewer allocations per CPTAC
  run. Against 1.16.5 (with the serial reader phases), five interleaved runs each: on a CPTAC RAW file
  (PXD001945, ion trap, 0.5 Da) CPU -43 % at one thread and -38 % at 8 (19.7 s -> 11.2 s, 22.1 s -> 13.6 s;
  wall -45 % and -32 %), on a Pandey RAW file (PXD000561, Orbitrap, 20 ppm) unchanged (7.45 s at one thread,
  10.3 -> 10.4 s at 8; its loop is a small share of the run); peak memory the same. Against the scoring build
  before it, on 3 + 3 such files: CPTAC CPU -40 % at 32 threads, `-tag_lengths 3 4 5` -79 % (wall 19.9 s ->
  5.7 s at 8 threads), peak memory -15 % at 64 threads. Outputs are byte-identical at full precision
  (`FASTAG_FULL_PRECISION=1`): tags, census, census summary and QC on six RAW files at 1 and 8 threads and on
  one CPTAC and one Pandey file under 16 option sets (`-extension` 2 and 6 with `-diversity -res_conf`,
  `-tag_lengths 3 4 5`, `-max_evalue 0`, 0.01 and 1000, `-isotope_error 0 1`, `-gaps 0`, `-gap_penalty 1`, Da
  and ppm tolerances, `-complement_rule both -complement_midp`, `-ion_series cz`, `-diversity -max_tags 0`),
  every `tools/baseline_identity.sh` case on the E. coli fixtures, and `test/score_identity_test.sh`. The
  bounds carry rounding margins sized from the spectrum's m/z and tolerances, so even tolerances near the
  resolution of a double (1e-9 ppm or Da) prune nothing reportable. The new `prune_selftest_test` builds the
  tagger with `FASTAG_PRUNE_SELFTEST`, which also tags every spectrum unpruned, checks the seed count against
  the walk and compares the two tag lists field by field, on about 50,000 synthetic spectra from tolerances
  near a double's resolution to 0.5 Da and 20 ppm.
- **Atomic outputs: a failed or cancelled run no longer touches earlier results.** Every file a run writes (the
  tag table, `-recon_out`, `-delta_out`, `-delta_spectra_out`, `-delta_counts_out`, `-recon_id_out`,
  `-out_spectra`, `-digest_out`, `-label_out`, `-massgap_out`, `-glyco_out`, `-species_out`, the census files,
  `-qc_out`, `-check_header_out`, `-alkylation_out`, `-alkylation_tags_out`, `-shortlist_out`, `-fasta_out`,
  `-search_config_out`, `-write_ini`, `-write_ctd` and the other tool descriptions, `FASTAG_SPECIES_DUMP`) is
  written to a hidden temporary file beside it, `.<name>.fastag-tmp-<pid>-<random><ext>`, and renamed onto its
  name only when the whole run has succeeded (exit code 0). Before, each output was opened, and so emptied, when
  the run started: a run that failed or was cancelled half-way had already destroyed the files of the run before.
  Now a failure, an exception, or SIGINT, SIGTERM, SIGHUP, SIGQUIT or SIGABRT removes the temporary files and
  leaves every earlier file as it was. The commit flushes the files to the disk, then renames them in a fixed
  order (the tag table last), each earlier file kept as a hard-link backup until all are renamed; when one rename
  fails or a signal arrives meanwhile, the outputs renamed before it are put back (exit 5, or the signal). Exit
  codes are unchanged, but every non-zero one now keeps no output: the runs that ended with 13, 11 or 6 after
  writing files (no MS2 read, no tagged spectrum for `-out_spectra`, an empty reduced FASTA, an entrapment
  database inside the target, a withheld census, a refused hand-off) keep none and remove no stale file.
  Contents are byte-identical to 1.16.5. A rename gives the name a new file: its permission bits are copied (also
  onto the temporary file at once), its owner and other hard links are not kept; a device or FIFO (`/dev/null`)
  is written directly; an output in a folder that takes no new file (read-only) is refused with exit 5 instead
  of being written in place. The desktop app's Cancel and "Cancel run and quit" send SIGTERM first on macOS and
  Linux (the run rolls back) and kill only after 10 s. A SIGKILL (and the Cancel on Windows) cannot be caught:
  it leaves the hidden temporary files, and changes an earlier output only when it lands inside the final
  renames. Another hard link to an output keeps the old content.
- **A signal after the commit no longer turns a success into an interruption.** Once every output is in place,
  SIGINT, SIGTERM, SIGHUP and the like are ignored and the run exits 0 (before, a SIGTERM arriving then ended a
  run whose outputs were all new by the signal, and the desktop app recorded it as cancelled). A rename that a
  network file system reports as failed although it may have taken place is rolled back like any other failed
  rename (before, the earlier file's backup was removed).
- **Desktop app: no promise about earlier results for an older FASTag.** The app asks its FASTag for its version
  at start; with one older than 1.16.6 (set by `FASTAG_BIN`; the bundled one is always current) the Cancel, close
  and overwrite questions and Help say that it writes in place and may leave incomplete files, instead of
  "earlier results are unchanged". `-stream` writes
  to stdout only and is unchanged; `-log` is appended to as before. The temporary names cannot collide with
  inputs, so the `<out>.qtmp` and `.part.part` collision checks are gone.

- **Thermo .raw: less time before and after the tagging loop.** Every output is byte-identical (tags, census, census
  summary, `-qc_out`), at any `-threads`. (1) The probes decide from the scan header what they can: the ion-trap
  probe of `-tolerance_by_analyzer` (and the `-complement_tolerance_unit auto` draw) reads the peaks only of a
  candidate whose header passes (MS2, a precursor, the analyser of its filter string), no longer decoding every
  candidate with its parent MS1; the candidates, the probe spectra and the acquisition check's 4000 MS2 headers are
  read in parallel. The tolerance probe is no longer read when its warning cannot be given (`-tolerance_by_analyzer
  on`, input not MGF; for mzML as for .raw, while mzPeak, read in one pass, still keeps its probe copies). (2)
  `-qc_out`: the second reader that reads the scans as acquired for the resolution opens on a thread of its own
  while the probes and the loop run (with more than one thread), and the sampled scans are read and measured in
  parallel. (3) The .NET runtime that hosts Thermo's reader runs with tiered PGO off and, with more than one thread,
  the server GC with at most 4 heaps (`DOTNET_TieredPGO=0`, `DOTNET_gcServer=1`, `DOTNET_GCHeapCount`,
  `DOTNET_GCNoAffinitize=1`; a value the user sets, also under its legacy name `COMPlus_…`, wins). Measured on three
  Pandey (PXD000561, Orbitrap Elite) and three CPTAC (PXD001945, LTQ Orbitrap Velos, ion-trap MS2) runs with
  `-census -qc_out`, wall time per run at 32 threads: 2.95 to 1.74 s (Pandey) and 4.33 to 3.36 s (CPTAC); at 8
  threads 3.52 to 2.27 s and 10.30 to 9.25 s; at 1 thread within 4%. Peak memory grows by 0.3-0.6 GB at 8 and 32
  threads (the server GC). `FASTAG_TIMING=1` also prints `FASTAG_TIMING_STEPS`, the named steps before and after the
  loop. On a damaged file a run now fails only on a read its outputs need: a scan whose peaks cannot be decoded no
  longer fails the run when only a probe would have read them (an MS1 scan among the probe candidates, a scan of the
  tolerance probe that is no longer read, the parent MS1 of a `-qc_out` resolution sample, which is measured on its
  own peaks); with several unreadable scans the error reported can be another one.

## 1.16.5 (2026-11-28)

- **Faster tag scoring, same output.** The tagger scores a gapped path's spellings from one set of peak terms
  (intensity and complement p-values once per path, one E-value for both orders of a composition, no extra
  scoring of the best match first), builds a tag only for candidates that can be reported (their E-value is
  known before the tag is), sorts only those, caches the complement p-value per spectrum, and looks up the
  m/z-fidelity null and its logarithm through tables. Without an E-value cutoff (`-max_evalue 0`) every candidate
  is built at once, as before. Outputs are byte-identical to the previous build at full precision
  (`FASTAG_FULL_PRECISION=1`), at 1 and 8 threads, under the default round-to-nearest floating-point mode (the
  tables are built in it): tags, census, QC and the other reports, at ppm (an Orbitrap run and a high-resolution
  fixture) and Da, with `-max_evalue 0`, the cutoff at and one ulp around a gapped tag's raw E-value,
  `-tag_lengths`, `-isotope_error 0 1`, `-check_header_charge both`, `-unknown_charge enumerate` on an uncharged
  MGF, the `-ion_series auto -ion_series_hybrid both` two-pass on an EThcD run, `-ion_series cz`,
  `-complement_rule both -complement_midp`, `-no_deisotope -peaks_per_window 0`, `-extension 3 -diversity
  -res_conf`, the TMT filters, `-alkylation_out`, mzPeak input, and the recon, digest, label, mass-gap, glyco,
  species and id-format outputs (`test/score_identity_test.sh`). CPU on one ion-trap CPTAC run (0.5 Da, gaps on)
  falls by 70 % at one thread and 57 % at eight; on an Orbitrap run (20 ppm) by 28 % and 13 %. Peak memory as
  measured: on a dense synthetic spectrum the same without a cutoff (3.55 GB), about a third with the default
  cutoff (1.06-1.17 GB vs 3.55 GB) and 3.67 vs 5.72 GB with `-max_evalue 0 -alkylation_out`; on a CPTAC run with
  `-max_evalue 0 -alkylation_out` within 2 % (368 vs 362 MB at 8 threads, 202 vs 206 MB at one).

- **Census columns `tic` and `xrea` (census format 4).** `-census` writes two more columns after
  `res_cover_exact`: `tic`, the summed intensity of the spectrum's peaks as read, and `xrea`, Xrea (Na & Paek,
  J Proteome Res 2006) over the same peaks (area between the diagonal and the cumulative intensity curve of the
  intensity-sorted peaks, divided by 1/2 plus the most intense peak's share). Both are candidate features for
  predicting identification. `census_version` is 4; the columns before them keep their positions, the optional
  columns (`best_ion_series`, `pre_*`, `identified`, `triage`, `ident_score`) move two to the right. Tags and
  every other output are unchanged. The desktop app labels the two columns in the census table.
- **Packed taxonomy index (`tax_k7.ftz`).** FASTag also loads the k-mer index from a compressed file,
  `tax_k7.ftz`: 219 MB at zstd level 12 for the 1.14 GB `tax_k7.taxdb` (the release tarball's gzip: 450 MB;
  LZMA, as in the Windows installer and the ULMO dmg: 245 MB). It stores the key deltas and the taxon-set sizes,
  escape-coded to a byte, and the postings, as four zstd frames with content checksums, and records the sha256 of
  the `.taxdb` image it decodes to; every decode checks the image against it and a mismatch fails the load. The
  first run unpacks it once into a private per-user cache folder (`~/Library/Caches/de.openms.fastag/taxdb`,
  `$XDG_CACHE_HOME` or `~/.cache` + `de.openms.fastag/taxdb`, `%LOCALAPPDATA%\de.openms.fastag\taxdb`;
  `FASTAG_TAXDB_CACHE` overrides it, `off` decodes in memory): 0700, files 0600, no links followed, owner checked;
  written to a temp file, fsynced, read back and renamed into place under a non-blocking lock with a bounded wait
  (`FASTAG_TAXDB_CACHE_WAIT`, 300 s), so concurrent first runs unpack once and never see a partial file. Later runs
  map it like a `.taxdb`; a stamp (device, inode, size, mtime of the mapped descriptor) saves the hash, and a file
  that does not match it is hashed before use and unpacked again on a mismatch. A folder that cannot be used falls
  back to decoding in memory, with a log line. Old temp files and other index versions are removed after an unpack.
  Measured on an M4 Max (species + census run of PXD000001): first run 5.9 s (unpack 3.3 s, once), later runs
  2.6 s and 0.29 GB phys footprint, as with the mapped `.taxdb` (2.6 s, 0.29 GB); in memory 5.6 s and 1.44 GB.
  Tag table, `-species`, `-species_call decoy` and `-census` are the same byte for byte in every case
  (`packed_taxdb_cli_test` checks the same on every CI platform, with six concurrent first runs that must unpack
  exactly once, an unwritable cache, and a leftover `.taxdb`). In a taxonomy folder holding both, the `.ftz` is used
  and the `.taxdb` (a leftover of an older install) is ignored with a warning; folders with only a `.taxdb`, and
  `-taxdb`, work as before; `FTX2` and `FTXI` files load unchanged. New `buildtaxdb --pack` (level 12 by default),
  `--unpack` (restores the `.taxdb` byte for byte) and `--verify`; their output is written to a staging file of
  their own (unique, created exclusively, never the input) and renamed onto the output (replacing it, also on
  Windows) only after it verified, and an output that is the input itself is refused. The desktop app's taxonomy
  checks, `tools/check_taxonomy_manifest.py`, `tools/shipped_data.py`, `tools/windows_installed_check.ps1` (which
  also runs a species smoke on a packed-only install with an empty cache), CMake's `FASTAG_TAXONOMY_INDEX_DIR` and
  `gui/scripts/bundle-macos.sh` accept the packed index; the release checks require the pinned sha256 of the `.ftz`
  bytes (`TAXDB_FTZ_SHA256`) and the `.ftz` alone (with a `.taxdb` beside it they fail). Only an index file whose
  header and length agree counts in the folder search, so a truncated copy never shadows a working index. On
  Windows the cache folder gets a protected access list (you, SYSTEM, Administrators), and an existing folder that
  lets another account write is not used. The index-only release assets keep the `.taxdb`. With the release workflows packing it, the
  installers no longer compress 1.14 GB (makensis LZMA, hdiutil, dpkg-deb, mksquashfs) and get smaller (desktop
  dmg, ULMO, measured with the level-19 file: 336 -> 296 MB). Also: the v1 (`FTXI`) loader refuses an entry count
  or a posting list its file cannot hold instead of allocating it.

## 1.16.4 (2026-11-27)

- **Desktop app, ion-trap check reads the filter strings (fix).** The check before the run no longer warns that
  the MS2 "may be read in the ion trap" when their Thermo filter strings say `FTMS`, and it detects ion-trap MS2
  from `ITMS` filter strings, whatever the instrument configurations name (often the Orbitrap of an LTQ Orbitrap
  whose MS2 were read in the ion trap, as in `test/fixtures/Ecoli_MS2_small.mzML`). At a ppm tolerance such a run
  gets a warning, not a red flag, while Tolerance by analyzer is on (the default): FASTag tags its ITMS MS2 at
  0.5 Da anyway, and only the reports use the ppm tolerance; with it off, the red flag holds Run as before. `-probe_input`'s
  `instrument` record has two new fields, `ms2_filter_itms` and `ms2_filter_ftms` (probed MS2 whose filter
  string names that analyser; probe format still 1). Tagging, the label call and species ranking are unchanged.
- **Desktop app, Ion trap CID preset at 0.5 Da (fix).** The preset sets 0.5 Da instead of 0.3 Da, the tolerance
  `-tolerance_by_analyzer` gives ion-trap MS2 (`-fragment_tolerance_itms`, held-out PASS in 1.15.5); on the
  ion-trap benchmark 0.5 Da was as good as 0.3 Da or better (rank-1 correct tags 0.544 vs 0.542 on CPTAC colon,
  0.457 vs 0.447 on PXD001819). Settings saved at 0.3 Da show as Custom.
- **Desktop app, mass-shift best names (fix).** The best name of the Mass-shift table (new Best name column),
  Mass shifts › By residue (one table, pooled rows and the export) and the Overview's Top mass shift no longer
  take the first Unimod entry as is (Label:15N(1) for +0.9955 Da, Label:18O(1) for +1.9960 Da). A gap within
  0.02 Da of 1, 2 or 3 x 1.00336 Da, or with the CLI's `isotope_error` entry, is named "isotope error +k"; a
  common modification plus isotopes within 0.005 Da is named so ("Deamidated + isotope error +1" for +1.9880
  Da); else the first common modification among the Unimod entries (Oxidation, Deamidated, Carbamidomethyl,
  Acetyl, Methyl, Phospho, Carbamyl, Formyl, Amidated, Dehydrated, Cation:Na, Cation:K, Ammonia-loss,
  Gln->pyro-Glu, Glu->pyro-Glu) is preferred over an exotic first entry; else the first entry as before. The Top
  mass shift tile shows the name without its mass error. The CLI's `unimod` column is unchanged.
- **Desktop app, Database reduction at E-value 100 (fix).** The workflow sends `-shortlist_max_evalue 100`
  instead of 10: the recipe with 100 is the configuration that passed its held-out test on large databases
  (PREREG-shortlist, PXD045390: 0.96 of the full-search peptides kept). With MSFragger chosen the form shows the
  CLI's recipe value 10, the value of the MSFragger tests. The CLI's defaults are unchanged (0.1, and 10 under
  the shortlist recipe).
- **doc/SHORTLIST.md (fix).** The MSFragger shortlist defaults paragraph said both that the recipe is the
  default of every tryptic shortlist run since 1.15.4 and that Sage, Comet and runs without
  `-search_config_out` keep 1.13.1's values; only another protease (or `-shortlist_defaults plain`) does. The
  Database reduction help said the same of the CLI.
- **Desktop app, no unshifted rows in the Mass shifts tables.** No table of the Mass shifts tab lists rows
  with a gap under 0.5 Da (the threshold of the Shifted count): the Mass-shift table, By residue, the gap chart's
  **Bins**, the **Placements** (exact placements included) and **Spectra per mass shift**. Such a row is the
  unshifted placement, and its "localized" sites are sequence-constrained by construction (the residue the
  placement ends on, e.g. C-term|K, C-term|R), not modification sites. A line under each table gives the spectra
  (or placements) left out. The chart still draws the zero bin, cut, as the reference; the Placed spectra,
  Shifted and Placements counts, the Overview tiles and the CLI's files (whose 0 Da row of `delta.tsv` gives
  the shifted share) are unchanged. The placements' Interpretation filter loses "none (no gap)", which only
  exact placements matched.
- **Desktop app, full width for Mass shifts.** The Mass shifts tab uses the window's width instead of the
  1200 px content column, so the residue matrix shows its 22 site columns on a wide window; on a narrow one the
  tables still scroll sideways in their own box. Its tables (the Mass-shift table, By residue, the placements)
  also grow with the window's height instead of a fixed 420 px box (420 px stays the minimum).
- **Desktop app, no one-run chart over a pooled matrix.** While By residue shows a pooled matrix, the gap chart
  and its caption, which show the opened run only, are hidden and a line says why; **This table only** brings
  them back.
- **Desktop app, pooled residue matrix.** Mass shifts › By residue pools the mass-shift tables of several runs
  into one matrix: **Add tables…** (several `<run>.delta.tsv` at once) and, after a batch, **Pool the batch**.
  Rows of different tables within 0.004 Da (the `-delta_group` default, or the runs' own when History records
  it) are one row, as `-delta_group` merges one run's bins (most spectra first, no chaining); spectra,
  localized, unlocalized and site counts are summed, a **Tables** column counts the runs with the shift, and the
  best name is the entry most of the row's spectra carry, with the sites the runs named. The caption names the
  tables pooled (hover for the files); Export matrix… writes the pooled matrix and `<name>.sources.tsv` listing
  them. Tables are read a few at a time: 200 tables of 700 rows pool in about 0.3 s in the browser tests.

## 1.16.3 (2026-11-27)

- **Desktop app, By residue shading.** The cells of the residue matrix are shaded by the log of the spectral
  count, so rare modifications stay visible beside frequent ones such as oxidation (suggested by D. Tabb).
- **Desktop app, Mass shifts › By residue.** The mass-shift-by-residue matrix of a Mass-shift survey: beside the
  Mass-shift table, one row per mass shift (gap, best UniMod/PSI-MOD name, spectra, localized, unlocalized,
  localized %) and one column per residue, each cell the localized spectra from the `residues` column of
  `<run>.delta.tsv`; terminal-ambiguous sites under N-term and C-term, or under their residue on request. A
  Localized-at-least filter, hidden empty columns, sort by any heading (spectra first), the keyboard of the other
  tables, and Export matrix… (TSV or CSV) with the rows and columns shown. Shown for tables with a `residues`
  column (FASTag 1.15.2 or later).
- **Findable.** The survey's Outputs list, task text and settings group, the Overview's Top mass shift tile and
  a new Help section (Mass shifts by residue, residue matrix) name the view, the file and the column; Help search
  and the parameter search find it by "residue matrix".
- **`-label_out` on ion-trap MS2 (fix).** Since 1.15.5, `-tolerance_by_analyzer` (default on) tags ion-trap MS2 at
  0.5 Da, but the label call still read the run's ppm tolerance and called such runs at the 0.008 Da label windows,
  mostly label-free (all 96 TMTpro runs of PXD031575, which have ion-trap CID MS2 and SPS-MS3). The tag ends of a
  spectrum tagged at a Da tolerance are as coarse as on a Da run, where the documented rule is no call. A run whose
  filtered tags come mostly (more than half) from spectra tagged at a Da tolerance now gets `no_call` with reason
  `low_resolution`, and the description says how many tags were Da-tagged. The `run` row `low_resolution` reads
  `yes` with `n` the Da-tagged tags; on a run with fewer than half Da-tagged it stays `no`, with `n` and a sentence
  giving their number. The counts are unchanged. A bug fix: the code now does what the documentation says
  ("no call on a Da tolerance"); no default changes.
- **`-digest_out` the same (fix).** The protease call read the same run-level flag: on such a run it now gives
  `no_call low_resolution` (first in the rule order) instead of the next rule (on the PXD031575 TMTpro runs
  `ms2_scan_window`, on the bundled E. coli example `ms2_first_peak`), and `-digest_quality` is `not_measured`
  `low_resolution`. `-qc_out`'s kit call reads the same label call: on such a run the label mass no longer decides
  the family (`reporters_only`, "most filtered tags come from MS2 tagged at a Da tolerance").
- **`-label_out` names `TMTpro/iTRAQ8` (fix).** iTRAQ8plex (304.2054 Da) lies 1.8 mDa from TMTpro (304.2071 Da),
  inside the 0.008 Da label window, so the tag ends cannot tell them apart; the call wrote `TMTpro` and named it on
  254 of 265 iTRAQ8 runs of PXD031575. The label row now reads `TMTpro/iTRAQ8` (with `+SILAC` when SILAC passes
  too); `-qc_out`'s `reporter_kit`, which reads the reporter ions, decides between them (262 of 265 iTRAQ8 runs
  `itraq8plex`). The `nlabel` rows keep their `TMTpro.*` keys; `-qc_out`'s kit descriptions name the mass
  `TMTpro/iTRAQ8`. A `-digest_window` below 1.786 mDa writes `TMTpro` as before.
- The tag TSV and every other output are unchanged. A run without Da-tagged tags changes only where the 304.2 Da
  label passes: the `label_call` `label` row, and the descriptions of `-qc_out`'s `reporter_kit` and
  `reporter_family_evidence` when that label decides the kit. PXD031575 (514 runs, rerun with this build): the 96
  TMTpro runs go from `label-free` to `no_call low_resolution` (every filtered tag Da-tagged), the 254 iTRAQ8 runs
  called `TMTpro` read `TMTpro/iTRAQ8`, the 153 iTRAQ4 runs are byte-identical; PXD000001 (TMT6) is byte-identical.
- **Desktop app:** Help (Labels) describes both changes; the Overview lists `TMTpro/iTRAQ8` as "TMTpro or
  iTRAQ8plex".

## 1.16.2 (2026-11-25)

Fixes from the user-interface tests of 1.16.1, a new database-reduction recipe in the desktop app, Run QC tiles
on the Overview, and release checks that now count. The CLI's tags and reports are unchanged.

- **Desktop app, Setup.**
  - A chosen output folder stays when the run name is cleared and typed again (it went back to the input's folder).
  - Mass-shift survey: the database fields are no longer locked by the reports that need them; a run without a
    database, restored from History, can be given one.
  - Unchecking "Spectra ranked by identifiability" also removes `-census_score`.
  - The line under Shipped proteome names the organism after a Species run at genus rank (the default).
  - An input file no longer marks a task or preset "(modified)"; Reset and a just-saved preset behave again.
  - "Advanced (n changed)" counts the Species, Glycopeptide and Identifiability reports switched on.
  - Every edited field shows "changed" with the default it left, basic and Advanced fields alike.
  - Database reduction sends the shortlist recipe of doc/SHORTLIST.md: `-tag_length 4 -extension 6
    -shortlist_min_spectra 1` in addition to the gapped placements, E-value 10, shortest placed tag 6 and 2 missed
    cleavages it sent before (held-out PASS on PXD045390). Its texts say so.
  - Batch mode shows the first file's command line; Comet's note points to Inputs for its template, and a Comet
    preset loads with a `.params` configuration name; the files written by a triage run are listed in full.
- **Desktop app, running and Results.**
  - While a run goes, including a History re-run or an Overview "run again", Setup shows the request that was sent.
  - A double-click on a Tags row opens that row's spectrum (the table moved between the two clicks).
  - Parameter search: Enter opens the first hit wherever the pointer rests; a parameter that waits for an input
    opens Inputs with that input.
  - The Overview gets Isobaric kit and Redundancy tiles from the QC report; they open the QC tab.
  - The decoy presence call is marked experimental on the Overview and the Species tab.
  - A dropped FASTA or index opens its input and says where it went; Escape closes a (?) popover opened with the
    mouse (WebKit); the Feedback panel no longer covers the app bar at 960×600.
  - Wording, contrast and layout: report headings, singular counts, wrapping evidence notes, the run-status pill,
    History beside Help, field styling, the Command line chevron.
- **Help and documents.** The Help on sharing a feedback screenshot (included by default) and the "Does my protein
  occur?" recipe are corrected; the manual, the READMEs and the tutorial describe the 1.16 window and the output
  of 1.16.
- **CLI.** Database reduction no longer warns of a target-decoy database with an empty decoy prefix.
- **Packages and CI.** The Linux tarballs and the AppImage no longer carry macOS `._` files, and a check rejects
  any package that does. The macOS app and the installed `.deb` start in CI (the app's start-up self-test). The
  Windows backend tests and the Linux real-CLI desktop specs count (both were informational and hid failures).
  The Linux desktop packages no longer wait for the macOS builds.
- **macOS Intel is no longer built.** 1.16.1 is the last release with `*-macos-x64.dmg` and
  `*-gui-macos-x64.dmg`; the Homebrew casks install on Apple silicon only.

## 1.16.1 (2026-11-25)

- **Taxonomy index: a linked file is checked by size and time stamp on use, not hashed again.**
  `tools/fetch_taxonomy_index.py --from <folder|file>` without `--copy` links the pinned files; 1.16.0 hashed a
  linked `tax_k7.taxdb` (1.1 GB) again on every use: each `cmake --build` (`INDEX_SEARCH`), each `--check` and each
  CLI launch of the debug desktop app. The fetch still hashes every file once before it writes the completion
  marker, and now also records each linked file's target modification time there (`link <name> <seconds>`); CMake,
  `--check` and the debug app compare the target's size and time stamp with the marker instead. A target rewritten
  after the fetch (a new time stamp) is not used until it is fetched again; an in-place rewrite of the same size
  within the fetch's second is the accepted gap. A linked fetch made by 1.16.0 has no `link` lines and is no longer
  staged: run the fetch again (it finds the files checked and rewrites the marker). Copied files are unchanged.
- **Windows: a linked index fetch was never staged.** `cmake/stage-data.cmake` read a linked file's size with
  `file(SIZE)`, which on Windows reports the symlink itself (0 bytes), so a fetch with `--from` and no `--copy` never
  matched its marker (shipped_data_test (h)). The size and time stamp are now those of the link's target
  (`file(REAL_PATH)`).
- **Windows test fixes (CI of 1.16.0).** digest_cli_test compared the `FASTAG_DIGEST_DIR` messages with the MSYS
  spelling of the temporary folder (`/tmp/...`) where the binary echoes the native one (`C:/Users/RUNNER~1/...`):
  the folder is now given in that form (`cygpath -m`, as the other CLI tests do). subsume_cli_test and
  fasta_proteins_cli_test cut or matched the last column of `-out`, which Windows writes with CRLF (awk keeps the CR
  in the last field): their TSVs are compared with LF line endings. gui_cli_test (g) compared the `-data_paths`
  JSON (`C:\Users\RUNNER~1\...`) with `c:/Users/...` strings: both sides are now resolved (8.3 short names to
  long ones, symlinks) and case-folded before they are compared. The desktop app's
  `the_backend_views_of_the_fixture_match_the_golden` compared `ecoli.views.json` byte for byte, which a Windows
  checkout (`core.autocrlf`) gives CRLF; it failed on Windows since 1.12 (hidden in the informational suite) and
  turned the 1.16.0 required browser step red. It compares line endings aside (the views of the CRLF fixture are
  the same). No change to the CLI or the app.

## 1.16.0 (2026-11-24)

- **Alkylation report: the tags alone never call a reagent whose cysteine has the mass of two residues.**
  C[Carbamidomethyl] = C + G and C[Propionamide] = A + C exactly, and the immonium rule below cannot tell them
  apart (the pair's internal a-type ion has the reagent's immonium m/z; the missing 76.022 ion of unmodified C is
  weak evidence). A tag call whose winner has such an alias (one that puts an ion within the tolerance of the
  form's C immonium ion: CAM and Propionamide at any tolerance, Nethylmaleimide (N + N 0.029, M + P 0.036 Da) and
  Carboxymethyl (CAM + 13C 0.019 Da) at 0.02 Da but not at 20 ppm; new rows `alkt_form needs_database.<form>`) is
  now `no_call` with the new reason `alias_needs_database`; the votes and share are reported as before and the new
  row `candidate` names the form. With a database (`-fasta`, `-recon_fasta`, `-recon_proteome` or
  `-alkylation_proteome`) whose placement call calls the same class, `alkylation_call` names it (`source
  tags+placement`). The vote counting is unchanged; Methylthio has no alias and still calls from the tags:
  PXD000001 (Characterize) Methylthio, 52 of 69 votes (0.754). The desktop app's Overview tile and Digest tab show
  "Candidate: Carbamidomethyl — needs a protein database to confirm" with a hint to run again with a FASTA or a
  shipped proteome. Report format 4 (unreleased) is amended, not bumped (doc/ALKYLATION-REPORT.md).
- **Taxonomy fetch: a destination whose fetch-named entry is a directory is refused.** `tools/fetch_taxonomy_index.py`
  replaced a destination folder holding only a fetch's names, so a directory named `tax_k7.taxdb` (or
  `MANIFEST.json`) passed and was deleted recursively once the new fetch was published. Every entry under a
  fetch's name must now be what a fetch writes (by `lstat`): a regular file, or for a pinned file a link to one;
  anything else refuses the fetch and is left intact.
- **Desktop app, Windows CI: the browser tests are required.** The export test that rewrites its source while it is
  read now asserts, on Windows, that the writer is refused (the read handle shares no write) and the unchanged
  export is committed, instead of panicking; a new required step runs the `browser::` tests and checks the two
  share-mode tests by name, so a failure there fails the job.
- **Alkylation report format 4: a vote that an alias reads as well needs evidence that tells the readings apart.** A C edge
  with the mass of two residues (C[Carbamidomethyl] = G + C, C[Propionamide] = A + C, C[Nethylmaleimide] ~ N + N)
  whose spectrum lost both middle peaks (in b and y, or in the peak selection) has nothing in the ladders to tell
  the readings apart; it counted for the reagent, so an unmodified GC peptide could vote Carbamidomethyl. Such a vote
  now counts only when the spectrum holds the C immonium ion of its form (133.043 for Carbamidomethyl), resolved from
  the ion of the reading it competes with, and, for a two-residue alias, none of the immonium ions of the two
  residues (76.022 for unmodified C, 30.034 for G) where the spectrum could hold them (its scan window, else its
  peaks' range), one of them at least inside it: the internal a-type ion of an unmodified GC/CG has the CAM
  immonium's m/z, 133.0430, so that ion alone confirms nothing. Otherwise the vote abstains (new row `alkt_form
  alias_unconfirmed`). The abstentions count in the share's denominator (`share` n and `voted`, whose description
  names them; the Overview tile lists them): 27 CAM and 45 Methylthio votes with 28 CAM ones abstaining are no
  call (Methylthio 0.45), not a Methylthio call at 0.625. On open Sage searches the CAM immonium ion is in 49-61% of
  CAM peptide spectra and 4-5% of spectra without C. `alk_run format` and `alkt_run format` are 4. Characterize
  command (`-extension 2`, fixed CAM, all spectra): PXD000001 Methylthio 52 of 69 votes (0.754) -> 52 of 69 (0.754;
  CAM 0, 11 abstained: its MS2 spectra start at 100 m/z, so no CAM vote against G + C can count). Measured with the
  first version of this rule (the immonium ion alone, abstentions outside the share), not again: PXD003531 no call,
  CAM 75 of 164 (0.457) -> 49 of 112 (0.438); PXD020401 no call, CAM 595 / NEM 549 of 1,263 -> 366 / 405 of 865. Both no calls are right: an
  open Sage search finds PXD003531's cysteines mixed (CAM 62%, free 23%, +58.005 14%) and PXD020401 blocked with
  N-ethylmaleimide before carbamidomethylation (NEM 2,418, CAM 1,777 residues) (doc/ALKYLATION-REPORT.md,
  "Independent evidence").
- **Glyco flag: HexNAc fragment ions count only with HexNAc 204.087.** 126.055, 138.055, 144.066, 168.066 and
  186.076 are fragments of the HexNAc oxonium ion; without 204.087 they flagged spectra as two species (most often
  126.055 + 144.066). Fewer rows are flagged (`n_oxonium` and `ions` list only the ions that count): PXD003531
  13,307 -> 12,533 of 27,345, PXD020401 13,164 -> 12,707 of 49,964, PXD000001 1 -> 0 of 6,103. The high counts on
  the first two are oxonium ions that are there (1-3 ppm, decoys 0.25 Th off match over 1,000 times less often): a
  TiO2 phospho enrichment co-enriches sialylated glycopeptides, phagosomes are rich in glycoproteins (README, Glyco
  flag).
- **Desktop app: Characterize a run reads all spectra and writes the alkylation report by default.** The workflow
  no longer samples 10% of the spectra (`subsample_fraction 0.1`): it tags every spectrum (Spectra to read: All
  spectra; a share is still offered), and the alkylation report (`-alkylation_out`, its call read off the tags, no
  database) is on, so the workflow writes five reports. On 10% too few cysteines voted for a call (PXD000001: 8
  votes, no call); on all spectra PXD000001 is called Methylthio (52 of 69 votes, share 0.754, report format 4),
  and the whole survey with species detection took 0.8 s there and 4.1 s on PXD003531 (27,345 MS2; alkylation no
  call, ambiguous: Carbamidomethyl 49 of 112 votes) on an Apple M4 Max with 8 threads. Characterize is the only
  workflow that offers the report, so the only one whose default changed. The Species workflow's notes no longer
  call 10% enough. The CLI is unchanged: its reports stay opt-in and it reads all spectra by default.
- **Building: the species detection index for local builds and the debug app, with no variable to set.**
  `tools/fetch_taxonomy_index.py` downloads the pinned release asset (`FASTag-taxonomy-k7.tar.gz` of the data release
  of the newest `data/taxonomy/manifests` entry, the one the release workflows embed) once into
  `~/.cache/fastag/<data release>/share-FASTag-taxonomy`, checks the tarball and every file against the manifest's
  sha256 and refuses what does not match; `--from` takes a tarball, an unpacked folder or the index file already on
  disk. Every `cmake --build` then stages it beside the built FASTag (`FASTAG_TAXONOMY_INDEX_AUTO`, on by default,
  looks in `FASTAG_TAXONOMY_CACHE_DIR`; a removed cache is unstaged again), and `FASTAG_TAXONOMY_INDEX_DIR` also
  takes the index file itself. A debug build of the desktop app gives a CLI without an index of its own that
  fetched index (`FASTAG_TAXONOMY_DIR`), and its Species panel and pre-run check report on the same folder;
  `gui/scripts/bundle-macos.sh` takes the index from the CLI's build tree or the cache too. The 1.1 GB index is
  never in git. `shipped_data_test` checks the new staging, the fetch script's checks, and that its pin is the
  workflows' `TAXDB_TAG` and `TAXDB_SHA256`.
- **Building: a taxonomy fetch is used only when it is complete.** `tools/fetch_taxonomy_index.py` now assembles the
  folder in a private temporary folder beside the cache (no predictable `.part` paths, nothing written through an
  existing link), takes each pinned regular file of the tarball exactly once (a link, a second copy, another name or
  a missing file refuses the tarball), checks the whole set and only then renames the folder into place, with the
  completion marker `.fastag-fetched` (the pinned manifest's sha256, each file's size and sha256) written last; a
  failed fetch leaves an earlier complete one as it was. `--check <folder>` tells whether a folder holds a complete
  fetch. CMake (`stage-data.cmake`, with the new `INDEX_MANIFESTS` beside `INDEX_SEARCH`), the debug desktop app
  and `gui/scripts/bundle-macos.sh` stage a fetched folder only when its marker names the manifest of these sources
  and every file has its pinned size; a cache fetched before the marker existed gets it on the next run of the
  script. On Windows (copy staging) an index file named under another name is copied again whenever another file
  is named, also one with an older time stamp (it kept the previous index); `file(COPY_FILE ... ONLY_IF_DIFFERENT)`
  leaves equal bytes alone. `shipped_data_test` tests the copy case of `--from <folder>` always and the link case
  only with the symlink privilege (Windows runners without it failed), and compares the fetch's default folder with
  the build's only when `FASTAG_TAXONOMY_CACHE_DIR` is the default. The fetch never deletes a folder of the user's: a
  `share-FASTag-taxonomy` at the destination holding anything but a fetch's own files is refused and left as it is
  (before, `--dest` replaced it with its contents). If the new folder cannot be put in place, or is not a complete
  fetch once there, the earlier one is put back. A `--from` source whose file resolves into the folder being replaced
  (a link in an import folder elsewhere pointing back into the cache) is copied, not linked, so the published index
  neither dangles nor points at itself, and links name the file itself, not a chain. A linked file is hashed again
  each time it is used (`--check`, CMake's `INDEX_SEARCH`, the debug desktop app), so a target changed after the
  fetch at the same size is no longer staged; copied files are checked by size as before. On Windows staging, an
  index file named under another name is compared byte for byte on every build (no time-stamp shortcut, which an
  in-place rewrite of the same size and second passed), and `cmake/stage-data.cmake` sets its policies itself
  (`cmake_minimum_required(VERSION 3.28)`), so `cmake -P` on CMake 3.28, the minimum, no longer stops at `IN_LIST`.
- **Release CI: the shipped taxonomy index is checked against the pinned manifest.** The app disk image (mounted),
  the CLI disk image (staged and, once notarized, mounted), the `.deb`, the AppImage (its taxonomy folder unpacked
  from the squashfs), the Windows app's resources, the Windows release zip (each entry hashed) and the installed
  Windows app (`windows_installed_check.ps1 -TaxonomyManifest`, default the newest manifest) now require each pinned
  file as a regular file with the manifest's size and sha256 (`tools/check_taxonomy_manifest.py --pinned`), where a
  truncated index passed the size or name checks before. The AppImage goes into the workflow artefact only when its
  best-effort build passed every check.
- **CLI: census `res_cover` folds each residue on its own.** With an unresolved orientation, `res_cover` folded each
  tag as a whole: two overlapping tags whose midpoints lay on either side of the centre folded in opposite
  directions and their shared residues counted twice (10 residues for tags covering 9). Each residue is now mirrored
  by its own midpoint, so it has one image in every tag that holds it, and `res_cover` is at least `max_len` (the
  longest tag, the other lower bound). Runs with every orientation known (`res_cover_exact` 1) are unchanged.
  A gap's residues no longer count: its mass was split evenly, a boundary no residue has, so an ungapped GWKA and an
  overlapping S(GW)K counted six residues for five. `res_cover` counts the residues each placed on its own, a
  spectrum whose tags have a gap gets `res_cover_exact` 0 (a lower bound, also with every orientation known), and
  `res_cover` is never below the longest tag (`max_len`). The Triage overview's caveat names both causes.
- **Desktop app: the check before a run follows the command it runs.** The inspector reads the values the run is
  sent (Mass-shift survey without a database sends the tags run only, and a mass-gap report without placements is not
  sent), so a missing `massgap_mods.tsv` no longer holds a tags-only run. A FASTag program whose `--helphelp` lacks
  `-recon_proteome` (an older `FASTAG_BIN`) is held before a shipped proteome is sent to it, with the fix "Use no
  shipped proteome". An engine without `-data_paths` no longer counts as reading `-alkylation_proteome auto` as the
  human proteome: how it reads auto is unknown (the CLI of 0dfac519 reads it database-free), so the check only warns
  and does not ask for `human.fasta.gz`.
- **Desktop app: feedback exports are built in request order, and the zip revealed is the export shown.** Each export
  request carries an increasing number; the store refuses one older than the export its zip holds, so a late request
  with the screenshot ticked can no longer overwrite the zip just built without it. Open issue draft reveals the zip
  only while it is that very export (else it says so). Each accepted export is a file of its own,
  `export-<n>/<id>.feedback.zip` in the report's folder (`<n>` the request's number), written once and never again:
  the path the file manager is handed names that export's bytes, and an export started after that check (a box
  changed while the handoff runs) removes it rather than writing other bytes under its name. The attachment keeps
  its name `<id>.feedback.zip`. The screenshot stays included by default.
- **Desktop app: Open with default app hands off a private copy.** The file is opened once for the identity check and
  the system opener gets a copy made from that handle, in a private folder of the app's cache (removed after a day),
  so a file swapped in at that path after the check is never opened; one rewritten while copied is refused. An
  identification file or hand-off file a run committed is now recorded with its identity in the run record
  (`openIdentities`), so Open works for an unchanged export reopened from History after the app restarted.
- **Desktop app: Spectrum navigation reads one file.** The table viewer keeps the handle it indexed a file from (on
  Unix; on Windows each read must find the same file) and checks it after every read: a TSV renamed over the path
  during ◀ ▶ is not read, and one rewritten in place is refused and indexed again, never new bytes at old offsets
  under the old snapshot. On Windows each read (and the index build) opens the file sharing read and delete but not
  write, for the whole read: a program still holding the file open for writing (whose last-write time Windows may
  not update until it closes) makes the read refuse it as changed, and no program can open it for writing while it
  is read; the CLI can still rename a new output over it. A table export checks its source again from the handle it
  read the rows from before it commits the file, so a source rewritten in place during the export (same size, on
  any platform) leaves no export behind.
- **Desktop app: scan links in reports opened on their own.** A Glyco, Mass shifts or spectra-per-shift report opened
  without its tags table now links its scans too: the Spectrum tab takes the spectra file and the tags from the run
  record of the report clicked (History), and asks for the input (Locate input…) when there is none.
- **Release CI: the species detection index is checked in every shipped desktop artefact, not only in the staged
  resources.** On a tag (and a full-payload dry run) the jobs now fail when `tax_k7.taxdb` is missing from the
  mounted macOS app disk image, the macOS CLI disk image, the Linux `.deb` (and so its tarball), the Linux
  AppImage's squashfs, the Windows app's staged resources, the Windows release zip and the installed Windows app
  (`windows_installed_check.ps1 -RequireTaxonomyIndex`).

- **CLI: `-data_paths` reports where FASTag reads its shipped data.** The new advanced flag prints one JSON line
  (`digest_dir`, `digest_from_env`, `digest_searched`, `alkylation_dir`, `proteomes`, `alkylation_auto` `none`) and
  exits 0, with the same lookup and environment as a run; needs no `-in` or `-out`, refused with `-stream`. The
  desktop app's check before a run now asks the engine through it instead of guessing from the program's path, and
  an engine whose `--helphelp` does not list it (before 1.16) is taken to read `-alkylation_proteome auto` as the
  shipped human proteome: the check then asks for `human.fasta.gz`, or says the report will use the human proteome,
  and Setup no longer promises the call from the tags alone for it. A `FASTAG_BIN` symlink is resolved to its target,
  and a debug build that finds FASTag on `PATH` uses its absolute path (it stored the bare name, so the check looked
  for data relative to the app's working folder).
- **Desktop app: the Spectrum tab's protein alignment is bound to the tags table the run wrote.** When a run ends with
  exit 0, the identity of its `-out` table (canonical path, device, inode, size, modification time) is recorded, in
  the session and in the run record (`tagsIdentity`). The alignment reads the run's database only for that very file:
  a tags table rewritten, copied or renamed onto the run's output path afterwards, a run that failed, was cancelled or
  is still going, and a record written before this change align nothing ("changed since the run wrote it", "was not
  written by a run of this app that finished").
- **Desktop app: Open with default app opens only what the app offers it for.** Open now takes an idXML, mzid or
  mzTab `-recon_id_out`, a `-fasta_out` FASTA or a `-search_config_out` (JSON or `.params`) that a run of this session
  committed (ended with exit 0) or that was dropped on the window, while it is still the same regular file (no
  symlink; same device, inode, size and modification time). A planned output of a run that did not finish, a record
  of an earlier session, a file replaced or symlinked at that path, and any other file type (for example `.command`)
  are refused ("not a file this app wrote or you opened"). Reveal is unchanged.
- **Desktop app: feedback shares only the export that matches the choices shown.** The screenshot and the
  diagnostics stay included by default; the privacy notice now says so (and that the log is included only when
  ticked), under notice version `fastag-feedback-privacy-2`. Changing what is included after Save builds the zip
  again and asks for the public-issue confirmation again; Open issue draft stays off until that zip is there, and
  after a failed build. A failed build no longer leaves the earlier zip (with a screenshot since unticked) in the
  report's folder, and an older build that finishes after a newer one is dropped.
- **Desktop app fixes:** ◀ ▶ in the Spectrum tab read the position and both neighbours from one snapshot of the
  tags table (a table rewritten by a rerun during the lookup no longer mixes two files or falls back to file
  order). The Digest tab's alkylation block counts a call from the tags as votes from tags, gives the tag call's
  held-out result (the placement call stays not validated), and shows the placement call and its reason beside
  it; the Overview keeps the placements' too-short-tags diagnosis and its Run again with extension when neither
  call is made. An identifications mzTab over the 128 MB viewer limit (or one that cannot be read) is listed with
  Open and Reveal. The QC page of an older report (no per-channel counts) shows each reporter channel's share
  without a made-up count.

- **CLI: the alkylation call checks its votes (`-alkylation_out` format 3, `-alkylation_tags_out` `alkt_run format`
  3).** Three changes to the call. (1) Conflicted votes count in the share's denominator: share = class votes /
  (binned + conflicted), the share row's `n` is that denominator and a new row `voted` (after `share`, in
  `alkylation_call`, `alkylation_placement_call` and `alkylation_tags_call`) gives it; a heavily conflicted run no
  longer gets a reagent call (10 CAM and 90 conflicts were share 1.0 and a CAM call, now 0.1 and `ambiguous`).
  (2) In ppm the twin guard (CAM and Carboxymethyl are 0.984 Da apart) applies per vote with the tagger's windows at
  the C edge's own m/z, no longer once per run at 1000 m/z: at 400 ppm C edges above 1230 m/z are set aside (they
  were counted), at 500 ppm edges below 984 m/z are counted (the run got `unresolved_forms`). New rows
  `alkt_run resolved_below_mz` and `alkt_form unresolved`; `unresolved_forms` now means no vote is left (in Da, as
  before, any twin). (3) Each voting C edge is checked against the spectrum for its aliases: a GC/CG or AC/CA whose
  middle peak was lost in one series (the peak is in the other, or at the complementary m/z), or an edge ending on a
  13C peak (the monoisotopic peak is beside it), no longer votes Carbamidomethyl, Propionamide or Carboxymethyl; such
  a vote is a conflict (`alkt_form alias_rejected`). On PXD000001 the call is unchanged: Methylthio, 52 of 69 votes
  with `-extension 2` (1 CAM vote now an alias conflict; format 4, above, gives the same share), no call at the defaults (8
  votes). The held-out result
  (40 of 57 runs called, 37 right) was measured without these checks.

- **Mass-shift survey without a FASTA of your own (feedback 422372a2).** New CLI option `-recon_proteome
  <human|mouse|yeast|ecoli>`: the shipped UniProt reference proteome is the database of `-recon_out` (and of
  `-delta_out`, `-massgap_out`, `-recon_id_out`) when `-recon_fasta` is not given; it is used before `-fasta`, and
  `-alkylation_out` checks its call on its placements. It is ignored with a hand-off (`-shortlist_out`, `-fasta_out`,
  `-search_config_out` need a FASTA file). The desktop app's check before a run blocks Run when the chosen proteome is
  not among the engine's shipped data (`-data_paths`), with the fix "Use no shipped proteome".
  In the GUI, Mass-shift survey no longer blocks Run with "Still missing: Protein database". Inputs offers your
  FASTA or a shipped proteome, with the organism a species report of the same file names. Without a database
  the run writes the tags table only: the shift reports are off, marked "needs a protein database", and the plan
  says so. Every shift report needs a database, the mass-gap report included: its gaps are those of the
  placements. On PXD003531 (human, Q Exactive) with `-recon_proteome human -extension 3`, 10,309 of 27,223
  tagged MS2 place; the top mass-gap peak is Phospho (79.975 Da, 551 spectra).

- **GUI: a scan opens its spectrum in every table.** In Glyco, Triage and Mass shifts (placements, identifications,
  spectra per mass shift), the scan has the spectrum icon, as in Tags: a click on it, or Enter on its row, opens the
  Spectrum tab at that spectrum; ◀ ▶ then walk the tagged spectra in file order. Where no spectrum can be shown (a
  FASTag without `-dump_spectrum`, or a report opened without its tags table), the scan is plain text and its
  tooltip says why.

- **GUI: Overview tiles open their tab.** A click on an Overview tile, or Enter on its label, opens the tab
  with its detail, at its section where there is one: Protease, Label and Alkylation open Digest at their section,
  Top genus opens Species, Glyco opens Glyco, the QC tiles open QC, the Triage tiles open Triage, the mass-shift
  tiles open Mass shifts. Focus moves to the heading that opens. A linked tile shows a chevron and a pointer; a
  tile with no tab, or one that only offers to add its report, is no link. On the Run QC page, MS2 spectra and
  Isobaric kit move to the Spectra and Reporter ions sections.

- **CLI: the alkylation call needs no protein database (`-alkylation_out` format 2).** `-alkylation_out` now
  reads the cysteine forms in the tags (unmodified, Carbamidomethyl, Propionamide, Nethylmaleimide, Methylthio,
  Carboxymethyl; the method of `-alkylation_tags_out`) and calls the reagent, or says `no_call` with the reason and
  the counts. **`-alkylation_proteome auto` (the default) no longer means the shipped human proteome**: it means
  `-recon_fasta` or `-fasta` when given, else no database. A named proteome (`human`, `mouse`, `yeast`, `ecoli`), a
  FASTA file, `-recon_fasta` or `-fasta` adds the 1.12 placement call as a check: the report's call takes the one
  that calls, or both when they agree, and says `no_call` `disagree` when they differ. Before, a run without a
  database placed on the human proteome, needed tags of 8 residues and stopped with exit code 6 without the shipped
  file. The C forms are checked against the run's residues (fixed and variable modifications included): a C form
  that one step of another mass reads (`alkt_form twin.<form>`, new) gives `no_call` `unresolved_forms`; two-step
  readings such as C + G = C[Carbamidomethyl] stay listed under `alias.<form>`. Report: `alk_run format` 2 with
  `method`; `alk_cys` and `alkylation_placement_call` only with a database; the tag sections `alkt_run`, `alkt_form`,
  `alkylation_tags_call` inside; `alkylation_call` gains `source` (doc/ALKYLATION-REPORT.md). `-alkylation_tags_out`
  is `alkt_run format` 2 (the twin rows; aliases over the run's alphabet). `-alkylation_window` is read only with a
  database. On PXD000001 (no database, `-extension 2`) the call is Methylthio, 52 of 69 votes (also with format
  4). The GUI's Characterize task runs the alkylation report without any proteome: the check before the run no
  longer asks for the human proteome, Extension is not raised, and the Overview tile names the votes.

- **Shipped data found from a build tree, and a missing file named before the run.** The build links `data/digest`,
  `data/alkylation` and `data/taxonomy` beside the built FASTag (`share-FASTag-*`; copied on Windows;
  `-DFASTAG_STAGE_DATA_IN_BUILD=OFF` to turn it off), so a build-tree FASTag runs the mass-gap, digest and
  alkylation reports and the hand-off without `FASTAG_DIGEST_DIR`. When a file is missing, the error names the
  option, the file, every folder searched and the fixes, on one line (exit 6, before any output). A
  `FASTAG_DIGEST_DIR` or `FASTAG_ALKYLATION_DIR` that names no folder now finds nothing and is said so, instead of
  being ignored. The desktop app passes its bundled digest and alkylation folders to the CLI, and its check before
  the run blocks the Mass-shift survey, Characterize a run or Database reduction when their file is missing, with the
  reason and a fix ("Run without the mass-gap report"). The build tree restages `data/` on every build (target
  `fastag_stage_data`), so an edit to `data/` alone and a deleted `share-FASTag-*` folder are restored; a Windows copy
  follows `data/` exactly (changed files copied again, deleted ones removed). A staged folder carries
  `.fastag-staged`, listing what the build put there, and only that is ever replaced or removed; a folder without it
  is the user's and is left alone in both modes (a Windows build tree copy-staged before this change has no marker:
  delete its `share-FASTag-*` folders once to restage them).
- **Every shipped data file checked in every layout, and the k-mer index in a build tree.** A new test
  (`shipped_data_test`) reads from the sources each data file the CLI opens (protease models, calibration,
  mass-gap modifications, proteomes and their manifest, taxonomy dumps, `species_call.tsv`, the index) and fails
  when one is missing from `data/`, the `cmake --install` tree, the build tree, a release archive or desktop app,
  or the local macOS app bundle. `-DFASTAG_TAXONOMY_INDEX_DIR=<folder with tax_k7.taxdb>` puts the index beside a
  build-tree FASTag, so `-species` runs there too. `gui/scripts/bundle-macos.sh` falls back to `data/taxonomy`,
  adds `species_call.tsv` beside an index folder, and stops when a file is missing. A debug build of the app gives
  a `FASTAG_BIN` CLI with no data beside it the source tree's `data/` folders, so the Mass-shift survey,
  Characterize a run and Database reduction no longer stop with exit 6 there.
- **GUI: no red error for the placements as identifications.** The app names this product `.recon_id.mzTab`,
  the form Mass shifts shows (as the "Identifications (mzTab)" table); before, it named it `.idXML` and then
  could not show its own file. An idXML or mzid file, named so by the user, kept by a preset or dropped on the
  window, is listed under Mass shifts with **Reveal** and **Open with default app**, not as an error. The
  Shortlist tab's reduced FASTA and engine configuration use the same row, with Open added.
- **GUI: the Feedback form no longer blocks the window.** It is a floating panel docked at the bottom right, with no
  dimmed background: the app behind it stays usable (scroll, switch tabs, open another spectrum) and the form keeps
  its text. Drag the title bar to move it (keyboard: arrow keys on Move, or Alt+arrow keys on the title bar), drag
  the corner to resize it (or its arrow keys), collapse it to its title bar; the place is kept for the session.
  Esc closes it only from inside the panel; F6 goes between the panel and the app. **Retake screenshot** hides the
  panel and captures the window again, with the view and settings of that moment. The mark-up editor opens in the
  same panel, wider, and moves and resizes the same way.
- **GUI: an overview at the top of Results > Triage.** Tiles for the MS2 spectra, the processed ones, the share
  with a strong tag (best E-value at or below the Triage E-value, the headline), the tagged share (not a quality
  call) and, with identifications, the identified share. Three charts with a Bins view each: the peptide length the
  precursor implies (averagine) by charge with the tag lengths on top, tags reported per spectrum by peaks with the
  `-max_tags` cap, and coverage by estimated length (from `max_len` and `res_cover` of census 2; on an older census
  from `best_len` and the `tag_cover` m/z span, marked approximate). It counts every row, whatever the table's
  filter, and can be collapsed.
- **GUI: a database hit names its protein.** With a filter database the app runs FASTag with `-fasta_proteins 3`
  (unless the option is given). The Database hit cell of the Tags table and of the Spectrum tab's tags table shows
  the first protein as accession/gene@range (`P0A6F5/groL@123–131`) and "+n more", in place of "In database"; the
  tooltip lists every protein named. The columns Proteins (position), Gene and Proteins (n) are under Columns.
  -fasta_proteins is passed only when the resolved FASTag CLI lists it (FASTAG_BIN with an older CLI): the run, the
  Setup Copy command and History give that CLI the same command line without it, and its tables have no protein
  columns.
- **GUI: the tags of a spectrum aligned on their protein.** In the Spectrum tab, the tags that occur in one protein
  only are drawn under that protein's residues, one block per protein (most tags first), reversed matches marked,
  each letter on its own residues also when a tag letter stands for a same-mass residue pair (or a letter pair for
  one residue), those residues underlined, and the peptide a cut after K or R gives shaded. Which letters stand for
  which pairs follows the run's own `-fixed_modifications` and `-isobaric_tolerance`, derived as the CLI derives its
  isobaric rules (with Dimethyl (K) fixed, K stands for GV; at tolerance 0, for nothing); where the run's rules give
  no reading, or a fixed modification's mass is not known to the app, the tag's residues are only marked as a span,
  with a note, rather than drawn one letter per residue. The residues
  are read from the run's `-fasta` (or `-entrapment_fasta` for entrapment matches, marked as known false): only the
  database of the run that wrote the tags, and only while it is the same file that run read (the same file, size
  and modification time; a file replaced at that path, or a symlink pointed elsewhere, shows no alignment). Each
  database is indexed once, in bounded memory also for long lines or very large files, so a protein is a seek and a
  short read. Tags in several proteins are named, not aligned, and so is a protein whose identifier the database
  gives to more than one entry (the run's positions may be of any of them): its positions are listed, with a note.
- **GUI: Run QC shows the isobaric kit call and the reporter channels.** The Isobaric kit tile of the QC page shows
  the one kit of `qc_version` 3 (`TMT 6-plex`), or "Ambiguous: A or B" when only the reporter channels decide, or, as a
  warning, "Conflict: TMT label, reporters fit TMTpro 18-plex" when the label mass and the channels disagree, in place
  of the list of compatible kits; the Reporter ions section repeats it with how it was decided. The Table view of the
  channel chart gives, per channel, its m/z and the MS2 that show it; channels the report does not call seen are
  dimmed, in the chart and in the table. The batch summary uses the same call; a conflict, or a kit
  value the app does not know, is no call and never counts towards or against the kit majority. Older reports still show
  the compatible kits.
- **GUI: a short, graphical Run QC page.** Results > QC opens on five tiles (MS2 spectra, tag yield, instrument
  with its serial number and start time, isobaric kit, redundancy) and small charts: spectra per MS level by analyzer,
  precursor charges, resolution by m/z band (measured points, a stated value as a dashed line), which MS2 can show
  reporter ions, and how often each reporter channel is seen (a line at the 20% threshold). Each chart has a tooltip,
  keyboard steps and a Table view; the channel table is the Table view of the channel chart. Every other value of the
  report is under one closed **All values**, with a filter and the empty rows on request, in place of the long list
  of numbers. Older QC reports (`qc_version` 1 and 2) get the same page.
- **GUI: Edit menu on Windows and Linux.** Cut, Copy, Paste and Select All, as on macOS, for every text field. On
  Linux a click on them now acts, on X11 and Wayland: they run WebKitGTK's own editing command in the window (the
  platform items only sent the keys through libxdo, which the app does not ship, so a click did nothing). Their
  shortcuts are the window's own, as before, and are not shown in the Linux menu.
- **CLI: Run QC names one isobaric kit, and counts each reporter channel (`qc_version` 3).** `-qc_out` gains
  `reporter_kit`, `reporter_kit_candidates`, `reporter_family_evidence`, `reporter_label_delta` and, per channel,
  `reporter_channel_<label>` with its `_share`, after `reporter_compatible_kits`. The label mass on the tag ends (the
  `-label_out` label call; the tag ends are now also counted for `-qc_out`) decides TMT (229.162932 Da) or TMTpro
  (304.207146 Da), and the kit is the smallest one of that label that holds every observed channel; larger kits with
  unseen channels and kits of the other label are not named. TMT 6-plex is recognised in both reagent
  generations: the current 126/127N/128C/129N/130C/131 and the original 126/127C/128C/129C/130C/131 (Dayon et al.
  2008, MSnbase TMT6). So `reporter_tmt6plex` is now `present` for runs with the original reagent, and
  `reporter_compatible_kits` lists `tmt6plex` first. The PXD000001 run used the original reagent. It was "compatible"
  with `tmt10plex,tmt11plex,tmt16plex,tmt18plex` and is now `tmt6plex` (TMT label on 2251 tag ends); without the
  original pattern it would have been called `tmt10plex`. Without a label decision (Da tolerance, too few tags) the
  smallest kit per label is listed, `reporters_only`. When one label passes but none of its kits holds the observed
  channels (TMT label, 134N seen), no kit is called: `reporter_kit` is `conflict`, `reporter_family_evidence` is
  `label_conflict` with the label's tag ends, `reporter_label_delta` the label mass, and `reporter_kit_candidates`
  the kits the channels allow. The channel rows count
  the assessable MS2 with the reporter above the noise threshold (3x the median peak, 20 ppm); every channel of the
  family is listed, unused ones with 0. `reporter_compatible_kits` and every other row are unchanged; the tag output
  is unchanged. `-digest_window` is now also read for `-qc_out`.
- **CLI: census format 3, `res_cover` no longer counts complementary b and y reads twice.** Format 2 placed every
  tag as a y (or z•) read, so a b ladder and a y ladder over the same residues landed at mirror positions and
  `res_cover` could exceed the peptide length (PXD000001: 1705 of 5594 spectra above (M − H2O)/110). Now a tag
  that matches `-fasta` (or `-entrapment_fasta`) in one orientation only is placed by it, a reverse-only match as a
  b (or c) read; any other tag (no `-fasta`, or a match both ways) is folded onto the lower half of the peptide, so
  the two reads of a stretch count once and `res_cover` is a lower bound. When any tag of a spectrum is folded, every
  tag of it is folded (the placed ones after their placement), so a placed read and a folded read of the same
  residues count once too (with `-fasta` and `-extension 4` on PXD000001 this lowers `res_cover` in 207 of the 277
  folded spectra, by 883 residues in all, raises it by 1 or 2 in 7, and the folded spectra above the length estimate fall from 24 to 9; spectra with every
  orientation known are unchanged). A new column `res_cover_exact` after
  `res_cover` is 1 when every reported tag of the spectrum was placed by its orientation and 0 when `res_cover` is
  the folded lower bound; `census_version` is 3. On PXD000001 without `-fasta`, 77 spectra remain above the length
  estimate. Readers that take columns by name are unaffected; `best_ion_series` and the later columns move one
  to the right. The GUI's Triage overview marks the cover "approximate: orientation unresolved (folded, lower
  bound)" for such spectra, and a format 2 census as placed by y reads only.
- **GUI: the Triage overview reads the seed lengths from the census summary.** A census opened on its own (no
  parameters of an app run) from `-tag_lengths 3 4 -max_tags 7` showed the cap as 7; the summary's
  `run/tag_length` (`3,4`) now gives the number of lengths, so the cap is 14, and a multi-length run never takes
  a single tag length from the parameters.
- **CLI: census format 2, longest tag and residue cover.** `-census` writes two new columns after `tag_cover`:
  `max_len`, the longest reported tag (differs from `best_len` under `-tag_lengths` or `-extension`), and `res_cover`,
  the residues the reported tags cover together, with each tag placed through the precursor mass of the selected
  hypothesis as the tag TSV writes it (a stretch read on b and y ions counts twice). The census summary gains the run
  row `max_tags` (the cap of `n_found` and `n_reported`) and `census_version` is 2. Readers that take columns by name
  are unaffected; `best_ion_series`, the `pre_*` columns, `ident_score`, `identified` and `triage` stay after them.
  Every other output is unchanged.
- **CLI: `-fasta_proteins <n>`, the proteins and positions of a database hit.** With `-fasta`, three new last
  columns (before `q_db`): `db_proteins`, the first n proteins the tag occurs in as `identifier@start-end` (1-based,
  `;`-separated), `db_genes`, their `GN=` values (`-` without one), and `db_protein_count`, all proteins. Only
  occurrences in the orientation of `fasta_hit` count; targets come before decoys, each in database order;
  `efwd`/`erev` rows name entrapment proteins. Off by default (0), so `-out` is unchanged without it; refused without
  `-fasta`. Uses a suffix-array index over the database (about 6.5 bytes per residue), the `-recon_out` one when that
  reads the same `-fasta`. A protein is named by its identifier only, so a `-fasta` (or `-entrapment_fasta`) whose
  entries repeat an identifier gets one warning with their count and the first one.
- **CLI: subsumed tags are left out of `-out` (`-subsume_tags`, on by default).** A tag whose path peaks are a
  contiguous run of another tag's of the same spectrum, on which that tag reads exactly its residues (same
  fragment charge, ion series and precursor hypothesis), is no longer written when that tag is at least as
  significant (E-value <= its own; a longer tag with a worse E-value keeps the shorter one); of two copies of one tag
  the lower E-value stays. It happens under several `-tag_lengths` or with `-extension`; at one seed length without
  extension no row changes. On PXD003531 at `-tag_lengths 3 4 5` it drops 41% of the rows, and 1.3% of the PSM
  spectra lose their only correct tag (3.2% if every contained tag were dropped); held out on PXD020401, 45% of
  the rows and 0.85%. Only `-out` and the counts of its rows change: the digest, label, alkylation, census tag statistics,
  placements, mass-shift and QC reports and the `-species` evidence count every tag as before, and a target tag is
  never left out for a longer entrapment-only one. The run summary prints `Subsumed tags dropped: n`;
  `-subsume_tags off` writes every tag. Also under `-stream`.
- **CLI: `-terminus`, the series of a terminally anchored tag.** Two new last columns, `series` and `terminus`: each
  tag is read as written (y, or z under c/z) and reversed (b, or c), each reading's flanks tested for a peptide
  terminus (at it, or one residue away, such as a low peak that is y1 of a C-terminal K); `terminus` lists every
  token found (`C+K`, `N`, `N+M[Oxidation],C`; `y:…;b:…` when both readings have some, `-` when neither has).
  `series` is the one reading anchored through a kind that held when measured at 20 ppm (any N-side token, the C
  terminus, y1 of a C-terminal K or R, a C-terminal set holding K or R such as `C+[KQ]`; not a lone K or R from the
  precursor, b(n-1), nor another C-terminal residue): 99.8% right on PXD003531 and 99.9% on PXD020401. Above 25 ppm
  or 0.02 Da, and on c/z rows (c/z anchors were not measured), `series` is `-`; `terminus` still lists the tokens.
  Off by default; not with `-stream`.

- **GUI: b or y, judged on the peaks.** A tag does not say whether it was read from b or y ions, and the
  Spectrum tab used to call the ladder walked from nterm_mass "b" and the one from cterm_mass "y", which was wrong for
  about a quarter to half of correct tags and showed their sequence reversed. It now judges the series on the peaks
  (a ions beside b ions, a ions beside the complement, a tryptic C-terminal K/R; the database peptide when the run
  placed the tags), shows the tag N→C under that series, marks likely calls with ? and says "b or y?" when the
  spectrum does not tell; a ladder and its complement are opposite series.
- **GUI: a terminal anchor settles the series.** Each ladder is also read both ways against the peptide termini, as
  `-terminus` does: when exactly one reading reaches a terminus through a kind that held when measured at 20 ppm on
  two data sets (at a terminus, one residue from the N terminus, y1 of a C-terminal K or R, a C-terminal set holding
  K or R: over 99% right), an open call takes that series, sure; an a-ion call it agrees with becomes sure, one it
  contradicts becomes "b or y?" with both reasons in the tooltip. The GUI's terminal-anchor decision, before the a
  ions and the database peptide are weighed, is the `series` column of `-terminus` on every b/y row (parity test on
  PXD003531); the call the tab shows also weighs those two and can differ from it. A c/z ladder's anchor gives at most "likely" (no c/z data were measured). None is used above
  25 ppm or 0.02 Da. The terminus of the shown ladder is marked beside the
  tag and on the plot. The database peptide still outranks both.
- **GUI: the Spectrum tab shows one view of the chosen tag.** The tags table of the spectrum's `-out` rows, the b and y
  ladders on their own lines, the peptide ruler, the error strip and the ladder line. Tags whose ions all lie in a longer tag are
  no longer in new runs' tables (`-subsume_tags`); the Help says so.
- **GUI: "b or y?" (and "c or z?").** An open series call is labelled with a question mark in the tags table, the
  ladder line, the plot and Help. The Tag columns and files group offers `-terminus` (Series and
  terminus columns) and `-subsume_tags` (Drop tags inside longer tags).

- **GUI: Tags table.** Each row has a spectrum icon that opens it in the Spectrum tab. Length, Extended, Gapped and
  Residue conf. are not shown until ticked under Columns…; Min. conf. and Mean conf. stay.

- **GUI: the start page has no Last run block.** Continue last run, Presets and Open earlier results… sit at the right of the step 1 heading; a finished run opens in Results, and History lists every run with its status.
- **GUI: the task Export tags is now called Generate tags.**
- **GUI: Setup is a task-first wizard.** Setup asks one thing at a time in four steps, **Task**, **Inputs**,
  **Settings** and **Outputs & run**, instead of five cards on one page. Step 1 shows the seven tasks as tiles in three
  groups, each with the question it answers; the selected tile explains what you get, what you need, when to use it and
  when not, and Continue chooses it. FASTag says up front that it reads tags and does not identify proteins with FDR
  control. The task decides what Inputs asks for: a protein FASTA only for Mass-shift survey and Database reduction,
  optional inputs (Filter database, taxonomy, background proteins, identifications) one click away with their effect,
  and the instrument and fixed modifications as "About these spectra". Changing the task keeps the input files it uses
  and the instrument you chose and says what it kept and dropped, with Undo. Outputs & run shows the command line. An
  input file that is not on disk is named and blocks Run. Every option stays reachable (Advanced, the parameter search);
  presets, last-used (now **Continue last run**), batch runs and the command preview are kept. No CLI default changed.
- **GUI: in-app Feedback.** A **Feedback** button in the top bar (also Help › Send Feedback…, Cmd/Ctrl+Shift+F)
  takes a screenshot of the window (the webview's own snapshot: WKWebView, WebView2, WebKitGTK; no screen-recording
  permission), records the app and engine versions, the system, the view and the settings as typed values (paths only as
  role and extension), and opens a form with a mark-up editor (boxes, arrows, pen, labels, redactions, keyboard-operable).
  **Save** keeps the report on this computer only (`<app data>/feedback/`, 180 days); sharing is a separate, reviewed
  step that writes `<id>.feedback.zip` and opens a prefilled GitHub issue form. The screenshot is included for sharing by
  default when there is one (untick it to leave it out); the log is off.
- **GUI: tag ladders tied to their peaks** ([#127](https://github.com/okohlbacher/FASTag/issues/127)). In the Spectrum
  tab each residue of the tag now spans the two peaks whose mass difference it is, with a dashed line from the tag line
  down to each of those peaks. The b (or c) and y (or z) ladders get separate lines, labelled and in different colours,
  whenever both lie on the peaks; before, only one ladder was drawn.
- **GUI: ◀ prev and next ▶ in the Spectrum tab work again, in the Tags table's order.** After a normal run both
  buttons stayed disabled: the panel asked where the spectrum sat in a per-spectrum view that nothing had built, and
  the backend answers only for built views. They now step to the previous or next spectrum in the Tags table's order
  as it was sorted and filtered when the spectrum was opened (each tagged spectrum in file order when opened from
  Triage), opening it on its first row in that order, wait for the E-value order when it is still being built, and
  show where the spectrum is ("tag 12 of 340"). Alt+← and Alt+→, Page Up and Page Down do the same. An E-value
  order still being built after the wait, or a lookup that fails, now says so on the buttons (with **Try again**)
  instead of quietly walking file order or calling the spectrum the last one; only a spectrum that is not in the
  table's filtered view is walked in file order, and the tooltips say so.
- **GUI: Spectrum plot labels.** The left margin fits the widest label, so "b or y?" is no longer cut to "or y?".
  A position with no peak is marked on every ladder line drawn, not only the chosen one. Hovering or focusing a
  residue shows its two peaks and their drop lines, with both m/z values and the step's error in its tooltip.

## 1.15.7 (2026-11-21)

Ion-trap spectra in mzML files written by OpenMS now get the ion-trap tolerance, and the GUI Spectrum panel shows the peaks their tags come from.

- **Ion-trap spectra in mzML with userParam filter strings.** OpenMS writes the Thermo filter string as a spectrum
  `userParam`; the fast mzML reader read only the `cvParam` (MS:1000512), so `-tolerance_by_analyzer` tagged such ion-trap
  MS2 at `-fragment_tolerance`. They now get `-fragment_tolerance_itms`, as OpenMS's own reader would class them. The
  bundled E. coli example is such a file: its 139 MS2 are ion trap and are now tagged at 0.5 Da
  (`-tolerance_by_analyzer off` gives the 1.15.6 tags).
- **GUI Spectrum panel:** an ion-trap MS2 is shown with the peaks prepared at its analyzer's tolerance, the ones its tags
  come from (`-dump_spectrum` ignored `-tolerance_by_analyzer`).

## 1.15.6 (2026-11-21)

The desktop app's Setup is reorganised around the analysis workflows, and `-tolerance_by_analyzer` now also applies to mzPeak input. The CLI's tags are unchanged for mzML, MGF, Thermo and Bruker input.

- **GUI: workflow-based Setup.** Pick a workflow (Export tags, Run QC, Mass-shift survey, Species, Database reduction,
  Identifiability triage, Characterize a run); Setup then shows only the inputs, outputs and settings that workflow needs,
  with the rest under Advanced and help on every field. Two GUI defaults differ from the CLI and say so where they are
  shown: Export tags starts at Extension 3 (at 0 every tag has 3 residues and the read export is empty), and Database
  reduction uses the shortlist recipe. The GUI also opens Thermo .raw and timsTOF .d / .d.zip, exports triage
  candidates, and refuses an output that would overwrite an input. Reviewed in 15 rounds by other models and by hand
  (doc/GUI-REVIEW-2026-11-20.md).
- **`-tolerance_by_analyzer` with mzPeak input.** An mzPeak archive (read in one pass) now draws the
  ion-trap probe the mzML reader draws, in a pass of its own before tagging, so its ion-trap spectra get
  the ion-trap tolerance and the same measured complement window: the tags equal those of the run read
  as mzML. The analyzer comes from the archive's filter strings, which OpenMS keeps in mzPeak only with
  OpenMS/OpenMS#10955; an archive without them (OpenMS at FASTag's current pin) finds no ion-trap
  spectra and keeps its 1.15.5 tags. The pass reads the archive once more (2.2 s on a 47,692-spectrum
  ion-trap run).

## 1.15.5 (2026-11-20)

Ion-trap MS2 spectra are now tagged at their own tolerance (`-tolerance_by_analyzer`, default on; held-out PASS), and combined mass shifts such as Oxidation+Acetyl on a protein N-terminal Met are named. Orbitrap-only runs give the same tags as 1.15.4.

- **Tolerance per MS2 analyzer (`-tolerance_by_analyzer`, default on; PREREG-lowres-defaults change B).**
  Each MS2 spectrum is tagged with the tolerance of its analyzer: ion-trap (ITMS) spectra at
  `-fragment_tolerance_itms` (0.5 Da) with a complement window measured on the run's ion-trap spectra,
  Orbitrap, FT-ICR and TOF spectra at `-fragment_tolerance` as before. Ion-trap MS2 read at the 20 ppm
  default gave about 10 % correct rank-1 tags (CPTAC colon development data) against 54 % at 0.5 Da.
  Only the tags change; placement, mass-shift and other reports keep `-fragment_tolerance`. Not under
  `-stream` or with mzPeak input. `off` restores 1.15.4 exactly; an Orbitrap-only run gives the same tags either way.
- **Complement window `auto` under a Da fragment tolerance (change A).** With
  `-fragment_tolerance_unit Da` and no complement option given, the window is measured on the run
  instead of the fixed 0.02 Da (not under `-stream` or with mzPeak input).
- **Held-out test: PASS** (PREREG-lowres-defaults, frozen 2026-11-20, scored once): 61 runs from 4 PRIDE data sets (PXD000865 sub-projects and three new projects)
  (35 ion trap, 16 mixed, 10 Orbitrap). Correct rank-1 tags on ion-trap spectra rise from 0.070 to 0.431. The new
  defaults equal the best manual setting (+0.003, CI 0.000 to +0.019) and beat the best single global setting on
  mixed runs (+0.049, CI +0.015 to +0.088). Orbitrap tags are byte-identical (10 of 10). Change A alone: +0.064.
  The cost is the wider tolerance: 6.7 ms against 0.38 ms CPU per ion-trap MS2.
- **Combined mass-shift names.** `-delta_out`'s `unimod` column now names a two-modification reading
  first when it fits the row's most-supported localized site and the best single Unimod name does not
  explain that site's residue. +58.005 on a protein N-terminal Met was named only
  `Carboxymethyl@N-term`; it now reads `Oxidation+Acetyl@…` (sites M and Protein N-term) before `Carboxymethyl@N-term`
  (seen in the PXD040281 FFPE survey). The `isobars` column, which already listed both, and rows
  with a residue-specific best name (e.g. Dimethyl@K) are unchanged.

## 1.15.4 (2026-11-20)

Shortlist runs now use the tested shortlist recipe by default (`-shortlist_defaults plain` restores 1.15.3), and metaproteomes get a held-out-tested recommendation (`-shortlist_max_evalue 100`). Runs without a shortlist output are unchanged.

- **The shortlist recipe is the default of every tryptic shortlist run.**
  With `-shortlist_out`, `-fasta_out` or `-search_config_out` and
  `-shortlist_protease trypsin` (the default), every option the user does not
  give takes the value of doc/SHORTLIST.md's recipe: `-tag_length 4
  -extension 6 -shortlist_gapped -shortlist_max_evalue 10
  -shortlist_min_spectra 1 -recon_min_length 6 -recon_missed_cleavages 2`.
  Before, only `-search_engine msfragger` took four of these. At the tagging
  defaults (`-tag_length 3`, no extension) no tag reaches the reconciliation
  length a real database derives (8 for 94k proteins, 9 for 870k), so
  `-fasta_out` on a metaproteome database came out empty (exit 13). The log
  line `Shortlist recipe defaults (...)` and the shortlist header name the
  values applied; an option given on the command line or in an INI wins.
  `-shortlist_defaults plain` restores the 1.15.3 defaults.
- **Metaproteomes: `-shortlist_max_evalue 100`** with the recipe default. Held-out test on
  PXD045390 (28 runs, three matrices): 96 % of the full-search peptides kept (lower 95 % bound 0.954),
  every spiked organism >= 0.94, with 23 % of an 870k-protein database. The reduced search's FDR is
  optimistic (more entrapment hits); see doc/SHORTLIST.md.
  Runs without a shortlist output are unchanged. The recipe passed the
  second MSFragger held-out test and failed the third, so it is a working
  default, not a validated claim.

## 1.15.3 (2026-11-19)

Reads SCIEX MS Data Converter mzML (before: every spectrum read as MS1), adds instrument model, serial number and start time to the run QC report, and lets `-census_ids` take identification files without q-values (`-census_ids_accept`). Default tag output on files that do not use mzML parameter groups is unchanged from 1.15.2.

- **SCIEX MS Data Converter mzML is read (bug fix).** The mzML reader now
  resolves `referenceableParamGroupRef`s for the MS level, retention time,
  scan windows, ion mobility, isolation window and selected ion (m/z, charge,
  intensity), as OpenMS's `MzMLFile` does; an element's own cvParam still
  wins. SCIEX MS Data Converter keeps the MS level only in such groups, so
  before every spectrum of its mzML read as MS1: 0 MS2, empty outputs, exit
  code 0. Files that state these fields in the elements themselves read as
  before (tags byte-identical on the gate runs). On the 48 PXD079630 runs the
  MS2 count now equals an independent count, and the tags equal those of the
  OpenMS FileConverter rewrite of each run.
- **No silent success without MS2.** A run with spectra of which some are MS2
  or carry a precursor, but none can be tagged, now ends with exit code 13
  (UNEXPECTED_RESULT) and an error after its (empty) outputs are written. An
  MS1-only run (no MS2 level, no precursor) warns and exits with 0.
- **Index offsets in whitespace.** An mzML index whose offsets point into the
  whitespace just before each `<spectrum` by varying amounts (SCIEX MS Data
  Converter: 10 bytes for the first spectrum, 9 for the others, CRLF) is used
  as written instead of being rescanned with the "no index, or one that no
  longer matches" warning. An offset that points past a tag's start is still
  refused.
- **`-census_ids_accept <qvalue|threshold|all>`** (default `qvalue`, output
  unchanged): identification files without q-values can mark spectra
  identified by the file's own threshold (mzid `passThreshold`, read through
  OpenMS as the hit meta value `pass_threshold`) or by any target hit, e.g. a
  Mascot mzid without decoys. No FDR is estimated; the summary row
  `ids_accept` names the rule. Decoys are ignored; `-census_ids_exact` still
  refuses hits without a target/decoy annotation.
- **`-census_ids` references from spectrum titles.** When an identification's
  reference is empty or `index=<n>` (a search on an MGF) and its spectrum
  title holds `NativeID:"<id>"` (msconvert, Mascot), the native id is used;
  counted in the summary row `id_ref_title`. Such files matched no spectrum
  before.
- **Run QC report (`-qc_out`): instrument and acquisition rows.** Three new
  rows after `qc_version`: `instrument_model`, `instrument_serial_number` and
  `start_timestamp`, read from the input's run metadata through OpenMS
  (mzML header, Thermo `.raw`, Bruker `.d`, mzPeak); `n/a` with the reason
  when the input does not state a field (MGF states none). Requested for
  large-scale QC across runs. `qc_version` is now 2. The tag output is
  unchanged.

## 1.15.2 (2026-11-19)

Four experimental, opt-in features: vendor input (Thermo `.raw`, Bruker
timsTOF `.d`), the mass-shift survey's site, name and evidence columns, a run
QC report (`-qc_out`) and a census identifiability score (`-census_score`).
With default options the tag output is unchanged from 1.15.1 (byte-identical
on the E. coli example and on a PXD045734 development run). `-recon_out`'s
`delta_interp` changes (the ppm fix and the substitution tolerance below), and
so do `-delta_out`'s rows (`-delta_group`).

What was and was not validated:

- **Mass-shift survey: the held-out test FAILED.** The preregistered blind
  test on 171 held-out PXD045734 runs (`acceptance/1.16/RESULT-dha.md`,
  shipped with this release) failed criterion G1 (shift precision against an
  MSFragger open search, lower 95 % bound >= 0.80) for two of eight common
  shifts, both cysteine reference-state shifts: Methyl@C -43.006 (0.737,
  LB 0.725) and unalkylated Cys -57.021 (0.763, LB 0.743). The other six
  shifts and G2, G3, G6 and G7 passed; the G4/G5 hand-check is pending and
  cannot change the verdict. The survey's rows are candidates, not
  identifications; read the two Cys shifts with particular caution.
- **Identifiability score: development only.** `-census_score` was fitted
  and assessed on PXD000561 development samples (doc/CENSUS-IDENT.md); its
  held-out test has not been run, and census triage stays the recommended
  list.
- **Vendor input parity.** Thermo `.raw`: on three development runs every
  spectrum and every FASTag output equals the ThermoRawFileParser 2.0
  `-f=2 -x` conversion (tag Jaccard 1.000000); a default TRFP conversion
  keeps reference and exception peaks the OpenMS reader drops (tag Jaccard
  0.86-0.98). Bruker `.d` (PXD040281 SA_02): tags byte-identical to OpenMS
  FileConverter's mzML of the same run; against an independent decoder
  (mzdata) the precursors, m/z, charges and signal agree exactly but the tags
  do not (Jaccard 0.12-0.27), because the two centroid differently.

- **Bruker timsTOF input (`-in run.d`, `-in run.d.zip`):** DDA-PASEF runs are
  read directly through OpenMS's `BrukerTimsFile` (opentims; no Bruker SDK) in
  a build against an OpenMS with `WITH_OPENTIMS=ON` (BUILDING.md); other builds
  refuse `.d` with a message. One centroided MS2 spectrum per precursor, MS1
  frames not decoded; a `.d.zip` is unpacked into `OPENMS_TMPDIR` for the read
  (refused up front when less than 1.5x the archive is free there). Frame and
  precursor counts come from `analysis.tdf` by SQL before anything is decoded,
  and dia-PASEF is refused from them (exit 11, `FASTAG_REFUSED reason=raw_dia`).
  Precursors without a charge keep charge 0 (unknown) and are tagged per
  `-unknown_charge`, with their charge source reported. `-probe_input` and
  `-dump_spectrum` do not read `.d` yet. New ctest `bruker_cli_test` on a
  trimmed PXD040281 run (`test/fixtures/bruker/`). The input-type error now
  reads "is neither .mzML, .mzpeak, .mgf, a Thermo .raw nor a Bruker timsTOF .d
  directory or .d.zip archive". Tag output for mzML, mzPeak and MGF is unchanged.
- **Thermo `.raw` input** in a build against an OpenMS with
  `WITH_THERMO_RAW=ON` (needs a .NET 8 runtime; BUILDING.md): read through
  OpenMS's `OnDiscThermoRawExperiment`, random access with one handle per
  tagging thread, Thermo's vendor centroiding set explicitly (the reader's
  default is profile; `src/ThermoInput.h` keeps a profile path and the
  instrument-stated resolving power for the run QC). Native IDs, USIs and
  `-census_ids` joins match ThermoRawFileParser's mzML. On three development
  runs every spectrum and every output equals the ThermoRawFileParser 2.0
  `-f=2 -x` conversion; a default conversion differs by the reference and
  exception peaks it keeps (tag Jaccard 0.86–0.98). Builds without Thermo
  support refuse `.raw` with a message; `-probe_input`/`-dump_spectrum`
  refuse it for now. RawFileReader's required notice is printed by the new
  `--version` and in `--help`, and added to bundle notices. ctest
  `thermo_cli_test` (data part with `FASTAG_THERMO_RAW`) and `thermo_parity`.
- **Release bundles read `.raw` and `.d`.** OpenMS is built with
  `WITH_OPENTIMS=ON` and `WITH_THERMO_RAW=ON` on every platform. Every bundle
  reads Bruker `.d`; every bundle except the Linux AppImage also carries
  Thermo's RawFileReader and a .NET 8 runtime (8.0.34, MIT, `dotnet/` beside
  the executable, used unless `DOTNET_ROOT` names another), so `.raw` works
  without installing anything. The AppImage ships without RawFileReader
  (licence section 4.3; BOM.md, Vendor readers). RawFileReader is under
  Thermo's own licence, not MIT: every bundle has it in `LICENSES/` and the
  terms in `THIRD-PARTY-NOTICES.txt`; the Windows installer shows a licence
  page and the macOS disk images a licence agreement before they open; the
  desktop app's About shows Thermo's notice. README, Install, states the
  terms (no redistribution of the RawFileReader assemblies).
- **Census identifiability score (`-census_score`, experimental):**
  four census columns taken before any database filter (`pre_best_evalue`,
  `pre_best_len`, `pre_best_mean_conf`, `pre_tag_cover`) and `ident_score`, a
  frozen logistic model on per-run mid-ranks of twelve census features that
  orders every MS2 spectrum (every status) by how likely a standard database
  search identifies it; `-census_sorted_out` writes the census in that order.
  Fitted on PXD000561 development samples only; not validated on held-out
  data (see doc/CENSUS-IDENT.md for the development result and its verdict
  against census triage). Without `-census_score` the census is unchanged.
- **`-census_ids_exact`:** a one-to-one ids join for label joins (exact native
  ids, no scan fallback; refuses foreign references, a spectrum with two
  identifications, hits without target/decoy annotation, and files that name
  no run or another run). The default join is unchanged.
- **Mass-shift survey (`-delta_out`):** five columns appended (six with
  `isotope_error`, below). `localized` and `unlocalized` count the spectra whose gap the
  fragments do or do not place on one site, judged by site-determining
  evidence only (ions that distinguish the chosen site from the others; ties
  and zero evidence are unlocalized); `residues` lists the localized sites,
  with `N-term|X` / `C-term|X` (and `Protein` ...) where b/y ions cannot tell the
  terminal residue from the terminus; `unimod` and `psimod` name the row from
  Unimod (`unimod.xml`, without `custom_mods.xml`'s CUSTOM entries) and
  PSI-MOD (read from `PSI-MOD.obo` with each
  term's own residue and terminus, including terms ModificationsDB keeps only
  as Unimod aliases), site-compatible with the localized sites, terminal
  entries only on terminal sites, fixed modifications accounted for
  (`Cys->Dha@C[-Carbamidomethyl]` at −91.009). New options
  `-delta_name_tolerance` (10) and `-delta_name_tolerance_unit` (ppm of the
  median peptide mass, or Da). The selected placement is localized whether or
  not `-recon_localize` is given. Candidates, not FDR-controlled. The desktop
  app reads the wider table.
- **Mass-shift survey, second pass** (development runs PXD045734 donor 4068):
  - PSI-MOD names ranked like Unimod: by the localized spectra on their sites,
    then by mass error (both columns were mass error first). Generic and
    abstract PSI-MOD terms are left out: children of MOD:00008 "common"
    (MOD:00565 "glycosylated asparagine" named deamidation before MOD:00684
    "deamidated L-asparagine") and origin-X classes other terms are `is_a` of
    (MOD:00400 "deamidated residue").
  - `-recon_sub_tolerance` (5) / `-recon_sub_tolerance_unit` (ppm of the
    gap's flank, or Da): a `sub:X->Y` reading of a gap needs this tolerance,
    never looser than the fragment tolerance; with the ppm fix below most
    unexplained gaps of a 20 ppm run read as some substitution (+2.004 as
    `sub:P->V`, 11.7 mDa off). `0` keeps 1.15's behaviour. Changes
    `delta_interp` and `top_interps`.
  - `-delta_group` (0.004 Da): `-delta_out` rows group the 0.5 mDa bins
    around the most populated ones, without chaining, every sampled spectrum
    in one row (the 1.15 rule could leave bins out); one shift, one row.
    `-delta_group 0` writes the 1.15 rows. Changes the first three columns
    at the default.
  - `isotope_error` column (appended): `13C+1` / `13C+2` for rows at 1 or 2 x
    1.00336 Da that no better residue-specific, non-label Unimod name explains;
    deamidation rows keep their name.
  - `-delta_spectra_out`: each spectrum's sample (native ID, gap, row,
    interpretation, peptide, site), for spectrum-level comparison with a
    search engine.
- **Mass-shift survey, hardening (1.16b)** (development runs PXD045734 donor
  4068 against an MSFragger open search; see the item1-dev HARDENING notes):
  - Changed defaults: `-delta_loc_model strict` (was `count`: a site now scores
    its distinct matched peaks, and H2O/NH3 loss satellites of observed
    unshifted ions are no evidence for a shifted one), `-delta_loc_min_evidence
    2` (was 1), `-delta_isotope_flank precursor` (was any row). `-delta_loc_model
    count -delta_loc_min_evidence 1 -delta_isotope_flank any` reproduces the
    1.16a columns 1-9 of `-delta_out` and 1-10 of `-delta_spectra_out` exactly
    (all six development runs). Changes `localized`, `residues`,
    `unlocalized`, `unimod`, `psimod` and `isotope_error`; never the samples.
  - Evidence classes: fragment-localized, sequence-constrained (a one-residue
    region, no fragment chose it; was counted as localized by fragments),
    ambiguous, unlocalized. Seven `-delta_out` columns appended:
    `fragment_localized`, `sequence_constrained`, `ambiguous`,
    `precursor_flank`, `charge_assumed`, `class` (observation classes, before
    names: extension, truncation, adduct, isotope, loss, fixed-mod loss and
    replacement, terminal, residue, substitution, unknown) and `isobars`
    (exact isobars of the best name: oxidation = A->S = F->Y and the like).
  - `-delta_spectra_out`: 26 provenance columns appended (tag, protein,
    orientation, gap side, precursor- or fragment-derived flank, charge and
    its source, unrounded delta, evidence and observation class, the selected
    tag's competing placements).
  - New: `-delta_counts_out` (reconciliation from MS2 to rows with sum
    checks), `-delta_select` (`min_delta`, the default, or `consensus`; not
    adopted: no measurable gain), `-delta_loc_null` (localization on
    m/z-moved peaks, the false-localization null), `-delta_isobar_tolerance`.
- **Fix: gap interpretation in ppm.** `delta_interp` judged a gap at ppm of
  the gap's own mass (20 ppm of 15.995 Da = 0.3 mDa; gaps under 1 Da at
  200 Da), while the gap's error is that of the flank it is measured on. A
  variable Oxidation (M) gap 2 mDa off was therefore `?` (PXD045734: the
  +15.995 rows of `-delta_out`), while Deamidated (+0.984, judged at 200 Da)
  was named. The gap is now judged in ppm of the mismatched flank's mass
  (200 Da at least). Substitutions were judged the same way, which read many
  gaps as `sub:X->Y`; they now have their own tolerance
  (`-recon_sub_tolerance`, above). Both stay hypotheses.
- **Run QC report (`-qc_out`):** new opt-in key/value report (section `qc`
  after the `run` rows): spectra per MS level and analyser class
  (ITMS/FTMS/TOF, from the filter string or the instrument configuration;
  MS1 counted from metadata), resolution as stated by the file and measured
  as m/z / FWHM on sampled profile spectra by m/z band (`n/a` for centroids),
  the precursor charge histogram, isobaric reporter kits from OpenMS's TMT
  6/10/11/16/18 and iTRAQ 4/8 tables (present, absent or not assessable, with
  the compatible kits), tag yield at E <= 0.01 and the share of redundant MS2
  (complete-linkage clusters by precursor, charge, 60 s, mobility and
  fragment cosine; and by best tag). Thread-independent; other outputs
  unchanged. For Thermo `.raw` input the resolution is measured on the
  sampled scans reread as acquired (profile); Bruker `.d` input is centroided
  only. See README, Run QC report.

## 1.15.1 (2026-11-18)

Documentation, packaging and desktop-app fixes for publication as research
software. Tag output is unchanged.

- **Citation:** `CITATION.cff` and `codemeta.json`; a "How to cite" section in
  the README and on the project page. The repository is archived by Software
  Heritage (SWHID in both files), and each release tag requests a new save
  (non-blocking step of the release-notes job). Tag builds check that both
  files name the tag's version, date and release URLs
  (`tools/check_citation_metadata.py`).
- **Documentation:** `BUILDING.md` (source build, tests, GUI build),
  `doc/TUTORIAL.md` (CLI walkthrough on the shipped example and on PXD000001),
  `doc/MANUAL.md` (the desktop app, with screenshots), the complete
  command-line table (a ctest checks every registered option has a row),
  report schemas for `-recon_out`, `-delta_out`, `-glyco_out` and
  `-check_header_out`, and the `-census_ids` paths of exit code 11.
  `CONTRIBUTING.md`, `CODE_OF_CONDUCT.md`, `SECURITY.md`, issue and PR
  templates. CMake 3.28 or later (was documented as 3.24).
- **Evidence:** speed against DirecTag and tag accuracy at FASTag's defaults
  and at DirecTag-matched settings (PXD000001, PXD054073, PXD076528) are
  measured with 1.15.0 and committed with scripts and input checksums under
  `bench/results/`; the held-out preregistrations and results are archived in
  `acceptance/archive/`.
- **Example data in every bundle:** `examples/` (139-spectrum *E. coli* run
  and three proteins); the desktop app opens it with File > Open Example Data.
- **Licence notices:** the desktop-app bundles carry
  `GUI-THIRD-PARTY-NOTICES.txt` (Rust crates, npm packages, fonts, and the
  libraries the AppImage bundles, with links to the Ubuntu source packages of
  the (L)GPL ones); the CLI notices
  now include every licence text, and packaging fails when one is missing.
- **Taxonomy provenance:** UniProt (CC BY 4.0) and NCBI Taxonomy attribution;
  the index tarball carries `MANIFEST.json` (sources, checksums, commands).
- **Release notes** come from this file's section for the tag.
- **Desktop app fixes:** the pre-run check no longer recommends a ppm
  tolerance for a hybrid (e.g. LTQ Orbitrap) whose MS2 analyser the file does
  not state, and warns that the MS2 may be ion-trap; the post-run "Re-run with
  0.3 Da" leaves species detection out instead of stopping on its own red
  flag; a tags-only run (no reports) now raises the ion-trap red flag from
  FASTag's log, which it previously dropped; the Spectrum tab's tag table
  shows small E-values as in the Tags table (they were cut off); the Overview prints small q-values in scientific notation; the History
  table keeps long file names on one line; the Mass gaps empty-state button
  shows its full label.

## 1.15.0 (2026-11-16)

Release files carry the version, Intel Macs are built again, and the
Linux desktop app is also built for arm64. Tag output is unchanged.

- **Release files carry the version:** `FASTag-<version>-<variant>.<ext>`,
  e.g. `FASTag-1.15.0-linux-x64.tar.gz`, `FASTag-1.15.0-gui-macos-arm64.dmg`,
  `FASTag-1.15.0-gui-windows-x64-setup.exe`, `FASTag-1.15.0-windows-x64.zip`,
  `FASTag-1.15.0-taxonomy-k7.tar.gz` (+ `.tar.xz`, + `.sha256`). The `.deb`
  keeps Debian's `fastag-gui_<version>_amd64.deb`. CI takes the version from
  the tag (or `CMakeLists.txt` on a dry run) in one job per workflow, and a
  release whose files lack it goes red. `releases/latest/download/<name>`
  links no longer resolve: the README links the latest release page, and the
  project page finds the newest files through the GitHub API. The CLI's and
  the GUI's "taxonomy index missing" messages name the versioned asset.
- **Intel Macs again:** CI builds `macos-x64` natively on GitHub's
  `macos-26-intel` runner, with the same OpenMS, libraries, 13.4 floor, tests
  and signing as Apple silicon. Releases carry
  `FASTag-<version>-macos-x64.dmg` (command line) and
  `FASTag-<version>-gui-macos-x64.dmg` (desktop app); the Homebrew casks pick
  the image for the Mac's architecture. 1.8.0 to 1.14.x were Apple silicon
  only. The Intel leg runs on release tags and manual dispatches (including
  `gui_dry_run`), not on pull requests or pushes. GitHub ends its Intel macOS
  runners in 2027 (August 2027 per actions/runner-images), so the leg is to be
  removed before August 2027, and with it the Intel builds.
- **Linux desktop app for arm64:** `fastag-gui_<version>_arm64.deb`,
  `FASTag-<version>-gui-linux-arm64.tar.gz` and a best-effort
  `FASTag-<version>-gui-linux-arm64.AppImage`, built on ubuntu-22.04-arm
  (same floor as x64: glibc 2.35, WebKitGTK 4.1) and smoke-tested on
  ubuntu-22.04-arm and 24.04-arm. Checked on GNOME desktops (Ubuntu 24.04,
  Debian 12; Wayland and X11) together with the x64 bundles. The arm64 `.deb`
  and tarball are required release files, as the x64 ones are; the AppImage
  is attached only when it launched on both runners.
- **Linux menu category:** the desktop entry now says
  `Categories=Education;` (it was empty, so menus listed FASTag under
  "Other"). The macOS app's `LSApplicationCategoryType` becomes
  `public.app-category.education` from the same setting.
- **Tests:** `msfragger_cli_test` masks the paths it is given before it
  reads the run logs, so a checkout path containing "protease" no longer
  fails it. `ion_series_test` allows the 1-ulp E-value difference on macOS
  x86_64 that MSVC already had.
- **Held-out results:** MSFragger mass calibration (`calibrate_mass 2` in
  the export) **failed** on one criterion (not faster than the full search
  in 2 of 9 runs, lowest speed-up 0.947; kept share higher in 9 of 9, median
  +0.025); the export keeps `calibrate_mass 0`. The raw-DIA check's fourth
  test is **inconclusive** with no criterion failed: 0 of 86 non-DIA, 70 of
  71 DIA and 0 of 12 Astral DDA files refused, but only 1 closed-window DIA
  file (minimum 5). The Asp-N call of `-shortlist_protease auto` has no
  retest (no unused eligible Asp-N project in PRIDE) and stays not
  validated.

## 1.14.0 (2026-11-14)

Options that failed their held-out tests are removed, an empty reduced FASTA
is no longer written, and the held-out results of four 1.13 features are in
the docs. Tag output is unchanged.

- **Empty reduced FASTA: exit code 13.** When the shortlist keeps no protein
  and there is no `-shortlist_background`, `-fasta_out` would hold no
  protein. FASTag now writes neither it nor `-search_config_out`, removes files
  an earlier run left at those paths, writes every other output and exits
  with 13 (`UNEXPECTED_RESULT`) after the ERROR "... the reduced database
  would be empty. Not writing -fasta_out ...". Before, it wrote an empty file
  and exited 0 (seen in the Asp-N held-out test with `-shortlist_force`). The
  GUI shows a help entry for it.
- **`-complement_tolerance_unit auto` is validated:** its third held-out test
  passed (7 new runs; ion trap +3.31 points of correct rank-1 tags, 95%
  interval 2.98 to 3.65; timsTOF 18 of 18 cells not worse; 50 of 54 cells
  pass, 0 fail; run time ratio 1.028). The default stays `Da`.
- **Asp-N call of `-shortlist_protease auto` and its semi-specific export:
  not validated.** The held-out test failed on one criterion only: an empty
  trypsin comparison export (`-shortlist_force`) counted as an abort. Every
  other criterion passed: Asp-N called in 11 of 12 Asp-N runs and 0 of 9
  controls, shortlist recall +0.369 over the trypsin shortlist and +0.047
  over the full-specificity export, median Sage time 0.98 of the full search.
  The behaviour is kept.
- **Raw-DIA check (`-acquisition_check refuse`), third held-out test:
  inconclusive, no criterion failed.** On Astral, Orbitrap, timsTOF and SCIEX
  files it refused 60 of 60 DIA files and 0 of 75 non-DIA files. Inconclusive
  because only 3 Astral DDA files were left (minimum 8) and no closed-window
  DIA file was drawn.
- **mzML reader:** indexes written by ThermoRawFileParser 2.0, whose offsets
  point 3 bytes early, are used instead of rebuilt (the "no index, or one
  that no longer matches" warning is gone for these files; results were
  already the same).
- **Code:** Doxygen for every public class and function, OpenMS naming
  (private methods end in `_`, constants in UPPER_CASE), and `FASTag.cpp`
  split into option, report, mode and species units; no behaviour change.
  The macOS CI no longer fails on the size of the dmg.
- **GUI settings, 1.12.0 to 1.13.2 (fixed in 1.13.3; this note corrects the
  1.13.3 entry, which understated it):** these versions could neither read
  nor save settings: presets from 1.11 did not appear, new presets could not
  be saved ("could not be saved" error) and last-used values were not kept.
  Nothing on disk was changed. From 1.13.3 on, the first start brings back
  every preset and the last-used values from 1.11 (the old file is kept as
  `settings.v1.json.bak`). Presets you tried to save in 1.12.0 to 1.13.2 were
  never stored; save them again. New tests cover the recovery and fail if
  the app ever registers two setup hooks again.

Options and option values that failed their held-out test are removed. Each
removed name stays registered (advanced, not in the GUI) with no effect, so
that saved command lines and INI files of 1.12 and 1.13 keep loading: given
on the command line or with a non-default INI value, it prints one warning
"-<option> was removed in 1.14 (...); it has no effect". A removed value is
accepted with the same warning and the option's default is used. Apart from
the empty reduced FASTA above, every remaining configuration writes the same
output as 1.13.4.

- **Label discovery** (`-label_discovery_out` and its seven knobs
  `-label_discovery_max_flank`, `_depth`, `_min_spectra`, `_min_share`,
  `_window_n`, `_window_c`, `_unimod_top`): failed both held-out tests (6 of
  150 label-free runs got a label call; third test, report formats 2 to 4:
  three of nine criteria failed, weighted accuracy 0.572 against 0.80).
  The report, its code (src/LabelDiscovery.*), tests and design documents
  are removed. `-label_out` is unchanged.
- **`-label_call_min_tags`**: its only alternative to the 1.12 rule, 0, failed
  its held-out test (149/172 runs right, 0.866, against the threshold 0.922).
  The minimum is the constant 175 again; `-label_out` is unchanged.
- **a/x ion series** (`-ion_series ax` and `-ion_series_photo`): failed its
  held-out test (UVPD spectra of PXD018176: rank-1 tags correct for 0.04%
  under `ax` against 30.87% under `by`, -30.83 points, 95% interval -31.63 to
  -30.02; criterion +5). `-ion_series ax` is read as `by`;
  `-ion_series_photo`, whose only other value was `ax`, has no effect. The
  a/x code, tests and doc/AX-IONS.md are removed; `by`, `cz`, `auto` and
  `-ion_series_hybrid` are unchanged.
- **Explain-away species call** (`-species_call explain` and
  `-species_reagents`): failed its held-out test (62 public runs: 0.50 false
  genus calls per run against 5.98 for the decoy call, primary endpoint
  passed; recovery guard failed, truth genera recovered 38/105 against
  77/105). `-species_call explain` is read as `none`; `-species_reagents`,
  read only under `explain`, has no effect and its file is not read. The
  explain and reagent code, their report columns (`tags`, `unexplained_tags`,
  `reagent_tags`, `reagent_expected`), tests and
  `data/taxonomy/species_reagents.fasta` are removed; the `reagent_n_min` key
  of `-species_call_params` files is accepted and ignored. `none` and `decoy`
  are unchanged.
- **Centroiding of profile mzML** (`-pick_profile auto` and
  `-pick_unknown_type`): failed its held-out test (#9, item09-H1). Ion trap
  (PXD009049): two charge-3 cells fail non-inferiority, 4+ underpowered,
  fewer tagged spectra at tag length 4 and 5. Orbitrap (PXD016519,
  PXD018024): all 9 cells +10.5 to +32.0 points, but 567 fewer tagged
  spectra on PXD016519 at tag length 3. Default stays legacy.
  `-pick_profile auto` is read as `legacy`; `-pick_unknown_type`, read only
  under `auto`, has no effect. mzML MS2 is never centroided; the m/z-sorted
  picking, the unknown-type picking and the `profile_mzml` gate case are
  removed. `legacy` (mzPeak picked on read, as 1.11) and `off` are unchanged.
- **Mass shifts as search configuration** (`-search_shifts` and
  `-search_shifts_out`, `-shift_max_variable`, `-shift_max_offsets`,
  `-shift_expand_sites`, `-shift_site_min_share`, `-shift_site_min_count`,
  `-shift_site_min_ions`): failed both held-out tests (#17). Second test
  (item17r, four new runs): more PSMs on 4 of 4 runs (Comet +7.7 to +36.8%,
  Sage +6.5 to +25.2%), but Comet's entrapment FDP rose on PXD037999 (0.88%
  -> 1.28%, limit +0.30 points), and the option recovered only 5 of 32
  (Comet) and 3 of 11 (Sage) admissible peaks of an MSFragger open search.
  All eight have no effect; the shift rules, the `-search_shifts_out` report,
  their tests and the `shifts_insilico.mgf` fixture are removed.
  `-search_config_out`, `-delta_out` and `-massgap_out` are unchanged.
- **`-shortlist_exact_only`** (1.13.3): failed its held-out test (8 new
  runs: kept share of the full MSFragger search 0.503 in PXD003252 and 0.732
  in PXD014823, criterion at least 0.80 in every run). It has no effect;
  under `-search_engine msfragger` gapped placement stays on, also when the
  option is given together with `-shortlist_gapped`, which is no longer
  refused.

The msfragger shortlist defaults (`-shortlist_gapped` on,
`-shortlist_max_evalue 10`, `-recon_min_length 6`,
`-recon_missed_cleavages 2`) were the secondary arm of that test and failed
it too: kept share 0.530 in PXD003252, entrapment FDP 2.12% in PXD045654
(limit 2.0% per run). They passed the second held-out test (9 runs, lowest
kept share 0.833). They stay the default, but the docs no longer call them
validated (doc/SHORTLIST.md, "Third held-out test").

## 1.13.4 (2026-11-13)

Windows installation, GUI fixes and code cleanup; tag output is unchanged.

- **Windows: install for all users or per user.** An administrator is asked
  and gets `C:\Program Files\FASTag` preselected; a standard user installs per
  user without a prompt. Silent switches `/S`, `/S /AllUsers`,
  `/S /CurrentUser`. Changing the scope removes the install in the other scope,
  so an upgrade leaves one copy and one Apps entry.
- **Windows: uninstall retries files still in use** for up to 30 s and only then
  marks them for deletion at the next restart (seen on Windows on ARM64).
- **GUI: run markers, history and the failure log** are kept in local app data
  (`%LOCALAPPDATA%\de.openms.fastag` on Windows, moved once; settings stay
  roaming), and a marker records host and process, so a second PC no longer
  marks another machine's live run as interrupted.
- **GUI: pre-run check for the taxonomy index.** A run with the species report
  is blocked when the index is missing, with the path, how to install it and
  "Run without the species report", instead of failing with exit code 6.
- **GUI: the failure banner quotes FASTag's reason** from stderr; it could show
  an informational stdout line when the two streams arrived out of order.
- **Code:** local string helpers replaced by OpenMS `StringUtils`; exceptions
  contained in the complement probe and before the writer join; `buildtaxdb`
  reports filesystem errors and refuses a malformed `k` (such as "7x", read as
  7 before); OpenMS preambles in every source file.
- **Docs:** where the Windows app, its data and settings go, its size (about
  365 MB, about 1.5 GB with the separate taxonomy index), silent switches,
  WebView2 and what uninstall leaves.

## 1.13.3 (2026-11-12)

Fixes for the Windows desktop app and one new experimental option; tag output
is unchanged unless that option is used.

- **Windows on ARM64: the desktop app works.** The bundled x64 CLI died
  before it started (0xC0000142) on Windows 11 on ARM64, in 1.13.0 to 1.13.2:
  under x64 emulation its `mimalloc-redirect.dll` cannot patch the C runtime
  (microsoft/mimalloc#958). The app and the zip's `FASTag.bat` now set
  `MIMALLOC_DISABLE_REDIRECT=1` on ARM64 hosts; x64 is unchanged. If you
  start `FASTag.exe` directly on ARM64, set it yourself (README).
- **GUI settings migration runs again.** A second start-up hook replaced the
  first, so the migration of version-1 settings had not run since 1.12.0.
- **Characterize on Windows found no taxonomy index** even when it was
  installed (exit 6): the app passed the CLI a `\\?\` path it could not extend.
- **Label discovery help** no longer says report format 5 passed its fourth
  held-out test; format 5 was taken out before 1.13.2.
- **Windows releases are now attached only after tests on x64 and ARM64**:
  silent install, the app's start-up check of its CLI, the zip's
  `FASTag.bat`, and GUI end-to-end runs (export tags, spectrum inspector,
  Characterize) with the real CLI.
- **New `-shortlist_exact_only` (experimental).** Turns off the gapped
  placement that `-search_engine msfragger` switches on by default
  (`-shortlist_gapped` is a flag and cannot be given off); the other three
  msfragger defaults stay. Also settable in an INI; refused together with
  `-shortlist_gapped`. Runs without it are byte-identical to before; with
  Sage or Comet it changes nothing (exact is their default). No held-out test.

## 1.13.2 (2026-11-12)

Every new option is experimental and off by default unless stated. One
default changes: under `-search_engine msfragger` with `-search_config_out`
and the tryptic shortlist, the shortlist uses the configuration that passed
its second held-out test (MSFragger entry below). Tag output is otherwise
unchanged, except for mzML files with a selected-ion m/z of 0 (entry below).

- **Peak memory with many threads on large spectra.** The direct mzML decoder
  handles MS-Numpress and extra float arrays (such as ion mobility) itself, the
  tagger prepares peaks in place, and the indexed reader no longer keeps a
  per-thread copy of each spectrum's text. On PXD028735 (diaPASEF, mzML) peak
  RSS falls from 2,362 to 2,114 MB at 128 threads and from 1,392 to 1,282 MB
  at 64 threads (BinAC2, 3 repetitions), wall time 3-5 % lower; tag output
  byte-identical on five data sets. README states three glibc settings that
  lower it further at some run-time cost.
- **Experimental TMT6/10 artifact filtering** (`-tmt_pseudo_filter
  off|auto|on`, `-tmt_reporter_filter`; off by default): removes tags that
  start or end with a bare G/A pseudo-residue at a TMT flank mass, and
  optionally tags ending on a TMT reporter ion, when TMT labelling is detected
  (`auto`) or asserted (`on`). On two independent TMT projects (10,912
  reference PSMs) rank-1 accuracy rose from 82.20 to 82.72 %, recall@50
  unchanged (`bench/results/tmt-ga-2026-11-11/`). No held-out test.
- **GUI:** Setup starts with Export tags; Help completed (Overview, batch
  comparison, SDRF, History, reconciliation, exports) with contents, links and
  exact CLI-name search; Export INI no longer overwrites run inputs or
  reports; Tags is selected after tag-only runs; the Run shortcut no longer
  starts a hidden setup. No analysis default or report format changes.
- **`-search_engine msfragger`: the held-out-tested shortlist configuration
  is the default.** With `-search_config_out` and `-shortlist_protease
  trypsin` (the default), `-shortlist_gapped` is on, `-shortlist_max_evalue` 10, `-recon_min_length` 6 and
  `-recon_missed_cleavages` 2, each unless given on the command line or in an
  INI (the mechanism of `-shortlist_specificity`). This is the configuration
  of the second held-out test (PASS, entry below); the first held-out test
  (FAIL, 1.13) stands for the 1.13 shortlist. The log and the shortlist
  header name the values applied. On PXD003531 the export without the options
  is byte-identical to the one with them. Sage, Comet, runs without
  `-search_config_out` and other shortlist proteases keep 1.13.1's values.
- **`-search_engine msfragger`: three more export values follow MSFragger's
  own closed-search defaults.** 2 missed cleavages (new
  `-search_missed_cleavages`, default -1 = by engine; with
  `-shortlist_protease` other than trypsin the value stays
  `-recon_missed_cleavages`), a 20 ppm precursor window
  (`-search_precursor_tolerance` defaults to -1 = by engine) and variable
  protein N-terminal acetylation (new `-search_nterm_acetyl`, default
  `engine`). The Sage and Comet exports are byte-identical to 1.13.1. On
  nine development runs (two development runs and the seven runs of the
  spent held-out set of 1.13) the share of the full search's identified
  spectra that the shortlist search keeps rose from 0.723 to 0.831 on
  average (lowest run 0.563 to 0.678), largest per-run entrapment FDP 2.39%
  to 1.63%. With the shortlist widened by the existing options
  `-shortlist_gapped -recon_min_length 6 -shortlist_max_evalue 10
  -recon_missed_cleavages 2` it is 0.935 on average, 0.888 in the lowest
  run, entrapment FDP at most 1.43% per run. **Second held-out
  test, PASS** (10 runs from 10 new PRIDE projects, PREREG-msfragger2.md on
  `post1131/msfragger-heldout2`, scored once on 2026-11-11, criteria of the
  first test; export defaults with this recipe, used unedited): MSFragger
  ran in 10 of 10 runs; in the 9 evaluable runs the kept share is 0.833 to
  0.976 (median 0.934; criterion at least 0.80 in every run), the search
  1.64 to 4.72 times as fast (median 2.05), entrapment FDP 1.07% pooled
  (limit 1.5%) and at most 1.88% per run (limit 2.0%; one more entrapment
  hit in that run would exceed it). One run had too few identifications to
  evaluate (10 in the full search). The test covers recipe and export
  defaults together. With the default shortlist (informational) the kept
  share is 0.526 to 0.946, below 0.80 in 5 of 9 runs. The first held-out
  FAIL (1.13 export, default shortlist) stands.
- **mzML: a selected ion m/z of 0 is read as missing.** A selected ion m/z
  (`MS:1000744`) of 0, below 0 or not a number now gives the precursor its
  isolation window target m/z, as a missing `MS:1000744` does; before, the
  spectrum yielded no tags. mzpeak-convert 0.18 (`--to mzml` from a Bruker
  `.d`, via mzdata) writes 0 for every precursor Bruker stored without a
  monoisotopic m/z; mzpeak-convert's own mzPeak output stores null there,
  which the mzPeak reader already read as the target. The run summary warns
  with the number of such spectra, how many took the target and that the
  converter wrote m/z 0. This departs from OpenMS `MzMLFile`, which keeps the
  0 (the documented exception to the indexed reader's parity with it). The
  OpenMS-read paths (no usable index, `-out_spectra`, mzPeak with a stored 0)
  do the same, and `-out_spectra` writes the target as the selected ion m/z;
  `tools/mzml_to_mgf.py` writes the target as `PEPMASS`. PXD054073 mzML
  (5,952 such MS2, all given the target): 7,506,097 tags instead of
  7,309,985, byte-identical to the same mzML with those lines blanked out, with
  and without `-out_spectra` (its point mzPeak gives 7,506,102; the rest is
  the float32 isolation target there). PXD003531, PXD047793, PXD076528 and
  PXD028735 (mzML) give byte-identical tags.

- `-shortlist_protease` other than trypsin: the shortlist's protease check
  calls Asp-N from 21 % D at the N-terminal tag ends (was 50 %; tag ends of
  Asp-N digests show 33-78 % D, other digests at most 10 %). On the 176
  development runs with a known protease, three Asp-N runs change from
  `unspecific` to Asp-N and no other call changes. No held-out test: the
  held-out result of `auto` (1.13.1) describes the old rule. On the three
  runs the exported Sage search is about twice as fast as the full search
  (the unspecific export was 1.2 to 7 times slower), and the shortlist keeps
  fewer of the full search's proteins (0.18, 0.19, 0.57 against 0.25, 0.34,
  0.66); `-shortlist_specificity semi` keeps 0.25, 0.29, 0.64 at about the
  time of the full search. `-digest_out` and the default trypsin check are
  unchanged.
- `-shortlist_protease auto`: an Asp-N call is placed and exported
  semi-specific (Sage `semi_enzymatic`, Comet and MSFragger
  `num_enzyme_termini = 1`) unless `-shortlist_specificity` is given on the
  command line (or is `semi` or `none` in an INI); the placement line of the
  log and of the shortlist header says so. `-shortlist_protease asp-n` and
  every other call of `auto` keep `full`. Development runs only, no held-out
  test. On the three development runs now called Asp-N (PXD064794,
  PXD068586, PXD051338; Sage 0.14.7, 8 threads), share of the full search's
  proteins kept / Sage wall time / peak RSS: unspecific export (1.13.1)
  0.25, 0.34, 0.66 / 162, 181, 7 s / 17.9, 20.8, 0.8 GB; Asp-N full 0.18,
  0.19, 0.57 / 13, 12, 6 s / 0.3, 0.3, 0.1 GB; Asp-N semi (now the export)
  0.25, 0.29, 0.64 / 27, 26, 5 s / 1.7, 1.7, 0.2 GB; the full search with
  Asp-N takes 25, 25, 6 s and 2.0, 1.8, 0.4 GB.
- `-shortlist_protease auto`: a WARN states when the tag ends call
  `unspecific` that the exported search is unspecific and can take longer
  than a full search. No run-time guard: no peptide-length cap made the
  unspecific export as fast as the full search without losing identifications.
- **`-search_shifts`: gain against an isotope-matched base, entrapment FDP
  over 10 databases.** Development runs only (the spent held-out runs and two
  earlier development runs); the two held-out FAIL results stand and no new
  held-out test was run. Against a base search with the same isotope error
  setting the option gives +0.2 to +80.3 % PSMs with Comet and 0.0 to
  +64.7 % with Sage at 1 % FDR (means over 3 to 10 entrapment databases,
  1 for PXD014764) (ten runs: PXD003531, PXD049248, PXD063151,
  PXD014764, PXD065251, PXD004541 fr02 and fr09, PXD037999, PXD000001,
  PXD073763; at least +2 % on eight of ten with each engine). The isotope
  error setting alone gives +1.3 to +54 % (Comet). Entrapment FDP at 1 % FDR,
  mean of 10 entrapment databases: PXD037999 Comet 1.09 % (base) and 1.21 %
  (option), Sage 1.21 and 1.05 %; PXD003531 Comet 0.93 % (base), 1.21 %
  (base with isotope errors 0..2), 1.19 % (option), Sage 0.95, 1.11, 1.04 %.
  The 0.88 -> 1.28 % of the second held-out test was a single entrapment
  database; the standard deviation between databases is 0.1 to 0.3 points.
  The Comet export stays as it is. README and the option help say so.
- `-species_reagents <fasta>` (experimental, off by default, with
  `-species_call explain`): a taxon the explain call does not detect is
  reported `present` with `call_reason` `reagent` when its tags in the listed
  reagent proteins (`data/taxonomy/species_reagents.fasta`: porcine trypsin
  and pepsin, bovine serum, milk and enzyme proteins, 38 entries) exceed the
  same count on the decoy tags; new report columns `reagent_tags`,
  `reagent_expected`; optional key `reagent_n_min` (8) in `species_call.tsv`.
  The calls of the explain rule are unchanged. A reagent call is scored
  neither as a true nor as a false genus call and is counted separately.
  Development data only (62 spent held-out runs): 47 reagent calls in 37
  runs, 40 of them with at least 3 Sage peptides in the listed proteins;
  false genus calls per run 0.50, as for `explain` alone. Not held-out
  tested.

## 1.13.1 (2026-11-10)

No change to the program. Five test scripts compare and pass the Windows
form of the temporary directory under MSYS; they failed on Windows in
1.13.0, so that release has no Windows packages. Two statements in README
and CHANGELOG are corrected: the label-discovery rules of report formats 2
to 4 have a held-out test (FAIL, 3 of 9 criteria), and for organisms
outside the index `-species_call explain` calls the closest indexed genus
in 6 of 13 runs, not "the nearest indexed relative in 10 of 13".

## 1.13.0 (2026-11-10)

Experimental options from the 1.13 backlog, each with its held-out result
stated; all are off by default. Two defaults change: the raw-DIA check
refuses two more window schemes (revised rule, held-out test passed), and
`-search_isotope_errors` defaults to -1 (by engine), which changes only the
MSFragger export. Passed their held-out tests: `-ion_series_hybrid both`,
`-shortlist_protease auto`, the revised `-check_header_charge` rule, the
census triage evaluation and `-alkylation_tags_out`. Failed or inconclusive,
kept as experimental with the result documented: `-label_discovery_out`,
`-label_call_min_tags 0`, a/x ion series, `-search_engine msfragger`,
`-search_shifts`, `-species_call explain`, `-complement_tolerance_unit auto`.

- **`-label_discovery_out`, report formats 2 to 4: third held-out test, FAIL.**
  No code change. On 163 runs from 163 new PRIDE projects
  (`acc113r/labeldisc3`, PREREG-labeldisc3.md, scored once) three of nine
  criteria fail: weighted accuracy 0.572 (criterion above 0.80), 119 runs
  right by label family against 149 for Param-Medic, TMTpro recall 11/18.
  No label-free run got a label call (0 of 64); TMT, iTRAQ, SILAC and
  dimethyl recall pass. Both causes are ion-trap MS2: no call is made there,
  and TMTpro runs acquired as SPS-MS3 are called TMT. With Orbitrap MS2,
  95 of 96 runs are right. The option stays experimental.
- **`-complement_tolerance_unit auto` (backlog #15): second held-out
  result, INCONCLUSIVE, no criterion failed.** No code change besides the
  help text. With the revised estimator on 8 new runs (`acc113r/compltol`,
  PREREG-compltol-heldout2.md, freeze cb84295, results 56f604d):
  non-inferiority passes in 44 of 54 cells, fails in none and is
  uninformative in 10 (all ion trap); the ion-trap gain is +1.07 points
  (95% interval 0.87-1.27, PASS); timsTOF was not tested; the run time
  ratio is 1.010 (PASS). On all five high-resolution files `auto` equals
  the default. The option stays experimental and the default stays `Da`
  (doc/COMPLEMENT-TOLERANCE.md).
- **`-shortlist_protease auto` (backlog #20): held-out result, PASS.** No
  code change besides the help text. On 9 runs from 6 PRIDE projects with 5
  proteases (`acc113r/nontryptic`, PREREG-nontryptic.md, freeze 07bd705,
  results 5dd9d9c, scored once) the shortlist keeps a median of 0.25 of the
  proteins the full-proteome search with the true protease identifies
  (criterion 0.20), 0.116 more than the trypsin shortlist (95% CI +0.035
  to +0.190); the protease is called right in 7 of 9 runs; no run aborts.
  The gain comes from Asp-N, Glu-C and chymotrypsin; Arg-C and Lys-C are
  about equal; recall is 0.06-0.10 on three runs; on the one run called
  `unspecific` the export makes Sage slower than the full search. A named
  rule, `unspecific` and `-shortlist_specificity semi`/`none` have no
  held-out test. The option stays experimental (doc/SHORTLIST.md).
- **Raw-DIA check (#7): two more window schemes are refused.** (1) Tiling
  isolation windows the run keeps returning to without one cycle (at least
  10 visits per window, at least 99% of the second half of the probed MS2 on
  an m/z of the first half), as a method that repeats blocks of windows
  writes them; the 1.12 rule needed one cycle through all windows. (2) A
  periodic or returning tiling scheme whose MS2 all carry the same charge
  (at least 99%), a method default; 1.12 tagged these with a "DIA-like"
  warning, which now remains for tiling schemes with mixed charges only.
  Exit code 11, the `FASTAG_REFUSED` line and the calls for DDA, PRM,
  pseudo-DDA and uncharged periodic DIA are unchanged. On the spent E7-03
  sample (now a development set) 4 of 249 calls change: 3 missed Orbitrap
  DIA files are refused, and so is one file drawn as Tribrid DDA that is a
  150 x 4 Th scheme with charge 2+ on every MS2. On the 224 E7-02
  development files 3 known default-charge DIA runs go from warned to
  refused; nothing else changes.
  Held-out test (preregistered, `acc113r/acqcheck`, 98 fresh public Thermo
  files, truth from scan filters and isolation windows): **PASS**, 0 of 58
  non-DIA files refused, 35 of 37 DIA files refused (1.12 rule: 19 of 37).
  No Astral, timsTOF or SCIEX file in that sample.
- **`-ion_series_hybrid both` (backlog #10): held-out result, PASS.** No
  code change besides the help text. On 9 EThcD/ETciD runs from 5 PRIDE
  projects (`acc113r/hybrid`, PREREG-hybrid.md, scored once) the truth
  spectra with at least one correct tag rise by 43.2 points over
  `-ion_series auto` alone (95% interval 41.3-45.1; worst project +28.2),
  the precision of the reported tags by 14.3 points, at 1.60 times the CPU
  time. Three of the five projects are ADP-ribosylation samples from one
  laboratory. The option stays experimental and the default stays `by`
  (doc/HYBRID-IONS.md).
- **Label call minimum (backlog #8): `-label_call_min_tags`, experimental,
  default 175 (the 1.12 rule; no output change at the default).** At 0
  `label_call` makes no `no_call few_tags` below 175 C-terminal tag ends:
  every ppm run is called with the same isobaric and SILAC rules,
  label-free when none fires (the harness's prose-auto 0.1.3 rule), and a
  call from fewer than 175 ends says that label-free then means only that
  no label rule fired. On the 193 development runs (in-sample) 0 gave
  178/193 against 150/193 for the 1.12 rule and 159/193 for "always
  label-free". Its preregistered held-out test (acceptance/1.13
  PREREG-item08.md, 172 public runs) FAILED: 149/172 = 0.866 against the
  threshold 0.922 ("always label-free" + 0.05; always label-free is 0.872);
  the 1.12 rule gave 83/172. Per the preregistered decision rule the default
  stays 175 and 0 stays experimental. With zero tag ends the SILAC test is
  now skipped (no undefined heavy share); this is reachable only at a
  minimum of 0.
- **Explain-away species call: `-species_call explain`, experimental,
  opt-in.** Calls the taxa one at a time on their distinct tags in spectra
  that no taxon called before explains; the report has the columns of the
  `decoy` call plus `tags` and `unexplained_tags`. The default (`none`) and
  the `decoy` call are unchanged. Its preregistered held-out test
  (`acc113r/species`, PREREG-species-explain.md, 62 public runs) FAILED: the
  primary endpoint passes (0.50 false genus calls per run against 5.98 for
  the decoy call), the guard fails (recovery 38/105 against 77/105; Sus or
  Bos 3/68 against 41/68). Scope: selection of the sample organism among
  the 50 indexed genera (42 of 49 runs); a second organism or contaminant
  is not reported; for organisms outside the index the closest indexed
  genus is called in 6 of 13 runs (assigned post hoc, not a test result).
- **`-search_shifts` (backlog #17): isotope rule in the frame of a fixed
  terminal label, and the held-out result.** A mass-gap peak at a fixed
  terminal label (TMT) plus n x 1.00335 is now `skipped_isotope` and raises
  the engine's isotope errors; before, it became a Comet offset near
  n x 1.0034 and Sage did not search it. Output changes only under
  `-search_shifts` on runs with a fixed terminal label. Both preregistered
  held-out tests FAILED (acceptance/1.13 RESULT-item17.md; second test on
  four new runs, `acc113r/shifts` RESULT-item17r.md: Comet P2 and P4, Sage
  P4). In the second test PSMs at 1 % FDR rose on all four runs (Comet +7.7
  to +36.8 %, Sage +6.5 to +25.2 %), but Comet's entrapment FDP rose from
  0.88 to 1.28 % on the TMT run PXD037999, and 5 of 32 (Comet) and 3 of 11
  (Sage) admissible open-search peaks were recovered. Part of the gain is
  the isotope error setting (0..1 against 0 in the base search). The test
  did not measure the fix. The option stays experimental and does not
  replace an open search.
- **`-search_engine msfragger` (backlog #18): held-out result, FAIL; the
  exported `isotope_error` changes.** On 7 runs from 7 PRIDE projects
  (`acc113r/msfragger`, PREREG-msfragger.md, scored once; FASTag 1.12.2 at
  9365ff1, MSFragger 4.4.1) MSFragger ran on the unedited export in 7 of 7
  runs (C1 PASS) and was 2.03 to 3.91 times as fast as on the full human
  proteome (median 3.38, G1 PASS), but kept only 48.6 to 73.2% of the spectra
  the full search with MSFragger's defaults identified (median 61.3%;
  criterion 80% in every run, C2 FAIL), and the entrapment FDP was 1.27%
  pooled but 2.09% in one run (limit 2.0%, G2 FAIL). On two development runs
  the largest single cause was the exported `isotope_error 0`: with
  MSFragger's own `0/1/2/3` the kept share rose from 47.5 to 72.2%
  (PXD003531) and from 47.3 to 56.3% (PXD014764) at unchanged speed,
  entrapment FDP under 1%. `-search_isotope_errors` therefore has the new
  default -1 = by engine: `0/1/2/3` for MSFragger, none for Sage and Comet as
  before (their configurations are unchanged; an explicit 0 is kept). This
  default is set on development runs only and has no held-out test. The
  option stays experimental (doc/SHORTLIST.md, "MSFragger configuration").
- **MSFragger configuration (backlog #18): `-search_engine msfragger`,
  experimental; held-out test FAILED (entry above).** `-search_config_out` writes a complete
  `fragger.params` for MSFragger 4.4.1. MSFragger needs decoys in the
  database: with `-fasta_out` FASTag appends reversed `rev_` decoys, without
  it the input database must be a target-decoy database. `num_threads` is
  `-threads`. `-search_shifts offsets` exports mass offsets (negative ones
  included) on a ppm precursor window and is refused on a Da window, where
  MSFragger 4.4.1 exits 1 on them. Sage and Comet configurations are
  unchanged (doc/SHORTLIST.md, "MSFragger configuration").
- **`-alkylation_tags_out`: held-out test PASS at the margin.** On 57 runs
  from 57 PRIDE projects it called 40, 37 of them right (0.925, Wilson 95%
  interval 0.801-0.974). It abstains on samples that are not alkylated; the
  help text and the report's `alkt_run status` row now state the result.
- **Census triage evaluation: held-out test PASS (second test).**
  `tools/census_triage_eval.py` and doc/CENSUS-TRIAGE-EVAL.md; FASTag's
  output is unchanged. On 8 runs from 8 PRIDE projects (7 evaluable) a
  semi-enzymatic Sage search identified 10.9 % of the `-census_ids` triage
  candidates against 2.0 % of the other unidentified spectra (rate ratio
  5.32, 95 % CI 2.59-8.25; gain over the peak-count baseline +0.023).
  Against an open search the candidates are not better than the peak-count
  baseline. The first test FAILED and stays on record in the doc.
- **c/z• preprocessing: charge-reduced peaks re-filtered against the
  precursor cut (issue T25).** Peaks were cut at the precursor (neutral mass
  + proton + 1.5 Da) before deisotoping only, so a peak the deisotoper moved
  to the 1+ scale could land above the cut and be tagged. Under
  `-ion_series cz` (and `auto` on electron-activated spectra) such peaks are
  now dropped after deisotoping. c/z• output can change; b/y output
  (the default) is byte-identical to 1.12.
- **Shipped proteomes (backlog item 24).** The bundles (CMake install, the
  Linux, macOS and Windows release bundles and the Homebrew casks, which
  install the macOS image) carry the reviewed entries of the UniProt 2026_04
  reference proteomes of human, mouse, yeast and E. coli
  (`share/FASTag/alkylation`, about 17 MB, CC BY 4.0). `-alkylation_proteome
  auto|human|mouse|yeast|ecoli` now uses them instead of stopping with exit
  code 6. The alkylation report gains a `database_release` row for a shipped
  proteome; FASTag refuses a shipped file whose FASTA sha256 or entry count
  differs from its manifest (exit 3). The shipped proteomes need
  `-tag_length 8` (human, mouse) or 7 (yeast, E. coli): at the default no tag
  places, the log warns, and the report gives the reason `tags_too_short` and
  an `alk_run min_tag_length` row. Reports on `-recon_fasta`, `-fasta` or a
  FASTA path are unchanged. `tools/fetch_proteomes.sh` regenerates the files.
- **`-label_discovery_out` (experimental, opt-in; held-out test FAILED):**
  database-free label discovery. Reports every N-terminal, K, R or
  C-terminal mass offset the tag flanks carry, known or not, explained by
  residues, the known labels (TMT, TMTpro, iTRAQ4/8, dimethyl, SILAC Lys4/6/8
  and Arg6/10) or Unimod, with a label call (format 3,
  doc/LABEL-DISCOVERY-REPORT.md; design doc/DESIGN-label-discovery.md).
  Advanced options `-label_discovery_max_flank` (at most 1500 Da), `_depth`,
  `_min_spectra`, `_min_share`, `_window_n`, `_window_c` (at most 0.05 Da)
  and `_unimod_top`. Every other output is byte-identical with the option
  off or on (the `-out_spectra` provenance leaves the options out).
  Held-out, 190 public runs, scored once on 2026-11-10 (acceptance/1.13
  PREREG-labeldisc.md): P1 FAIL, 6 of 150 label-free runs got a label call
  (4.0 %; the criterion was 0); P2 FAIL, 96/190 runs right against 150/190
  for "always label-free"; P3 PASS, 96 against 91 for `-label_out`'s
  `label_call` (sign test p = 0.33). Do not rely on the call as free of
  false label calls.
  Added after that test, and not covered by it: the `ld_reporter` section
  counts TMT and iTRAQ reporter ions in the high-resolution MS2/MS3 scans.
  A clear reporter signal sets the label family, missing reporters remove
  an isobaric label call (`no_reporter_ions`), and a no call on a run with
  ion-trap MS2 scans is reported as `low_resolution_ms2`. Thresholds were
  set on the 99 development runs (86 right instead of 85).
  Format 3 adds the `ld_pair` section: precursor pairs at the Lys8 and
  Arg10 spacings call SILAC (`basis` `precursor_pairs`), also on runs with
  ion-trap MS2, and a run with few tags, no reporter ions and no pair
  signal is called label-free (`basis` `absence`). On the development runs
  93 right instead of 86. A sample labelled in one
  channel only is read as label-free by the absence rule.
  Format 4 changes one rule of `ld_pair` (no new row, column or
  threshold). A call of SILAC labels only gains `K:Lys8` and `R:Arg10`
  when the pairs show both and the call lacks them (`basis` with the suffix
  `+precursor_pairs`); a call with any other label is not changed. It was
  set on the development runs: six SILAC calls change
  (three to the labels their submitters state, e.g. PXD066890 `K:Lys8` to
  `K:Lys8+R:Arg10`; three triple SILAC runs gain the missing heavy labels);
  the class of no run changes (96 of 96 audited runs right). Under the
  reporter gate `unclear` no absence call is made.
  Formats 2 to 4 FAILED their held-out test (`acc113r/labeldisc3`, 163
  runs, 3 of 9 criteria; see README, Validation).

## 1.12.2 (2026-11-10)

Faster mzML reading and acquisition check; no output changes. Defaults,
options and the frozen acquisition-check thresholds are unchanged.

- **Faster mzML reading.** 1.12.0 parsed every 1.12 metadata field of
  every spectrum (type, filter string, activation, possible charges, the
  isolation-target meta value), 4-6 µs per spectrum (+12% read time)
  where the tagging loop needs only some of them. A read now fills only the
  fields its caller uses, and the searches inside a spectrum stop at the
  end of the element they look in. Read time is back to 1.11.0's
  (single core: 44.9 µs per spectrum against 46.0-46.8 for 1.11.0 and 52.0
  for 1.12.0 on PXD003531; 39.9 against 39.6-40.2 and 43.9 on PXD047793).
- **Faster acquisition check.** On mzML the probe reads its spectra in
  parallel over `-threads`, one reader per thread, and parses only the
  fields the check uses. It reads the same spectra in the same order and
  stops at the same one, so the call, the `Acquisition check:` line and
  `-probe_input` are unchanged.
- Measured on ibminode05 (AMD EPYC 7763, idle), matched settings, median
  of 5 interleaved runs, wall against 1.11.0: PXD003531 at 1 thread +2.1%
  (1.12.0: +7.8%), at 32 threads +0.0% (1.12.0: +31%), PXD047793 at 32
  threads +1.4% (1.12.0: +4.5%). Tags equal 1.12.0's and 1.11.0's in every
  run.
- **#15 `-ion_series auto`: INCONCLUSIVE.** Scored once on held-out Orbitrap
  ETD runs (PXD024621, PXD009208) against MSFragger 4.4.1 c/z• identifications
  at 1% FDR: on ETD spectra correct rank-1 tags rise from 0.9% under `by` to
  82.2% (+81.4 points, 95% interval 79.5-83.2; 5,313 peptide clusters), and
  collisional spectra are byte-identical. The non-inferiority cells for 3+ and
  4+ collisional spectra are empty (every HCD spectrum of PXD024621 is 2+), so
  the default stays `by`. The README now recommends `auto` or `cz` for ETD/ECD
  data. The ion-trap sets of the first preregistration were replaced by
  Orbitrap sets before any run.
- **#7 raw-DIA check, release test E7-03: FAIL** (scored once on a fresh PRIDE
  sample; the default stays `-acquisition_check refuse`). diaPASEF and Astral DIA
  were refused 12/12 each, Orbitrap DIA 7/12 and SWATH 10/12 (< 90%); 8 of 202
  must-pass files were refused (upper 95% bound 7.0%), all from Astral projects
  labelled DDA; pseudo-DDA passed 37/37. A post-hoc reading that some of these are
  label errors is a hypothesis, not a re-score (doc/ACQUISITION-RELEASE-TEST.md).
  Override a wrong refusal with `-acquisition_check warn` or `off`.

## 1.12.1 (2026-11-08)

Documentation and packaging only: no code, default or output changes. The README now
gives the held-out acceptance results of the 1.12 options (Validation,
"Held-out acceptance of the 1.12 options"). Each item was preregistered
and run on held-out public data; #2, #4 and #9 were scored once. #6 was
scored twice: once on item06-H1-r2 (INCONCLUSIVE, PXD001473 without truth),
then, by a user decision recorded before the run, once more on the unused
high-resolution runs of the reserve sets item06-H2/H2r (PXD020394,
PXD055983) (FAIL). No configuration was
tuned on held-out data.

- **#4 tags on unidentified spectra: PASS.** On 9 ProteomeTools pools the
  rank-1 tag of a spectrum the database search does not identify is correct
  27.0 points above decoy chance (95% CI 23.7-30.7, margin 5). Not shown:
  that the precision on identified spectra transfers to unidentified ones
  (0.28 against 0.55 at E <= 0.01). `-diversity`: no benefit claimed.
- **#9 `-pick_profile auto`: FAIL.** The default stays `legacy`, and `auto`
  is not recommended. Ion trap (PXD009049): two charge-3 cells fail
  non-inferiority, the 4+ cells are underpowered, and `auto` tags fewer
  spectra at tag length 4 and 5. Orbitrap (two runs, PXD016519 Q Exactive
  Plus and PXD018024 Q Exactive HF; no Astral or TOF run was scored): all 9
  cells gain +10.5 to +32.0 points rank-1 correct, but on PXD016519 `auto`
  tags 567 fewer spectra at tag length 3 (15,987 against 16,554).
- **#6 `-unknown_charge infer`: INCONCLUSIVE, then FAIL.** The first
  scoring, on item06-H1-r2, was INCONCLUSIVE because PXD001473 has no truth.
  The second, on the unused high-resolution runs of the reserve sets
  item06-H2/H2r (PXD020394 Q Exactive Plus, PXD055983 Orbitrap Astral), FAILED: charge-call accuracy 0.745
  against 0.90, and non-inferiority fails in 3 of 18 cells, all 2+. Gains on
  3+, losses on 2+. The default stays `assume2`.
- **#2 `-complement_rule both`: INCONCLUSIVE** by rule 5: the truth of one
  Astral run (PXD074582) has 0 PSMs at 1% FDR. On the other runs endpoints
  (i)-(iii) fail descriptively. The default stays `same_charge`.
- **Not validated:** every other 1.12 option (#1/#10, #3, #5, #7 release
  test, #11, #15, #17) stays experimental. Low-resolution (ion-trap) MS2 is
  not validated for any 1.12 option.
- **Release packaging:** 1.12.0 shipped without the macOS downloads
  (notarization could not be validated). 1.12.1 ships them again: the release
  build retries Apple's validation service, and the release check of the
  GUI against the CLI follows the 1.12 GUI.

## 1.12.0

All defaults are those of FASTag 1.11, with one exception (#7 below). At the
defaults every output is the same as FASTag 1.11.0 byte for byte, with one
exception: a `-label_out` report gains five appended `label_call` rows, its
1.11 rows staying a byte prefix (#3a below; approved 2026-11-07). Every new
option is opt-in. No new option is validated on held-out data in 1.12.0:
the held-out acceptance runs of the 1.12 items have not been scored, so every
new option is experimental. The README's command-line reference describes
each option.

### Changed default

- **Raw DIA input is refused (#7).** `-acquisition_check refuse` is the
  default: a raw DIA run (MS2 "precursors" that are isolation windows) ends
  with exit code 11 before any output is opened, with one
  `FASTAG_REFUSED reason=raw_dia ...` line on stderr and the advice to make
  pseudo-DDA spectra first (DIAspeXtract, or diaTracer for Bruker .d). DDA,
  PRM and pseudo-DDA input are tagged as before. `-acquisition_check warn`
  tags raw DIA as 1.11 did, with a warning; `off` skips the check.
  `-acquisition_probe_spectra` (4000) sets how many MS2 the check reads.
  The rule was tuned once on 183 public data sets (one change: the
  periodicity threshold is 0.2, so converted raw diaPASEF, which writes the
  windows of a frame in a varying order, is refused too). Its held-out
  release test (a fresh PRIDE sample, registry E7-03) has not been run: the
  SCIEX SWATH files of that sample still need converting on Windows.

### Changed output when an existing option is given

- **`-label_out` gains a `label_call` section (#3a)**: five rows appended
  after the 1.11 rows, which stay a byte prefix. They give the label call
  prose-auto 0.1.10 makes from the counts (TMT, TMTpro, iTRAQ4, SILAC,
  label-free or no call).

### New opt-in options

- **Precursor charge and isotope hypotheses (#6, experimental):**
  `-unknown_charge assume2|enumerate|infer` (default assume2, as 1.11),
  `-charge_min` (2), `-charge_max` (4), `-charge_infer_margin` (2),
  `-isotope_error` (0). A charge in the file header is never replaced.
- **Complement rules (#2, experimental):**
  `-complement_rule same_charge|precursor|both` (default same_charge),
  `-complement_tolerance` (0.02), `-complement_tolerance_unit Da|fragment`
  (Da), `-complement_tol_factor` (0.5), `-complement_midp` (off).
- **Profile centroiding (#9, experimental):** `-pick_profile legacy|auto|off`
  (default legacy: mzPeak only, as 1.11), `-pick_unknown_type` (off).
- **c/z-dot ion series (#15, experimental):** `-ion_series by|cz|auto`
  (default by).
- **Census (#11, experimental):** `-census`, `-census_out`,
  `-census_summary_out`, and the identifications join `-census_ids` (idXML
  or mzid with q-values), `-census_ids_fdr` (0.01), `-census_triage_evalue`
  (0.01).
- **Species call (decoy, #1, experimental):** `-species_call none|decoy`
  (default none), `-species_call_params`, `-species_call_min_units` (200),
  `-species_call_decoys` (5), `-species_pi0` (1). The shipped parameter table
  (`data/taxonomy/species_call.tsv`) is provisional, not fitted, and the
  development check of the decoy null failed on real runs (the decoy
  replicate counts are not Poisson around the modelled rate; KS p 6.7e-41
  over 1760 genus rows of 36 public FTMS runs), so `call`, `decoy_qvalue`
  and `lod` are not calibrated.
- **Species lookup in both orientations (#10, experimental):**
  `-species_orientation forward|both` (default forward). Under `both` the
  analytic `log_pvalue` and `qvalue` columns are NA; only the decoy columns of
  `-species_call decoy` (`decoy_qvalue`, `call`) carry a q-value, and they are
  not calibrated (see #1).
- **Chemistry v2 and the alkylation call (#3c-#3g, experimental):**
  `-digest_models_version shipped|v2`, `-digest_detection none|shipped`,
  `-digest_flank2 off|auto`, `-digest_min_confidence` (0, off),
  `-digest_calibration`; `-alkylation_out`, `-alkylation_proteome` (auto),
  `-alkylation_min_spectra` (10), `-alkylation_min_share` (0.6),
  `-alkylation_window` (0). At their defaults `-digest_out` is the 1.11 report.
  In 1.12.0 `-alkylation_out` needs `-recon_fasta` or a FASTA path in
  `-alkylation_proteome`: the shipped proteomes that `auto` (= human),
  `human`, `mouse`, `yeast` and `ecoli` name are not in this release, so the
  default `auto` and the names stop with exit code 6 (illegal parameters).
- **Protein shortlist and search hand-off (#5, experimental):**
  `-shortlist_out`, `-fasta_out`, `-shortlist_background`,
  `-shortlist_min_spectra` (2), `-shortlist_max_evalue` (0.1),
  `-shortlist_top` (0), `-shortlist_parsimony none|subset|greedy`,
  `-shortlist_gapped`, `-shortlist_decoy_affix`, `-shortlist_force`;
  `-search_config_out`, `-search_engine sage|comet`, `-search_config_template`,
  `-search_decoy_prefix`, `-search_precursor_tolerance` (10),
  `-search_precursor_unit` (ppm), `-search_isotope_errors` (0).
  NOT FDR-controlled. **The Sage and Comet configurations are only
  smoke-tested in 1.12.0:** `search_engine_smoke_test` ran Sage 0.14.7 and
  Comet 2026.03.0 on the configuration FASTag writes for the 139-spectrum
  E. coli fixture (both read it and report prsA/metK/rplF peptides), but no
  engine acceptance on real data has been run (registry A5-02), so the Comet
  key layout, the isotope_error mapping and the variable_mod slot format are
  still taken from the OpenMS adapters, not validated against the engines.
- **Mass shifts as search-engine configuration (#17, experimental):**
  `-search_shifts none|variable|offsets|both` (default none),
  `-search_shifts_out`, `-shift_max_variable` (3), `-shift_max_offsets` (10),
  `-shift_expand_sites` (off), `-shift_site_min_share` (0.2),
  `-shift_site_min_count` (10), `-shift_site_min_ions` (2). They add the
  run's mass-gap peaks (the `-massgap_out` peaks) to `-search_config_out` as
  variable modifications or Comet mass offsets; `-delta_out` and
  `-massgap_out` are unchanged with and without them. NOT FDR-controlled:
  candidates for an FDR-controlling engine, not identifications; that they
  improve identifications is not validated, and like the #5 hand-off the
  engine configurations are not validated against the engines on real data.
- **Machine interfaces for the desktop GUI:** `-probe_input <file>` (metadata
  as JSON lines) and `-dump_spectrum <nativeId>` (the peaks FASTag tags in one
  spectrum, as JSON lines). Both write no file and exit.

### Desktop app

The desktop app in 1.12.0 is the rebuilt GUI (pull requests #16-#31). The
command-line options above other than `-acquisition_check` are not in its
form yet: a GUI run uses their defaults. `-acquisition_check` is in the form
(Raw DIA check, under Spectra), so a raw DIA file can still be tagged from
the app with warn or off.

- **Runs (P1):** one event channel per run with phases and time left; a run
  never outlives the app (watchdog on macOS and Linux, parent-death signal on
  Linux, a kill-on-close job on Windows), and what a killed, cancelled or
  failed run left behind is offered for removal at the next start.
- **Linux desktop app (P1d):** a `.deb`, a tarball and a best-effort
  AppImage for Linux x64 (Ubuntu 22.04 / Debian 12 or newer, WebKitGTK 4.1).
- **New shell (P2):** a top bar with four views (Setup, Results, Batch,
  History) and a Help side panel with search; Setup starts from a task with
  step cards, presets stored as differences and Export INI; History keeps
  every run's exact command line, its settings and a Re-run.
- **Checks before a run (P2b):** the app reads the input's metadata through
  `-probe_input` and checks the settings against it, holds Run while it
  checks, and explains the exit-11 raw-DIA refusal with the DIAspeXtract
  command to copy. The Overview shows the CLI's calls; the Batch view has a
  summary table, majority flags, a summary TSV and folder input.
- **Tags browser (P3):** typed columns, cached orders, filters, an export
  job, Stitch/ALPS export, keyboard navigation, copy row and USI.
- **Viewers (P4):** a Spectrum tab (the tagged peaks through
  `-dump_spectrum`, with the tag's b or y ladder), Mass gaps & recon and Glyco
  tabs, and the SDRF comparison in the Batch view (organism by NCBI taxid,
  corrections TSV). The species report is parsed in the app; a `qvalue` of NA
  (`-species_orientation both`) is shown as uncalibrated, not as q = 1.

## 1.11.1

A desktop-app release: the command-line tool's behaviour and outputs are
those of 1.11.0.

- New logo and app icon (#11).
- GUI safety fixes (#13): at most 200 table rows in the DOM, a close guard
  while a run is busy, per-job batch logs, cleanup of partial outputs on
  cancel, last-used settings offered instead of applied silently.
- Smaller macOS download (#12): the disk image is LZMA-compressed (517 to
  295 MB); built on the macos-15 runner.
- Quick wins (#14): tags files open in file order at once and switch to
  E-value order when ranking finishes; parameter search (Cmd/Ctrl+K or /);
  instrument presets; File, Run and Help menus; Show in Finder for a run's
  outputs.
