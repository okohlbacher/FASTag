// What a run sends (paramLayout sentValues): the options of the 1.15.3 GUI
// (ALWAYS_SENT) and the workflow's own values, and every other option only
// when it differs from the CLI default. The CLI reads some options by
// whether they were given at all (optionGiven_), so an explicit default
// changes what it does.
import { describe, expect, it } from 'vitest'
import { ALWAYS_SENT, PARAM_BY_NAME, isChanged, sentValues, sentValues as sentValuesFrom } from '../paramLayout'
import { TASKS, baseValues, presetValues, runValues, startValues, taskById } from './tasks'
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

  // 1.21 (Q20): the CLI has no implicit shortlist recipe; -preset
  // db_reduction holds it, and the app sends its values as values.
  it('a shortlist run outside Database reduction names no shortlist option at its default', () => {
    const base = startValues('builtin:export-tags', '/d/a.tags.tsv')
    for (const engine of ['sage', 'comet', 'msfragger']) {
      const v = { ...base, recon_fasta: '/d/h.fasta', shortlist_out: '/d/a.shortlist.tsv', search_engine: engine }
      const sent = sentValuesFrom(v, base)
      for (const n of ['shortlist_min_spectra', 'recon_min_length', 'recon_missed_cleavages', 'shortlist_gapped', 'shortlist_max_evalue']) expect(n in sent, `${engine} ${n}`).toBe(false)
      // A value entered goes; gapped placements are a choice of three.
      expect(sentValuesFrom({ ...v, shortlist_max_evalue: '10', shortlist_gapped: 'on' }, base)).toMatchObject({ shortlist_max_evalue: '10', shortlist_gapped: 'on' })
      expect(sentValuesFrom({ ...v, shortlist_gapped: 'off' }, base)['shortlist_gapped']).toBe('off')
    }
    expect(PARAM_BY_NAME.get('shortlist_gapped')?.choices).toEqual(['recipe', 'on', 'off'])
  })

  it('Database reduction sends the values of -preset db_reduction with every engine and protease, never -preset', () => {
    const base = startValues('builtin:db-reduction', '/d/a.tags.tsv')
    const want = presetValues('db_reduction')
    expect(want).toMatchObject({ tag_length: ['4'], extension: '6', shortlist_gapped: 'on', shortlist_max_evalue: '100' })
    for (const engine of ['sage', 'comet', 'msfragger'])
      for (const protease of ['trypsin', 'auto']) {
        const sent = sentValuesFrom({ ...base, recon_fasta: '/d/h.fasta', search_engine: engine, shortlist_protease: protease }, base)
        // Gapped placements count with trypsin only: inert, and not sent, under auto.
        const { shortlist_gapped: gapped, ...rest } = want
        expect(sent, `${engine} ${protease}`).toMatchObject(protease === 'trypsin' ? want : rest)
        expect(sent['shortlist_gapped'], `${engine} ${protease}`).toBe(protease === 'trypsin' ? gapped : undefined)
        expect('preset' in sent).toBe(false)
      }
    // E-value back to 0.1 is the CLI's default: left to it (no implicit recipe).
    expect('shortlist_max_evalue' in sentValuesFrom({ ...base, shortlist_max_evalue: '0.1' }, base)).toBe(false)
  })

  // kimi #249: saving and loading a preset does not change what a run sends.
  it('a shortlist run sends the same before a preset save and after its load', () => {
    for (const id of ['export-tags', 'db-reduction'] as const) {
      const base = baseValues(`builtin:${id}`)
      const v: Record<string, ParamValue> = { ...base, recon_fasta: '/d/h.fasta', shortlist_out: 'shortlist.tsv', search_engine: 'msfragger', shortlist_max_evalue: '0.1' }
      const before = sentValuesFrom(v, base)
      const loaded = applyPreset({ v: 2, base: `builtin:${id}`, diff: presetDiff(base, v) }, '')
      const after = sentValuesFrom(loaded, loaded)
      // A preset stores no input paths (the database is chosen again).
      expect({ ...after, recon_fasta: '' }, id).toEqual({ ...before, recon_fasta: '' })
    }
  })

  // Owner decision Q20: one table for the CLI's -preset and the workflows.
  it('each workflow holds its -preset values exactly', () => {
    for (const t of TASKS) {
      if (!t.preset) continue
      const p = presetValues(t.preset)
      expect(Object.keys(p).length, t.id).toBeGreaterThan(0)
      for (const [k, v] of Object.entries(p)) expect(t.values[k], `${t.id}: ${k}`).toEqual(v)
    }
    expect(TASKS.filter((t) => t.preset).map((t) => t.preset).sort()).toEqual(['characterize', 'db_reduction', 'export_tags', 'mass_shift', 'species'])
  })

  // The argv of every built-in workflow at its defaults, and of Database
  // reduction with each engine and protease, pinned to what 1.20.0 sent:
  // G5 changes no default run. The changes since are pinned below them.
  const PINNED_1_20_0: Record<string, Record<string, unknown>> = {
    "export-tags": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": true, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "export-tags@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": true, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "run-qc": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "qc_out": "qc.tsv", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "digest_window": "0.008", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "run-qc@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "qc_out": "/d/a.qc.tsv", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "digest_window": "0.008", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "mass-shift": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "mass-shift@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "3", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "species": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_length": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "species@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_length": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "shortlist.tsv", "fasta_out": "reduced.fasta", "search_config_out": "search.json", "shortlist_min_spectra": "1", "shortlist_gapped": true, "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "db-reduction@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "4", "extension": "6", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "orientation": "both", "isobaric_tolerance": "0.04", "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_missed_cleavages": "2", "recon_out": "", "recon_id_out": "", "recon_min_length": "6", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "shortlist_out": "/d/a.shortlist.tsv", "fasta_out": "/d/a.reduced.fasta", "search_config_out": "/d/a.search.json", "shortlist_min_spectra": "1", "shortlist_gapped": true, "shortlist_max_evalue": "100", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "triage": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "census": true, "census_score": true, "census_sorted_out": "census_sorted.tsv", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "triage@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "0", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": false, "species_out": "", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "census": true, "census_score": true, "census_sorted_out": "/d/a.census_sorted.tsv", "digest_out": "", "label_out": "", "digest_models": "", "glyco": false, "glyco_out": "", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "characterize": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_length": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "digest.tsv", "label_out": "label.tsv", "digest_models": "", "digest_tag_min": "100", "digest_window": "0.008", "digest_background_share": "0.05", "digest_silac_min": "50", "alkylation_out": "alkylation.tsv", "glyco": true, "glyco_out": "", "glyco_min_fraction": "0.1", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"},
    "characterize@start": {"fragment_tolerance": "20.0", "fixed_modifications": ["Carbamidomethyl (C)"], "tag_length": "3", "extension": "2", "max_evalue": "20.0", "max_tags": "50", "res_conf": false, "proforma": false, "usi_collection": "", "out_spectra": "", "tag_lengths": [], "gaps": "1", "gap_penalty": "100.0", "diversity": false, "fasta": "", "entrapment_fasta": "", "subsample_fraction": "0.0", "acquisition_check": "refuse", "subsample_spectra": "0", "recon_fasta": "", "recon_out": "", "recon_id_out": "", "delta_out": "", "massgap_out": "", "species": true, "species_out": "", "species_rank": "genus", "species_evidence": "best", "species_min_length": "0", "species_use_gapped": false, "species_deconvolve": false, "species_max_kmer_share": "1.0", "species_min_margin": "0.0", "taxdb": "", "taxonomy_nodes": "", "taxonomy_names": "", "digest_out": "/d/a.digest.tsv", "label_out": "/d/a.label.tsv", "digest_models": "", "digest_tag_min": "100", "digest_window": "0.008", "digest_background_share": "0.05", "digest_silac_min": "50", "alkylation_out": "/d/a.alkylation.tsv", "glyco": true, "glyco_out": "", "glyco_min_fraction": "0.1", "threads": "0", "no_deisotope": false, "max_peaks": "400", "peaks_per_window": "10", "variable_modifications": [], "fragment_tolerance_unit": "ppm"}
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
    // C1: an output path switches its report on (auto: the path the CLI
    // derives from -out); Q12: -shortlist_gapped is recipe, on or off.
    for (const [flag, opt] of [['species', 'species_out'], ['glyco', 'glyco_out'], ['census', 'census_out']])
      if (pin[flag] === true && !pin[opt]) out[opt] = 'auto'
    if (pin['shortlist_gapped'] === true) out['shortlist_gapped'] = 'on'
    else delete out['shortlist_gapped']
    // E (Q21, Q22): the renames, and the switches that became flags.
    for (const [old, now] of [['orientation', 'db_orientation'], ['min_filter_length', 'fasta_min_length'], ['species_min_len', 'species_min_length'], ['isotope_error', 'precursor_isotope_errors']])
      if (old in pin) out[now] = pin[old]
    if (pin['tolerance_by_analyzer'] === 'off') out['uniform_tolerance'] = true
    if (pin['subsume_tags'] === 'off') out['keep_subsumed_tags'] = true
    // (-gap_groups, a flag in 1.21 too, was removed in 1.22.0: REMOVED_NAMES drops it.)
    if (pin['extension_da_stop'] === 'on') out['extension_da_stop'] = true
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
        const v = { ...base, recon_fasta: '/d/h.fasta', search_engine: engine, shortlist_protease: protease }
        const key = `db-reduction(UI)+${engine}+${protease}`
        // 1.21 (Q20): with MSFragger and trypsin the form showed the CLI's
        // implicit recipe (E-value 10) and left it to the CLI; there is no
        // implicit recipe now, so the workflow's preset values go, E-value
        // 100 as with every other engine (the sanctioned output change).
        const want = of121(engine === 'msfragger' && protease === 'trypsin'
          ? { ...PINNED_UI_1_20_0[key], recon_min_length: '6', recon_missed_cleavages: '2', shortlist_gapped: true, shortlist_max_evalue: '100' }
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
