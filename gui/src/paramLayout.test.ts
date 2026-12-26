import { describe, expect, it } from 'vitest'
// @ts-ignore -- node built-in; the app's tsconfig has no node types
import { readFileSync } from 'node:fs'
import {
  PARAM_BY_NAME,
  PARAM_UI,
  hiddenReason,
  RENDERED,
  SECTIONS,
  conflicts,
  humanName,
  inertBecause,
  invalidBecause,
  invalidParams,
  isActive,
  masters,
  speciesReach,
  unknownParams,
  unplacedParams,
  choiceText,
  dependsOf,
  hintText,
  sentValues,
  uiOf,
  UNIT_PARAMS
} from './paramLayout'

// The pre-P5 tables, as views of PARAM_UI.
const DEPENDS = Object.fromEntries(Object.entries(PARAM_UI).flatMap(([n, u]) => (u.depends ? [[n, u.depends]] : [])))
const LABEL = Object.fromEntries(Object.entries(PARAM_UI).flatMap(([n, u]) => (u.label ? [[n, u.label]] : [])))

describe('layout completeness', () => {
  // unplacedParams() can only see what the manifest has; this is the other
  // direction.
  it('names no parameter the tool does not have', () => {
    expect(unknownParams()).toEqual([])
  })

  it('places every parameter the tool does have', () => {
    expect(unplacedParams()).toEqual([])
  })

  it('renders each parameter exactly once', () => {
    expect(RENDERED.length).toBe(new Set(RENDERED).size)
  })

  it("carries the tool default for threads, not TOPPBase's", () => {
    // FASTag's main() applies -threads 0 (half the cores); --help still prints
    // TOPPBase's 1, so the form must not trust the manifest here.
    expect(PARAM_BY_NAME.get('threads')?.default).toBe('0')
    expect(PARAM_BY_NAME.get('threads')?.description).toMatch(/half the logical cores/)
  })

  it('lists every section master among its own params', () => {
    for (const s of SECTIONS) if (s.master) expect(s.params).toContain(s.master)
  })
})

describe('dependencies', () => {
  const off: Record<string, unknown> = {}

  it('marks a dependent inert while its master is unset', () => {
    expect(inertBecause('species_rank', off)).toBe('species detection is off')
    expect(inertBecause('species_rank', { species_out: 'auto' })).toBeNull()
  })

  it('treats 0 as off for numeric masters', () => {
    expect(inertBecause('gap_penalty', { gaps: '0' })).not.toBeNull()
    expect(inertBecause('gap_penalty', { gaps: '1' })).toBeNull()
  })

  it('treats an empty path as off for file masters', () => {
    expect(inertBecause('db_orientation', { fasta: '  ' })).not.toBeNull()
    expect(inertBecause('db_orientation', { fasta: '/db.fasta' })).toBeNull()
  })

  it('requires BOTH masters where two are declared', () => {
    expect(inertBecause('species_use_gapped', { species_out: 'auto', gaps: '0' })).toBe('no gapped tags are produced')
    expect(inertBecause('species_use_gapped', { species_out: '', gaps: '1' })).toBe('species detection is off')
    expect(inertBecause('species_use_gapped', { species_out: 'auto', gaps: '1' })).toBeNull()
  })

  it('arms the subsample seed from a count or a share of -subsample', () => {
    expect(inertBecause('subsample_seed', off)).not.toBeNull()
    expect(inertBecause('subsample_seed', { subsample: '0' })).not.toBeNull()
    expect(inertBecause('subsample_seed', { subsample: '500' })).toBeNull()
    expect(inertBecause('subsample_seed', { subsample: '10%' })).toBeNull()
  })

  // 1.21: the merged options' values, as the CLI parses them (CliValues.h).
  it('checks -subsample and -complement_window as the CLI reads them', () => {
    const bad = (name: string, v: string): string | null => invalidBecause(PARAM_BY_NAME.get(name)!, v)
    // As the CLI: "+n", "00", the int range, the decimal point moved as text (100.00000000000001% reads as 1).
    for (const ok of ['', '0', '00', '+5', '5000', '2147483647', '10%', '0.5%', '100%', '100.00000000000001%']) expect(bad('subsample', ok), ok).toBeNull()
    for (const no of ['0%', '101%', '-5', '1.5', 'ten', '%', '2147483648', '1e2%']) expect(bad('subsample', no), no).not.toBeNull()
    for (const ok of ['', 'auto', 'auto:0.03Da', '0.02Da', '0.5fragment', '1e-9Da']) expect(bad('complement_window', ok), ok).toBeNull()
    for (const no of ['Da', '0Da', 'auto:', 'auto:0.03', '0.02', '-1fragment', 'fragment', '1e-12Da']) expect(bad('complement_window', no), no).not.toBeNull()
    // A list of choices: only its choices.
    expect(invalidBecause(PARAM_BY_NAME.get('columns')!, ['res_conf', 'terminus'])).toBeNull()
    expect(invalidBecause(PARAM_BY_NAME.get('columns')!, ['res_conf', 'nope'])).toMatch(/^nope: not one of/)
  })

  // 1.21: the only Run QC field left; the CLI warns and ignores it with an
  // .mzQC report, so the form greys it out there, with the reason.
  it('reads the PSM calibration table only for a TSV QC report', () => {
    expect(inertBecause('qc_psm_calibration', off)).toMatch(/only the QC report/)
    expect(inertBecause('qc_psm_calibration', { qc_out: '/r/q.tsv' })).toBeNull()
    expect(inertBecause('qc_psm_calibration', { qc_out: '/r/run.qc.mzQC' })).toBe('an .mzQC report holds no PSM estimate')
    expect(inertBecause('qc_psm_calibration', { qc_out: '/r/run.MZQC' })).not.toBeNull()
    const v = { qc_out: '/r/run.qc.mzQC', qc_psm_calibration: '/r/lab.tsv' }
    expect(sentValues(v)).not.toHaveProperty('qc_psm_calibration')
    expect(sentValues({ ...v, qc_out: '/r/q.tsv' })).toMatchObject({ qc_psm_calibration: '/r/lab.tsv' })
  })

  it('never depends on a parameter that is not itself rendered', () => {
    // A master hidden from the form would leave its dependents permanently
    // greyed out with no way to switch them on.
    for (const [name, deps] of Object.entries(DEPENDS))
      if (RENDERED.includes(name)) for (const d of deps) for (const m of masters(d)) expect(RENDERED).toContain(m)
  })

  it('depends only on parameters the tool has', () => {
    for (const [name, deps] of Object.entries(DEPENDS))
      if (PARAM_BY_NAME.has(name)) for (const d of deps) for (const m of masters(d)) expect(PARAM_BY_NAME.has(m)).toBe(true)
  })

  it('reads a checkbox, a number and a path the same way', () => {
    expect(isActive('x', { x: true })).toBe(true)
    expect(isActive('x', { x: false })).toBe(false)
    expect(isActive('x', { x: '0' })).toBe(false)
    expect(isActive('x', { x: '2' })).toBe(true)
    expect(isActive('x', { x: '' })).toBe(false)
    expect(isActive('x', { x: '/some/path' })).toBe(true)
    expect(isActive('x', {})).toBe(false)
  })
})

describe('field validation', () => {
  it('blocks numeric overflow before a run reaches the CLI', () => {
    const spec = PARAM_BY_NAME.get('fragment_tolerance')!
    expect(invalidBecause(spec, '1e999')).toBe('must be a finite number')
    expect(invalidBecause(spec, '-1e999')).toBe('must be a finite number')
    expect(invalidParams({ fragment_tolerance: '1e999' })).toMatchObject({ fragment_tolerance: 'must be a finite number' })
    expect(invalidBecause(spec, '2e1')).toBeNull()
  })

  // The CLI declares fragment_tolerance >= 1e-9 (restrictions="1.0e-09:" in
  // the CTD); 0 and negatives read as "greater than 0", not "at least 1e-9".
  it('requires fragment_tolerance greater than 0', () => {
    const spec = PARAM_BY_NAME.get('fragment_tolerance')!
    expect(spec.min).toBe(1e-9)
    expect(invalidBecause(spec, '0')).toBe('must be greater than 0')
    expect(invalidBecause(spec, '-1')).toBe('must be greater than 0')
    expect(invalidBecause(spec, '1e-12')).toBe('must be at least 1e-9')
    expect(invalidBecause(spec, '0.02')).toBeNull()
  })
})

describe('preflight conflicts', () => {
  it('reads a cleared tag_length as its default 3, as the CLI does', () => {
    const v = { species_out: 'auto', tag_length: '', extension: '2' }
    expect(speciesReach(v, 7)).toBeNull()
    expect(conflicts(v, { taxdbK: 7 })).toEqual([])
    expect(speciesReach({ species_out: 'auto', tag_length: '3', extension: '1' }, 7)).toMatchObject({ reach: 5, k: 7, option: 'tag_length' })
  })

  it('refuses part of the taxdb/taxonomy_nodes/taxonomy_names set', () => {
    const c = conflicts({ species_out: 'auto', taxdb: '/d/x.taxdb' })
    expect(c.map((x) => x.params)).toEqual([['taxonomy_nodes', 'taxonomy_names']])
    expect(conflicts({ species_out: 'auto', taxdb: '/a', taxonomy_nodes: '/b', taxonomy_names: '/c' })).toEqual([])
    expect(conflicts({ species_out: '', taxdb: '/d/x.taxdb' })).toEqual([])
  })

  // "QC monitoring requires a full run" (FASTag.cpp).
  it('refuses the acquisition monitor with subsampling, and offers to turn it off', () => {
    const on = { qc_out: 'qc.tsv', qc_monitor: true }
    const c = conflicts({ ...on, subsample: '10%' })
    expect(c.map((x) => x.params)).toEqual([['subsample', 'qc_monitor']])
    expect(c[0].fix?.values).toEqual({ qc_monitor: false })
    expect(conflicts({ ...on, subsample: '0' })).toEqual([])
    // Without a QC report, or with an .mzQC one, the monitor is inert (not sent): nothing to refuse.
    expect(conflicts({ qc_monitor: true, subsample: '10%' })).toEqual([])
    expect(conflicts({ qc_out: 'run.mzQC', qc_monitor: true, subsample: '10%' })).toEqual([])
  })

  // "Dip options require -qc_monitor": a setting of the monitor is sent only when the monitor is.
  it('sends the monitor settings only with a live monitor, and refuses the values the CLI refuses', () => {
    const set = { qc_monitor: true, qc_dip_min_s: '5', qc_dip_trim_pct: '10', qc_ms1_ref: '445.120025' }
    expect(Object.keys(sentValues({ ...set, qc_out: 'qc.tsv' })).sort()).toEqual(['qc_dip_min_s', 'qc_dip_trim_pct', 'qc_monitor', 'qc_ms1_ref', 'qc_out'])
    expect(Object.keys(sentValues({ ...set, qc_out: 'run.mzQC' }))).toEqual(['qc_out'])
    expect(sentValues({ ...set, qc_out: '' })).toEqual({})
    expect(sentValues({ ...set, qc_out: 'qc.tsv', qc_monitor: false })).toEqual({ qc_out: 'qc.tsv' })
    const live = { qc_out: 'qc.tsv', qc_monitor: true }
    expect(invalidParams({ ...live, qc_dip_min_s: '-1', qc_dip_trim_pct: '50', qc_ms1_ref: '-3', qc_ms2_ref: '-1' })).toMatchObject({
      qc_dip_min_s: expect.any(String),
      qc_dip_trim_pct: 'must be below 50',
      qc_ms1_ref: expect.any(String),
      qc_ms2_ref: expect.any(String)
    })
    expect(invalidParams({ ...live, qc_dip_min_s: '0', qc_dip_trim_pct: '49.9', qc_ms1_ref: '0', qc_ms2_ref: '147.112804' })).toEqual({})
  })

  // Round 4, 4: the combinations FASTag refuses with ILLEGAL_PARAMETERS.
  it('refuses exact identification matching with subsampling', () => {
    const ids = { census_out: 'auto', census_ids: '/d/a.idXML', census_ids_exact: true }
    const c = conflicts({ ...ids, subsample: '10%' })
    expect(c.map((x) => x.params[0])).toEqual(['subsample'])
    expect(c[0].note).toMatch(/^census_ids_exact needs every spectrum read/)
    expect(conflicts({ ...ids, subsample: '5000' })).toHaveLength(1)
    expect(conflicts({ ...ids, subsample: '0' })).toEqual([])
    // Without identifications the switch is inert: nothing to refuse.
    expect(conflicts({ census_out: 'auto', census_ids_exact: true, subsample: '10%' })).toEqual([])
  })

  it('never sends a Comet template left set after the engine changed', () => {
    const v = { search_config_out: '/d/a.search.json', recon_fasta: '/d/h.fasta', search_config_template: '/d/comet.params', search_engine: 'sage' }
    expect(inertBecause('search_config_template', v)).toMatch(/written complete/)
    expect('search_config_template' in sentValues(v)).toBe(false)
    expect(conflicts(v)).toEqual([])
    expect(inertBecause('search_config_template', { ...v, search_engine: 'comet' })).toBeNull()
    expect(sentValues({ ...v, search_engine: 'comet' })['search_config_template']).toBe('/d/comet.params')
  })
})

// Round 4, 5: every dependency agrees with the reader column of the CLI's
// IgnoredOption table (src/FASTag.cpp): the option is live with its reader
// on and inert with it off.
describe('dependencies follow the CLI reader table', () => {
  const cpp = readFileSync('../src/FASTag.cpp', 'utf8')
  const block = cpp.slice(cpp.indexOf('const IgnoredOption ignored[] = {'), cpp.indexOf('for (const IgnoredOption& r : ignored)'))
  const rows = [...block.matchAll(/\{"(\w+)",\s*(?:\w+\s*\?\s*)?"([^"]+)"/g)].map((m) => ({ option: m[1], reader: m[2] }))
  const ids = { census_out: 'auto', census_ids: '/d/a.idXML' }
  // Each reader: values that turn it on, and values that leave it off (the
  // nearest that do not: a search configuration alone for the shortlist).
  const READERS: Record<string, { on: Record<string, unknown>[]; off: Record<string, unknown>[] }> = {
    '-digest_out': { on: [{ digest_out: 'd.tsv' }], off: [{}] },
    '-glyco_out': { on: [{ glyco_out: 'auto' }], off: [{}] },
    '-species_out': { on: [{ species_out: 'auto' }], off: [{}] },
    '-acquisition_check refuse or warn': { on: [{ acquisition_check: 'warn' }, { acquisition_check: 'refuse' }], off: [{ acquisition_check: 'off' }] },
    '-ion_series auto': { on: [{ ion_series: 'auto' }], off: [{ ion_series: 'by' }] },
    '-unknown_charge enumerate or -check_header_charge': {
      on: [{ unknown_charge: 'enumerate' }, { check_header_charge: 'warn' }],
      off: [{ unknown_charge: 'assume2', check_header_charge: 'off' }]
    },
    '-check_header_charge warn or both': { on: [{ check_header_charge: 'warn' }, { check_header_charge: 'both' }], off: [{ check_header_charge: 'off' }] },
    '-fasta_out': { on: [{ fasta_out: 'r.fasta' }], off: [{ shortlist_out: 's.tsv', search_config_out: 'c.json' }] },
    '-shortlist_out or -fasta_out': { on: [{ shortlist_out: 's.tsv' }, { fasta_out: 'r.fasta' }], off: [{ search_config_out: 'c.json' }] },
    '-shortlist_out, -fasta_out or -search_config_out': { on: [{ search_config_out: 'c.json' }, { shortlist_out: 's.tsv' }], off: [{}] },
    '-shortlist_protease other than trypsin': { on: [{ shortlist_out: 's.tsv', shortlist_protease: 'auto' }], off: [{ shortlist_out: 's.tsv', shortlist_protease: 'trypsin' }] },
    '-search_config_out': { on: [{ search_config_out: 'c.json', search_engine: 'comet' }], off: [{ shortlist_out: 's.tsv' }] },
    '-species_call decoy': { on: [{ species_out: 'auto', species_call: 'decoy' }], off: [{ species_out: 'auto', species_call: 'none' }] },
    '-alkylation_out': { on: [{ alkylation_out: 'a.tsv' }], off: [{}] },
    '-census_out': { on: [{ census_out: 'auto' }, { census_summary_out: '/d/s.tsv' }], off: [{}] },
    '-census_ids': { on: [ids], off: [{ census_out: 'auto' }] },
    '-census_score': { on: [{ census_out: 'auto', census_score: true }], off: [{ census_out: 'auto' }] },
    '-census_out with -fasta': { on: [{ census_out: 'auto', fasta: '/d/db.fasta' }], off: [{ census_out: 'auto' }, { fasta: '/d/db.fasta' }] },
    // 1.20.1 (G6, G9); 1.21: the form tells an .mzQC report from a TSV one.
    '-qc_out with a .tsv report (an .mzQC report has no PSM estimate)': { on: [{ qc_out: 'q.tsv' }], off: [{}, { qc_out: 'q.mzQC' }] },
    'the per-analyser tolerance (not -uniform_tolerance)': { on: [{}], off: [{ uniform_tolerance: true }] },
    // 1.29.1: the SILAC call is a row of the TSV report (the form has no QC-only run without tags).
    '-qc_out with a .tsv report, or without -out, and without -subsample (only such a report has a SILAC call)': {
      on: [{ qc_out: 'q.tsv' }],
      off: [{}, { qc_out: 'q.mzQC' }]
    }
  }
  // Read under a further condition of the table's `read` column.
  const ALSO_OFF: Record<string, Record<string, unknown>[]> = {
    census_ids_fdr: [{ ...ids, census_ids_accept: 'all' }],
    qc_no_silac: [{ qc_out: 'q.tsv', subsample: '10%' }]
  }
  // Options a product checkbox drives, and options the CLI accepts without
  // a reader of their own in the form: their reports are their checkbox.
  const FORM_ONLY = new Set(['species_out', 'glyco_out', 'census_out', 'census_summary_out', 'census_sorted_out', 'census_score', 'census_ids', 'species_call'])

  it('reads the table', () => {
    expect(rows.length).toBeGreaterThan(45)
    for (const r of rows) expect(READERS[r.reader], `${r.option}: reader ${r.reader}`).toBeDefined()
  })

  for (const r of rows) {
    // A unit goes with its value (sentValues), so the value's dependency is its.
    if (FORM_ONLY.has(r.option) || !RENDERED.includes(r.option) || UNIT_PARAMS.has(r.option)) continue
    it(`${r.option} is read for ${r.reader}`, () => {
      const rd = READERS[r.reader]
      for (const on of rd.on) expect(inertBecause(r.option, on), `${r.option} with ${JSON.stringify(on)}`).toBeNull()
      for (const off of [...rd.off, ...(ALSO_OFF[r.option] ?? [])]) expect(inertBecause(r.option, off), `${r.option} with ${JSON.stringify(off)}`).not.toBeNull()
    })
  }
})

describe('labels', () => {
  it('labels only rendered parameters, each with its own words', () => {
    for (const name of Object.keys(LABEL)) {
      expect(PARAM_BY_NAME.has(name), name).toBe(true)
      expect(hiddenReason(name), name).toBeUndefined()
      expect(RENDERED, name).toContain(name)
    }
    expect(new Set(Object.values(LABEL)).size).toBe(Object.keys(LABEL).length)
    expect(humanName('tag_length')).toBe('Seed length')
  })
})

// Review round 3: no flag, CLI word or version note reaches a label, a
// choice, the one line under a field or the note of an inert field.
describe('the words of the form', () => {
  const FLAG = /(^|[\s(])-[a-z]+_[a-z_]+\b/
  const SNAKE = new RegExp(`\\b(${RENDERED.filter((n) => n.includes('_')).join('|')})\\b`)
  const CLI_WORDS = /\breconcil|\bCLI\b|\bAssume2\b|\bheld-out\b/i
  const VERSION = /\b1\.1\d(\.\d+)?\b/
  for (const name of RENDERED) {
    it(`${name}: label, choices, hint and inert note are in words`, () => {
      const texts = [humanName(name), hintText(name, ''), ...(PARAM_BY_NAME.get(name)?.choices ?? []).map((c) => choiceText(name, c)), ...dependsOf(name).map((d) => d.note)]
      for (const t of texts) {
        expect(t, `${name}: ${t}`).not.toMatch(FLAG)
        expect(t, `${name}: ${t}`).not.toMatch(SNAKE)
        expect(t, `${name}: ${t}`).not.toMatch(CLI_WORDS)
        expect(t, `${name}: ${t}`).not.toMatch(VERSION)
      }
    })
  }
})

// Round 5: dependencies and refusals the CLI applies that the form missed.
describe('round 5 dependencies and conflicts', () => {
  const base: Record<string, unknown> = {}
  for (const [n, s] of PARAM_BY_NAME) base[n] = s.type === 'bool' ? s.default === 'true' : s.default

  it('the alkylation proteome is replaced by a placement database or the placements', () => {
    const on = { ...base, alkylation_out: '/d/a.alkylation.tsv' }
    expect(inertBecause('alkylation_proteome', on)).toBeNull()
    expect(inertBecause('alkylation_proteome', { ...on, recon_fasta: '/d/db.fasta' })).toMatch(/Protein database/)
    expect(inertBecause('alkylation_proteome', { ...on, shortlist_out: '/d/a.shortlist.tsv' })).toMatch(/or on the Filter database when no Protein database is set/)
  })

  it('the ranking needs the census as well as the score', () => {
    expect(inertBecause('census_sorted_out', { ...base, census_score: true })).toMatch(/identifiability table/)
    expect(inertBecause('census_sorted_out', { ...base, census_out: 'auto', census_score: true })).toBeNull()
  })

  it('shortlist_force and shortlist_decoy_affix follow the outputs that read them', () => {
    const only = { ...base, shortlist_out: '/d/a.shortlist.tsv' }
    expect(inertBecause('shortlist_force', only)).not.toBeNull()
    expect(inertBecause('shortlist_decoy_affix', only)).toBeNull()
    const cfg = { ...base, search_config_out: '/d/a.search.json' }
    expect(inertBecause('shortlist_force', cfg)).toBeNull()
    expect(inertBecause('shortlist_decoy_affix', cfg)).not.toBeNull()
  })

  it('refuses isotope offsets at a low-resolution tolerance, and auto modes on mzPeak, each with its fix', () => {
    const iso = conflicts({ ...base, precursor_isotope_errors: ['0', '1'], fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da' })
    expect(iso.map((c) => c.params[0])).toContain('precursor_isotope_errors')
    expect(iso.find((c) => c.params[0] === 'precursor_isotope_errors')!.fix!.values).toEqual({ precursor_isotope_errors: ['0'] })
    expect(conflicts({ ...base, isotope_error: ['1'], fragment_tolerance: '20', fragment_tolerance_unit: 'ppm' }).map((c) => c.params[0])).not.toContain('precursor_isotope_errors')
    const auto = { ...base, complement_window: 'auto' }
    expect(conflicts(auto, { input: '/d/run.mzML' }).map((c) => c.params[0])).toEqual([])
    expect(conflicts(auto, { input: '/d/run.mzpeak' }).map((c) => c.params[0])).toEqual(['complement_window'])
    expect(conflicts({ ...base, complement_window: 'auto:0.03Da' }, { input: '/d/run.mzpeak' }).map((c) => c.params[0])).toEqual(['complement_window'])
    // Empty (auto at a Da tolerance) keeps the Da window on mzPeak.
    expect(conflicts({ ...base, complement_window: '', fragment_tolerance_unit: 'Da' }, { input: '/d/run.mzpeak' })).toEqual([])
  })

  // Round 6, 9: a batch's queued mzPeak files are checked as the one file is.
  it('checks every queued input of a batch, naming the mzPeak files', () => {
    const auto = { ...base, complement_window: 'auto' }
    expect(conflicts(auto, { inputs: ['/d/a.mzML', '/d/b.mzML'] })).toEqual([])
    const c = conflicts(auto, { inputs: ['/d/a.mzML', '/d/b.mzpeak', '/d/c.mzPeak'] })
    expect(c.map((x) => x.params[0])).toEqual(['complement_window'])
    expect(c[0].note).toMatch(/b\.mzpeak, c\.mzPeak in this batch/)
    expect(c[0].fix?.values).toEqual({ complement_window: '' })
  })
})
