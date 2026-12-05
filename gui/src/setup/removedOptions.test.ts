// Settings of an older FASTag (1.21, Q25/Q26): each rule of the column app
// of data/cli/removed-options.tsv, on made-up rows and on the real table.
// removed.rs has the same cases, with the same lines.

import { describe, expect, it } from 'vitest'
import manifest from '../params.generated.json'
import { REMOVED, mapRemoved, olderThan, parseRule, removedSummary, type RemovedRow } from './removedOptions'

const row = (name: string, value: string, app: string): RemovedRow => ({ name, value, replacement: '', removedIn: '1.21', reason: 'test', app })
const NAMES = new Set((manifest.params as { name: string }[]).map((p) => p.name))

describe('removed options', () => {
  it('maps each rule kind, and says so in one line', () => {
    const rows = [
      row('gone', '', 'drop'),
      row('old_name', '', 'rename:new_name'),
      row('old_flag', '', 'set:new_flag=true'),
      row('mode', '', 'when:off:uniform=true'),
      row('series', 'ax', 'drop'),
      row('odd', '', 'frobnicate')
    ]
    const m = mapRemoved({ gone: '3', old_name: '5', old_flag: true, mode: 'off', series: 'ax', odd: '1', kept: 'x' }, null, rows)
    expect(m.values).toEqual({ new_name: '5', new_flag: true, uniform: true, kept: 'x' })
    expect(m.changes.map((c) => [c.name, c.kind, c.reported])).toEqual([
      ['gone', 'dropped', true],
      ['old_name', 'renamed', true],
      ['old_flag', 'set', true],
      ['mode', 'set', true],
      ['series', 'dropped', true],
      ['odd', 'dropped', true]
    ])
    expect(removedSummary(m.changes)).toBe(
      'Settings from an older FASTag: -old_name renamed to -new_name; -mode is now -uniform; -old_flag is now -new_flag; dropped (removed in 1.21): -gone, -odd, -series ax.'
    )
  })

  it('drops an old default without a word, and a rename keeps a new name that is set', () => {
    const rows = [row('gone', '', 'drop'), row('old_name', '', 'rename:new_name'), row('old_flag', '', 'set:x=true'), row('mode', '', 'when:off:y=true')]
    const m = mapRemoved({ gone: '', old_name: '5', new_name: '6', old_flag: false, mode: 'on' }, null, rows)
    expect(m.values).toEqual({ new_name: '6' })
    expect(removedSummary(m.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -old_name.')
    // A value row applies to that value only.
    expect(mapRemoved({ series: 'by' }, null, [row('series', 'ax', 'drop')])).toEqual({ values: { series: 'by' }, changes: [] })
    // when: compares switches as true and false.
    expect(mapRemoved({ m: true }, null, [row('m', '', 'when:true:n=on')]).values).toEqual({ n: 'on' })
    expect(removedSummary([])).toBe('')
  })

  it('a record of the removing release or later is not mapped', () => {
    const rows = [row('gone', '', 'drop')]
    expect(mapRemoved({ gone: '3' }, '1.21.0', rows).changes).toEqual([])
    expect(mapRemoved({ gone: '3' }, '1.20.0', rows).changes).toHaveLength(1)
    expect([olderThan(undefined, '1.21'), olderThan('1.9.3', '1.21'), olderThan('1.22', '1.21')]).toEqual([true, true, false])
  })

  it('drops a value equal to the old default without naming it (numbers compared as numbers)', () => {
    const rows: RemovedRow[] = [{ name: 'knob', value: '', replacement: '', removedIn: '1.21', reason: 'r', app: 'drop', oldDefault: '5.0e-03' }]
    expect(mapRemoved({ knob: '0.005' }, null, rows).changes[0].reported).toBe(false)
    expect(mapRemoved({ knob: '0.01' }, null, rows).changes[0].reported).toBe(true)
  })

  it('names at most six options', () => {
    const rows = Array.from({ length: 9 }, (_, i) => row(`o${i}`, '', 'drop'))
    const m = mapRemoved(Object.fromEntries(rows.map((r) => [r.name, '1'])), null, rows)
    expect(removedSummary(m.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -o0, -o1, -o2, -o3, -o4, -o5 and 3 more.')
  })

  it('the table: every rule reads, a removed option is gone from the manifest, a removed value is no choice of its option', () => {
    expect(REMOVED.length).toBeGreaterThan(20)
    for (const r of REMOVED) {
      expect(parseRule(r.app), `${r.name}: ${r.app}`).not.toBeNull()
      expect(NAMES.has(r.name), r.name).toBe(r.value !== '')
      if (r.value) expect((manifest.params as { name: string; choices?: string[] }[]).find((p) => p.name === r.name)?.choices ?? []).not.toContain(r.value)
      const t = parseRule(r.app)
      if (t && t.kind !== 'drop') expect(NAMES.has(t.to), `${r.name} -> ${t.to}`).toBe(true)
    }
    // 175 and 0 are the old defaults: dropped without a word; 150 and 64 are named.
    const m = mapRemoved({ label_call_min_tags: '175', mzpeak_read_memory: '0', search_shifts: false, ion_series: 'ax', tag_length: '5' })
    expect(m.values).toEqual({ tag_length: '5' })
    expect(removedSummary(m.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -ion_series ax.')
    const n = mapRemoved({ label_call_min_tags: '150', mzpeak_read_memory: '64' })
    expect(removedSummary(n.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -label_call_min_tags, -mzpeak_read_memory.')
  })
})
