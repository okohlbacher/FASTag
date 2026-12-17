// Shared shapes between the Rust backend and the React frontend. These mirror
// the serde structs the Tauri commands return (see src-tauri/src/*.rs).

export interface BinaryInfo {
  bin: string
  // 'missing': a release build with no bundled CLI (no dev or PATH fallback).
  source: 'env' | 'bundled' | 'path' | 'missing'
  // It runs and is the app's own version (decision 19).
  ok: boolean
  // The version it printed (--version); null when it printed none.
  version?: string | null
  detail: string
  // The app's own version (cli_version.rs APP_VERSION).
  appVersion: string
  // It runs, but its version is another than the app's or cannot be read:
  // ok is false, and detail names both versions and the fix.
  versionMismatch: boolean
}

// The options the CLI's --helphelp lists (inspect.rs Capabilities): every
// optional CLI feature is detected by them, never by the version string.
export interface CliOptions {
  options: string[]
  ok: boolean
  detail: string
}

// One run of the metadata probe, `FASTag -probe_input <file>` (inspect.rs
// ProbeRun); stdout holds its JSON lines (src/inspector/probe.ts).
export interface ProbeRun {
  // The CLI has -probe_input; false: nothing was run.
  supported: boolean
  ok: boolean
  code: number | null
  timed_out: boolean
  stdout: string
  reason: string | null
}

export interface ResultsSort {
  column: string
  desc: boolean
}

// A sorted/filtered view over a results TSV. Filters bind by column NAME and
// are ignored by the backend when the file lacks that column.
export interface ResultsView {
  sort?: ResultsSort | null
  spectrum?: string | null
  // With spectrum: the cell must equal it exactly (case-sensitive), not
  // contain it (browser.rs spectrum_exact). The Spectrum tab's lookups:
  // 'scan=1' as a substring also matches scan=10..19, 100..199, ...
  spectrumExact?: boolean
  minLength?: number | null
  maxEvalue?: number | null
  // only: a target hit (fwd/rev); none: no target hit (entrapment-only rows
  // included); entrapment: efwd/erev only.
  fastaHit?: 'only' | 'none' | 'entrapment' | null
  // The best N tags per spectrum by E-value (1: the best tag), after the
  // other filters; null: every tag (browser.rs per_spectrum).
  perSpectrum?: number | null
}

// The file format of an export (browser.rs ExportFormat).
export type ExportFormat = 'tsv' | 'csv'

// The events of one export job, on its own Channel (browser.rs ExportEvent).
export type ExportEvent =
  | { kind: 'progress'; jobId: number; done: number; total: number }
  | { kind: 'done'; jobId: number; rows: number; dest: string }
  | { kind: 'failed'; jobId: number; message: string }
  | { kind: 'cancelled'; jobId: number }
  // A reads export (denovo.rs) is complete: the reads written and what
  // tools/tags_to_denovo.py counts. A reads job's progress is in bytes read.
  | {
      kind: 'readsDone'
      jobId: number
      reads: number
      rowsRead: number
      short: number
      malformed: number
      unknownMods: string[]
      dest: string
    }

export interface ResultsPage {
  columns: string[]
  totalRows: number
  matchedRows: number
  rows: string[][]
  // The file row of each row (browser.rs): the active row is kept by it
  // across the D5 swap. Absent from older mocks.
  rowIds?: number[]
  // false: the E-value order is still being built and the rows are in file
  // order (D5). Absent means true.
  ranked?: boolean
  // The E-value order is being built; a 'ranked' event follows.
  pending?: boolean
}

// results_neighbours (browser.rs NavAnswer): where a spectrum sits in a view
// and the spectrum either side of it (◀ ▶ of the Spectrum tab), all read
// from one snapshot of the file (snapshot: its id; a rewritten file is
// another). pending: the view is not in its final order yet (D5); absent:
// neither the row nor any row of the spectrum is in the view.
export interface NavNeighbour {
  spectrum: string
  rowId: number
}
export type NavAnswer =
  | { status: 'pending'; snapshot: number }
  | { status: 'absent'; snapshot: number }
  | { status: 'at'; snapshot: number; pos: number; matched: number; rowId: number; prev: NavNeighbour | null; next: NavNeighbour | null }

// results_open: the header and first rows from a head read, before the index.
export interface ResultsHead {
  generation: number
  columns: string[]
  rows: string[][]
  // The head read reached the end of the file: rows is every row.
  complete: boolean
}

// Background progress of an open (browser.rs BrowserEvent).
export type BrowserEvent =
  | { kind: 'indexed'; generation: number; totalRows: number }
  | { kind: 'rankProgress'; generation: number; done: number; total: number }
  | { kind: 'ranked'; generation: number; column: string }
  | { kind: 'failed'; generation: number; message: string }

// Every output of a run as the CLI writes them (reveal.rs ResolvedOutputs,
// GUI-DESIGN 6.3): absolute, resolved by the backend from the argv the CLI
// was given. The renderer never resolves an output path itself. A species
// or glyco report the CLI derives from -out is under species_out or
// glyco_out; null: the run does not write it.
export interface ResolvedOutputs {
  out: string | null
  species_out?: string | null
  digest_out?: string | null
  label_out?: string | null
  massgap_out?: string | null
  recon_out?: string | null
  delta_out?: string | null
  recon_id_out?: string | null
  glyco_out?: string | null
  out_spectra?: string | null
  // The reports of the workflows (doc/GUI-WORKFLOWS.md 1); census_out and
  // census_summary_out are derived from -out under -census.
  qc_out?: string | null
  shortlist_out?: string | null
  fasta_out?: string | null
  search_config_out?: string | null
  census_out?: string | null
  census_summary_out?: string | null
  census_sorted_out?: string | null
  alkylation_out?: string | null
  // A run of FASTag 1.20 or older (History): 1.21 removed the option.
  alkylation_tags_out?: string | null
  delta_spectra_out?: string | null
  delta_counts_out?: string | null
  check_header_out?: string | null
  // 1.21 (Q28): the parameters of the run (-params_out), which the app sets on every run.
  params_out?: string | null
}

export interface RunResult {
  ok: boolean
  code: number | null
  // Filled by the backend on failure: 'cancelled', a signal name (SIGSEGV ...)
  // or a Windows NTSTATUS name.
  message?: string | null
  // True when the run ended because Cancel killed it. A killed child has no
  // reliable exit status of its own (null on Unix, 1 from TerminateProcess on
  // Windows), so the renderer must not read a cancel off `code`.
  cancelled?: boolean
  // A run that did not finish: what the backend did with the outputs it had
  // written (fastag.rs / outputs.rs). Absent on a finished run.
  cleanup?: Cleanup
}

// The outputs of a cancelled or failed run, after the backend's cleanup.
export interface Cleanup {
  // Deleted.
  removed: string[]
  // Could not be deleted: renamed to <name>.incomplete (the new names).
  renamed: string[]
  // Neither: still at its path, possibly truncated.
  failed: string[]
  // Earlier files at the output paths the run did not touch (the CLI
  // writes to a temporary file and renames it once finished): as they were.
  // Absent when none.
  unchanged?: string[]
  // Output paths the run changed although it did not finish (a CLI that
  // writes in place): left as they are, possibly incomplete.
  left?: string[]
}

// The outputs a run would write (as `run` resolves them) and those that
// already exist: the UI confirms overwriting them before the run.
export interface OutputsCheck {
  outputs: string[]
  existing: string[]
  // Outputs that name one of the run's inputs (the spectra, a database, the
  // identification file): the backend refuses such a run.
  clashes?: string[]
}

// One run as the backend records it (history.rs, history.jsonl in app data).
export interface RunRecord {
  id: string
  input: string
  outputs: string[]
  cwd: string | null
  argv: string[]
  status: 'ok' | 'cancelled' | 'failed'
  exitCode: number | null
  message: string | null
  // Unix time in ms.
  start: number
  end: number
  cleanup: Cleanup
  // The parameters the run was sent (Settings into form); absent in records
  // written before P2a.
  params?: Record<string, unknown> | null
  // The tags it wrote (the CLI's summary line); absent when it printed none.
  tags?: number | null
  // The Setup workflow it was started from (setup/tasks.ts TaskId); absent
  // in records before 1.15.4.
  workflow?: string | null
  // The batch pass the run was a job of (history.rs RunRecord.batch).
  batch?: string | null
  // The log lines its Overview reads (history.rs RunRecord.summary, D-02);
  // absent in older records.
  summary?: string[]
  // The input check's answer on its input as the run started (#172, owner
  // decision 18); absent in older records and when the check gave none.
  inputCheck?: InputCheck | null
  // The app version that recorded it (history.rs RunRecord.app_version);
  // absent in records before 1.21.
  appVersion?: string | null
}

// The input check's (-probe_input) count of the MS2 spectrum types of a
// run's input, as the app had it when the run started (history.rs
// InputCheck): the snapshot Run QC shows.
export interface InputCheck {
  // The input it is about (the run's -in).
  input: string
  // The probe's file_format (mzML, MGF, mzPeak).
  format?: string | null
  // The MS2 spectra it read, and how many were centroided, profile, or of
  // no stated type.
  probed: number
  centroid: number
  profile: number
  unknown: number
}

// The reply of `run` (fastag.rs RunStarted). The run's events come on the
// job's own Channel (RunEvent), never as global events.
export interface RunStarted {
  started: boolean
  reason?: string | null
  // The -out the CLI was given, absolute (outputs.out).
  out?: string | null
  // Every output of the run (GUI-DESIGN 6.3).
  outputs?: ResolvedOutputs | null
  // The command line, binary first, for the failure banner's Copy command.
  command?: string[] | null
  // The input check's snapshot the run's record keeps (RunRecord.inputCheck).
  inputCheck?: InputCheck | null
}

// One log line as the CLI wrote it: its text, and true when on stderr.
export type LogLine = [string, boolean]

// One message on a run's Channel (events.rs RunEvent, serde tag "kind").
// The backend batches: one Log carries every line of a flush interval
// (50-100 ms), Progress and Phase the latest of it, and Done is the last
// message of the run.
export type RunEvent =
  | { kind: 'log'; lines: LogLine[] }
  | { kind: 'progress'; done: number; total: number; ratePerSec?: number | null; etaSec?: number | null }
  | { kind: 'phase'; label: string }
  | ({ kind: 'done' } & RunResult)

// A row of the -species report (results/species.ts parses it; P4).
export interface Taxon {
  rank: string
  taxid: number
  name: string
  observed: number
  adjusted: number
  // null: the CLI wrote NA (-species_orientation both): uncalibrated, not q = 1.
  q: number | null
  // FASTag 1.12 -species_call decoy (D1): present, no_call or not_detected,
  // and why. Absent from a report written without the call.
  call?: string
  callReason?: string
}

export interface SpeciesReport {
  path: string
  taxa: Taxon[]
}

// The NCBI taxonomy dumps FASTag's species call reads (sdrf.rs
// taxonomy_dump), for the SDRF organism comparison (sdrf/taxonomy.ts).
export interface TaxonomyDump {
  nodesPath: string
  namesPath: string
  nodes: string
  names: string
}

export interface TaxdbInfo {
  path: string
  k: number
}

/// Where the CLI finds its taxonomy for -species (species.rs taxonomy_status).
export interface TaxonomyStatus {
  // The index the run would load; null when there is none.
  index: string | null
  // The folder the CLI looks in (where the index belongs); null when it
  // finds no taxonomy folder at all.
  dir: string | null
  // <dir>/tax_k7.taxdb, or the -taxdb given.
  expected: string | null
  // The folder comes from FASTAG_TAXONOMY_DIR.
  fromEnv: boolean
}

/// Where the CLI finds its shipped digest data and alkylation proteomes
/// (data.rs data_status): the Mass-shift survey, Characterize a run and
/// Database reduction need them.
export interface DataStatus {
  // The digest folder the CLI reads; null when it finds none.
  digestDir: string | null
  // Which tables that folder holds.
  files: { digestModels: boolean; massgapMods: boolean }
  // The alkylation folder the CLI reads; null when it finds none.
  alkylationDir: string | null
  // The shipped proteomes there whose file is present (human, mouse, yeast, ecoli).
  proteomes: string[]
  // The digest folders looked in: the one FASTAG_DIGEST_DIR names, else the
  // three beside the FASTag program.
  searched: string[]
  // The digest folder comes from FASTAG_DIGEST_DIR.
  fromEnv: boolean
}

export interface Settings {
  schemaVersion: number
  lastUsed: Record<string, unknown> | null
  // Schema 2: {v: 2, base, diff} (setup/presetDiff.ts); a v1 preset is the
  // flat record of the form's values. normalizePreset reads both.
  presets: Record<string, Record<string, unknown>>
}

// What Export INI wrote (ini.rs IniExport).
export interface IniExport {
  dest: string
  items: number
}

// An OS file drop, sorted by type (drop.rs DropRoute).
export interface DropRoute {
  spectra: string[]
  // Two or more spectra files, or a folder: the batch queue.
  batch: boolean
  fasta: string | null
  taxdb: string | null
  // A tags table.
  results: string | null
  reports: { kind: string; path: string }[]
  sdrf: string | null
  // A settings file to import (an .ini, a .fastag-preset.json).
  settings?: string | null
  // Spectra compressed in a way FASTag does not read (run.mzML.bz2; 1.24).
  compressed?: string[]
  ignored: string[]
}

// Declared here (not in api.ts) so tests can install a mock bridge without
// importing api.ts, whose module body executes Tauri plumbing.
declare global {
  interface Window {
    fastag: FastagApi
  }
}

// In-app feedback (feedback/types.ts FeedbackApi, src-tauri/src/feedback.rs).
import type { FeedbackApi } from './feedback/types'

/// One path of pathStatus: whether it exists, and a file or a folder.
export interface PathStatus {
  path: string
  exists: boolean
  kind: 'file' | 'dir' | null
  // Its size and mtime (ms), when it exists (drop.rs PathStatus).
  size?: number
  mtime?: number
}

export interface FastagApi extends FeedbackApi {
  loadSettings: () => Promise<Settings>
  saveLast: (values: Record<string, unknown>) => Promise<boolean>
  savePreset: (name: string, values: Record<string, unknown>) => Promise<boolean>
  deletePreset: (name: string) => Promise<boolean>
  taxdbInfo: (explicit?: string) => Promise<TaxdbInfo | null>
  // Where a run with -species finds the taxonomy index (@p explicit: -taxdb).
  taxonomyStatus: (explicit?: string) => Promise<TaxonomyStatus>
  // Where a run finds FASTag's shipped digest data and proteomes.
  dataStatus: () => Promise<DataStatus>
  // The -species report, parsed in the renderer (results/species.ts); null
  // when it is missing, unreadable or empty.
  species: (path: string) => Promise<SpeciesReport | null>
  // Whether the CLI has -dump_spectrum (spectrum.rs, from --helphelp).
  spectrumSupport: () => Promise<SpectrumSupport>
  // `FASTag <the run's argv> -dump_spectrum <nativeId>` on @p input under
  // the run's @p params (null: the CLI's defaults); its JSON lines in stdout.
  spectrumPeaks: (input: string, nativeId: string, params: Record<string, unknown> | null) => Promise<SpectrumDump>
  // Residues @p start..@p end (1-based) of the entry @p identifier of the
  // database @p database (its -fasta or -entrapment_fasta) of the run that
  // wrote the tags table @p tags. fasta.rs reads only the file that run
  // recorded, while it is still that file.
  fastaSegment: (tags: string, database: FastaDatabase, identifier: string, start: number, end: number) => Promise<FastaSegment>
  // Text of a digest/label/mass-gap report; null when the file does not exist.
  report: (path: string) => Promise<string | null>
  // The first 64 KiB of the same file (report.rs HEAD_BYTES): enough to tell
  // a wide table (P4c) from a long-form report without reading it whole.
  reportHead: (path: string) => Promise<string | null>
  openTaxon: (taxid: number) => Promise<boolean>
  // DIAspeXtract's releases page in the browser (a fixed URL).
  openDiaspextract: () => Promise<boolean>
  probe: () => Promise<BinaryInfo>
  // The options of the CLI (--helphelp), cached per binary by the backend.
  cliCapabilities: () => Promise<CliOptions>
  // The metadata probe of a spectra file; refused (supported: false) when
  // the CLI has no -probe_input. fasta: probed too, when given.
  probeInput: (input: string, fasta?: string | null) => Promise<ProbeRun>
  // The entries, residues and decoys of a FASTA (fasta_stats.rs), counted
  // as the CLI counts them; rejects when the file cannot be read.
  fastaStats: (path: string, affixes: string[]) => Promise<FastaStats>
  pickInput: () => Promise<string | null>
  pickInputs: () => Promise<string[]>
  // File > Open Example Data: the example run shipped with the app, copied to
  // a writable folder (examples.rs); rejects when the install has none.
  exampleInput: () => Promise<string>
  pickOutput: (defaultPath?: string) => Promise<string | null>
  // A parameter's file: filtered by the extensions its manifest entry
  // declares (none = no filter), so a FASTA or an idXML can be picked.
  pickFile: (formats?: string[]) => Promise<string | null>
  // Several files at once, filtered the same way (By residue's Add tables…);
  // none when the dialog is cancelled.
  pickFiles: (formats?: string[]) => Promise<string[]>
  saveFile: (defaultPath?: string, formats?: string[]) => Promise<string | null>
  pickResults: () => Promise<string | null>
  pickReport: () => Promise<string | null>
  // A folder (the Batch view's Add folder… and output folder).
  pickFolder: () => Promise<string | null>
  // The spectra files directly inside folder @p dir, sorted by name, as a
  // dropped folder adds them, and the spectra compressed in a way FASTag
  // does not read (.mzML.bz2, .mgf.zip), which a dropped folder names
  // (drop.rs folder_spectra_list). Rejects when @p dir is not a folder.
  folderSpectra: (dir: string) => Promise<{ spectra: string[]; compressed: string[] }>
  // Write the batch summary TSV to @p dest (report.rs summary_write, via a
  // .part file). Rejects with the reason.
  // protect: files the write must never replace (the loaded SDRF); the
  // backend refuses a dest that is one of them.
  writeSummary: (dest: string, text: string, protect?: string[]) => Promise<void>
  // The Batch view's SDRF… (P4): pick an SDRF, read its bytes unchanged
  // (sdrf.rs sdrf_read; never written), and read the taxonomy dumps the
  // species call uses: the given ones, else the bundled folder's (null:
  // none found).
  pickSdrf: () => Promise<string | null>
  sdrfRead: (path: string) => Promise<Uint8Array>
  taxonomyDump: (nodes?: string, names?: string) => Promise<TaxonomyDump | null>
  // The command line a run of these params is, binary first (fastag.rs
  // command_line: the argv `run` replies and History records).
  commandLine: (params: Record<string, unknown>) => Promise<string[]>
  // Whether each path exists, and what it is (Setup step 2's "Not found").
  pathStatus: (paths: string[]) => Promise<PathStatus[]>
  // Export INI (ini.rs): the request a run would be given, through
  // `FASTag -ini <tmp> -write_ini <dest>`. Rejects with the CLI's reason.
  exportIni: (params: Record<string, unknown>, dest: string) => Promise<IniExport>
  // Import settings… (ini.rs): the open dialog and the text of the INI or
  // preset file picked there (.ini, .xml, .json, at most 2 MB); null when
  // none was picked. Rejects with the reason.
  settingsFileOpen: () => Promise<{ path: string; text: string } | null>
  // The text of a settings file dropped on the window (only those).
  settingsFileRead: (path: string) => Promise<string>
  // Export preset…: the save dialog, and the preset file written there
  // (its path; null when none was chosen).
  settingsFileSave: (name: string, text: string) => Promise<string | null>
  // The outputs a run of these params would write, and which exist already.
  outputsCheck: (params: Record<string, unknown>) => Promise<OutputsCheck>
  // params.overwrite: the user confirmed overwriting the existing outputs;
  // without it the backend refuses a run whose outputs exist. With
  // params.approved (the files the question named), it refuses one that
  // exists and is not among them. The run's
  // events go to onEvent (its own Channel), and may come before the reply.
  run: (params: Record<string, unknown>, onEvent: (e: RunEvent) => void) => Promise<RunStarted>
  // The recorded runs, newest first; the newest run that wrote a path.
  historyList: (limit?: number) => Promise<RunRecord[]>
  historyOf: (path: string) => Promise<RunRecord | null>
  // Delete one record (its files stay); false when no record has that id.
  // Rejects with the reason when the record is kept: it alone marks a file
  // its run left behind as incomplete (history.rs marks_incomplete).
  historyDelete: (id: string) => Promise<boolean>
  // What a Re-run of the record starts: the `run` parameters it was started
  // with ({ in, out, params }); rejects for a record without them.
  // The run call of a Re-run, its removed options mapped; removedNote: the
  // line that says what that changed (history.rs rerun_params), if anything.
  historyRerun: (id: string) => Promise<Record<string, unknown>>
  // Files unfinished runs left (sweep.rs): <output>.part, <output>.incomplete
  // and the outputs of a run the app did not see end. Offered at startup;
  // only listed files are removed, and kept ones are not offered again.
  leftovers: () => Promise<string[]>
  sweepLeftovers: (paths: string[]) => Promise<Cleanup>
  keepLeftovers: (paths: string[]) => Promise<void>
  cancel: () => Promise<{ cancelled: boolean }>
  resultsQuery: (path: string, view: ResultsView, offset: number, limit: number) => Promise<ResultsPage>
  // A page of a table no Results table opens (the Spectrum tab's tag
  // placements, -recon_out): read in full order, with snapshots of its own
  // (browser.rs SideTables), never refused as not open.
  tableQuery: (path: string, view: ResultsView, offset: number, limit: number) => Promise<ResultsPage>
  // D5: the head rows now; index and E-value order announced through onEvent.
  resultsOpen: (path: string, onEvent: (e: BrowserEvent) => void) => Promise<ResultsHead>
  // Where file row @p row sits in a built view (null: not built).
  resultsPosition: (path: string, view: ResultsView, row: number) => Promise<number | null>
  // ◀ ▶ of the Spectrum tab: file row @p row (null: none) or else the first
  // row of @p spectrum in a view, and its neighbours, from one snapshot.
  resultsNeighbours: (path: string, view: ResultsView, row: number | null, spectrum: string) => Promise<NavAnswer>
  // Reveal an output of a run of this app (folder: open its folder instead).
  revealOutput: (path: string, folder: boolean) => Promise<void>
  // Open an output of a run of this app in the app the system gives its type.
  openOutput: (path: string) => Promise<void>
  // A native menu item (menu.rs): its action name.
  onMenu: (cb: (action: string) => void) => () => void
  // Start an export job: the rows of a view, only the named columns, to dest
  // as TSV or CSV; resolves with the job's id. Its progress and its end come
  // through onEvent (its own Channel), possibly before the reply.
  exportResults: (
    path: string,
    view: ResultsView,
    columns: string[],
    dest: string,
    format: ExportFormat,
    onEvent: (e: ExportEvent) => void
  ) => Promise<number>
  // Stop an export job; false when it is not running (any more).
  cancelExport: (jobId: number) => Promise<boolean>
  // Start a Stitch/ALPS export job (denovo.rs): the reads of tags file
  // @p path, as tools/tags_to_denovo.py --format F --top-n N --min-length L
  // writes them, to a .csv (never over @p path) through a .part file. The
  // backend reads the file once on a thread of its own; its progress (bytes
  // read of the file's size) and its end come through onEvent, and
  // cancelExport stops it as it does a table export.
  exportReads: (
    path: string,
    dest: string,
    format: 'stitch' | 'alps',
    topN: number,
    minLength: number,
    onEvent: (e: ExportEvent) => void
  ) => Promise<number>
  // Close guard: the window was closed ('close') or the app asked to quit
  // ('quit') while a run or batch is active; the backend prevented it and
  // waits for answerClose.
  onCloseRequested: (cb: (what: 'close' | 'quit') => void) => () => void
  // true: cancel the run and quit; false: keep running.
  answerClose: (quit: boolean) => Promise<void>
  // A batch is running (no CLI child exists between two jobs).
  setBusy: (busy: boolean) => Promise<void>
  // Files dropped on the window, sorted by type (drop.rs).
  onDrop: (cb: (route: DropRoute) => void) => () => void
  // A drag with files is over the window (true) or has left it (false).
  onDragHover: (cb: (over: boolean) => void) => () => void
  // The system notification when a run or batch finishes.
  notify: (title: string, body: string) => Promise<void>
}

// spectrum.rs SpectrumSupport: --helphelp lists -dump_spectrum (supported);
// probed false: the CLI could not be asked.
export interface SpectrumSupport {
  supported: boolean
  probed: boolean
  detail: string
}

// The option of a run's database: -fasta or -entrapment_fasta.
export type FastaDatabase = 'fasta' | 'entrapment_fasta'

// fasta.rs FastaSegment: residues start..end (1-based, inclusive, clipped to
// the protein) of one entry of a run's database.
export interface FastaSegment {
  identifier: string
  description: string
  // The protein's length in residues (0 when ambiguous).
  length: number
  start: number
  end: number
  sequence: string
  // The entries of the database with this identifier. More than one: the
  // CLI's positions may be of any of them, so no residues are returned.
  occurrences: number
}

// spectrum.rs SpectrumDump: one -dump_spectrum run (or the LRU's copy).
export interface SpectrumDump {
  ok: boolean
  code: number | null
  timedOut: boolean
  // The input does not exist (it moved): "Locate input…".
  missing: boolean
  // The JSON lines (spectrum/dump.ts parses them).
  stdout: string
  // The last stderr line when it failed.
  reason: string | null
  cached: boolean
}

// A FASTA's size and decoys (fasta_stats.rs), for the placement floor.
export interface FastaStats {
  entries: number
  residues: number
  decoys: number
  decoyResidues: number
  // The decoy affix that marked the most entries, as given; null without decoys.
  affix: string | null
}
