// The Mass gaps & recon tab (GUI-DESIGN S7): the mass-gap chart with the
// Unimod deltas marked, and one shared table for -recon_out (placements),
// -delta_out (gap peaks) and -recon_id_out (the placements as PSMs, mzTab;
// an idXML or mzid one is listed as a file to reveal or open).
// A warning when too few spectra are placed for any conclusion, and an empty
// state that offers the FASTA and the run. It reports what the CLI wrote and
// adds no judgement of its own: every gap is a candidate.

import { useEffect, useMemo, useState, type JSX } from 'react'
import { baseName, fmt, gapHistogram, gapPeaks, num, parseReport, section, value, type Report } from '../digestReport'
import { dirName } from '../app/paths'
import { runStem } from './reports'
import { HelpLink } from '../help/HelpLink'
import { IconWarning } from '../icons'
import DataTable, { type Column } from './DataTable'
import MassGapChart, { type GapBin } from './MassGapChart'
import { filterRecon, idFormat, type DeltaTable, type ReconFilter, type ReconIdTable, type ReconTable, type TableGen, type TablePaths } from './tables'
import { useTable } from './useTable'
import { useSticky } from './tableStore'
import { FASTA_EXTENSION, SHIFT_MIN_DA, type TileAction } from './overview'
import { lengthsOf, longestSeed, shortestSeed } from '../paramLayout'
import ReportHeader from './ReportHeader'
import ProductFiles, { type ProductFile } from './ProductFiles'
import ResidueMatrix from './ResidueMatrix'
import { UnshiftedLine, listedGap } from './unshifted'
import { tableShiftNames } from './shiftName'
import { markNames, nearestMark } from './unimod'
import { EVALUE_TITLE, evalueText } from '../ResultsTable'
import { exportName } from './exportRows'
import './viewers.css'

/// Below this many placed spectra the gap distribution supports no
/// conclusion (provisional: the CLI's own gap peaks need 20 spectra, and a
/// share of 0.005 of the placed; 100 is where one such peak can stand out).
export const LOW_PLACED = 100

/// The gap windows of the CLI's mass-gap report (Da; constants since 1.21,
/// src/CliParam.h Fixed::MASSGAP_WINDOW and MASSGAP_WINDOW_DA): 0.02 Da on a
/// run whose fragment tolerance is in ppm, 0.5 Da on one in Da.
export const CLI_WINDOW: Record<'ppm' | 'Da', number> = { ppm: 0.02, Da: 0.5 }

/// The gap window when neither a mass-gap report nor the run's fragment
/// tolerance unit is at hand (a delta.tsv opened alone): the wider of the
/// CLI's two windows. The delta file does not record the window, so the
/// view says it assumed it.
export const ASSUMED_WINDOW = CLI_WINDOW.Da

/// Where the gap window came from: the run's mass-gap report (or the one
/// beside its delta table), the run's fragment tolerance unit (the window
/// the CLI uses for it), or assumed.
export type WindowFrom = 'report' | 'run' | 'assumed'

export interface ReconViewProps {
  /// The -massgap_out report of the run shown, if any.
  massgap: Report | null
  tables: TablePaths
  /// How often each table was opened (Reports.gen): a new count re-reads it.
  gen?: TableGen
  /// Why another run's files were closed when a table opened.
  notice?: string
  /// "Choose a FASTA and write these reports" and the run; null: not offered.
  action?: { label: string; run(): void; disabled: boolean } | null
  /// "Run again with extension 3" in the low-placed banner (reconExtend);
  /// null: not offered.
  extend?: { label: string; run(): void; disabled: boolean } | null
  onOpen(): void
  /// The mass-shift tables of the batch's finished jobs: By residue offers to pool them.
  batchDeltas?: readonly string[]
  /// The fragment tolerance unit of the run whose tables are shown (as it
  /// was sent, or as its reports state it); null or absent: not known (a
  /// file opened from disk). It gives the gap window the CLI uses for that
  /// run when no mass-gap report states it.
  toleranceUnit?: 'ppm' | 'Da' | null
}

const given = (v: unknown): boolean => (typeof v === 'string' ? v.trim() !== '' : v === true)

/// The CLI's largest -extension.
const MAX_EXTENSION = 12
/// The shortest tag placed when -recon_min_length is 0 on a human-sized
/// database (the index's minimum, products.ts alkylationTarget).
const DEFAULT_MIN_PLACED = 8

/// The extension a FASTA run of @p params needs so its longest seed
/// reaches the shortest tag placed: an
/// explicit recon_min_length, else 8; never below FASTA_EXTENSION. With
/// -fasta (the tag filter) every seed must also reach the filter's floor,
/// fasta_min_length when set, else 8 for a human-sized database: the CLI
/// refuses the run otherwise (FASTag.cpp "Seed length ... reaches at most").
/// Above the CLI's 12 the seed itself must grow (@p seed: the seed that
/// would reach both at extension 12).
export function fastaExtension(params: Record<string, unknown>): { ext: number; seed?: number } {
  const seed = longestSeed(params) ?? 3
  const target = positive(params['recon_min_length']) ?? DEFAULT_MIN_PLACED
  let need = Math.max(FASTA_EXTENSION, Math.ceil((target - seed) / 2))
  let reach = target
  if (given(params['fasta'])) {
    const floor = positive(params['fasta_min_length']) ?? DEFAULT_MIN_PLACED
    need = Math.max(need, Math.ceil((floor - (shortestSeed(params) ?? seed)) / 2))
    reach = Math.max(reach, floor)
  }
  return need > MAX_EXTENSION ? { ext: MAX_EXTENSION, seed: reach - 2 * MAX_EXTENSION } : { ext: need }
}

/// A whole number above 0, else null.
function positive(v: unknown): number | null {
  const x = Number(String(v ?? '').trim() || '0')
  return Number.isFinite(x) && x > 0 ? x : null
}

/// What the empty state's button does for a run sent @p params: without a
/// FASTA, pick one and run with the recon, delta and mass-gap reports (and
/// the extension the overview's "Add FASTA" uses, so tags reach the length a
/// proteome index needs); with one, turn the three reports on.
export function reconRerun(params: Record<string, unknown>): TileAction {
  const reports = { recon_out: 'recon.tsv', delta_out: 'delta.tsv', massgap_out: 'massgap.tsv' }
  // Either way the extension the FASTA needs: with a FASTA and extension 2
  // the run places nothing (v112-pxd014764-recon-ext2).
  const need = fastaExtension(params).ext
  const raise: Record<string, string> = extensionOf(params) < need ? { extension: String(need) } : {}
  if (given(params['fasta']) || given(params['recon_fasta']))
    return { kind: 'enable', label: 'Write these reports and run again', values: { ...reports, ...raise } }
  return { kind: 'add-fasta', label: 'Choose a FASTA and run again', values: { delta_out: 'delta.tsv', ...raise } }
}

/// The low-placed banner's action for a run sent @p params: the run again
/// with the extension its seed and shortest placed tag need (fastaExtension),
/// when it had a FASTA and a shorter extension; a longer seed when even 12
/// does not reach (a single seed length only); else null.
export function reconExtend(params: Record<string, unknown>): TileAction | null {
  if (!(given(params['fasta']) || given(params['recon_fasta']))) return null
  const ext = extensionOf(params)
  const need = fastaExtension(params)
  if (need.seed != null) {
    // Several lengths (-tag_lengths of a run of 1.20 or older too).
    if (lengthsOf(params['tag_lengths']).length || lengthsOf(params['tag_length']).length > 1) return null
    return { kind: 'enable', label: `Run again with seed length ${need.seed} and extension ${need.ext}`, values: { tag_length: [String(need.seed)], extension: String(need.ext) } }
  }
  if (ext >= need.ext) return null
  return { kind: 'enable', label: `Run again with extension ${need.ext}`, values: { extension: String(need.ext) } }
}

// The CLI's -extension default is 0.
function extensionOf(params: Record<string, unknown>): number {
  const v = params['extension']
  const x = typeof v === 'string' && v.trim() !== '' ? Number(v) : typeof v === 'number' ? v : NaN
  return Number.isFinite(x) ? x : 0
}

/// The gap window of the run whose delta.tsv is shown without its mass-gap
/// report: run/window_da of the sibling <stem>.massgap.tsv (same folder and
/// stem), only when the app's records say one run wrote both (or neither is
/// recorded: files opened from elsewhere). A mass-gap report a former run
/// left there is another run's (round 14): the window stays assumed.
/// null while unknown.
function useSiblingWindow(deltaPath: string | undefined, skip: boolean, gen = 0): number | null {
  const [found, setFound] = useState<{ at: string; win: number | null } | null>(null)
  const sib = deltaPath && !skip ? siblingMassgap(deltaPath) : null
  const key = sib && deltaPath ? `${deltaPath}\u0000${sib}\u0000${gen}` : null
  useEffect(() => {
    if (!sib || !deltaPath || !key) return
    let live = true
    void (async () => {
      try {
        const [rd, rs] = await Promise.all([window.fastag.historyOf(deltaPath).catch(() => null), window.fastag.historyOf(sib).catch(() => null)])
        const oneRun = rd && rs ? rd.id === rs.id : !rd && !rs
        const text = oneRun ? await window.fastag.report(sib) : null
        const win = text == null ? null : num(value(parseReport(text, sib), 'run', 'window_da'))
        if (live) setFound({ at: key, win: win ?? null })
      } catch {
        if (live) setFound({ at: key, win: null })
      }
    })()
    return () => {
      live = false
    }
  }, [key, sib, deltaPath])
  return key && found?.at === key ? found.win : null
}

/// The chart's bins of a mass-shift table: each row's gap, spectra and
/// interpretations, and with the survey columns its best name, localized
/// spectra and sites.
export function deltaGapBins(d: DeltaTable): GapBin[] {
  const names = tableShiftNames(d)
  const [loc, sites] = [d.extra['localized'], d.extra['residues']]
  const cell = (v: string | undefined): string | undefined => (v == null || v.trim() === '' || v.trim() === '-' ? undefined : v.trim())
  return Array.from(d.delta, (gap, i) => {
    const localized = loc ? Number(loc[i]) : NaN
    const site = cell(sites?.[i])
    return {
      gap,
      key: d.keys[i],
      spectra: d.spectra[i],
      interps: d.interps[i],
      ...(names && names[i] ? { best: names[i] } : {}),
      ...(Number.isFinite(localized) ? { localized } : {}),
      ...(site ? { sites: site } : {})
    }
  }).filter((b) => !Number.isNaN(b.gap))
}

/// <dir>/<stem>.massgap.tsv beside @p deltaPath (massgap.tsv for a bare delta.tsv).
export function siblingMassgap(deltaPath: string): string {
  const stem = runStem(deltaPath)
  return `${dirName(deltaPath)}${stem == null ? '' : `${stem}.`}massgap.tsv`
}

type Dataset = 'recon' | 'delta' | 'residues' | 'reconIds'
const DATASET_LABEL: Record<Dataset, string> = {
  recon: 'Placements',
  delta: 'Mass-shift table',
  // The mass-shift table's residues column as a matrix (ResidueMatrix.tsx).
  residues: 'By residue',
  reconIds: 'Identifications (mzTab)'
}
const DATASET_TITLE: Partial<Record<Dataset, string>> = {
  residues: 'Mass shifts by residue: the localized spectra of each mass shift on each residue, from the residues column of the mass-shift table'
}

const signed = (v: number, d = 4): string => (Number.isNaN(v) ? '' : v > 0 ? `+${v.toFixed(d)}` : v < 0 ? `−${(-v).toFixed(d)}` : (0).toFixed(d))

export default function ReconView({ massgap, tables, gen = {}, notice, action, extend, onOpen, batchDeltas, toleranceUnit }: ReconViewProps): JSX.Element {
  const recon = useTable(tables.recon, 'recon', gen.recon)
  const delta = useTable(tables.delta, 'delta', gen.delta)
  // Only an mzTab -recon_id_out is read here. An idXML or mzid one (the
  // user's choice, an older preset, a dropped file) is listed as a file, as
  // is a .mzTab that holds XML: never a red error for a file written on purpose.
  const idPath = tables.reconIds
  const idFmt = idPath ? idFormat(idPath) : null
  const ids = useTable(idFmt === 'mzTab' ? idPath : undefined, 'reconIds', gen.reconIds)
  // An mzTab that cannot be shown (over the viewer's size limit, or a read
  // that failed) keeps its Open and Reveal: it is a valid export all the same.
  const idFiles: ProductFile[] =
    idPath && (idFmt !== 'mzTab' || ids.notShown || ids.tooLarge || !!ids.error)
      ? [
          {
            label: 'placements as identifications',
            path: idPath,
            note:
              idFmt !== 'mzTab'
                ? `${idFmt}, for identification tools. Only the mzTab form is shown here.`
                : ids.notShown
                  ? 'Not an mzTab file: open it in an identification tool.'
                  : ids.tooLarge
                    ? 'mzTab larger than the 128 MB viewer limit: open it in an identification tool or a spreadsheet.'
                    : 'This mzTab could not be read here: open it in an identification tool or a spreadsheet.'
          }
        ]
      : []
  // The size limit is the file row's note, not a second error in red.
  const errors = [recon.error, delta.error, ids.tooLarge ? null : ids.error].filter((e): e is string => !!e)
  const loading = recon.loading || delta.loading || ids.loading

  // The bins: -delta_out (with its interpretations, and with the survey
  // columns its best name, sites and localized spectra), else the hist rows
  // of the mass-gap report (the same rows, as -massgap_out reads them).
  const bins: GapBin[] = useMemo(() => {
    if (delta.table) return deltaGapBins(delta.table)
    return massgap ? gapHistogram(massgap).map((b) => ({ gap: b.gap, key: b.key, spectra: b.spectra })) : []
  }, [delta.table, massgap])
  const peaks = useMemo(() => (massgap ? gapPeaks(massgap) : []), [massgap])
  // The window the CLI matched with: the report's; else the sibling
  // report's; else the one the CLI uses for the run's fragment tolerance
  // unit; else assumed (and said so).
  const sibWin = useSiblingWindow(tables.delta, !!massgap, gen.delta ?? 0)
  const reportWin = (massgap && num(value(massgap, 'run', 'window_da'))) ?? sibWin
  const runWin = toleranceUnit ? CLI_WINDOW[toleranceUnit] : null
  const win = reportWin ?? runWin ?? ASSUMED_WINDOW
  const winFrom: WindowFrom = reportWin != null ? 'report' : runWin != null ? 'run' : 'assumed'
  const placed =
    (massgap && num(value(massgap, 'cys', 'spectra'))) ?? (bins.length ? bins.reduce((n, b) => n + b.spectra, 0) : null)

  // The tables By residue pools (0: none, the opened table alone): the gap
  // chart shows the opened run only, so it is hidden while they are pooled.
  const [pooled, setPooled] = useState(0)
  const have = !!(massgap || tables.recon || tables.delta || tables.reconIds)
  if (!have) {
    return (
      <div className="empty-state recon-empty">
        <h2>No mass shifts yet</h2>
        <p>
          Mass shifts come from placing the tags on a protein database: choose a FASTA and write the Tag placements
          and the Mass-shift table (the Mass-shift survey workflow does); add the Mass-gap report for explained
          peaks.
        </p>
        <div className="row-actions">
          {action && (
            <button type="button" className="primary big" disabled={action.disabled} onClick={action.run}>
              {action.label}
            </button>
          )}
          <button type="button" className="secondary big" onClick={onOpen}>
            Open a placements, mass-shift or mass-gap report…
          </button>
        </div>
        <p>
          <HelpLink to="workflow-reconciliation">Working with mass gaps and reconciliation</HelpLink>
        </p>
      </div>
    )
  }

  const files = [massgap?.path, tables.recon, tables.delta, tables.reconIds].filter((p): p is string => !!p)
  const sources = [...new Set(files)]
  return (
    <div className="recon-view">
      <ReportHeader id="recon-title" title="Mass shifts" paths={sources} />
      {notice && (
        <p className="caveat" role="status">
          {notice}
        </p>
      )}
      {errors.map((e) => (
        <p className="warn" key={e} role="alert">
          {e}
        </p>
      ))}
      <ProductFiles files={idFiles} label="Identification files" />
      {[recon.table, delta.table, ids.table].flatMap((t) => t?.warnings ?? []).map((w) => (
        <div className="caveat" key={w}>
          {w}
        </div>
      ))}
      {placed != null && placed < LOW_PLACED && (
        <div className="banner warn" role="status">
          <IconWarning />
          <span>
            <strong>
              {placed === 0 ? 'No spectrum is placed' : `Only ${fmt(placed)} spectra are placed`} on the database.
            </strong>{' '}
            That is too few for any conclusion about modifications or alkylation (this view asks for {LOW_PLACED} placed spectra).
            {placed === 0 && ' Tags may be shorter than the recon index needs; its log line names the minimum length.'}
            {' Placements use tryptic peptides: a run digested with another protease places fewer tags.'}
          </span>
          {extend && (
            <button type="button" className="secondary" disabled={extend.disabled} onClick={extend.run}>
              {extend.label}
            </button>
          )}
        </div>
      )}
      <dl className="headline stats">
        <div className="stat" title="Spectra placed on a database peptide, each counted once at its best placement (as the mass-gap report, else the mass-shift table, counts them); the gap of an unmodified one is near 0 Da">
          <dt>Placed spectra (best placement)</dt>
          <dd>{fmt(placed)}</dd>
        </div>
        {bins.length > 0 && (
          // The spectra with a gap of 0.5 Da or more: the bin near 0 Da
          // (unmodified) holds placed spectra without a shift.
          <div className="stat" title={`Placed spectra with a gap at least ${SHIFT_MIN_DA} Da from 0`}>
            <dt>Shifted (≥ {SHIFT_MIN_DA} Da)</dt>
            <dd>{fmt(bins.reduce((n, b) => n + (Math.abs(b.gap) >= SHIFT_MIN_DA ? b.spectra : 0), 0))}</dd>
          </div>
        )}
        {recon.table && (
          <>
            <div className="stat" title="Tags placed on a database peptide, one row each in the Placements table: a spectrum can have several">
              <dt>Placements</dt>
              <dd>{fmt(recon.table.rows)}</dd>
            </div>
            <div className="stat" title="Spectra with at least one placement, counted from the rows of the Placements table; the placed spectra (best placement) are counted once each from the reports instead">
              <dt>Spectra with any placement</dt>
              <dd>{fmt(recon.table.spectra.length)}</dd>
            </div>
          </>
        )}
        {bins.length > 0 && (
          // As the Overview counts shifts: 0.5 Da or more away from 0 (the
          // bin near 0 is the unmodified one).
          <div className="stat" title={`Distinct mass shifts (rows of the mass-shift table) at least ${SHIFT_MIN_DA} Da from 0; the bin near 0 Da (unmodified) is not counted`}>
            <dt>Mass shifts (≥ {SHIFT_MIN_DA} Da)</dt>
            <dd>{fmt(bins.filter((b) => Math.abs(b.gap) >= SHIFT_MIN_DA).length)}</dd>
          </div>
        )}
        {massgap && section(massgap, 'top').length > 0 && (
          <div className="stat">
            <dt>Largest explained shares</dt>
            <dd>{section(massgap, 'top').map((t) => t.value).join(', ')}</dd>
          </div>
        )}
      </dl>
      <p className="caveat">
        Candidates, not identifications: localization is region-level, nothing here is FDR-controlled, and an
        interpretation names a hypothesis.
      </p>
      {pooled > 1 ? (
        <p className="hint chart-hidden" role="status">
          The gap chart is hidden while By residue pools {pooled} mass-shift tables: it shows the opened run only. This table only brings it back.
        </p>
      ) : bins.length > 0 ? (
        <MassGapChart key={`${tables.delta ?? massgap?.path ?? ''}#${bins.length}#${peaks.length}`} bins={bins} peaks={peaks} window={win} windowFrom={winFrom} toleranceUnit={toleranceUnit ?? null} source={baseName(tables.delta ?? massgap?.path ?? '')} sourcePath={tables.delta ?? massgap?.path} />
      ) : (
        !loading && <p className="muted">No gap rows to draw.</p>
      )}
      <ReconTables recon={recon.table} delta={delta.table} ids={ids.table} loading={loading} batch={batchDeltas} onPooled={setPooled} window={win} />
    </div>
  )
}

interface ReconTablesProps {
  recon: ReconTable | null
  delta: DeltaTable | null
  ids: ReconIdTable | null
  loading: boolean
  batch?: readonly string[]
  /// The tables By residue shows pooled (0 when it is not shown or not pooled).
  onPooled?(n: number): void
  /// The gap window (Da): the nearest Unimod delta of a mass shift within it.
  window?: number
}

function ReconTables({ recon, delta, ids, loading, batch, onPooled, window }: ReconTablesProps): JSX.Element | null {
  // The survey's answer first: the mass-shift table with sites and Unimod
  // names, and the same by residue (a table with a residues column, 1.15.2
  // on); the placements behind it are the detail.
  const avail = (['delta', 'residues', 'recon', 'reconIds'] as Dataset[]).filter((d) =>
    d === 'recon' ? recon : d === 'delta' ? delta : d === 'residues' ? delta?.extra['residues'] : ids
  )
  const [pick, setPick] = useSticky<Dataset | null>(delta ?? recon ?? ids, 'dataset', null)
  const ds = pick && avail.includes(pick) ? pick : avail[0]
  if (!ds) return loading ? <p className="muted">Reading the tables…</p> : null
  return (
    <section className="recon-tables" aria-label="Recon tables">
      {avail.length > 1 && (
        <div className="seg" role="group" aria-label="Table">
          {avail.map((d) => (
            <button key={d} type="button" aria-pressed={d === ds} title={DATASET_TITLE[d]} onClick={() => setPick(d)}>
              {DATASET_LABEL[d]}
            </button>
          ))}
        </div>
      )}
      {ds === 'recon' && recon && <PlacementTable t={recon} />}
      {ds === 'delta' && delta && <DeltaPeaks t={delta} window={window ?? ASSUMED_WINDOW} />}
      {ds === 'residues' && delta && <ResidueMatrix t={delta} batch={batch} onPooled={onPooled} />}
      {ds === 'reconIds' && ids && <IdTable t={ids} />}
    </section>
  )
}

const INTERP_CHOICES: { v: string; label: string }[] = [
  { v: '*', label: 'any' },
  { v: '?', label: 'unexplained (no interpretation)' },
  { v: 'sub:', label: 'sub: (substitution)' },
  { v: 'mod:', label: 'mod: (modification)' }
]

function PlacementTable({ t }: { t: ReconTable }): JSX.Element {
  const [text, setText] = useSticky(t, 'text', '')
  const [gapped, setGapped] = useSticky(t, 'gapped', false)
  const [minAbs, setMinAbs] = useSticky(t, 'minAbs', '')
  const [interp, setInterp] = useSticky(t, 'interp', '*')
  const f: ReconFilter = {
    text: text || undefined,
    gapped: gapped || undefined,
    minAbsDelta: minAbs.trim() !== '' && Number.isFinite(Number(minAbs)) ? Number(minAbs) : undefined,
    interp: interp === '*' ? undefined : interp
  }
  const key = JSON.stringify(f)
  // The placements with a shift: an exact one, or one under SHIFT_MIN_DA, is not listed (unshifted.tsx).
  const { listed, unshifted } = useMemo(() => {
    let n = 0
    for (let i = 0; i < t.rows; i++) if (listedGap(t.delta[i])) n++
    return { listed: n, unshifted: t.rows - n }
  }, [t])
  const rows = useMemo(() => filterRecon(t, JSON.parse(key) as ReconFilter).filter((i) => listedGap(t.delta[i])), [t, key])
  const cols: Column[] = [
    { id: 'spectrum', label: 'Spectrum', mono: true, text: (i) => t.spectra[t.spectrum[i]], spectrum: (i) => t.spectra[t.spectrum[i]] },
    { id: 'tag', label: 'Tag', mono: true, text: (i) => t.tag[i] },
    { id: 'protein', label: 'Protein', text: (i) => t.protein[i] },
    { id: 'peptide', label: 'Peptide', mono: true, text: (i) => t.peptide[i] },
    { id: 'pos', label: 'Pos', num: true, text: (i) => String(t.pos[i]), key: (i) => t.pos[i] },
    {
      id: 'match',
      label: 'Flanks',
      title: 'Which flank matched the database peptide: N, C, both or neither',
      text: (i) => (t.nMatch[i] && t.cMatch[i] ? 'both' : t.nMatch[i] ? 'N' : t.cMatch[i] ? 'C' : 'neither')
    },
    { id: 'delta', label: 'Δ mass (Da)', num: true, text: (i) => signed(t.delta[i]), key: (i) => t.delta[i] },
    { id: 'region', label: 'Region', mono: true, text: (i) => t.region[i] },
    { id: 'interp', label: 'Interpretation', title: 'What the gap could be: sub: a substitution, mod: a modification; unexplained: no interpretation', mono: true, text: (i) => interpText(t.interp[i]) },
    ...(t.loc
      ? [
          { id: 'site', label: 'Site', mono: true, text: (i: number) => t.loc!.site[i] },
          { id: 'score', label: 'Site score', num: true, text: (i: number) => (t.loc!.score[i] < 0 ? '' : String(t.loc!.score[i])), key: (i: number) => (t.loc!.score[i] < 0 ? NaN : t.loc!.score[i]) },
          { id: 'ties', label: 'Ties', num: true, text: (i: number) => (t.loc!.ties[i] < 0 ? '' : String(t.loc!.ties[i])), key: (i: number) => (t.loc!.ties[i] < 0 ? NaN : t.loc!.ties[i]) }
        ]
      : []),
    { id: 'rev', label: 'Reversed', text: (i) => (t.reversed[i] ? 'yes' : '') }
  ]
  return (
    <>
      <div className="dt-filters" role="group" aria-label="Placement filters">
        <label>
          Contains
          <input type="search" value={text} placeholder="spectrum, tag, protein or peptide" onChange={(e) => setText(e.target.value)} />
        </label>
        <label>
          |Δ| at least (Da)
          <input type="number" inputMode="decimal" min={0} step="any" value={minAbs} onChange={(e) => setMinAbs(e.target.value)} />
        </label>
        <label>
          Interpretation
          <select value={interp} onChange={(e) => setInterp(e.target.value)}>
            {INTERP_CHOICES.map((c) => (
              <option key={c.v} value={c.v}>
                {c.label}
              </option>
            ))}
          </select>
        </label>
        <label className="check">
          <input type="checkbox" checked={gapped} onChange={(e) => setGapped(e.target.checked)} /> One flank off (a localized gap)
        </label>
      </div>
      <DataTable
        label="Placements"
        columns={cols}
        ids={rows}
        total={listed}
        empty={listed === 0 ? `No placement with a shift: every gap is under ${SHIFT_MIN_DA} Da.` : 'No placement matches these filters.'}
        keep={t}
        exportAs={{ name: exportName(t.path, 'placements_shown') }}
      />
      <UnshiftedLine n={unshifted} one="placement" many="placements" />
    </>
  )
}

/// Where a column of the mass-shift table comes from (D. Tabb, 1.23.2: four
/// sources of names, and no header said which column used which). Help
/// "Reading the mass-shift chart and tables" says the same.
export const SHIFT_SOURCE = {
  /// The table's own counts.
  table: 'Source: the mass-shift table’s counts.',
  /// The survey's localization of each spectrum: every row has these counts.
  localization: 'Source: the survey’s site localization of each of the row’s spectra.',
  /// The survey, on the sites of the row's localized spectra (Sites, Unimod
  /// match, Isobars: '-' on every row without localized spectra).
  survey: 'Source: the survey, on the sites of the row’s localized spectra; a row without localized spectra has none.',
  /// The best name: the sites when it has some, else the mass alone. A row
  /// without localized spectra can have one (S4_93: -18.0020 Glu->pyro-Glu,
  /// a composition; 1.9805 Deamidated@Q/N + isotope error +1, its parent's).
  bestName:
    'Source: the survey. A name with sites (Oxidation@W/M) rests on localized spectra: the row’s own, in Sites beside it, or for a 13C isotope variant (+ isotope error) its parent row’s. A name without sites comes from the mass alone: an isotope error, or a composition of the mass-gap report’s list. So a row without localized spectra can have a name.',
  /// The survey, from the mass and the side of the gap, no site.
  surveyMass: 'Source: the survey, from the mass and the side of the gap; no site is read.',
  /// The placements' interpretation (the run's variable modifications and substitutions).
  recon: 'Source: the placements’ interpretations: the run’s variable modifications (none by default in the Mass-shift survey) and the amino-acid substitutions that fit the gap, on a residue that could carry them, not a localized site.',
  /// The app's bundled list of common masses.
  list: 'Source: the app’s bundled list of common masses, matched on mass alone; the site is the usual one for that modification, not one seen in this run.',
  /// The mass-gap report's list of modifications.
  massgap: 'Source: the mass-gap report’s list of 38 modifications (with the run’s label), matched on mass alone; sites are not checked.'
} as const

/// The survey columns of a mass-shift table, in words (README, -delta_out).
const DELTA_EXTRA: { id: string; label: string; title: string; num?: true }[] = [
  {
    id: 'localized',
    label: 'Localized',
    title: `Spectra whose shift is placed on one site class: fragment-localized plus sequence-constrained. ${SHIFT_SOURCE.localization}`,
    num: true
  },
  {
    id: 'fragment_localized',
    label: 'Fragment-localized',
    title: `Localized spectra whose site the fragments chose, with enough site-determining evidence. ${SHIFT_SOURCE.localization}`,
    num: true
  },
  {
    id: 'sequence_constrained',
    label: 'Sequence-constrained',
    title: `Localized spectra whose shift region is one residue: the placement, not a fragment, fixes the site. ${SHIFT_SOURCE.localization}`,
    num: true
  },
  { id: 'residues', label: 'Sites', title: `Site:count pairs of the localized spectra, most frequent first: the residues the Best name and By residue read. ${SHIFT_SOURCE.survey}` },
  { id: 'unlocalized', label: 'Unlocalized', title: `Spectra with a shift and no site-determining evidence (the ambiguous ones included). ${SHIFT_SOURCE.localization}`, num: true },
  { id: 'ambiguous', label: 'Ambiguous', title: `Unlocalized spectra with some site evidence, below the localization margin. ${SHIFT_SOURCE.localization}`, num: true },
  { id: 'unimod', label: 'Unimod match', title: `Unimod entries within the naming tolerance on a site of the row. ${SHIFT_SOURCE.survey}` },
  { id: 'isotope_error', label: 'Isotope error', title: `A precursor isotope error, when the shift is one. ${SHIFT_SOURCE.surveyMass}` },
  { id: 'isobars', label: 'Isobars', title: `Exact isobars of the best name: mass cannot choose among them. ${SHIFT_SOURCE.survey}` },
  { id: 'class', label: 'Observation class', title: `The observation classes of the row, most frequent first: what kind of mass it is, tried before any name. ${SHIFT_SOURCE.surveyMass}` },
  // CLI 1.21.6 (#314-#316)
  {
    id: 'composition',
    label: 'Composition',
    title: `The modifications (with the run’s label) whose summed mass fits the shift; readings separated by ; are ambiguous. ${SHIFT_SOURCE.massgap}`
  },
  { id: 'family', label: 'Family', title: `The family total the row’s spectra count in: n × one modification, with label units. ${SHIFT_SOURCE.massgap}` },
  { id: 'isotope_of', label: 'Isotope of', title: `A 13C isotope variant: its parent shift and the number of 13C. ${SHIFT_SOURCE.surveyMass}` },
  { id: 'isotope_spectra', label: 'Isotope variants', title: `Spectra of this shift’s 13C isotope variants (counted with it). ${SHIFT_SOURCE.surveyMass}`, num: true }
]

/// The survey columns shown beside Best name: the evidence behind the name.
const BESIDE_NAME = ['residues', 'localized']

/// An interpretation as the tables show it: the CLI's "?" (none) in words.
export const interpText = (s: string): string => (s.trim() === '?' ? 'unexplained' : s)

function DeltaPeaks({ t, window }: { t: DeltaTable; window: number }): JSX.Element {
  const [minSpectra, setMinSpectra] = useSticky(t, 'minSpectra', '')
  const min = minSpectra.trim() !== '' && Number.isFinite(Number(minSpectra)) ? Number(minSpectra) : 0
  // The rows with a shift: a gap under SHIFT_MIN_DA is the unshifted
  // placement (the file keeps it: it is the share the Overview counts).
  const { shifted, unshifted } = useMemo(() => {
    const out = new Uint32Array(t.rows)
    let k = 0
    let none = 0
    for (let i = 0; i < t.rows; i++) {
      if (Math.abs(t.delta[i]) >= SHIFT_MIN_DA) out[k++] = i
      else if (!Number.isNaN(t.delta[i])) none += t.spectra[i]
    }
    return { shifted: out.slice(0, k), unshifted: none }
  }, [t])
  const rows = useMemo(() => shifted.filter((i) => t.spectra[i] >= min), [t, shifted, min])
  // The best name of each row, as By residue and the Overview give it
  // (bestShiftName); only for a table with the survey columns.
  const names = useMemo(() => tableShiftNames(t), [t])
  // The survey columns (1.15.2 on): localization, residues, UniMod names
  // and ambiguity, shown when the file has them.
  const extra = (c: (typeof DELTA_EXTRA)[number]): Column => {
    const v = t.extra[c.id]!
    const numeric = c.num === true
    return {
      id: c.id,
      label: c.label,
      title: c.title,
      num: numeric,
      mono: !numeric,
      text: (i) => (v[i] === '-' ? '' : v[i]),
      key: numeric ? (i) => Number(v[i]) : undefined
    }
  }
  const present = DELTA_EXTRA.filter((c) => t.extra[c.id])
  const cols: Column[] = [
    { id: 'delta', label: 'Gap (Da)', num: true, title: `The row’s mass shift: its most populated 0.0005 Da bin. ${SHIFT_SOURCE.table}`, text: (i) => t.keys[i], key: (i) => t.delta[i] },
    ...(names
      ? [
          {
            id: 'best_name',
            label: 'Best name',
            title: `An isotope error, else the first common modification of the Unimod match, else the composition, else the first Unimod entry, else the first PSI-MOD name; without the mass error. ${SHIFT_SOURCE.bestName}`,
            mono: true,
            text: (i: number) => names[i]
          }
        ]
      : []),
    // The evidence behind the name next to it (D. Tabb, 1.23.2: a Trp
    // attribution resting on 3 spectra was only visible far to the right).
    ...present.filter((c) => BESIDE_NAME.includes(c.id)).sort((a, b) => BESIDE_NAME.indexOf(a.id) - BESIDE_NAME.indexOf(b.id)).map(extra),
    { id: 'spectra', label: 'Spectra', num: true, title: `Spectra in the row, each counted once. ${SHIFT_SOURCE.table}`, text: (i) => fmt(t.spectra[i]), key: (i) => t.spectra[i] },
    {
      id: 'interps',
      label: 'Top interpretations',
      title: `What the placements of this shift could be, with how many spectra each: sub: a substitution, mod: a modification; unexplained: no interpretation. ${SHIFT_SOURCE.recon}`,
      mono: true,
      text: (i) => t.interps[i].map((x) => (x.name.trim() === '?' ? `unexplained (${x.n})` : `${x.name} ${x.n}`)).join(', ')
    },
    {
      id: 'nearest',
      label: 'Nearest known mass (usual site, not observed)',
      title: `The nearest of the common masses the chart marks, within the gap window (±${fmt(window, 3)} Da): a hypothesis, not an assignment. ${SHIFT_SOURCE.list}`,
      mono: true,
      text: (i) => {
        const m = Number.isNaN(t.delta[i]) ? null : nearestMark(t.delta[i], window)
        return m ? `${markNames(m)} (${m.mass > 0 ? '+' : '−'}${Math.abs(m.mass).toFixed(3)})` : ''
      }
    },
    ...present.filter((c) => !BESIDE_NAME.includes(c.id)).map(extra)
  ]
  return (
    <>
      <div className="dt-filters" role="group" aria-label="Gap peak filters">
        <label>
          Spectra at least
          <input type="number" min={0} step={1} value={minSpectra} onChange={(e) => setMinSpectra(e.target.value)} />
        </label>
      </div>
      <DataTable
        label="Mass-shift table"
        columns={cols}
        ids={rows}
        total={shifted.length}
        empty={shifted.length === 0 ? `No mass shift: every row has a gap under ${SHIFT_MIN_DA} Da.` : 'No mass shift has that many spectra: lower Spectra at least.'}
        sort={{ column: 'spectra', desc: true }}
        keep={t}
        exportAs={{ name: exportName(t.path, 'shifts_shown') }}
      />
      {/* What Spectra at least hides: said, with the way back (C-M9: no default filter). */}
      {shifted.length > rows.length && (
        <p className="hint" data-testid="shifts-hidden">
          {fmt(shifted.length - rows.length)} {shifted.length - rows.length === 1 ? 'mass shift' : 'mass shifts'} with fewer than {fmt(min)} spectra not listed (nor exported): set Spectra at least to 1 to list them.
        </p>
      )}
      <UnshiftedLine n={unshifted} />
    </>
  )
}

function IdTable({ t }: { t: ReconIdTable }): JSX.Element {
  const [text, setText] = useSticky(t, 'text', '')
  const rows = useMemo(() => {
    const needle = text.trim().toLowerCase()
    const out = new Uint32Array(t.rows)
    let k = 0
    for (let i = 0; i < t.rows; i++) {
      if (needle && !(t.sequence[i].toLowerCase().includes(needle) || t.accession[i].toLowerCase().includes(needle) || t.spectrum[i].toLowerCase().includes(needle))) continue
      out[k++] = i
    }
    return out.slice(0, k)
  }, [t, text])
  const cols: Column[] = [
    { id: 'spectrum', label: 'Spectrum', mono: true, text: (i) => t.spectrum[i], spectrum: (i) => t.spectrum[i] },
    { id: 'sequence', label: 'Peptide', mono: true, text: (i) => t.sequence[i] },
    { id: 'accession', label: 'Protein', text: (i) => t.accession[i] },
    { id: 'score', label: 'E-value', num: true, title: EVALUE_TITLE, text: (i) => (Number.isNaN(t.score[i]) ? '' : evalueText(String(t.score[i]))), key: (i) => t.score[i] },
    { id: 'charge', label: 'z', num: true, text: (i) => String(t.charge[i]), key: (i) => t.charge[i] },
    { id: 'mz', label: 'm/z', num: true, text: (i) => (Number.isNaN(t.expMz[i]) ? '' : t.expMz[i].toFixed(4)), key: (i) => t.expMz[i] },
    { id: 'delta', label: 'Δ mass (Da)', num: true, text: (i) => signed(t.delta[i]), key: (i) => t.delta[i] },
    { id: 'interp', label: 'Interpretation', mono: true, text: (i) => t.interp[i] },
    { id: 'tag', label: 'Tag', mono: true, text: (i) => t.tag[i] }
  ]
  return (
    <>
      <p className="caveat">The placements as identifications, for identification tools: NOT FDR-controlled (the run says so).</p>
      <div className="dt-filters" role="group" aria-label="Identification filters">
        <label>
          Contains
          <input type="search" value={text} placeholder="peptide, protein or spectrum" onChange={(e) => setText(e.target.value)} />
        </label>
      </div>
      <DataTable label="Identifications" columns={cols} ids={rows} total={t.rows} sort={{ column: 'score', desc: false }} keep={t} exportAs={{ name: exportName(t.path, 'identifications_shown') }} />
    </>
  )
}
