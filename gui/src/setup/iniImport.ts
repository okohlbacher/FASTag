// Import settings (B-2 of the 1.16.5 UI test): a TOPP INI of FASTag (the
// CLI's -write_ini, or the app's own Export INI…) read into the form, and a
// preset file (Export preset…) read back as a preset. Pure, for vitest; the
// file is read by the backend (ini.rs settings_file_read).
//
// What an INI holds is checked against the parameters this app knows
// (params.generated.json) and the form's own rules (invalidBecause): an
// unknown name, a value the CLI would refuse, and a parameter the form does
// not set (the app's own, or one removed from the CLI) are not taken, and
// the report names each. Only values that differ from FASTag's defaults
// count as imported: an INI of -write_ini lists every parameter. A name or
// value removed from the CLI is mapped first (removedOptions.ts), and the
// report says what became of it in one line.

import type { ParamValue } from '../ParamField'
import { PARAM_BY_NAME, RENDERED, humanName, invalidBecause } from '../paramLayout'
import { readPreset, sameSetting, type StoredPreset } from './presetDiff'
import { REMOVED, mapRemoved, removedSummary, retyped, type RemovedChange } from './removedOptions'
import { APP_VERSION } from '../releaseAssets'
import manifest from '../params.generated.json'

/// The defaults -write_ini writes, before the app's overrides (threads: the
/// INI says TOPPBase's 1, the tool's own default is 0): a value equal to one
/// is no choice of the user's.
const WRITTEN: ReadonlyMap<string, unknown> = new Map((manifest.params as { name: string; default: unknown }[]).map((p) => [p.name, p.default]))

/// One ITEM or ITEMLIST of the INI's FASTag node.
export interface IniEntry {
  name: string
  value: string | string[]
  type: string
}

export interface IniParse {
  /// The tool the INI is for (the NODE under PARAMETERS) and its version item.
  tool: string | null
  version: string | null
  entries: IniEntry[]
  /// Why the file could not be read as a TOPP INI; null when it could.
  error: string | null
}

const decode = (s: string | null): string => s ?? ''

/// Read @p xml as a TOPP INI: the items of its tool node's instance (NODE
/// "1", or the first instance), and the tool node's own items (version).
/// A nested NODE is a section: its items are named section:item, which no
/// FASTag parameter is, so the report lists them as unknown.
export function parseIni(xml: string): IniParse {
  const none: IniParse = { tool: null, version: null, entries: [], error: null }
  let doc: Document
  try {
    doc = new DOMParser().parseFromString(xml, 'application/xml')
  } catch {
    return { ...none, error: 'not an XML file' }
  }
  if (doc.getElementsByTagName('parsererror').length) return { ...none, error: 'not a well-formed XML file' }
  const root = doc.documentElement
  if (!root || root.tagName !== 'PARAMETERS') return { ...none, error: 'not a TOPP parameter file (no PARAMETERS element)' }
  const toolNode = [...root.children].find((c) => c.tagName === 'NODE')
  if (!toolNode) return { ...none, error: 'no tool section in the file' }
  const tool = toolNode.getAttribute('name')
  const version = [...toolNode.children].find((c) => c.tagName === 'ITEM' && c.getAttribute('name') === 'version')?.getAttribute('value') ?? null
  const instance = [...toolNode.children].find((c) => c.tagName === 'NODE' && c.getAttribute('name') === '1') ?? [...toolNode.children].find((c) => c.tagName === 'NODE')
  const entries: IniEntry[] = []
  const walk = (node: Element, prefix: string): void => {
    for (const c of node.children) {
      const name = `${prefix}${decode(c.getAttribute('name'))}`
      if (c.tagName === 'ITEM') entries.push({ name, value: decode(c.getAttribute('value')), type: decode(c.getAttribute('type')) })
      else if (c.tagName === 'ITEMLIST')
        entries.push({ name, value: [...c.children].filter((x) => x.tagName === 'LISTITEM').map((x) => decode(x.getAttribute('value'))), type: decode(c.getAttribute('type')) })
      else if (c.tagName === 'NODE') walk(c, `${name}:`)
    }
  }
  if (instance) walk(instance, '')
  // A tool section without parameters: no settings to take (review round 1).
  if (!entries.length) return { ...none, tool, version, error: 'no parameters in the file' }
  return { tool, version, entries, error: null }
}

/// What an import takes and leaves.
export interface IniImport {
  /// The form's values: FASTag's defaults with the INI's taken values.
  values: Record<string, ParamValue>
  /// The settings taken that differ from FASTag's defaults, by name.
  changed: string[]
  /// The spectra and tags output the INI names (empty: none).
  input: string
  out: string
  /// Not taken: no FASTag parameter of this app has the name.
  unknown: string[]
  /// Removed from the CLI: renamed, replaced or dropped (removedOptions.ts).
  removed: RemovedChange[]
  /// Not taken: a value the CLI would refuse, and why.
  invalid: { name: string; value: string; why: string }[]
  /// Not taken: a parameter the form does not set (the app's own, or not
  /// shown), when the INI gives it a value other than the default.
  notInForm: string[]
  /// The tool and version the INI names, when it is not this FASTag's.
  otherTool: string | null
  version: string | null
}

/// Parameters the app sets itself on every run: an INI's value of them is
/// neither taken nor worth a line (Export INI leaves progress_events and
/// params_out out; -progress until 1.20).
const APP_SET = new Set(['progress', 'progress_events', 'params_out', 'no_progress', 'log', 'debug', 'version', 'force', 'test', 'in', 'out'])

/// The form's value of @p e for parameter @p name. A number the CLI writes
/// in its own notation (8.0e-03) reads as the form writes it (0.008).
function formValue(name: string, e: IniEntry): ParamValue | null {
  const spec = PARAM_BY_NAME.get(name)!
  if (spec.type === 'bool') {
    // Only what TOPP writes: true or false (review rounds 1 and 2: "ture",
    // an empty value or a list is no false).
    if (Array.isArray(e.value)) return null
    const b = e.value.trim().toLowerCase()
    return b === 'true' ? true : b === 'false' ? false : null
  }
  if (spec.type === 'string-list') return Array.isArray(e.value) ? e.value : String(e.value) === '' ? [] : [String(e.value)]
  // A list for a single value (round 2): refused, not joined.
  if (Array.isArray(e.value)) return null
  const v = String(e.value)
  if (spec.type === 'double' && /e/i.test(v) && Number.isFinite(Number(v))) return String(Number(v))
  return v
}

/// The import of @p p into a form whose FASTag defaults are @p defaults
/// (useSession initialValues): see IniImport.
export function iniToValues(p: IniParse, defaults: Record<string, ParamValue>): IniImport {
  const values = { ...defaults }
  const r: IniImport = {
    values,
    changed: [],
    input: '',
    out: '',
    unknown: [],
    removed: [],
    invalid: [],
    notInForm: [],
    otherTool: p.tool && p.tool !== 'FASTag' ? p.tool : null,
    version: p.version
  }
  const rendered = new Set(RENDERED)
  for (const e of mappedEntries(p.entries, r)) {
    if (e.name === 'in' || e.name === 'out') {
      // A list for one path (round 3): refused, said.
      if (Array.isArray(e.value)) {
        r.invalid.push({ name: e.name, value: e.value.join(', '), why: 'a list where one value is expected' })
        continue
      }
      const v = e.value.trim()
      if (e.name === 'in') r.input = v
      else r.out = v
      continue
    }
    const spec = PARAM_BY_NAME.get(e.name)
    if (!spec) {
      r.unknown.push(e.name)
      continue
    }
    const v = formValue(e.name, e)
    if (APP_SET.has(e.name)) continue
    if (v === null) {
      r.invalid.push({ name: e.name, value: Array.isArray(e.value) ? e.value.join(', ') : String(e.value), why: PARAM_BY_NAME.get(e.name)?.type === 'bool' ? 'not true or false' : 'a list where one value is expected' })
      continue
    }
    if (!rendered.has(e.name)) {
      if (!sameSetting(e.name, v, values[e.name]) && !sameSetting(e.name, v, WRITTEN.get(e.name))) r.notInForm.push(e.name)
      continue
    }
    const why = invalidBecause(spec, v)
    if (why) {
      r.invalid.push({ name: e.name, value: Array.isArray(v) ? v.join(', ') : String(v), why })
      continue
    }
    // At the default: the form keeps its own text of it (20.0, not 20).
    if (sameSetting(e.name, v, values[e.name]) || sameSetting(e.name, v, WRITTEN.get(e.name))) continue
    r.changed.push(e.name)
    values[e.name] = v
  }
  return r
}

/// @p entries with the removed names and values mapped (removedOptions.ts),
/// in their order; what changed goes to @p r.removed. A renamed or replaced
/// option takes the place of the old one. Mapped whatever FASTag version the
/// INI names: the CLI refuses a removed name in any INI.
function mappedEntries(entries: IniEntry[], r: IniImport): IniEntry[] {
  const saved: Record<string, string | string[]> = Object.fromEntries(entries.map((e) => [e.name, e.value]))
  const m = mapRemoved(saved, null, REMOVED, true)
  if (!m.changes.length) return entries
  r.removed = m.changes
  const asIni = (v: ParamValue | string | string[]): string | string[] => (typeof v === 'boolean' ? String(v) : v)
  const added = new Set<string>()
  const out: IniEntry[] = []
  for (const e of entries) {
    if (e.name in m.values) {
      const v = m.values[e.name]
      out.push(v === e.value ? e : { ...e, value: asIni(v) })
      continue
    }
    const to = m.changes.find((c) => c.name === e.name)?.to
    if (to && !(to in saved) && !added.has(to)) {
      added.add(to)
      out.push({ name: to, value: asIni(m.values[to]), type: '' })
    }
  }
  return out
}

/// The report of an import, in words: one line of what was taken, then
/// one per kind of what was not.
export function importReport(file: string, r: IniImport): { taken: string; notTaken: string[] } {
  const n = r.changed.length
  const taken = `${file}: ${n === 0 ? 'every setting is at FASTag’s default' : `${n} ${n === 1 ? 'setting differs' : 'settings differ'} from FASTag’s defaults`}${r.input ? `; spectra ${r.input}` : ''}.`
  const notTaken: string[] = []
  if (r.otherTool) notTaken.push(`The file is for ${r.otherTool}, not FASTag: only the names FASTag knows were read.`)
  const removed = removedSummary(r.removed)
  if (removed) notTaken.push(removed)
  if (r.unknown.length) notTaken.push(`Not taken, unknown to this FASTag: ${r.unknown.join(', ')}.`)
  for (const x of r.invalid) notTaken.push(`Not taken: ${humanName(x.name)} “${x.value}” (${x.why}).`)
  if (r.notInForm.length) notTaken.push(`Not taken, not set in the app: ${r.notInForm.join(', ')}.`)
  return { taken, notTaken }
}

/// The preset file Export preset… writes: its name, the app that wrote it,
/// and the preset as the settings store keeps it (presetDiff.ts StoredPreset),
/// with the version of the app that wrote the file (its options are this
/// app's: a preset is read with its removed options mapped).
export interface PresetFile {
  fastagPreset: 1
  name: string
  preset: StoredPreset
}

export function presetFileText(name: string, preset: StoredPreset): string {
  const f: PresetFile = { fastagPreset: 1, name, preset: { ...preset, appVersion: APP_VERSION } }
  return `${JSON.stringify(f, null, 2)}\n`
}

/// A preset file read back: its name and preset, every value checked as an
/// INI's is (unknown names and refused values are dropped and reported), its
/// removed options mapped first (@p removed: the line that says so, or '').
export function parsePresetFile(text: string): { name: string; preset: StoredPreset; dropped: string[]; removed: string } | { error: string } {
  let raw: unknown
  try {
    raw = JSON.parse(text)
  } catch {
    return { error: 'not a preset file (not JSON)' }
  }
  const o = raw as Partial<PresetFile> | null
  if (!o || typeof o !== 'object' || o.fastagPreset !== 1 || typeof o.name !== 'string' || !o.name.trim()) return { error: 'not a FASTag preset file' }
  const read = readPreset(o.preset)
  if (!read) return { error: 'the preset in the file cannot be read' }
  const p = read.preset
  // A workflow this app does not know is no FASTag defaults (round 2).
  const base = (o.preset as unknown as { base?: unknown }).base
  if (typeof base === 'string' && base !== 'defaults' && p.base !== base && p.base === 'defaults') return { error: `the preset is for a workflow this FASTag does not know (${base})` }
  // Each value as the file has it, of the parameter's own type (review
  // round 1: a list given as a string, a number as a switch, an object).
  // A v2 preset's diff, or a v1 preset's values as they are (round 2).
  const stored = o.preset as unknown as { v?: unknown; diff?: Record<string, unknown> }
  const given = (stored.v === 2 && stored.diff ? stored.diff : (stored as Record<string, unknown>)) as Record<string, unknown>
  const typed = (k: string, v: unknown): boolean => {
    const t = PARAM_BY_NAME.get(k)?.type
    if (t === 'bool') return typeof v === 'boolean'
    // A single value of an option that became a list (-tag_length of 1.20).
    if (t === 'string-list') return (Array.isArray(v) && v.every((x) => typeof x === 'string')) || (retyped(k) && (typeof v === 'string' || typeof v === 'number'))
    // A number only for a number (round 3: a path given as 123 is no path).
    if (t === 'int' || t === 'double') return typeof v === 'string' || typeof v === 'number'
    return typeof v === 'string'
  }
  // A removed option is said in the removed line, not dropped; the option
  // it became is checked as the file gives the old one (a rename), or as
  // the mapping set it.
  const mapped = new Set(read.changes.map((c) => c.name))
  const renamedFrom = new Map(read.changes.filter((c) => c.kind === 'renamed').map((c) => [c.to!, c.name]))
  const asGiven = (k: string): unknown => (k in given ? given[k] : renamedFrom.has(k) ? given[renamedFrom.get(k)!] : p.diff[k])
  const dropped: string[] = Object.keys(given).filter((k) => !(k in p.diff) && !mapped.has(k))
  const diff: Record<string, ParamValue> = {}
  for (const [k, v] of Object.entries(p.diff)) {
    const spec = PARAM_BY_NAME.get(k)
    if (!spec || !RENDERED.includes(k) || !typed(k, asGiven(k)) || invalidBecause(spec, v)) {
      dropped.push(k)
      continue
    }
    diff[k] = v
  }
  return { name: o.name.trim(), preset: { ...p, diff }, dropped, removed: removedSummary(read.changes) }
}
