// Settings of an older FASTag (1.21, owner decisions Q25 and Q26): the CLI
// stops with exit 6 on a removed option name or value, so the app maps what
// it saved before (last-used values, presets, an imported INI, a History
// record) by data/cli/removed-options.tsv, which gen-params.mjs copies into
// params.generated.json as `removed`. history.rs maps a Re-run the same way
// (removed.rs); both say what changed in one line.
//
// The column app of a row says what becomes of a saved value:
//   drop                       the key goes; the default applies
//   rename:<new>               the value moves to <new>; one that is empty,
//                              false or the old default goes without a
//                              word, and so does the move when <new> holds
//                              a value other than its default: then <new>
//                              stays and the old key goes
//   set:<new>=<value>          a value that is not empty or false becomes
//                              <new> = <value>; an empty or false one goes
//   when:<old>:<new>=<value>   the value <old> becomes <new> = <value>; any
//                              other value (the old default) goes
//   replace:<new>              as rename, but the value replaces <new>
//                              whatever it holds (the old option won over
//                              the new one: -tag_lengths over -tag_length)
//   percent:<new>              a share f in (0, 1] becomes <new> = 100f%,
//                              after the renames, unless <new> is set (a
//                              count wins)
//   append:<new>=<item>        true adds <item> to the list <new> (in the
//                              order of its choices); false goes, any
//                              other value goes and is said
//   custom:complement_window   the three complement options of 1.20 become
//                              one -complement_window (complementWindow)
//   custom:glyco, species,     the flags of 1.20 (C1: an output path switches
//   census                     its report on): true sets <x>_out auto
//                              unless a path is set; false clears a path
//                              1.20 ignored, said in the line, except the
//                              species report 1.20 wrote for -taxdb with
//                              -species_out (reportSwitch)
// A row with a value applies only when the saved value is that value; a
// value type:<t> says the option's type changed: a saved single value of a
// list option (-tag_length of 1.20) becomes a one-item list.
// A key that goes is named in the line unless its value was empty, false or
// the old default.

import manifest from '../params.generated.json'
import type { ParamValue } from '../ParamField'

/// One row of removed-options.tsv.
export interface RemovedRow {
  name: string
  /// '' for the option itself; otherwise the removed value of a kept option.
  value: string
  replacement: string
  removedIn: string
  reason: string
  app: string
  /// The default in the last release that had the option ('' for none or
  /// for a value row): a saved value equal to it goes without being named.
  oldDefault?: string
  /// 'ignore' (1.21.3, owner 2026-12-07): the CLI ignores an -ini item at
  /// oldDefault with a warning instead of refusing it; the app, to match,
  /// names the dropped value in its summary line even at oldDefault,
  /// unless it is empty or false (-gap_groups false of 1.21 goes silently).
  iniAtDefault?: string
}

export const REMOVED: readonly RemovedRow[] = (manifest as { removed?: RemovedRow[] }).removed ?? []

/// What became of one saved key.
export interface RemovedChange {
  name: string
  /// The saved value, as text (a switch as true or false).
  value: string
  /// The row is about a value of the option, not the option itself.
  ofValue: boolean
  kind: 'renamed' | 'set' | 'cleared' | 'dropped'
  /// renamed and set: the option that holds it now, and its value.
  to?: string
  toValue?: ParamValue
  /// cleared: the paths it cleared (a report 1.20 did not write).
  cleared?: string[]
  /// Named in the summary line (not an empty or false value that went).
  reported: boolean
  removedIn: string
}

const PARAMS = manifest.params as { name: string; type: string; default: string | string[]; choices?: string[] }[]
const BOOL = new Set(PARAMS.filter((p) => p.type === 'bool').map((p) => p.name))

/// A saved value as text: a switch as true or false, a list space-separated.
export function valueText(v: unknown): string {
  if (typeof v === 'boolean') return String(v)
  if (Array.isArray(v)) return v.map((x) => String(x ?? '').trim()).filter((x) => x !== '').join(' ')
  return v == null ? '' : String(v).trim()
}

const unset = (v: unknown): boolean => {
  const t = valueText(v)
  return t === '' || t === 'false'
}

/// @p t is the old default @p d: the same text, or the same number ("700"
/// and "700.0", "0.005" and "5.0e-03").
export function atOldDefault(t: string, d: string | undefined): boolean {
  if (!d) return false
  if (t === d) return true
  const a = Number(t)
  const b = Number(d)
  return t.trim() !== '' && Number.isFinite(a) && Number.isFinite(b) && a === b
}

/// @p a is an older release than @p b ("1.20.0" < "1.21"); a missing
/// version is older than any.
export function olderThan(a: string | null | undefined, b: string): boolean {
  if (!a) return true
  const pa = a.split('.').map((x) => parseInt(x, 10) || 0)
  const pb = b.split('.').map((x) => parseInt(x, 10) || 0)
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    const x = pa[i] ?? 0
    const y = pb[i] ?? 0
    if (x !== y) return x < y
  }
  return false
}

type Rule =
  | { kind: 'drop' }
  | { kind: 'rename'; to: string }
  | { kind: 'replace'; to: string }
  | { kind: 'set'; to: string; value: string }
  | { kind: 'when'; old: string; to: string; value: string }
  | { kind: 'percent'; to: string }
  | { kind: 'append'; to: string; value: string }
  | { kind: 'custom'; to: string; handler: string }

/// The reports a flag of 1.20 switched on, by the options that switch them
/// on since 1.21 (the census: its table or its summary).
export const REPORT_SWITCH: Readonly<Record<string, readonly string[]>> = {
  glyco: ['glyco_out'],
  species: ['species_out'],
  census: ['census_out', 'census_summary_out']
}

/// The handlers of custom:<handler>, each with the option it sets.
const CUSTOM: Readonly<Record<string, string>> = { complement_window: 'complement_window', glyco: 'glyco_out', species: 'species_out', census: 'census_out' }

export function parseRule(app: string): Rule | null {
  if (app === 'drop') return { kind: 'drop' }
  let m = /^rename:([a-z0-9_]+)$/.exec(app)
  if (m) return { kind: 'rename', to: m[1] }
  m = /^replace:([a-z0-9_]+)$/.exec(app)
  if (m) return { kind: 'replace', to: m[1] }
  m = /^set:([a-z0-9_]+)=(.*)$/.exec(app)
  if (m) return { kind: 'set', to: m[1], value: m[2] }
  m = /^when:(.*?):([a-z0-9_]+)=(.*)$/.exec(app)
  if (m) return { kind: 'when', old: m[1], to: m[2], value: m[3] }
  m = /^percent:([a-z0-9_]+)$/.exec(app)
  if (m) return { kind: 'percent', to: m[1] }
  m = /^append:([a-z0-9_]+)=(.+)$/.exec(app)
  if (m) return { kind: 'append', to: m[1], value: m[2] }
  m = /^custom:([a-z0-9_]+)$/.exec(app)
  if (m && Object.prototype.hasOwnProperty.call(CUSTOM, m[1])) return { kind: 'custom', to: CUSTOM[m[1]], handler: m[1] }
  return null
}

/// The value <new> = <value> of a set or when rule sets: a switch as true
/// or false (an option this app does not know: "true" and "false" too).
function targetValue(name: string, v: string): ParamValue {
  if (BOOL.has(name) || !PARAMS.some((p) => p.name === name)) {
    if (v === 'true') return true
    if (v === 'false') return false
  }
  return v
}

/// @p rec holds a value of @p name other than its default (a name this app
/// does not know: any value but an empty one).
function holdsValue(rec: Record<string, unknown>, name: string): boolean {
  if (!(name in rec)) return false
  const t = valueText(rec[name])
  return t !== '' && !atOldDefault(t, valueText(PARAMS.find((p) => p.name === name)?.default))
}

/// A share as -subsample takes it: 0.1 -> "10%" (to 6 decimals, as
/// removed.rs); a token, without the space the app's text puts before %.
/// A share as a percentage, by moving the decimal point of its text two places: "0.1" -> "10%",
/// "0.123456789" -> "12.3456789%", "1.0e-05" -> "0.001%". The CLI moves it back the same way
/// (src/CliValues.h percentToFraction), so the run reads exactly the double 1.20 read; N / 100 in
/// floating point would not always give it. '' when @p t is no plain or exponent decimal.
export function percentText(t: string): string {
  const m = /^\+?(\d*)(?:\.(\d*))?(?:[eE]([+-]?\d+))?$/.exec(t.trim())
  if (!m || (m[1] === '' && (m[2] ?? '') === '')) return ''
  const digits = m[1] + (m[2] ?? '')
  const point = m[1].length + Number(m[3] ?? 0) + 2
  let s = point <= 0 ? '0.' + '0'.repeat(-point) + digits : point >= digits.length ? digits + '0'.repeat(point - digits.length) : digits.slice(0, point) + '.' + digits.slice(point)
  s = s.replace(/^0+(?=\d)/, '')
  if (s.includes('.')) s = s.replace(/0+$/, '').replace(/\.$/, '')
  return s + SHARE_SIGN
}
const SHARE_SIGN = '%'

/// @p out with @p item added to its list @p to, in the order of the list's
/// choices (the order the CLI writes them in).
function appendItem(out: Record<string, unknown>, to: string, item: string): void {
  const cur = valueText(out[to]).split(' ').filter((x) => x !== '')
  if (!cur.includes(item)) cur.push(item)
  const order = PARAMS.find((p) => p.name === to)?.choices ?? []
  const rank = (x: string): number => (order.includes(x) ? order.indexOf(x) : order.length)
  out[to] = cur.sort((a, b) => rank(a) - rank(b))
}

/// -complement_window from the 1.20 options -complement_tolerance (0.02),
/// -complement_tol_factor (0.5) and -complement_tolerance_unit (Da): auto
/// (auto:<x>Da off 0.02), <k>fragment, or <x>Da (empty at 0.02 unless a
/// factor other than 0.5 was given, which 1.20 read as a fixed window). The key
/// that decides it is named in the line; its value folds in silently.
function complementWindow(values: Record<string, unknown>, out: Record<string, unknown>, cs: RemovedChange[]): void {
  const get = (n: string, d: string): string => (n in values ? valueText(values[n]) || d : d)
  const unit = get('complement_tolerance_unit', 'Da')
  const tol = get('complement_tolerance', '0.02')
  const at = atOldDefault(tol, '0.02')
  let w = ''
  let by: string[] = ['complement_tolerance', 'complement_tol_factor']
  if (unit === 'auto') {
    w = at ? 'auto' : `auto:${tol}Da`
    by = ['complement_tolerance_unit', 'complement_tolerance']
  } else if (unit === 'fragment') {
    w = `${get('complement_tol_factor', '0.5')}fragment`
    by = ['complement_tolerance_unit', 'complement_tol_factor']
  } else if (!at || !atOldDefault(get('complement_tol_factor', '0.5'), '0.5')) {
    // 1.20 read a given -complement_tol_factor as a chosen window: fixed, not measured (auto by unit).
    w = `${tol}Da`
  }
  if (w === '' || holdsValue(values, 'complement_window')) return
  out.complement_window = w
  let first = true
  for (const n of by) {
    const c = cs.find((x) => x.name === n)
    if (!c) continue
    Object.assign(c, { kind: 'set', to: 'complement_window', toValue: w, reported: first })
    first = false
  }
}

/// The flag @p c (-glyco, -species or -census of 1.20) in @p values: true
/// switches its report on at the path derived from -out (auto), unless a
/// path is set (it switches the report on now); any other value turns it
/// off (a preset's base may have it on) and clears a path 1.20 ignored
/// without the flag, and says so, except the species report 1.20 also
/// wrote for -taxdb with -species_out.
function reportSwitch(c: RemovedChange, values: Record<string, unknown>, out: Record<string, unknown>): void {
  const paths = REPORT_SWITCH[c.name]
  const set = paths.filter((n) => valueText(values[n]) !== '')
  // A file of 1.20 literally named auto is ./auto since 1.21 (auto names the derived path).
  const literal = (): void => {
    for (const n of set) if (valueText(values[n]) === 'auto') out[n] = './auto'
  }
  if (c.value === 'true') {
    if (set.length) {
      c.reported = false
      literal()
    } else {
      out[paths[0]] = 'auto'
      Object.assign(c, { kind: 'set', to: paths[0], toValue: 'auto', reported: true })
    }
    return
  }
  if (set.length && c.name === 'species' && valueText(values['taxdb']) !== '') return literal()
  for (const n of paths) out[n] = ''
  if (set.length) Object.assign(c, { kind: 'cleared', cleared: set, reported: true })
}

/// The implicit shortlist recipe of 1.15.4 to 1.20 (FASTag.cpp of 1.20.1): a
/// tryptic shortlist run took each value the run did not give. 1.21 has no
/// implicit recipe (Q20), so a record of an older app gets the values its run
/// used (Q26: History Re-run runs the old run).
const RECIPE: readonly [string, ParamValue][] = [
  ['tag_length', ['4']], ['extension', '6'], ['shortlist_min_spectra', '1'], ['recon_min_length', '6'],
  ['recon_missed_cleavages', '2'], ['shortlist_gapped', 'on'], ['shortlist_max_evalue', '10']
]
/// Of the recipe's options, those the app of 1.20 sent with every run
/// (paramLayout ALWAYS_SENT): in an app record they are always given (a
/// record may leave out a value at its default; the run still sent it).
export const RECIPE_ALWAYS_SENT: readonly string[] = ['tag_length', 'extension']

/// @p values of a record of an app older than 1.21 (@p ini: an INI file of
/// the CLI, where only a value other than the default counts as given) into
/// @p out: the recipe's values where the record's run took them, and
/// -shortlist_gapped off where 1.20 ran it off (a base may have it on).
function shortlistRecipe(values: Record<string, unknown>, out: Record<string, unknown>, ini: boolean): void {
  const t = (n: string): string => valueText(values[n])
  const gapped = t('shortlist_gapped') === 'true'
  const run = ['shortlist_out', 'fasta_out', 'search_config_out'].some((n) => t(n) !== '')
  const on = run && (t('shortlist_protease') || 'trypsin') === 'trypsin' && (t('shortlist_defaults') || 'recipe') === 'recipe'
  if (!on) {
    if (!ini && t('shortlist_gapped') === 'false') out.shortlist_gapped = 'off'
    return
  }
  const given = (n: string): boolean =>
    n === 'shortlist_gapped'
      ? gapped
      : holdsValue(values, n) || (n === 'tag_length' && holdsValue(values, 'tag_lengths')) || (!ini && RECIPE_ALWAYS_SENT.includes(n))
  for (const [n, v] of RECIPE) if (!given(n)) out[n] = v
}

/// @p name is a list option whose type changed (a type:<t> row of @p rows):
/// a saved single value of it is read as a one-item list.
export function retyped(name: string, rows: readonly RemovedRow[] = REMOVED): boolean {
  return rows.some((r) => r.name === name && r.value.startsWith('type:')) && PARAMS.find((p) => p.name === name)?.type === 'string-list'
}

/// The row that applies to @p name saved as @p v: the option's own row,
/// else the row of that value. Rows of a release that is not newer than
/// @p from (the app that wrote the settings) do not apply.
function rowOf(rows: readonly RemovedRow[], name: string, v: unknown, from?: string | null): RemovedRow | undefined {
  const live = rows.filter((r) => r.name === name && olderThan(from, r.removedIn))
  return live.find((r) => r.value === '') ?? live.find((r) => r.value === valueText(v))
}

/// @p values (a saved record of parameter values) with every removed name
/// and value mapped by @p rows, and what changed, in the record's order.
/// @p from: the app version that wrote the record; none: before 1.21.
export function mapRemoved<T = ParamValue>(
  values: Record<string, T>,
  from?: string | null,
  rows: readonly RemovedRow[] = REMOVED,
  ini = false
): { values: Record<string, T | ParamValue>; changes: RemovedChange[] } {
  const out: Record<string, T | ParamValue> = { ...values }
  const changes: RemovedChange[] = []
  // percent and custom rows apply after the renames.
  const percents: [RemovedChange, string][] = []
  const custom: RemovedChange[] = []
  const reports: RemovedChange[] = []
  for (const [name, v] of Object.entries(values)) {
    const row = rowOf(rows, name, v, from)
    if (!row) continue
    const c: RemovedChange = { name, value: valueText(v), ofValue: row.value !== '', kind: 'dropped', reported: !unset(v) && (row.iniAtDefault === 'ignore' || !atOldDefault(valueText(v), row.oldDefault)), removedIn: row.removedIn }
    // A removed value goes; the option keeps its default.
    delete out[name]
    changes.push(c)
    const rule = parseRule(row.app)
    if (!rule) {
      // A rule this app cannot read: the key goes, and is said.
      c.reported = true
    } else if (rule.kind === 'rename' || rule.kind === 'replace') {
      if (c.reported && (rule.kind === 'replace' || !holdsValue(values, rule.to))) {
        out[rule.to] = v
        c.kind = 'renamed'
        c.to = rule.to
        c.toValue = v as ParamValue
      }
    } else if (rule.kind === 'set' || rule.kind === 'when' || rule.kind === 'append') {
      // append: only a true switch adds its item; any other value goes.
      const hit = rule.kind === 'when' ? valueText(v) === rule.old : rule.kind === 'append' ? valueText(v) === 'true' : !unset(v)
      if (hit) {
        if (rule.kind === 'append') appendItem(out, rule.to, rule.value)
        else out[rule.to] = targetValue(rule.to, rule.value)
        c.kind = 'set'
        c.to = rule.to
        c.toValue = rule.kind === 'append' ? rule.value : (out[rule.to] as ParamValue)
        c.reported = true
      } else if (rule.kind !== 'append') c.reported = false
    } else if (rule.kind === 'percent') percents.push([c, rule.to])
    else if (rule.kind === 'custom') (rule.handler === 'complement_window' ? custom : reports).push(c)
  }
  for (const [c, to] of percents) {
    const f = Number(c.value)
    const p = percentText(c.value)
    if (!c.reported || !(f > 0 && f <= 1) || !p || holdsValue(out, to)) continue
    out[to] = p
    Object.assign(c, { kind: 'set', to, toValue: out[to] })
  }
  if (custom.length) complementWindow(values, out, custom)
  for (const c of reports) reportSwitch(c, values, out)
  // An INI of 1.21 has no -shortlist_defaults; one of 1.14 to 1.20 always has.
  if (olderThan(from, '1.21') && (!ini || 'shortlist_defaults' in values)) shortlistRecipe(values, out, ini)
  for (const [k, v] of Object.entries(out)) if (retyped(k, rows) && (typeof v === 'string' || typeof v === 'number')) out[k] = valueText(v) === '' ? [] : [valueText(v)]
  return { values: out, changes }
}

/// The most options the line names; the rest are counted.
const NAMED = 6

const optionText = (c: RemovedChange): string => (c.ofValue ? `-${c.name} ${c.value}` : `-${c.name}`)

/// The one line that says what @p changes did, or '' when there is nothing
/// to say: "Settings from an older FASTag: -progress renamed to
/// -progress_events; dropped (removed in 1.21): -label_format, -diversity."
export function removedSummary(changes: readonly RemovedChange[]): string {
  const said = changes.filter((c) => c.reported)
  if (!said.length) return ''
  // Renamed, then set, cleared, dropped; each by name (as removed.rs, whose
  // records keep no key order).
  const rank = { renamed: 0, set: 1, cleared: 2, dropped: 3 }
  const order = [...said].sort((a, b) => rank[a.kind] - rank[b.kind] || (a.name < b.name ? -1 : a.name > b.name ? 1 : 0))
  const shown = order.slice(0, NAMED)
  const parts: string[] = []
  for (const c of shown) {
    if (c.kind === 'renamed') parts.push(`${optionText(c)} renamed to -${c.to}`)
    else if (c.kind === 'set') parts.push(`${optionText(c)} is now -${c.to}${c.toValue === true ? '' : ` ${valueText(c.toValue)}`}`)
    else if (c.kind === 'cleared') parts.push(`${(c.cleared ?? []).map((n) => `-${n}`).join(', ')} cleared (ignored without -${c.name})`)
  }
  const dropped = shown.filter((c) => c.kind === 'dropped')
  for (const v of [...new Set(dropped.map((c) => c.removedIn))])
    parts.push(`dropped (removed in ${v}): ${dropped.filter((c) => c.removedIn === v).map(optionText).join(', ')}`)
  const more = order.length - shown.length
  return `Settings from an older FASTag: ${parts.join('; ')}${more ? ` and ${more} more` : ''}.`
}
