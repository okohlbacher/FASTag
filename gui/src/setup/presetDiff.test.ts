// Presets as diffs and the v1 preset migration (GUI-DESIGN 9 layer 1, P2a
// PR u): a preset stores what differs from its base and no paths; a v1
// preset, the full record of the form's values, applies to exactly the
// values it held.

import { describe, expect, it } from 'vitest'
import { applyPreset, diffNames, droppedPaths, normalizePreset, presetDiff, sameSetting } from './presetDiff'
import { baseValues, baseOf, startValues, originText, taskOf, TASKS, LANDING } from './tasks'
import { initialValues } from './useSession'
import { RENDERED } from '../paramLayout'
import type { ParamValue } from '../ParamField'
import v1File from '../../src-tauri/tests/fixtures/settings-v1.json'
import { mapRemoved } from './removedOptions'

const defaults = initialValues()

describe('presets as diffs', () => {
  it('an empty field, 20 against 20.0 and a moved report are the same setting', () => {
    expect(sameSetting('tag_length', '', '3')).toBe(true)
    expect(sameSetting('tag_length', [], ['3'])).toBe(true)
    expect(sameSetting('tag_length', ['3', '4'], ['3'])).toBe(false)
    expect(sameSetting('fragment_tolerance', '20', '20.0')).toBe(true)
    expect(sameSetting('fragment_tolerance', '20', '0.3')).toBe(false)
    expect(sameSetting('digest_out', '/a/x.digest.tsv', '/b/y.digest.tsv')).toBe(true)
    expect(sameSetting('digest_out', '', '/b/y.digest.tsv')).toBe(false)
    expect(sameSetting('fixed_modifications', ['Carbamidomethyl (C)', ''], ['Carbamidomethyl (C)'])).toBe(true)
    expect(sameSetting('fixed_modifications', [], ['Carbamidomethyl (C)'])).toBe(false)
    expect(sameSetting('census_score', false, true)).toBe(false)
  })

  it('the form at its base differs in nothing; each change counts once', () => {
    const base = baseValues('builtin:characterize')
    expect(diffNames(base, startValues('builtin:characterize', '/d/run01.tags.tsv'))).toEqual([])
    const v: Record<string, ParamValue> = { ...base, tag_length: '4', species_out: '' }
    expect(diffNames(base, v).sort()).toEqual(['species_out', 'tag_length'])
  })

  it('a preset stores only the diff over its base, no input paths, outputs by name', () => {
    const base = baseValues('builtin:characterize')
    const v: Record<string, ParamValue> = {
      ...startValues('builtin:characterize', '/data/run01.tags.tsv'),
      fragment_tolerance: '0.3',
      fragment_tolerance_unit: 'Da',
      fasta: '/data/db/human.fasta',
      recon_out: '/data/run01.recon.tsv',
      glyco_out: ''
    }
    const d = presetDiff(base, v)
    expect(d).toEqual({ fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da', recon_out: 'recon.tsv', glyco_out: '' })
    expect(droppedPaths(base, v)).toEqual(['fasta'])
    // No folder and no sample name anywhere in what is stored.
    expect(JSON.stringify(d)).not.toMatch(/data|run01/)
    // A report the base has and the form turned off is stored as off.
    expect(presetDiff(base, { ...base, digest_out: '' })).toEqual({ digest_out: '' })
  })

  it('applying a preset gives its base plus its diff, with reports beside the tags output', () => {
    const v = applyPreset({ v: 2, base: 'builtin:characterize', diff: { tag_length: '4', recon_out: 'recon.tsv' } }, '/d/B.tags.tsv')
    expect(v['tag_length']).toBe('4')
    expect(v['species_out']).toBe('auto') // from the base, as the CLI names it
    expect(v['digest_out']).toBe('/d/B.digest.tsv')
    expect(v['recon_out']).toBe('/d/B.recon.tsv')
    // Saved and applied again, the form comes back (paths aside).
    const base = baseValues('builtin:characterize')
    const again = applyPreset({ v: 2, base: 'builtin:characterize', diff: presetDiff(base, v) }, '/d/B.tags.tsv')
    expect(diffNames(v, again)).toEqual([])
    expect(again['recon_out']).toBe('/d/B.recon.tsv')
  })

  it('every built-in workflow is a diff over the defaults that names only real parameters', () => {
    for (const t of TASKS) for (const n of Object.keys(t.values)) expect(RENDERED).toContain(n)
    expect(TASKS.map((t) => t.label)).toEqual(['Generate tags', 'Run QC', 'Mass-shift survey', 'Species', 'Database reduction', 'Identifiability triage', 'Characterize a run'])
    const c = baseValues('builtin:characterize')
    expect([c['species_out'], c['extension'], c['glyco_out'], c['subsample'], c['threads']]).toEqual(['auto', '2', 'auto', '', '0'])
    expect(Boolean(c['digest_out']) && Boolean(c['label_out'])).toBe(true)
    // On by default from 1.16: on all spectra its call is read off the tags
    // with no proteome (PXD000001: methylthio, 52 of 69 votes).
    expect(c['alkylation_out']).toBe('alkylation.tsv')
    expect(baseValues('builtin:export-tags')['columns']).toEqual(['res_conf'])
    expect(baseValues('defaults')).toEqual(defaults)
    expect(originText(LANDING)).toBe('Generate tags')
    expect(baseValues(baseOf(LANDING))).toEqual({ ...defaults, columns: ['res_conf'], threads: '0', extension: '3' })
    expect(baseOf({ kind: 'preset', name: 'x', base: 'builtin:export-tags' })).toBe('builtin:export-tags')
    expect(taskOf({ kind: 'preset', name: 'x', base: 'builtin:export-tags' })?.id).toBe('export-tags')
    // The ids of earlier versions: Batch QC is Characterize in Batch mode.
    expect(normalizePreset({ v: 2, base: 'builtin:batch-qc', diff: {} })).toEqual({ v: 2, base: 'builtin:characterize', diff: {}, batch: true })
    expect(normalizePreset({ v: 2, base: 'builtin:open-results', diff: {} })?.base).toBe('builtin:export-tags')
  })
})

describe('the v1 preset migration', () => {
  // The same v1 file the cargo migration test reads (settings.rs).
  const presets = (v1File as { presets: Record<string, Record<string, ParamValue>> }).presets

  // Every key kept but the options removed since (removedOptions.ts: the
  // file is of 1.12, with mzpeak_read_memory, three options 1.21 made
  // constants, the options 1.21 merged and the report switches whose
  // output options turn their reports on since, all at their defaults but
  // the seed lengths of Ion trap Café; the options 1.21 renamed, at their
  // defaults, go too: the new name keeps its own default).
  it('a v1 preset applies to exactly the values it held, every key kept', () => {
    expect(Object.keys(presets)).toEqual(['HCD paper', 'Ion trap Café'])
    for (const [name, saved] of Object.entries(presets)) {
      const { values: record, changes } = mapRemoved(saved)
      expect(Object.keys(saved).filter((k) => !(k in record)).sort(), name).toEqual(
        ['diversity', 'glyco', 'min_filter_length', 'mzpeak_read_memory', 'orientation', 'progress', 'proforma', 'species', 'species_min_len', 'res_conf', 'species_max_kmer_share', 'species_min_margin', 'subsample_fraction', 'subsample_spectra', ...(name === 'Ion trap Café' ? ['tag_lengths'] : [])].sort()
      )
      // At the old defaults: dropped without a word. Ion trap Café's
      // -tag_lengths 5 6 replaced its -tag_length 7 in 1.20, and replaces it
      // now: said as a rename.
      expect(changes.filter((c) => c.reported).map((c) => [c.name, c.kind]), name).toEqual(name === 'Ion trap Café' ? [['tag_lengths', 'renamed']] : [])
      expect(record['tag_length'], name).toEqual(name === 'Ion trap Café' ? ['5', '6'] : ['4'])
      const p = normalizePreset(saved)!
      expect(p.base, name).toBe('defaults')
      expect(p.diff, name).toEqual(record)
      const applied = applyPreset(p, '')
      for (const [k, v] of Object.entries(record)) expect(applied[k], `${name} ${k}`).toEqual(v)
      // The FASTA path of a v1 preset survives the migration.
      if (name === 'Ion trap Café') expect(applied['fasta']).toBe('/data/db/Café.fasta')
    }
  })

  it('reads the v2 shape cargo writes, and nothing that is no preset', () => {
    const migrated = { v: 2, base: 'defaults', diff: presets['HCD paper'] }
    expect(normalizePreset(migrated)).toEqual({ ...migrated, diff: mapRemoved(presets['HCD paper']).values })
    // The version of the app that saved it is kept; a preset of 1.21 or later is not mapped.
    const of121 = { v: 2, base: 'defaults', diff: { tag_length: ['4'] }, appVersion: '1.21.0' }
    expect(normalizePreset(of121)).toEqual(of121)
    expect(normalizePreset({ v: 2, base: 'builtin:characterize', diff: { tag_length: '4', __proto__x: 1 } })?.base).toBe('builtin:characterize')
    expect(normalizePreset({ v: 2, base: 'nonsense', diff: {} })?.base).toBe('defaults')
    expect(normalizePreset(null)).toBeNull()
    expect(normalizePreset('x')).toBeNull()
    expect(normalizePreset(['a'])).toBeNull()
    // A single -tag_length of a preset of 1.20 is a one-item list.
    const poisoned = JSON.parse('{"__proto__": {"x": 1}, "tag_length": "5"}')
    expect(normalizePreset(poisoned)?.diff).toEqual({ tag_length: ['5'] })
  })
})
