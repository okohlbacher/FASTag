// Golden app settings (CI gate "golden app settings load through the app
// mapping", 1.21 Q25/Q26): the settings store (last-used values and a
// preset) and a History record as 1.16.10, 1.18.1 and 1.20.0 wrote them,
// with removed options in them (fixtures/settings). Each loads through the
// app's mapping: no removed name or value survives, the summary line names
// them, and what remains reaches the command line (e2eCommand, the argv of
// fastag.rs build_args) without a name the CLI does not have. removed.rs
// loads the same History records through rerun_params and build_args.

import { describe, expect, it } from 'vitest'
import manifest from '../params.generated.json'
import { REMOVED, mapRemoved, removedSummary, valueText, type RemovedChange } from './removedOptions'
import { applyPreset, readPreset } from './presetDiff'
import { parsePresetFile, presetFileText } from './iniImport'
import { baseValues } from './tasks'
import { sentValues } from '../paramLayout'
import { valuesOfParams } from '../inspector/preRun'
import { e2eCommand } from '../testing/e2eBridge'
import type { ParamValue } from '../ParamField'
import s1610 from '../fixtures/settings/settings-1.16.10.json'
import s1181 from '../fixtures/settings/settings-1.18.1.json'
import s1200 from '../fixtures/settings/settings-1.20.0.json'
import h1610 from '../fixtures/settings/history-1.16.10.jsonl?raw'
import h1181 from '../fixtures/settings/history-1.18.1.jsonl?raw'
import h1200 from '../fixtures/settings/history-1.20.0.jsonl?raw'

const NAMES = new Set((manifest.params as { name: string }[]).map((p) => p.name))
// Keys of the last-used record that are no parameter (tasks.ts LAST_WORKFLOW, LAST_APP_VERSION).
const NOT_PARAMS = new Set(['workflow', 'appVersion'])

/// No removed option, nor a removed value of a kept one, in @p v.
function noneRemoved(v: Record<string, unknown>): void {
  for (const r of REMOVED) {
    if (!r.value) expect(v, r.name).not.toHaveProperty(r.name)
    else if (r.name in v) expect(valueText(v[r.name]), r.name).not.toBe(r.value)
  }
}

/// Every removed option or value in @p saved is among @p changes, and the
/// line names the reported ones (the first six by kind and name, the rest
/// counted).
function said(saved: Record<string, unknown>, changes: RemovedChange[], line: string): void {
  const present = REMOVED.filter((r) => r.name in saved && (!r.value || valueText(saved[r.name]) === r.value)).map((r) => r.name)
  expect(present.length).toBeGreaterThan(0)
  expect(changes.map((c) => c.name).sort()).toEqual([...new Set(present)].sort())
  expect(line).toBe(removedSummary(changes))
  const reported = changes.filter((c) => c.reported)
  expect(line.startsWith('Settings from an older FASTag: ')).toBe(true)
  const named = reported.filter((c) => new RegExp(`-${c.name}(?![a-z0-9_])`).test(line))
  expect(named.length).toBe(Math.min(reported.length, 6))
  if (reported.length > 6) expect(line).toContain(` and ${reported.length - 6} more.`)
}

/// The argv of a run sent @p params: no removed name, every parameter in
/// it one the CLI has, and each one sent on the command line.
function reachesTheCli(params: Record<string, unknown>): string[] {
  for (const k of Object.keys(params)) expect(NAMES.has(k), k).toBe(true)
  const argv = e2eCommand('FASTag', { in: '/d/run01.mzML', params }, '/d/run01.tags.tsv')
  for (const [k, v] of Object.entries(params)) if (v !== false && valueText(v) !== '') expect(argv, k).toContain(`-${k}`)
  for (const r of REMOVED) {
    const i = argv.indexOf(`-${r.name}`)
    if (!r.value) expect(i, r.name).toBe(-1)
    else if (i >= 0) expect(argv[i + 1]).not.toBe(r.value)
  }
  return argv
}

const VERSIONS = [
  { v: '1.16.10', store: s1610, history: h1610 },
  { v: '1.18.1', store: s1181, history: h1181 },
  { v: '1.20.0', store: s1200, history: h1200 }
]

describe.each(VERSIONS)('golden app settings of $v', ({ store, history }) => {
  it('a saved preset (and the same preset as a file) loads with its removed options mapped', () => {
    const raw = store.presets['Lab default'] as Record<string, unknown>
    const diff = raw.diff as Record<string, unknown>
    const read = readPreset(raw)!
    noneRemoved(read.preset.diff)
    said(diff, read.changes, removedSummary(read.changes))
    expect(read.preset.appVersion).toBeUndefined()
    for (const k of Object.keys(read.preset.diff)) expect(NAMES.has(k), k).toBe(true)
    const values = applyPreset(read.preset, '')
    reachesTheCli(sentValues(values, baseValues(read.preset.base)))
    // The kept values are the ones the preset gave.
    for (const [k, v] of Object.entries(read.preset.diff)) expect(values[k]).toEqual(v)
    // Imported as a file: the removed ones are said, not dropped as unknown.
    const file = JSON.stringify({ fastagPreset: 1, name: 'Lab default', preset: raw })
    const p = parsePresetFile(file)
    if ('error' in p) throw new Error(p.error)
    expect(p.dropped).toEqual([])
    expect(p.removed).toBe(removedSummary(read.changes))
    noneRemoved(p.preset.diff)
    // Written again, it names this app; read back, nothing is mapped.
    const again = parsePresetFile(presetFileText(p.name, p.preset))
    if ('error' in again) throw new Error(again.error)
    expect(again.removed).toBe('')
    expect(again.preset.diff).toEqual(p.preset.diff)
  })

  it('the last-used values load with their removed options mapped', () => {
    const saved = store.lastUsed as Record<string, ParamValue>
    const m = mapRemoved(saved, null)
    noneRemoved(m.values)
    said(saved, m.changes, removedSummary(m.changes))
    for (const k of Object.keys(m.values)) expect(NAMES.has(k) || NOT_PARAMS.has(k), k).toBe(true)
    const values = valuesOfParams(m.values)
    reachesTheCli(sentValues(values, baseValues('defaults')))
  })

  it('a History record loads with its removed options mapped (Use these settings, Re-run)', () => {
    const rec = JSON.parse(history.trim()) as { params: Record<string, unknown>; appVersion?: string; argv: string[] }
    expect(rec.appVersion).toBeUndefined()
    const m = mapRemoved(rec.params, rec.appVersion)
    noneRemoved(m.values)
    said(rec.params, m.changes, removedSummary(m.changes))
    // Re-run sends the recorded params, mapped (history.rs rerun_params).
    const argv = reachesTheCli(m.values)
    for (const [k, v] of Object.entries(m.values)) if (typeof v === 'string') expect(argv[argv.indexOf(`-${k}`) + 1]).toBe(v)
  })
})

describe('golden app settings: the merged options of 1.21', () => {
  it('a History record of 1.20 sends the merged options in their 1.21 spelling', () => {
    const rec = JSON.parse(h1200.trim()) as { params: Record<string, unknown> }
    const m = mapRemoved(rec.params)
    expect(m.values).toMatchObject({ tag_length: ['3', '4'], subsample: '10%', complement_window: '0.5fragment', columns: ['res_conf'], recon_fasta: 'human' })
    const argv = e2eCommand('FASTag', { in: '/d/run01.mzML', params: m.values }, '/d/run01.tags.tsv')
    expect(argv.join(' ')).toContain('-tag_length 3 4')
    expect(argv.join(' ')).toContain('-columns res_conf')
  })
})

describe('golden app settings: the lines removed.rs says too', () => {
  it('names the same options for each History record as the Re-run does', () => {
    const line = (h: string): string => {
      const rec = JSON.parse(h.trim()) as { params: Record<string, unknown> }
      return removedSummary(mapRemoved(rec.params).changes)
    }
    expect(line(h1610)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -ion_series ax, -label_call_min_tags, -mzpeak_read_memory.')
    // 1.21 C1: -species (no -species_out) is the species report at its derived path.
    expect(line(h1181)).toBe(
      'Settings from an older FASTag: -species is now -species_out auto; dropped (removed in 1.21): -search_shifts, -shift_max_variable, -species_call explain.'
    )
    // 1.21 C merges: -tag_lengths 3 4 (at -tag_length 3), -subsample_fraction
    // 0.1, -complement_tolerance_unit fragment, -res_conf, -recon_proteome human.
    expect(line(h1200)).toBe(
      'Settings from an older FASTag: -recon_proteome renamed to -recon_fasta; -tag_lengths renamed to -tag_length; -complement_tolerance_unit is now -complement_window 0.5fragment; -res_conf is now -columns res_conf; -subsample_fraction is now -subsample 10%; dropped (removed in 1.21): -ion_series_photo and 3 more.'
    )
  })
})

// 1.21 B and D made 30 thresholds constants at their old defaults: a 1.20
// last-used record holds the nine massgap_* ones at those defaults, and
// they go without a word (the run is the same).
describe('golden app settings: thresholds at their old defaults', () => {
  it('a last-used record of 1.20 with massgap_* at their defaults maps them silently', () => {
    const saved = s1200.lastUsed as Record<string, ParamValue>
    const gaps = Object.keys(saved).filter((k) => k.startsWith('massgap_') && k !== 'massgap_out')
    expect(gaps).toHaveLength(9)
    const m = mapRemoved(saved, '1.20.0')
    for (const k of gaps) {
      expect(m.values, k).not.toHaveProperty(k)
      expect(m.changes.find((c) => c.name === k)?.reported, k).toBe(false)
    }
    expect(m.values['massgap_out']).toBe(saved['massgap_out'])
    expect(removedSummary(m.changes)).not.toMatch(/-massgap_/)
    // Alone, they say nothing at all.
    const only = Object.fromEntries(gaps.map((k) => [k, saved[k]]))
    expect(removedSummary(mapRemoved({ ...only, tag_length: '3' }, '1.20.0').changes)).toBe('')
    // A value that is not the old default is named.
    expect(removedSummary(mapRemoved({ ...only, massgap_top: '8' }, '1.20.0').changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -massgap_top.')
  })
})

// 1.21 C1 and Q12: the report flags and the gapped switch of a 1.20 record.
describe('golden app settings: the report flags of 1.20', () => {
  const saved = s1200.lastUsed as Record<string, ParamValue>
  const argvOf = (over: Record<string, ParamValue>): { line: string; argv: string } => {
    const m = mapRemoved({ ...saved, ...over }, null)
    noneRemoved(m.values)
    return { line: removedSummary(m.changes), argv: reachesTheCli(sentValues(valuesOfParams(m.values), baseValues('defaults'))).join(' ') }
  }

  it('a true flag writes its report at the derived path, or at the path it was given', () => {
    const r = argvOf({ glyco: true, species: true, census: true })
    expect(r.argv).toContain('-glyco_out auto')
    expect(r.argv).toContain('-species_out auto')
    expect(r.argv).toContain('-census_out auto')
    expect(r.line).toContain('-census is now -census_out auto; -glyco is now -glyco_out auto; -species is now -species_out auto')
    const p = argvOf({ species: true, species_out: '/d/run01.species.tsv' })
    expect(p.argv).toContain('-species_out /d/run01.species.tsv')
    expect(p.line).not.toMatch(/-species[ _]/)
  })

  it('a false flag clears a path 1.20 ignored, and says so; -shortlist_gapped true is on', () => {
    const r = argvOf({ glyco: false, glyco_out: '/d/run01.glyco.tsv', shortlist_gapped: true, shortlist_out: '/d/run01.shortlist.tsv', recon_fasta: '/d/h.fasta' })
    expect(r.argv).not.toContain('-glyco_out')
    expect(r.line).toContain('-glyco_out cleared (ignored without -glyco)')
    expect(r.argv).toContain('-shortlist_gapped on')
    expect(r.line).toContain('-shortlist_gapped true is now -shortlist_gapped on')
  })
})
