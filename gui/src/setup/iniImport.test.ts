// Import settings (B-2 of the 1.16.5 UI test): the INI the 1.16.5 CLI writes
// with -write_ini, edited as a CLI user would, read into the form's values
// with a report of what was not taken; preset files written and read back.

import { describe, expect, it } from 'vitest'
import ini from '../fixtures/ini/fastag-1.16.5-write_ini.ini?raw'
import { importReport, iniToValues, parseIni, parsePresetFile, presetFileText } from './iniImport'
import { initialValues } from './useSession'
import { removedSummary } from './removedOptions'
import { APP_VERSION } from '../releaseAssets'

const item = (xml: string, name: string, value: string): string => xml.replace(new RegExp(`(<ITEM name="${name}" value=")[^"]*"`), `$1${value}"`)

describe('Import INI', () => {
  it('reads every parameter of the CLI\'s -write_ini, and an INI of defaults changes nothing', () => {
    const p = parseIni(ini)
    expect(p.error).toBeNull()
    expect(p.tool).toBe('FASTag')
    expect(p.version).toBe('1.16.5')
    expect(p.entries.length).toBeGreaterThan(180)
    const r = iniToValues(p, initialValues())
    expect(r.unknown).toEqual([])
    // The options 1.21 removed are not taken; at their old defaults they go without a word.
    // 1.29.0: -delta_loc_model strict is named (iniAtDefault ignore, as the CLI warns).
    expect(r.removed.map((c) => c.name)).toContain('label_call_min_tags')
    expect(removedSummary(r.removed)).toBe('Settings from an older FASTag: dropped (removed in 1.29.0): -delta_loc_model.')
    expect(importReport('run01.ini', r).notTaken).toEqual(['Settings from an older FASTag: dropped (removed in 1.29.0): -delta_loc_model.'])
    expect(r.invalid).toEqual([])
    expect(r.notInForm).toEqual([])
    expect(r.changed).toEqual([])
    expect(r.values).toEqual(initialValues())
    expect(importReport('run01.ini', r).taken).toBe('run01.ini: every setting is at FASTag’s default.')
  })

  it('takes the values a CLI user set, switches and lists included, and the spectra', () => {
    let x = item(ini, 'tag_length', '5')
    x = item(x, 'species', 'true')
    x = item(x, 'in', '/data/run01.mzML')
    x = item(x, 'fragment_tolerance', '0.5')
    x = item(x, 'fragment_tolerance_unit', 'Da')
    x = x.replace(/<LISTITEM value="Carbamidomethyl \(C\)"\/>/, '<LISTITEM value="Propionamide (C)"/><LISTITEM value="TMT6plex (K)"/>')
    const r = iniToValues(parseIni(x), initialValues())
    // A single int of an INI of 1.20 or older: -tag_length is a list since 1.21.
    expect(r.values['tag_length']).toEqual(['5'])
    // -species of 1.20: the species report at the path derived from -out (1.21 C1).
    expect(r.values['species_out']).toBe('auto')
    expect(r.values['fragment_tolerance_unit']).toBe('Da')
    expect(r.values['fixed_modifications']).toEqual(['Propionamide (C)', 'TMT6plex (K)'])
    expect(r.input).toBe('/data/run01.mzML')
    expect(r.out).toBe('')
    expect(r.changed.sort()).toEqual(['fixed_modifications', 'fragment_tolerance', 'fragment_tolerance_unit', 'species_out', 'tag_length'])
    expect(importReport('run01.ini', r).taken).toBe('run01.ini: 5 settings differ from FASTag’s defaults; spectra /data/run01.mzML.')
  })

  it('leaves unknown names, refused values and the app\'s own settings out, and says which', () => {
    let x = item(ini, 'tag_length', 'abc')
    x = item(x, 'extension', '99')
    x = item(x, 'acquisition_check', 'sometimes')
    x = item(x, 'progress', 'true')
    x = item(x, 'dump_spectrum', 'scan=1')
    x = item(x, 'label_call_min_tags', '150')
    x = item(x, 'census_score', 'ture')
    x = x.replace('<ITEM name="gaps"', '<ITEM name="label_discovery_min" value="3" type="int" /><ITEM name="gaps"')
    const r = iniToValues(parseIni(x), initialValues())
    expect(r.values['tag_length']).toEqual(initialValues()['tag_length'])
    expect(r.invalid.map((i) => i.name).sort()).toEqual(['acquisition_check', 'census_score', 'extension', 'tag_length'])
    expect(r.unknown).toEqual(['label_discovery_min'])
    // -progress_events is the app's own on every run: no line; -dump_spectrum is not a form setting.
    expect(r.notInForm).toEqual(['dump_spectrum'])
    r.invalid = r.invalid.filter((i) => i.name !== 'census_score')
    const rep = importReport('x.ini', r)
    expect(rep.notTaken).toEqual([
      removedSummary(r.removed),
      'Not taken, unknown to this FASTag: label_discovery_min.',
      'Not taken: Seed length “abc” (abc: a whole number is required).',
      expect.stringMatching(/^Not taken: Extension “99” \(.+\)\.$/),
      'Not taken: DIA input “sometimes” (not one of refuse, warn, off).',
      'Not taken, not set in the app: dump_spectrum.'
    ])
  })

  it('reads the app\'s own Export INI (switches as type string) and names an INI of another tool', () => {
    const exported = `<?xml version="1.0" encoding="UTF-8"?>
<PARAMETERS version="1.8.0">
  <NODE name="FASTag">
    <NODE name="1">
      <ITEM name="glyco" value="true" type="string" />
      <ITEM name="census_score" value="true" type="string" />
      <ITEMLIST name="tag_lengths" type="int">
        <LISTITEM value="4"/>
        <LISTITEM value="5"/>
      </ITEMLIST>
      <ITEM name="digest_out" value="/d/a &amp; b.digest.tsv" type="output-file" />
    </NODE>
  </NODE>
</PARAMETERS>`
    const r = iniToValues(parseIni(exported), initialValues())
    expect(r.values['census_score']).toBe(true)
    // -glyco of 1.20: the report at the path derived from -out (1.21 C1);
    // -tag_lengths of 1.20: -tag_length since 1.21.
    expect(r.values['glyco_out']).toBe('auto')
    expect(r.values['tag_length']).toEqual(['4', '5'])
    expect(r.removed.map((c) => [c.name, c.kind])).toEqual([['glyco', 'set'], ['tag_lengths', 'renamed']])
    expect(r.values['digest_out']).toBe('/d/a & b.digest.tsv')
    const other = iniToValues(parseIni(exported.replace('NODE name="FASTag"', 'NODE name="IDFilter"')), initialValues())
    expect(importReport('f.ini', other).notTaken[0]).toBe('The file is for IDFilter, not FASTag: only the names FASTag knows were read.')
  })

  it('refuses a list for one value and an empty switch (review round 2)', () => {
    let x = ini.replace('<ITEM name="recon_fasta" value=""', '<ITEMLIST name="recon_fasta" type="input-file"><LISTITEM value="/d/h.fasta"/></ITEMLIST><ITEM name="x_unused" value=""')
    x = item(x, 'census_score', '')
    const r = iniToValues(parseIni(x), initialValues())
    expect(r.invalid.map((i) => [i.name, i.why])).toEqual(expect.arrayContaining([['recon_fasta', 'a list where one value is expected'], ['census_score', 'not true or false']]))
    expect(r.values['recon_fasta']).toBe('')
  })

  it('refuses a list for the output and a number for a path (review round 3)', () => {
    const x = ini.replace('<ITEM name="out" value=""', '<ITEMLIST name="out" type="output-file"><LISTITEM value="/d/a.tsv"/></ITEMLIST><ITEM name="x_unused2" value=""')
    const r = iniToValues(parseIni(x), initialValues())
    expect(r.out).toBe('')
    expect(r.invalid.map((i) => i.name)).toContain('out')
    const bad = parsePresetFile(JSON.stringify({ fastagPreset: 1, name: 'N', preset: { v: 2, base: 'defaults', diff: { recon_fasta: 123, tag_length: 4 } } })) as { dropped: string[]; preset: { diff: object } }
    expect(bad.dropped).toEqual(['recon_fasta'])
    // A number for -tag_length, as a preset of 1.20 held it: a one-item list.
    expect(bad.preset.diff).toEqual({ tag_length: ['4'] })
  })

  it('says why a file is not an INI', () => {
    expect(parseIni('not xml at all <').error).toBe('not a well-formed XML file')
    expect(parseIni('<?xml version="1.0"?><root/>').error).toBe('not a TOPP parameter file (no PARAMETERS element)')
    expect(parseIni('<PARAMETERS></PARAMETERS>').error).toBe('no tool section in the file')
    expect(parseIni('<PARAMETERS><NODE name="FASTag"/></PARAMETERS>').error).toBe('no parameters in the file')
  })
})

describe('preset files', () => {
  it('round-trip a preset, and drop names this FASTag does not know or values it refuses', () => {
    const text = presetFileText('Lab TMT', { v: 2, base: 'builtin:characterize', diff: { tag_length: ['4'], fixed_modifications: ['TMT6plex (K)'] } })
    const back = parsePresetFile(text)
    expect(back).toEqual({ name: 'Lab TMT', preset: { v: 2, base: 'builtin:characterize', diff: { tag_length: ['4'], fixed_modifications: ['TMT6plex (K)'] }, appVersion: APP_VERSION }, dropped: [], removed: '' })
    const odd = JSON.parse(text)
    odd.preset.diff = { ...odd.preset.diff, no_such: '1', extension: '99' }
    expect(parsePresetFile(JSON.stringify(odd))).toMatchObject({ dropped: ['no_such', 'extension'] })
    // Of the wrong type: dropped and said, never coerced (review round 1).
    odd.preset.diff = { extension: true, fixed_modifications: 'Phospho (S)', census_score: 1, other: { a: 1 } }
    const bad = parsePresetFile(JSON.stringify(odd)) as { dropped: string[]; preset: { diff: object } }
    expect(bad.dropped.sort()).toEqual(['census_score', 'extension', 'fixed_modifications', 'other'])
    expect(bad.preset.diff).toEqual({})
    expect(parsePresetFile('{"x":1}')).toEqual({ error: 'not a FASTag preset file' })
    // Round 2: a workflow this app does not know; a v1 preset's flat values.
    expect(parsePresetFile(JSON.stringify({ fastagPreset: 1, name: 'N', preset: { v: 2, base: 'builtin:no-such', diff: {} } }))).toEqual({ error: 'the preset is for a workflow this FASTag does not know (builtin:no-such)' })
    expect(parsePresetFile(JSON.stringify({ fastagPreset: 1, name: 'Old', preset: { tag_length: '5' } }))).toMatchObject({ preset: { diff: { tag_length: ['5'] } }, dropped: [] })
    expect(parsePresetFile('nope')).toEqual({ error: 'not a preset file (not JSON)' })
  })
})
