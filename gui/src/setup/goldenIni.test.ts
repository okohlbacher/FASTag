// Golden INIs (1.21, Q25): the INI -write_ini of each FASTag release since
// 1.11 wrote, and the CTD of 1.20.0, imported as Import settings… reads them
// (iniImport.ts). A name or value removed from the CLI is mapped and said in
// one line (removedOptions.ts), never "unknown to this FASTag"; no other name
// is unknown.

import { describe, expect, it } from 'vitest'
import { REMOVED, removedSummary, valueText } from './removedOptions'
import { importReport, iniToValues, parseIni } from './iniImport'
import { initialValues } from './useSession'

const FILES = import.meta.glob('../fixtures/ini/fastag-*', { query: '?raw', import: 'default', eager: true }) as Record<string, string>

/// The TOPP parameters of @p text: an INI as it is; a CTD's PARAMETERS
/// element (the CTD wraps it in its tool element).
function parametersOf(file: string, text: string): string {
  if (!file.endsWith('.ctd')) return text
  const a = text.indexOf('<PARAMETERS')
  const b = text.indexOf('</PARAMETERS>')
  return `<?xml version="1.0" encoding="UTF-8"?>\n${text.slice(a, b + '</PARAMETERS>'.length)}`
}

const TABLE = new Set(REMOVED.map((r) => r.name))

describe('golden INIs', () => {
  const files = Object.keys(FILES).sort()
  it('holds an INI of each release since 1.11 and the CTD of 1.20.0', () => {
    // 1.21.3: + 1.21.2 (its alkylation_alias_budget, removed in 1.21.3, is mapped)
    expect(files.length).toBe(13)
    expect(files.some((f) => f.endsWith('.ctd'))).toBe(true)
  })

  it.each(files)('%s imports with every removed option mapped and said, and nothing unknown', (file) => {
    const p = parseIni(parametersOf(file, FILES[file]))
    expect(p.error).toBeNull()
    expect(p.tool).toBe('FASTag')
    const r = iniToValues(p, initialValues())
    // The removed options and values in the file.
    const present = REMOVED.filter((x) => p.entries.some((e) => e.name === x.name && (!x.value || valueText(e.value) === x.value))).map((x) => x.name)
    expect(r.unknown.filter((n) => TABLE.has(n))).toEqual([])
    expect(r.removed.map((c) => c.name).sort()).toEqual([...new Set(present)].sort())
    const rep = importReport('x.ini', r)
    const line = removedSummary(r.removed)
    if (r.removed.some((c) => c.reported)) expect(rep.notTaken).toContain(line)
    for (const n of Object.keys(r.values)) expect(TABLE.has(n) && !REMOVED.some((x) => x.name === n && x.value), n).toBe(false)
    for (const x of REMOVED) if (x.value) expect(valueText(r.values[x.name]), x.name).not.toBe(x.value)
    // Nothing else is unknown: a name neither the CLI has nor the table
    // names would be a gap in the table.
    expect(r.unknown).toEqual([])
  })
})
