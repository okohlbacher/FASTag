# FASTag desktop GUI

A cross-platform desktop front-end for the FASTag CLI, built with
[Tauri 2](https://tauri.app) (Rust backend + the OS's own webview) and React.
The CLI stays the source of truth: the GUI shells out to it, streams its
progress, and renders the tags, the species report and the digest, label and
mass-gap reports.

Tauri uses the OS's own webview rather than a bundled Chromium, so the app
itself adds only a few MB on top of what it carries; the release bundle is
dominated by the bundled CLI and its ~1 GB taxonomy (see Packaging), about
1.3 GB installed on macOS. The React frontend speaks to an abstract
`window.fastag` bridge (`src/api.ts`), which is the only surface the Rust
backend has to satisfy.

## First run

1. In **Setup**, step **Task** asks **What do you want to do?** Keep **Generate tags**
   (the default) and click **Continue with Generate tags ›**. It generates sequence tags
   from **all input spectra**, with per-residue confidence for downstream export. No FASTA
   is needed. To look at the output of an earlier run instead, click **Open earlier
   results…**.
2. In **Inputs**, click **Choose file…** and select uncompressed mzML or MGF, an mzPeak
   file, a Thermo `.raw` file or a timsTOF `.d.zip` archive, or drop a timsTOF `.d` folder on
   the window. The Linux AppImage has no Thermo reader: convert `.raw` with
   ThermoRawFileParser there. Other vendor formats need converting to mzML first, and the
   checks before the run read mzML, mzPeak and MGF only. Raw DIA needs conversion to
   pseudo-DDA spectra; see **Checks before the run** below the input.
3. Review those checks and the **Instrument** preset under **About these spectra**. It sets
   the fragment tolerance: 20 ppm for high-resolution MS2, 0.5 Da for ion-trap MS2. MS2
   spectra that the file marks as ion-trap (Thermo filter string `ITMS`, or the spectrum's
   instrument configuration) are tagged at the ion-trap tolerance (0.5 Da by default) regardless of
   the preset while **One tolerance for every analyser** is off (the default; Advanced › **Fragment tolerance by
   analyser**); turned on, the preset applies to every spectrum. The placement and mass-shift
   reports always use the preset's tolerance, as do all spectra not tagged at the ion-trap tolerance, so it must match the analyser that measured the MS2
   fragments. A hybrid instrument's name alone may not identify its MS2 analyser. A detected
   instrument is marked in the list and applied only when you choose it; **Custom** shows the
   tolerance and its unit.
4. **Settings** shows the task's main settings; every other option is under **Advanced**.
5. In **Outputs & run**, check the products, the **Output folder** and the **Run name**. By
   default the tags and the requested reports are written beside the input; **Change…**
   picks another folder. Existing outputs require confirmation before overwrite.
6. Click **Run**. Results opens on **Tags**. Select a row and choose **Open in Spectrum** to
   inspect its evidence, or **Export shown rows…** to save a filtered table.
7. **Export INI…** beside Run saves the current setup for the CLI; **Presets > Save as
   preset…** (on **Settings**) saves a reusable preset.

For **Stitch/ALPS reads**, the tags must reach the export's default minimum of 8 residues.
**Generate tags** starts at tag length 3 and extension 3, so a seed can grow to 9 residues;
only tags that actually reach the export minimum are kept. Lower the export minimum only if
shorter reads suit the downstream tool. Read exports use the whole file and their own
filters, not the Tags table's filters.

For a survey of the sample, choose **Characterize a run**: it reads **all input spectra**
and writes the species, digest, label, alkylation and glyco reports, opening on
**Results → Overview**. A species ranking is not a presence call, and "no call" or "not
assessed" does not establish absence. For a quicker look at a large run, set **Spectra to
read** to a share (fewer spectra vote, often too few for the alkylation call). **Run QC**
reports how the run was measured. For several files, switch **Inputs** to **Batch** (or
click **Add to batch** in **Outputs & run**); an SDRF (sample and data relationship format)
metadata table chosen there, or loaded in the **Batch** view, is compared with the reports.

A field that differs from the CLI default shows that default: **set by** the task or
preset when the value is theirs, **changed** when you changed it. The line above Settings names the task or preset the values came from and
whether they were modified; its **Reset** restores that task or preset, and **Presets >
Load FASTag defaults** restores the CLI defaults. Use **Help** (F1) for the searchable
guide, glossary and parameter reference.

## Layout

```
gui/
  src/                 React frontend
    App.tsx            the window shell: the top bar and the four views (Setup, Results,
                       Batch, History; Cmd+1..4), the Help side panel, close/overwrite
                       questions, shortcuts, menus, drops and the finish toast and notification
    shell/             TopBar.tsx (logo, view switcher, progress pill, theme, Help toggle),
                       HistoryView.tsx (the run record), AboutDialog.tsx, and dropRoute.ts
                       (what a drop drop.rs sorted does, and which view it lands on)
    styles/tokens.css  the D9 design tokens (ProSE structure, v6 logo colours), light, dark
                       and system on :root[data-theme]; tokens.test.ts pins them and their contrast
    app/               viewStore.ts (result tab and log drawer, one store per window),
                       theme.ts (the chosen theme), output-path and text helpers (paths.ts, format.ts)
    run/               useRun.ts (a run or batch, its log, progress and results) over one
                       reducer (runReducer.ts: jobs, RUN_START/EVENT/DONE/CANCEL_REQUESTED/
                       BATCH_ADD/BATCH_REMOVE/BATCH_OUT_DIR), each job's log in a store
                       outside React state (logStore.ts), RunBar.tsx, LogDrawer.tsx,
                       BatchList.tsx, the batch job naming (batch.ts), and the batch
                       summary: batchSummary.ts (rows and the majority rule),
                       useBatchSummary.ts (each done job's reports) and SummaryTable.tsx
    sdrf/              the Batch view's SDRF comparison (P4): sdrfTable.ts (an SDRF read and
                       written back byte for byte), taxonomy.ts (organisms by NCBI taxid over
                       nodes.dmp/names.dmp), compare.ts (the six fields and the corrections TSV),
                       useSdrf.ts and SdrfPanel.tsx; fixtures in src/fixtures/sdrf
    inspector/         the checks before and after a run (P2b): probe.ts (the -probe_input
                       contract and its parser), capabilities.ts (CLI features from --helphelp),
                       instrument.ts (instrument family and preset), checks.ts (the checks, the
                       exit-11 refusal), useInspector.ts and InspectorPanel.tsx
    results/           ResultTabs.tsx (Overview, Tags, Spectrum, Species, Digest, Mass gaps & recon, Glyco),
                       FailureBanner.tsx (over the tabs, or on the Batch view beside the queue), reports.ts,
                       species.ts (the parser of the -species TSV),
                       RunningPanel.tsx (the running state), OverviewPanel.tsx over
                       overview.ts (tiles, checks, suggested settings) and calls.ts (the
                       parser of the calls FASTag wrote); P4c: ReconView.tsx (Mass gaps &
                       recon), MassGapChart.tsx (the gap sticks with the bundled Unimod
                       deltas of unimod.ts drawn over them, the zoom and its range bar,
                       the Bins table), GlycoTable.tsx, DataTable.tsx (the shared
                       keyboard table) and tables.ts (readers of -recon_out, -delta_out,
                       the mzTab -recon_id_out and -glyco_out), tableStore.ts (the parsed
                       tables and their filters and sort, kept across tab switches)
    ParamField.tsx     one form field per manifest parameter
    ResultsTable.tsx   tags browser: virtualized table with filters, column choice and export,
                       a keyboard active row, copy row and copy USI, Open in Spectrum (Enter)
    spectrum/          the Spectrum tab (P4): SpectrumPanel.tsx (stick plot, ladder, the
                       spectrum's tags, prev/next), dump.ts (the one parser of -dump_spectrum's
                       JSON lines), ladder.ts (the tag ladder on the dumped peaks) and
                       support.ts (whether the CLI has -dump_spectrum)
    export/            denovo.ts: Stitch and ALPS reads, a byte-exact port of
                       tools/tags_to_denovo.py (its golden files in fixtures/denovo/),
                       the reference the test bridges convert with
    SpeciesPanel.tsx   species report
    Leftovers.tsx      the startup offer to remove files an unfinished run left (sweep.rs)
    DigestPanel.tsx    digest, label and mass-gap reports
    digestReport.ts    reader of the digest/label/mass-gap TSVs and the sequence-logo arithmetic
    SequenceLogo.tsx   SVG sequence logo (bits against a background)
    fixtures/          synthetic report TSVs for the tests and the browser preview; cli-1.12/
                       (real FASTag 1.12 output on public gate inputs) and probe/ (the probe
                       contract's fixtures), see fixtures/cli-1.12/README.md
    api.ts             the window.fastag bridge over Tauri invoke, one Channel per run, events + dialog/opener plugins
    runJob.ts          one run as the renderer tracks it: id made before invoke, Channel events and the reply merged
    paramUi.ts         PARAM_UI: one entry per CLI parameter (section or hidden, label, unit,
                       dependencies, overlays, help), the presentation of the manifest
    paramLayout.ts     the sections and every view of PARAM_UI the app uses; value and preflight checks
    params.generated.json   `-write_ini` dump of the tool (the source of truth for params)
    testing/           mock bridge for the tests and the browser preview (`npm run dev`),
                       the e2e bridge with its ?fixture= scenarios (Playwright build only),
                       and the shared test helpers (render.tsx: renderApp, click, pickSingle, ...)
    adversarial/       end-to-end GUI tests (see Tests)
    setup/             useSession.ts (the form's values, where they started, last-used offer, presets),
                       SetupForm.tsx (task chooser, four step cards), PlanFooter.tsx (plan,
                       diff, Copy command line, Export INI), the built-in tasks (tasks.ts),
                       presets as diffs and the v1 preset reader (presetDiff.ts), card and plan
                       text (plan.ts), parameter search (Cmd+K, "/"), instrument presets and the
                       species fixes (presets.ts), shortcuts and menu actions (shortcuts.ts)
    feedback/          in-app Feedback (see Feedback): the one capture path (capture.ts, domCapture.ts),
                       the frozen state (snapshot.ts, consoleRing.ts, scrub.ts), the dialog and the
                       mark-up editor (FeedbackDialog.tsx, MarkupEditor.tsx, shapes.ts, redact.ts), the
                       issue URL (issueUrl.ts), the schemas (schema/) and their validator (schemaCheck.ts)
    help/              the Help side panel (F1, Cmd+?): pages as data (content.tsx, faq.tsx, params.ts),
                       HelpView.tsx with its search (search.ts, over every page, the FAQ, the
                       glossary and the settings), the link store (link.ts) and the "?" links (HelpLink.tsx)
  scripts/             gen-params.mjs (parameter manifest), bundle-macos.sh (macOS resource tree for release bundles),
                       check-dist-clean.mjs (a release dist/ carries no mock or fixture code),
                       denovo-golden.mjs (the de novo golden files from tools/tags_to_denovo.py)
  testing/stub-fastag/ a sh stand-in for the CLI, for the Rust run-lifecycle tests and the
                       tauri-driver specs (it serves the G1 CLI's real --helphelp and dumps);
                       stub-fastag-1.11/ the same answering as FASTag 1.11.0 (no -dump_spectrum)
  e2e-web/             Playwright specs and their fixtures (see Tests)
  src-tauri/           Rust backend
    src/lib.rs         plugin setup and Tauri command registration
    src/fastag.rs      resolve/probe the binary, run it (its events to the job's Channel), cancel
    src/events.rs      RunEvent (Log/Progress/Phase/Done) and the batching: one Log{lines} per 75 ms or 500 lines
    src/progress.rs    phase labels from the CLI's output (tests/fixtures/stderr) and the ETA from a weighted rate
    src/outputs.rs     the files a run writes (from its argv); after a run that did not finish, says which
                       outputs are unchanged and which it left (never deletes at an output path) and
                       removes the run's own temporary files (the CLI's .fastag-tmp staging, .part/.qtmp)
    src/lifetime.rs    process lifetime: the one spawner thread every CLI child starts from, PDEATHSIG
                       (Linux), the per-run watchdog (Unix), the per-run kill-on-close job (Windows)
    src/sweep.rs       the marker (with a heartbeat) of a running run; at startup, interrupted runs
                       recorded and their leftovers offered for removal: only temporary files (.part,
                       a legacy .incomplete, the CLI's staged files) written while they went, never a
                       file at an output path
    src/close_guard.rs asks before a window close or Cmd+Q kills an active run
    src/guard.rs       never replace (owner decision 13): every export and save is a new file, written
                       to a part file and moved in by a no-replace rename (see "Exports on exFAT and FUSE")
    src/settings.rs    named presets (diffs) + last-used in a tauri-plugin-store file (settings.json
                       in the app config dir); migrates the v1 file once (kept as settings.v1.json.bak)
    src/ini.rs         Export INI: the run's argv as a temporary INI, merged by `FASTag -ini <tmp> -write_ini <out>`
    src/browser.rs     indexed million-row results browser: head read on open, index and
                       E-value order built in the background and swapped in (D5)
    src/feedback.rs    the feedback report store (report.json + screenshot.png per report), its caps and
                       the public export (<id>.feedback.zip); feedback_capture.rs: the native webview
                       snapshot, the platform and the run on screen
    src/app_commands.rs every command, the app manifest build.rs gives tauri-build: each needs a permission
                       in capabilities/default.json or capabilities/feedback.json
    src/menu.rs        File, Run, View and Help menus with their CmdOrCtrl shortcuts, and the
                       dispatch of a menu click (Quit and Close through the close guard)
    src/drop.rs        the window-wide drop zone: dropped paths sorted by type into one route
    src/notify.rs      the system notification when a run or batch finishes
    src/reveal.rs      ResolvedOutputs (every output, absolute) and Reveal / Open folder, limited to run outputs
    src/species.rs     FTX2 taxdb header read (the species TSV is parsed in TS, results/species.ts)
    src/report.rs      digest/label/mass-gap/species report read (as text)
    src/spectrum.rs    the Spectrum tab: spectrum_support (-dump_spectrum in --helphelp) and
                       spectrum_peaks (`-dump_spectrum <nativeId>` under the run's argv; LRU of 64)
    src/sdrf.rs        an SDRF's bytes, unchanged (never written), and the taxonomy dumps the species call reads
    src/inspect.rs     the CLI's options (--helphelp) and the metadata probe (-probe_input, run
                       only when --helphelp lists it; timeout and output cap)
    src/denovo.rs      the Stitch/ALPS export job: tools/tags_to_denovo.py ported (the same golden
                       files), one pass over the file, progress and Cancel, the reads to a .csv via .part
    examples/browser_bench.rs  the browser bench (bench/bench-<version>.json)
    tauri.conf.json    window, bundle, icons
    resources/fastag/  the bundled FASTag binary + share/ (dev: symlinks; release: real files)
```

## Develop

```bash
npm install
npm run tauri dev
```

`resolve_binary` (`src-tauri/src/fastag.rs`) looks for the CLI in this order:
`FASTAG_BIN` (if that file exists), then `resources/fastag/bin/FASTag` in the
app's resource directory. A release build stops there: without a bundled CLI
(and no `FASTAG_BIN`) it reports the CLI missing. A debug build (`tauri dev`)
adds two fallbacks: the same path under this crate's own `src-tauri/`
(compiled in as `CARGO_MANIFEST_DIR`), then `FASTag` on `PATH` (`FASTag.exe` on
Windows, which the Windows CLI zip does not contain: it ships `FASTag.bat` and
`FASTag.core.exe`, so there the `PATH` step finds nothing). For dev, point it
at a local build with `FASTAG_BIN=/path/to/FASTag npm run tauri dev`, or drop a
symlink at `src-tauri/resources/fastag/bin/FASTag`.

**The CLI must be the app's own version (owner decision 19).** `cli_version.rs`
reads `FASTag --version` (or, from a program without it, the `Version:` line
of its usage) and compares it with the app's version (`Cargo.toml`): equal
once SemVer build metadata (`+...`) is dropped, so the x.y.z core and any
pre-release suffix must match (`1.16.9` and `1.16.9-dev` do not). Every
version string of one commit is the same (CMakeLists.txt, Cargo.toml,
tauri.conf.json, package.json; the test `versions_of_app_and_cli_sources_agree`
holds them to it), so a dev build of the app and the CLI of the same commit
always match. Another version, or one that prints none, is refused with one
message naming both versions and the fix ("This app is FASTag 1.16.9; the
FASTag program it found is 1.16.6 (FASTAG_BIN=…). … set FASTAG_BIN to a FASTag
program of version 1.16.9."): the probe reports it (`BinaryInfo.versionMismatch`,
the title-bar chip and the message above Run), and `launch` (Run, a batch job,
a History Re-run), the option listing behind the input check and
`-data_paths`, the Spectrum tab and Export INI refuse to start it. The answer
is kept per binary (path, size, mtime, and device, inode and ctime on Unix
or creation time and a hash of the bytes on Windows) and asked again when it changes; the
window probes again whenever it gets the focus. There are no code paths for
older CLIs: no option is left out for one, and no dialog qualifies its
promises for one.

The bundled CLI gets its data folders explicitly (`src-tauri/src/data.rs`
`data_env`): `FASTAG_TAXONOMY_DIR`, `FASTAG_DIGEST_DIR` and
`FASTAG_ALKYLATION_DIR`, each the user's own when it names a folder, else
`resources/fastag/share/FASTag/<name>`. A CLI from `FASTAG_BIN` finds its own
(a build tree links `data/` beside the binary). When it has none beside it (a
build from before that, or with `-DFASTAG_STAGE_DATA_IN_BUILD=OFF`), a debug
build of the app gives it this source tree's `data/digest`, `data/alkylation`
and `data/taxonomy` instead; a release build never does. A debug build also gives a CLI that
has no taxonomy index of its own the one `tools/fetch_taxonomy_index.py` fetched (the folder
a build tree stages, `~/.cache/fastag/<data release>/share-FASTag-taxonomy`), so `-species`
runs without `FASTAG_TAXONOMY_DIR`; the Species panel and the check before a run report on
that same folder. Before a run, `data_status`
resolves the digest data and proteomes as the CLI does, and the check before
the run (`inspector/checks.ts`, `no-shipped-data-<option>`) blocks a mass-gap
report, digest report, database reduction or alkylation report whose file is
missing, with the folders searched and the fix.

`npm run dev` opened in a browser (http://localhost:1420) shows the React part
without the backend: a mock bridge stands in, and "open a report" loads the
fixture reports. A production build does not contain it.

### Exports on exFAT and FUSE (#174)

Exports and saves never replace a file (`src-tauri/src/guard.rs`, owner decision 13). The part file
moves into place with a rename that does not replace: `renamex_np(RENAME_EXCL)` on macOS,
`renameat2(RENAME_NOREPLACE)` on Linux, `MoveFileExW` without `MOVEFILE_REPLACE_EXISTING` on Windows,
else `link()` + `unlink()`. A volume with neither (exFAT, many FUSE mounts: USB sticks, SD cards,
network drives) gets the last resort, `copy_noreplace`: check-then-create. The destination is created
with `O_EXCL` (a file that appears first wins and is never touched) and the part is copied into it.
The trade-off, kept on purpose (decided in #174):

- An existing file is never replaced or written, on any volume.
- While the copy runs, the chosen name holds an incomplete file. If the app dies mid-copy it stays
  there, and an export under that name is refused until the user removes it. Help says so
  (FAQ `faq-export-partial`, linked from *Find your way around*).
- Cancel export does not interrupt this copy: `browser.rs` and `denovo.rs` commit after their own
  cancel checks.
- On a copy or sync failure the cleanup unlinks the destination it created. In theory another
  process could have renamed a file over that name in between; nothing guards that window.

A cancellable copy behind a "partial" marker name was considered and not done: the copy is the last
step of an export, short next to the export itself, and only on volumes that lack both calls.

## Build

```bash
npm run tauri build              # release .app/.dmg/.msi/.deb/.AppImage
npm run tauri build -- --debug   # faster, unsigned, for local checking
```

## Regenerate the param manifest

The UI form is generated from the tool's own `-write_ini`. After changing a CLI
parameter, refresh the manifest so the form stays in lockstep, and give each
new option its one entry in `PARAM_UI` (`src/paramUi.ts`): a section and help to
put it in the form, or `hidden` with the reason and help to leave it out
(paramUi.test.ts and the Help tests fail until every parameter has its entry,
and when an entry names a parameter the manifest lacks):

```bash
npm run params    # runs scripts/gen-params.mjs against the bundled binary
```

The bundled binary is gitignored; without it, name one:
`node scripts/gen-params.mjs /path/to/FASTag src/params.generated.json`. The
script replaces the manifest only once it is complete, so a missing or broken
binary leaves the old one in place. Do not redirect its stdout into the
manifest: the shell empties the file before the script runs.

## The window

Four views, switched from the top bar: **Setup** (the input, the parameters
and Run), **Results** (Overview, Tags, Spectrum when supported, QC, Mass shifts, Species, Shortlist, Triage, Digest and Glyco, each shown when its report exists, full width), **Batch** (the
queue, its run bar, the failure banner, the summary table and each job's log) and **History**
(every recorded run: input, status, duration, tags, outputs; Open, show the file in
the file manager, Copy command, load the settings into Setup with Undo, Re-run, Delete
record). Copy command
copies the command line exactly as the run was started, with the outputs at
their final paths; a cancelled or failed run is marked incomplete and does
not open. Re-run starts the recorded run again with the parameters it was
sent (not the form's), so its command line is the recorded one. It is
checked as Setup's Run is, on the files and the install as they are now
(owner decision 20, `inspector/preRun.ts`, the same checks the inspector
runs): a check that blocks starts nothing and History says why, with Open
its settings in Setup; red flags, D-03 and the outputs it would replace
are asked again in one question (other warnings are listed in it, never
asked alone), never answered from the run it repeats. A check superseded
by a newer one is asked again; an input that changes, or a FASTag program
replaced, while the question is open starts nothing. Delete record asks first and keeps its
files; the record of a run that did not finish is kept while it alone marks
a file that run left behind as incomplete. Run moves to
Results; the first file of a batch moves to Batch. The progress pill in the
top bar shows the job in flight (file, phase or percentage, ETA) and, outside
the view with the run bar or the running state, its Cancel. While a run goes,
Results shows its running state (file, phase, progress with rate and ETA,
Cancel, Show log). When a run or batch finishes while the
window is in the background, the system shows a notification; a toast
offers Open results.

A run of **Characterize a run** lands on the **Overview**; the other tasks land on their own report (Run QC on QC, Mass-shift survey on Mass shifts, Database reduction on Shortlist, Identifiability triage on Triage) or on Tags, with the Overview as a tab. The Overview shows
key figures (MS2 spectra, spectra with tags, tags, tags with E ≤ 1, glyco
flags), the calls FASTag made (protease from the digest report, top genus
from the species report, label from the `label_call` rows of `-label_out`,
cysteine mass-gap counts from a mass-gap report, which needs a FASTA; otherwise
"not assessed (needs a FASTA)"), the checks (the 1.12 acquisition check
line, a Da tolerance, electron activation) and suggested search settings,
each line naming its evidence (a call, a default, a preset or the run); the
variable modifications are Oxidation (M) only, a default, not measured (FASTag
does not suggest modifications from data, and the line points to the Mass-shift
survey). Every tile names its cutoff or caveat; the species ranking reads "too little
evidence" below the minimum the species call needs (200 spectra with taxon
evidence by default), and the other calls give FASTag's own no call with its reason. The Overview does not turn report counts into a call: `calls.ts`
only parses what the CLI wrote, and what an older CLI does not write reads
"not called" or "not checked" (detected from the rows and columns present,
never from the version string). A tile whose report the run did not write
offers to turn it on and run again ("Add FASTA and run again" for the
alkylation tile). Runs from FASTag's defaults land where they did before and
offer the Overview as a tab.

The **Batch** view adds files or a whole folder (**Add folder…**: the spectra
files directly inside it, as a dropped folder adds them) and can put every
output into one **output folder** (for inputs on a read-only share; the
reports follow the tags, and "Beside inputs" puts them back). Its **summary
table** has one row per job, read from the reports that job wrote: status,
tags, top genus, protease, label and alkylation, each cell as that run's
Overview states it, with its caveat as a tooltip. A call that differs from
its column's majority is marked ≠; a majority needs at least 3 jobs with a
call and more than half of them, and a no call, "too little evidence", a
ranking without call columns, a failed or a queued job never counts. A raw
DIA input that FASTag 1.12 refuses (exit 11) fails with the CLI's sentence.
**Export summary TSV…** (like every export and save, never over an existing file:
"A file with this name exists. Choose another name.") writes the table, cell for cell, with a `yes` column
after each call column where it differs.

**Load SDRF…** (or an `.sdrf.tsv` dropped on the window) compares each job
with its SDRF rows, matched by `comment[data file]` (the input's name, else
the input the CLI's reports name; spectra and archive extensions aside), on
organism, cleavage agent, label, modification parameters, instrument and
fragment tolerance. Only FASTag's output counts: the summary's calls (a no
call or "too little evidence" is never a difference), the instrument the
input names and the run's tolerance (the reports' meta and run rows), and the
run's fixed modifications (its log; the GUI does not use the separate CLI
`-alkylation_out` call for this comparison). A
converter's generic instrument term ("Thermo Fisher Scientific instrument
model") counts as no instrument name: the instrument_model row is read
instead, else the field is a no call. Fragment tolerance and modifications are
settings of the run, not measurements: where they differ from the SDRF the
table shows "≠ run setting differs", a hint on how the run was set up, which
is never a difference and never a correction. A log that dropped its first
lines (the GUI keeps the last 5000) and with them the "Modifications:" line is
a no call, not "none". The organism is matched by NCBI taxid through the
`nodes.dmp`/`names.dmp` next to the index: a genus call "Homo" against an SDRF
"Homo sapiens" is consistent at genus; so is an SDRF taxon above genus that
contains the call ("Hominidae", "Bacteria"). Only the call (the top genus)
counts: an SDRF organism the species report calls present only below it (a
keratin "Homo" under a yeast call) differs, unless the SDRF lists several
organisms for the run (a mixed sample), where it is "~ present, not called"
and no correction; an organism the taxonomy does not hold is "not
checkable". A label call joins its labels with "+" (TMT+SILAC): the field
matches when every SDRF label is one of them; an SDRF iTRAQ8plex against a
TMTpro call is "not checkable" (the same mass, as the CLI says), and an
instrument given by accession only (no NT=) is "not checkable" too. A cell
that opens with a quote holds a line break only when its row then has the
header's width; otherwise it is read as written, up to the next tab. The
summary gains an SDRF column, and **Export SDRF corrections TSV…** writes one line per difference with the
report row it came from; it is a function of the SDRF, the reports and the
taxonomy alone (the log only feeds the modifications, a run setting that is
never written there; pinned by a golden test), so the same TSV follows from a
cluster run's reports. The SDRF is read byte for byte and never
rewritten: both exports of the Batch view (the corrections and the batch
summary) refuse the SDRF's own path, in the panel and in the backend (`summary_write`'s protect list, which also catches another spelling
or a link to the same file).

Setup has four steps: **Task**, **Inputs**, **Settings** and **Outputs & run**. Step
**Task** offers seven tasks in three groups: **Generate tags** (selected at start: all
spectra, with the per-residue confidence column, extension 3), **Characterize a run**
(species with extension 2, digest, label, alkylation and glyco reports, all spectra), **Species**, **Mass-shift survey** and **Database reduction**, then **Run QC**
and **Identifiability triage**. Each tile states its question, what it gives, when to use
it and when not; **Continue with … ›** confirms it. **Inputs** takes one file or a
**Batch**, the task's required and optional input files, and **About these spectra**
(the **Instrument** preset and the task's sample settings). **Settings** shows the task's
main settings, with every other option under **Advanced**; settings that only a section's
switch turns on (species, glyco, a FASTA, reconciliation) stay hidden until it is on.
**Outputs & run** lists the products to write, the output folder and the run name, and
the command line. The action bar holds the plan, **Copy command line**, **Export INI…**
and **Run**. The **Presets** menu (in the header of every step) loads a saved preset or
**Load FASTag defaults**; on Settings it also offers **Save as preset…**. Choosing a task
or a preset replaces the form; **Undo** brings back what it replaced, and **Reset**
returns to the task or preset after changes. **Continue last run** loads the settings of
the last run, **Open results…** opens existing output without a run.

A preset stores only what differs from the task or defaults it was saved
over, and no paths: input files (a FASTA, a taxonomy) are left out, and a
report is stored by its name (`digest.tsv`), written beside each input.
**Export INI…** writes the parameters a run would use as a TOPP INI: the GUI
writes them to a temporary INI and lets the CLI merge it into its defaults
(`FASTag -ini <tmp> -write_ini <file>`), so `FASTag -ini <file>` runs with
the same effective parameters (`-progress`, which the GUI adds for its
progress bar, is left out). Presets and the last-used offer are kept with
tauri-plugin-store in `settings.json` in the app config folder; a settings
file of an earlier version is migrated on the first start, every preset
kept, and the old file stays beside it as `settings.v1.json.bak`.

The **Species** tab labels its headline **Top-ranked taxon**: the taxon with
the most ranked evidence, which need not have a CLI presence call. A tie
reads **No single leader**. When an opened report contains the optional
species call columns, **CLI call** shows each reported status separately
from the counts, with its reason on hover. The relative bars are evidence
ratios, not probabilities. The **Glyco** tab displays the oxonium-ion report;
it is not necessary to open a spreadsheet to inspect it.

The GUI's **Alkylation** summary uses cysteine counts from the mass-gap
report, not a reagent call. The CLI's separate `-alkylation_out` can make a
call, but that experimental option is not in the form or this summary.
The settings reference under **Not in the form** documents such CLI-only
options, including label discovery; their presence in Help does not enable
them for a GUI run.

The **Tags** table opens in file order and swaps in the E-value order when
it is ready. Its rows can be walked by keyboard: the arrows, Page Up/Down and
Home/End move the active row (a roving tabindex: the active row is the
table's one tab stop), Cmd+C copies it (its shown cells, tab-separated) and
Cmd+Shift+C its USI (from the `usi` column, `-usi_collection`); **Copy row**
and **Copy USI** do the same. The spectrum filter's placeholder is the first
spectrum ID's scan, frame or index part. **Export as** writes the table (TSV,
or CSV for a name ending in .csv: the shown rows, columns and order) or, for
a file with the `res_conf` column (`-res_conf`), **Stitch** or **ALPS**
reads: exactly what `tools/tags_to_denovo.py --format stitch|alps --top-n N
--min-length L` writes from the whole file, by default the best tag of each
spectrum of at least 8 residues. The table's filters do not apply to reads.
The reads export is a job like the table export: the backend (`denovo.rs`,
checked byte for byte against the script's golden files) reads the file once,
with no size limit, and shows its progress in MB read with **Cancel export**;
a cancelled or failed export leaves no file. For a run's output without
`res_conf`, **Re-run with per-residue confidence** runs the same input again
with `-res_conf` on.

Help is a side panel beside any view, with a search over every page, the
troubleshooting entries, the glossary and the settings reference. **Results
and workflows** explains Overview counts and evidence, batch summaries,
SDRF comparisons, History actions and the Mass shifts viewer, including
their missing-evidence states and limits.
Each explanatory page has an **On this page** contents list. Search includes
page titles, parameter defaults and limits, and the expandable CLI descriptions.
Parameter entries state their allowed values and explain when an option is
managed by the app, uses a dedicated control, or is command-line-only.
In Search Help, Esc clears the query first; pressing it again closes Help.

Files dropped anywhere on the window go by type: one spectra file to the
input, two or more (or a folder) to the batch, a FASTA to `-fasta`, a
`.taxdb` to `-taxdb`, a tags TSV to Results, a digest, label or mass-gap
report to the Digest tab, a recon or delta table or an mzTab `-recon_id_out`
to Mass shifts (an idXML or mzid one is named with a pointer to the
mzTab form), a glyco report to Glyco and a species report to the Species tab. Nothing is
taken while FASTag runs. An SDRF goes to the Batch view's comparison.

Large tables: the recon, delta, mzTab and glyco tables are read through
`report_text` (report.rs), capped at 128 MB; an opened or dropped file is
first told apart by its first 64 KiB (`report_head`), so it is read whole
once. Parsing a 50 MB table (810,738 glyco rows or 402,313 recon rows, the
PXD014764 rows repeated) took 0.18 to 0.25 s and 80 to 130 MB of heap
beyond the text in Node 26 (V8, vitest) on an M4 Max; the IPC transfer of such a
string is not measured. A larger table shows "too large" and opens only in
a spreadsheet; a larger `-recon_id_out` mzTab is listed under Identification
files with Open and Show in Finder (Show in Explorer, Show in folder) (the error starts with `too large to show`,
report.rs `TOO_LARGE_PREFIX`).

Themes: System (the default), Light and Dark, from the top bar or View >
Theme; the choice is remembered on this machine. Text uses the system UI
font; IBM Plex Mono is bundled for sequences and IDs.

## Inspector

The inspector checks a spectra file before a run and the run after it
(GUI-DESIGN 3 S1, P2b). The GUI reads no spectra file itself: before a run
everything comes from the CLI's metadata probe, after a run from the reports
and the log lines FASTag wrote. Every check names its evidence and its Help
entry.

- **Blocks the run** (Run disabled): no MS2 spectra; raw DIA, which FASTag
  1.12 refuses with exit code 11 (the check shows the DIAspeXtract command to
  run first).
- **Red flag** (Run waits for the fix or "Run anyway"): ion-trap MS2 with a
  ppm tolerance (fix: Ion trap CID 0.5 Da), profile MS2 in mzML or MGF input
  (FASTag centroids mzPeak input itself; for mzML it names `-pick_profile
  auto`), species detection with a tolerance in Da.
- **Warning**: a stale or missing mzML index (FASTag scans the file instead;
  results are the same: a deviation from GUI-DESIGN S1, which lists the stale
  index as a red flag), electron activation (ETD, ECD, hybrids), a FASTA
  without decoys, a DIA-like acquisition FASTag still tags.

Run also waits while the checks are not known yet ("Checking the input with
FASTag…": `--helphelp`, then the probe). A probe error or its 60 s timeout
releases Run as "Not checked before the run". The spectra file is probed once
per input; the FASTA is probed separately, once its field has stayed
unchanged for 0.7 s and names a FASTA file, and a newer probe kills the
superseded CLI child in the backend. The MS2's Thermo filter strings decide
first (1.16.4: the probe's `ms2_filter_itms` and `ms2_filter_ftms`): when
most probed MS2 say `ITMS` the run is ion trap, when most say `FTMS` it is
high-resolution and gets no ion-trap warning, whatever the instrument
configurations name. An ion-trap run by its filter strings at a ppm tolerance
gets a warning, not a red flag, while One tolerance for every analyser is off: FASTag tags
those MS2 at `-fragment_tolerance_itms` anyway. Otherwise the instrument family is the CLI's
`ms2_analyzer` where it names one; by name only an instrument without a
second analyser (LTQ XL, LTQ Velos) is an ion trap, while the hybrids (LTQ
Orbitrap, Orbitrap Elite, the Tribrids, LTQ FT, LTQ FT Ultra) need the
analyser or FASTag's low-resolution warning. A hybrid's analyser counts only
when the MS2 reference its configuration (`ms2_analyzer_from` `spectra`):
from the run's default configuration (`run_default`) it is whatever single
analyser the converter listed, so the hybrid stays undecided, and at a ppm
tolerance the checks warn that its MS2 may be ion trap
(test/fixtures/Ecoli_MS2_small.mzML: LTQ Orbitrap XL, ITMS CID MS2, one
configuration naming the orbitrap).

The instrument the probe or the digest report names proposes a preset,
marked "(detected)" in the instrument list; nothing is applied until it is
chosen. After a run, the digest report's `meta instrument` rows and FASTag's
low-resolution warning flag an ion-trap run at ppm, with "Re-run with
0.5 Da". FASTag warns only when ion-trap spectra were tagged at the ppm
tolerance: those the file does not mark as ion-trap, or all of them with
`-uniform_tolerance` (One tolerance for every analyser). A run FASTag refuses as raw DIA (exit 11, `FASTAG_REFUSED
reason=raw_dia`) shows that reason and the DIAspeXtract command instead of a
generic failure.

The input check runs `-probe_input` when `--helphelp` lists it (the CLI of the
app's version does; one that cannot answer lists nothing): without it the
inspector says "Not checked before the run" and guesses nothing; the checks
after the run work on any digest report.

**Probe contract** (format 1; the parser is `src/inspector/probe.ts`, the
fixtures are `src/fixtures/probe/`):

    FASTag -probe_input <file> [-acquisition_probe_spectra <n>] [-fasta <file>]

- Reads metadata only, through FASTag's own mzML, mzPeak and MGF readers
  (also gzip-compressed: `.mzML.gz`, `.mgf.gz`, from 1.24, streamed and
  decompressed only as far as the spectra the probe reads: the acquisition
  probe's, and for mzML at least the first 5,000); writes no file and needs
  no `-in` or `-out`. A `.gz` probe that stops before the end gives `spectra`
  `ms1` and `ms2` null with `whole_file` false and `spectra_read`, and
  `index` `not_checked`; its other records are those of the plain file.
- Exit 0 whenever the file could be read, whatever it holds (raw DIA too:
  the probe never refuses); an unreadable file exits as a run would (1 to 4,
  or 6 for a format it refuses) with the reason on stderr. The app shows
  exit 5 (cannot write) as "Not checked before the run", not as an
  unreadable file.
- Vendor input (1.24): the spectra of a Thermo `.raw` or a Bruker `.d` /
  `.d.zip` that this build can read are not probed. The probe checks the
  layout alone (a `.raw` starts with the Thermo RAW header; a `.d` or `.d.zip`
  holds an `analysis.tdf`) and exits 0 with the `probe` record (`file_format`
  `Thermo RAW` or `Bruker TDF`, `status` `not_probed`, and a `reason`), the
  `fasta` record with `-fasta`, and `end`; the other records are absent, so
  their checks say "not checked". A `.raw` or `.d` that fails the layout
  check (a Waters `.raw` folder, an Agilent `.d`) exits 3 with the reason on
  stderr, as the run would. A build that cannot read the format (no Thermo
  reader or timsTOF support; 1.24: the Thermo reader's managed files or its
  .NET runtime missing, as in the Linux AppImage) exits 6 with a message on
  stderr that starts "this build cannot read", the run's own message, and
  prints nothing on stdout. Before 1.24 every `.raw` and `.d` exited 6. The
  app shows `not_probed` (and 1.23's exit-6 "does not read ... yet") as "Not
  checked before the run" and holds nothing; it shows "this build cannot
  read" as a red flag with that message.
- stdout is JSON lines only, one object per line with a `record` key, first
  `{"record":"probe","format":1,...}`, last `{"record":"end"}`:

| record | fields |
|---|---|
| `probe` | `format`, `version`, `input`, `file_format` (`mzML`, `mzPeak`, `MGF`; `Thermo RAW`, `Bruker TDF` when not probed), `compression` (`gzip`, for a `.mzML.gz` or `.mgf.gz`; absent otherwise), `status` and `reason` (vendor input only: `not_probed`) |
| `instrument` | `name`, `model` (CV names or null), `ms2_analyzer` (CV name of the analyser of the instrument configuration most MS2 reference, or null), `ms2_analyzer_from` (`spectra`, `run_default` or null), `ion_mobility` (`1/K0`, `drift`, `FAIMS` or null), `ms2_filter_itms`, `ms2_filter_ftms` (1.16.4: probed MS2 whose filter string names ITMS / FTMS) |
| `spectra` | `ms1`, `ms2` (whole file; null when a `.gz` probe stopped early, 1.24), `ms2_probed`, `ms2_centroid`, `ms2_profile`, `ms2_type_unknown` (of the probed MS2); `whole_file` (false) and `spectra_read` only when a `.gz` probe stopped early |
| `activation` | `of`, `collisional`, `electron`, `hybrid`, `unknown` (the RunMeta activation classes, of the probed MS2) |
| `index` | `state`: `ok`, `stale`, `absent` or `not_applicable`; `not_checked` (1.24) when a `.gz` probe stopped early, which the app reads as not checked |
| `acquisition` | `mode` (Acquisition::modeName), `why` (the reason of the "Acquisition check:" line), `warn`, `refuse` (true exactly when `-acquisition_check refuse` would exit 11), `windows`, `median_width` (as in the `FASTAG_REFUSED` sentinel) |
| `fasta` | with `-fasta` only: `path`, `proteins`, `decoys`, `decoy_affix` |

- Unknown records and fields are ignored; a missing record leaves its checks
  "not checked". A probe of a higher format, or one without its `end`
  record, is not used.

## Feedback

**Feedback** at the right of the top bar (beside Help: the persistent chrome every view shares, while the
bottom right holds the toasts and the log drawer), Help › Send Feedback… and Cmd/Ctrl+Shift+F share one
capture path (`src/feedback/capture.ts`): one capture per window at a time, taken before the dialog opens,
with the state frozen at that moment. The screenshot is the webview's own snapshot of the visible
viewport (`feedback_capture`: WKWebView `takeSnapshotWithConfiguration`, WebView2 `CapturePreview`,
WebKitGTK `webkit_web_view_get_snapshot`; no OS permission, no other window), awaited off the UI
thread with a 5 s timeout. When it fails, the DOM rasteriser `@zumer/snapdom` (pinned) draws the
viewport (no web fonts or network fetches, password fields hidden) and the capture is marked
`degraded` with the reason; when both fail, or after 5 s, the report is text-only and says why. The
PNG crosses the IPC as raw bytes in one binary frame each way (`feedback/frame.ts`), not as JSON numbers
or base64. Images are scaled to at most 2,560 px on the long side and 8 M pixels before they are
shown; the backend refuses larger ones.

The dialog takes kind, title, description (and steps, expected and actual for a bug); **Mark up…**
draws numbered rectangles, arrows, pen lines, text labels and redactions, each also in a list with
x/y/w/h fields, Add and Delete, so every shape can be made and moved by keyboard; "Click two corners"
draws a box without dragging; undo/redo. Redactions are mapped to image pixels, rounded outward and
filled opaque after every other shape, and the image is encoded afresh; the raw capture and the undo
history stay in memory and are gone on Done (a failed flatten drops the screenshot).

**Save** writes `<app_local_data_dir>/feedback/<YYYYMMDDTHHMMSSZ>_<id8>/report.json` (schema
`fastag-feedback/1`, `src/feedback/schema/report.schema.json`, enforced by `src-tauri/src/feedback.rs`)
and `screenshot.png`, through a temporary folder renamed into place, never over a report. The id
(UUID v4) and the time are the backend's. Nothing is sent. The report holds the app version, full
commit, dirty flag and build date (from git at build time, `scripts/build-info.mjs`; "unknown"
without git), the engine (version, bundled or `FASTAG_BIN` override, size), the platform, the window,
the view as machine ids, the settings from the manifest's allow-list as typed values (a path becomes
`{role, ext}`, free text is dropped), the run on screen with its command line redacted, and the
last 50 errors and warnings, scrubbed (home folder, user name, e-mail, URL credentials and tokens,
`ghp_`/Bearer tokens, UNC and OneDrive paths). The store holds at most 200 MB; reports older than 180
days are removed when it is listed; Saved reports… (and About › Feedback reports…) reveal and delete
them.

Sharing is the second step. The backend builds the public export (`export.json`,
`fastag-feedback-public/1`, `src/feedback/schema/feedback-public.schema.json`, which must stay identical
to the intake's `doc/feedback/feedback-public.schema.json`) fresh from typed fields, zips it with the
screenshot if included into `<id>.feedback.zip`, and the dialog shows it field by field. The
screenshot (when there is one) and diagnostics are included by default, the log is off; each can be
unticked. After the confirmation that it becomes a public GitHub
issue, **Open issue draft** opens
`https://github.com/okohlbacher/FASTag/issues/new?template=feedback.yml&title=…&report-id=…&kind=…`
(text fields only, under 2 KB; the opener is scoped to that endpoint in
`capabilities/feedback.json`) and reveals the zip; **Copy diagnostics** copies `export.json`;
**Mark as submitted** takes the issue's address. No token is in the app.

Tests: `src/feedback/*.test.ts(x)` (the scrubber corpus, the allow-list, the capture path, the
redaction at DPR 1, 1.5 and 2 and fractional display scales, the schemas, the issue URL, the dialog),
`e2e-web/specs/feedback.spec.ts` (Chromium and WebKit: mark up, redact, save, the saved PNG's
redacted pixels, the preview against the export), and `cargo test feedback` (store, caps, ids,
symlinks, status, zip, the golden export `src/feedback/fixtures/export.golden.json` that the
TypeScript port in the test bridges must match).

## Shortcuts

Cmd on macOS, Ctrl on Windows and Linux; the same items are in the native
File, Run, View and Help menus.

| Keys | Action |
|---|---|
| Cmd+O / Cmd+Shift+O | Open spectra / open a tags TSV |
| Cmd+Enter | Run (or run the batch) |
| Cmd+. or Esc | Cancel the run (asks first; Esc not in a text field) |
| Cmd+E | Export the shown rows (or the reads, with Stitch or ALPS chosen) |
| ↑ ↓, Page Up/Down, Home/End | Move the active row of the Tags table |
| Cmd+C / Cmd+Shift+C | Copy the active row / its USI |
| Cmd+1 .. Cmd+4 | Setup, Results, Batch, History |
| Cmd+? (F1, ?) | Help |
| Cmd+K or / | Search parameters by name, flag or help text |
| Cmd+Shift+F | Feedback (Help › Send Feedback…) |
| Cmd+W / Cmd+Q | Close the window / quit (both ask first while a run is active) |

## Browser bench

    cd gui/src-tauri
    cargo run --release --example browser_bench -- big.tags.tsv > ../bench/bench-<version>.json

Each mode runs in its own process (its peak RSS is its own): `firstcut`
(head read, index, E-value order), `typed` (the P0b typed-column prototype:
filter time, peak memory, export throughput), `p3` (the P3 browser through
the app's own open, query and export paths: filter changes, a cached page,
the best tag per spectrum, export unsorted and sorted as TSV and filtered as
CSV, and the peak RSS of all of it), `sort` (the first sort by tag, spectrum
and length, and a cached one) and `cold` (first rows from a copy written
with F_NOCACHE, so not in the page cache, opened in a fresh process; macOS).
bench/bench-1.12.0.json holds the P0b numbers (with v1.11's `today` and
`verify` modes, whose build_view is now the test oracle only) and
bench/bench-1.16.0.json the P3 numbers.

The tags browser (src-tauri/src/browser.rs) keeps per file the row index,
one cached order per sort column, and typed columns (length, database hit,
spectrum as a dictionary) read in one parallel pass after the E-value
order: a filter change reads nothing from the file. Pages are read in
coalesced spans. Export runs as a job with progress and cancel
(`results_export` answers with a job id, `results_cancel` stops it), as TSV
or, for a name ending in .csv, RFC 4180 CSV; the rows go to `<name>.part`
and are renamed once complete. The tests compare every view with v1.11's
build_view, kept as the oracle (`browser::reference`), on generated files
(proptest).

## Tests

Rust unit tests cover the trust boundaries (`build_args` allowlist and
flag-injection defence, settings sanitisation, taxdb parsing, report
reading, browser bounds, the -dump_spectrum argv, capability probe and LRU): `cargo test` in `src-tauri/` (it needs
`src-tauri/resources/fastag` to exist, even empty). The frontend has vitest
tests (run/batch orchestration, layout completeness, results browser, report
parsing and logo arithmetic, Digest tab) and a typecheck: `npm test`,
`npm run typecheck`. The Rust tests of the run lifecycle (a cancelled or
failed run leaves no output behind, the `run` command's events in order on a
real Channel, the IPC message rate of a chatty phase) run
`testing/stub-fastag/FASTag`, not the CLI; `cargo test --lib ipc_rate --
--nocapture` prints the measured rate. `src/api.test.ts` tests the bridge itself
against Tauri's IPC mock (`@tauri-apps/api/mocks`): a Done before the `run`
reply, a late log after Done, a cancel during a phase without progress.
The parts of the window have tests of their own beside them: the hooks
(`setup/useSession`, `run/useRun`, `app/viewStore`) through `renderHook`, and
`RunBar`, `LogDrawer`, `BatchList` and `ResultTabs` rendered alone with their
props. The App-level tests, which render the whole window, are split by area
beside the parts they drive: `run/batch.app.test.tsx` (run and batch
orchestration), `results/digest.app.test.tsx` (the Digest tab),
`results/viewers.app.test.tsx` (Mass gaps & recon and Glyco; the component
and parser tests `results/viewers.test.tsx`, `results/tables.test.ts` and
`results/unimod.test.ts` read the real recon, delta, mzTab and glyco output
in `src/fixtures/cli/`; `results/massGapZoom.test.tsx` the chart's geometry,
picking, labels, legend and zoom on a 1.23.2 survey run in
`src/fixtures/cli-1.23/`, and `e2e-web/specs/mass-shift-zoom.spec.ts` its
drag-to-zoom in a browser),
`results/overview.app.test.tsx` (the Overview and the running state; the
parser and model tests `results/calls.test.ts` and `results/overview.test.ts`
read real CLI output on the gate PXDs from `src/fixtures/cli/`),
`run/batchSummary.app.test.tsx` (the summary table, its export, Add folder…
and the output folder; `run/batchSummary.test.ts` checks the majority rule
and the rows of one real batch, `src/fixtures/cli/batch/`),
`setup/setup.app.test.tsx` (the setup form and run bar, with the checks that
App wires Reset, the phase and the elapsed time into the run bar) and
`shell/shell.app.test.tsx` (the views, the pill, Help and its search, menus,
drops, the finish notice and the themes); they share their helpers from
`src/testing/render.tsx`, whose getters go to the view that holds their
control (`showView`, `goTo`). `styles/tokens.test.ts` pins the D9 tokens and
their contrast. Native menus and OS file drops cannot be driven from a test:
cargo tests drive their handlers instead (`menu::on_menu_event` with every
item id, `drop::on_drag_drop` with the DragDrop payloads).
The process-lifetime tests (`lifetime::tests`, and
`a_killed_gui_ends_the_run_and_the_next_start_offers_what_it_left`) run the
test binary again as a stand-in GUI process and kill it with SIGKILL; the
PDEATHSIG ones run on Linux only (the `gui` CI job), the job-object one on
Windows only (`gui-windows`).
The stub is steered by environment variables (`STUB_SLEEP`,
`STUB_SLEEP_BEFORE`, `STUB_FAIL`, `STUB_CHATTY`, `STUB_ORPHAN`, ...), by
`<in>.stub` next to the input, or, in the tauri-driver specs, by the input's
name: an input named `*.slow.*` keeps running, `*.chatty.*` prints 5,000 log
lines and `*.fail.*` fails.

The Spectrum tab (P4): `spectrum/ladder.test.ts` is the ladder oracle, every
tag of two real runs of the G1 CLI on the E. coli fixture (20 ppm and 0.3 Da)
checked on the peaks its `-dump_spectrum` printed
(`src/fixtures/cli/v112-ecoli-dump/`), independently of ladder.ts;
`spectrum/dump.test.ts` the dump parser on those dumps;
`results/species.test.ts` the species parser on every real species report in
the repository; `p4a.test.tsx` the tab at App level; `e2e-web/specs/p4a.spec.ts`
the tab in Chromium and WebKit (`?fixture=spectrum`, and `spectrum-1.11` for a
CLI without `-dump_spectrum`: no tab, and the row action says "Spectrum view
needs FASTag 1.12 or later"). When another worktree's preview holds port 4173,
`E2E_PORT=<port> npm run e2e` serves this one's build elsewhere.

The tauri-driver specs in `e2e-tauri/` drive the real debug app in WebKitGTK
on Linux (tauri-driver and WebKitWebDriver under xvfb): probe, run, table,
cancel, Help search with real Enter/Escape keys and focus restoration, a Tags
row opened in the Spectrum tab, and two recorded gates, the time to first rows on a generated
1M-row file and the IPC rate of a chatty run (log lines and messages, counted
apart, so batched log events still count every line). Native dialogs cannot
be driven, so a spec replaces only `window.fastag.pickInput` /
`pickResults`. `bash e2e-tauri/run.sh stub` runs them against the stub (CI
does on every push and PR, blocking from P5); `run.sh real` against
the CLI in the app's own resources (CI does against the installed `.deb`
and, for the probe, the unpacked tarball before a tag). In real mode the
cancel spec runs the E. coli fixture's spectra repeated 500 times
(`e2e-tauri/mzml.mjs`, `E2E_CANCEL_COPIES`) on one thread, clicks Cancel once
the run is under way (the Run progress bar past its first spectrum: with
atomic outputs nothing is at `-out` before the run succeeds), answers the question with Stop now, and asserts the run
was cancelled, no staged file left and no CLI process left. `E2E_ONLY` picks specs by name. Results go to
`e2e-tauri/results/`.

Setup (P2a): `setup/setupScreen.app.test.tsx` renders the window as it starts
(`renderColdApp`: the task "Generate tags") and checks the two-action
cold start, the task chooser and Undo, hidden dependent fields, the plan
footer, Copy command line, Export INI and presets saved as diffs; the older
App-level tests start from FASTag's defaults (`renderApp`).
`setup/presetDiff.test.ts` checks the diffs and reads the v1 settings file
`src-tauri/tests/fixtures/settings-v1.json`, which the cargo migration test
(`settings::tests`) migrates into the store. The Export INI round trip
(`ini::tests::round_trip`) exports a request, then compares the CLI's
effective parameters under `-ini` with the run's argv over the CLI's
defaults, and the tags and digest report of a run from the argv with those
of a run from the INI. It runs the stub CLI always and the real CLI when one
is found (`FASTAG_REAL_CLI`, else `FASTag` on PATH); `cargo test --lib
round_trip -- --nocapture` prints which.

The Playwright specs in `e2e-web/` drive the app in Chromium and WebKit on an
explicit e2e build, `npm run build:e2e` (`vite build --mode e2e`, into
`dist-e2e/`), which installs `src/testing/e2eBridge.ts`; each spec picks a
scenario with `?fixture=` (`default`, `batch-fail`, `big`, `slow`,
`lastused`, `existing`, `interrupted`, and the others in `e2eBridge.ts`, the
real-CLI `gate*` scenarios, and `gate-batch`, whose `batch-summary.spec.ts`
checks the summary table and its TSV against oracles recomputed from the batch
fixtures); `&start=defaults` starts the session from FASTag's defaults instead
of the task the app lands on. `setup.spec.ts` drives the Setup screen and saves
its screenshots. Run them with `npm run e2e` (`npx playwright install chromium
webkit` once). Any console error fails a spec. `shell.spec.ts` drives the
views, Help and its search, the themes and drops (through the e2e bridge's
`drop` and `menu` controls), and saves screenshots of every view in both
themes at 960×600 and 1440×900 to `e2e-web/test-results/`. `npm run check:dist` checks
that a release `dist/` carries none of the bridges' strings; the `ui`
workflow runs both.

The tests in `src/adversarial/` check GUI behaviour end to end: accessibility,
the run lifecycle, report parsing, and agreement with the CLI and with this
README. The real CLI outputs they parse are committed in
`src/fixtures/real/` (public inputs only; see its README.md);
`FASTAG_GUI_TEST_OUTPUTS` names another directory of them instead. The
`cli-consistency` tests also need `FASTAG_BIN` (a FASTag CLI of the version
`params.generated.json` was made from) and are skipped without it. They also
need the `build_args` and `order_rs` examples in `src-tauri/examples`
(`order_rs` replays stdout/stderr in the order two reader threads receive
them), which `cargo test` or `cargo build --examples` builds;
`FASTAG_ORDER_RS` names another helper. The one on a Thermo `.raw` needs the
file named by `FASTAG_RAW`. CI runs them in the
`gui-cli-consistency` job on pull requests, tags and `gui_dry_run` dispatches,
against the portable linux-x64 CLI built from the same checkout. The job
supplies the pinned taxonomy data when the bundle omits it and fails if any
of the 21 tests are skipped. See `src/adversarial/external.ts`.

`e2e-web/specs/help-navigation.spec.ts` checks every Help page and its contents
links at 960×600 in both themes, expanded CLI descriptions, long unmatched
queries, keyboard navigation through search results, contextual FAQ/glossary
links, and focus recovery after changing views. Search unit tests verify that
every exact CLI parameter name ranks first, with or without the leading dash.

The Stitch/ALPS export (P3) is tested against golden files that the
repository's `tools/tags_to_denovo.py` writes (`src/fixtures/denovo/`: the
real `-res_conf -usi_collection` tags of the E. coli fixture and a
hand-written file with every edge case the script handles, each in the
cases of `cases.json`). `node scripts/denovo-golden.mjs` (the `gui` CI job)
runs the script on every case and fails when its output differs from the
committed files; `--write` regenerates them. `src/export/denovo.test.ts`
checks that `export/denovo.ts` writes them byte for byte, the `denovo`
cargo tests that `src/denovo.rs` does, and
`e2e-web/specs/p3b.spec.ts` that the app exports them, with the keyboard
row navigation and the copy actions.

The tests in `src/help/` check that every Help link lands on a section that
exists, that every CLI parameter has a settings entry, that every digest
no-call reason and failure class has a troubleshooting entry, and that the key
Help sentences still match README.md, doc/DESIGN-digest.md and
doc/SPECIES-DETECTOR.md.

## Packaging

Release bundles carry the CLI, its dylib closure with a single `libomp` (which
avoids OpenMP error #15), the digest tables (`share/FASTag/digest`) and the
~1 GB taxonomy inside the app; see
[../doc/SIGNING-macos-gui.md](../doc/SIGNING-macos-gui.md). In dev those
resources are machine-specific symlinks and are gitignored.

On Windows the NSIS installer (`bundle.windows.nsis`, `installMode: "both"`)
installs for all users into `C:\Program Files\FASTag` (HKLM; preselected when
an administrator starts it) or for the current user into
`%LOCALAPPDATA%\Programs\FASTag` (HKCU; a 1.13.x per-user install keeps
`%LOCALAPPDATA%\FASTag`). A standard user gets no administrator prompt. Silent:
`/S` (all users when elevated), `/S /AllUsers`, `/S /CurrentUser`; `/D=` is not
honoured in this mode; `uninstall.exe /S`. The pre-install hook
(`src-tauri/windows/installer-hooks.nsh`) first removes an install in the
other scope (same identifier `de.openms.fastag`), so an upgrade leaves one copy
and one Apps entry. The app needs the WebView2 runtime (part of current
Windows 10 and 11; the installer's bootstrapper downloads it otherwise) and
runs on Windows on ARM64 emulated. Release installers (tag builds; the
`Embed taxonomy index` step of `.github/workflows/windows.yml`) include the
taxonomy k-mer index in
`<install>\resources\fastag\share\FASTag\taxonomy\`, packed (`tax_k7.ftz`,
219 MB; up to 1.16 the 1.14 GB `tax_k7.taxdb`); the app takes about 0.6 GB
installed, and the first species run unpacks the index once into
`%LOCALAPPDATA%\de.openms.fastag\taxdb` (1.14 GB). Dry-run installers carry no index; for them, and for custom
installs, the check before a run with `-species` (`inspector/checks.ts`,
`no-taxdb`) says where it goes: that folder or `FASTAG_TAXONOMY_DIR`. Settings stay in `%APPDATA%\de.openms.fastag`
(Roaming, `app_config_dir`); history, run markers, `last-failure.log` and
`leftovers-kept.json` live in `%LOCALAPPDATA%\de.openms.fastag`
(`app_local_data_dir`, moved from Roaming once at the first start after 1.13.3;
on macOS and Linux both are the same folder), next to the WebView2 profile.
Uninstall removes the installed files only: app data stays unless "Delete app
data" is ticked, an index the user copied into the install stays, and outputs
are never touched. Job `installed-app` in `.github/workflows/windows.yml` checks
per-user and all-users installs, the upgrade from the v1.13.3 installer, and
that uninstall leaves nothing, on windows-latest and windows-11-arm.

On Linux (from 1.12.0) the `gui-linux` job in `.github/workflows/ci.yml`
builds the app outside conda on ubuntu-22.04 against apt's WebKitGTK 4.1,
with the portable linux-x64 CLI staged into `src-tauri/resources/fastag`:
`fastag-gui_<version>_amd64.deb` (Debian package `fastag-gui`; Tauri would
name it `fas-tag`, so the job repacks it), `FASTag-<version>-gui-linux-x64.tar.gz` (the `.deb`'s
`/usr` tree, relocatable) and a best-effort `FASTag-<version>-gui-linux-x64.AppImage`.
A `gui_dry_run` dispatch with `gui_full_payload` embeds the taxonomy index as
a tag does, so the release-sized bundles are built and smoke-tested first.
A tag attaches them only once P1 PR b's process lifetime
(a `libc::PR_SET_PDEATHSIG` call, #17) is in `src-tauri/src`.
The supported systems are Ubuntu 22.04+ and Debian 12+ (glibc 2.35 and
WebKitGTK 4.1). RHEL-family systems are not supported by the desktop app
(RHEL/Rocky 9 has glibc 2.34 and only WebKitGTK API 4.0, `webkit2gtk3`, and
there is no older build base); their users run the CLI, and no CI job tests
the app there. Before anything is attached to a release, the `.deb` is
installed and run on ubuntu-22.04 and 24.04 (and the tarball unpacked into
an arbitrary prefix, run and probed there first) and the AppImage launched on
both; a `gui_dry_run` dispatch runs the same
jobs without a tag and leaves the bundles as the `FASTag-gui-linux-x64`
artifact.

Job `gui-linux-arm64` runs the same steps on ubuntu-22.04-arm with the
portable linux-arm64 CLI: `fastag-gui_<version>_arm64.deb`,
`FASTag-<version>-gui-linux-arm64.tar.gz` and a best-effort
`FASTag-<version>-gui-linux-arm64.AppImage` (artifact
`FASTag-gui-linux-arm64`), smoke-tested on ubuntu-22.04-arm and
ubuntu-24.04-arm and attached by `gui-linux-arm64-release`. It is
independent of the x64 jobs; `release-complete` requires the arm64 `.deb`
and tarball as it does the x64 ones (from 1.15.0).

Known limits of the AppImage (Tauri's linuxdeploy bundle, checked on GNOME
43 and 46): it sets `GDK_BACKEND=x11` and a light GTK theme
(tauri-apps/tauri#8541), so on Wayland it runs through XWayland and its
title bar and file dialogs stay light in dark mode; its FUSE mount shows up
as a volume named "usr" in the file chooser, and gvfs locations (network
shares) are not offered there. Neither the AppImage nor the tarball installs
a launcher entry; only the `.deb` does (`FASTag.desktop`, with the icon). The
`.deb` and the tarball run natively on Wayland and follow dark mode.

The Linux Edit menu (`src-tauri/src/menu.rs`, checked on Ubuntu 24.04 arm64,
GNOME 46, WebKitGTK 2.52.6, Wayland and X11, 2026-12-16): Undo, Redo, Cut,
Copy, Paste and Select All are items of the app that run WebKitGTK's editing
commands on the window. Each shows its shortcut, but none is a window
accelerator: GTK would run it before the page sees the key, and parts of the
page use these keys themselves (the Results table's Ctrl+C copies the row,
the Feedback mark-up editor's Ctrl+Z undoes a shape; `src/shell/webviewKeys.json`
lists them, and a test checks the menus against it). Ctrl+X, C, V and A are
WebKitGTK's own. WebKitGTK leaves Ctrl+Z and Ctrl+Shift+Z unbound, so the
page runs undo and redo for them in a text field (`src/shell/fieldUndo.ts`);
elsewhere the key stays with the part of the page that has it.
A WebKitGTK limit seen on Wayland only (in a bare WebKitGTK view too; not
seen under X11; the AppImage was not tested): in a text area that holds more
than one line after a Paste (Fixed modifications, the Feedback form), a Cut
right after the Paste removes the text but leaves the clipboard empty; once
anything is typed after the Paste, Cut works. Copy is not affected.
