// Feedback 422372a2: "Why is a protein database required for this step?"
// Mass-shift survey runs without a FASTA: the shift reports, which need a
// protein database, are off and say so; the shipped proteomes are a database
// choice in Inputs, with the species report's hint. Since the 1.16.5 UI test
// (C1) the database is one required choice of three (your FASTA, a shipped
// proteome, None): Run waits for it, and None runs as "Run (tags only)".

import { act, fireEvent, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { chooseTask, click, pickSingle, renderColdApp, runButton, runHeld, showStep } from '../testing/render'
import { proteomeHint, PROTEOME_HELP, topSpecies } from './proteomeHint'
import { runValues, startValues, taskById } from './tasks'
import { planLine } from './plan'
import { waitingForDatabase } from './products'
import type { SpeciesReport } from '../types'

const field = (n: string): HTMLInputElement | null => document.getElementById(`p-${n}`) as HTMLInputElement | null
const change = (el: Element, value: string): Promise<void> => act(async () => void fireEvent.change(el, { target: { value } }))
const SHIFT = ['recon_out', 'delta_out', 'delta_spectra_out', 'delta_counts_out']
/// The shipped proteome of the database choice: -recon_fasta by its name (1.21).
const shippedSelect = (): HTMLSelectElement | null => document.getElementById('p-recon_fasta-shipped') as HTMLSelectElement | null
const radio = (v: string): HTMLInputElement => document.querySelector<HTMLInputElement>(`input[name="db-choice"][value="${v}"]`)!

describe('Mass-shift survey without a protein database (feedback 422372a2)', () => {
  it('sends the tags run only, with the shift reports off; a shipped proteome turns them back on', () => {
    const t = taskById('mass-shift')!
    const v = startValues('builtin:mass-shift', '/d/a.tags.tsv')
    const sent = runValues(t, v)
    for (const n of SHIFT) expect(sent[n], n).toBe('')
    expect(waitingForDatabase(v).map((p) => p.param)).toEqual(SHIFT)
    // The form keeps them: choosing a database brings them back.
    for (const n of SHIFT) expect(String(v[n]), n).not.toBe('')
    const human: Record<string, unknown> = runValues(t, { ...v, recon_fasta: 'human' })
    for (const n of SHIFT) expect(human[n], n).toBe(v[n])
    expect(runValues(t, { ...v, recon_fasta: '/d/h.fasta' })).toEqual({ ...v, recon_fasta: '/d/h.fasta' })
    // Another workflow is sent as it is.
    const c = startValues('builtin:characterize', '/d/a.tags.tsv')
    expect(runValues(taskById('characterize'), { ...c, recon_out: '/d/r.tsv' })['recon_out']).toBe('/d/r.tsv')
  })

  it('the plan says plainly what runs', () => {
    const v = startValues('builtin:mass-shift', '/d/a.tags.tsv')
    expect(planLine('Mass-shift survey', runValues(taskById('mass-shift'), v), { input: '/d/a.mzML', files: 0, waiting: 3 })).toBe(
      'Mass-shift survey on a.mzML · tags table only · 3 reports off: no protein database · all spectra'
    )
  })

  it('names the shipped proteome a species report of the file points to', () => {
    const sp = (taxid: number, name: string, call?: string): SpeciesReport => ({
      path: '/d/a.species.tsv',
      taxa: [
        { rank: 'genus', taxid: 9605, name: 'Homo', observed: 9, adjusted: 9, q: 0 },
        { rank: 'species', taxid, name, observed: 9, adjusted: 9, q: 0, ...(call ? { call } : {}) }
      ]
    })
    expect(proteomeHint(null, '')).toBe(PROTEOME_HELP)
    expect(proteomeHint(sp(9606, 'Homo sapiens', 'present'), '')).toBe('Species detection calls Homo sapiens present in this file: choose Human.')
    expect(proteomeHint(sp(9606, 'Homo sapiens', 'present'), 'human')).toBe('Species detection calls Homo sapiens present in this file.')
    expect(proteomeHint(sp(83333, 'Escherichia coli K-12', 'present'), '')).toMatch(/: choose E\. coli\.$/)
    expect(proteomeHint(sp(9913, 'Bos taurus', 'present'), '')).toBe(
      'Species detection calls Bos taurus present in this file; no shipped proteome fits: give its FASTA as Protein database.'
    )
    // A ranking (no call) suggests nothing (C2).
    expect(proteomeHint(sp(9606, 'Homo sapiens'), '')).toMatch(/a ranking is no detection, so no shipped proteome is suggested\.$/)
    // A species the call says is not there is passed over for its genus
    // (database-3: a genus report names the organism too).
    expect(topSpecies(sp(9606, 'Homo sapiens', 'not_detected'))).toMatchObject({ name: 'Homo', proteome: 'human' })
  })

  it('Run waits for the database choice; None runs the tags only, says so, and Human puts the shift reports in the run', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    expect(document.querySelector('.still-missing')!.textContent).toBe('Still missing: protein database (or None)')
    expect(runHeld()).toBe(true)
    expect(document.querySelector('.preflight')!.textContent).toMatch(/your FASTA, a shipped proteome, or None \(tags only\)/)
    showStep(4)
    expect(screen.getByText(/No protein database chosen yet/)).toBeDefined()
    showStep(2)
    await click(radio('none'))
    expect(radio('none').checked).toBe(true)
    expect(document.querySelector('.still-missing')).toBeNull()
    expect(runHeld()).toBe(false)
    expect(runButton().textContent).toBe('Run (tags only)')
    showStep(4)
    for (const n of SHIFT) {
      const box = document.getElementById(`out-${n}`) as HTMLInputElement
      expect(box.checked, n).toBe(false)
      expect(box.disabled, n).toBe(true)
      expect(document.getElementById(`out-${n}-d`)!.textContent, n).toBe('needs a protein database')
    }
    const note = document.querySelector('.db-none-note')!
    expect(note.classList.contains('warn')).toBe(true)
    expect(note.textContent).toMatch(/No protein database: this run writes the tags table only, with no mass shifts\./)
    expect(document.querySelector('.plan-line')!.textContent).toMatch(/tags table only · 4 reports off: no protein database ·/)
    await click(runButton())
    const sent = mock.runCalls[0].params
    for (const n of SHIFT) expect(n in sent && sent[n] !== '', n).toBe(false)
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))

    showStep(2)
    await change(shippedSelect()!, 'human')
    expect(radio('shipped').checked).toBe(true)
    expect(runButton().textContent).toBe('Run')
    showStep(4)
    for (const n of SHIFT) expect((document.getElementById(`out-${n}`) as HTMLInputElement).checked, n).toBe(true)
    expect(screen.queryByText(/No protein database/)).toBeNull()
    await click(runButton())
    const sent2 = mock.runCalls[mock.runCalls.length - 1].params
    expect(sent2['recon_fasta']).toBe('human')
    for (const n of SHIFT) expect(String(sent2[n] ?? ''), n).toMatch(/run01\./)
  })

  // Codex finding 5: the check before a run reads the values the run is
  // sent. With the Mass-gap report ticked and no database, launch sends no
  // placements and so no mass-gap report: a missing massgap_mods.tsv must
  // not hold the tags-only run.
  it('the checks follow what is sent: no mass-gap data needed without a database', async () => {
    const mock = installMockBridge()
    mock.dataStatusResult = { ...mock.dataStatusResult, files: { ...mock.dataStatusResult.files, massgapMods: false }, proteomes: ['human'] }
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    showStep(2)
    await change(shippedSelect()!, 'human')
    showStep(4)
    const mg = document.getElementById('out-massgap_out') as HTMLInputElement
    if (!mg.checked) await click(mg)
    expect(mg.checked).toBe(true)
    // With the placements on, the mass-gap report needs its file: held.
    expect(document.querySelector('li.check[data-check="no-shipped-data-massgap_out"]')).not.toBeNull()
    expect(runHeld()).toBe(true)
    showStep(2)
    await click(radio('none'))
    expect(shippedSelect()!.value).toBe('')
    // No database: the run is the tags alone, the report is not sent.
    expect(document.querySelector('li.check[data-check="no-shipped-data-massgap_out"]')).toBeNull()
    expect(runHeld()).toBe(false)
    await click(runButton())
    const sent = mock.runCalls[mock.runCalls.length - 1].params
    expect(String(sent['massgap_out'] ?? '')).toBe('')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
  })

  // Decision 19: the program is the app's own version and takes a shipped
  // proteome as -recon_fasta; no check holds it for a program whose option
  // list lacks the -recon_proteome of 1.20.
  it('no check holds the shipped-proteome run for a program without the option of 1.20', async () => {
    const mock = installMockBridge()
    mock.cliOptions = { ...mock.cliOptions, options: mock.cliOptions.options.filter((o) => o !== 'recon_proteome') }
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    showStep(2)
    await change(shippedSelect()!, 'human')
    expect(document.querySelector('li.check[data-check="no-recon-proteome-option"]')).toBeNull()
  })

  it('the three choices: Your FASTA keeps the field and clears the proteome; a shipped proteome clears the FASTA; History brings None back', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    showStep(2)
    const legend = document.querySelector('fieldset.db-choice legend')!
    expect(legend.textContent).toMatch(/Protein database\s*required/)
    // Why a database (owner feedback 2026-12-08), in the legend's line the fieldset is described by.
    expect(document.getElementById('db-choice-h')?.textContent).toMatch(
      /^\s*A mass shift is the precursor mass minus the mass of the peptide its tags are placed on\.$/
    )
    expect([...shippedSelect()!.options].map((o) => o.textContent)).toEqual(['Choose…', 'Human', 'Mouse', 'Yeast', 'E. coli'])
    await click(radio('shipped'))
    expect(shippedSelect()!.value).toBe('human')
    await click(radio('fasta'))
    expect(shippedSelect()!.value).toBe('')
    expect(radio('fasta').checked).toBe(true)
    // A FASTA is still to be given: Run waits.
    expect(runHeld()).toBe(true)
    await change(field('recon_fasta')!, '/d/h.fasta')
    expect(runHeld()).toBe(false)
    await change(shippedSelect()!, 'yeast')
    expect(field('recon_fasta')!.value).toBe('')
    expect(radio('shipped').checked).toBe(true)
    await click(radio('none'))
    expect(radio('none').checked).toBe(true)
    expect(shippedSelect()!.value).toBe('')
    // A Filter database stands in for the Protein database: None is not offered then.
    await click(screen.getByRole('combobox', { name: 'Add optional input' }))
    await change(screen.getByRole('combobox', { name: 'Add optional input' }), 'fasta')
    await change(field('fasta')!, '/d/filter.fasta')
    // Review round 3: the Filter database is no choice made here; Your FASTA
    // confirms it stands in.
    expect(radio('none').disabled).toBe(true)
    expect(runHeld()).toBe(true)
    await click(radio('fasta'))
    expect(radio('fasta').checked).toBe(true)
    expect(runHeld()).toBe(false)
  })

  it('None belongs to the form it was chosen in: another workflow and back asks again', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    showStep(2)
    await click(radio('none'))
    await click(runButton())
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    const sent = mock.runCalls[0]
    // Another workflow replaces the form; its None goes with it.
    await chooseTask('Run QC')
    await chooseTask('Mass-shift survey')
    expect(radio('none').checked).toBe(false)
    expect(runHeld()).toBe(true)
    expect(sent.params['recon_out'] ?? '').toBe('')
  })

  // Review round 1: Undo brings the choice back with the form, and a radio
  // picked without its file belongs to its form only.
  it('Undo brings None back; Your FASTA picked without a file does not outlive the form', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    showStep(3)
    await change(field('extension')!, '5')
    showStep(2)
    await click(radio('none'))
    await chooseTask('Run QC')
    showStep(2)
    await click(screen.getByRole('button', { name: 'Undo' }))
    showStep(2)
    expect(radio('none').checked).toBe(true)
    expect(runHeld()).toBe(false)
    await click(radio('fasta'))
    expect(radio('fasta').checked).toBe(true)
    // Focus stays on the radio group for the arrow keys.
    expect(document.activeElement?.id).not.toBe('p-recon_fasta')
    await chooseTask('Run QC')
    await chooseTask('Mass-shift survey')
    expect(radio('fasta').checked).toBe(false)
  })

  it('None is not offered while a Filter database is set (it would be placed on)', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    await change(field('recon_fasta')!, '/d/h.fasta')
    await change(screen.getByRole('combobox', { name: 'Add optional input' }), 'fasta')
    await change(field('fasta')!, '/d/filter.fasta')
    expect(radio('none').disabled).toBe(true)
  })

  // D. Tabb, 2026-12-16: a target-decoy FASTA as the Protein database placed
  // tags on decoys and raised the derived floor, and nothing said so before
  // the run. The input check now reads the database (fasta_stats) and warns.
  it('a target-decoy FASTA: the checks before the run say decoys are placed and the floor they cause; Run is not held', async () => {
    const mock = installMockBridge()
    mock.fastaStatsOf['/d/td.fasta'] = { entries: 192652, residues: 102_140_736, decoys: 96326, decoyResidues: 51_070_368, affix: 'rev_' }
    await renderColdApp(mock)
    await chooseTask('Mass-shift survey')
    await pickSingle(mock, '/d/run01.mzML')
    showStep(2)
    await click(radio('fasta'))
    await change(field('recon_fasta')!, '/d/td.fasta')
    await waitFor(() => expect(document.querySelector('li.check[data-check="recon-decoys"]')).not.toBeNull(), { timeout: 3000 })
    const decoys = document.querySelector<HTMLElement>('li.check[data-check="recon-decoys"]')!
    expect(decoys.textContent).toMatch(/^Warning: Decoys in the database tags are placed on/)
    expect(decoys.textContent).toContain('td.fasta holds 96,326 decoy entries (prefix rev_): tags are placed on them as on targets')
    expect(decoys.textContent).toContain('the shortest placed tag is 9 residues with the decoys and 8 without them')
    expect(document.querySelector('li.check[data-check="recon-floor"]')!.textContent).toMatch(/A large database: tags place from 9 residues/)
    // The default affixes of -shortlist_decoy_affix were sent.
    expect(mock.fastaStatsCalls[mock.fastaStatsCalls.length - 1]).toEqual({ path: '/d/td.fasta', affixes: expect.arrayContaining(['rev_', 'DECOY_', '_rev']) })
    expect(runHeld()).toBe(false)
  })
})
