// Settings of an older FASTag (1.21, Q25/Q26): each rule of the column app
// of data/cli/removed-options.tsv, on made-up rows and on the real table.
// removed.rs has the same cases, with the same lines.

import { describe, expect, it } from 'vitest'
import manifest from '../params.generated.json'
import { percentText, REMOVED, mapRemoved, olderThan, parseRule, removedSummary, type RemovedRow } from './removedOptions'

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
    // 1.21.3 (a patch release removed -alkylation_alias_budget): patch levels count, settings of 1.21.2 are older, 1.21.3's not
    expect([olderThan('1.21.2', '1.21.3'), olderThan('1.21', '1.21.3'), olderThan('1.21.3', '1.21.3'), olderThan('1.21.10', '1.21.3')]).toEqual([true, true, false, false])
  })

  it('drops a value equal to the old default without naming it (numbers compared as numbers)', () => {
    const rows: RemovedRow[] = [{ name: 'knob', value: '', replacement: '', removedIn: '1.21', reason: 'r', app: 'drop', oldDefault: '5.0e-03' }]
    expect(mapRemoved({ knob: '0.005' }, null, rows).changes[0].reported).toBe(false)
    expect(mapRemoved({ knob: '0.01' }, null, rows).changes[0].reported).toBe(true)
  })

  it('iniAtDefault ignore (1.21.3): the old default is dropped and named, as the CLI warns for it in an INI', () => {
    const rows: RemovedRow[] = [{ name: 'budget', value: '', replacement: '', removedIn: '1.21.3', reason: 'r', app: 'drop', oldDefault: '0.0', iniAtDefault: 'ignore' }]
    for (const v of ['0.0', '0', '0.5']) {
      const m = mapRemoved({ budget: v, kept: 'x' }, '1.21.2', rows)
      expect(m.values).toEqual({ kept: 'x' })
      expect(m.changes[0].reported).toBe(true)
      expect(removedSummary(m.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21.3): -budget.')
    }
    expect(mapRemoved({ budget: '' }, '1.21.2', rows).changes[0].reported).toBe(false)
    expect(REMOVED.find((r) => r.name === 'alkylation_alias_budget')).toMatchObject({ oldDefault: '0.0', iniAtDefault: 'ignore', app: 'drop' })
  })

  it('-gap_groups (1.22.0, the real row): a saved true is dropped and named, false goes without a word', () => {
    expect(REMOVED.filter((r) => r.name === 'gap_groups')).toEqual([
      expect.objectContaining({ value: '', replacement: '', removedIn: '1.22.0', app: 'drop', oldDefault: 'false', iniAtDefault: 'ignore' })
    ])
    const on = mapRemoved({ gap_groups: true, gaps: '1' }, '1.21.6')
    expect(on.values).toEqual({ gaps: '1' })
    expect(removedSummary(on.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.22.0): -gap_groups.')
    const off = mapRemoved({ gap_groups: false, gaps: '1' }, '1.21.6')
    expect(off.values).toEqual({ gaps: '1' })
    expect(removedSummary(off.changes)).toBe('')
    // A record of 1.22.0 or later has no gap_groups to map.
    expect(mapRemoved({ gap_groups: true }, '1.22.0').changes).toEqual([])
  })
  it('the extension stops and -delta_loc_model (1.29.0, the real rows): on or unique is named, false goes without a word', () => {
    const on = mapRemoved({ extension_da_stop: true, extension_ppm_stop: false, delta_loc_model: 'unique', gaps: '1' }, '1.28.0')
    expect(on.values).toEqual({ gaps: '1' })
    expect(removedSummary(on.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.29.0): -delta_loc_model, -extension_da_stop.')
    expect(removedSummary(mapRemoved({ extension_da_stop: false, extension_ppm_stop: false }, '1.28.0').changes)).toBe('')
    expect(REMOVED.filter((r) => ['extension_da_stop', 'delta_loc_model'].includes(r.name) && r.value)).toEqual([])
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
    // A single -tag_length of 1.20 is a one-item list (its type:int row).
    expect(m.values).toEqual({ tag_length: ['5'] })
    expect(removedSummary(m.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -ion_series ax.')
    const n = mapRemoved({ label_call_min_tags: '150', mzpeak_read_memory: '64' })
    expect(removedSummary(n.changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -label_call_min_tags, -mzpeak_read_memory.')
  })
  // 1.21 C merges: the rules of the real table, with the lines removed.rs says too.
  it('replace: the old value wins over the new name, whatever it holds; said as a rename', () => {
    const rows = [row('old_list', '', 'replace:new_list')]
    expect(mapRemoved({ old_list: ['5', '6'], new_list: '7' }, null, rows).values).toEqual({ new_list: ['5', '6'] })
    expect(removedSummary(mapRemoved({ old_list: ['5', '6'], new_list: '7' }, null, rows).changes)).toBe('Settings from an older FASTag: -old_list renamed to -new_list.')
    // Empty, or the old default: dropped without a word, the new name kept.
    expect(mapRemoved({ old_list: [], new_list: '7' }, null, rows)).toMatchObject({ values: { new_list: '7' }, changes: [{ kind: 'dropped', reported: false }] })
    const d: RemovedRow = { ...row('old_list', '', 'replace:new_list'), oldDefault: '4' }
    expect(mapRemoved({ old_list: '4', new_list: '7' }, null, [d]).values).toEqual({ new_list: '7' })
    // The real table: 1.20's -tag_lengths replaced -tag_length (the v1 preset "Ion trap Café").
    expect(mapRemoved({ tag_length: '7', tag_lengths: ['5', '6'] }).values).toEqual({ tag_length: ['5', '6'] })
    expect(removedSummary(mapRemoved({ tag_length: '7', tag_lengths: ['5', '6'] }).changes)).toBe('Settings from an older FASTag: -tag_lengths renamed to -tag_length.')
  })

  it('rename: a value at the old default goes silently; a new name off its default stays', () => {
    const line = (v: Record<string, unknown>): string => removedSummary(mapRemoved(v).changes)
    expect(mapRemoved({ tag_lengths: ['3', '4'], tag_length: '3' }).values).toEqual({ tag_length: ['3', '4'] })
    expect(line({ tag_lengths: ['3', '4'], tag_length: '3' })).toBe('Settings from an older FASTag: -tag_lengths renamed to -tag_length.')
    // -tag_lengths replaces -tag_length (replace:, as 1.20 ran it).
    expect(mapRemoved({ tag_lengths: ['4'], tag_length: '5' }).values).toEqual({ tag_length: ['4'] })
    expect(line({ tag_lengths: ['4'], tag_length: '5' })).toBe('Settings from an older FASTag: -tag_lengths renamed to -tag_length.')
    // A rename keeps a new name off its default: -recon_fasta a file over -recon_proteome.
    expect(line({ recon_proteome: 'human', recon_fasta: '/d/x.fasta' })).toBe('Settings from an older FASTag: dropped (removed in 1.21): -recon_proteome.')
    expect(mapRemoved({ tag_lengths: [], tag_length: '3' }).values).toEqual({ tag_length: ['3'] })
    expect(line({ tag_lengths: [], tag_length: '3', subsample_spectra: '0', recon_proteome: '' })).toBe('')
    expect(mapRemoved({ recon_proteome: 'human' }).values).toEqual({ recon_fasta: 'human' })
    // recon_fasta set to a file keeps the file (the 1.20 precedence).
    expect(mapRemoved({ recon_proteome: 'human', recon_fasta: '/d/x.fasta' }).values).toEqual({ recon_fasta: '/d/x.fasta' })
  })

  it('percent: a share becomes N% after the renames; a count wins', () => {
    const m = (v: Record<string, unknown>) => mapRemoved(v)
    expect(m({ subsample_fraction: '0.1' }).values).toEqual({ subsample: '10%' })
    expect(removedSummary(m({ subsample_fraction: '0.1' }).changes)).toBe('Settings from an older FASTag: -subsample_fraction is now -subsample 10%.')
    expect(m({ subsample_fraction: '0.07', subsample_spectra: '0' }).values).toEqual({ subsample: '7%' })
    expect(m({ subsample_fraction: '0.1', subsample_spectra: '500' }).values).toEqual({ subsample: '500' })
    expect(removedSummary(m({ subsample_fraction: '0.1', subsample_spectra: '500' }).changes)).toBe(
      'Settings from an older FASTag: -subsample_spectra renamed to -subsample; dropped (removed in 1.21): -subsample_fraction.'
    )
    expect(m({ subsample_fraction: '0.0' })).toEqual({ values: {}, changes: [expect.objectContaining({ kind: 'dropped', reported: false })] })
    expect(m({ subsample_fraction: '1.5' }).changes[0]).toMatchObject({ kind: 'dropped', reported: true })
  })

  it('append: a true flag adds its column, in the order of the choices', () => {
    const m = mapRemoved({ res_conf: true, terminus: true, proforma: false })
    expect(m.values).toEqual({ columns: ['terminus', 'res_conf'] })
    expect(removedSummary(m.changes)).toBe('Settings from an older FASTag: -res_conf is now -columns res_conf; -terminus is now -columns terminus.')
    expect(mapRemoved({ columns: ['res_conf'], terminus: true }).values).toEqual({ columns: ['terminus', 'res_conf'] })
    expect(removedSummary(mapRemoved({ terminus: false, proforma: false, res_conf: false }).changes)).toBe('')
    // A value that is no switch adds nothing, and is said.
    expect(mapRemoved({ res_conf: 'ture' }).values).toEqual({})
    expect(removedSummary(mapRemoved({ res_conf: 'ture' }).changes)).toBe('Settings from an older FASTag: dropped (removed in 1.21): -res_conf.')
  })

  it('custom:complement_window: three options become one', () => {
    const w = (v: Record<string, unknown>) => mapRemoved(v)
    const line = (v: Record<string, unknown>): string => removedSummary(w(v).changes)
    const fragment = { complement_tolerance: '0.02', complement_tol_factor: '0.7', complement_tolerance_unit: 'fragment' }
    expect(w(fragment).values).toEqual({ complement_window: '0.7fragment' })
    expect(line(fragment)).toBe('Settings from an older FASTag: -complement_tolerance_unit is now -complement_window 0.7fragment.')
    expect(w({ complement_tolerance_unit: 'auto', complement_tolerance: '0.02' }).values).toEqual({ complement_window: 'auto' })
    expect(w({ complement_tolerance_unit: 'auto', complement_tolerance: '0.03' }).values).toEqual({ complement_window: 'auto:0.03Da' })
    expect(line({ complement_tolerance_unit: 'Da', complement_tolerance: '0.05' })).toBe('Settings from an older FASTag: -complement_tolerance is now -complement_window 0.05Da.')
    expect(w({ complement_tolerance_unit: 'Da', complement_tolerance: '0.02', complement_tol_factor: '0.5' }).values).toEqual({})
    expect(line({ complement_tolerance_unit: 'Da', complement_tolerance: '0.02', complement_tol_factor: '0.5' })).toBe('')
    // A factor given under unit Da made 1.20 keep the fixed window (no auto by unit).
    expect(w({ complement_tol_factor: '2' }).values).toEqual({ complement_window: '0.02Da' })
    // A window that is set stays.
    expect(w({ ...fragment, complement_window: '0.01Da' }).values).toEqual({ complement_window: '0.01Da' })
    expect(line({ ...fragment, complement_window: '0.01Da' })).toBe('Settings from an older FASTag: dropped (removed in 1.21): -complement_tol_factor, -complement_tolerance_unit.')
  })

  // 1.21 C1 and Q12, with the lines removed.rs says too.
  it('custom:glyco, species, census: an output path switches its report on', () => {
    const line = (v: Record<string, unknown>): string => removedSummary(mapRemoved(v).changes)
    expect(mapRemoved({ glyco: true }).values).toEqual({ glyco_out: 'auto' })
    expect(line({ glyco: true, species: true, census: true })).toBe(
      'Settings from an older FASTag: -census is now -census_out auto; -glyco is now -glyco_out auto; -species is now -species_out auto.'
    )
    // A path that is set switches its report on: nothing changes, nothing is said.
    expect(mapRemoved({ species: true, species_out: '/d/s.tsv' }).values).toEqual({ species_out: '/d/s.tsv' })
    expect(line({ species: true, species_out: '/d/s.tsv' })).toBe('')
    expect(mapRemoved({ census: true, census_summary_out: '/d/c.tsv' }).values).toEqual({ census_summary_out: '/d/c.tsv' })
    // Off: a path 1.20 ignored is cleared, and said.
    expect(mapRemoved({ glyco: false, glyco_out: '/d/g.tsv' }).values).toEqual({ glyco_out: '' })
    // Off over a base that has it on (a preset): the report stays off.
    expect(mapRemoved({ census: false }).values).toEqual({ census_out: '', census_summary_out: '' })
    expect(line({ glyco: false, glyco_out: '/d/g.tsv' })).toBe('Settings from an older FASTag: -glyco_out cleared (ignored without -glyco).')
    expect(line({ census: false, census_out: '/d/c.tsv', census_summary_out: '/d/s.tsv' })).toBe(
      'Settings from an older FASTag: -census_out, -census_summary_out cleared (ignored without -census).'
    )
    expect(line({ glyco: false, glyco_out: '', species: false, species_out: '', census: false })).toBe('')
    // The species report 1.20 wrote for -taxdb with -species_out keeps its path.
    expect(mapRemoved({ species: false, species_out: '/d/s.tsv', taxdb: '/d/x.taxdb' }).values).toEqual({ species_out: '/d/s.tsv', taxdb: '/d/x.taxdb' })
    expect(line({ species: false, species_out: '/d/s.tsv', taxdb: '/d/x.taxdb' })).toBe('')
    expect(line({ species: false, species_out: '/d/s.tsv' })).toBe('Settings from an older FASTag: -species_out cleared (ignored without -species).')
  })

  it('a 1.20 report file literally named auto is ./auto (auto names the derived path since 1.21)', () => {
    expect(mapRemoved({ glyco: true, glyco_out: 'auto' }).values).toEqual({ glyco_out: './auto' })
    expect(mapRemoved({ census: true, census_summary_out: 'auto' }).values).toEqual({ census_summary_out: './auto' })
  })

  // Kimi review of #255: the implicit recipe of 1.15.4 to 1.20 goes in 1.21 (Q20), so a record of the old run
  // gets the values that run used (Q26), and a 1.20 switch off stays off over a base that has it on.
  it('a record of a tryptic shortlist run of 1.20 gets the recipe values it ran with', () => {
    const sl = { shortlist_out: '/d/a.sl.tsv', recon_fasta: '/d/db.fasta' }
    // An app record: tag_length and extension were always sent, so the run kept them.
    expect(mapRemoved({ ...sl, shortlist_max_evalue: '100' }).values).toEqual({
      ...sl, shortlist_max_evalue: '100', shortlist_min_spectra: '1', recon_min_length: '6', recon_missed_cleavages: '2', shortlist_gapped: 'on'
    })
    // An INI of the CLI: a value at its default is not given, so the recipe filled it.
    const ini = { ...sl, shortlist_defaults: 'recipe', tag_length: '3', extension: '0', shortlist_gapped: 'false', shortlist_max_evalue: '0.1' }
    expect(mapRemoved(ini, null, REMOVED, true).values).toMatchObject({ tag_length: ['4'], extension: '6', shortlist_gapped: 'on', shortlist_max_evalue: '10' })
    // plain, another protease, no shortlist output, or a record of 1.21: nothing.
    expect(mapRemoved({ ...sl, shortlist_defaults: 'plain' }).values).toEqual(sl)
    expect(mapRemoved({ ...sl, shortlist_protease: 'lysc' }).values).toEqual({ ...sl, shortlist_protease: 'lysc' })
    expect(mapRemoved({ recon_fasta: '/d/db.fasta' }).values).toEqual({ recon_fasta: '/d/db.fasta' })
    expect(mapRemoved(sl, '1.21.0').values).toEqual(sl)
    // A 1.20 preset off over a base that has it on (Database reduction): off.
    expect(mapRemoved({ shortlist_defaults: 'plain', shortlist_gapped: false }).values).toEqual({ shortlist_gapped: 'off' })
  })

  it('shortlist_gapped: a switch of 1.20 is on or the default; -shortlist_defaults goes', () => {
    const line = (v: Record<string, unknown>): string => removedSummary(mapRemoved(v).changes)
    expect(mapRemoved({ shortlist_gapped: true, shortlist_defaults: 'plain' }).values).toEqual({ shortlist_gapped: 'on' })
    expect(line({ shortlist_gapped: true, shortlist_defaults: 'plain' })).toBe(
      'Settings from an older FASTag: -shortlist_gapped true is now -shortlist_gapped on; dropped (removed in 1.21): -shortlist_defaults.'
    )
    // Off stays off (a base may have it on).
    expect(mapRemoved({ shortlist_gapped: false, shortlist_defaults: 'recipe' }).values).toEqual({ shortlist_gapped: 'off' })
    expect(line({ shortlist_gapped: false, shortlist_defaults: 'recipe' })).toBe('')
    // A value of 1.21 is no row.
    expect(mapRemoved({ shortlist_gapped: 'off' })).toEqual({ values: { shortlist_gapped: 'off' }, changes: [] })
  })

  it('a share moves its decimal point and keeps every digit (the CLI moves it back exactly)', () => {
    const pct = (t: string) => percentText(t).replace(/[^0-9.]/g, '')
    expect(pct('0.1')).toBe('10')
    expect(pct('0.123456789')).toBe('12.3456789')
    expect(pct('0.000000001')).toBe('0.0000001')
    expect(pct('1')).toBe('100')
    expect(pct('1.0e-05')).toBe('0.001')
    expect(percentText('x')).toBe('')
  })
})
