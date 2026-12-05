// Settings of an older FASTag (1.21, owner decisions Q25 and Q26): the CLI
// stops with exit 6 on a removed option name or value, so the app maps what
// it saved before (last-used values, presets, an imported INI, a History
// record) by data/cli/removed-options.tsv, which gen-params.mjs copies into
// params.generated.json as `removed`. history.rs maps a Re-run the same way
// (removed.rs); both say what changed in one line.
//
// The column app of a row says what becomes of a saved value:
//   drop                       the key goes; the default applies
//   rename:<new>               the value moves to <new>, unless <new> is set
//                              too: then <new> stays and the old key goes
//   set:<new>=<value>          a value that is not empty or false becomes
//                              <new> = <value>; an empty or false one goes
//   when:<old>:<new>=<value>   the value <old> becomes <new> = <value>; any
//                              other value (the old default) goes
// A row with a value applies only when the saved value is that value.
// A key that goes is named in the line unless its value was empty or false.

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
}

export const REMOVED: readonly RemovedRow[] = (manifest as { removed?: RemovedRow[] }).removed ?? []

/// What became of one saved key.
export interface RemovedChange {
  name: string
  /// The saved value, as text (a switch as true or false).
  value: string
  /// The row is about a value of the option, not the option itself.
  ofValue: boolean
  kind: 'renamed' | 'set' | 'dropped'
  /// renamed and set: the option that holds it now, and its value.
  to?: string
  toValue?: ParamValue
  /// Named in the summary line (not an empty or false value that went).
  reported: boolean
  removedIn: string
}

const BOOL = new Set((manifest.params as { name: string; type: string }[]).filter((p) => p.type === 'bool').map((p) => p.name))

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
  | { kind: 'set'; to: string; value: string }
  | { kind: 'when'; old: string; to: string; value: string }

export function parseRule(app: string): Rule | null {
  if (app === 'drop') return { kind: 'drop' }
  let m = /^rename:([a-z0-9_]+)$/.exec(app)
  if (m) return { kind: 'rename', to: m[1] }
  m = /^set:([a-z0-9_]+)=(.*)$/.exec(app)
  if (m) return { kind: 'set', to: m[1], value: m[2] }
  m = /^when:(.*?):([a-z0-9_]+)=(.*)$/.exec(app)
  if (m) return { kind: 'when', old: m[1], to: m[2], value: m[3] }
  return null
}

/// The value <new> = <value> of a set or when rule sets: a switch as true
/// or false (an option this app does not know: "true" and "false" too).
function targetValue(name: string, v: string): ParamValue {
  if (BOOL.has(name) || !(manifest.params as { name: string }[]).some((p) => p.name === name)) {
    if (v === 'true') return true
    if (v === 'false') return false
  }
  return v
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
  rows: readonly RemovedRow[] = REMOVED
): { values: Record<string, T | ParamValue>; changes: RemovedChange[] } {
  const out: Record<string, T | ParamValue> = { ...values }
  const changes: RemovedChange[] = []
  for (const [name, v] of Object.entries(values)) {
    const row = rowOf(rows, name, v, from)
    if (!row) continue
    const c: RemovedChange = { name, value: valueText(v), ofValue: row.value !== '', kind: 'dropped', reported: !unset(v) && !atOldDefault(valueText(v), row.oldDefault), removedIn: row.removedIn }
    // A removed value goes; the option keeps its default.
    delete out[name]
    const rule = parseRule(row.app)
    if (rule?.kind === 'rename') {
      if (!(rule.to in values)) {
        out[rule.to] = v
        c.kind = 'renamed'
        c.to = rule.to
        c.toValue = v as ParamValue
      }
    } else if (rule?.kind === 'set' || rule?.kind === 'when') {
      const hit = rule.kind === 'set' ? !unset(v) : valueText(v) === rule.old
      if (hit) {
        out[rule.to] = targetValue(rule.to, rule.value)
        c.kind = 'set'
        c.to = rule.to
        c.toValue = out[rule.to] as ParamValue
        c.reported = true
      } else c.reported = false
    } else if (!rule) {
      // A rule this app cannot read: the key goes, and is said.
      c.reported = true
    }
    changes.push(c)
  }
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
  // Renamed, then set, then dropped; each by name (as removed.rs, whose
  // records keep no key order).
  const rank = { renamed: 0, set: 1, dropped: 2 }
  const order = [...said].sort((a, b) => rank[a.kind] - rank[b.kind] || (a.name < b.name ? -1 : a.name > b.name ? 1 : 0))
  const shown = order.slice(0, NAMED)
  const parts: string[] = []
  for (const c of shown) {
    if (c.kind === 'renamed') parts.push(`${optionText(c)} renamed to -${c.to}`)
    else if (c.kind === 'set') parts.push(`${optionText(c)} is now -${c.to}${c.toValue === true ? '' : ` ${valueText(c.toValue)}`}`)
  }
  const dropped = shown.filter((c) => c.kind === 'dropped')
  for (const v of [...new Set(dropped.map((c) => c.removedIn))])
    parts.push(`dropped (removed in ${v}): ${dropped.filter((c) => c.removedIn === v).map(optionText).join(', ')}`)
  const more = order.length - shown.length
  return `Settings from an older FASTag: ${parts.join('; ')}${more ? ` and ${more} more` : ''}.`
}
