// What a run sends (paramLayout sentValues): the options of the 1.15.3 GUI
// (ALWAYS_SENT) and the workflow's own values, and every other option only
// when it differs from the CLI default. The CLI reads some options by
// whether they were given at all (optionGiven_), so an explicit default
// changes what it does.
import { describe, expect, it } from 'vitest'
import { ALWAYS_SENT, PARAM_BY_NAME, RECIPE_FIELDS, cliDefault, fillRecipe, forcedValue, isChanged, recipeNote, recipeOn, sentValues, sentValues as sentValuesFrom, syncRecipe } from '../paramLayout'
import { TASKS, baseValues, runValues, startValues, taskById } from './tasks'
import { applyPreset, presetDiff } from './presetDiff'
import type { ParamValue } from '../ParamField'
import { REMOVED } from './removedOptions'
import { perJobOutputs } from '../app/paths'

describe('the parameters a run sends', () => {
  for (const t of TASKS) {
    it(`a default ${t.label} run sends ALWAYS_SENT options and the workflow's values only`, () => {
      const v = startValues(`builtin:${t.id}`, '/d/a.tags.tsv')
      const sent = sentValues(v)
      const own = new Set(Object.keys(t.values))
      const extra = Object.keys(sent).filter((n) => !ALWAYS_SENT.has(n) && !own.has(n))
      expect(extra, t.id).toEqual([])
      // Every value the workflow changes goes (unless it is the default).
      for (const n of own) if (isChanged(n, v[n])) expect(Object.keys(sent), `${t.id}: ${n}`).toContain(n)
    })
  }

  it('leaves shortlist_specificity out under shortlist_protease auto, so the CLI picks semi for Asp-N', () => {
    const v = { ...startValues('builtin:db-reduction', '/d/a.tags.tsv'), recon_fasta: '/d/h.fasta', shortlist_protease: 'auto' }
    const sent = sentValues(v)
    expect(sent['shortlist_protease']).toBe('auto')
    expect('shortlist_specificity' in sent).toBe(false)
    // Given on purpose, it goes.
    expect(sentValues({ ...v, shortlist_specificity: 'semi' })['shortlist_specificity']).toBe('semi')
  })

  it('keeps the MSFragger conditional defaults: no search option at its default is named', () => {
    const v = { ...startValues('builtin:db-reduction', '/d/a.tags.tsv'), recon_fasta: '/d/h.fasta', search_engine: 'msfragger' }
    const sent = sentValues(v)
    for (const n of ['search_precursor_tolerance', 'search_precursor_unit', 'search_missed_cleavages', 'search_isotope_errors', 'shortlist_specificity', 'charge_min', 'ion_series_hybrid', 'pick_profile'])
      expect(n in sent, n).toBe(false)
  })

  it('sends a value and its unit as one', () => {
    const v = { ...startValues('builtin:db-reduction', '/d/a.tags.tsv'), recon_fasta: '/d/h.fasta' }
    expect('search_precursor_unit' in sentValues(v)).toBe(false)
    // A value goes with its unit: 10 Da is not 10 ppm.
    const ppm = sentValues({ ...v, search_precursor_tolerance: '10' })
    expect([ppm['search_precursor_tolerance'], ppm['search_precursor_unit']]).toEqual(['10', 'ppm'])
    const s = sentValues({ ...v, search_precursor_tolerance: '0.05', search_precursor_unit: 'Da' })
    expect(s['search_precursor_tolerance']).toBe('0.05')
    expect(s['search_precursor_unit']).toBe('Da')
    // The fragment tolerance (ALWAYS_SENT) goes with its unit.
    expect(s['fragment_tolerance_unit']).toBeDefined()
  })

  it('sends neither a cleared value nor its unit, whichever unit is chosen', () => {
    const v = startValues('builtin:export-tags', '/d/a.tags.tsv')
    for (const unit of ['Da', 'ppm']) {
      const sent = sentValues({ ...v, fragment_tolerance: '', fragment_tolerance_unit: unit })
      expect('fragment_tolerance' in sent, unit).toBe(false)
      expect('fragment_tolerance_unit' in sent, unit).toBe(false)
      const sub = sentValues({ ...startValues('builtin:db-reduction', '/d/a.tags.tsv'), recon_fasta: '/d/h.fasta', search_precursor_tolerance: ' ', search_precursor_unit: unit })
      expect('search_precursor_unit' in sub, unit).toBe(false)
    }
    // A value with its unit still goes as a pair.
    const da = sentValues({ ...v, fragment_tolerance: '0.02', fragment_tolerance_unit: 'Da' })
    expect([da['fragment_tolerance'], da['fragment_tolerance_unit']]).toEqual(['0.02', 'Da'])
  })

  // 1.20.1 (G5): the app's recipe rule is the CLI's (FASTag.cpp recipe_on):
  // a run that writes the shortlist, the reduced FASTA or a search-engine
  // configuration, with trypsin and -shortlist_defaults recipe, any engine.
  it('holds the shortlist recipe for every engine, as the CLI does (G5)', () => {
    const base = baseValues('builtin:export-tags')
    for (const engine of ['sage', 'comet', 'msfragger']) {
      const v = { ...base, recon_fasta: '/d/h.fasta', shortlist_out: 's.tsv', search_engine: engine }
      expect(recipeOn(v), engine).toBe(true)
      expect(cliDefault('shortlist_min_spectra', v), engine).toBe('1')
      expect(cliDefault('shortlist_max_evalue', v), engine).toBe('10')
      expect(forcedValue('shortlist_gapped', v)?.value, engine).toBe(true)
    }
    // The reduced FASTA or the configuration alone also takes the recipe.
    expect(recipeOn({ ...base, fasta_out: 'r.fasta' })).toBe(true)
    expect(recipeOn({ ...base, search_config_out: 'c.json' })).toBe(true)
    // Not without a shortlist output, not with another protease, not with plain defaults.
    expect(recipeOn(base)).toBe(false)
    expect(recipeOn({ ...base, shortlist_out: 's.tsv', shortlist_protease: 'auto' })).toBe(false)
    expect(recipeOn({ ...base, shortlist_out: 's.tsv', shortlist_defaults: 'plain' })).toBe(false)
    expect(cliDefault('shortlist_min_spectra', base)).toBe(PARAM_BY_NAME.get('shortlist_min_spectra')?.default)
  })

  it('says how to live with the forced gapped switch, and no longer names the engine (G5)', () => {
    const v = { ...baseValues('builtin:db-reduction'), recon_fasta: '/d/h.fasta' }
    const note = forcedValue('shortlist_gapped', v)?.note ?? ''
    expect(note).not.toMatch(/engine/i)
    expect(note).toMatch(/tryptic shortlist/)
    expect(note).toMatch(/other than Trypsin/)
    expect(forcedValue('shortlist_gapped', { ...v, shortlist_protease: 'auto' })).toBeNull()
  })

  // Under the recipe the form shows what runs. An untouched recipe field
  // shows 10/1/6/2 (syncRecipe) and is not named; an explicit 0.1/0/1 is
  // the user's and is sent, though it is the manifest default.
  it('shows the shortlist recipe in untouched fields outside Database reduction, with any engine, and sends an explicit 0.1/0/1', () => {
    const base = startValues('builtin:export-tags', '/d/a.tags.tsv')
    const before = { ...base, recon_fasta: '/d/h.fasta' }
    for (const engine of ['sage', 'msfragger']) {
      const v = syncRecipe(before, { ...before, shortlist_out: '/d/a.shortlist.tsv', search_engine: engine }, new Set(), base)
      expect([v['shortlist_max_evalue'], v['shortlist_min_spectra'], v['recon_min_length'], v['recon_missed_cleavages']], engine).toEqual(['10', '1', '6', '2'])
      expect(recipeNote('shortlist_max_evalue', v)).toMatch(/^Shortlist recipe default: FASTag uses 10/)
      const sent = sentValuesFrom(v, base)
      for (const n of ['shortlist_min_spectra', 'recon_min_length', 'recon_missed_cleavages', 'shortlist_gapped', 'shortlist_max_evalue']) expect(n in sent, `${engine} ${n}`).toBe(false)
      // The static defaults, entered on purpose: the CLI would use 10/1/6/2.
      const explicit = sentValuesFrom({ ...v, shortlist_max_evalue: '0.1', shortlist_min_spectra: '2', recon_min_length: '0', recon_missed_cleavages: '1' }, base)
      expect(explicit).toMatchObject({ shortlist_max_evalue: '0.1', shortlist_min_spectra: '2', recon_min_length: '0', recon_missed_cleavages: '1' })
      expect(recipeNote('shortlist_max_evalue', { ...v, shortlist_max_evalue: '0.1' })).toMatch(/^Shortlist recipe default is 10; this value is sent instead/)
      // The recipe off again (another protease): untouched fields go back to
      // the origin's value, an edited one keeps its own.
      const off = syncRecipe({ ...v, shortlist_max_evalue: '0.5' }, { ...v, shortlist_max_evalue: '0.5', shortlist_protease: 'auto' }, new Set(['shortlist_max_evalue']), base)
      expect([off['shortlist_max_evalue'], off['recon_min_length'], off['recon_missed_cleavages']]).toEqual(['0.5', '0', '1'])
      expect(recipeNote('shortlist_max_evalue', off)).toBeNull()
    }
  })

  it('keeps an explicit 0.1 under the shortlist recipe through a saved and loaded preset', () => {
    const base = baseValues('builtin:export-tags')
    const shown = syncRecipe(base, { ...base, recon_fasta: '/d/h.fasta', shortlist_out: 'shortlist.tsv', search_config_out: 'search.params', search_engine: 'msfragger' }, new Set(), base)
    const edited: Record<string, ParamValue> = { ...shown, shortlist_max_evalue: '0.1' }
    // Saved as useSession commitPreset does: the recipe fields as shown.
    const diff = presetDiff(base, edited)
    for (const n of RECIPE_FIELDS) diff[n] = edited[n]
    const loaded = fillRecipe(applyPreset({ v: 2, base: 'builtin:export-tags', diff }, ''), new Set(Object.keys(diff)))
    expect(loaded['shortlist_max_evalue']).toBe('0.1')
    expect(loaded['recon_min_length']).toBe('6')
    // Loaded, its values are the origin: 0.1 goes; the 6 the preset stores
    // is the recipe's and the workflow (Generate tags) sets none, so it is
    // not named (kimi #249: a save and load changed the shortlist header).
    const sent = sentValuesFrom(loaded, loaded, base)
    expect(sent['shortlist_max_evalue']).toBe('0.1')
    expect('recon_min_length' in sent).toBe(false)
    // A preset saved before the recipe fields were stored ran the recipe:
    // loaded over the workflow, an untouched field is not named.
    const old = fillRecipe(applyPreset({ v: 2, base: 'builtin:export-tags', diff: { shortlist_out: 'shortlist.tsv', search_config_out: 'search.params', search_engine: 'msfragger' } }, ''), new Set(['shortlist_out', 'search_config_out', 'search_engine']))
    expect(old['shortlist_max_evalue']).toBe('10')
    expect('shortlist_max_evalue' in sentValuesFrom(old, base)).toBe(false)
  })

  // kimi #249: saving and loading a preset does not change what a run sends.
  it('a recipe run sends the same before a preset save and after its load (any engine)', () => {
    for (const engine of ['sage', 'msfragger']) {
      const base = baseValues('builtin:export-tags')
      const shown = syncRecipe(base, { ...base, recon_fasta: '/d/h.fasta', shortlist_out: 'shortlist.tsv', search_engine: engine }, new Set(), base)
      const before = sentValuesFrom(shown, base, base)
      const diff = presetDiff(base, shown)
      for (const n of RECIPE_FIELDS) diff[n] = shown[n]
      const loaded = fillRecipe(applyPreset({ v: 2, base: 'builtin:export-tags', diff }, ''), new Set(Object.keys(diff)))
      const after = sentValuesFrom(loaded, loaded, baseValues('builtin:export-tags'))
      // A preset stores no input paths (the database is chosen again).
      expect({ ...after, recon_fasta: '' }, engine).toEqual({ ...before, recon_fasta: '' })
      for (const n of RECIPE_FIELDS) expect(n in after, `${engine} ${n}`).toBe(false)
    }
    // Over Database reduction the workflow's own recipe values still go.
    const db = baseValues('builtin:db-reduction')
    const sentDb = sentValuesFrom(db, { ...db, shortlist_max_evalue: '10' }, db)
    expect([sentDb['recon_min_length'], sentDb['recon_missed_cleavages'], sentDb['shortlist_gapped']]).toEqual(['6', '2', true])
  })

  // 1.16.4: Database reduction sends E-value 100 (the metaproteome held-out
  // PASS, Sage); choosing MSFragger shows the CLI's recipe value 10 (its
  // tested value), and back to Sage the workflow's 100.
  it('Database reduction: E-value 100, 10 while MSFragger is chosen', () => {
    const base = startValues('builtin:db-reduction', '/d/a.tags.tsv')
    expect(base['shortlist_max_evalue']).toBe('100')
    expect(recipeOn(base)).toBe(true)
    const msf = syncRecipe(base, { ...base, search_engine: 'msfragger' }, new Set(), base)
    expect(msf['shortlist_max_evalue']).toBe('10')
    expect('shortlist_max_evalue' in sentValuesFrom(msf, base)).toBe(false)
    const sage = syncRecipe(msf, { ...msf, search_engine: 'sage' }, new Set(), base)
    expect(sage['shortlist_max_evalue']).toBe('100')
    expect(sentValuesFrom(sage, base)['shortlist_max_evalue']).toBe('100')
    // Another protease and back keeps the workflow's 100 (G5: the recipe holds for Sage too).
    const auto = syncRecipe(sage, { ...sage, shortlist_protease: 'auto' }, new Set(), base)
    const back = syncRecipe(auto, { ...auto, shortlist_protease: 'trypsin' }, new Set(), base)
    expect(back['shortlist_max_evalue']).toBe('100')
    // An edited E-value stays through engine changes.
    const ed = syncRecipe({ ...base, shortlist_max_evalue: '50' }, { ...base, shortlist_max_evalue: '50', search_engine: 'msfragger' }, new Set(['shortlist_max_evalue']), base)
    expect(ed['shortlist_max_evalue']).toBe('50')
  })

  it('sends a value that differs from the shortlist recipe, even when it is the static default', () => {
    const base = startValues('builtin:db-reduction', '/d/a.tags.tsv')
    const v = { ...base, recon_fasta: '/d/h.fasta', search_engine: 'msfragger' }
    const sentValues = (x: Record<string, unknown>): Record<string, unknown> => sentValuesFrom(x, base)
    // The workflow's recipe values go with every engine (1.20.1; with
    // MSFragger the recipe-equal ones were left to the CLI before).
    const sent = sentValues(v)
    expect(sent).toMatchObject({ recon_min_length: '6', recon_missed_cleavages: '2', shortlist_gapped: true, shortlist_min_spectra: '1', shortlist_max_evalue: '100' })
    // E-value back to 0.1 (the static default): the CLI would use 10.
    expect(sentValues({ ...v, shortlist_max_evalue: '0.1' })['shortlist_max_evalue']).toBe('0.1')
    expect(sentValues({ ...v, recon_min_length: '0', recon_missed_cleavages: '1' })).toMatchObject({ recon_min_length: '0', recon_missed_cleavages: '1' })
    // Gapped placements cannot be turned off under the recipe: shown on, and an off is not sent.
    expect(forcedValue('shortlist_gapped', { ...v, shortlist_gapped: false })?.value).toBe(true)
    expect('shortlist_gapped' in sentValues({ ...v, shortlist_gapped: false })).toBe(false)
    const sage = sentValues({ ...v, search_engine: 'sage' })
    expect(sage).toMatchObject({ recon_min_length: '6', recon_missed_cleavages: '2', shortlist_max_evalue: '100', shortlist_gapped: true })
    // With another protease there is no recipe and nothing forced.
    expect(forcedValue('shortlist_gapped', { ...v, shortlist_protease: 'auto' })).toBeNull()
  })

  // The argv of every built-in workflow at its defaults, and of Database
  // reduction with each engine and protease as the form reaches them
  // (syncRecipe), pinned to what 1.20.0 sent: G5 changes no default run.
  // The one change, Database reduction with MSFragger and trypsin, is pinned
  // below it: it now names its recipe values as with Sage and Comet.
  const PINNED_1_20_0: Record<string, Record<string, unknown>> = {
    "export-tags": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": true, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "export-tags@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": true, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "run-qc": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "qc_out": "qc.tsv", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "digest_window": "0.008", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "run-qc@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "qc_out": "/d/a.qc.tsv", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "digest_window": "0.008", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "mass-shift": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "mass-shift@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "species": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_len": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "species@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_len": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "shortlist_min_spectra": "1", "shortlist_gapped": true, "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "/d/a.shortlist.tsv", "fasta_out": "/d/a.reduced.fasta", "search_config_out": "/d/a.search.json", "shortlist_min_spectra": "1", "shortlist_gapped": true, "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "triage": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "census": true, "census_score": true, "census_sorted_out": "census_sorted.tsv", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "triage@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "census": true, "census_score": true, "census_sorted_out": "/d/a.census_sorted.tsv", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "characterize": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_len": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "digest.tsv", "label_out": "label.tsv", "digest_models": "", "digest_tag_min": "100", "digest_window": "0.008", "digest_background_share": "0.05", "digest_silac_min": "50", "alkylation_out": "alkylation.tsv", "glyco": true, "glyco_out": "", "glyco_min_fraction": "0.1", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "characterize@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_len": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "/d/a.digest.tsv", "label_out": "/d/a.label.tsv", "digest_models": "", "digest_tag_min": "100", "digest_window": "0.008", "digest_background_share": "0.05", "digest_silac_min": "50", "alkylation_out": "/d/a.alkylation.tsv", "glyco": true, "glyco_out": "", "glyco_min_fraction": "0.1", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"}
  }
  const PINNED_UI_1_20_0: Record<string, Record<string, unknown>> = {
    "db-reduction(UI)+sage+trypsin": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "/d/h.fasta", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "shortlist_min_spectra": "1", "shortlist_gapped": true, "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction(UI)+sage+auto": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "/d/h.fasta", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "shortlist_protease": "auto", "shortlist_min_spectra": "1", "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction(UI)+comet+trypsin": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "/d/h.fasta", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "search_engine": "comet", "shortlist_min_spectra": "1", "shortlist_gapped": true, "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction(UI)+comet+auto": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "/d/h.fasta", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "shortlist_protease": "auto", "search_engine": "comet", "shortlist_min_spectra": "1", "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction(UI)+msfragger+trypsin": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "/d/h.fasta", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "search_engine": "msfragger", "shortlist_min_spectra": "1", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction(UI)+msfragger+auto": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "/d/h.fasta", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "shortlist_protease": "auto", "search_engine": "msfragger", "shortlist_min_spectra": "1", "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"}
  }
  // 1.21: the options of removed-options.tsv are constants at the old
  // defaults, so a run sends the argv of 1.20.0 less their names, and the
  // same output. The merged options (C) in their 1.21 spelling, as the app
  // maps a 1.20 record: -tag_length a list, -columns for -res_conf and
  // -proforma, -subsample (empty: all spectra) for the two subsample knobs.
  const REMOVED_NAMES = new Set(REMOVED.filter((r) => !r.value).map((r) => r.name))
  const of121 = (pin: Record<string, unknown>): Record<string, unknown> => {
    const out: Record<string, unknown> = Object.fromEntries(Object.entries(pin).filter(([k]) => !REMOVED_NAMES.has(k)))
    out['tag_length'] = [String(pin['tag_length'])]
    out['columns'] = pin['res_conf'] === true ? ['res_conf'] : []
    out['subsample'] = ''
    return out
  }
  // The CLI stops with exit 6 on a removed name or value: no workflow, at
  // its defaults or in Batch mode, sends one.
  it('no workflow sends a name or value of removed-options.tsv', () => {
    for (const t of TASKS) {
      for (const v of [baseValues(`builtin:${t.id}`), startValues(`builtin:${t.id}`, '/d/a.tags.tsv')]) {
        const run = runValues(taskById(t.id), v)
        for (const sent of [sentValuesFrom(run, v), sentValuesFrom(perJobOutputs(run, '/d/b.tags.tsv'), v)])
          for (const r of REMOVED) {
            if (!r.value) expect(sent, `${t.id}: -${r.name}`).not.toHaveProperty(r.name)
            else expect(String(sent[r.name] ?? ''), `${t.id}: -${r.name} ${r.value}`).not.toBe(r.value)
          }
      }
    }
  })

  it('sends what 1.20.0 sent for every workflow at its defaults (G5 changes no default run), less the names 1.21 removed', () => {
    expect(REMOVED_NAMES.has('massgap_window') && REMOVED_NAMES.has('diversity')).toBe(true)
    for (const t of TASKS) {
      const base = baseValues(`builtin:${t.id}`)
      expect(sentValuesFrom(runValues(taskById(t.id), base), base), t.id).toEqual(of121(PINNED_1_20_0[t.id]))
      const sv = startValues(`builtin:${t.id}`, '/d/a.tags.tsv')
      expect(sentValuesFrom(runValues(taskById(t.id), sv), base), `${t.id}@start`).toEqual(of121(PINNED_1_20_0[`${t.id}@start`]))
    }
    const base = baseValues('builtin:db-reduction')
    for (const engine of ['sage', 'comet', 'msfragger'])
      for (const protease of ['trypsin', 'auto']) {
        const prev = { ...base, recon_fasta: '/d/h.fasta' }
        let v = syncRecipe(prev, { ...prev, search_engine: engine }, new Set(), base)
        v = syncRecipe(v, { ...v, shortlist_protease: protease }, new Set(), base)
        const key = `db-reduction(UI)+${engine}+${protease}`
        const want = of121(engine === 'msfragger' && protease === 'trypsin'
          ? { ...PINNED_UI_1_20_0[key], recon_min_length: '6', recon_missed_cleavages: '2', shortlist_gapped: true }
          : PINNED_UI_1_20_0[key])
        expect(sentValuesFrom(runValues(taskById('db-reduction'), v), base), key).toEqual(want)
      }
  })

  it('sends an explicit Full specificity, and nothing for Automatic', () => {
    const v: Record<string, unknown> = { ...startValues('builtin:db-reduction', '/d/a.tags.tsv'), recon_fasta: '/d/h.fasta', shortlist_protease: 'auto' }
    expect(v['shortlist_specificity']).toBe('')
    expect(sentValues({ ...v, shortlist_specificity: 'full' })['shortlist_specificity']).toBe('full')
  })
})
