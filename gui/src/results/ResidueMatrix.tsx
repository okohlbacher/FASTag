// Mass shifts by residue (Mass shifts tab, "By residue"): the -delta_out
// table as a matrix, one row per mass shift and one column per site class,
// each cell the localized spectra of that shift on that site (the residues
// column, shiftMatrix.ts). The row totals say how much of each shift is
// localized at all. The shared DataTable sorts, pages and moves by keyboard;
// "Export matrix…" writes the rows and columns shown, in the order shown.
// The unshifted rows (|gap| under 0.5 Da) are left out and counted in the
// caption. "Add tables…" and "Pool the batch" pool other runs' tables into
// the matrix (shiftMatrix.ts poolTables, read by poolLoad.ts).

import { useEffect, useMemo, useRef, useState, type JSX } from 'react'
import DataTable, { type Column } from './DataTable'
import { baseName } from '../digestReport'
import { stripExt } from '../app/paths'
import { pathKey } from '../run/batch'
import { useSticky } from './tableStore'
import type { DeltaTable } from './tables'
import { SHIFT_MIN_DA } from './overview'
import { UnshiftedLine } from './unshifted'
import { readPool, recordedGroup, type PoolRead, type PoolTable } from './poolLoad'
import { C_TERM, N_TERM, RESIDUE_NAME, countsBeside, delimited, localizedPct, poolTables, poolTolerance, shownColumns, sourceOf, surveyFunnel, type MatrixRow, type SurveyFunnel, type TerminalMode } from './shiftMatrix'

const en = (n: number): string => n.toLocaleString('en-US')

/// A cell's shade, 0 to 1: the log of its count against the log of the largest
/// count shown, so a rare modification still shows beside a frequent one
/// (oxidation can outnumber the others a hundredfold).
export const heatOf = (n: number, top: number): number => (n > 0 && top > 0 ? Math.log1p(n) / Math.log1p(top) : 0)

/// The tooltip of a site column's heading.
function columnTitle(c: string, mode: TerminalMode): string {
  if (c === N_TERM) return 'N-term: terminal-ambiguous sites at the peptide or protein N-terminus (N-term|K: the N-terminus or the K side chain)'
  if (c === C_TERM) return 'C-term: terminal-ambiguous sites at the peptide or protein C-terminus (C-term|R: the C-terminus or the R side chain)'
  const name = RESIDUE_NAME[c]
  const ends = mode === 'residue' ? ', terminal-ambiguous sites on it included' : ''
  return name ? `${c}: ${name}${ends}` : `${c}: a site the table names so`
}

/// A matrix column: what it shows, and what the export writes.
interface MatrixColumn extends Column {
  raw(i: number): string
}

/// The tables pooled with the one shown: their rows, the files left out,
/// and the -delta_group of the shown table's run (null: not recorded).
interface Pool extends PoolRead {
  own: number | null
}

/// At most this many files named in the "Not pooled" line.
const FAILED_SHOWN = 3

const plural = (n: number, one: string, many = `${one}s`): string => `${en(n)} ${n === 1 ? one : many}`
const pctOf = (n: number, of: number): number => (of > 0 ? Math.round((100 * n) / of) : 0)

/// The survey's accounting of the table @p t's run (the delta_counts.tsv
/// beside it, when it is that run's: surveyFunnel), null while unknown or
/// when there is none.
function useFunnel(t: DeltaTable): { path: string; f: SurveyFunnel } | null {
  const [got, setGot] = useState<{ t: DeltaTable; path: string; f: SurveyFunnel | null } | null>(null)
  useEffect(() => {
    let live = true
    const path = countsBeside(t.path)
    window.fastag.report(path).then(
      (text) => {
        if (live) setGot({ t, path, f: surveyFunnel(text, t) })
      },
      () => {
        if (live) setGot({ t, path, f: null })
      }
    )
    return () => {
      live = false
    }
  }, [t])
  return got && got.t === t && got.f ? { path: got.path, f: got.f } : null
}

/// The survey's accounting, from the placed spectra to the localized gaps
/// (D. Tabb, 1.23.2: where the spectra of a small cell went).
function Funnel({ path, f }: { path: string; f: SurveyFunnel }): JSX.Element {
  const steps: { label: string; n: number; title: string }[] = [
    { label: 'Placed', n: f.placed, title: `MS2 spectra placed on the database, of ${en(f.tagged)} whose tags reached placement` },
    { label: 'Sampled', n: f.samples, title: `Placed spectra in the mass-shift table, each once at its best placement; ${plural(f.clamped, 'spectrum', 'spectra')} with a clamped flank left out` },
    {
      label: 'Gap inside the peptide',
      n: f.region,
      title: `Sampled spectra with residues between the tag and the peptide end, where the gap can sit: only these can be localized. ${en(f.exact)} placed exactly and ${en(f.terminal)} with the gap at the peptide end have no site to choose`
    },
    { label: 'Localized', n: f.fragment + f.sequence, title: `${en(f.fragment)} fragment-localized (the fragments chose the site, with at least the localization margin) and ${en(f.sequence)} sequence-constrained (a gap region of one residue); gaps under ${SHIFT_MIN_DA} Da included` },
    { label: 'Ambiguous', n: f.ambiguous, title: 'Some site-determining evidence, below the localization margin' },
    { label: 'Unlocalized (tie)', n: f.unlocalized, title: 'No fragment tells the candidate sites apart; the Unlocalized column counts these and the ambiguous ones together' }
  ]
  return (
    <section className="survey-funnel" aria-label="Survey accounting">
      <p className="hint">
        From placed spectra to sites, as the survey counts them (<span className="mono">{baseName(path)}</span>):
      </p>
      <dl className="headline stats">
        {steps.map((s) => (
          <div className="stat" key={s.label} title={s.title}>
            <dt>{s.label}</dt>
            <dd>{en(s.n)}</dd>
          </div>
        ))}
      </dl>
      {/* The breakdowns of the tooltips, in words: hover alone leaves out the keyboard (review of #382). */}
      <p className="hint" data-testid="funnel-detail">
        Tags of {plural(f.tagged, 'spectrum', 'spectra')} reached placement. Not sampled: {en(f.clamped)} with a clamped flank. No site to choose: {en(f.exact)} placed exactly, {en(f.terminal)} with the gap at the
        peptide end. Localized: {en(f.fragment)} by the fragments, {en(f.sequence)} by a one-residue region.
      </p>
    </section>
  )
}

export interface ResidueMatrixProps {
  t: DeltaTable
  /// The mass-shift tables of the batch's finished jobs (Pool the batch).
  batch?: readonly string[]
  /// Told how many tables the matrix pools (0: the table shown alone, or the
  /// view gone): the Mass shifts view hides its one-run chart while pooled.
  onPooled?(n: number): void
}

export default function ResidueMatrix({ t, batch = [], onPooled }: ResidueMatrixProps): JSX.Element {
  const [minLoc, setMinLoc] = useSticky(t, 'matrixMin', '1')
  const [hideEmpty, setHideEmpty] = useSticky(t, 'matrixHideEmpty', true)
  const [byResidue, setByResidue] = useSticky(t, 'matrixByResidue', false)
  const [byFamily, setByFamily] = useSticky(t, 'matrixByFamily', false)
  // Kept with the table shown, as its filters are: a tab switch keeps the pool.
  const [pool, setPool] = useSticky<Pool | null>(t, 'matrixPool', null)
  const [reading, setReading] = useState<{ done: number; of: number } | null>(null)
  const mounted = useRef(true)
  useEffect(() => {
    mounted.current = true
    return () => {
      mounted.current = false
    }
  }, [])
  const mode: TerminalMode = byResidue ? 'residue' : 'terminus'
  const own = useMemo(() => sourceOf(t), [t])
  const funnel = useFunnel(t)
  // The CLI's family column (1.21.6): offered when a table shown has
  // families (pooled, a table without the column joins them by mass).
  const hasFamily = useMemo(() => [own, ...(pool?.tables.map((x) => x.source) ?? [])].some((src) => !!src && src.rows.some((r) => r.family !== '')), [own, pool])
  const families = byFamily && hasFamily
  const tol = useMemo(() => (pool ? poolTolerance([pool.own, ...pool.tables.map((x) => x.group)]) : null), [pool])
  // One table: its own rows (tolerance 0 merges nothing); pooled: merged by mass.
  const m = useMemo(
    () => (own ? poolTables([own, ...(pool?.tables.map((x) => x.source) ?? [])], mode, tol ? tol.tolerance : 0, SHIFT_MIN_DA, families) : null),
    [own, pool, mode, tol, families]
  )
  const pooled = !!pool && pool.tables.length > 0
  const nPooled = pooled ? pool.tables.length + 1 : 0
  useEffect(() => {
    onPooled?.(nPooled)
  }, [nPooled, onPooled])
  useEffect(() => () => onPooled?.(0), [onPooled])
  const min = minLoc.trim() !== '' && Number.isFinite(Number(minLoc)) ? Number(minLoc) : 0
  const ids = useMemo(() => {
    if (!m) return new Uint32Array(0)
    return Uint32Array.from(m.rows.filter((r) => r.localized >= min).map((r) => r.row))
  }, [m, min])
  const shown = useMemo(() => (m ? Array.from(ids, (i) => m.rows[i]) : []), [m, ids])
  const sites = useMemo(() => (m ? shownColumns(m, shown, hideEmpty, mode) : []), [m, shown, hideEmpty, mode])
  // The shade of a cell: the log of its count against the largest cell shown (heatOf).
  const top = useMemo(() => shown.reduce((x, r) => Math.max(x, ...sites.map((c) => r.counts.get(c) ?? 0)), 0), [shown, sites])
  const order = useRef<readonly number[] | null>(null)
  const [saved, setSaved] = useState<{ ok: boolean; text: string } | null>(null)

  if (!m) return <p className="muted">This mass-shift table has no residues column (FASTag 1.15.2 or later writes it).</p>
  const rowAt = (i: number): MatrixRow => m.rows[i]
  const count = (i: number, c: string): number => rowAt(i).counts.get(c) ?? 0
  const file = baseName(t.path)
  const paths = [t.path, ...(pool?.tables.map((x) => x.source.path) ?? [])]
  const inPool = new Set(paths.map(pathKey))
  const batchNew = batch.filter((p) => !inPool.has(pathKey(p)))
  const batchAll = new Set([pathKey(t.path), ...batch.map(pathKey)]).size

  /// Pool @p add with the tables shown, a few files at a time.
  async function addTables(add: readonly string[]): Promise<void> {
    const fresh = add.filter((p) => !inPool.has(pathKey(p)))
    if (fresh.length === 0) return
    setSaved(null)
    setReading({ done: 0, of: fresh.length })
    let shown = 0
    const read = await readPool(fresh, (done, of) => {
      // The progress line, at most ten times a second.
      const now = performance.now()
      if (mounted.current && (done === of || now - shown > 100)) {
        shown = now
        setReading({ done, of })
      }
    })
    const ownGroup = pool ? pool.own : await recordedGroup(t.path)
    const before = pool ?? { own: ownGroup, tables: [] as PoolTable[], failed: [] }
    setPool({ own: ownGroup, tables: [...before.tables, ...read.tables], failed: [...before.failed, ...read.failed] })
    if (mounted.current) setReading(null)
  }

  async function pickTables(): Promise<void> {
    const picked = await window.fastag.pickFiles(['tsv'])
    if (picked.length) await addTables(picked)
  }

  const cols: MatrixColumn[] = [
    {
      id: 'delta',
      label: 'Gap (Da)',
      num: true,
      title: pooled ? 'The mass shift: the gap of the pooled row with the most spectra, as the mass-shift table prints it' : 'The mass shift, as the mass-shift table prints it',
      text: (i) => rowAt(i).key,
      key: (i) => rowAt(i).delta,
      cellTitle: (i) => {
        const r = rowAt(i)
        if (r.members < 2) return undefined
        return `Pooled from ${plural(r.members, 'row')} of ${plural(r.tables, 'table')}, gaps ${r.lo.toFixed(4)} to ${r.hi.toFixed(4)} Da`
      },
      raw: (i) => rowAt(i).key
    },
    {
      id: 'name',
      label: 'Best name',
      title: pooled
        ? "The best name the most of the row's spectra carry, over the pooled rows (each row's: an isotope error, else the first common modification of its Unimod match, else its first Unimod name, else the first PSI-MOD name); without its mass error"
        : 'An isotope error (k × 1.00336 Da, also added to a common modification), else the first common modification of the Unimod match, else its first Unimod name, else the first PSI-MOD name; without its mass error',
      text: (i) => rowAt(i).name,
      cellTitle: (i) => rowAt(i).names || undefined,
      raw: (i) => rowAt(i).name
    },
    ...(pooled
      ? [
          {
            id: 'tables',
            label: 'Tables',
            num: true,
            title: 'The pooled tables with a row at this mass shift',
            text: (i: number) => en(rowAt(i).tables),
            key: (i: number) => rowAt(i).tables,
            raw: (i: number) => String(rowAt(i).tables)
          }
        ]
      : []),
    { id: 'spectra', label: 'Spectra', num: true, title: 'Spectra in the row', text: (i) => en(rowAt(i).spectra), key: (i) => rowAt(i).spectra, raw: (i) => String(rowAt(i).spectra) },
    { id: 'localized', label: 'Localized', num: true, title: 'Spectra whose shift is placed on one site class: the sum of the site columns', text: (i) => en(rowAt(i).localized), key: (i) => rowAt(i).localized, raw: (i) => String(rowAt(i).localized) },
    { id: 'unlocalized', label: 'Unlocalized', num: true, title: 'Spectra with a shift and no site-determining evidence', text: (i) => en(rowAt(i).unlocalized), key: (i) => rowAt(i).unlocalized, raw: (i) => String(rowAt(i).unlocalized) },
    {
      id: 'localized_pct',
      label: 'Localized %',
      num: true,
      title: "Localized spectra as a share of the row's spectra",
      text: (i) => {
        const p = localizedPct(rowAt(i))
        return p == null ? '' : `${p} %`
      },
      key: (i) => localizedPct(rowAt(i)) ?? NaN,
      raw: (i) => String(localizedPct(rowAt(i)) ?? '')
    },
    ...sites.map(
      (c): MatrixColumn => ({
        id: c,
        label: c,
        num: true,
        title: columnTitle(c, mode),
        // An empty cell is no count: blank, so the counts stand out.
        text: (i) => (count(i, c) ? en(count(i, c)) : ''),
        key: (i) => count(i, c),
        cellTitle: (i) => {
          const d = rowAt(i).detail.get(c)
          if (!d) return undefined
          return `${c} at ${rowAt(i).key} Da: ${en(count(i, c))} localized (${d.map((s) => `${s.site} ${en(s.n)}`).join(', ')})`
        },
        heat: (i) => heatOf(count(i, c), top),
        raw: (i) => String(count(i, c))
      })
    )
  ]

  const loc = shown.reduce((n, r) => n + r.localized, 0)
  const unloc = shown.reduce((n, r) => n + r.unlocalized, 0)
  const spectra = shown.reduce((n, r) => n + r.spectra, 0)
  // D. Tabb (1.23.2): the share of the rows shown (Localized at least 1)
  // read as the run's. The run's share first, against every shifted
  // spectrum; the rows shown after it; and why the survey's own count of
  // localized gaps is higher (its unshifted placements, left out here).
  const rowWord = (n: number): string => (families ? plural(n, 'row') : `${en(n)} mass ${n === 1 ? 'shift' : 'shifts'}`)
  const whole = m.rows.length === 0 ? `No mass shift: every row has a gap under ${SHIFT_MIN_DA} Da.` : `${en(m.localized)} of ${en(m.spectra)} shifted spectra (${pctOf(m.localized, m.spectra)} %) are localized.`
  const rowsShown = `${rowWord(ids.length)} with ${en(spectra)} spectra: ${en(loc)} localized (${pctOf(loc, spectra)} %), ${en(unloc)} unlocalized.`
  const below =
    m.unshiftedLocalized > 0 && m.rows.length === 0
      ? ` The survey counts ${plural(m.unshiftedLocalized, 'localized spectrum', 'localized spectra')}, all with a gap under ${SHIFT_MIN_DA} Da (unshifted placements, left out).`
      : m.unshiftedLocalized > 0
        ? ` ${plural(m.unshiftedLocalized, 'more localized spectrum', 'more localized spectra')} with a gap under ${SHIFT_MIN_DA} Da ${m.unshiftedLocalized === 1 ? 'is' : 'are'} left out (unshifted placements), so the survey counts ${en(m.localized + m.unshiftedLocalized)} localized.`
        : ''
  // No shifted row at all: nothing a filter hides (review of #382).
  const summary =
    m.rows.length === 0
      ? `${whole}${below}`
      : ids.length === 0
        ? `${whole} No ${families ? 'row' : 'mass shift'} has that many localized spectra.${below}`
        : ids.length < m.rows.length
          ? `${whole} Shown (Localized at least ${en(min)}): ${rowsShown}${below}`
          : `${rowsShown}${below}`

  async function exportMatrix(): Promise<void> {
    setSaved(null)
    // The rows and cells as shown now, before the save dialog (review round 3, F2).
    const rows = order.current && order.current.length === ids.length ? order.current.slice() : Array.from(ids)
    const head = cols.map((c) => c.id)
    const body = rows.map((i) => cols.map((c) => c.raw(i)))
    const nSites = sites.length
    const dest = await window.fastag.saveFile(`${stripExt(t.path)}${pooled ? '.pooled' : ''}.by_residue.tsv`, ['tsv', 'csv'])
    if (!dest) return
    const format = /\.csv$/i.test(dest) ? 'csv' : /\.tsv$/i.test(dest) ? 'tsv' : null
    if (!format) {
      setSaved({ ok: false, text: `Not written: name the file .tsv or .csv (${dest}).` })
      return
    }
    // A pooled matrix names its tables in a sidecar beside it: <name>.sources.tsv (or .csv).
    const side = pooled ? `${stripExt(dest)}.sources.${format}` : null
    // Never replace: both names checked free before either is written (a
    // sidecar name taken later, or a dangling link the check cannot see, is
    // said below: the matrix stays, with what went wrong).
    if (side) {
      const taken = (await window.fastag.pathStatus([dest, side]).catch(() => [])).find((x) => x.exists)
      if (taken) {
        setSaved({ ok: false, text: `Could not write the matrix: A file with this name exists. Choose another name. (${taken.path})` })
        return
      }
    }
    const text = delimited(head, body, format)
    try {
      await window.fastag.writeSummary(dest, text)
      const written = `${plural(rows.length, 'row')} and ${en(nSites)} site ${nSites === 1 ? 'column' : 'columns'} written to ${dest}, in the order shown`
      if (side && pool && tol) {
        const groups = [pool.own, ...pool.tables.map((x) => x.group)]
        const sources = delimited(
          ['source', 'shift_rows', 'shift_spectra', 'unshifted_rows', 'unshifted_spectra', 'delta_group'],
          m!.parts.map((p, k) => [p.path, String(p.rows), String(p.spectra), String(p.unshiftedRows), String(p.unshiftedSpectra), groups[k] == null ? '-' : String(groups[k])]),
          format
        )
        try {
          await window.fastag.writeSummary(side, sources)
        } catch (e) {
          setSaved({ ok: false, text: `${written}, but its list of pooled tables could not be written to ${side}: ${e instanceof Error ? e.message : String(e)}` })
          return
        }
        setSaved({ ok: true, text: `${written}; the ${plural(paths.length, 'table')} pooled (rows within ${tol.tolerance} Da merged) listed in ${side}.` })
      } else setSaved({ ok: true, text: `${written}.` })
    } catch (e) {
      setSaved({ ok: false, text: `Could not write the matrix: ${e instanceof Error ? e.message : String(e)}` })
    }
  }

  return (
    <>
      {pooled && tol && (
        <p className="caveat pool-sum">
          Pooled:{' '}
          <span className="pool-files" tabIndex={0} title={paths.join('\n')}>
            {plural(paths.length, 'mass-shift table')}
          </span>{' '}
          (hover for the files); rows of different tables within {tol.tolerance} Da of each other are one row ({tol.recorded ? 'the row width of their runs, recorded by an older FASTag' : 'FASTag’s row width: the tables do not record their own'}), their counts summed.
        </p>
      )}
      <p className="caveat">
        Localized spectra only: the <code>residues</code> column of {pooled ? 'each table' : file}, each spectrum counted once on its site; the shading follows the log of the count.
        {m.terminal && !byResidue && ' N-term and C-term hold the terminal-ambiguous sites (N-term|K: the N-terminus or the K side chain).'}{' '}
        {m.unshiftedRows > 0 &&
          `Rows with a gap under ${SHIFT_MIN_DA} Da (unshifted placements) are left out: their site is the residue the placement ends on, not a modification site. `}
        {families && 'The rows of one family are one row: hover its gap for how many rows and which gaps. '}
        Candidates, not identifications.
      </p>
      <div className="dt-filters" role="group" aria-label="Matrix filters">
        <label>
          Localized at least
          <input type="number" min={0} step={1} value={minLoc} onChange={(e) => setMinLoc(e.target.value)} />
        </label>
        <label className="check">
          <input type="checkbox" checked={hideEmpty} onChange={(e) => setHideEmpty(e.target.checked)} /> Hide empty residue columns
        </label>
        {m.terminal && (
          <label className="check" title="Count a terminal-ambiguous site (N-term|K) under its residue (K) instead of under N-term or C-term">
            <input type="checkbox" checked={byResidue} onChange={(e) => setByResidue(e.target.checked)} /> Terminal sites under their residue
          </label>
        )}
        {hasFamily && (
          <label className="check" title="One row per family of the Family column (n × one modification, its isotope variants included), whatever their gaps: one shift spread over several rows (oxidation over 15.98 to 16.03 Da) counts as one. Pooled tables merge by mass first, so a row of a table without the column joins the family at its mass. Rows without a family stay as they are">
            <input type="checkbox" checked={byFamily} onChange={(e) => setByFamily(e.target.checked)} /> Pool rows by family
          </label>
        )}
        <button type="button" className="secondary small" disabled={ids.length === 0 || !!reading} onClick={() => void exportMatrix()}>
          Export matrix…
        </button>
        <button type="button" className="secondary small" disabled={!!reading} title="Pool other runs' mass-shift tables (<run>.delta.tsv) with this one into one matrix" onClick={() => void pickTables()}>
          Add tables…
        </button>
        {batchNew.length > 0 && (
          <button type="button" className="secondary small" disabled={!!reading} title="Pool the mass-shift tables of the batch's finished jobs into one matrix" onClick={() => void addTables(batchNew)}>
            Pool the batch ({plural(batchAll, 'table')})
          </button>
        )}
        {pool && (
          <button type="button" className="secondary small" disabled={!!reading} onClick={() => setPool(null)}>
            This table only
          </button>
        )}
      </div>
      {reading && (
        <p className="hint" role="status">
          Reading mass-shift tables: {en(reading.done)} of {en(reading.of)}…
        </p>
      )}
      {pool && pool.failed.length > 0 && (
        <p className="warn" role="status">
          Not pooled: {pool.failed.slice(0, FAILED_SHOWN).map((f) => `${f.path} (${f.why})`).join('; ')}
          {pool.failed.length > FAILED_SHOWN && `; and ${plural(pool.failed.length - FAILED_SHOWN, 'more file')}`}.
        </p>
      )}
      {funnel && !pooled && <Funnel path={funnel.path} f={funnel.f} />}
      <p className="report-sum" aria-live="polite">
        {summary}
      </p>
      {m.mismatched.length > 0 && (
        <p className="warn" role="status">
          In {en(m.mismatched.length)} {m.mismatched.length === 1 ? 'row' : 'rows'} the sites do not add up to the localized column: {pooled ? 'a file' : 'the file'} may be cut or edited.
        </p>
      )}
      {saved && (
        <p className={saved.ok ? 'hint' : 'warn'} role="status">
          {saved.text}
        </p>
      )}
      <DataTable
        label="Mass shifts by residue"
        className="matrix"
        columns={cols}
        ids={ids}
        total={m.rows.length}
        empty={m.rows.length === 0 ? `No mass shift: every row has a gap under ${SHIFT_MIN_DA} Da.` : 'No mass shift has that many localized spectra: lower Localized at least.'}
        sort={{ column: 'spectra', desc: true }}
        keep={t}
        onOrder={(o) => {
          order.current = o
        }}
      />
      <UnshiftedLine n={m.unshiftedSpectra} />
    </>
  )
}
