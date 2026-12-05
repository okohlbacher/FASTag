// The window.fastag bridge of the Playwright e2e build (`vite build --mode
// e2e`, GUI-DESIGN section 9). main.tsx loads it only when __E2E__ is true,
// so a normal `vite build` tree-shakes it out (scripts/check-dist-clean.mjs
// checks the release dist/ for its strings).
//
// The page picks a scenario with ?fixture=<name>. Every scenario plays a
// simulated CLI over the test mock: each run streams log lines and progress
// and then ends. The tags table is the real FASTag 1.11.0 output for the
// public E. coli fixture (test/fixtures/Ecoli_MS2_small.mzML, see
// e2e-web/fixtures/README.md); the reports are src/fixtures.
//
//   default     single runs succeed (run01.mzML)
//   batch-fail  a three-file batch where run02 fails, run01 and run03 finish
//   big         the tags table has 10,000,000 rows (served page by page)
//   slow        a run goes on until it is cancelled (close guard, busy state)
//   lastused    the last session ran with -tag_length 7 -species_out auto
//   existing    run01.tags.tsv exists, and the run record says the run of
//               the last session that wrote it was cancelled
//   rank        D5: the E-value order of the tags is "being built" until a
//               spec calls finishRanking(); until then a query sorted by
//               E-value is served in file order (ranked: false), as
//               browser.rs does
//   gate, gate-1.11, gate-da, gate-call
//               P2b Overview: a run prints the real log of FASTag on a gate
//               PXD and its reports and species report are the real ones
//               (src/fixtures/cli, testing/cliFixtures.ts): integration/1.12
//               on PXD003531, 1.11.0 on it (the 1.12 output absent), 1.12 on
//               the Da run PXD010783, and 1.12 with -species_call decoy
//   view        P3: the tags table's views as browser.rs builds them (every
//               filter, the per-spectrum rule, a sort by any column) and
//               export as a job; the text of each export is kept in
//               window.__fastagE2E.exports
//   denovo      P3 PR b: the view fixture on the real E. coli tags with the
//               res_conf and usi columns (src/fixtures/denovo); its
//               Stitch/ALPS export job converts them with export/denovo.ts
//               (as denovo.rs would) and keeps the reads in
//               mock.readsWrites
//   gate-recon, gate-recon-loc
//               P4c viewers: a run prints the real log of the PXD014764
//               recon run (integration/1.12, -recon_out -delta_out
//               -massgap_out -glyco) or of the E. coli recon run (1.11.1,
//               with -recon_localize and an mzTab -recon_id_out), and its
//               reply names those outputs whatever the form sent; their
//               files are the real ones (testing/cliFixtures.ts RECON_CASES)
//   spectrum    P4 PR a: the view fixture on the real E. coli tags, with a
//               CLI that has -dump_spectrum: the Spectrum tab dumps the real
//               peaks of each spectrum (src/fixtures/cli/v112-ecoli-dump,
//               the G1 CLI's output for those tags), and the run record of
//               /data/run01.tags.tsv names its input and parameters
//   dbhit       the spectrum scenario on the tags of a -fasta -fasta_proteins 3
//               run of the development CLI (src/fixtures/cli-dev): the
//               Database hit cells name the proteins, the Spectrum tab aligns
//               the tags on /data/ecoli.fasta (the run's -fasta, served by
//               fastaSegment), and the run's QC report is the qc_version 3
//               one of PXD000001 (original TMT 6-plex, 127C/129C; its reporter channels)
//   spectrum-1.11  the same with a CLI that cannot dump spectra (the
//               backend's answer for a CLI that cannot run or is of another
//               version): no Spectrum tab, and the row action says so
//   gate-batch  P2b Batch summary: Add folder… on /data lists eight spectra
//               files, one per job of a real batch (src/fixtures/cli/batch,
//               testing/batchFixtures.ts): each prints that job's log and
//               serves its reports; /data/pxd006096-dia.mzML is refused
//               with exit 11 (raw DIA, E7). Choose output folder… picks /out.
//               SDRF… picks /data/gate-batch.sdrf.tsv, the synthetic SDRF of
//               src/fixtures/sdrf (its bytes fetched as they are, BOM and
//               CRLF included), and the taxonomy is the bundled pruned dump.
//   iontrap-probe  P2b: the CLI has -probe_input, and run01.mzML probes as
//               the ion-trap gate input (src/fixtures/probe/iontrap)
//   dia-probe   P2b: the CLI has -probe_input, and run01.mzML probes as
//               raw DIA (src/fixtures/probe/dia_raw)
//   orbitrap-probe  P2b: the CLI has -probe_input, and run01.mzML probes
//               as the Orbitrap HCD gate input (its index stale, as FASTag
//               1.12 reports it; src/fixtures/probe/orbitrap)
//   iontrap     P2b: a CLI without the probe; a run of run01.mzML prints
//               the real FASTag 1.12 log of the ion-trap gate input at
//               20 ppm and writes its digest and label reports
//               (src/fixtures/cli-1.12/iontrap_20ppm.*)
//   dia-refusal P2b: a run prints FASTag 1.12's real raw-DIA refusal and
//               exits 11 (src/fixtures/cli-1.12/dia_raw.*)
//   workflows   review round 3: a run of each Setup workflow plays one real
//               FASTag 1.15.3 run of that workflow on the E. coli example
//               (src/fixtures/cli-1.15/workflows): its log, its tags table
//               and every report it wrote, so the Overview, the report tabs
//               and Tags agree. The workflow is the one the run call names.
//
// &hold=probes holds every probe until a spec calls
// __fastagE2E.mock.releaseProbes() (a probe still in flight).
//
// &start=defaults starts the session from FASTag's defaults instead of the
// task the app lands on ("Generate tags"): the specs written
// before P2a PR u check what a run from the defaults sends.
//
// Every scenario records each run that ends in the mock's run record, as
// fastag.rs does: the History view lists it, and its argv is the command
// line the run reply offered (e2eCommand, the argv build_args writes). The
// Setup footer's Copy command line answers the same argv (command_of).
//
// window.__fastagE2E gives the specs the mock and a few controls.

import { installMockBridge, type MockBridge } from './mockBridge'
import { DEFAULTS, type Origin } from '../setup/tasks'
import type { BrowserEvent, DropRoute, ExportFormat, ResultsPage, ResultsView, RunEvent, RunStarted } from '../types'
import ecoliTags from '../../e2e-web/fixtures/ecoli.tags.tsv?raw'
import ecoliResConf from '../fixtures/denovo/ecoli.res_conf.tags.tsv?raw'
import ecoliDumps from '../fixtures/cli/v112-ecoli-dump/dumps.ppm.jsonl?raw'
import ecoliDumpsDa from '../fixtures/cli/v112-ecoli-dump/dumps.da.jsonl?raw'
import fastaTags from '../fixtures/cli-dev/ecoli-fasta-proteins/run01.tags.tsv?raw'
import ecoliFasta from '../fixtures/cli-dev/ecoli-fasta-proteins/ecoli.fasta?raw'
import tmtQcV3 from '../fixtures/cli-dev/pxd000001-qc/run.qc.tsv?raw'
import { splitDumps } from '../spectrum/dump'
import digestTsv from '../fixtures/digest.tsv?raw'
import labelTsv from '../fixtures/label.tsv?raw'
import massgapTsv from '../fixtures/massgap.tsv?raw'
import { CLI_CASES, logLines, RECON_CASES, type CliCase, type ReconCase } from './cliFixtures'
import { speciesFromTsv } from './speciesTsv'
import { BATCH_CASES, DIA_REFUSAL } from './batchFixtures'
import gateSdrfUrl from '../fixtures/sdrf/gate-batch.sdrf.tsv?url'
import taxNodes from '../fixtures/sdrf/nodes.dmp?raw'
import taxNames from '../fixtures/sdrf/names.dmp?raw'

// The ?fixture= names of the real-CLI Overview scenarios.
const GATE: Record<string, CliCase> = {
  gate: CLI_CASES.v112,
  'gate-1.11': CLI_CASES.v111,
  'gate-da': CLI_CASES.v112Da,
  'gate-call': CLI_CASES.v112Call
}
import iontrapProbe from '../fixtures/probe/iontrap.probe.jsonl?raw'
import diaRawProbe from '../fixtures/probe/dia_raw.probe.jsonl?raw'
import orbitrapProbe from '../fixtures/probe/orbitrap.probe.jsonl?raw'
import it20Digest from '../fixtures/cli-1.12/iontrap_20ppm.digest.tsv?raw'
import it20Label from '../fixtures/cli-1.12/iontrap_20ppm.label.tsv?raw'
import it20Err from '../fixtures/cli-1.12/iontrap_20ppm.stderr?raw'
import it20Out from '../fixtures/cli-1.12/iontrap_20ppm.stdout?raw'
import diaErr from '../fixtures/cli-1.12/dia_raw.stderr?raw'
import qcTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.qc.tsv?raw'
import censusSortedTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.census_sorted.tsv?raw'
// A real census summary (FASTag 1.11, PXD003531) beside the ranking.
import censusSummaryTsv from '../fixtures/cli/batch/pxd003531/run.tags.census_summary.tsv?raw'
import shortlistTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.shortlist.tsv?raw'
import manifest from '../params.generated.json'
import pkg from '../../package.json'
import diaOut from '../fixtures/cli-1.12/dia_raw.stdout?raw'

// One real run per workflow (fixtures/cli-1.15/workflows/<workflow>/<file>).
const WORKFLOW_FILES = import.meta.glob('../fixtures/cli-1.15/workflows/*/*', { query: '?raw', import: 'default', eager: true }) as Record<string, string>
/// The files of the run of @p wf, by name; the tags table it shares with
/// another workflow (README there) under its own name.
function workflowRun(wf: string): Record<string, string> {
  const files: Record<string, string> = {}
  for (const [k, text] of Object.entries(WORKFLOW_FILES)) {
    const m = /workflows\/([^/]+)\/([^/]+)$/.exec(k)
    if (m && m[1] === wf) files[m[2]] = text
  }
  const shared: Record<string, string> = { triage: 'run-qc', 'db-reduction': 'mass-shift' }
  if (!files['run01.tags.tsv'] && shared[wf]) files['run01.tags.tsv'] = workflowRun(shared[wf])['run01.tags.tsv']
  return files
}

// The ?fixture= names of the P4c viewer scenarios.
const RECON: Record<string, ReconCase> = {
  'gate-recon': RECON_CASES.human,
  'gate-recon-loc': RECON_CASES.ecoli
}

/// A string a release dist/ must never contain.
export const E2E_MARKER = '__FASTAG_E2E_BRIDGE__'

export interface E2EControls {
  marker: string
  fixture: string
  mock: MockBridge
  /// The backend's close guard asking (a close or quit while busy).
  requestClose(what: 'close' | 'quit'): void
  /// An OS file drop as drop.rs routes it, and a native menu click.
  drop(route: Partial<DropRoute>): void
  menu(action: string): void
  /// rank fixture: progress of the E-value order, and its end (Ranked).
  rankProgress(done: number, total: number): void
  finishRanking(): void
  /// view fixture: every export written, in order.
  exports: { dest: string; format: ExportFormat; text: string }[]
  /// view fixture, with mock.holdExport: end the held export (Done).
  finishExport(): void
}

declare global {
  interface Window {
    __fastagE2E?: E2EControls
  }
}

// A table's header and rows, as tableQuery serves them.
interface TableRows {
  columns: string[]
  rows: string[][]
}

interface Script {
  // The phase (progress.rs) the run is in while it prints them.
  phase: string
  lines: string[]
  ok: boolean
  code: number | null
  // Never ends on its own (until Cancel).
  hang?: boolean
  // ms between two log lines (default 40).
  step?: number
}

function parseTsv(text: string): { columns: string[]; rows: string[][] } {
  const [head, ...lines] = text.replace(/\r/g, '').split('\n').filter((l) => l !== '')
  return { columns: head.split('\t'), rows: lines.map((l) => l.split('\t')) }
}

const base = (p: string): string => p.slice(p.lastIndexOf('/') + 1)

/// browser.rs's order: finite numbers by value, then every other cell by its
/// bytes (UTF-16 order is byte order for this ASCII fixture), ties in file
/// order; descending reverses each block on its own.
export function rankOrder(cells: string[], desc: boolean): number[] {
  const num = (c: string): number | null => {
    const t = c.trim() === c && c !== '' ? Number(c) : NaN
    return Number.isFinite(t) && !/^(0x|[+-]?inf|nan)/i.test(c) ? t : null
  }
  const ids = cells.map((_, i) => i)
  const nums = ids.filter((i) => num(cells[i]) !== null)
  const strs = ids.filter((i) => num(cells[i]) === null)
  const sgn = desc ? -1 : 1
  nums.sort((a, b) => sgn * (num(cells[a])! - num(cells[b])!) || a - b)
  strs.sort((a, b) => (cells[a] < cells[b] ? -sgn : cells[a] > cells[b] ? sgn : a - b))
  return [...nums, ...strs]
}

/// f64::from_str's grammar (Rust): what the backend reads as a number.
const RUST_F64 = /^[+-]?(inf|infinity|nan|(\d+\.?\d*|\.\d+)(e[+-]?\d+)?)$/i

function rustF64(cell: string): number | null {
  if (!RUST_F64.test(cell)) return null
  const s = cell.toLowerCase().replace(/^\+/, '')
  if (/^-?inf(inity)?$/.test(s)) return s.startsWith('-') ? -Infinity : Infinity
  if (/^-?nan$/.test(s)) return NaN
  return Number(s)
}

/// The most rows one page of browser.rs's results_query holds (MAX_WINDOW):
/// a larger limit is cut to it.
export const MAX_WINDOW = 1000

/// The rows of @p view over @p columns/@p rows as browser.rs builds them:
/// the filters (bound by column name), the per-spectrum rule (the first N
/// of each spectrum in E-value order, after the other filters), then the
/// sort: finite numbers by value, everything else by its text (UTF-16
/// order is byte order for this ASCII fixture), ties in file order, each
/// block reversed on its own when descending.
export function viewIds(columns: string[], rows: string[][], view: ResultsView): number[] {
  const exact = !!view.spectrum && !!view.spectrumExact
  const col = (n: string): number => columns.indexOf(n)
  const get = (r: string[], c: number): string => r[c] ?? ''
  const [sp, len, ev, hit] = [col('spectrum'), col('length'), col('evalue'), col('fasta_hit')]
  const needle = view.spectrum ? view.spectrum.toLowerCase() : ''
  const entrap = (v: string): boolean => v === 'efwd' || v === 'erev'
  const u32 = (s: string): number | null => (/^\+?\d+$/.test(s) && Number(s) <= 4294967295 ? Number(s) : null)
  let ids = rows.map((_, i) => i).filter((i) => {
    const r = rows[i]
    if (exact && sp >= 0 && get(r, sp) !== view.spectrum) return false
    if (!exact && needle && sp >= 0 && !get(r, sp).toLowerCase().includes(needle)) return false
    if (view.minLength != null && len >= 0) {
      const v = u32(get(r, len))
      if (v == null || v < view.minLength) return false
    }
    if (view.maxEvalue != null && ev >= 0) {
      const v = rustF64(get(r, ev))
      if (v == null || !(v <= view.maxEvalue)) return false
    }
    if (view.fastaHit && hit >= 0) {
      const v = get(r, hit)
      if (view.fastaHit === 'only' && (v === '-' || entrap(v))) return false
      if (view.fastaHit === 'none' && !(v === '-' || entrap(v))) return false
      if (view.fastaHit === 'entrapment' && !entrap(v)) return false
    }
    return true
  })
  const key = (c: string): { num: number | null; s: string } => {
    const v = rustF64(c)
    return { num: v != null && Number.isFinite(v) ? v : null, s: c }
  }
  const cmp = (a: { num: number | null; s: string }, b: { num: number | null; s: string }): number => {
    // f64::total_cmp: -0 sorts before 0.
    if (a.num != null && b.num != null) return a.num - b.num || Number(Object.is(b.num, -0)) - Number(Object.is(a.num, -0))
    if (a.num != null) return -1
    if (b.num != null) return 1
    return a.s < b.s ? -1 : a.s > b.s ? 1 : 0
  }
  if (view.perSpectrum && view.perSpectrum > 0 && sp >= 0 && ev >= 0) {
    const byEv = ids.slice().sort((a, b) => cmp(key(get(rows[a], ev)), key(get(rows[b], ev))) || a - b)
    const count = new Map<string, number>()
    const keep = new Set<number>()
    for (const i of byEv) {
      const s = get(rows[i], sp)
      const c = count.get(s) ?? 0
      if (c < view.perSpectrum) {
        count.set(s, c + 1)
        keep.add(i)
      }
    }
    ids = ids.filter((i) => keep.has(i))
  }
  const s = view.sort
  const sc = s ? col(s.column) : -1
  if (s && sc >= 0) {
    ids.sort((a, b) => {
      const ka = key(get(rows[a], sc))
      const kb = key(get(rows[b], sc))
      if ((ka.num == null) !== (kb.num == null)) return ka.num == null ? 1 : -1
      const o = cmp(ka, kb)
      return (s.desc ? -o : o) || a - b
    })
  }
  return ids
}

/// One export line as browser.rs writes it.
export function exportLine(cells: string[], format: ExportFormat): string {
  if (format === 'tsv') return cells.join('\t') + '\n'
  return cells.map((c) => (/[,"\r\n]/.test(c) ? `"${c.replace(/"/g, '""')}"` : c)).join(',') + '\r\n'
}

/// The argv fastag.rs build_args writes for @p params, binary first (the
/// same rules for the values the e2e form sends): -in and -out, each switch
/// that is on by its name, each value as its own element (a list item by
/// item, a cleared list as ''), and -progress_events and -params_out
/// (<out> with its extension replaced by .params.ini) last.
export function e2eCommand(bin: string, params: Record<string, unknown>, out: string): string[] {
  const argv = [bin, '-in', String(params['in']), '-out', out]
  const p = (params['params'] ?? {}) as Record<string, unknown>
  for (const [name, v] of Object.entries(p)) {
    if (v === true) argv.push(`-${name}`)
    else if (Array.isArray(v)) {
      const items = v.map(String).filter((x) => x.trim() !== '')
      if (items.length) argv.push(`-${name}`, ...items)
    } else if ((typeof v === 'string' && v.trim() !== '') || typeof v === 'number') argv.push(`-${name}`, String(v).trim())
  }
  argv.push('-progress_events')
  const slash = Math.max(out.lastIndexOf('/'), out.lastIndexOf('\\'))
  const dot = out.lastIndexOf('.')
  if (out) argv.push('-params_out', `${dot > slash ? out.slice(0, dot) : out}.params.ini`)
  return argv
}

/// Installs the bridge; returns where the session starts (?start=).
export function installE2EBridge(): Origin | undefined {
  const query = new URLSearchParams(window.location.search)
  const fixture = query.get('fixture') ?? 'default'
  const mock = installMockBridge()
  mock.recordRuns = true
  // The CLI of the app's own version (decision 19: the app runs no other)
  // and every option of the manifest (params.generated.json).
  // -probe_input is left out: the probe fixtures add it with their output.
  // gate-1.11 plays the tables FASTag 1.11.0 wrote, with the 1.11 option list.
  const old = fixture === 'gate-1.11'
  mock.binaryInfo = { bin: '/e2e/FASTag', source: 'env', ok: true, version: pkg.version, detail: 'e2e fixture: no CLI', appVersion: pkg.version, versionMismatch: false }
  if (!old) {
    const options = (manifest.params as { name: string }[]).map((p) => p.name).filter((n) => n !== 'probe_input')
    mock.cliOptions = { options, ok: true, detail: `${options.length} options` }
    mock.spectrumSupportResult = { supported: true, probed: true, detail: 'the CLI has -dump_spectrum' }
  }
  // Copy command line (Setup) answers the argv the run reply offers and
  // History records, as fastag.rs builds both with command_of.
  mock.commandOf = (call) => e2eCommand(mock.binaryInfo.bin, call as unknown as Record<string, unknown>, call.out)
  const tags = parseTsv(fixture === 'denovo' ? ecoliResConf : fixture === 'dbhit' ? fastaTags : ecoliTags)
  if (fixture === 'denovo') mock.tagsFiles['/data/run01.tags.tsv'] = ecoliResConf
  mock.resultsColumns = tags.columns
  mock.resultsRows = tags.rows
  // The reports of the Run QC, Database reduction and Identifiability
  // triage workflows (real FASTag 1.15.2 output, src/fixtures/cli-1.15),
  // where a run of run01.mzML writes them.
  const workflowFiles: Record<string, string> = {
    '/data/run01.qc.tsv': qcTsv,
    '/data/run01.shortlist.tsv': shortlistTsv,
    '/data/run01.census_sorted.tsv': censusSortedTsv,
    '/data/run01.tags.census_summary.tsv': censusSummaryTsv
  }
  mock.reportFiles = {
    '/data/run01.digest.tsv': digestTsv,
    '/data/run01.label.tsv': labelTsv,
    '/data/run01.massgap.tsv': massgapTsv,
    ...workflowFiles
  }
  mock.nextPickInput = '/data/run01.mzML'
  mock.nextPickInputs = ['/data/run01.mzML', '/data/run02.mzML', '/data/run03.mzML']
  mock.nextPickResults = '/data/run01.tags.tsv'
  mock.nextPickReport = '/data/run01.digest.tsv'

  const gate = GATE[fixture]
  if (gate) {
    // The glyco table of the recon gate run, where a -glyco run of run01
    // writes it (the gate case has the log line, not the table).
    mock.reportFiles = { '/data/run01.digest.tsv': gate.digest, '/data/run01.label.tsv': gate.label, '/data/run01.tags.glyco.tsv': RECON_CASES.human.glyco, ...workflowFiles }
    mock.speciesResult = speciesFromTsv(gate.species, '/data/run01.tags.species.tsv')
  }
  const recon = RECON[fixture]
  if (recon) {
    mock.reportFiles = {
      '/data/run01.massgap.tsv': recon.massgap,
      '/data/run01.recon.tsv': recon.recon,
      '/data/run01.delta.tsv': recon.delta,
      '/data/run01.tags.glyco.tsv': recon.glyco,
      ...(recon.mzTab ? { '/data/run01.recon.mzTab': recon.mzTab } : {}),
      ...workflowFiles
    }
  }
  // gate-batch: the jobs by input, in the folder's (name) order.
  const batchCases = Object.values(BATCH_CASES)
  const batchInput = (name: string, dir = '/data'): string => `${dir}/${name}.mzML`
  if (fixture === 'gate-batch') {
    const names = [...batchCases.map((c) => c.name), DIA_REFUSAL.name].sort()
    mock.nextPickFolder = '/data'
    mock.folderFiles = { '/data': names.map((n) => batchInput(n)), '/out': [] }
    // Reports wherever the batch puts them: beside the inputs or in /out.
    for (const dir of ['/data', '/out'])
      for (const c of batchCases) {
        mock.reportFiles[`${dir}/${c.name}.digest.tsv`] = c.digest
        mock.reportFiles[`${dir}/${c.name}.label.tsv`] = c.label
        mock.speciesFiles[`${dir}/${c.name}.tags.species.tsv`] = speciesFromTsv(c.species, `${dir}/${c.name}.tags.species.tsv`)
      }
    // P4 SDRF: the file's bytes as committed (fetched, not decoded), and
    // the taxonomy dumps the species call uses.
    mock.nextPickSdrf = '/data/gate-batch.sdrf.tsv'
    mock.taxonomyResult = { nodesPath: '/opt/FASTag/taxonomy/nodes.dmp', namesPath: '/opt/FASTag/taxonomy/names.dmp', nodes: taxNodes, names: taxNames }
    const sdrfRead = mock.sdrfRead
    mock.sdrfRead = async (path) => {
      if (path === '/data/gate-batch.sdrf.tsv' && !mock.sdrfFiles[path])
        mock.sdrfFiles[path] = new Uint8Array(await (await fetch(gateSdrfUrl)).arrayBuffer())
      return sdrfRead(path)
    }
  }
  // P2b: the inspector. A CLI whose --helphelp lists -probe_input.
  if (fixture === 'iontrap-probe' || fixture === 'dia-probe' || fixture === 'orbitrap-probe') {
    mock.cliOptions = { options: [...mock.cliOptions.options, 'probe_input'], ok: true, detail: 'e2e fixture' }
    mock.probeOutputs['/data/run01.mzML'] =
      fixture === 'dia-probe' ? diaRawProbe : fixture === 'orbitrap-probe' ? orbitrapProbe : iontrapProbe
    // The other files of the fixture's batch read as Orbitrap runs: a probe
    // of a file without output is a file the CLI cannot read (a block).
    for (const f of ['/data/run02.mzML', '/data/run03.mzML']) mock.probeOutputs[f] = orbitrapProbe
  }
  if (query.get('hold') === 'probes') mock.holdProbes = true
  if (fixture === 'iontrap') {
    mock.reportFiles = { '/data/run01.digest.tsv': it20Digest, '/data/run01.label.tsv': it20Label }
  }
  if (fixture === 'lastused') {
    mock.settings.lastUsed = { tag_length: '7', species_out: 'auto' }
  }
  if (fixture === 'existing') {
    mock.existingOutputs = ['/data/run01.tags.tsv']
    mock.history = [
      {
        id: '1762419600000-1',
        input: '/data/run01.mzML',
        outputs: ['/data/run01.tags.tsv'],
        cwd: '/data',
        argv: ['/e2e/FASTag', '-in', '/data/run01.mzML', '-out', '/data/run01.tags.tsv'],
        status: 'cancelled',
        exitCode: null,
        message: 'cancelled',
        start: 1762419600000,
        end: 1762419690000,
        cleanup: { removed: [], renamed: [], failed: ['/data/run01.tags.tsv'] }
      }
    ]
  }
  // A finished run with a long input name and many outputs (the History
  // table must keep them within the window: ellipsis, one output per line).
  if (fixture === 'long-names') {
    const stem = '/data/PXD001/TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210'
    const outputs = ['tags.tsv', 'digest.tsv', 'label.tsv', 'species.tsv', 'massgap.tsv', 'recon.tsv', 'glyco.tsv'].map((x) => `${stem}.${x}`)
    mock.history = [
      {
        id: '1762419600000-long',
        input: `${stem}.mzML`,
        outputs,
        cwd: '/data/PXD001',
        argv: ['/e2e/FASTag', '-in', `${stem}.mzML`, '-out', outputs[0]],
        status: 'ok',
        exitCode: 0,
        message: '',
        start: 1762419600000,
        end: 1762419690000,
        tags: 22992,
        cleanup: { removed: [], renamed: [], failed: [] }
      }
    ]
  }
  // A run of an earlier session that the app did not see end (sweep.rs
  // recover): recorded as failed, its partial table and a .part offered.
  if (fixture === 'interrupted') {
    mock.history = [
      {
        id: '1762419600000-interrupted',
        input: '/data/run01.mzML',
        outputs: ['/data/run01.tags.tsv', '/data/run01.digest.tsv'],
        cwd: '/data',
        argv: ['/e2e/FASTag', '-in', '/data/run01.mzML', '-out', '/data/run01.tags.tsv'],
        status: 'failed',
        exitCode: null,
        message: 'interrupted: the app ended while this run was in progress',
        start: 1762419600000,
        end: 1762419660000,
        cleanup: { removed: [], renamed: [], failed: [] }
      }
    ]
    mock.leftoverFiles = ['/data/run01.tags.tsv', '/data/run01.digest.tsv.part']
  }
  if (fixture === 'big') {
    const N = 10_000_000
    mock.resultsQuery = (path, view, offset, limit): Promise<ResultsPage> => {
      mock.resultsQueryCalls.push({ path, view, offset, limit })
      const rows: string[][] = []
      for (let i = offset; i < Math.min(N, offset + limit); i++) {
        const r = tags.rows[i % tags.rows.length].slice()
        r[0] = `controllerType=0 controllerNumber=1 scan=${i}`
        rows.push(r)
      }
      return Promise.resolve({ columns: tags.columns, totalRows: N, matchedRows: N, rows })
    }
  }

  const exports: { dest: string; format: ExportFormat; text: string }[] = []
  let held: { jobId: number; finish: () => void; cancel: () => void } | null = null
  if (fixture === 'workflows') {
    // The peaks of the E. coli spectra at 0.3 Da (the runs' tolerance), as
    // the Spectrum tab dumps them.
    for (const d of splitDumps(ecoliDumpsDa)) {
      const id = (JSON.parse(d.slice(0, d.indexOf('\n'))) as { native_id: string }).native_id
      mock.spectrumDumps[id] = d
    }
    // The tags table of the run shown, filtered and sorted as browser.rs
    // does (the Spectrum tab asks for one spectrum's tags).
    const ids = (view: ResultsView): number[] => viewIds(mock.resultsColumns, mock.resultsRows, view)
    mock.resultsQuery = (path, view, offset, limit): Promise<ResultsPage> => {
      mock.resultsQueryCalls.push({ path, view, offset, limit })
      const all = ids(view)
      const sel = all.slice(offset, offset + Math.min(limit, MAX_WINDOW))
      return Promise.resolve({
        columns: mock.resultsColumns,
        totalRows: mock.resultsRows.length,
        matchedRows: all.length,
        rows: sel.map((i) => mock.resultsRows[i]),
        rowIds: sel,
        ranked: true,
        pending: false
      })
    }
    mock.resultsPosition = (_path, view, row) => Promise.resolve(ids(view).indexOf(row))
  }
  // The tables each resultsQuery reads, by path (the tags elsewhere).
  const tables: Record<string, TableRows> = {}
  if (fixture === 'spectrum' || fixture === 'spectrum-1.11' || fixture === 'dbhit') {
    const has = fixture !== 'spectrum-1.11'
    mock.spectrumSupportResult = has
      ? { supported: true, probed: true, detail: 'the CLI has -dump_spectrum' }
      : { supported: false, probed: false, detail: 'the CLI cannot run' }
    // dbhit ran at 0.3 Da: the peaks as dumped at that tolerance.
    for (const d of splitDumps(fixture === 'dbhit' ? ecoliDumpsDa : ecoliDumps)) {
      const id = (JSON.parse(d.slice(0, d.indexOf('\n'))) as { native_id: string }).native_id
      mock.spectrumDumps[id] = d
    }
    mock.history = [
      {
        id: '1762419600000-1',
        input: '/data/run01.mzML',
        outputs: ['/data/run01.tags.tsv'],
        cwd: '/data',
        argv: ['/e2e/FASTag', '-in', '/data/run01.mzML', '-out', '/data/run01.tags.tsv', '-threads', '1', '-progress_events'],
        status: 'ok',
        exitCode: 0,
        message: null,
        start: 1762419600000,
        end: 1762419690000,
        cleanup: { removed: [], renamed: [], failed: [] },
        params: { threads: '1' },
        tags: tags.rows.length
      }
    ]
  }
  if (fixture === 'dbhit') {
    // The run's -fasta, and its record with it (the Spectrum tab reads the
    // database path from the run's parameters).
    const db: Record<string, string> = {}
    let id = ''
    for (const l of ecoliFasta.split(/\r?\n/)) {
      if (l.startsWith('>')) {
        id = l.slice(1).split(/\s/)[0]
        db[id] = `${l.slice(1 + id.length).trim()}\t`
      } else if (id) db[id] += l.replace(/[^A-Za-z]/g, '').toUpperCase()
    }
    mock.fastaFiles['/data/ecoli.fasta'] = db
    const params = { threads: '1', fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da', fasta: '/data/ecoli.fasta', extension: '3' }
    mock.history = mock.history.map((r) => ({ ...r, params, argv: [...r.argv.slice(0, -1), '-fasta', '/data/ecoli.fasta', '-fasta_proteins', '3', '-progress_events'] }))
    mock.reportFiles['/data/run01.qc.tsv'] = tmtQcV3
  }
  if (fixture === 'view' || fixture === 'denovo' || fixture === 'spectrum' || fixture === 'spectrum-1.11' || fixture === 'dbhit') {
    const ids = (view: ResultsView): number[] => viewIds(tags.columns, tags.rows, view)
    // The run's other tables are not open in a Results table: browser.rs
    // refuses them to resultsQuery, and tableQuery reads them.
    const serve = (t: TableRows, view: ResultsView, offset: number, limit: number): Promise<ResultsPage> => {
      const all = viewIds(t.columns, t.rows, view)
      const sel = all.slice(offset, offset + Math.min(limit, MAX_WINDOW))
      return Promise.resolve({
        columns: t.columns,
        totalRows: t.rows.length,
        matchedRows: all.length,
        rows: sel.map((i) => t.rows[i]),
        rowIds: sel,
        ranked: true,
        pending: false
      })
    }
    mock.resultsQuery = (path, view, offset, limit): Promise<ResultsPage> => {
      mock.resultsQueryCalls.push({ path, view, offset, limit })
      return path in tables ? Promise.reject('cancelled') : serve(tags, view, offset, limit)
    }
    mock.tableQuery = (path, view, offset, limit): Promise<ResultsPage> => {
      mock.tableQueryCalls.push({ path, view, offset, limit })
      return path in tables ? serve(tables[path], view, offset, limit) : Promise.reject(`cannot open ${path}`)
    }
    mock.resultsPosition = (_path, view, row) => Promise.resolve(ids(view).indexOf(row))
    // A job: progress, then the file, as browser.rs start_export.
    mock.exportResults = (path, view, columns, dest, format, onEvent) => {
      // As guard.rs: never over a file the mock serves.
      if (Object.prototype.hasOwnProperty.call(mock.reportFiles, dest) || Object.prototype.hasOwnProperty.call(mock.tagsFiles, dest))
        return Promise.reject(new Error(`A file with this name exists. Choose another name. (${dest})`))
      mock.exportCalls.push({ path, view, columns, dest })
      mock.exportFormats.push(format)
      const jobId = ++mock.lastExportId
      const pick = columns.map((c) => tags.columns.indexOf(c)).filter((j) => j >= 0)
      const rows = ids(view)
      const finish = (): void => {
        let text = exportLine(pick.map((j) => tags.columns[j]), format)
        for (const i of rows) text += exportLine(pick.map((j) => tags.rows[i][j] ?? ''), format)
        exports.push({ dest, format, text })
        onEvent({ kind: 'progress', jobId, done: rows.length, total: rows.length })
        onEvent({ kind: 'done', jobId, rows: rows.length, dest })
      }
      setTimeout(() => {
        onEvent({ kind: 'progress', jobId, done: 0, total: rows.length })
        if (!mock.holdExport) return finish()
        // Held (mock.holdExport): half way, until finishExport() or Cancel.
        onEvent({ kind: 'progress', jobId, done: Math.floor(rows.length / 2), total: rows.length })
        held = { jobId, finish, cancel: () => onEvent({ kind: 'cancelled', jobId }) }
      }, 20)
      return Promise.resolve(jobId)
    }
    mock.cancelExport = (jobId) => {
      mock.exportCancelCalls.push(jobId)
      const h = held
      if (h?.jobId !== jobId) return Promise.resolve(false)
      held = null
      setTimeout(h.cancel, 10)
      return Promise.resolve(true)
    }
  }

  let ranked = fixture !== 'rank'
  let rankCb: ((e: BrowserEvent) => void) | null = null
  if (fixture === 'rank') {
    const ev = tags.columns.indexOf('evalue')
    const order = (desc: boolean): number[] => rankOrder(tags.rows.map((r) => r[ev] ?? ''), desc)
    mock.resultsOpen = (path, onEvent) => {
      mock.resultsOpenCalls.push(path)
      rankCb = onEvent
      setTimeout(() => onEvent({ kind: 'indexed', generation: 1, totalRows: tags.rows.length }), 10)
      return Promise.resolve({ generation: 1, columns: tags.columns, rows: tags.rows.slice(0, 1000), complete: false })
    }
    const sortedIds = (view: ResultsView): { ids: number[]; ranked: boolean } => {
      const s = view.sort
      if (!s) return { ids: tags.rows.map((_, i) => i), ranked: true }
      if (s.column === 'evalue' && !ranked) return { ids: tags.rows.map((_, i) => i), ranked: false }
      if (s.column === 'evalue') return { ids: order(s.desc), ranked: true }
      const j = tags.columns.indexOf(s.column)
      const ids = tags.rows.map((_, i) => i)
      ids.sort((a, b) => (tags.rows[a][j] < tags.rows[b][j] ? -1 : tags.rows[a][j] > tags.rows[b][j] ? 1 : a - b))
      if (s.desc) ids.reverse()
      return { ids, ranked: true }
    }
    mock.resultsQuery = (path, view, offset, limit): Promise<ResultsPage> => {
      mock.resultsQueryCalls.push({ path, view, offset, limit })
      const { ids, ranked: r } = sortedIds(view)
      const sel = ids.slice(offset, offset + limit)
      return Promise.resolve({
        columns: tags.columns,
        totalRows: tags.rows.length,
        matchedRows: ids.length,
        rows: sel.map((i) => tags.rows[i]),
        rowIds: sel,
        ranked: r,
        pending: !r
      })
    }
    mock.resultsPosition = (_path, view, row) => Promise.resolve(sortedIds(view).ids.indexOf(row))
  }

  // The lines of a recorded log the run asked for: a run sent no -glyco_out
  // prints no glyco line, one that reads all spectra no subsampling line,
  // one without -species_out no species line (the fixtures were recorded with
  // them on; -glyco and -species until 1.20).
  const asked = (lines: string[], params: Record<string, unknown>): string[] => {
    const on = (n: string): boolean => params[n] === true || (typeof params[n] === 'string' && String(params[n]).trim() !== '' && Number(params[n]) !== 0)
    return lines.filter(
      (l) =>
        !(/^Glyco: /.test(l) && !on('glyco_out')) &&
        !(/^Subsampling: /.test(l) && !on('subsample')) &&
        !(/^Species: /.test(l) && !on('species_out'))
    )
  }

  // What the simulated CLI prints for a run of @p input.
  const script = (input: string, params: Record<string, unknown> = {}): Script => {
    const name = base(input)
    const reading = [`${name}: Reading spectra`, `${name}: Loading the spectra index`]
    if (fixture === 'slow') return { phase: 'Reading spectra', lines: reading, ok: false, code: null, hang: true }
    const real = (...logs: string[]): string[] => logs.flatMap((l) => l.split('\n')).filter((l) => l.trim() !== '')
    if (fixture === 'iontrap') return { phase: 'Reading spectra', lines: real(it20Err, it20Out), ok: true, code: 0 }
    if (fixture === 'dia-refusal') return { phase: 'Reading spectra', lines: real(diaErr, diaOut), ok: false, code: 11 }
    if (fixture === 'batch-fail' && name === 'run02.mzML')
      return {
        phase: 'Reading spectra',
        lines: [...reading, `${name}: Error: Unable to read file (in: ${input}): the index is stale`],
        ok: false,
        code: 1
      }
    if (gate) return { phase: 'Reading spectra', lines: asked(logLines(gate), params), ok: true, code: 0, step: 100 }
    if (recon) return { phase: 'Reading spectra', lines: asked(recon.log.split(/\r?\n/).filter((l) => l !== ''), params), ok: true, code: 0, step: 40 }
    if (fixture === 'workflows') {
      const files = workflowRun(String(params['__workflow'] ?? 'export-tags'))
      const lines = [files['run01.stderr'] ?? '', files['run01.stdout'] ?? ''].flatMap((t) => t.split(/\r?\n/)).filter((l) => l.trim() !== '')
      return { phase: 'Reading spectra', lines, ok: true, code: 0, step: 30 }
    }
    if (fixture === 'gate-batch') {
      const lines = (t: string): string[] => t.split(/\r?\n/).filter((l) => l !== '')
      if (name === `${DIA_REFUSAL.name}.mzML`) return { phase: 'Reading spectra', lines: lines(DIA_REFUSAL.log), ok: false, code: DIA_REFUSAL.code, step: 10 }
      const c = batchCases.find((x) => name === `${x.name}.mzML`)
      if (c) return { phase: 'Reading spectra', lines: lines(c.log), ok: true, code: 0, step: 10 }
    }
    return { phase: 'Reading spectra', lines: [...reading, `${name}: 139 MS2 spectra, 2028 tags`], ok: true, code: 0 }
  }

  const cancelled = new Set<number>()
  const origRun = mock.run
  const origCancel = mock.cancel
  mock.cancel = () => {
    cancelled.add(mock.lastRunId)
    const id = mock.lastRunId
    // The killed child's terminal event, as fastag.rs sends it.
    setTimeout(
      () =>
        mock.emitDone({
          runId: id,
          ok: false,
          code: null,
          message: 'cancelled',
          cancelled: true,
          cleanup: { removed: [mock.runCalls[mock.runCalls.length - 1]?.out ?? ''], renamed: [], failed: [] }
        }),
      30
    )
    return origCancel()
  }
  mock.run = async (params, onEvent): Promise<RunStarted> => {
    const started = await origRun(params, onEvent)
    if (!started.started) return started
    // The reply's command, which the run record keeps (mockBridge recordRuns).
    started.command = e2eCommand(mock.binaryInfo.bin, params, started.out ?? '')
    if (recon && started.outputs) {
      // The files of the recorded run, for the outputs the form asked for
      // only: a run without -glyco has no glyco report.
      const sent = (params['params'] ?? {}) as Record<string, unknown>
      const want = (n: string): boolean => sent[n] === true || (typeof sent[n] === 'string' && String(sent[n]).trim() !== '')
      const o = started.outputs
      if (want('massgap_out')) o.massgap_out = '/data/run01.massgap.tsv'
      if (want('recon_out')) o.recon_out = '/data/run01.recon.tsv'
      if (want('delta_out')) o.delta_out = '/data/run01.delta.tsv'
      if (want('glyco_out')) o.glyco_out = '/data/run01.tags.glyco.tsv'
      if (want('recon_id_out')) {
        // In the format the form named, as FASTag.cpp picks it by extension:
        // the fixture's mzTab, else an idXML or mzIdentML file of the run.
        const ext = /\.(idxml|mzid)$/i.exec(String(sent['recon_id_out']))?.[1].toLowerCase()
        if (!ext) o.recon_id_out = recon.mzTab ? '/data/run01.recon.mzTab' : null
        else {
          o.recon_id_out = `/data/run01.recon_id.${ext === 'mzid' ? 'mzid' : 'idXML'}`
          mock.reportFiles[o.recon_id_out] =
            ext === 'mzid' ? '<?xml version="1.0" encoding="UTF-8"?>\n<MzIdentML version="1.2.0">\n' : '<?xml version="1.0" encoding="UTF-8"?>\n<IdXML version="1.5">\n'
        }
      }
    }
    if (fixture === 'workflows') {
      // The files of the real run of the call's workflow, where this run
      // writes them (/data/run01.*), its tags table the one Tags reads.
      const files = workflowRun(typeof params['workflow'] === 'string' ? params['workflow'] : 'export-tags')
      const reports: Record<string, string> = {}
      for (const [name, text] of Object.entries(files)) if (name.startsWith('run01.') && !/\.std(err|out)$/.test(name)) reports[`/data/${name}`] = text
      mock.reportFiles = reports
      const t = parseTsv(files['run01.tags.tsv'] ?? '')
      mock.resultsColumns = t.columns
      mock.resultsRows = t.rows
      mock.tagsFiles['/data/run01.tags.tsv'] = files['run01.tags.tsv'] ?? ''
      const sp = files['run01.tags.species.tsv']
      mock.speciesResult = sp ? speciesFromTsv(sp, '/data/run01.tags.species.tsv') : null
    }
    const id = mock.lastRunId
    const s = script(String(params['in']), {
      ...((params['params'] ?? {}) as Record<string, unknown>),
      __workflow: params['workflow']
    })
    const at = (ms: number, f: () => void): void => {
      setTimeout(() => {
        if (!cancelled.has(id)) f()
      }, ms)
    }
    const emit = (e: RunEvent): void => mock.emitEvent(id, e)
    at(20, () => emit({ kind: 'phase', label: s.phase }))
    const step = s.step ?? 40
    s.lines.forEach((l, i) => at(40 + i * step, () => emit({ kind: 'log', lines: [[l, true]] })))
    at(60, () => emit({ kind: 'phase', label: 'Tagging spectra' }))
    at(60, () => emit({ kind: 'progress', done: 70, total: 139, ratePerSec: 700, etaSec: 0.1 }))
    if (!s.hang) {
      const end = 80 + s.lines.length * step
      at(end - 10, () => emit({ kind: 'progress', done: 139, total: 139 }))
      at(end, () =>
        mock.emitDone({
          runId: id,
          ok: s.ok,
          code: s.code,
          cleanup: s.ok ? undefined : { removed: [String(params['out'])], renamed: [], failed: [] }
        })
      )
    }
    return started
  }

  window.__fastagE2E = {
    marker: E2E_MARKER,
    fixture,
    mock,
    requestClose: (what) => mock.emitCloseRequested(what),
    drop: (route) => mock.emitDrop(route),
    menu: (action) => mock.emitMenu(action),
    rankProgress: (done, total) => rankCb?.({ kind: 'rankProgress', generation: 1, done, total }),
    finishRanking: () => {
      ranked = true
      rankCb?.({ kind: 'ranked', generation: 1, column: 'evalue' })
    },
    exports,
    finishExport: () => {
      const h = held
      held = null
      h?.finish()
    }
  }
  return query.get('start') === 'defaults' ? DEFAULTS : undefined
}
