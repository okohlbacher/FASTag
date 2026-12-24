// The acquisition monitor of the QC report (-qc_monitor, doc/QC-MONITOR.md):
// its `monitor` rows as the Run QC page says them. Pure, for vitest.
//
// As the tiles (runQcTiles.ts, owner decision 2): context, never a verdict.
// The report's own flag (tic_drop_alert) is said in words, without a colour;
// the thresholds behind it are exploratory.

import { int, pctText, prose, type Bar, type Measure } from './qcModel'

type Row = { sec: string; key: string; value: string; n: string; desc: string }

const num = (v: string | undefined): number | null => (v != null && v.trim() !== '' && Number.isFinite(Number(v)) ? Number(v) : null)
const seconds = (v: number): string => `${Number(v.toFixed(1)).toLocaleString('en-US')} s`
const minutes = (s: number): string => `${Number((s / 60).toFixed(1)).toLocaleString('en-US')} min`
const ppm = (v: number): string => `${v > 0 ? '+' : ''}${v.toFixed(2)} ppm`

/// Why a monitor row has no value: the report gives none, so the page says
/// what the row needs (doc/QC-MONITOR.md, "Reading the rows").
const NEEDS_GAPS = 'Needs timed MS1 scans with at least five intervals between them.'
const NEEDS_TIC = 'Needs timed MS1 scans with a total ion current: nine for the running level, and at least five intervals.'
const NEEDS_HITS = 'Fewer than 20 high-resolution (FTMS or TOF) spectra show the reference ion within 25 ppm.'

const MEASURES: { key: string; label: string; text: (v: number, r: Row) => string; na: string }[] = [
  { key: 'tic_drop_alert', label: 'TIC drops to review', text: (v) => (v === 1 ? 'Yes: two or more drops, or one of 2 min or longer' : 'No'), na: NEEDS_TIC },
  // dip_events, not dip_alerts: the time and the tag-yield rows below count every drop found, also one
  // that a command-line comparison with other runs (-qc_dip_refs) left out of the alert.
  { key: 'dip_events', label: 'Drops found', text: (v) => int(v), na: NEEDS_TIC },
  { key: 'dip_observed_s', label: 'Time in drops', text: seconds, na: NEEDS_TIC },
  { key: 'dip_tag_loss', label: 'Drops with the tag yield halved', text: (v, r) => `${int(v)}${num(r.n) ? ` of ${int(num(r.n)!)} comparable` : ''}`, na: 'No drop can be compared: that needs ten MS2 in the drop and ten before it, some of them tagged.' },
  { key: 'tic_loss_max', label: 'Deepest loss of the MS1 TIC', text: (v) => pctText(v, 0), na: NEEDS_TIC },
  { key: 'tic_loss_rt_s', label: 'Deepest loss at', text: minutes, na: NEEDS_TIC },
  { key: 'ms1_gap_count', label: 'MS1 gaps (over 5 s and 3× the median)', text: (v) => int(v), na: NEEDS_GAPS },
  { key: 'ms1_gap_max_s', label: 'Longest time between MS1 scans', text: seconds, na: NEEDS_GAPS },
  { key: 'ms1_ref_ppm', label: 'MS1 reference ion, median error', text: ppm, na: NEEDS_HITS },
  { key: 'ms2_ref_ppm', label: 'MS2 reference ion, median error', text: ppm, na: NEEDS_HITS }
]

/// The keys monitorRows says: kept out of All values.
export const MONITOR_KEYS: readonly string[] = MEASURES.map((m) => m.key)

/** True for a report written with the monitor. */
export const hasMonitor = (rows: readonly Row[]): boolean => rows.some((r) => r.sec === 'monitor')

/** The monitor's run-level rows, in the page's order; a reference-ion row
 *  is left out when its level is off (no such row in the report). */
export function monitorRows(rows: readonly Row[]): Measure[] {
  const out: Measure[] = []
  for (const m of MEASURES) {
    const r = rows.find((x) => x.sec === 'monitor' && x.key === m.key)
    if (!r) continue
    const v = num(r.value)
    out.push({ key: m.key, label: m.label, value: v == null ? 'n/a' : m.text(v, r), reason: v == null ? m.na : null, title: prose(r.desc) })
  }
  return out
}

/// One minute of the run (rt_<start>s_*): its MS2, those tagged at E ≤ 0.01.
export interface MonitorWindow {
  startS: number
  ms2: number
  tagged: number
}

/** The occupied minutes, in time order; a minute without MS2 is kept (its
 *  yield is undefined: the bar is empty). */
export function monitorWindows(rows: readonly Row[]): MonitorWindow[] {
  const by = new Map<number, MonitorWindow>()
  for (const r of rows) {
    const m = r.sec === 'monitor' ? /^rt_(\d+)s_(ms2|tagged)$/.exec(r.key) : null
    const v = m ? num(r.value) : null
    if (!m || v == null) continue
    const s = Number(m[1])
    const w = by.get(s) ?? { startS: s, ms2: 0, tagged: 0 }
    w[m[2] as 'ms2' | 'tagged'] = v
    by.set(s, w)
  }
  return [...by.values()].sort((a, b) => a.startS - b.startS)
}

/** The minutes from the first to the last window as bars of the tag yield
 *  (QcCharts BarChart), a minute the report leaves out (no spectra) as an
 *  empty bar, so the axis is time; about eight minutes are labelled, so a
 *  long run stays readable. */
export function yieldBars(windows: readonly MonitorWindow[]): Bar[] {
  if (windows.length === 0) return []
  const by = new Map(windows.map((w) => [w.startS, w]))
  const all: MonitorWindow[] = []
  for (let s = windows[0].startS; s <= windows[windows.length - 1].startS; s += 60) all.push(by.get(s) ?? { startS: s, ms2: 0, tagged: 0 })
  const every = Math.max(1, Math.ceil(all.length / 8))
  return all.map((w, i) => ({
    id: String(w.startS),
    label: i % every === 0 ? String(Math.round(w.startS / 60)) : '',
    value: w.tagged,
    share: w.ms2 > 0 ? w.tagged / w.ms2 : null,
    n: w.ms2,
    muted: w.ms2 === 0
  }))
}
