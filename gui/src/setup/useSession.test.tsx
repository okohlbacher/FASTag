// The session hook (P1 PR c): the form's values, the last-used offer (D6),
// presets and what a run would send. The defaults Reset restores (half of
// App.test.tsx "Reset… asks first", whose confirmation moved to RunBar) are
// tested here; the App-level test itself stays, in setup/setup.app.test.tsx,
// and guards the wiring of the two.

import { act, renderHook, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { initialValues, useSession } from './useSession'
import { PARAM_BY_NAME } from '../paramLayout'
import { installMockBridge } from '../testing/mockBridge'
import { TASKS, startValues } from './tasks'
import settings1200 from '../fixtures/settings/settings-1.20.0.json'
import history1200 from '../fixtures/settings/history-1.20.0.jsonl?raw'

describe('useSession', () => {
  it('starts from the CLI defaults, straight from the manifest', () => {
    const v = initialValues()
    expect(v['tag_length']).toEqual(PARAM_BY_NAME.get('tag_length')!.default)
    expect(v['species_out']).toBe('')
    expect(Object.keys(v).length).toBe(PARAM_BY_NAME.size)
  })

  it('reset restores the CLI defaults', async () => {
    installMockBridge()
    const { result } = renderHook(() => useSession())
    act(() => result.current.setValue('tag_length', '6'))
    expect(result.current.values['tag_length']).toBe('6')
    act(() => result.current.reset())
    expect(result.current.values).toEqual(initialValues())
  })

  it('offers only the rendered last-used values that differ, and applies them beside the tags output', async () => {
    const mock = installMockBridge()
    mock.settings.lastUsed = { tag_length: '5', digest_out: '/old/x.digest.tsv', version: '9', in: '/x' }
    const { result } = renderHook(() => useSession())
    await waitFor(() => expect(result.current.lastUsedDiff.sort()).toEqual(['digest_out', 'tag_length']))
    act(() => result.current.setOut('/d/b.tags.tsv'))
    act(() => result.current.applyLastUsed())
    // A single -tag_length of 1.20: a one-item list since 1.21.
    expect(result.current.values['tag_length']).toEqual(['5'])
    expect(result.current.values['digest_out']).toBe('/d/b.digest.tsv')
    expect(result.current.lastUsedDiff).toEqual([])
  })

  it('settings of 1.20 (golden): last-used values, a preset and a History run come with their removed options mapped and one line', async () => {
    const mock = installMockBridge()
    mock.settings = JSON.parse(JSON.stringify(settings1200))
    const { result } = renderHook(() => useSession())
    await waitFor(() => expect(result.current.lastUsed).not.toBeNull())
    expect(result.current.removedNote).toBeNull()
    act(() => result.current.applyLastUsed())
    expect(result.current.values['pick_profile']).toBe('legacy')
    expect(result.current.values['tag_length']).toEqual(['5'])
    expect(result.current.values).not.toHaveProperty('pick_unknown_type')
    // A last-used record holds every option, the removed ones at their old defaults too: those go without a word.
    // 1.21.3: -alkylation_alias_budget at its 1.21 default 0.0 is named too (iniAtDefault ignore, as the CLI warns);
    // 1.22.0: -gap_groups too: the record holds 1.20's off, not the 1.21 default false (a 1.20 INI with it stops the CLI)
    // 1.29.0: -extension_da_stop (1.20's off) and -delta_loc_model (strict, iniAtDefault ignore) the same way
    expect(result.current.removedNote).toBe('Settings from an older FASTag: dropped (removed in 1.21.3): -alkylation_alias_budget; dropped (removed in 1.29.0): -delta_loc_model, -extension_da_stop; dropped (removed in 1.22.0): -gap_groups; dropped (removed in 1.21): -pick_profile auto, -pick_unknown_type.')
    await act(async () => result.current.applyPreset('Lab default'))
    expect(result.current.values['tag_length']).toEqual(['6'])
    expect(result.current.removedNote).toBe('Settings from an older FASTag: dropped (removed in 1.21): -label_discovery_depth, -label_discovery_out, -pick_profile auto.')
    act(() => result.current.dismissRemoved())
    expect(result.current.removedNote).toBeNull()
    const rec = JSON.parse(history1200.trim())
    act(() => void result.current.takeRun(rec.input, '/d/run01.tags.tsv', rec.params, rec.workflow, rec.appVersion))
    expect(result.current.values['fragment_tolerance']).toBe('0.02')
    expect(result.current.removedNote).toBe(
      'Settings from an older FASTag: -recon_proteome renamed to -recon_fasta; -tag_lengths renamed to -tag_length; -complement_tolerance_unit is now -complement_window 0.5fragment; -res_conf is now -columns res_conf; -subsample_fraction is now -subsample 10%; dropped (removed in 1.21): -ion_series_photo and 3 more.'
    )
    // The merged options in the form, in their 1.21 spelling.
    expect([result.current.values['tag_length'], result.current.values['recon_fasta'], result.current.values['columns']]).toEqual([['3', '4'], 'human', ['res_conf']])
    // A form replaced again forgets it.
    act(() => result.current.chooseTask('species'))
    expect(result.current.removedNote).toBeNull()
  })

  it('applies last-used MSFragger/trypsin values as they ran, and Undo puts the form back (round 10)', async () => {
    const mock = installMockBridge()
    mock.settings.lastUsed = {
      recon_fasta: '/d/h.fasta',
      shortlist_out: '/old/a.shortlist.tsv',
      search_config_out: '/old/a.search.params',
      search_engine: 'msfragger',
      shortlist_protease: 'trypsin',
      shortlist_max_evalue: '0.5',
      recon_min_length: '10',
      recon_missed_cleavages: '4'
    }
    const { result } = renderHook(() => useSession())
    await waitFor(() => expect(result.current.lastUsed).not.toBeNull())
    act(() => result.current.setValue('tag_length', '6'))
    const before = { ...result.current.values }
    const gen = result.current.formGen
    act(() => result.current.applyLastUsed())
    const v = result.current.values
    expect([v['shortlist_max_evalue'], v['recon_min_length'], v['recon_missed_cleavages']]).toEqual(['0.5', '10', '4'])
    expect(v['tag_length']).toBe('6')
    expect(result.current.formGen).toBe(gen + 1)
    expect(result.current.canUndo).toBe(true)
    act(() => result.current.undo())
    expect(result.current.values).toEqual(before)
  })

  it('a preset is applied with its report paths beside the tags output; save and delete refresh the list', async () => {
    const mock = installMockBridge()
    mock.settings.presets = { hcd: { fragment_tolerance: '20', digest_out: '/s/a.digest.tsv' } }
    const { result } = renderHook(() => useSession())
    await waitFor(() => expect(result.current.presets).toEqual(['hcd']))
    act(() => result.current.setOut('/d/b.tags.tsv'))
    await act(async () => result.current.applyPreset('hcd'))
    expect(result.current.values['fragment_tolerance']).toBe('20')
    expect(result.current.values['digest_out']).toBe('/d/b.digest.tsv')
    act(() => result.current.setSavingName('mine'))
    await act(async () => result.current.commitPreset())
    expect(result.current.presets).toEqual(['hcd', 'mine'])
    expect(result.current.preset).toBe('mine')
    expect(result.current.savingName).toBeNull()
    await act(async () => result.current.removePreset())
    expect(result.current.presets).toEqual(['hcd'])
    expect(result.current.preset).toBe('')
  })

  it('names the changed parameters in the words of the form, and blocks what the CLI refuses', () => {
    installMockBridge()
    const { result } = renderHook(() => useSession())
    expect(result.current.changedParams).toEqual([])
    expect(result.current.blocked).toBe(false)
    act(() => result.current.setValue('tag_length', ['5']))
    expect(result.current.changedParams).toEqual(['Seed length: 5'])
    act(() => result.current.setValue('tag_length', ['0']))
    expect(result.current.blocked).toBe(true)
    expect(Object.keys(result.current.invalid)).toEqual(['tag_length'])
  })

  it('choosing an instrument sets the tolerance and its unit, and remembers the choice', () => {
    installMockBridge()
    const { result } = renderHook(() => useSession())
    act(() => result.current.chooseInstrument('iontrap-cid'))
    expect(result.current.values['fragment_tolerance']).toBe('0.5')
    expect(result.current.values['fragment_tolerance_unit']).toBe('Da')
    expect(result.current.instrument).toBe('iontrap-cid')
  })

  // Round 10 minor: Undo after a replacement.
  it('Undo puts the form back unchanged: custom output paths and the shortlist fields edited', async () => {
    installMockBridge()
    const { result } = renderHook(() => useSession())
    act(() => result.current.setOut('/d/a.tags.tsv'))
    act(() => result.current.chooseTask('db-reduction'))
    act(() => {
      result.current.setValue('shortlist_out', '/elsewhere/my-shortlist.tsv')
      result.current.setValue('search_engine', 'msfragger')
      result.current.setValue('shortlist_protease', 'trypsin')
    })
    act(() => result.current.setValue('recon_min_length', '9'))
    act(() => result.current.chooseTask('run-qc'))
    act(() => result.current.undo())
    expect(result.current.task).toBe('db-reduction')
    expect(result.current.values['shortlist_out']).toBe('/elsewhere/my-shortlist.tsv')
    expect(result.current.values['recon_min_length']).toBe('9')
    // The edit is still the user's: another engine leaves it.
    act(() => result.current.setValue('search_engine', 'sage'))
    expect(result.current.values['recon_min_length']).toBe('9')
  })

  // Round 10 minor: Apply last-used brings back the workflow it ran in.
  it('Apply last-used with a full value set restores its workflow as the origin', async () => {
    const mock = installMockBridge()
    const full = startValues('builtin:characterize', '/old/a.tags.tsv')
    mock.settings.lastUsed = { ...full, tag_length: '4', workflow: 'characterize' }
    const { result } = renderHook(() => useSession())
    await waitFor(() => expect(result.current.lastUsed).not.toBeNull())
    expect(result.current.task).toBe(null)
    act(() => result.current.setOut('/d/b.tags.tsv'))
    act(() => result.current.applyLastUsed())
    expect(result.current.task).toBe('characterize')
    expect(result.current.originText).toBe(TASKS.find((t) => t.id === 'characterize')!.label)
    expect(result.current.values['tag_length']).toEqual(['4'])
    expect(result.current.values['digest_out']).toBe('/d/b.digest.tsv')
    expect(result.current.values['species_out']).toBe('auto')
    // Its own value set: only the changed tag length differs from the workflow.
    expect(result.current.diff).toEqual(['tag_length'])
  })

  it('keeps the chosen output folder while the run name is cleared and typed again (database-2)', () => {
    installMockBridge()
    const { result } = renderHook(() => useSession())
    act(() => result.current.setInput('/data/run01.mzML'))
    act(() => result.current.setOut('/data/run01.tags.tsv'))
    act(() => result.current.moveOut('/elsewhere/run01.tags.tsv'))
    expect(result.current.outDir).toBe('/elsewhere/')
    act(() => result.current.moveOut(''))
    expect(result.current.runName).toBe('')
    expect(result.current.outDir).toBe('/elsewhere/')
    act(() => result.current.moveOut(`${result.current.outDir}sampleA.tags.tsv`))
    expect(result.current.out).toBe('/elsewhere/sampleA.tags.tsv')
  })

  it('an input path is no modification of the task (tags-4)', () => {
    installMockBridge()
    const { result } = renderHook(() => useSession({ kind: 'builtin', id: 'export-tags' }))
    act(() => result.current.setValue('fasta', '/data/ecoli.fasta'))
    expect(result.current.diff).toEqual([])
    expect(result.current.edits).toEqual(['fasta'])
  })

})
