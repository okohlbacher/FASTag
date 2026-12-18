// The mass-gap chart of the Mass gaps & recon tab (GUI-DESIGN S7): spectra
// per gap peak (-delta_out, or the hist rows of -massgap_out, which are the
// same rows) as thin sticks over the precursor - peptide mass, with the
// bundled Unimod deltas marked (results/unimod.ts) and the CLI's explained
// peaks labelled. Dataviz rules: thin marks, a recessive hairline grid, a
// legend for every layer drawn, a tooltip on hover and on the keyboard's
// active stick, a table view with every value, and theme tokens so dark
// mode is its own (the plot colours are --brand-peaks and --flag).
//
// The zero bin holds most spectra; the y scale is set by the fullest
// shifted bin (a gap of SHIFT_MIN_DA or more, as the tables list them), so
// the zero stick is drawn cut at the top with its count.
//
// D. Tabb's report on 1.23.2 (2026-12-16): the marks are drawn over the
// sticks, so a mark at a tall or cut stick shows; the legend keys every
// line style; a pointer or the keyboard picks the tallest row within 3 px
// (at ±650 Da dozens of rows share a pixel), a shift before the zero bin; a
// row is labelled with the CLI's best name, never from a minority reading;
// and the x axis zooms: drag across the plot, the zoom buttons, + and − on
// the focused plot, or the range bar under it, whose arrow keys pan. The
// Bins table lists the gaps of the zoom.

import { useEffect, useId, useMemo, useRef, useState, type JSX, type KeyboardEvent, type PointerEvent } from 'react'
import { fmt, type GapPeak } from '../digestReport'
import DataTable, { type Column } from './DataTable'
import { exportName } from './exportRows'
import { SHIFT_MIN_DA } from './overview'
import { BEST_NAME_TITLE, NEAREST_MASS_LABEL, SHIFT_SOURCE, nearestMassTitle } from './shiftName'
import { UnshiftedLine, listedGap } from './unshifted'
import { markLabel, markNames, marksIn, nearestMark, type Mark } from './unimod'

export interface GapBin {
  gap: number
  /// The gap as the CLI printed it.
  key: string
  spectra: number
  /// The interpretations of the bin's spectra (-delta_out), if known.
  interps?: { name: string; n: number }[]
  /// The CLI's best name of the row (shiftName.ts tableShiftNames), when the
  /// table has the survey columns.
  best?: string
  /// The row's localized spectra and their sites (the residues column), when
  /// the table has them.
  localized?: number
  sites?: string
}

export type GapRange = 'central' | 'mods' | 'all'

const RANGE_LABEL: Record<GapRange, string> = {
  mods: '±650 Da',
  central: 'Central 98 %',
  all: 'All gaps'
}

/// Where the gap window came from (ReconView): the run's mass-gap report,
/// the CLI's window for the run's fragment tolerance unit, or assumed.
export type WindowFrom = 'report' | 'run' | 'assumed'

export interface MassGapChartProps {
  bins: GapBin[]
  /// The CLI's peaks with their explanations (-massgap_out), if any.
  peaks?: GapPeak[]
  /// Gaps within this many Da count as one mass (the report's window_da).
  window: number
  /// Where @p window came from; the caption and tooltip say so when it is
  /// not the report's. Default: the report's.
  windowFrom?: WindowFrom
  /// The run's fragment tolerance unit, when @p windowFrom is 'run'.
  toleranceUnit?: 'ppm' | 'Da' | null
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

/// The zoom to small shifts (deamidation, oxidation, methylation, isotope
/// errors, missed-cleavage residues stay outside): −25 to +25 Da.
export const SMALL_SHIFTS_DA = 25

/// The weighted quantiles @p p of @p bins (sorted by gap), by spectra.
function quantile(bins: GapBin[], p: number): number {
  const total = bins.reduce((n, b) => n + b.spectra, 0)
  let seen = 0
  for (const b of bins) {
    seen += b.spectra
    if (seen >= p * total) return b.gap
  }
  return bins[bins.length - 1].gap
}

/// What Central 98 % is taken over (@p bins sorted by gap): the shifted
/// spectra (a gap of SHIFT_MIN_DA or more; the zero bin would pull it to 0)
/// within the modification window ('mods'); when no shift lies there, every
/// shifted spectrum ('shifted', and then it can be wider than ±650 Da); with
/// no shift at all, every spectrum ('all').
export function centralPool(bins: GapBin[]): { pool: GapBin[]; from: 'mods' | 'shifted' | 'all' } {
  const shifted = bins.filter((b) => Math.abs(b.gap) >= SHIFT_MIN_DA)
  const inMods = shifted.filter((b) => Math.abs(b.gap) <= MODS_WINDOW_DA)
  return inMods.length ? { pool: inMods, from: 'mods' } : shifted.length ? { pool: shifted, from: 'shifted' } : { pool: bins, from: 'all' }
}

/// The x range of @p range over @p bins (sorted by gap): the modification
/// window, every gap, or the central 98 % of centralPool: of the shifted
/// spectra within the modification window, so then it is never wider than
/// ±650 Da; of every shifted spectrum only when none lies there (then ±650
/// Da shows no shift, and the chart opens on it). 0 is always in it.
export function gapDomain(bins: GapBin[], range: GapRange): [number, number] {
  if (bins.length === 0) return [-1, 1]
  if (range === 'mods') return [-MODS_WINDOW_DA, MODS_WINDOW_DA]
  if (range === 'all') {
    const lo = Math.min(0, bins[0].gap)
    const hi = Math.max(0, bins[bins.length - 1].gap)
    const pad = Math.max(1, (hi - lo) * 0.02)
    return [lo - pad, hi + pad]
  }
  const { pool, from } = centralPool(bins)
  const lo = Math.min(0, quantile(pool, 0.01))
  const hi = Math.max(0, quantile(pool, 0.99))
  const pad = Math.max(2, (hi - lo) * 0.04)
  const out: [number, number] = [lo - pad, hi + pad]
  return from === 'mods' ? [Math.max(-MODS_WINDOW_DA, out[0]), Math.min(MODS_WINDOW_DA, out[1])] : out
}

/// The title of the Central 98 % button over @p bins: what it is taken
/// over, the fallback included.
export function centralTitle(bins: GapBin[]): string {
  const { from } = centralPool(bins)
  const shift = `a gap of ${SHIFT_MIN_DA} Da or more`
  return from === 'mods'
    ? `The central 98 % of the shifted spectra (${shift}) within ±${MODS_WINDOW_DA} Da`
    : from === 'shifted'
      ? `The central 98 % of the shifted spectra (${shift}): none lies within ±${MODS_WINDOW_DA} Da, so it is taken over all of them and can be wider`
      : `The central 98 % of the spectra: none has ${shift}`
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

/// The x tick step over @p lo to @p hi (about 6 ticks, 1, 2 or 5 × 10^k).
function xStep(lo: number, hi: number): number {
  const raw = (hi - lo) / 6
  const p = 10 ** Math.floor(Math.log10(Math.max(raw, 1e-9)))
  return [1, 2, 5, 10].map((m) => m * p).find((s) => s >= raw) ?? p * 10
}

export function xTicks(lo: number, hi: number): number[] {
  const step = xStep(lo, hi)
  const out: number[] = []
  for (let v = Math.ceil(lo / step) * step; v <= hi; v += step) out.push(Math.round(v * 1e6) / 1e6)
  return out
}

/// The decimals an x tick over @p lo to @p hi needs: none at a step of 1 Da
/// or more, so a zoom to 0.5 Da steps does not print +1 for +0.5.
export function tickDecimals(lo: number, hi: number): number {
  return Math.max(0, -Math.floor(Math.log10(xStep(lo, hi)) + 1e-9))
}

/// A range in words, with the decimals its width needs: "−25 to +25 Da".
export function rangeText(lo: number, hi: number): string {
  const span = hi - lo
  const d = span >= 100 ? 0 : span >= 10 ? 1 : span >= 1 ? 2 : 3
  return `${da(lo, d)} to ${da(hi, d)} Da`
}

// The zoom (pure, so the tests read it without a DOM).

/// The narrowest zoom (Da): a few of the CLI's 0.004 Da rows.
export const MIN_SPAN_DA = 0.05
/// The zoom factor of one step (+ or −, the buttons).
export const ZOOM_STEP = 2
/// An arrow key pans this share of the range shown; Page Up/Down all of it.
export const PAN_STEP = 0.1

/// @p d moved into @p ext, its width kept (at most ext's, at least MIN_SPAN_DA).
export function fitDomain(d: [number, number], ext: [number, number]): [number, number] {
  const span = Math.min(ext[1] - ext[0], Math.max(MIN_SPAN_DA, d[1] - d[0]))
  const mid = (d[0] + d[1]) / 2
  let lo = mid - span / 2
  lo = Math.min(Math.max(lo, ext[0]), ext[1] - span)
  return [lo, lo + span]
}

/// @p d zoomed by @p factor (< 1 in, > 1 out) about @p at (default its
/// middle), which stays where it is on the axis; kept in @p ext.
export function zoomBy(d: [number, number], factor: number, ext: [number, number], at = (d[0] + d[1]) / 2): [number, number] {
  const span = d[1] - d[0]
  const next = Math.min(ext[1] - ext[0], Math.max(MIN_SPAN_DA, span * factor))
  const k = span > 0 ? (at - d[0]) / span : 0.5
  const lo = at - k * next
  const lo2 = Math.min(Math.max(lo, ext[0]), ext[1] - next)
  return [lo2, lo2 + next]
}

/// @p d moved by @p shift Da, its width kept; kept in @p ext.
export function panBy(d: [number, number], shift: number, ext: [number, number]): [number, number] {
  const span = d[1] - d[0]
  const lo = Math.min(Math.max(d[0] + shift, ext[0]), ext[1] - span)
  return [lo, lo + span]
}

// Picking a stick.

/// A pointer or the keyboard picks the tallest row within this many screen
/// pixels (a shift before the unshifted rows).
export const PICK_PX = 3
/// With none that close, the nearest within this many (a lone thin stick).
const NEAR_PX = 8

/// Whether row @p i goes before row @p j in a pick: a shift (@p shifted;
/// all rows count as shifts without it) before an unshifted row, then the
/// more spectra. At ±650 Da the cut zero bin (973 spectra on D. Tabb's run)
/// shares 3 pixels with deamidation (+0.985 Da, 150), the tallest shift: the
/// zero bin is the reference, labelled with its count, and the shift is what
/// a reader looks for.
function before(spectra: readonly number[], shifted: readonly boolean[] | undefined, i: number, j: number): boolean {
  const si = shifted?.[i] ?? true
  const sj = shifted?.[j] ?? true
  return si !== sj ? si : spectra[i] > spectra[j]
}

/// The rows a pointer at @p px picks (positions @p xs, counts @p spectra,
/// both in drawing order; @p shifted, which are shifts): those within @p tol,
/// shown by the tallest shift among them, else the tallest (nearer on a
/// tie); else the nearest within @p near alone; null: none.
export function pickAt(
  xs: readonly number[],
  spectra: readonly number[],
  px: number,
  { tol = PICK_PX, near = NEAR_PX, shifted }: { tol?: number; near?: number; shifted?: readonly boolean[] } = {}
): { top: number; rows: number[] } | null {
  const rows: number[] = []
  let top = -1
  xs.forEach((x, i) => {
    if (Math.abs(x - px) > tol) return
    rows.push(i)
    if (top < 0 || before(spectra, shifted, i, top) || (!before(spectra, shifted, top, i) && Math.abs(x - px) < Math.abs(xs[top] - px))) top = i
  })
  if (top >= 0) return { top, rows }
  let best = -1
  xs.forEach((x, i) => {
    if (Math.abs(x - px) < near && (best < 0 || Math.abs(x - px) < Math.abs(xs[best] - px))) best = i
  })
  return best >= 0 ? { top: best, rows: [best] } : null
}

/// The keyboard's stops: the rows (in x order) grouped from left to right,
/// each group the rows within @p width (SVG units; the chart passes 3 screen
/// pixels) of its first, shown as pickAt shows a group (the first on a tie).
/// Arrow keys step from group to group.
export function columnsOf(
  xs: readonly number[],
  spectra: readonly number[],
  { width = PICK_PX, shifted }: { width?: number; shifted?: readonly boolean[] } = {}
): { top: number; rows: number[] }[] {
  const out: { top: number; rows: number[] }[] = []
  let i = 0
  while (i < xs.length) {
    const rows: number[] = []
    let top = i
    for (let j = i; j < xs.length && xs[j] - xs[i] <= width; j++) {
      rows.push(j)
      if (before(spectra, shifted, j, top)) top = j
    }
    out.push({ top, rows })
    i += rows.length
  }
  return out
}

/// What a group of rows under the pointer or a keyboard stop says beside
/// its row: how many rows share the spot and their spectra; when the row
/// shown is a shift beside unshifted rows, how many spectra those hold.
export function groupText(g: { rows: number; spectra: number; unshifted: number }): string {
  return g.unshifted > 0
    ? `the tallest shifted row of ${fmt(g.rows)} rows here (${fmt(g.spectra)} spectra, ${fmt(g.unshifted)} of them unshifted)`
    : `the tallest of ${fmt(g.rows)} rows here (${fmt(g.spectra)} spectra)`
}

interface Drawn {
  bin: GapBin
  x: number
  h: number
  cut: boolean
  mark: Mark | null
  peak: GapPeak | null
}

/// The name a row is labelled with: the CLI's best name (the survey
/// columns), else a recon interpretation that most of its spectra share
/// ("?" and "-" name nothing); null: none. A minority reading never names
/// a row: on a survey without variable modifications the oxidation row of
/// PXD045734 S4_93 read "sub:A->S" from 8 of its 67 spectra.
export function binName(b: GapBin): string | null {
  if (b.best && b.best.trim() !== '') return b.best.trim()
  const it = b.interps?.filter((x) => !['?', '-', ''].includes(x.name.trim())).sort((x, y) => y.n - x.n)[0]
  return it && 2 * it.n > b.spectra ? it.name.trim() : null
}

/// The direct labels of the cut sticks ("⫽ 973"), from left to right: one
/// that would overprint the label before it goes in the next line down
/// (at most 3 lines), and then names its gap too ("⫽ 150 at +0.985").
export function cutLabels(cuts: readonly { x: number; gap: number; spectra: number }[]): { x: number; line: number; text: string; anchor: 'start' | 'end' }[] {
  const out: { x: number; line: number; text: string; anchor: 'start' | 'end' }[] = []
  const spans: [number, number][] = []
  const sorted = [...cuts].sort((a, b) => a.x - b.x)
  sorted.forEach((c, k) => {
    const crowded = sorted.some((o, j) => j !== k && Math.abs(o.x - c.x) < 60)
    const text = crowded ? `⫽ ${fmt(c.spectra)} at ${da(c.gap, 3)}` : `⫽ ${fmt(c.spectra)}`
    const w = text.length * LABEL_CHAR
    const end = c.x + 4 + w > W - M.r
    const span: [number, number] = end ? [c.x - 4 - w, c.x - 4] : [c.x + 4, c.x + 4 + w]
    const line = [0, 1, 2].find((l) => out.every((o, j) => o.line !== l || span[0] >= spans[j][1] + LABEL_SEP / 2 || span[1] <= spans[j][0] - LABEL_SEP / 2))
    if (line === undefined) return
    out.push({ x: end ? c.x - 4 : c.x + 4, line, text, anchor: end ? 'end' : 'start' })
    spans.push(span)
  })
  return out
}

/// The CLI's peak of gap @p gap: the gap rows within @p window around it.
function peakNear(peaks: readonly GapPeak[], window: number, gap: number): GapPeak | null {
  return peaks.find((p) => p.delta != null && Math.abs(p.delta - gap) <= window + 1e-9) ?? null
}

/// The sites of a row for a tooltip: the first @p n, then how many more.
function sitesText(s: string, n = 6): string {
  const all = s.split(',').map((x) => x.trim()).filter((x) => x !== '')
  return all.length > n ? `${all.slice(0, n).join(', ')} and ${all.length - n} more` : all.join(', ')
}

export default function MassGapChart({ bins, peaks = [], window, windowFrom = 'report', toleranceUnit = null, source, sourcePath }: MassGapChartProps): JSX.Element {
  const windowAssumed = windowFrom === 'assumed'
  // The modification window first, where the bundled deltas lie
  // (initialRange); the caption counts what lies outside.
  const [range, setRange] = useState<GapRange>(() => initialRange(bins))
  // The zoom (drag, buttons, keys), over the range; null: the range alone.
  // It is the Bins table's gap filter too, so it stays while the view
  // switches between Chart and Bins.
  const [zoom, setZoom] = useState<[number, number] | null>(null)
  const [view, setView] = useState<'chart' | 'table'>('chart')
  // Only the marks near a gap peak by default: every bundled delta (all lie
  // within ±400 Da, inside the ±650 Da window) would swamp a run's few bars.
  const [allMarks, setAllMarks] = useState(false)
  // The keyboard's stop (columnsOf), and the rows under the pointer.
  const [active, setActive] = useState<number | null>(null)
  const [hover, setHover] = useState<{ top: number; rows: number[] } | null>(null)
  // A drag across the plot (SVG x), until the button is released: brush is
  // what is drawn; dragFrom, where it started, is what the handlers read.
  // React renders a pointermove's update in a task of its own, so a release
  // can come before the last moves are drawn (WebKit on Linux, 2026-12-17):
  // the zoom takes its end from the release, not from the brush.
  const [brush, setBrush] = useState<{ from: number; to: number } | null>(null)
  const dragFrom = useRef<number | null>(null)
  // What the last range change was, for screen readers; n renews the node,
  // so the same words said again are announced again.
  const [said, setSaid] = useState<{ text: string; n: number }>({ text: '', n: 0 })
  const say = (text: string): void => setSaid((s) => ({ text, n: s.n + 1 }))
  // A zoom from the keyboard keeps its stop: the gap of the row it was on.
  const [keep, setKeep] = useState<number | null>(null)
  // One screen pixel in SVG units, so a keyboard stop is 3 screen pixels
  // wide as the pointer's pick is (1 until the SVG is measured).
  const svgRef = useRef<SVGSVGElement>(null)
  const unitRef = useRef(1)
  const [unit, setUnit] = useState(1)
  const id = useId()

  const sorted = useMemo(() => [...bins].sort((a, b) => a.gap - b.gap), [bins])
  const extent = useMemo(() => gapDomain(sorted, 'all'), [sorted])
  const base = useMemo(() => gapDomain(sorted, range), [sorted, range])
  // The zoom as set: the drag, the keys and the buttons keep it within the
  // whole below; a range typed in Bins is taken as typed, even past the
  // gaps, so Bins lists exactly the rows asked for.
  const [lo, hi] = zoom ?? base
  // Where the zoom and the range bar can go: every gap and the range chosen
  // (±650 Da is wider than every gap of a small run), and the range shown.
  const whole: [number, number] = [Math.min(extent[0], base[0], lo), Math.max(extent[1], base[1], hi)]
  const x = (v: number): number => M.l + ((v - lo) / (hi - lo)) * PW
  const daAt = (px: number): number => lo + ((px - M.l) / PW) * (hi - lo)
  const inRange = useMemo(() => sorted.filter((b) => b.gap >= lo && b.gap <= hi), [sorted, lo, hi])
  const outside = sorted.length - inRange.length
  const outsideSpectra = sorted.reduce((n, b) => n + (b.gap < lo || b.gap > hi ? b.spectra : 0), 0)
  // The y scale: the shifts the tables list, as the cut is the same.
  const shifted = inRange.filter((b) => Math.abs(b.gap) >= SHIFT_MIN_DA)
  const yMax = Math.max(1, ...(shifted.length ? shifted : inRange).map((b) => b.spectra))
  const ticks = yTicks(yMax)
  const yTop = ticks[ticks.length - 1]
  const y = (v: number): number => M.t + PH - (Math.min(v, yTop) / yTop) * PH
  const hasBest = useMemo(() => bins.some((b) => b.best), [bins])

  const drawn: Drawn[] = useMemo(
    () =>
      inRange.map((b) => ({
        bin: b,
        x: M.l + ((b.gap - lo) / (hi - lo)) * PW,
        h: b.spectra,
        cut: b.spectra > yTop,
        mark: nearestMark(b.gap, window),
        peak: peakNear(peaks, window, b.gap)
      })),
    [inRange, lo, hi, yTop, window, peaks]
  )
  const xs = useMemo(() => drawn.map((d) => d.x), [drawn])
  const counts = useMemo(() => drawn.map((d) => d.bin.spectra), [drawn])
  const isShift = useMemo(() => drawn.map((d) => Math.abs(d.bin.gap) >= SHIFT_MIN_DA), [drawn])
  const columns = useMemo(() => columnsOf(xs, counts, { width: PICK_PX * unit, shifted: isShift }), [xs, counts, unit, isShift])
  useEffect(() => {
    const el = svgRef.current
    if (!el || typeof ResizeObserver === 'undefined') return
    const ro = new ResizeObserver(() => {
      const w = el.getBoundingClientRect().width
      if (w <= 0 || Math.abs(W / w - unitRef.current) < 1e-3) return
      unitRef.current = W / w
      setUnit(W / w)
      // The stops change with the width: the keyboard starts again.
      setActive(null)
    })
    ro.observe(el)
    return () => ro.disconnect()
  }, [view])
  useEffect(() => {
    if (keep == null) return
    const i = columns.findIndex((c) => c.rows.some((r) => drawn[r].bin.gap === keep))
    setActive(i >= 0 ? i : null)
    setKeep(null)
  }, [keep, columns, drawn])
  // A mark is drawn full when a gap peak of at least MIN_HIT spectra (the
  // CLI's min_bin default) lies within the window; single spectra do not.
  const hit = new Set(drawn.flatMap((d) => (d.mark && d.bin.spectra >= MIN_HIT ? [d.mark.name] : [])))
  const marks = allMarks ? marksIn(lo, hi) : marksIn(lo, hi).filter((m) => hit.has(m.name))
  const fullMarks = marks.filter((m) => hit.has(m.name) && m.kind === 'unimod').length
  const dotted = marks.some((m) => m.kind !== 'unimod')

  // Direct labels, sparingly: the CLI's explained peaks, then the fullest
  // shifted bins with a name or on a mark; at most 4, in two rows. A label
  // goes in the lower row when it clears the labels there, else in the
  // upper; one within 1 Da of a label placed names the same mass and is
  // left out. At ±650 Da, TMT6plex (+229.163) and 2 × TMT6plex (+458.326)
  // lie 129 units apart, too close for one row (owner feedback 2026-12-08).
  // In a zoom the 1 Da is the same share of the range (1 Da at ±650 Da).
  const near = Math.max(0.01, (hi - lo) / 1300)
  const labels: { x: number; mass: number; text: string; row: number; span: [number, number] }[] = []
  const candidates = [
    ...peaks
      .filter((p) => p.delta != null && p.delta >= lo && p.delta <= hi && p.explainedBy !== 'none')
      .map((p) => ({ x: x(p.delta!), mass: p.delta!, text: `${da(p.delta!, 3)} ${p.explainedBy}` })),
    // A bin is named from the CLI's own assignment (its best name, else a
    // reading most of its spectra share); a bundled delta names it only
    // when the window is the CLI's (a mass-gap report, or the run's
    // tolerance unit); with an assumed window the label is the mass alone.
    ...drawn
      .filter((d) => (d.mark || binName(d.bin)) && d.h >= MIN_HIT && Math.abs(d.bin.gap) >= SHIFT_MIN_DA)
      .sort((a, b) => b.h - a.h)
      .map((d) => {
        const name = binName(d.bin) ?? (windowAssumed || !d.mark ? null : markNames(d.mark))
        return { x: d.x, mass: d.bin.gap, text: name ? `${da(d.bin.gap, 3)} ${name}` : da(d.bin.gap, 3) }
      })
  ]
  for (const c of candidates) {
    if (labels.length >= 4) break
    if (labels.some((l) => Math.abs(l.mass - c.mass) < near)) continue
    const span = labelSpan(c.x, c.text)
    const row = [0, 1].find((r) => labels.every((l) => l.row !== r || span[1] + LABEL_SEP <= l.span[0] || span[0] - LABEL_SEP >= l.span[1]))
    if (row === undefined) continue
    labels.push({ ...c, row, span })
  }
  const cuts = cutLabels(drawn.filter((d) => d.cut).map((d) => ({ x: d.x, gap: d.bin.gap, spectra: d.bin.spectra })))

  // The keyboard's stop, else the rows under the pointer.
  const shown = active != null && columns[active] ? columns[active] : hover
  const cur = shown ? drawn[shown.top] : null
  const group =
    shown && shown.rows.length > 1
      ? {
          rows: shown.rows.length,
          spectra: shown.rows.reduce((n, i) => n + drawn[i].bin.spectra, 0),
          // The unshifted spectra a shift shown stands beside (the zero bin at ±650 Da).
          unshifted: isShift[shown.top] ? shown.rows.reduce((n, i) => n + (isShift[i] ? 0 : drawn[i].bin.spectra), 0) : 0
        }
      : null

  // The zoom: a new range, said to screen readers; the stop is dropped
  // (the columns change with the range). @p exact takes @p d as it is (a
  // range typed in Bins, the ±25 Da button); else it is kept in the whole.
  function zoomTo(d: [number, number] | null, stay: number | null = null, exact = false): void {
    const next = d ? (exact ? d : fitDomain(d, whole)) : null
    setZoom(next)
    setActive(null)
    setKeep(stay)
    setHover(null)
    const [a, b] = next ?? base
    say(next ? `Zoomed to ${rangeText(a, b)}` : `Zoom reset: ${RANGE_LABEL[range]}, ${rangeText(a, b)}`)
  }
  const zoomed = zoom != null
  const canIn = hi - lo > MIN_SPAN_DA + 1e-9
  const canOut = hi - lo < whole[1] - whole[0] - 1e-9

  /// The zoom keys, on the plot and on the range bar: + and − (about @p at,
  /// the gap of the keyboard's stop, which it keeps), 0 resets. True when @p e
  /// was one of them.
  function zoomKey(e: KeyboardEvent<HTMLElement>, at?: number): boolean {
    if (e.key === '+' || e.key === '=') zoomTo(zoomBy([lo, hi], 1 / ZOOM_STEP, whole, at), at ?? null)
    else if (e.key === '-' || e.key === '_' || e.key === '−') zoomTo(zoomBy([lo, hi], ZOOM_STEP, whole, at), at ?? null)
    else if (e.key === '0') zoomTo(null, at ?? null)
    else return false
    e.preventDefault()
    return true
  }

  function describe(d: Drawn, g: { rows: number; spectra: number; unshifted: number } | null): string {
    const parts = [`${da(d.bin.gap)} Da: ${fmt(d.bin.spectra)} spectra`]
    if (g) parts.push(groupText(g))
    if (d.bin.best) parts.push(`best name ${d.bin.best}`)
    if (d.bin.localized != null) parts.push(`${fmt(d.bin.localized)} localized${d.bin.sites ? ` (${sitesText(d.bin.sites)})` : ''}`)
    if (d.peak) parts.push(`peak ${d.peak.index}${d.peak.explainedBy !== 'none' ? `, explained by ${d.peak.explainedBy}` : ', not explained'}`)
    if (d.mark)
      parts.push(
        windowAssumed
          ? `nearest known mass ${markLabel(d.mark)} (${da(d.mark.mass)} Da, ±${fmt(window, 1)} Da assumed; not FASTag's assignment)`
          : `near ${markLabel(d.mark)} (${da(d.mark.mass)} Da, ${fmt(Math.abs(d.bin.gap - d.mark.mass) * 1000, 1)} mDa off)`
      )
    if (d.bin.interps?.length) parts.push(`placements: ${d.bin.interps.map((i) => `${i.name} ${fmt(i.n)}`).join(', ')}`)
    return parts.join('; ')
  }

  function onKey(e: KeyboardEvent<HTMLDivElement>): void {
    // Shift + arrows pan, as the range bar's arrows do.
    if (e.shiftKey && (e.key === 'ArrowLeft' || e.key === 'ArrowRight')) {
      e.preventDefault()
      zoomTo(panBy([lo, hi], (e.key === 'ArrowLeft' ? -1 : 1) * PAN_STEP * (hi - lo), whole))
      return
    }
    if (zoomKey(e, active != null && columns[active] ? drawn[columns[active].top].bin.gap : undefined)) return
    if (columns.length === 0) return
    const n = columns.length
    const at = active ?? -1
    const to =
      e.key === 'ArrowRight' ? Math.min(n - 1, at + 1)
      : e.key === 'ArrowLeft' ? Math.max(0, at < 0 ? 0 : at - 1)
      : e.key === 'PageDown' ? Math.min(n - 1, at + 10)
      : e.key === 'PageUp' ? Math.max(0, at - 10)
      : e.key === 'Home' ? 0
      : e.key === 'End' ? n - 1
      : e.key === 'Escape' ? null
      : undefined
    if (to === undefined) return
    e.preventDefault()
    setActive(to)
  }

  /// The pointer's x in SVG units; null while the SVG has no size.
  const svgX = (e: PointerEvent<SVGSVGElement>): number | null => {
    const r = e.currentTarget.getBoundingClientRect()
    return r.width === 0 ? null : ((e.clientX - r.left) / r.width) * W
  }
  /// One screen pixel in SVG units.
  const unitPx = (e: PointerEvent<SVGSVGElement>): number => {
    const r = e.currentTarget.getBoundingClientRect()
    return r.width > 0 ? W / r.width : 1
  }
  const clampPlot = (px: number): number => Math.min(W - M.r, Math.max(M.l, px))

  function onPointerDown(e: PointerEvent<SVGSVGElement>): void {
    if (e.button !== 0) return
    const px = svgX(e)
    if (px == null || px < M.l || px > W - M.r) return
    e.currentTarget.setPointerCapture?.(e.pointerId)
    dragFrom.current = px
    setBrush({ from: px, to: px })
    setHover(null)
  }

  function onPointerMove(e: PointerEvent<SVGSVGElement>): void {
    const px = svgX(e)
    if (px == null) return
    const from = dragFrom.current
    if (from != null) {
      setBrush({ from, to: clampPlot(px) })
      return
    }
    const u = unitPx(e)
    setHover(pickAt(xs, counts, px, { tol: PICK_PX * u, near: NEAR_PX * u, shifted: isShift }))
  }

  function onPointerUp(e: PointerEvent<SVGSVGElement>): void {
    const from = dragFrom.current
    if (from == null) return
    dragFrom.current = null
    e.currentTarget.releasePointerCapture?.(e.pointerId)
    setBrush(null)
    const px = svgX(e)
    if (px == null) return
    const to = clampPlot(px)
    const [a, b] = [Math.min(from, to), Math.max(from, to)]
    // A click is no drag: 4 pixels or more.
    if (b - a >= 4 * unitPx(e)) zoomTo([daAt(a), daAt(b)])
  }

  function onPointerCancel(): void {
    dragFrom.current = null
    setBrush(null)
  }

  const zero = drawn.filter((d) => Math.abs(d.bin.gap) < SHIFT_MIN_DA && d.cut).sort((a, b) => b.h - a.h)[0]
  const total = sorted.reduce((n, b) => n + b.spectra, 0)
  const summary =
    `${fmt(total)} placed ${total === 1 ? 'spectrum' : 'spectra'} in ${fmt(sorted.length)} gap ${sorted.length === 1 ? 'peak' : 'peaks'}; ` +
    `shown ${zoomed ? rangeText(lo, hi) : `${da(lo, 0)} to ${da(hi, 0)} Da`}${zoomed ? ' (zoomed)' : ''}` +
    (zero ? `; the zero bin (${fmt(zero.bin.spectra)}) is cut at ${fmt(yTop)}` : '') +
    (outside
      ? `; ${fmt(outside)} gap ${outside === 1 ? 'peak' : 'peaks'} (${fmt(outsideSpectra)} ${outsideSpectra === 1 ? 'spectrum' : 'spectra'}) ${outside === 1 ? 'lies' : 'lie'} outside this range: ${zoomed ? 'reset the zoom or ' : ''}choose All gaps to see ${outside === 1 ? 'it' : 'them'}`
      : '')

  const windowText = `±${fmt(window, 3)} Da`
  const tableCols: Column[] = [
    {
      id: 'gap',
      label: 'Gap (Da)',
      title: `Precursor − peptide mass of the row, as FASTag wrote it: its fullest 0.5 mDa bin; the row holds the bins within 0.004 Da of it. ${SHIFT_SOURCE.bins}`,
      num: true,
      text: (i) => sorted[i].key,
      key: (i) => sorted[i].gap
    },
    ...(hasBest ? [{ id: 'best', label: 'Best name', title: `${BEST_NAME_TITLE}. ${SHIFT_SOURCE.bestName}`, mono: true, text: (i: number) => sorted[i].best ?? '' }] : []),
    { id: 'spectra', label: 'Spectra', title: `Placed spectra in the row, each counted once at its best placement. ${SHIFT_SOURCE.bins}`, num: true, text: (i) => fmt(sorted[i].spectra), key: (i) => sorted[i].spectra },
    {
      id: 'mark',
      label: NEAREST_MASS_LABEL,
      title: nearestMassTitle(`${windowText}${windowAssumed ? ' (assumed)' : ''}`),
      text: (i) => {
        const m = nearestMark(sorted[i].gap, window)
        return m ? markLabel(m) : ''
      }
    },
    {
      id: 'off',
      label: 'Off by (mDa)',
      title: `The gap minus the known mass, in mDa. ${SHIFT_SOURCE.list}`,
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
      title: `The peak of the mass-gap report within ${windowText}, with what explains it (combinations of up to 3 of the report's modifications); empty without a mass-gap report. ${SHIFT_SOURCE.massgap}`,
      text: (i) => {
        const p = peakNear(peaks, window, sorted[i].gap)
        return p ? `${p.index}: ${p.explainedBy}` : ''
      }
    },
    {
      id: 'interps',
      label: 'Placement interpretations',
      title: `What the row's placements could be, with how many spectra each: mod: one of the run's variable modifications, sub: an amino-acid substitution; ? none. ${SHIFT_SOURCE.recon}`,
      text: (i) => (sorted[i].interps ?? []).map((x) => `${x.name} ${x.n}`).join(', ')
    }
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
  // ... and, while the chart is zoomed, the gaps of the zoom only.
  const binIds = useMemo(() => (zoom ? listedIds.filter((i) => sorted[i].gap >= lo && sorted[i].gap <= hi) : listedIds), [zoom, listedIds, sorted, lo, hi])

  const zoomBar = (
    <div className="seg mg-zoom" role="group" aria-label="Zoom">
      <button type="button" title={`Zoom to small shifts: −${SMALL_SHIFTS_DA} to +${SMALL_SHIFTS_DA} Da`} onClick={() => zoomTo([-SMALL_SHIFTS_DA, SMALL_SHIFTS_DA], null, true)}>
        ±{SMALL_SHIFTS_DA} Da
      </button>
      <button type="button" aria-label="Zoom out" title="Zoom out (−)" disabled={!canOut} onClick={() => zoomTo(zoomBy([lo, hi], ZOOM_STEP, whole))}>
        −
      </button>
      <button type="button" aria-label="Zoom in" title="Zoom in (+); or drag across the chart" disabled={!canIn} onClick={() => zoomTo(zoomBy([lo, hi], 1 / ZOOM_STEP, whole))}>
        +
      </button>
      <button type="button" title={`Back to ${RANGE_LABEL[range]} (0)`} disabled={!zoomed} onClick={() => zoomTo(null)}>
        Reset zoom
      </button>
    </div>
  )

  return (
    <figure className="mg-chart" aria-labelledby={`${id}-cap`}>
      <figcaption id={`${id}-cap`}>
        Spectra placed in a database peptide, by precursor − peptide mass (Da) <span className="muted">· {source}</span>
        {windowFrom === 'assumed' && <span className="muted"> · window assumed {fmt(window, 1)} Da (no mass-gap report)</span>}
        {windowFrom === 'run' && (
          <span className="muted">
            {' '}
            · window {fmt(window, 3)} Da, as FASTag sets it for {toleranceUnit === 'Da' ? 'a fragment tolerance in Da' : toleranceUnit === 'ppm' ? 'a fragment tolerance in ppm' : 'this run'} (no mass-gap report)
          </span>
        )}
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
                  aria-pressed={range === r && !zoomed}
                  title={
                    r === 'central'
                      ? centralTitle(sorted)
                      : r === 'mods'
                        ? `−${MODS_WINDOW_DA} to +${MODS_WINDOW_DA} Da, where common modifications and labels lie`
                        : 'Every gap'
                  }
                  onClick={() => {
                    setRange(r)
                    setZoom(null)
                    setActive(null)
                    setHover(null)
                    const [a, b] = gapDomain(sorted, r)
                    say(`${RANGE_LABEL[r]}: ${rangeText(a, b)}`)
                  }}
                >
                  {RANGE_LABEL[r]}
                </button>
              ))}
            </div>
            {zoomBar}
            <label className="mg-toggle">
              <input type="checkbox" checked={allMarks} onChange={(e) => setAllMarks(e.target.checked)} /> All Unimod marks
            </label>
          </>
        )}
      </div>
      {view === 'table' ? (
        <>
          <BinsRange zoom={zoom} extent={extent} onZoom={(d) => zoomTo(d, null, true)} />
          <DataTable
            label="Gap peaks"
            columns={tableCols}
            ids={binIds}
            total={listedIds.length}
            sort={{ column: 'spectra', desc: true }}
            empty={zoom ? `No gap with a shift from ${rangeText(lo, hi)}.` : undefined}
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
              <span className="key mark" aria-hidden="true" /> Known mass (bundled list) within ±{fmt(window, 3)} Da{windowAssumed ? ' (assumed)' : ''} of a row with ≥ {MIN_HIT} spectra ({fmt(fullMarks)})
            </li>
            {dotted && (
              <li>
                <span className="key mark dotted" aria-hidden="true" /> Isotope error or missed-cleavage residue, not a modification
              </li>
            )}
            {allMarks && (
              <li>
                <span className="key mark faint" aria-hidden="true" /> Other known mass (bundled list) ({fmt(marks.filter((m) => !hit.has(m.name)).length)})
              </li>
            )}
            <li className="note">No line: mass not in the bundled list{hasBest ? '; see Best name in the Mass-shift table' : ''}</li>
          </ul>
          <div
            className="mg-plot"
            tabIndex={0}
            role="group"
            aria-label={`Mass-gap chart: ${summary}. Arrow keys step through the gap peaks (the tallest within ${PICK_PX} pixels, a shift before the zero bin); plus and minus zoom, Shift with the arrows pans, 0 resets the zoom.`}
            onKeyDown={onKey}
            onBlur={() => setActive(null)}
          >
            <svg
              ref={svgRef}
              viewBox={`0 0 ${W} ${H}`}
              role="presentation"
              onPointerDown={onPointerDown}
              onPointerMove={onPointerMove}
              onPointerUp={onPointerUp}
              onPointerCancel={onPointerCancel}
              onPointerLeave={() => setHover(null)}
              onDoubleClick={() => zoomed && zoomTo(null)}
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
                  {da(t, tickDecimals(lo, hi))}
                </text>
              ))}
              <line className="mg-base" x1={M.l} x2={W - M.r} y1={M.t + PH} y2={M.t + PH} />
              {drawn.map((d, i) => (
                <line
                  key={d.bin.key + '#' + i}
                  className={`mg-stick${i === shown?.top ? ' on' : ''}${d.cut ? ' cut' : ''}`}
                  x1={d.x}
                  x2={d.x}
                  y1={M.t + PH}
                  y2={y(d.h)}
                />
              ))}
              {/* The marks over the sticks: a mark at a tall or cut stick still shows. */}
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
                  <title>{`${markLabel(m)} ${da(m.mass)} Da`}</title>
                </line>
              ))}
              {cuts.map((c, i) => (
                <text key={`cut${i}`} className="mg-cut" x={c.x} y={M.t + 10 + 12 * c.line} textAnchor={c.anchor}>
                  {c.text}
                </text>
              ))}
              {labels.map((l, i) => (
                <text key={`l${i}`} className="mg-label" x={labelAt(l.x).at} y={LABEL_ROW_Y[l.row]} textAnchor={labelAt(l.x).anchor} data-row={l.row}>
                  {l.text}
                </text>
              ))}
              {brush && (
                <rect
                  className="mg-brush"
                  x={Math.min(brush.from, brush.to)}
                  y={M.t}
                  width={Math.abs(brush.to - brush.from)}
                  height={PH}
                />
              )}
            </svg>
            {cur && (
              <div
                className="mg-tip"
                role="tooltip"
                style={{ left: `${(cur.x / W) * 100}%`, top: `${(y(cur.h) / H) * 100}%` }}
              >
                <strong>{fmt(cur.bin.spectra)} spectra</strong>
                <span>at {da(cur.bin.gap)} Da</span>
                {group && <span className="muted">{groupText(group)}</span>}
                {cur.bin.best && <span>Best name: {cur.bin.best}</span>}
                {cur.bin.localized != null && (
                  <span>
                    Localized: {fmt(cur.bin.localized)} of {fmt(cur.bin.spectra)}
                    {cur.bin.sites ? `; sites ${sitesText(cur.bin.sites)}` : ''}
                  </span>
                )}
                {cur.peak && <span>Mass-gap report peak {cur.peak.index}: {cur.peak.explainedBy}</span>}
                {cur.mark ? (
                  <span>
                    {windowAssumed ? 'Nearest known mass: ' : 'Known mass: '}
                    {markLabel(cur.mark)}, {fmt(Math.abs(cur.bin.gap - cur.mark.mass) * 1000, 1)} mDa off
                  </span>
                ) : (
                  <span className="muted">no known mass (bundled list) within {fmt(window, 3)} Da</span>
                )}
                {windowAssumed && <span className="muted">window assumed {fmt(window, 1)} Da (no mass-gap report)</span>}
                {cur.bin.interps && cur.bin.interps.length > 0 && (
                  <span className="muted">placements: {cur.bin.interps.map((i) => `${i.name} ${fmt(i.n)}`).join(', ')}</span>
                )}
              </div>
            )}
          </div>
          <RangeBar lo={lo} hi={hi} whole={whole} onPan={(d) => zoomTo(d)} onKey={(e) => zoomKey(e)} />
          <p className="sr-only" aria-live="polite">
            {active != null && cur ? describe(cur, group) : ''}
          </p>
          <p className="footnote">
            {summary}. A mark is a hypothesis, not an identification: localization is region-level and nothing here is
            FDR-controlled. Drag across the chart to zoom in.
          </p>
        </>
      )}
      {/* The range, as the last change left it (a stick's description comes
          first); a new node each time, so a repeat is announced too. */}
      <p className="sr-only mg-zoom-said" aria-live="polite">
        <span key={said.n}>{said.text}</span>
      </p>
    </figure>
  )
}

/// Where the window of a range bar over @p whole lies for @p lo to @p hi, in
/// % of the bar: always inside it (at least 0.5 % wide, to be seen).
export function barWindow(lo: number, hi: number, whole: [number, number]): { left: number; width: number } {
  const ext = whole[1] - whole[0]
  if (!(ext > 0)) return { left: 0, width: 100 }
  const width = Math.min(100, Math.max(0.5, ((hi - lo) / ext) * 100))
  const left = Math.min(100 - width, Math.max(0, ((lo - whole[0]) / ext) * 100))
  return { left, width }
}

/// The range bar under the chart: every gap and the range chosen (the
/// chart's whole), with the part shown as a window. A slider for the
/// keyboard (arrow keys pan by a tenth of the range shown, Page Up and Page
/// Down by all of it, Home and End to the ends; + and − zoom, 0 resets);
/// drag the window to pan.
function RangeBar({ lo, hi, whole, onPan, onKey }: { lo: number; hi: number; whole: [number, number]; onPan(d: [number, number]): void; onKey(e: KeyboardEvent<HTMLElement>): boolean }): JSX.Element {
  // A drag pans over the whole it started on (the whole follows the range shown).
  const drag = useRef<{ x: number; lo: number; width: number; whole: [number, number] } | null>(null)
  const ext = whole[1] - whole[0]
  const { left, width } = barWindow(lo, hi, whole)
  const span = hi - lo
  function key(e: KeyboardEvent<HTMLDivElement>): void {
    if (onKey(e)) return
    const shift =
      e.key === 'ArrowLeft' || e.key === 'ArrowDown' ? -PAN_STEP * span
      : e.key === 'ArrowRight' || e.key === 'ArrowUp' ? PAN_STEP * span
      : e.key === 'PageDown' ? -span
      : e.key === 'PageUp' ? span
      : e.key === 'Home' ? whole[0] - lo
      : e.key === 'End' ? whole[1] - hi
      : null
    if (shift == null) return
    e.preventDefault()
    onPan(panBy([lo, hi], shift, whole))
  }
  function down(e: PointerEvent<HTMLDivElement>): void {
    if (e.button !== 0) return
    const r = e.currentTarget.getBoundingClientRect()
    if (r.width === 0) return
    e.currentTarget.setPointerCapture?.(e.pointerId)
    const at = whole[0] + ((e.clientX - r.left) / r.width) * ext
    // A press beside the window centres it there; then the drag pans.
    const [a, b] = at < lo || at > hi ? panBy([lo, hi], at - (lo + hi) / 2, whole) : [lo, hi]
    if (a !== lo) onPan([a, b])
    drag.current = { x: e.clientX, lo: a, width: r.width, whole }
  }
  function move(e: PointerEvent<HTMLDivElement>): void {
    const d = drag.current
    if (!d) return
    onPan(panBy([d.lo, d.lo + span], ((e.clientX - d.x) / d.width) * (d.whole[1] - d.whole[0]), d.whole))
  }
  const up = (): void => {
    drag.current = null
  }
  const all = rangeText(whole[0], whole[1])
  return (
    <div
      className="mg-nav"
      role="slider"
      tabIndex={0}
      aria-label="Gap range shown"
      aria-orientation="horizontal"
      aria-valuemin={Math.round(whole[0])}
      aria-valuemax={Math.round(whole[1])}
      aria-valuenow={Math.round((lo + hi) / 2)}
      aria-valuetext={`${rangeText(lo, hi)}, of ${all}`}
      title={`Shown ${rangeText(lo, hi)} of ${all}: drag to pan; arrow keys pan, + and − zoom, 0 resets`}
      onKeyDown={key}
      onPointerDown={down}
      onPointerMove={move}
      onPointerUp={up}
      onPointerCancel={up}
    >
      <div className="mg-nav-win" style={{ left: `${left}%`, width: `${width}%` }} />
    </div>
  )
}

/// The Bins table's gap range: the chart's zoom, in Da. Editing it zooms the
/// chart to the range as typed (an empty field: that end of every gap), so
/// Bins lists exactly its rows, none when it lies past every gap; clearing
/// both fields resets the zoom.
function BinsRange({ zoom, extent, onZoom }: { zoom: [number, number] | null; extent: [number, number]; onZoom(d: [number, number] | null): void }): JSX.Element {
  const text = (v: number): string => String(Math.round(v * 1e4) / 1e4)
  const [draft, setDraft] = useState<[string, string]>(() => (zoom ? [text(zoom[0]), text(zoom[1])] : ['', '']))
  // A zoom made elsewhere (the chart) fills the fields; one made here keeps
  // what was typed ("1." stays "1.").
  const mine = useRef<[number, number] | null>(zoom)
  useEffect(() => {
    const m = mine.current
    if (zoom === m || (zoom && m && Math.abs(zoom[0] - m[0]) < 1e-9 && Math.abs(zoom[1] - m[1]) < 1e-9)) return
    mine.current = zoom
    setDraft(zoom ? [text(zoom[0]), text(zoom[1])] : ['', ''])
  }, [zoom])
  function edit(k: 0 | 1, v: string): void {
    const next: [string, string] = k === 0 ? [v, draft[1]] : [draft[0], v]
    setDraft(next)
    const [a, b] = next.map((s) => s.trim())
    if (a === '' && b === '') {
      mine.current = null
      onZoom(null)
      return
    }
    const from = a === '' ? extent[0] : Number(a)
    const to = b === '' ? extent[1] : Number(b)
    if (!Number.isFinite(from) || !Number.isFinite(to) || to - from < MIN_SPAN_DA) return
    // As typed: moved inside every gap (fitDomain), 100 to 5,000 Da listed
    // the rows from −1,118 Da on D. Tabb's run.
    const d: [number, number] = [from, to]
    mine.current = d
    onZoom(d)
  }
  return (
    <div className="dt-filters" role="group" aria-label="Bins gap range">
      <label>
        Gap from (Da)
        <input type="number" inputMode="decimal" step="any" value={draft[0]} placeholder={text(extent[0])} onChange={(e) => edit(0, e.target.value)} />
      </label>
      <label>
        to (Da)
        <input type="number" inputMode="decimal" step="any" value={draft[1]} placeholder={text(extent[1])} onChange={(e) => edit(1, e.target.value)} />
      </label>
      <p className="hint mg-bins-range">{zoom ? `The chart's zoom: ${rangeText(zoom[0], zoom[1])}. Clear both fields, or Reset zoom on the chart, to list every gap.` : 'Every gap. A zoom of the chart (or a range here) lists its gaps only.'}</p>
    </div>
  )
}
