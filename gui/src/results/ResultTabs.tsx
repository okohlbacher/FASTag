// The result tabs (moved from App.tsx, P1 PR c): Tags, Species and Digest,
// the failure banner over them, and the empty and withheld states of the
// Tags pane. P2b: the Overview tab first, once a run's results are shown
// (GUI-DESIGN 3 S3), and the running state over the tabs while a single run
// goes (S2).

import { useCallback, useEffect, useMemo, useState, type Dispatch, type JSX, type KeyboardEvent, type ReactNode, type SetStateAction } from 'react'
import type { ResultsView, RunRecord, SpeciesReport, SpectrumSupport } from '../types'
import ProductFiles from './ProductFiles'
import type { LastRun } from '../run/runReducer'
import ResultsTable from '../ResultsTable'
import FailureBanner from './FailureBanner'
import SpeciesPanel from '../SpeciesPanel'
import DigestPanel from '../DigestPanel'
import { baseName } from '../digestReport'
import { IconClose, IconError, IconWarning } from '../icons'
import { HelpButton, HelpLink } from '../help/HelpLink'
import PageHeader from '../shell/PageHeader'
import EmptyState from '../shell/EmptyState'
import { focusLater } from '../app/focus'
import type { Tab } from '../app/viewStore'
import type { Evidence, Failure, Reports, Results } from '../run/useRun'
import type { speciesReach } from '../paramLayout'
import OverviewPanel from './OverviewPanel'
import { daSpeciesTolerance, speciesMinSpectra, toleranceKnown, type Overview, type TileAction } from './overview'
import ReconView, { siblingMassgap } from './ReconView'
import ReportTable from './ReportTable'
import { shownArtifact, workflowPaths, type WorkflowReports } from './workflowReports'
import { ReadFilesContext, RegisterReadFilesContext } from './exportRows'
import GlycoTable from './GlycoTable'
import { TAB_LABEL, focusTab } from './tileLinks'
import SpectrumPanel, { type SpectrumSource, type SpectrumTarget } from '../spectrum/SpectrumPanel'
import { SPECTRUM_NEEDS } from '../spectrum/support'
import { NO_SPECTRA_FILE, SpectrumLinkContext, type SpectrumLink } from './spectrumLink'
import { taskById } from '../setup/tasks'

// The order of every tab, after those a workflow puts first.
// The Spectrum tab last: it opens from a table, as after a run (B m8).
const ORDER: Tab[] = ['overview', 'results', 'qc', 'recon', 'species', 'shortlist', 'triage', 'digest', 'glyco', 'spectrum']

/// The tabs each workflow opens, in its order (doc/GUI-WORKFLOWS.md 1): the
/// Overview, the workflow's reports, then Tags and Spectrum, in every one.
export const WORKFLOW_TABS: Record<string, Tab[]> = {
  'export-tags': ['overview', 'results', 'spectrum'],
  'run-qc': ['overview', 'qc', 'results', 'spectrum'],
  'mass-shift': ['overview', 'recon', 'results', 'spectrum'],
  species: ['overview', 'species', 'results', 'spectrum'],
  'db-reduction': ['overview', 'shortlist', 'results', 'spectrum'],
  triage: ['overview', 'triage', 'results', 'spectrum'],
  characterize: ['overview', 'digest', 'species', 'glyco', 'results', 'spectrum']
}

/// The tabs shown: only those whose report exists (the Overview while a
/// run's results are shown, Tags with a tags table, the Spectrum tab (P4)
/// only with a CLI that has -dump_spectrum), the workflow's own first, in
/// its order (doc/GUI-WORKFLOWS.md 1), then the others. With nothing to show,
/// Tags alone: the empty landing with its Open buttons.
export function tabsOf(has: Partial<Record<Tab, boolean>>, workflow?: string | null): Tab[] {
  const first = (workflow && WORKFLOW_TABS[workflow]) || []
  const order = [...first, ...ORDER.filter((t) => !first.includes(t))]
  const shown = order.filter((t) => has[t])
  // The Spectrum tab alone is no result: it opens from a table.
  return shown.some((t) => t !== 'spectrum') ? shown : ['results', ...shown]
}

export type { WorkflowReports }

export interface ResultTabsProps {
  tab: Tab
  setTab(t: Tab): void
  /// Set to the tab actually shown (the store's tab may be one that is gone):
  /// the app bar's Help opens that tab's page.
  shownTab?: { current: Tab | null }
  species: SpeciesReport | null
  // The run the Species tab describes, as it was submitted.
  speciesRun: { input: string; enabled: boolean; params?: Record<string, unknown> | null } | null
  // The form's species switch, and why its run would find no species.
  speciesOn: boolean
  tooShort: ReturnType<typeof speciesReach>
  evidence: Evidence
  reports: Reports
  batchMiss: { input: string; done?: string } | null
  // The mass-shift tables of the batch's finished jobs (Mass shifts › By
  // residue pools them); none outside a batch.
  batchDeltas?: readonly string[]
  results: Results | null
  setResults: Dispatch<SetStateAction<Results | null>>
  running: boolean
  busy: boolean
  failure: Failure | null
  setFailure(f: Failure | null): void
  copied: 'yes' | 'no' | null
  setCopied(c: 'yes' | 'no' | null): void
  openResults(): void
  openReport(): void
  openLog(job: string | null | undefined): void
  // Below the panel: the log drawer.
  children?: ReactNode
  // false: the failure banner is shown elsewhere (the Batch view, P2a).
  showFailure?: boolean
  // The Overview of the run shown (none: no Overview tab), its input, and
  // what its actions do; locked while busy.
  overview?: { model: Overview; input: string; locked: boolean; params?: Record<string, unknown>; workflow?: string | null; workflowId?: string | null; missing?: string[] } | null
  onOverviewAction?(a: TileAction): void
  // Over the tabs while a single run goes (RunningPanel).
  runningState?: ReactNode
  // Under the header: the checks of the run just finished (AfterRunPanel).
  afterRun?: ReactNode
  // GUI-DESIGN S8: the Tags table's "Re-run to add Residue conf. (%)"
  // for a file without res_conf; null when the form would not repeat the
  // run that wrote the file shown.
  rerunResConf?: { run(): void; disabled: boolean } | null
  // P4c, the Mass gaps & recon empty state: choose a FASTA (or turn the
  // reports on) and run again; null: not offered (no run of the form's input).
  reconAction?: { label: string; run(): void; disabled: boolean } | null
  // The low-placed banner: the run again with extension 3 (reconExtend).
  reconExtend?: { label: string; run(): void; disabled: boolean } | null
  // P4: whether the CLI has -dump_spectrum (null: still asking), and the
  // run whose results are shown (its input and what it was sent), from
  // which the Spectrum tab dumps peaks under the run's own options.
  spectrumSupport?: SpectrumSupport | null
  spectrumRun?: { input: string; params: Record<string, unknown> } | null
  // The workflow of the run shown: its tabs come first, in its order.
  workflow?: string | null
  // The input of the run going (a single run or the batch job running):
  // the page title while running, never the input of a table kept from before.
  activeInput?: string | null
  // How the last single run ended (useRun lastRun, also read from the run
  // record at start): a cancelled one is said on the Results page (M12).
  lastRun?: LastRun | null
}

/// A run's duration as m:ss (h:mm:ss from an hour).
export function clock(ms: number): string {
  const s = Math.max(0, Math.round(ms / 1000))
  const h = Math.floor(s / 3600)
  const m = Math.floor((s % 3600) / 60)
  const sec = String(s % 60).padStart(2, '0')
  return h > 0 ? `${h}:${String(m).padStart(2, '0')}:${sec}` : `${m}:${sec}`
}

/// A time as the wording rules write it: 2010-02-22 16:21 (local time).
export function stamp(at: number): string {
  const d = new Date(at)
  const p = (n: number): string => String(n).padStart(2, '0')
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}`
}

/// The notice of a cancelled last run (M12): what stopped, when, after how
/// long, and what became of its outputs. null when the last run was not
/// cancelled.
export function cancelledNotice(last: LastRun | null | undefined, shownInput: string | null | undefined): string | null {
  if (!last?.cancelled) return null
  // Never "it wrote nothing": cleanup may also rename or leave a file.
  const removed =
    last.cleaned > 0
      ? `it wrote no complete output, and ${last.cleaned === 1 ? 'its partial file was' : `${last.cleaned} partial files were`} removed`
      : 'it wrote no complete output'
  const earlier = shownInput ? ` The results shown are from an earlier run of ${baseName(shownInput)}.` : ''
  return `Cancelled: the run of ${baseName(last.input)} was stopped${last.earlier ? '' : ` after ${clock(last.ms)}`} (${stamp(last.at)}); ${removed}.${earlier}`
}

/// How far apart a failed run's end, its record and its failure banner may
/// be and still be one run (the record is written as the run ends).
const FAILED_RUN_SLACK_MS = 15_000

/// The rest of a notice after its bold lead, as a sentence of its own.
const sentence = (s: string): string => s.charAt(0).toUpperCase() + s.slice(1)

const givenParam = (v: unknown): boolean => (typeof v === 'string' ? v.trim() !== '' : v === true)

/// C1: a Mass-shift survey run without a protein database (no FASTA, no
/// shipped proteome) writes no mass shift: said on every tab, since the run
/// lands on Tags.
export function noDatabaseNotice(workflowId: string | null | undefined, params: Record<string, unknown> | null | undefined): string | null {
  if (workflowId !== 'mass-shift' || !params) return null
  if (['fasta', 'recon_fasta', 'recon_proteome'].some((k) => givenParam(params[k]) && params[k] !== 'none')) return null
  return 'No mass shifts: this run had no protein database. Choose a FASTA or a shipped proteome in Inputs and run again.'
}

/// D-01: the spectra file (-out_spectra) a recorded run wrote, as one of its outputs.
export function spectraOutput(r: RunRecord): string | null {
  const i = r.argv.indexOf('-out_spectra')
  const out = i >= 0 ? r.argv[i + 1] : undefined
  if (!out) return null
  const name = out.replace(/^.*[\\/]/, '')
  return r.outputs.find((o) => o === out || o.replace(/^.*[\\/]/, '') === name) ?? null
}

/// The tags output a recorded run wrote (its -out), as one of its outputs.
function tagsOutput(r: RunRecord): string | null {
  const i = r.argv.indexOf('-out')
  const out = i >= 0 ? r.argv[i + 1] : undefined
  if (!out) return null
  const name = out.replace(/^.*[\\/]/, '')
  return r.outputs.find((o) => o === out || o.replace(/^.*[\\/]/, '') === name) ?? null
}

export default function ResultTabs(p: ResultTabsProps): JSX.Element {
  const { setTab, species, speciesRun, reports, batchMiss, results, running, busy, failure, copied } = p
  const tables = reports.tables ?? {}
  const massgap = reports.list.find((r) => r.kind === 'massgap') ?? null
  const hasRecon = !!(massgap || tables.recon || tables.delta || tables.reconIds)
  const spectrumOn = !!p.spectrumSupport?.supported
  const wr: WorkflowReports = reports.workflow ?? {}
  // Codex finding 6: the file the Spectrum tab reads tags and the run's
  // record from is the tags table, or the identifiability ranking opened
  // without one; else, for a report opened on its own (Glyco, Mass shifts,
  // the spectra per mass shift), the report whose scan was clicked, whose
  // run record (History) names the spectra file and the tags; before any
  // click, the first such report shown.
  const basePath = results?.path ?? wr.triage ?? null
  const [reportFrom, setReportFrom] = useState<string | null>(null)
  const reportFiles = [tables.glyco, tables.recon, tables.reconIds, wr.deltaSpectra].filter((f): f is string => !!f)
  const path = basePath ?? (reportFrom && reportFiles.includes(reportFrom) ? reportFrom : (reportFiles[0] ?? null))
  const tabs = tabsOf({
    overview: !!p.overview,
    // A tags table, or what stands for it: a batch job without one, or a
    // run writing it.
    results: !!results || !!batchMiss || running,
    // Only beside a table it opens from: Tags, Triage, or a report with scans.
    spectrum: spectrumOn && !!path,
    qc: !!wr.qc,
    recon: hasRecon || !!wr.deltaSpectra || !!wr.deltaCounts,
    // Only a report that was read: a requested one that is missing is named
    // in the Overview instead.
    species: !!species,
    shortlist: !!wr.shortlist,
    triage: !!wr.triage || !!wr.censusSummary,
    digest: reports.list.length > 0 || reports.errors.length > 0,
    glyco: !!tables.glyco
  }, p.workflow)
  // A tab whose content is gone (a new run started, or the Spectrum tab with
  // a CLI that cannot dump spectra) shows the first one left.
  const tab: Tab = tabs.includes(p.tab) ? p.tab : tabs[0]
  const shownTab = p.shownTab
  useEffect(() => {
    if (shownTab) shownTab.current = tab
  }, [shownTab, tab])

  // The Spectrum tab (P4): the spectrum opened from the Tags table, and
  // the input and parameters of the run that wrote the table shown.
  const [target, setTarget] = useState<SpectrumTarget | null>(null)
  const [located, setLocated] = useState<Record<string, string>>({})
  const [record, setRecord] = useState<{ path: string; input: string | null; params: Record<string, unknown> | null; tags: string | null } | null>(null)
  const fromRun = !!(p.spectrumRun && results?.input && p.spectrumRun.input === results.input)
  useEffect(() => {
    if (!path || fromRun || !spectrumOn) return
    let live = true
    void (async () => {
      const r = await window.fastag.historyOf(path).catch(() => null)
      let tags = r ? tagsOutput(r) : null
      // The ranking's tags output may have been rewritten by a later run:
      // its newest writer must be the ranking's run, or the tags drawn
      // would be another run's.
      if (r && tags && tags !== path) {
        const w = await window.fastag.historyOf(tags).catch(() => null)
        if (w && w.id !== r.id) tags = null
      }
      if (live) setRecord({ path, input: r?.input ?? null, params: r?.params ?? null, tags })
    })()
    return () => {
      live = false
    }
  }, [path, fromRun, spectrumOn])
  // D-01: the run's Spectra with tags (-out_spectra): a file row under the table.
  const [spectraFile, setSpectraFile] = useState<{ tags: string; path: string } | null>(null)
  const tagsShown = results?.path ?? null
  useEffect(() => {
    if (!tagsShown) return
    let live = true
    void window.fastag
      .historyOf(tagsShown)
      .catch(() => null)
      .then((r) => {
        const s = r ? spectraOutput(r) : null
        if (live) setSpectraFile(s ? { tags: tagsShown, path: s } : null)
      })
    return () => {
      live = false
    }
  }, [tagsShown, results?.gen])
  const runInput = fromRun ? p.spectrumRun!.input : null
  const runParams = fromRun ? p.spectrumRun!.params : null
  const rec = record && record.path === path ? record : null
  const source = useMemo((): SpectrumSource => {
    const loc = path ? located[path] : undefined
    if (fromRun) return { input: loc ?? runInput, params: runParams, from: loc ? 'located' : 'run' }
    const params = rec?.params ?? null
    if (loc) return { input: loc, params, from: 'located' }
    if (rec?.input) return { input: rec.input, params, from: 'history' }
    return { input: null, params: null, from: 'none' }
  }, [path, located, fromRun, runInput, runParams, rec])
  // The tags the Spectrum tab reads: the Tags tab's table, else the tags
  // output of the run that wrote the ranking (its record), never the
  // ranking itself (a census row is no tag).
  const tagsPath = results?.path ?? (rec?.tags || null)
  // Files a view reads beyond the page's own (registerReadFiles).
  const [registered, setRegistered] = useState<Record<string, readonly string[]>>({})
  const registerReadFiles = useCallback((key: string, paths: readonly string[]) => {
    setRegistered((r) => {
      const cur = r[key] ?? []
      if (cur.length === paths.length && cur.every((x, i) => x === paths[i])) return r
      const next = { ...r }
      if (paths.length) next[key] = paths
      else delete next[key]
      return next
    })
  }, [])
  // A target of another file (a new run, another TSV) is not shown.
  const shownTarget = target && target.path === path ? target : null
  // view: the Tags table's sort and filters, whose order ◀ ▶ walk; null
  // (Triage): every tagged spectrum in file order.
  // @p from: the report the scan was clicked in, the source of a report
  // opened without tags (its run record).
  function openSpectrum(spectrum: string, rowId: number | null, view: ResultsView | null = null, from?: string): void {
    const at = basePath ?? from ?? path
    if (!at) return
    if (!basePath && from) setReportFrom(from)
    setTarget({ path: at, spectrum, rowId, view })
    setTab('spectrum')
    // Keyboard focus follows the row to the Spectrum tab's heading.
    focusLater(() => document.querySelector<HTMLElement>('#tabpanel .sp-head h2'))
  }
  // The scan cells of the other tables (Glyco, Triage, Recon, spectra per
  // mass shift) open the Spectrum tab as Triage does: ◀ ▶ walk each tagged
  // spectrum in file order, since those tables have no Tags-table view.
  const linkFor = (file?: string | null): SpectrumLink =>
    !spectrumOn
      ? { off: p.spectrumSupport == null ? 'Still asking FASTag whether it can show spectra' : SPECTRUM_NEEDS }
      : !(basePath ?? file ?? path)
        ? { off: NO_SPECTRA_FILE }
        : { open: (sp) => openSpectrum(sp, null, null, file ?? undefined) }
  const spectrumLink: SpectrumLink = linkFor(null)
  // Mass shifts: the file of its tables with scans (placements, identifications).
  const reconFile = tables.recon ?? tables.reconIds ?? null
  // Arrow keys, Home and End move between the tabs (WAI-ARIA tabs pattern).
  function onTabKey(e: KeyboardEvent<HTMLDivElement>): void {
    const i = tabs.indexOf(tab)
    const to =
      e.key === 'ArrowRight' ? (i + 1) % tabs.length
      : e.key === 'ArrowLeft' ? (i - 1 + tabs.length) % tabs.length
      : e.key === 'Home' ? 0
      : e.key === 'End' ? tabs.length - 1
      : -1
    if (to < 0) return
    e.preventDefault()
    setTab(tabs[to])
    document.getElementById(`tab-${tabs[to]}`)?.focus()
  }

  // A-6: a failed run has no Overview; its workflow and input come from
  // its run record, so the page still says what failed. Only for the last
  // run that started and failed (lastRun), whose failure banner came with
  // it (a run refused before it started writes no record and leaves lastRun
  // as it was: its banner is not that run's), and with nothing else on the
  // page (a table or report kept from another run would read as its).
  const [failedRun, setFailedRun] = useState<{ input: string; workflow: string | null } | null>(null)
  const lastFailed = p.lastRun && !p.lastRun.ok && !p.lastRun.cancelled ? p.lastRun : null
  // The lastRun a failure banner was paired with: the banner that arrives
  // with a new failed lastRun is the run's; a later banner on the same
  // lastRun (a refusal) is not, nor any banner over a lastRun read from the
  // run record at start (an earlier session's). Dismissing the banner keeps
  // the pairing. State, not a ref: StrictMode's second effect computes the
  // same next state from the same render.
  const [pair, setPair] = useState<{ consumed: number | null; paired: number | null }>({ consumed: null, paired: null })
  useEffect(() => {
    if (!failure) return
    const fresh = !!lastFailed && !lastFailed.earlier && pair.consumed !== lastFailed.at
    setPair(fresh ? { consumed: lastFailed!.at, paired: lastFailed!.at } : { consumed: lastFailed?.at ?? pair.consumed, paired: null })
    // Only a new banner decides; lastFailed and pair are read as they are then.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [failure])
  const pairedAt = pair.paired
  const otherContent =
    !!results || !!p.overview || !!species || reports.list.length > 0 || reports.errors.length > 0 || !!batchMiss || Object.keys(tables).length > 0 || workflowPaths(wr).length > 0 || (wr.files?.length ?? 0) > 0
  const failedNow = !!lastFailed && pairedAt === lastFailed.at && !running && !otherContent
  useEffect(() => {
    if (!failedNow || !lastFailed) {
      setFailedRun(null)
      return
    }
    let live = true
    window.fastag
      .historyList(1)
      .then((h) => {
        const r = h[0]
        // The record of this run: it ended with it, began no earlier than it
        // and ended after it began (an earlier failure of the same input ran
        // before it; review rounds 4, 5).
        const ours = r && r.status === 'failed' && r.input === lastFailed.input && Math.abs(r.end - lastFailed.at) < FAILED_RUN_SLACK_MS && r.start >= lastFailed.at - lastFailed.ms - 1000 && r.end >= lastFailed.at - lastFailed.ms - 250
        if (live) setFailedRun(ours ? { input: r.input, workflow: r.workflow ? (taskById(r.workflow)?.label ?? null) : null } : null)
      })
      .catch(() => {})
    return () => {
      live = false
    }
  }, [failedNow, lastFailed?.input, lastFailed?.at])

  // The page title: the run going (never the run whose table is kept from
  // before it), else the run shown, else the file shown.
  const headerInput = running
    ? (p.activeInput ?? null)
    : (p.overview?.input ?? results?.input ?? speciesRun?.input ?? failedRun?.input ?? null)
  const artifact = shownArtifact(results?.path, wr, tables, reports.list)
  // Every file the page reads: no export on it writes over one (review round 4).
  // Round 5: also the tags and the spectra file the Spectrum tab reads, the
  // batch's mass-shift tables By residue offers to pool, and what a view
  // registers while it reads more (the tables pooled).
  const hasMassgap = reports.list.some((r) => r.kind === 'massgap')
  const readKey = [
    results?.path,
    ...workflowPaths(wr).map(([, q]) => q),
    ...(wr.files ?? []).map((f) => f.path),
    ...Object.values(tables),
    ...reports.list.map((r) => r.path),
    species?.path,
    // The sibling mass-gap report only when Mass shifts reads it (no mass-gap report of its own).
    tables.delta && !hasMassgap ? siblingMassgap(tables.delta) : undefined,
    tagsPath,
    source.input,
    ...(p.batchDeltas ?? []),
    ...Object.values(registered).flat()
  ]
    .filter((x): x is string => typeof x === 'string' && x !== '')
  // JSON, not a join: a path may hold any character, a newline too (round 6).
  const readJson = JSON.stringify([...new Set(readKey)])
  const readFiles = useMemo(() => JSON.parse(readJson) as string[], [readJson])
  // C1 and M12: what the run shown did not write, and a cancelled last run.
  const noDb = running ? null : noDatabaseNotice(p.overview?.workflowId, p.overview?.params)
  // Not over the Removed or Incomplete banner of a table, which says it already.
  const cancelled = results?.stale && results.incomplete ? null : cancelledNotice(p.lastRun, results?.input ?? p.overview?.input ?? null)
  const [dismissed, setDismissed] = useState<number | null>(null)
  const shownFile = headerInput ?? artifact
  // The tags table names itself (h2 and source) unless the header already
  // names it: a file opened from disk, with no run on the page.
  const tableTitled = !!results && !headerInput && !results.input && artifact === results.path
  const workflowLabel = running ? null : (p.overview?.workflow ?? failedRun?.workflow ?? null)
  // The workflow of the run shown, then where the file came from.
  const from = running ? 'running' : failedRun && !p.overview && !results ? 'failed' : !headerInput && artifact ? 'opened from disk' : null
  const context =
    workflowLabel || from ? (
      <>
        {workflowLabel && <strong className="run-workflow">{workflowLabel}</strong>}
        {workflowLabel && from ? ' · ' : ''}
        {from}
      </>
    ) : null
  // B-1: a Digest tab that holds the precursor charge check only is named for it.
  const digestKinds = reports.list.map((r) => r.kind === 'chargeCheck')
  const digestLabel = digestKinds.length > 0 && digestKinds.every(Boolean) && reports.errors.length === 0 ? 'Charge check' : TAB_LABEL.digest
  const tabStrip = (
    <div className="tabs localnav">
        <div role="tablist" aria-label="Results" onKeyDown={onTabKey}>
          {tabs.map((t) => (
            <button
              key={t}
              id={`tab-${t}`}
              role="tab"
              aria-selected={tab === t}
              aria-controls="tabpanel"
              tabIndex={tab === t ? 0 : -1}
              className={tab === t ? 'on' : ''}
              onClick={() => setTab(t)}
            >
              {t === 'digest' ? digestLabel : TAB_LABEL[t]}
              {t === 'species' && species && <span className={`count${species.taxa.length === 0 ? ' zero' : ''}`}>{species.taxa.length}</span>}
            </button>
          ))}
        </div>
    </div>
  )

  return (
    <section className="results" aria-label="Results">
      <div className="results-col page-col">
      <PageHeader
        title={shownFile ? baseName(shownFile) : 'Results'}
        titleClass={shownFile ? 'mono' : undefined}
        titleTip={shownFile ?? undefined}
        context={context}
        actions={
          <>
            {/* Always reachable, also once a result fills the pane. */}
            {/* Not while a run is writing the files they would open. */}
            <button className="secondary" onClick={p.openResults} disabled={busy} title="Open an existing tags TSV">
              Open tags…
            </button>
            <button className="secondary" onClick={p.openReport} disabled={busy} title="Open a report of an earlier run">
              Open report…
            </button>
          </>
        }
        nav={tabStrip}
      />
      {p.afterRun}

      {noDb && (
        <div className="banner warn" role="status" data-testid="no-database-notice">
          <IconWarning />
          <span>
            <strong>No mass shifts.</strong> {sentence(noDb.replace(/^No mass shifts: /, ''))}
          </span>
          {p.reconAction && (
            <button type="button" className="secondary" disabled={p.reconAction.disabled} onClick={p.reconAction.run}>
              {p.reconAction.label}
            </button>
          )}
        </div>
      )}

      {cancelled && !running && dismissed !== p.lastRun?.at && (
        <div className="banner" role="status" data-testid="cancelled-notice">
          <IconWarning />
          <span>
            <strong>Cancelled.</strong> {sentence(cancelled.replace(/^Cancelled: /, ''))}
          </span>
          <button type="button" className="icon-btn" aria-label="Dismiss the cancelled notice" onClick={() => setDismissed(p.lastRun?.at ?? null)}>
            <IconClose />
          </button>
        </div>
      )}

      {failure && p.showFailure !== false && (
        <FailureBanner
          failure={failure}
          copied={copied}
          setFailure={p.setFailure}
          setCopied={p.setCopied}
          openLog={p.openLog}
          focusAfter={() => document.getElementById(`tab-${tab}`)}
        />
      )}

      {results?.replaced && (
        <p className="banner warn" role="status">
          <IconWarning />
          <span>
            <strong>Outputs overwritten.</strong> The run of {baseName(results.replaced.input)} wrote{' '}
            <code>{results.path}</code>, but a later run of {baseName(results.replaced.by)} (
            {new Date(results.replaced.end).toLocaleString()}) wrote over it. Its results are shown.
          </span>
        </p>
      )}

      {results?.reportsReplaced && results.reportsReplaced.length > 0 && (
        <div className="banner warn" role="status">
          <IconWarning />
          <span>
            <strong>Reports overwritten.</strong> A later run wrote over{' '}
            {results.reportsReplaced.length === 1 ? 'a report' : 'reports'} of the run shown, so{' '}
            {results.reportsReplaced.length === 1 ? 'it is' : 'they are'} not shown:{' '}
            {results.reportsReplaced.map((x, k) => (
              <span key={x.path}>
                {k > 0 && '; '}
                <code>{baseName(x.path)}</code> by the run of {baseName(x.by)} ({new Date(x.end).toLocaleString()})
              </span>
            ))}
            .
          </span>
        </div>
      )}

      {results?.reportsTouched && results.reportsTouched.length > 0 && (
        <p className="banner warn" role="status">
          <IconWarning />
          <span>
            <strong>Reports may be partial.</strong> A later run that did not finish named{' '}
            {results.reportsTouched.length === 1 ? 'a report' : 'reports'} of the run shown too; if it wrote to{' '}
            {results.reportsTouched.length === 1 ? 'it' : 'them'} before it stopped, the file is not this run&apos;s:{' '}
            {results.reportsTouched.map((x, k) => (
              <span key={x.path}>
                {k > 0 && '; '}
                <code>{baseName(x.path)}</code> by the run of {baseName(x.by)} ({x.status},{' '}
                {new Date(x.end).toLocaleString()})
              </span>
            ))}
            .
          </span>
        </p>
      )}

      {reports.partial && reports.partial.length > 0 && (
        <p className="banner warn" role="status">
          <IconWarning />
          <span>
            <strong>Reports may be partial.</strong> The run that wrote{' '}
            {reports.partial.map((x, k) => (
              <span key={x.path}>
                {k > 0 && '; '}
                <code>{baseName(x.path)}</code> ({x.status}, {new Date(x.end).toLocaleString()})
              </span>
            ))}{' '}
            did not finish, and {reports.partial.length === 1 ? 'the file was' : 'the files were'} not removed: {reports.partial.length === 1 ? 'it' : 'they'} may hold part of the results only.
          </span>
        </p>
      )}

      {p.runningState}

      <ReadFilesContext.Provider value={readFiles}>
      <RegisterReadFilesContext.Provider value={registerReadFiles}>
      <div className="tabpanel" id="tabpanel" role="tabpanel" aria-labelledby={`tab-${tab}`}>
        <SpectrumLinkContext.Provider value={spectrumLink}>
        {tab === 'overview' && p.overview ? (
          <div className="tablewrap">
            <OverviewPanel
              overview={p.overview.model}
              input={p.overview.input}
              params={p.overview.params}
              workflow={p.overview.workflow}
              workflowId={p.overview.workflowId}
              missing={p.overview.missing}
              busy={busy}
              actionable={!p.overview.locked}
              onAction={(a) => p.onOverviewAction?.(a)}
              tabs={tabs}
              onOpen={(to) => {
                setTab(to.tab)
                // Keyboard focus follows the tile to the heading it opens.
                focusTab(to.tab, to.sections)
              }}
            />
          </div>
        ) : (tab === 'qc' || tab === 'shortlist' || tab === 'triage') && wr[tab] ? (
          <div className="tablewrap">
            <ReportTable
              key={`${tab}:${wr[tab]}`}
              kind={tab}
              path={wr[tab]!}
              gen={reports.workflowGen?.[tab]}
              files={tab === 'shortlist' ? wr.files : undefined}
              openSpectrum={tab === 'triage' && spectrumOn ? (sp) => openSpectrum(sp, null) : undefined}
              params={tab === 'triage' ? (p.overview?.params ?? p.spectrumRun?.params ?? rec?.params ?? null) : undefined}
              summaryPath={tab === 'triage' ? wr.censusSummary : undefined}
              summaryGen={tab === 'triage' ? reports.workflowGen?.censusSummary : undefined}
            />
            {tab === 'triage' && wr.censusSummary && (
              <details className="raw">
                <summary>Run summary of the identifiability table</summary>
                <ReportTable key={`sum:${wr.censusSummary}`} kind="generic" title="Run summary of the identifiability table" path={wr.censusSummary} gen={reports.workflowGen?.censusSummary} />
              </details>
            )}
          </div>
        ) : tab === 'triage' && wr.censusSummary ? (
          <div className="tablewrap">
            <p className="hint">The run summary of the identifiability table; the ranking of the spectra is in a file of its own.</p>
            <ReportTable key={`sum:${wr.censusSummary}`} kind="generic" title="Run summary of the identifiability table" path={wr.censusSummary} gen={reports.workflowGen?.censusSummary} />
          </div>
        ) : tab === 'recon' ? (
          <div className="tablewrap recon-tab">
            {(hasRecon || (!wr.deltaSpectra && !wr.deltaCounts)) && (
              <SpectrumLinkContext.Provider value={linkFor(reconFile)}>
                <ReconView massgap={massgap} tables={tables} gen={reports.gen} notice={reports.notice} action={p.reconAction} extend={p.reconExtend} onOpen={p.openReport} batchDeltas={p.batchDeltas} />
              </SpectrumLinkContext.Provider>
            )}
            {wr.deltaSpectra && (
              <details className="raw" open={!hasRecon}>
                <summary>Spectra per mass shift</summary>
                <SpectrumLinkContext.Provider value={linkFor(wr.deltaSpectra)}>
                  <ReportTable key={`ds:${wr.deltaSpectra}`} kind="generic" title="Spectra per mass shift" path={wr.deltaSpectra} gen={reports.workflowGen?.deltaSpectra} shift="delta" />
                </SpectrumLinkContext.Provider>
              </details>
            )}
            {wr.deltaCounts && (
              <details className="raw" open={!hasRecon}>
                <summary>Mass-shift accounting: how many spectra reach each step</summary>
                <ReportTable key={`dc:${wr.deltaCounts}`} kind="generic" title="Mass-shift accounting" path={wr.deltaCounts} gen={reports.workflowGen?.deltaCounts} />
              </details>
            )}
          </div>
        ) : tab === 'glyco' && tables.glyco ? (
          <div className="tablewrap">
            {reports.notice && (
              <p className="caveat" role="status">
                {reports.notice}
              </p>
            )}
            <SpectrumLinkContext.Provider value={linkFor(tables.glyco)}>
              <GlycoTable
                key={`${reports.gen?.glyco ?? 0}:${tables.glyco}`}
                path={tables.glyco}
                gen={reports.gen?.glyco}
                // The shown run's own flag rule, when it was sent one.
                minFraction={(() => {
                  const v = Number(String(p.overview?.params?.['glyco_min_fraction'] ?? '').trim() || NaN)
                  return Number.isFinite(v) ? v : null
                })()}
              />
            </SpectrumLinkContext.Provider>
          </div>
        ) : tab === 'spectrum' ? (
          <div className="tablewrap">
            {shownTarget ? (
              <SpectrumPanel
                target={shownTarget}
                source={source}
                tags={tagsPath}
                placements={tables.recon ?? null}
                onTarget={setTarget}
                onLocate={(input) => path && setLocated((l) => ({ ...l, [path]: input }))}
              />
            ) : (
              <EmptyState title="No spectrum chosen">
                Click a scan in Tags, Triage, Glyco or Mass shifts, or choose a row and press Enter (or Open in Spectrum), to see its spectrum.
              </EmptyState>
            )}
          </div>
        ) : tab === 'digest' ? (
          <div className="tablewrap">
            <DigestPanel reports={reports.list} errors={reports.errors} onOpen={p.openReport} />
          </div>
        ) : tab === 'species' ? (
          <div className="tablewrap">
            <SpeciesPanel
              report={species}
              enabled={speciesRun ? speciesRun.enabled : p.speciesOn}
              formOn={!!speciesRun && !speciesRun.enabled && p.speciesOn}
              runInput={speciesRun?.input}
              // A run that started passed the reach check, so it was never too short.
              tooShort={speciesRun ? null : p.tooShort}
              contributed={p.evidence.contributed}
              totalMs2={p.evidence.ms2}
              czExcluded={p.evidence.czExcluded ?? null}
              daTolerance={daSpeciesTolerance(reports.list, speciesRun?.params ?? p.overview?.params ?? p.spectrumRun?.params ?? rec?.params) ?? p.overview?.model.itmsDa?.tol ?? null}
              daShare={daSpeciesTolerance(reports.list, speciesRun?.params ?? p.overview?.params ?? p.spectrumRun?.params ?? rec?.params) == null ? p.overview?.model.itmsDa : undefined}
              tolUnknown={!toleranceKnown(reports.list, speciesRun?.params ?? p.overview?.params ?? p.spectrumRun?.params ?? rec?.params) && p.overview?.model.itmsDa == null}
              minSpectra={speciesMinSpectra(speciesRun?.params ?? p.overview?.params ?? null)}
            />
          </div>
        ) : batchMiss ? (
          <div className="tablewrap">
            <div className="empty-state">
              <h2>No tags for {baseName(batchMiss.input)}</h2>
              <p>
                {batchMiss.done
                  ? <>Select {baseName(batchMiss.done)} in the batch to see its results.</>
                  : 'No job of this batch finished.'}
              </p>
              <p>
                <HelpLink to="faq-no-tags">Why a run writes no tags</HelpLink>
              </p>
            </div>
          </div>
        ) : results?.stale && (running || results.incomplete) ? (
          <div className="tablewrap">
            {/* Not the old rows while a run rewrites the file in place, nor
                after it stopped part-way: the file may be truncated. */}
            <div className="banner warn" role="status">
              <IconWarning />
              {running ? (
                <span>
                  <strong>Outdated.</strong> This run is rewriting <code>{results.path}</code>; its tags appear
                  here when it finishes.
                </span>
              ) : results.removed ? (
                <span>
                  <strong>Removed.</strong> The run stopped before it finished, so its partial outputs were
                  {results.removed === 'removed' ? ' removed' : ' renamed to .incomplete'}: <code>{results.path}</code>{' '}
                  {results.removed === 'removed' ? 'no longer exists' : 'is now named with .incomplete'}. Run again for
                  a complete table. <HelpButton to="faq-incomplete" what="partial outputs" />
                </span>
              ) : (
                <span>
                  {results.recorded ? (
                    <>
                      <strong>Incomplete.</strong> The run that wrote <code>{results.path}</code>{' '}
                      {results.recorded.status === 'failed' ? 'failed' : 'was cancelled'} ({new Date(results.recorded.end).toLocaleString()}), so the file
                      may hold only part of a table.{' '}
                    </>
                  ) : (
                    <>
                      <strong>Incomplete.</strong> The run stopped while rewriting <code>{results.path}</code>, so
                      the file may hold only part of a table or none.{' '}
                    </>
                  )}
                  <button
                    type="button"
                    className="link"
                    onClick={() => p.setResults((x) => (x ? { ...x, stale: false, incomplete: false, gen: x.gen + 1 } : x))}
                  >
                    Open it anyway
                  </button>{' '}
                  <HelpButton to="faq-incomplete" what="an incomplete tags file" />
                </span>
              )}
            </div>
          </div>
        ) : results ? (
          <>
          <ResultsTable
            key={`${results.path}#${results.gen}`}
            path={results.path}
            titled={tableTitled}
            source={results.input ? `from the run of ${results.input}` : 'opened from disk'}
            rerunResConf={p.rerunResConf}
            spectrum={{
              state: spectrumOn ? 'yes' : p.spectrumSupport == null ? 'checking' : 'no',
              open: openSpectrum
            }}
          />
          {spectraFile && spectraFile.tags === results.path && (
            <ProductFiles files={[{ label: 'Spectra with tags', path: spectraFile.path, note: 'The spectra that carry a reported tag, as written by the run.', openable: false }]} label="Spectra with tags" />
          )}
          </>
        ) : p.runningState ? null : running ? (
          // A batch job writing its tags (the running panel is the Batch view's).
          <div className="tablewrap">
            <EmptyState title="Tags appear here when the run finishes." />
          </div>
        ) : (
          <div className="tablewrap">
            {/* The Open buttons are the page header's: none here twice. */}
            <EmptyState title={cancelled ? 'No results: the last run was cancelled' : failedRun ? 'No results: the last run failed' : 'No results yet'}>
              Run FASTag in Setup, or open tags or a report of an earlier run with the buttons above.
            </EmptyState>
          </div>
        )}
        </SpectrumLinkContext.Provider>
      </div>
      </RegisterReadFilesContext.Provider>
      </ReadFilesContext.Provider>
      {p.children}
      </div>
    </section>
  )
}
