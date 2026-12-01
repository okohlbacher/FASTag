// The plan line of the run bar (doc/GUI-WORKFLOWS.md 3): what a run does in
// one line, "Run QC on run01.mzML · 2 reports · 10 % of spectra". Pure text
// from the form's values.

import { PARAM_BY_NAME, choiceText, humanName } from '../paramLayout'
import type { ParamValue } from '../ParamField'
import { baseName } from '../digestReport'
import { PRODUCTS, isOn, productLabel } from './products'

type V = Record<string, unknown>

const shown = (v: unknown, name: string): string => {
  const s = String(v ?? '').trim()
  return s === '' ? String(PARAM_BY_NAME.get(name)?.default ?? '') : s
}

// Match the CLI: an absolute sample count takes precedence over a fraction;
// zero means all. Do not round a small, nonzero fraction down to "0%".
export function samplingSummary(values: V): string {
  const n = Number(shown(values['subsample_spectra'], 'subsample_spectra'))
  const fraction = Number(shown(values['subsample_fraction'], 'subsample_fraction'))
  if (n > 0) return `up to ${n.toLocaleString('en-US')} spectra sampled`
  if (fraction > 0 && fraction < 1) return `${Number((fraction * 100).toPrecision(6))} % of spectra`
  return 'all spectra'
}

/// The reports a run writes besides the tags table, by label, in the order
/// of the products (setup/products.ts).
export function reportsOn(values: V): string[] {
  return PRODUCTS.filter((p) => p.param !== 'out' && !p.column && !p.follows && isOn(p, values as never)).map((p) => p.label)
}

/// "Run QC on run01.mzML · 1 report · 10 % of spectra"; a batch counts its
/// files, and names its output folder when it has one.
/// In Batch mode (@p ctx.batch) the queue is the input: "no files yet"
/// until it holds one, never the single file. @p ctx.waiting: the reports
/// that are off until a protein database is chosen (Mass-shift survey).
export function planLine(label: string, values: V, ctx: { input: string; files: number; outDir?: string | null; batch?: boolean; waiting?: number }): string {
  const batch = ctx.batch || ctx.files > 0
  const what = ctx.files > 0 ? `${ctx.files} ${ctx.files === 1 ? 'file' : 'files'}` : batch ? 'no files yet' : ctx.input ? baseName(ctx.input) : 'no file yet'
  const named = ctx.files > 0 || (!batch && !!ctx.input)
  const n = reportsOn(values).length
  const parts = [named ? `${label} on ${what}` : `${label} · ${what}`, n ? `${n} ${n === 1 ? 'report' : 'reports'}` : 'tags table only']
  const k = ctx.waiting ?? 0
  if (k) parts.push(`${k} ${k === 1 ? 'report' : 'reports'} off: no protein database`)
  parts.push(samplingSummary(values))
  if (batch) parts.push(ctx.outDir ? `outputs in ${ctx.outDir}` : 'outputs beside each input')
  return parts.join(' · ')
}

/// A changed setting in the form's words (M6 of the 1.16.5 UI test), as
/// Setup lists them while a run goes: "Extension: 2", "Species report: on",
/// "Digest report → run01.digest.tsv"; never the command-line flag.
export function settingText(name: string, v: ParamValue): string {
  const spec = PARAM_BY_NAME.get(name)
  const label = productLabel(name) ?? humanName(name)
  if (spec?.type === 'output-file') return `${label} → ${baseName(String(v ?? ''))}`
  if (typeof v === 'boolean') return `${label}: ${v ? 'on' : 'off'}`
  if (Array.isArray(v)) {
    const items = v.filter((x) => x.trim() !== '')
    return `${label}: ${items.length ? items.join(', ') : 'none'}`
  }
  const s = String(v ?? '')
  return `${label}: ${s === '' ? 'not set' : spec?.choices?.length ? choiceText(name, s) : s}`
}

/// D-03 (test-spec): no E-value cutoff and no tag limit keep every candidate
/// tag, which is slow and large on real data (13 min, 459 MB on 139
/// spectra). A warning, never a block: the CLI runs it as asked.
export const NO_TAG_LIMITS_TITLE = 'No E-value cutoff and no tag limit'
export const NO_TAG_LIMITS_WHY = 'Every candidate tag is kept — slow and large on real data.'
export const NO_TAG_LIMITS = `${NO_TAG_LIMITS_TITLE}: ${NO_TAG_LIMITS_WHY.charAt(0).toLowerCase()}${NO_TAG_LIMITS_WHY.slice(1)}`
export function noTagLimits(values: Record<string, unknown>): boolean {
  const zero = (n: string): boolean => values[n] != null && String(values[n]).trim() !== '' && Number(values[n]) === 0
  return zero('max_evalue') && zero('max_tags')
}
