// The Glyco tab (GUI-DESIGN S8): the -glyco_out table, one row per
// processed MS2 spectrum with its oxonium ions, the summed oxonium fraction
// and the CLI's flag, and how often each ion occurs among the flagged
// spectra. Oxonium ions are evidence of a glycan, not an identification.

import { useMemo, type JSX } from 'react'
import { useSticky } from './tableStore'
import { baseName, fmt, pct } from '../digestReport'
import { spectrumHint } from '../ResultsTable'
import DataTable, { type Column } from './DataTable'
import { exportName } from './exportRows'
import type { GlycoTable as Glyco } from './tables'
import { useTable } from './useTable'
import { HelpLink } from '../help/HelpLink'
import ReportHeader from './ReportHeader'
import './viewers.css'

export interface GlycoTableProps {
  path: string
  /// How often the table was opened (Reports.gen): a new count reads it again.
  gen?: number
  /// The run's -glyco_min_fraction, when it was sent one.
  minFraction?: number | null
}

export default function GlycoTable({ path, gen, minFraction }: GlycoTableProps): JSX.Element {
  const st = useTable(path, 'glyco', gen)
  if (st.error)
    return (
      <p className="warn" role="alert">
        {st.error}
      </p>
    )
  if (st.missing)
    return (
      <div className="empty-state">
        <h2>No glycopeptide report</h2>
        <p>
          {baseName(path)} is not on disk: the run did not write it, or it was moved. Check Glycopeptide report in
          Outputs &amp; run and run again.
        </p>
      </div>
    )
  if (!st.table) return <p className="muted">Reading {baseName(path)}…</p>
  return <GlycoBody t={st.table} minFraction={minFraction ?? null} />
}

function GlycoBody({ t, minFraction }: { t: Glyco; minFraction: number | null }): JSX.Element {
  const [flaggedOnly, setFlaggedOnly] = useSticky(t, 'flaggedOnly', t.flaggedCount > 0)
  const [ion, setIon] = useSticky(t, 'ion', '')
  const [text, setText] = useSticky(t, 'text', '')
  const rows = useMemo(() => {
    const needle = text.trim().toLowerCase()
    const out = new Uint32Array(t.rows)
    let k = 0
    for (let i = 0; i < t.rows; i++) {
      if (flaggedOnly && !t.flagged[i]) continue
      if (ion && !t.ions[i].includes(ion)) continue
      if (needle && !t.spectrum[i].toLowerCase().includes(needle)) continue
      out[k++] = i
    }
    return out.slice(0, k)
  }, [t, flaggedOnly, ion, text])
  const cols: Column[] = [
    // The scan, as Tags and Triage show it; the native ID is the tooltip.
    { id: 'spectrum', label: 'Spectrum', mono: true, text: (i) => spectrumHint(t.spectrum[i]) || t.spectrum[i], key: (i) => t.spectrum[i], cellTitle: (i) => t.spectrum[i], spectrum: (i) => t.spectrum[i] },
    { id: 'n', label: 'Oxonium ions', num: true, text: (i) => String(t.nOxonium[i]), key: (i) => t.nOxonium[i] },
    { id: 'frac', label: 'Oxonium / base peak', num: true, title: 'Summed oxonium intensity over the base peak (can exceed 1)', text: (i) => (Number.isNaN(t.frac[i]) ? '' : t.frac[i].toFixed(3)), key: (i) => t.frac[i] },
    { id: 'flag', label: 'Flagged', text: (i) => (t.flagged[i] ? 'yes' : '') },
    { id: 'ions', label: 'Ions', mono: true, text: (i) => t.ions[i].join(', ') }
  ]
  const ionCols: Column[] = [
    { id: 'ion', label: 'Ion', mono: true, text: (i) => t.ionCounts[i].ion },
    { id: 'flagged', label: 'Flagged spectra', num: true, text: (i) => fmt(t.ionCounts[i].flagged), key: (i) => t.ionCounts[i].flagged },
    { id: 'share', label: 'Share of flagged', num: true, text: (i) => (t.flaggedCount ? pct(t.ionCounts[i].flagged / t.flaggedCount) : '–'), key: (i) => t.ionCounts[i].flagged },
    { id: 'all', label: 'All spectra', num: true, text: (i) => fmt(t.ionCounts[i].all), key: (i) => t.ionCounts[i].all }
  ]
  const ionIds = useMemo(() => Uint32Array.from(t.ionCounts, (_, i) => i), [t])
  return (
    <div className="glyco-view">
      <ReportHeader title="Glycopeptides: oxonium ions per spectrum" paths={[t.path]} />
      {t.warnings.map((w) => (
        <div className="caveat" key={w}>
          {w}
        </div>
      ))}
      <dl className="headline stats">
        <div className="stat big">
          <dt>Flagged spectra</dt>
          <dd>
            {fmt(t.flaggedCount)} <span className="sub">of {fmt(t.rows)} processed MS2 spectra ({pct(t.rows ? t.flaggedCount / t.rows : null)})</span>
          </dd>
        </div>
        {minFraction != null && (
          <div className="stat">
            <dt>Flag rule (minimum oxonium share)</dt>
            <dd>{fmt(minFraction, 3)}</dd>
          </div>
        )}
      </dl>
      <p className="caveat">Oxonium ions are evidence of a glycan, not an identification of a glycopeptide.</p>
      {/* The Tags table's filter bar: the spectrum first, then the rest. */}
      <div className="rt-bar" role="group" aria-label="Glyco filters">
        <div className="rt-f">
          <label htmlFor="glyco-sp">Spectrum contains</label>
          <input id="glyco-sp" className="wide" type="search" placeholder={spectrumHint(t.spectrum[0])} value={text} onChange={(e) => setText(e.target.value)} />
        </div>
        <div className="rt-f">
          <label htmlFor="glyco-ion">With ion</label>
          <select id="glyco-ion" value={ion} onChange={(e) => setIon(e.target.value)}>
            <option value="">any</option>
            {t.ionCounts.map((c) => (
              <option key={c.ion} value={c.ion}>
                {c.ion}
              </option>
            ))}
          </select>
        </div>
        <div className="rt-f">
          <label className="check-inline">
            <input type="checkbox" checked={flaggedOnly} onChange={(e) => setFlaggedOnly(e.target.checked)} /> Flagged only
          </label>
        </div>
      </div>
      <DataTable label="Glyco spectra" columns={cols} ids={rows} total={t.rows} sort={{ column: 'frac', desc: true }} empty="No spectrum matches these filters." keep={t} exportAs={{ name: exportName(t.path, 'glyco_shown'), protect: [t.path] }} />
      {t.ionCounts.length > 0 && (
        <details className="raw">
          <summary>Oxonium ions among the flagged spectra ({fmt(t.ionCounts.length)} ions)</summary>
          <DataTable label="Oxonium ions" columns={ionCols} ids={ionIds} total={t.ionCounts.length} keep={t} />
        </details>
      )}
    </div>
  )
}
