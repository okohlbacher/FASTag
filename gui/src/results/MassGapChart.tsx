// The mass-gap chart of the Mass gaps & recon tab (GUI-DESIGN S7): spectra
// per gap peak (-delta_out, or the hist rows of -massgap_out, which are the
// same rows) as thin sticks over the precursor - peptide mass, with the
// bundled Unimod deltas marked (results/unimod.ts) and the CLI's explained
// peaks labelled. Dataviz rules: thin marks, a recessive hairline grid, a
// legend for the two layers, a tooltip on hover and on the keyboard's
// active stick, a table view with every value, and theme tokens so dark
// mode is its own (the plot colours are --brand-peaks and --flag).
//
// The zero bin holds most spectra; the y scale is set by the fullest
// shifted bin, so the zero stick is drawn cut at the top with its count.

import { useId, useMemo, useState, type JSX, type KeyboardEvent, type PointerEvent } from 'react'
import { fmt, type GapPeak } from '../digestReport'
import DataTable, { type Column } from './DataTable'
import { exportName } from './exportRows'
import { UnshiftedLine, listedGap } from './unshifted'
import { marksIn, nearestMark, type Mark } from './unimod'

export interface GapBin {
  gap: number
  /// The gap as the CLI printed it.
  key: string
  spectra: number
  /// The interpretations of the bin's spectra (-delta_out), if known.
  interps?: { name: string; n: number }[]
}

export type GapRange = 'central' | 'mods' | 'all'

const RANGE_LABEL: Record<GapRange, string> = {
  mods: '±650 Da',
  central: 'Central 98 %',
  all: 'All gaps'
}

export interface MassGapChartProps {
  bins: GapBin[]
  /// The CLI's peaks with their explanations (-massgap_out), if any.
  peaks?: GapPeak[]
  /// Gaps within this many Da count as one mass (the report's window_da).
  window: number
  /// No mass-gap report gave the window: @p window is assumed (ReconView
  /// ASSUMED_WINDOW), and the caption and tooltip say so.
  windowAssumed?: boolean
  /// The file the bins come from, for the caption.
  source: string
  /// The file the bins come from, by full path (the export's default name).
  sourcePath?: string
}

// The SVG's own coordinates; it scales to the card's width.
const W = 800
const H = 260
const M = { l: 52, r: 16, t: 34, b: 30 }
const PW = W - M.l - M.r
const PH = H - M.t - M.b

const MIN_HIT = 2

// Direct labels: an estimated width per character of .mg-label (11 px,
// tabular figures), the space kept between two labels, and the two rows.
const LABEL_CHAR = 6.2
const LABEL_SEP = 8
const LABEL_ROW_Y = [M.t - 10, M.t - 23]
/// Where a direct label at @p x is drawn: kept inside the plot, anchored at
/// its start or end near an edge.
function labelAt(x: number): { at: number; anchor: 'start' | 'middle' | 'end' } {
  return {
    at: Math.min(W - M.r, Math.max(M.l, x)),
    anchor: x < M.l + 80 ? 'start' : x > W - M.r - 80 ? 'end' : 'middle'
  }
}
/// The x extent of a direct label at @p x, as drawn by labelAt.
function labelSpan(x: number, text: string): [number, number] {
  const w = text.length * LABEL_CHAR
  const { at, anchor } = labelAt(x)
  return anchor === 'start' ? [at, at + w] : anchor === 'end' ? [at - w, at] : [at - w / 2, at + w / 2]
}

const da = (v: number, d = 4): string => (v > 0 ? `+${fmt(v, d)}` : v < 0 ? `−${fmt(-v, d)}` : '0')

/// The modification window (Da either side of 0): common modifications,
/// labels and two of them on one peptide (2 × TMT6plex +458.3, 2 × TMTpro and
/// 2 × iTRAQ 8-plex +608.4); every bundled mark lies inside (owner feedback
/// 2026-12-08, was −150 to +400 Da).
export const MODS_WINDOW_DA = 650

/// The x range of @p range over @p bins: the central 98 % of the spectra
/// (and 0), the modification window, or everything.
export function gapDomain(bins: GapBin[], range: GapRange): [number, number] {
  if (bins.length === 0) return [-1, 1]
  if (range === 'mods') return [-MODS_WINDOW_DA, MODS_WINDOW_DA]
  if (range === 'all') {
    const lo = Math.min(0, bins[0].gap)
    const hi = Math.max(0, bins[bins.length - 1].gap)
    const pad = Math.max(1, (hi - lo) * 0.02)
    return [lo - pad, hi + pad]
  }
  const total = bins.reduce((n, b) => n + b.spectra, 0)
  const q = (p: number): number => {
    let seen = 0
    for (const b of bins) {
      seen += b.spectra
      if (seen >= p * total) return b.gap
    }
    return bins[bins.length - 1].gap
  }
  const lo = Math.min(0, q(0.01))
  const hi = Math.max(0, q(0.99))
  const pad = Math.max(2, (hi - lo) * 0.04)
  return [lo - pad, hi + pad]
}

/// The range the chart opens at: the modification window, unless no gap
/// lies in it (then the central 98 %). The caption counts the gap peaks and
/// spectra outside the range shown, and says to choose All gaps to see them
/// (owner feedback 2026-12-08). Before, one shift outside the window (C-M9)
/// opened every gap: on PXD000001 one placement at −4,778 Da squeezed the
/// TMT6plex peak at +229 Da into a corner.
export function initialRange(bins: GapBin[]): GapRange {
  const [lo, hi] = gapDomain(bins, 'mods')
  return bins.some((b) => b.gap >= lo && b.gap <= hi) ? 'mods' : 'central'
}

/// Clean ticks from 0 to at least @p max (3-5 of them).
export function yTicks(max: number): number[] {
  const raw = max / 4
  const p = 10 ** Math.floor(Math.log10(Math.max(raw, 1e-9)))
  const step = [1, 2, 5, 10].map((m) => m * p).find((s) => s >= raw) ?? p * 10
  const top = Math.max(step, Math.ceil(max / step) * step)
  const out: number[] = []
  for (let v = 0; v <= top + 1e-9; v += step) out.push(Math.round(v))
  return out
}

export function xTicks(lo: number, hi: number): number[] {
  const raw = (hi - lo) / 6
  const p = 10 ** Math.floor(Math.log10(Math.max(raw, 1e-9)))
  const step = [1, 2, 5, 10].map((m) => m * p).find((s) => s >= raw) ?? p * 10
  const out: number[] = []
  for (let v = Math.ceil(lo / step) * step; v <= hi; v += step) out.push(Math.round(v * 1e6) / 1e6)
  return out
}

interface Drawn {
  bin: GapBin
  x: number
  h: number
  cut: boolean
  mark: Mark | null
  peak: GapPeak | null
}

/// The CLI's own name for a bin: its most frequent recon interpretation.
function binName(b: GapBin): string | null {
  // "?" (no interpretation) and "-" name nothing: the mass alone.
  const it = b.interps?.filter((x) => !['?', '-', ''].includes(x.name.trim())).sort((x, y) => y.n - x.n)[0]
  return it ? it.name : null
}

export default function MassGapChart({ bins, peaks = [], window, windowAssumed = false, source, sourcePath }: MassGapChartProps): JSX.Element {
  // The modification window first, where the bundled deltas lie
  // (initialRange); the caption counts what lies outside.
  const [range, setRange] = useState<GapRange>(() => initialRange(bins))
  const [view, setView] = useState<'chart' | 'table'>('chart')
  // Only the marks near a gap peak by default: every bundled delta (all lie
  // within ±400 Da, inside the ±650 Da window) would swamp a run's few bars.
  const [allMarks, setAllMarks] = useState(false)
  const [active, setActive] = useState<number | null>(null)
  const [hover, setHover] = useState<number | null>(null)
  const id = useId()

  const sorted = useMemo(() => [...bins].sort((a, b) => a.gap - b.gap), [bins])
  const [lo, hi] = useMemo(() => gapDomain(sorted, range), [sorted, range])
  const x = (v: number): number => M.l + ((v - lo) / (hi - lo)) * PW
  const shiftedAt = 2 * window
  const inRange = useMemo(() => sorted.filter((b) => b.gap >= lo && b.gap <= hi), [sorted, lo, hi])
  const outside = sorted.length - inRange.length
  const outsideSpectra = sorted.reduce((n, b) => n + (b.gap < lo || b.gap > hi ? b.spectra : 0), 0)
  const shifted = inRange.filter((b) => Math.abs(b.gap) > shiftedAt)
  const yMax = Math.max(1, ...(shifted.length ? shifted : inRange).map((b) => b.spectra))
  const ticks = yTicks(yMax)
  const yTop = ticks[ticks.length - 1]
  const y = (v: number): number => M.t + PH - (Math.min(v, yTop) / yTop) * PH

  // A CLI peak spans the gap rows within the window around it.
  const peakOf = (b: GapBin): GapPeak | null =>
    peaks.find((p) => p.delta != null && Math.abs(p.delta - b.gap) <= window + 1e-9) ?? null
  const drawn: Drawn[] = inRange.map((b) => ({
    bin: b,
    x: x(b.gap),
    h: b.spectra,
    cut: b.spectra > yTop,
    mark: nearestMark(b.gap, window),
    peak: peakOf(b)
  }))
  // A mark is drawn full when a gap peak of at least MIN_HIT spectra (the
  // CLI's min_bin default) lies within the window; single spectra do not.
  const hit = new Set(drawn.flatMap((d) => (d.mark && d.bin.spectra >= MIN_HIT ? [d.mark.name] : [])))
  const marks = allMarks ? marksIn(lo, hi) : marksIn(lo, hi).filter((m) => hit.has(m.name))

  // Direct labels, sparingly: the CLI's explained peaks, then the fullest
  // shifted bins that sit on a mark; at most 4, in two rows. A label goes in
  // the lower row when it clears the labels there, else in the upper; one
  // within 1 Da of a label placed names the same mass and is left out. At
  // ±650 Da, TMT6plex (+229.163) and 2 × TMT6plex (+458.326) lie 129 units
  // apart, too close for one row (owner feedback 2026-12-08).
  const labels: { x: number; mass: number; text: string; row: number; span: [number, number] }[] = []
  const candidates = [
    ...peaks
      .filter((p) => p.delta != null && p.delta >= lo && p.delta <= hi && p.explainedBy !== 'none')
      .map((p) => ({ x: x(p.delta!), mass: p.delta!, text: `${da(p.delta!, 3)} ${p.explainedBy}` })),
    // A bin is named from the CLI's own assignment (its recon interpretations);
    // a bundled delta names it only when the window is the CLI's (a mass-gap
    // report); with an assumed window the label is the mass alone.
    ...drawn
      .filter((d) => (d.mark || binName(d.bin)) && d.h >= MIN_HIT && Math.abs(d.bin.gap) > shiftedAt)
      .sort((a, b) => b.h - a.h)
      .map((d) => {
        const name = binName(d.bin) ?? (windowAssumed ? null : d.mark!.name)
        return { x: d.x, mass: d.bin.gap, text: name ? `${da(d.bin.gap, 3)} ${name}` : da(d.bin.gap, 3) }
      })
  ]
  for (const c of candidates) {
    if (labels.length >= 4) break
    if (labels.some((l) => Math.abs(l.mass - c.mass) < 1)) continue
    const span = labelSpan(c.x, c.text)
    const row = [0, 1].find((r) => labels.every((l) => l.row !== r || span[1] + LABEL_SEP <= l.span[0] || span[0] - LABEL_SEP >= l.span[1]))
    if (row === undefined) continue
    labels.push({ ...c, row, span })
  }

  const shown = active ?? hover
  const cur = shown != null ? drawn[shown] : null

  function describe(d: Drawn): string {
    const parts = [`${da(d.bin.gap)} Da: ${fmt(d.bin.spectra)} spectra`]
    if (d.peak) parts.push(`peak ${d.peak.index}${d.peak.explainedBy !== 'none' ? `, explained by ${d.peak.explainedBy}` : ', not explained'}`)
    if (d.mark)
      parts.push(
        windowAssumed
          ? `nearest known mass ${d.mark.name} (${da(d.mark.mass)} Da, ±${fmt(window, 1)} Da assumed; not FASTag's assignment)`
          : `near ${d.mark.name} (${da(d.mark.mass)} Da, ${fmt(Math.abs(d.bin.gap - d.mark.mass) * 1000, 1)} mDa off)`
      )
    if (d.bin.interps?.length) parts.push(`placements: ${d.bin.interps.map((i) => `${i.name} ${fmt(i.n)}`).join(', ')}`)
    return parts.join('; ')
  }

  function onKey(e: KeyboardEvent<HTMLDivElement>): void {
    if (drawn.length === 0) return
    const n = drawn.length
    const cur = active ?? -1
    const to =
      e.key === 'ArrowRight' ? Math.min(n - 1, cur + 1)
      : e.key === 'ArrowLeft' ? Math.max(0, cur < 0 ? 0 : cur - 1)
      : e.key === 'PageDown' ? Math.min(n - 1, cur + 10)
      : e.key === 'PageUp' ? Math.max(0, cur - 10)
      : e.key === 'Home' ? 0
      : e.key === 'End' ? n - 1
      : e.key === 'Escape' ? null
      : undefined
    if (to === undefined) return
    e.preventDefault()
    setActive(to)
  }

  function onPointer(e: PointerEvent<SVGSVGElement>): void {
    const svg = e.currentTarget
    const r = svg.getBoundingClientRect()
    if (r.width === 0) return
    const px = ((e.clientX - r.left) / r.width) * W
    let best = -1
    let bestD = 8
    drawn.forEach((d, i) => {
      const dd = Math.abs(d.x - px)
      if (dd < bestD) {
        best = i
        bestD = dd
      }
    })
    setHover(best >= 0 ? best : null)
  }

  const zero = drawn.find((d) => Math.abs(d.bin.gap) <= shiftedAt && d.cut)
  const summary =
    `${fmt(sorted.reduce((n, b) => n + b.spectra, 0))} placed ${sorted.reduce((n, b) => n + b.spectra, 0) === 1 ? 'spectrum' : 'spectra'} in ${fmt(sorted.length)} gap ${sorted.length === 1 ? 'peak' : 'peaks'}; ` +
    `shown ${da(lo, 0)} to ${da(hi, 0)} Da` +
    (zero ? `; the zero bin (${fmt(zero.bin.spectra)}) is cut at ${fmt(yTop)}` : '') +
    (outside
      ? `; ${fmt(outside)} gap ${outside === 1 ? 'peak' : 'peaks'} (${fmt(outsideSpectra)} ${outsideSpectra === 1 ? 'spectrum' : 'spectra'}) ${outside === 1 ? 'lies' : 'lie'} outside this range: choose All gaps to see ${outside === 1 ? 'it' : 'them'}`
      : '')

  const tableCols: Column[] = [
    { id: 'gap', label: 'Gap (Da)', num: true, text: (i) => sorted[i].key, key: (i) => sorted[i].gap },
    { id: 'spectra', label: 'Spectra', num: true, text: (i) => fmt(sorted[i].spectra), key: (i) => sorted[i].spectra },
    {
      id: 'mark',
      label: 'Unimod delta within window',
      text: (i) => {
        const m = nearestMark(sorted[i].gap, window)
        return m ? `${m.name} (${m.site})` : ''
      }
    },
    {
      id: 'off',
      label: 'Off by (mDa)',
      num: true,
      text: (i) => {
        const m = nearestMark(sorted[i].gap, window)
        return m ? fmt((sorted[i].gap - m.mass) * 1000, 1) : ''
      },
      key: (i) => {
        const m = nearestMark(sorted[i].gap, window)
        return m ? Math.abs(sorted[i].gap - m.mass) : NaN
      }
    },
    {
      id: 'peak',
      label: 'Mass-gap report peak',
      text: (i) => {
        const p = peakOf(sorted[i])
        return p ? `${p.index}: ${p.explainedBy}` : ''
      }
    },
    { id: 'interps', label: 'Placement interpretations', text: (i) => (sorted[i].interps ?? []).map((x) => `${x.name} ${x.n}`).join(', ') }
  ]
  // The Bins table lists the shifts: a bin under SHIFT_MIN_DA is not listed
  // (unshifted.tsx); the chart still draws it, cut, as the reference.
  const { listedIds, unshiftedSpectra } = useMemo(() => {
    const ids: number[] = []
    let none = 0
    sorted.forEach((b, i) => {
      if (listedGap(b.gap)) ids.push(i)
      else none += b.spectra
    })
    return { listedIds: Uint32Array.from(ids), unshiftedSpectra: none }
  }, [sorted])

  return (
    <figure className="mg-chart" aria-labelledby={`${id}-cap`}>
      <figcaption id={`${id}-cap`}>
        Spectra placed in a database peptide, by precursor − peptide mass (Da) <span className="muted">· {source}</span>
        {windowAssumed && <span className="muted"> · window assumed {fmt(window, 1)} Da (no mass-gap report)</span>}
      </figcaption>
      <div className="mg-controls">
        <div className="seg" role="group" aria-label="View">
          {(['chart', 'table'] as const).map((v) => (
            <button key={v} type="button" aria-pressed={view === v} onClick={() => setView(v)}>
              {v === 'chart' ? 'Chart' : 'Bins'}
            </button>
          ))}
        </div>
        {view === 'chart' && (
          <>
            <div className="seg" role="group" aria-label="Gap range">
              {(Object.keys(RANGE_LABEL) as GapRange[]).map((r) => (
                <button
                  key={r}
                  type="button"
                  aria-pressed={range === r}
                  onClick={() => {
                    setRange(r)
                    setActive(null)
                  }}
                >
                  {RANGE_LABEL[r]}
                </button>
              ))}
            </div>
            <label className="mg-toggle">
              <input type="checkbox" checked={allMarks} onChange={(e) => setAllMarks(e.target.checked)} /> All Unimod marks
            </label>
          </>
        )}
      </div>
      {view === 'table' ? (
        <>
          <DataTable
            label="Gap peaks"
            columns={tableCols}
            ids={listedIds}
            total={listedIds.length}
            sort={{ column: 'spectra', desc: true }}
            exportAs={sourcePath ? { name: exportName(sourcePath, 'gap_bins_shown') } : null}
          />
          <UnshiftedLine n={unshiftedSpectra} />
        </>
      ) : (
        <>
          <ul className="mg-legend" aria-label="Legend">
            <li>
              <span className="key stick" aria-hidden="true" /> Spectra per gap peak
            </li>
            <li>
              <span className="key mark" aria-hidden="true" /> Unimod delta at a gap peak ({fmt(marks.filter((m) => hit.has(m.name)).length)})
            </li>
            {allMarks && (
              <li>
                <span className="key mark faint" aria-hidden="true" /> Other Unimod delta ({fmt(marks.filter((m) => !hit.has(m.name)).length)})
              </li>
            )}
          </ul>
          <div
            className="mg-plot"
            tabIndex={0}
            role="group"
            aria-label={`Mass-gap chart: ${summary}. Arrow keys step through the gap peaks.`}
            onKeyDown={onKey}
            onBlur={() => setActive(null)}
          >
            <svg
              viewBox={`0 0 ${W} ${H}`}
              role="presentation"
              onPointerMove={onPointer}
              onPointerLeave={() => setHover(null)}
            >
              {/* Recessive hairline grid and axes. */}
              {ticks.map((t) => (
                <g key={`y${t}`} className="mg-grid">
                  <line x1={M.l} x2={W - M.r} y1={y(t)} y2={y(t)} />
                  <text x={M.l - 6} y={y(t)} dy="0.32em" textAnchor="end">
                    {fmt(t)}
                  </text>
                </g>
              ))}
              {xTicks(lo, hi).map((t) => (
                <text key={`x${t}`} className="mg-axis" x={x(t)} y={H - M.b + 16} textAnchor="middle">
                  {da(t, 0)}
                </text>
              ))}
              <line className="mg-base" x1={M.l} x2={W - M.r} y1={M.t + PH} y2={M.t + PH} />
              {marks.map((m) => (
                <line
                  key={m.name}
                  // A mark with a gap peak within the window is drawn full; the others recede.
                  className={`mg-mark ${m.kind}${hit.has(m.name) ? ' hit' : ''}`}
                  x1={x(m.mass)}
                  x2={x(m.mass)}
                  y1={M.t}
                  y2={M.t + PH}
                >
                  <title>{`${m.name} (${m.site}) ${da(m.mass)} Da`}</title>
                </line>
              ))}
              {drawn.map((d, i) => (
                <line
                  key={d.bin.key + '#' + i}
                  className={`mg-stick${i === shown ? ' on' : ''}${d.cut ? ' cut' : ''}`}
                  x1={d.x}
                  x2={d.x}
                  y1={M.t + PH}
                  y2={y(d.h)}
                />
              ))}
              {drawn
                .filter((d) => d.cut)
                .map((d) => (
                  <text key={`cut${d.bin.key}`} className="mg-cut" x={d.x + 4} y={M.t + 10}>
                    ⫽ {fmt(d.bin.spectra)}
                  </text>
                ))}
              {labels.map((l) => (
                <text key={`l${l.x}`} className="mg-label" x={labelAt(l.x).at} y={LABEL_ROW_Y[l.row]} textAnchor={labelAt(l.x).anchor} data-row={l.row}>
                  {l.text}
                </text>
              ))}
            </svg>
            {cur && (
              <div
                className="mg-tip"
                role="tooltip"
                style={{ left: `${(cur.x / W) * 100}%`, top: `${(y(cur.h) / H) * 100}%` }}
              >
                <strong>{fmt(cur.bin.spectra)} spectra</strong>
                <span>at {da(cur.bin.gap)} Da</span>
                {cur.peak && <span>Mass-gap report peak {cur.peak.index}: {cur.peak.explainedBy}</span>}
                {cur.mark ? (
                  <span>
                    {cur.mark.name} ({cur.mark.site}), {fmt(Math.abs(cur.bin.gap - cur.mark.mass) * 1000, 1)} mDa off
                  </span>
                ) : (
                  <span className="muted">no bundled delta within {fmt(window, 3)} Da</span>
                )}
                {windowAssumed && <span className="muted">window assumed {fmt(window, 1)} Da (no mass-gap report)</span>}
                {cur.bin.interps && cur.bin.interps.length > 0 && (
                  <span className="muted">placements: {cur.bin.interps.map((i) => `${i.name} ${fmt(i.n)}`).join(', ')}</span>
                )}
              </div>
            )}
          </div>
          <p className="sr-only" aria-live="polite">
            {active != null && drawn[active] ? describe(drawn[active]) : ''}
          </p>
          <p className="footnote">
            {summary}. A mark is a hypothesis, not an identification: localization is region-level and nothing here is
            FDR-controlled.
          </p>
        </>
      )}
    </figure>
  )
}
