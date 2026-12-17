// The single bridge between the React frontend and the Rust backend: the
// `window.fastag` API (see FastagApi in types.ts) over Tauri invoke + events.

import { Channel, invoke } from '@tauri-apps/api/core'
import { listen, type UnlistenFn } from '@tauri-apps/api/event'
import { open, save } from '@tauri-apps/plugin-dialog'
import { openUrl } from '@tauri-apps/plugin-opener'
import { DIASPEXTRACT_RELEASES } from './releaseAssets'
import type {
  PathStatus,
  BinaryInfo,
  CliOptions,
  ProbeRun,
  FastaStats,
  BrowserEvent,
  Cleanup,
  ExportEvent,
  ExportFormat,
  DropRoute,
  IniExport,
  ResultsHead,
  FastagApi,
  NavAnswer,
  ResultsPage,
  OutputsCheck,
  ResultsView,
  RunEvent,
  RunRecord,
  RunStarted,
  Settings,
  SpeciesReport,
  SpectrumDump,
  FastaDatabase,
  FastaSegment,
  SpectrumSupport,
  TaxdbInfo,
  TaxonomyStatus,
  TaxonomyDump,
  DataStatus
} from './types'
import { parseSpecies } from './results/species'
import { frame, unframe } from './feedback/frame'
import { issueUrl } from './feedback/issueUrl'
import type { FeedbackPlatform, FeedbackSaved, FeedbackSummary, FeedbackExported, NativeCapture, RunInfo } from './feedback/types'

// The spectra the CLI reads as -in (its input-format check is by extension):
// mzML, mzPeak, MGF and the vendor input of the bundled CLI, Thermo .raw and
// a timsTOF .d.zip (a .d folder is dropped, or added with its folder); .gz
// for a gzip-compressed mzML or MGF (1.24). A dialog filters by the last
// extension, so another .zip or .gz is refused after the pick
// (app/paths.ts notSpectraInput).
export const SPECTRA = [{ name: 'Spectra', extensions: ['mzML', 'mzml', 'mzpeak', 'mzPeak', 'mgf', 'MGF', 'raw', 'RAW', 'zip', 'gz', 'GZ'] }]

// A parameter's declared formats as a dialog filter; none means no filter
// (a .taxdb, the taxonomy dumps), not the spectra one.
const TAGS = [{ name: 'Tags (TSV)', extensions: ['tsv'] }]

async function openOne(filters?: { name: string; extensions: string[] }[]): Promise<string | null> {
  const r = await open({ multiple: false, filters })
  return typeof r === 'string' ? r : null
}

export function fileFilters(formats?: string[]): { name: string; extensions: string[] }[] | undefined {
  if (!formats || formats.length === 0) return undefined
  return [{ name: formats.join(', '), extensions: formats }]
}

// listen() is async but the renderer wants a synchronous unsubscribe (it returns
// one from a useEffect). Hand back a function that unlistens once the async
// subscription resolves, and no-ops safely if it fires before then.
function subscribe<T>(event: string, cb: (payload: T) => void): () => void {
  let un: UnlistenFn | null = null
  let cancelled = false
  listen<T>(event, (e) => cb(e.payload)).then((u) => {
    if (cancelled) u()
    else un = u
  })
  return () => {
    cancelled = true
    if (un) un()
  }
}

const api: FastagApi = {
  probe: () => invoke<BinaryInfo>('probe'),
  cliCapabilities: () => invoke<CliOptions>('cli_capabilities'),
  probeInput: (input: string, fasta?: string | null) => invoke<ProbeRun>('probe_input', { input, fasta: fasta || null }),
  fastaStats: (path: string, affixes: string[]) => invoke<FastaStats>('fasta_stats', { path, affixes }),

  // Native dialogs live in the frontend via the dialog plugin; the backend only
  // ever receives already-chosen paths.
  pickInput: () => openOne(SPECTRA),
  exampleInput: () => invoke<string>('example_input'),
  pickInputs: async () => {
    const r = await open({ multiple: true, filters: SPECTRA })
    return Array.isArray(r) ? r : []
  },
  pickOutput: async (defaultPath?: string) => {
    const r = await save({ defaultPath, filters: TAGS })
    return typeof r === 'string' ? r : null
  },
  pickFile: (formats?: string[]) => openOne(fileFilters(formats)),
  pickFiles: async (formats?: string[]) => {
    const r = await open({ multiple: true, filters: fileFilters(formats) })
    return Array.isArray(r) ? r : typeof r === 'string' ? [r] : []
  },
  saveFile: async (defaultPath?: string, formats?: string[]) => {
    const r = await save({ defaultPath, filters: fileFilters(formats) })
    return typeof r === 'string' ? r : null
  },
  pickResults: () => openOne(TAGS),
  pickReport: () => openOne([{ name: 'Reports (TSV, mzTab)', extensions: ['tsv', 'mzTab', 'mztab'] }]),
  pickFolder: async () => {
    const r = await open({ directory: true, multiple: false })
    return typeof r === 'string' ? r : null
  },
  folderSpectra: (dir: string) => invoke<{ spectra: string[]; compressed: string[] }>('folder_spectra_list', { dir }),
  writeSummary: (dest: string, text: string, protect?: string[]) => invoke<void>('summary_write', { dest, text, protect: protect ?? null }),
  pickSdrf: () => openOne([{ name: 'SDRF (TSV)', extensions: ['tsv', 'txt', 'sdrf'] }]),
  // sdrf_read answers with the raw bytes (an ArrayBuffer, not JSON).
  sdrfRead: (path: string) => invoke<ArrayBuffer>('sdrf_read', { path }).then((b) => new Uint8Array(b)),
  taxonomyDump: (nodes?: string, names?: string) => invoke<TaxonomyDump | null>('taxonomy_dump', { nodes, names }),

  outputsCheck: (params: Record<string, unknown>) => invoke<OutputsCheck>('outputs_check', { params }),
  commandLine: (params: Record<string, unknown>) => invoke<string[]>('command_line', { params }),
  pathStatus: (paths: string[]) => invoke<PathStatus[]>('path_status', { paths }),
  exportIni: (params: Record<string, unknown>, dest: string) => invoke<IniExport>('export_ini', { params, dest }),
  settingsFileOpen: () => invoke<{ path: string; text: string } | null>('settings_file_open'),
  settingsFileRead: (path: string) => invoke<string>('settings_file_read', { path }),
  settingsFileSave: (name: string, text: string) => invoke<string | null>('settings_file_save', { name, text }),
  // Each run gets a Channel of its own (GUI-DESIGN 6.2): its events cannot
  // reach another job, and they may arrive before this reply does.
  run: (params: Record<string, unknown>, onEvent: (e: RunEvent) => void) => {
    const ch = new Channel<RunEvent>()
    ch.onmessage = onEvent
    return invoke<RunStarted>('run', { params, onEvent: ch })
  },
  historyList: (limit?: number) => invoke<RunRecord[]>('history_list', { limit }),
  historyOf: (path: string) => invoke<RunRecord | null>('history_of', { path }),
  historyDelete: (id: string) => invoke<boolean>('history_delete', { id }),
  historyRerun: (id: string) => invoke<Record<string, unknown>>('history_rerun', { id }),
  leftovers: () => invoke<string[]>('leftovers_list'),
  sweepLeftovers: (paths: string[]) => invoke<Cleanup>('leftovers_sweep', { paths }),
  keepLeftovers: (paths: string[]) => invoke<void>('leftovers_keep', { paths }),
  cancel: () => invoke<{ cancelled: boolean }>('cancel'),
  resultsQuery: (path: string, view: ResultsView, offset: number, limit: number) =>
    invoke<ResultsPage>('results_query', { path, view, offset, limit }),
  tableQuery: (path: string, view: ResultsView, offset: number, limit: number) =>
    invoke<ResultsPage>('table_query', { path, view, offset, limit }),
  resultsOpen: (path: string, onEvent: (e: BrowserEvent) => void) => {
    const ch = new Channel<BrowserEvent>()
    ch.onmessage = onEvent
    return invoke<ResultsHead>('results_open', { path, onEvent: ch })
  },
  resultsPosition: (path: string, view: ResultsView, row: number) =>
    invoke<number | null>('results_position', { path, view, row }),
  resultsNeighbours: (path: string, view: ResultsView, row: number | null, spectrum: string) =>
    invoke<NavAnswer>('results_neighbours', { path, view, row, spectrum }),
  revealOutput: (path: string, folder: boolean) => invoke<void>('reveal_output', { path, folder }),
  openOutput: (path: string) => invoke<void>('open_output', { path }),
  onMenu: (cb) => subscribe<string>('fastag:menu', cb),
  // An export is a job (GUI-DESIGN 6.1 item 11) with a Channel of its own.
  exportResults: (
    path: string,
    view: ResultsView,
    columns: string[],
    dest: string,
    format: ExportFormat,
    onEvent: (e: ExportEvent) => void
  ) => {
    const ch = new Channel<ExportEvent>()
    ch.onmessage = onEvent
    return invoke<number>('results_export', { path, view, columns, dest, format, onEvent: ch })
  },
  cancelExport: (jobId: number) => invoke<boolean>('results_cancel', { jobId }),
  exportReads: (path, dest, format, topN, minLength, onEvent) => {
    const ch = new Channel<ExportEvent>()
    ch.onmessage = onEvent
    return invoke<number>('denovo_export', { source: path, dest, format, topN, minLength, onEvent: ch })
  },
  // Read as text like every report (report.rs: size-capped, lossy UTF-8)
  // and parsed here (results/species.ts, P4). null: missing, unreadable or
  // empty, as before.
  species: async (path: string): Promise<SpeciesReport | null> => {
    const text = await invoke<string | null>('report_text', { path }).catch(() => null)
    return text == null ? null : parseSpecies(text, path)
  },
  // The Spectrum tab (spectrum.rs, P4): whether the CLI has -dump_spectrum,
  // and one spectrum's dump under the run's params (spectrum/dump.ts parses it).
  spectrumSupport: () => invoke<SpectrumSupport>('spectrum_support'),
  spectrumPeaks: (input: string, nativeId: string, params: Record<string, unknown> | null) =>
    invoke<SpectrumDump>('spectrum_peaks', { input, nativeId, params }),
  fastaSegment: (tags: string, database: FastaDatabase, identifier: string, start: number, end: number) =>
    invoke<FastaSegment>('fasta_segment', { tags, database, identifier, start, end }),
  report: (path: string) => invoke<string | null>('report_text', { path }),
  reportHead: (path: string) => invoke<string | null>('report_head', { path }),
  taxdbInfo: (explicit?: string) => invoke<TaxdbInfo | null>('taxdb_info', { explicit }),
  taxonomyStatus: (explicit?: string) => invoke<TaxonomyStatus>('taxonomy_status', { explicit }),
  dataStatus: () => invoke<DataStatus>('data_status'),

  loadSettings: () => invoke<Settings>('load_settings'),
  saveLast: (values: Record<string, unknown>) => invoke<boolean>('save_last', { values }),
  savePreset: (name: string, values: Record<string, unknown>) =>
    invoke<boolean>('save_preset', { name, values }),
  deletePreset: (name: string) => invoke<boolean>('delete_preset', { name }),

  // Built from a fixed template here (the renderer passes a number, never a URL),
  // so a crafted value cannot redirect the user elsewhere.
  openTaxon: async (taxid: number) => {
    const id = Number(taxid)
    if (!Number.isInteger(id) || id <= 0) return false
    await openUrl(`https://www.ncbi.nlm.nih.gov/Taxonomy/Browser/wwwtax.cgi?id=${id}`)
    return true
  },

  // A fixed URL (releaseAssets.ts), the only other one the opener allows.
  openDiaspextract: async () => {
    await openUrl(DIASPEXTRACT_RELEASES)
    return true
  },

  onCloseRequested: (cb) => subscribe<'close' | 'quit'>('fastag:close-requested', cb),
  answerClose: (quit: boolean) => invoke<void>('close_answer', { quit }),
  setBusy: (busy: boolean) => invoke<void>('set_ui_busy', { busy }),
  onDrop: (cb) => subscribe<DropRoute>('fastag:drop', cb),
  onDragHover: (cb) => subscribe<boolean>('fastag:drag', cb),
  notify: (title: string, body: string) => invoke<void>('notify_finished', { title, body }),

  // In-app feedback (src-tauri/src/feedback.rs, feedback_capture.rs). The
  // screenshot crosses the IPC as raw bytes in one binary frame each way
  // (feedback/frame.ts), not as JSON numbers or base64.
  feedbackCapture: async () => {
    const buf = await invoke<ArrayBuffer>('feedback_capture')
    const { json, png } = unframe<Omit<NativeCapture, 'png'>>(buf)
    return { ...json, png }
  },
  feedbackPlatform: () => invoke<FeedbackPlatform>('feedback_platform'),
  feedbackRun: (out) => invoke<RunInfo | null>('feedback_run', { out }),
  feedbackSave: (draft, png) => invoke<FeedbackSaved>('feedback_save', frame(draft, png)),
  feedbackList: () => invoke<FeedbackSummary[]>('feedback_list'),
  feedbackDelete: (id) => invoke<void>('feedback_delete', { id }),
  feedbackDeleteAll: () => invoke<number>('feedback_delete_all'),
  feedbackReveal: (id, seq) => invoke<void>('feedback_reveal', { id, seq: seq ?? null }),
  feedbackExport: (id, include, seq) => invoke<FeedbackExported>('feedback_export', { id, include, seq: seq ?? null }),
  feedbackSetStatus: (id, status, issueUrl) => invoke<void>('feedback_set_status', { id, status, issueUrl: issueUrl ?? null }),
  // Built from a fixed template here (as openTaxon): the renderer passes
  // the title, id and kind, never a URL (the opener is scoped to it too).
  openFeedbackIssue: async (d) => {
    const url = issueUrl(d)
    if (!url) return false
    await openUrl(url)
    return true
  }
}

export default api

window.fastag = api
