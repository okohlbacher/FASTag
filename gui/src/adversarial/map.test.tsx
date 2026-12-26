// Facts about the parameter manifest and the form: choices, types and
// columns as the CLI declares them.
import { describe, expect, it } from 'vitest'
import { render, screen, within } from '@testing-library/react'
import manifest from '../params.generated.json'
import { PARAM_BY_NAME, RENDERED, HIDDEN_PARAMS } from '../paramLayout'
import SpeciesPanel from '../SpeciesPanel'

const raw = (name: string) => (manifest.params as { name: string; choices?: string[] }[]).find((p) => p.name === name)

describe('map: param overlay vs CLI manifest', () => {
  it('db_orientation (-orientation until 1.20) offers exactly the manifest choices the 1.9.0 CLI accepts', () => {
    expect(raw('db_orientation')?.choices).toEqual(['both', 'forward'])
    expect(PARAM_BY_NAME.get('db_orientation')?.choices).toEqual(['both', 'forward'])
  })
  it('species_rank offers "domain", the bundled taxdump rank, not superkingdom', () => {
    const c = PARAM_BY_NAME.get('species_rank')?.choices ?? []
    expect(c).toContain('domain')
    expect(c).not.toContain('superkingdom')
  })
  it('renders 113 parameters and hides 24: boilerplate, options the GUI drives itself, the mzQC reading modes of 1.18, params_out of 1.20.1 and preset of 1.21', () => {
    // 1.10.0 added species_evidence (rendered) to the 1.9.0 set; 1.12.0 adds
    // 64 options (8 of them #17 -search_shifts), hidden until each has its GUI design, except
    // acquisition_check: its default refuses raw DIA, so the form offers warn/off.
    // 1.13 adds ion_series_photo (backlog item 11, experimental, hidden).
    // 1.13 adds ion_series_hybrid (backlog item 10, experimental, hidden).
    // 1.13 adds the 3 experimental -check_header_* options (backlog #14), hidden.
    // 1.13 item 20 adds shortlist_protease and shortlist_specificity (hidden, experimental).
    // Label discovery adds 8 experimental options (-label_discovery_out and
    // 7 advanced), hidden.
    // Pinned on purpose: moving a parameter between a section and hidden must
    // fail here; a manifest regeneration updates these counts deliberately.
    // 1.13 adds label_call_min_tags (backlog #8, experimental, hidden).
    // 1.13 item 15 adds complement_probe (hidden, experimental).
    // 1.14 removes label discovery, label_call_min_tags, ion_series_photo, species_reagents and
    // pick_unknown_type: the names stay (no effect), hidden, so these counts do not change.
    // 1.14 also removes -search_shifts and its 7 options, hidden before and after.
    // 1.21 removes these 21 names and mzpeak_read_memory from the CLI (data/cli/removed-options.tsv).
    // The workflows (doc/GUI-WORKFLOWS.md 4) place every option of 1.15.3 in a group.
    // 1.15.4 adds shortlist_defaults, hidden: Database reduction sets the
    // recipe values itself. 1.15.5 adds tolerance_by_analyzer and
    // fragment_tolerance_itms, rendered under Advanced (Fragment tolerance by analyzer).
    // 1.16 adds terminus and subsume_tags, rendered (Tag columns and files).
    // (The six tag-merging options of the development builds after 1.15.7,
    // four rendered and two hidden, were never released and are gone.)
    // Feedback 422372a2 adds recon_proteome, rendered (Mass-shift survey, Inputs).
    // 1.29.1 adds qc_no_silac, rendered (Run QC).
    // gaps-da adds gaps_da, rendered (Tagging, advanced).
    // 1.17 adds census_mirror_check, rendered; F5 adds recon_loc_detail, rendered (Placement, advanced).
    // gap-groups adds gap_groups, rendered (Tagging, advanced; experimental); 1.22.0 removes it.
    // F5 follow-ups add recon_loc_neutral_loss, rendered (Placement, advanced).
    // #151 adds extension_da_stop, rendered (Tagging, advanced).
    // The #151 follow-up adds extension_ppm_stop, rendered (Tagging, advanced).
    // 1.29.0 removes delta_loc_model (rendered).
    // 1.21 B and D remove 47 rendered options (gaps_da among them) and turn
    // the 30 thresholds into constants (data/cli/removed-options.tsv).
    // 1.21 C merges ten rendered options into three: tag_length (tag_lengths),
    // subsample, complement_window, columns (terminus, proforma, res_conf)
    // and recon_fasta (recon_proteome).
    // 1.21 C1 removes the switches glyco, species and census: a report's path switches it on.
    // 1.22.0 removes gap_groups (rendered).
    // The QC monitor in the app: qc_monitor, its two reference ions and its two drop settings, rendered (Run QC).
    expect(RENDERED.length).toBe(113)
    // 1.13 digqual adds digest_quality, hidden as experimental.
    // TMT pseudo-residue and reporter filtering add two hidden experimental options.
    // post-1.13.1 adds search_missed_cleavages and search_nterm_acetyl (by engine), hidden.
    // species_reagents (reagent calls of -species_call explain) adds one hidden experimental option.
    // post-1.13.1 adds shortlist_exact_only (msfragger gapped default off), hidden as experimental.
    // 1.14 removes shortlist_exact_only (failed its held-out test): the name stays, hidden, advanced since.
    // 1.16 adds census_ids_accept (command-line only), hidden.
    // 1.16 adds fasta_proteins, hidden: the GUI sets it to 3 whenever a filter database is given.
    // 1.16 adds data_paths, hidden: the app's check before a run asks the engine with it.
    // 1.17 adds label_format (experimental -label_out format 2), hidden: command-line only.
    // Wave 2026-12-02 adds alkylation_alias_budget, hidden: a CLI-only research option.
    // 1.18 adds qc_read (the app's reader of .mzQC reports) and the command-line mode qc_merge with its two outputs, hidden.
    // Alkylation phase 2 adds alkylation_resolved_alias and alkylation_immonium_gate, hidden: CLI-only research options.
    // 1.20.1 adds params_out (G14), hidden: the app records each run in History.
    // 1.21 removes 22 hidden options (data/cli/removed-options.tsv), then
    // label_format and alkylation_resolved_alias.
    // 1.21 C8 removes shortlist_defaults and adds preset, hidden: the app sets each value itself.
    // 1.21.3 replaces alkylation_alias_budget (removed: the budget is the default) by its off-switch
    // alkylation_alias_needs_database, hidden as before.
    // The QC monitor adds seven options, hidden: command-line only; five of them moved into the form
    // (qc_dips_out and qc_dip_refs stay command-line only).
    expect(HIDDEN_PARAMS.length).toBe(24)
    for (const n of ['resolved_out', 'tag_graph_out', 'resolve_score', 'resolve_threshold', 'resolve_max_evalue', 'resolve_join'])
      expect([...RENDERED, ...HIDDEN_PARAMS]).not.toContain(n)
    for (const n of ['columns', 'keep_subsumed_tags']) expect(RENDERED).toContain(n)
    expect(HIDDEN_PARAMS).toContain('preset')
    for (const n of ['uniform_tolerance', 'fragment_tolerance_itms']) expect(RENDERED).toContain(n)
    for (const n of ['qc_out', 'census_score', 'census_sorted_out', 'delta_spectra_out', 'census_ids_accept', 'search_missed_cleavages', 'digest_quality', 'ion_series_hybrid', 'shortlist_protease', 'check_header_out'])
      expect(RENDERED).toContain(n)
    for (const n of ['progress_events', 'probe_input', 'dump_spectrum', 'fasta_proteins', 'data_paths', 'alkylation_alias_needs_database', 'alkylation_immonium_gate']) expect(HIDDEN_PARAMS).toContain(n)
    for (const r of manifest.removed.filter((r) => !r.value)) expect([...RENDERED, ...HIDDEN_PARAMS]).not.toContain(r.name)
    expect(RENDERED).toContain('acquisition_check')
    expect(PARAM_BY_NAME.get('acquisition_check')?.choices).toEqual(['refuse', 'warn', 'off'])
    expect(RENDERED).toContain('recon_fasta')
    expect(manifest.params.length).toBe(137) // 1.29.1: + qc_no_silac; 1.15.5: 185 + shortlist_defaults, tolerance_by_analyzer, fragment_tolerance_itms; 1.16: + terminus, subsume_tags, fasta_proteins, data_paths; feedback 422372a2: + recon_proteome; gaps-da: + gaps_da; 1.17: + census_mirror_check; gap-groups: + gap_groups; wave 2026-12-02: + alkylation_alias_budget; F5: + recon_loc_detail; 1.18: + qc_psm_estimate; 1.17 silac: + label_format; wave 2026-12-02: + qc_psm_estimate_v2, qc_psm_calibration, qc_merge, qc_merge_out, qc_merge_tsv, qc_read; F5 follow-ups: + recon_loc_neutral_loss; #151: + extension_da_stop; alkylation phase 2: + alkylation_resolved_alias, alkylation_immonium_gate; 1.20.1 (G14): + params_out; 1.21: - 22 removed, then - 49 (B and D: data/cli/removed-options.tsv), then - 10 + 3 (C merges), then - glyco, species, census, shortlist_defaults + preset (C1, C8); 1.21.3: - alkylation_alias_budget + alkylation_alias_needs_database; 1.22.0: - gap_groups; #151 follow-up: + extension_ppm_stop
  })
  it('renders or hides every parameter of the manifest once', () => {
    // In addition to the pinned counts above: every manifest parameter is
    // placed exactly once.
    expect(RENDERED.length + HIDDEN_PARAMS.length).toBe(manifest.params.length)
    expect(new Set([...RENDERED, ...HIDDEN_PARAMS]).size).toBe(manifest.params.length)
  })
  it('tag_length reaches the UI as an int list with min 1', () => {
    const p = PARAM_BY_NAME.get('tag_length')
    expect(p?.type).toBe('string-list')
    expect(p?.itemType).toBe('int')
    expect(p?.min).toBe(1)
  })
})

describe('map: SpeciesPanel columns', () => {
  const report = {
    path: '/x.species.tsv',
    empty: false,
    taxa: [
      // CLI order: adjusted desc. Deconvolution case from species.rs's own test.
      { rank: 'genus', taxid: 3, name: 'True', observed: 100, adjusted: 90, expected: 2, logP: -50, q: 0 },
      { rank: 'genus', taxid: 2, name: 'Neighbour', observed: 200, adjusted: 1, expected: 2, logP: -99, q: 0 }
    ]
  }
  it('the column is "adjusted", and rel. is relative to the top (rank-1) taxon', () => {
    render(<SpeciesPanel report={report} enabled tooShort={null} contributed={null} totalMs2={null} />)
    const rows = screen.getAllByRole('row')
    expect(within(rows[0]).getAllByRole('columnheader').map((h) => h.textContent)).toEqual([
      'Taxon', 'Rank', 'Relative to top taxon', 'Observed', 'Adjusted', 'q-value'
    ])
    const top = within(rows[1]).getAllByRole('cell').map((c) => c.textContent)
    const second = within(rows[2]).getAllByRole('cell').map((c) => c.textContent)
    expect(top[0]).toBe('True')
    expect(top[2]).toBe('100 %') // the rank-1 taxon is the reference
    expect(top[4]).toBe('90')
    expect(second[2]).toBe('1 %')
  })
})
