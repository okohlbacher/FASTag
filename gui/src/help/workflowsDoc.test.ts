// @ts-nocheck -- test-only file; uses node APIs outside the app tsconfig
// doc/GUI-WORKFLOWS.md against the app (1.16.5 UI test, B-5): the parts of
// the spec that list what the app has are generated from the app's own
// tables, between `<!-- generated:<name> -->` markers, and this test fails
// when they drift. `UPDATE_DOCS=1 npx vitest run src/help/workflowsDoc.test.ts`
// rewrites them.
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { describe, expect, it } from 'vitest'
import manifest from '../params.generated.json'
import { ALWAYS_SENT, PARAMS, SECTIONS, UNIT_PARAMS, dependsOf, humanName, masters, uiOf, valueOfUnit } from '../paramLayout'
import { advancedParams, ownerOf, WIRED } from '../setup/SetupForm'
import { COMMON_BLOCK, STANDS_IN, stepTwoDependents } from '../setup/inputs'
import { INSTRUMENTS, presetText } from '../setup/presets'
import { PRODUCTS } from '../setup/products'
import { TASKS, TASK_GROUPS, TILE_ORDER, LANDING_TASK, taskById, type Task } from '../setup/tasks'

const FILE = join(__dirname, '..', '..', '..', 'doc', 'GUI-WORKFLOWS.md')

/// The workflow numbers of the spec (section 1).
export const W: Record<string, string> = {
  'export-tags': 'W1',
  'run-qc': 'W2',
  'mass-shift': 'W3',
  species: 'W4',
  'db-reduction': 'W5',
  triage: 'W6',
  characterize: 'W7'
}
const ws = (ts: Task[]): string => ts.map((t) => W[t.id]).sort().join(', ')
const code = (n: string): string => `\`${n}\``
const COMMON = COMMON_BLOCK

/// Where @p name is in the window, per workflow.
function where(name: string): string {
  const ui = uiOf(name)
  if (ui.hidden) return `hidden: ${ui.hidden}`
  const parts: string[] = []
  if (COMMON.includes(name)) parts.push(name === 'fixed_modifications' ? 'Inputs › About these spectra (all)' : 'Instrument preset, Inputs › About these spectra (all)')
  const req = TASKS.filter((t) => t.required?.includes(name))
  // The Filter database stands in for the Protein database (STANDS_IN).
  const standsIn = Object.entries(STANDS_IN).filter(([, v]) => v === name).map(([k]) => k)
  for (const k of standsIn) {
    const ts = TASKS.filter((t) => t.required?.includes(k) || t.openInputs?.includes(k))
    if (ts.length) parts.push(`Inputs, stands in for ${humanName(k)} (${ws(ts)})`)
  }
  // The Mass-shift survey's database is one required choice (your FASTA, a
  // shipped proteome or none), not an optional input or an About field.
  const DB_CHOICE = ['recon_fasta', 'recon_proteome']
  const choice = TASKS.filter((t) => t.dbOptional && DB_CHOICE.includes(name))
  const opt = TASKS.filter((t) => t.optionalInputs?.includes(name) && !choice.includes(t))
  const about = TASKS.filter((t) => t.about?.includes(name) && !choice.includes(t))
  if (req.length) parts.push(`Inputs, required (${ws(req)})`)
  if (choice.length) parts.push(`Inputs, the Protein database choice (${ws(choice)})`)
  if (opt.length) parts.push(`Inputs, optional (${ws(opt)})`)
  if (about.length) parts.push(`Inputs › About these spectra (${ws(about)})`)
  const basic = TASKS.filter((t) => t.basic.includes(name))
  if (basic.length) parts.push(`Settings (${ws(basic)})`)
  const prod = PRODUCTS.find((p) => p.param === name)
  if (prod) {
    const own = TASKS.filter((t) => t.outputs.includes(name))
    parts.push(`output “${prod.label}”${own.length ? ` (${ws(own)})` : ''}`)
  }
  const wiredBy = PRODUCTS.filter((p) => p.flag === name || (p.also && name in p.also))
  if (wiredBy.length) parts.push(`set by ${wiredBy.map((p) => `“${p.label}”`).join(', ')}`)
  if (UNIT_PARAMS.has(name)) parts.push(`the unit beside ${humanName(valueOfUnit(name)!)}`)
  const owner = WIRED.has(name) ? null : ownerOf(name)
  if (owner?.revealCount) parts.push('Spectra to read › Custom count…')
  // Where Advanced shows it, as SetupForm lays Advanced out per workflow.
  const adv = TASKS.filter((t) => advancedParams(t).includes(name))
  if (adv.length) parts.push(`Advanced (${adv.length === TASKS.length ? 'all' : ws(adv)})`)
  // Under an input of step 2 once that input is set (Shortest tag matched
  // under the Filter database).
  const under = TASKS.flatMap((t) => [...stepTwoDependents(t, [name]).keys()].map((k) => [t, k] as const))
  for (const k of [...new Set(under.map(([, k]) => k))])
    parts.push(`Inputs, under ${humanName(k)} once set (${ws(under.filter(([, x]) => x === k).map(([t]) => t))})`)
  // Each dependency must hold; within one, any of its settings will do.
  // A dependency's own words (`say`, "Accept hits set to q-value") name the
  // value it needs; else its settings, any of which will do.
  const needs = dependsOf(name)
    .filter((d) => !d.replaced)
    .map((d) => (d.say ? d.say : masters(d).map(humanName).join(' or ')))
    .map((t, _, all) => (all.length > 1 && / or /.test(t) ? `(${t})` : t))
  if (needs.length) parts.push(`needs ${needs.join(' and ')}`)
  // An inverted dependency: inert while the setting that replaces it is on.
  const replaced = dependsOf(name).filter((d) => d.replaced)
  if (replaced.length) parts.push(`inert while ${replaced.flatMap((d) => masters(d).map(humanName)).join(' or ')} is set`)
  return parts.join('; ')
}

/// The values the workflows set for @p name.
function setBy(name: string): string {
  return TASKS.filter((t) => name in t.values)
    .map((t) => `${W[t.id]} ${String(t.values[name])}`)
    .sort()
    .join(', ')
}

export function paramTable(): string {
  const rows: string[] = ['| Advanced heading (home) | Parameter | Field | Where it is | Set by the workflow |', '|---|---|---|---|---|']
  const home = (h: string): string => (h === 'common' ? 'all' : h === 'global' ? 'global' : W[h])
  for (const s of SECTIONS) for (const n of s.params) rows.push(`| ${s.title} (${home(s.home)}) | ${code(n)} | ${humanName(n)} | ${where(n)} | ${setBy(n)} |`)
  const inForm = new Set(SECTIONS.flatMap((s) => s.params))
  for (const p of PARAMS) if (!inForm.has(p.name)) rows.push(`| not in the form | ${code(p.name)} | ${humanName(p.name)} | ${where(p.name)} | ${setBy(p.name)} |`)
  return rows.join('\n')
}

export function countLine(): string {
  const n = manifest.params.length
  const inForm = SECTIONS.reduce((a, s) => a + s.params.length, 0)
  return `The manifest (\`gui/src/params.generated.json\`, written from FASTag's own parameter list by \`npm run params\`) has ${n} parameters: ${inForm} in the form, in ${SECTIONS.length} groups (the Advanced headings), and ${n - inForm} not in the form. A run sends the ${ALWAYS_SENT.size} parameters the form had before the workflows (\`ALWAYS_SENT\` in \`paramLayout.ts\`) at their value unless they are inert (a setting whose prerequisite is off), every other one only when it differs from FASTag's default.`
}

export function tileTable(): string {
  const rows = ['| Tile (in step 1 order) | # | Group | Blurb |', '|---|---|---|---|']
  for (const id of TILE_ORDER) {
    const t = taskById(id)!
    const marks = [id === LANDING_TASK ? 'selected at start' : '', t.recommended ? '“Start here”' : ''].filter(Boolean).join(', ')
    rows.push(`| **${t.label}**${marks ? ` (${marks})` : ''} | ${W[id]} | ${TASK_GROUPS.find((g) => g.id === t.group)!.title} | ${t.blurb} |`)
  }
  return rows.join('\n')
}

export function presetList(): string {
  const ions = (p: (typeof INSTRUMENTS)[number]): string =>
    p.ions === 'auto' ? `c/z ions for electron-activated spectra (\`ion_series auto\`), hybrid spectra ${p.hybrid === 'both' ? 'as b/y and c/z (`ion_series_hybrid both`)' : 'as b/y'}` : 'b/y ions'
  return INSTRUMENTS.map((p) => `- ${presetText(p)}: ${ions(p)}`).concat('- Custom: the tolerance and its unit as fields').join('\n')
}

export function settingsTable(): string {
  const rows = ['| W | Workflow | Inputs › About these spectra (besides Instrument, Fixed modifications) | Required inputs | Optional inputs | Settings (step 3) |', '|---|---|---|---|---|---|']
  const list = (xs?: string[]): string => (xs && xs.length ? xs.map((n) => `${humanName(n)} (${code(n)})`).join(', ') : '–')
  for (const t of [...TASKS].sort((a, b) => W[a.id].localeCompare(W[b.id]))) {
    const db = (xs?: string[]): string[] | undefined => (t.dbOptional ? xs?.filter((n) => n !== 'recon_fasta' && n !== 'recon_proteome') : xs)
    rows.push(`| ${W[t.id]} | ${t.label} | ${list(db(t.about))} | ${t.dbOptional ? 'Protein database, one choice: your FASTA or a shipped proteome by its name (`recon_fasta`), or none (tags only)' : list(t.required)} | ${list(db(t.optionalInputs))} | ${list(t.basic)} |`)
  }
  return rows.join('\n')
}

const BLOCKS: Record<string, () => string> = { 'param-count': countLine, tiles: tileTable, presets: presetList, settings: settingsTable, params: paramTable }

/// @p doc with every generated block replaced by what the app has now.
export function regenerate(doc: string): string {
  let out = doc
  for (const [name, gen] of Object.entries(BLOCKS)) {
    const re = new RegExp(`(<!-- generated:${name} -->\\n)(?:[\\s\\S]*?\\n)?(<!-- /generated:${name} -->)`)
    if (out.split(`<!-- generated:${name} -->`).length !== 2 || out.split(`<!-- /generated:${name} -->`).length !== 2)
      throw new Error(`doc/GUI-WORKFLOWS.md must have exactly one generated:${name} block`)
    if (!re.test(out)) throw new Error(`doc/GUI-WORKFLOWS.md has no generated:${name} block`)
    out = out.replace(re, (_m, a: string, b: string) => `${a}${gen()}\n${b}`)
  }
  return out
}

describe('doc/GUI-WORKFLOWS.md describes the app (B-5)', () => {
  if (process.env.UPDATE_DOCS) writeFileSync(FILE, regenerate(readFileSync(FILE, 'utf8')))
  const doc = readFileSync(FILE, 'utf8')

  it('its generated blocks are what the app has', () => {
    expect(doc).toBe(regenerate(doc))
  })

  it('names the manifest count everywhere it gives one', () => {
    const n = manifest.params.length
    for (const m of doc.matchAll(/\b(\d{3}) param(?:eter)?s\b|\ball (\d{3})\b/g)) expect(Number(m[1] ?? m[2]), m[0]).toBe(n)
  })

  it('the values table of section 1 has every value each workflow sets', () => {
    const table = doc.slice(doc.indexOf('### Values each workflow sets'), doc.indexOf('## 2. Parameters per workflow'))
    for (const t of TASKS) {
      const row = table.split('\n').find((l) => l.startsWith(`| ${W[t.id]} |`)) ?? ''
      // The values the row states, before its first remark in brackets.
      const cell = row.split('|')[2] ?? ''
      const stated = [...cell.split(' (')[0].matchAll(/`([a-z_]+)(?: ([^`]+))?`/g)].map((m) => [m[1], m[2]] as const)
      const own = Object.entries(t.values).filter(([k]) => k !== 'threads')
      expect(stated.map(([k]) => k).sort(), W[t.id]).toEqual(own.map(([k]) => k).sort())
      for (const [k, v] of stated) {
        const want = String(t.values[k])
        // Output files are named after the run: the doc names the option only.
        if (/\.(tsv|fasta|json|params)$/.test(want)) expect(v, `${W[t.id]} ${k}`).toBeUndefined()
        else expect(v, `${W[t.id]} ${k}`).toBe(want)
      }
    }
    // 1.21: no implicit recipe in the CLI, stated in the W5 row.
    const w5 = table.split('\n').find((l) => l.startsWith('| W5 |')) ?? ''
    expect(w5).toContain('Since 1.21 the CLI has no implicit recipe')
    // threads is the same in every workflow and stated once, in the shared
    // row, with progress_events (-progress until 1.20), which the app always sends.
    const all = table.split('\n').find((l) => l.startsWith('| all run workflows |')) ?? ''
    const threads = new Set(TASKS.map((t) => String(t.values.threads)))
    expect([...threads]).toEqual(['0'])
    const stated = all.split('|')[2]?.replace(/\([^)]*\)/g, '') ?? ''
    expect([...stated.matchAll(/`([a-z_]+) ([^`]+)`/g)].map((m) => `${m[1]} ${m[2]}`)).toEqual(['threads 0', 'progress_events true'])
  })

  it('a duplicated generated block is refused', () => {
    const twice = doc.replace('<!-- /generated:presets -->', '<!-- /generated:presets -->\n<!-- generated:presets -->\n- stale\n<!-- /generated:presets -->')
    expect(() => regenerate(twice)).toThrow(/exactly one generated:presets/)
  })

  it('2.4 names every global group', () => {
    const para = doc.slice(doc.indexOf('2. **Global**'), doc.indexOf('3. **Other analyses**'))
    // Oxford spelling in the doc whichever the code's title has.
    const ox = (t: string): string => t.replace(/analyzer/g, 'analyser')
    for (const s of SECTIONS.filter((x) => x.home === 'global')) expect(ox(para.replace(/\s+/g, ' ')), s.title).toContain(ox(s.title))
  })

  it('every Advanced heading and every parameter is in it', () => {
    for (const s of SECTIONS) expect(doc, s.title).toContain(`| ${s.title} (`)
    for (const p of PARAMS) expect(doc, p.name).toContain(`| ${code(p.name)} |`)
  })
})
