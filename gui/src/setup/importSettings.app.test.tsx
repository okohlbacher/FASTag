// Import settings in the app (B-2 of the 1.16.5 UI test): Import INI… beside
// Export INI…, the Presets menu (Import settings…, Export preset…) and a
// dropped .ini read the file into the form, say what was not taken, and can
// be undone; a preset file comes back as a preset.

import { act, fireEvent, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { APP_VERSION } from '../releaseAssets'
import { click, pickSingle, renderApp, runButton, showStep } from '../testing/render'
import ini from '../fixtures/ini/fastag-1.16.5-write_ini.ini?raw'

const item = (xml: string, name: string, value: string): string => xml.replace(new RegExp(`(<ITEM name="${name}" value=")[^"]*"`), `$1${value}"`)
const field = (n: string): HTMLInputElement => document.getElementById(`p-${n}`) as HTMLInputElement
const note = (): HTMLElement => screen.getByRole('status', { name: 'Import settings' })
const presets = (): HTMLSelectElement => screen.getAllByRole('combobox', { name: 'Presets' }).find((s) => !s.closest('[hidden]')) as HTMLSelectElement
const choose = (sel: HTMLSelectElement, value: string): Promise<void> => act(async () => void fireEvent.change(sel, { target: { value } }))

describe('Import settings', () => {
  it('Import INI… reads a CLI INI into the form, names what it left out, and Undo puts the form back', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    let x = item(ini, 'tag_length', '5')
    x = item(x, 'extension', '99')
    x = item(x, 'label_call_min_tags', '150')
    x = x.replace('<ITEM name="gaps"', '<ITEM name="no_such_option" value="3" type="int" /><ITEM name="gaps"')
    mock.settingsFiles['/d/lab.ini'] = x
    mock.nextPickInput = '/d/lab.ini'
    await click(screen.getByRole('button', { name: 'Import INI…' }))
    expect(mock.pickFileCalls[mock.pickFileCalls.length - 1]).toEqual({ kind: 'open', formats: ['ini', 'xml', 'json'] })
    await waitFor(() => expect(note().textContent).toContain('lab.ini: 1 setting differs from FASTag’s defaults'))
    expect(note().textContent).toContain('Not taken, unknown to this FASTag: no_such_option.')
    // The options 1.21 removed (in every INI of 1.16.5) are said apart, in one line, unless at their old default.
    // 1.29.0: -delta_loc_model is named even at its old default strict (iniAtDefault ignore, as the CLI warns).
    expect(note().textContent).toContain('Settings from an older FASTag: dropped (removed in 1.29.0): -delta_loc_model; dropped (removed in 1.21): -label_call_min_tags.')
    expect(note().textContent).not.toMatch(/unknown to this FASTag: .*label_call_min_tags/)
    expect(note().textContent).toMatch(/Not taken: Extension “99”/)
    showStep(3)
    expect(field('tag_length').value).toBe('5')
    // The run sends it.
    await click(runButton())
    expect(mock.runCalls[mock.runCalls.length - 1].params['tag_length']).toEqual(['5'])
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    showStep(3)
    await click(within(note()).getByRole('button', { name: 'Undo the import' }))
    expect(field('tag_length').value).toBe('3')
    expect(note().textContent).toBe('')
  })

  it('a file that is no INI is not imported, and says why', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    mock.settingsFiles['/d/bad.ini'] = 'hello'
    mock.nextPickInput = '/d/bad.ini'
    await click(screen.getByRole('button', { name: 'Import INI…' }))
    await waitFor(() => expect(note().textContent).toContain('Not imported: bad.ini: not a well-formed XML file.'))
    expect(within(note()).queryByRole('button', { name: 'Undo the import' })).toBeNull()
  })

  it('a dropped .ini is imported, with its spectra as the input', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    mock.settingsFiles['/d/run02.ini'] = item(item(ini, 'species', 'true'), 'in', '/d/run02.mzML')
    await act(async () => mock.emitDrop({ settings: '/d/run02.ini' }))
    await waitFor(() => expect(note().textContent).toContain('run02.ini: 1 setting differs'))
    expect(note().textContent).toContain('spectra /d/run02.mzML')
    expect(document.querySelector('.view-setup .fname')?.textContent).toBe('run02.mzML')
  })

  it('Export preset… writes the preset as a file; Import settings… brings it back as a preset, renamed when the name is taken', async () => {
    const mock = installMockBridge()
    mock.settings.presets['Lab'] = { v: 2, base: 'builtin:characterize', diff: { tag_length: ['4'] } }
    await renderApp(mock)
    showStep(3)
    await choose(presets(), 'Lab')
    await waitFor(() => expect(document.querySelector('.origin-name')!.textContent).toContain('preset Lab'))
    mock.nextPickOutput = '/d/Lab.fastag-preset.json'
    await choose(presets(), '__export')
    await waitFor(() => expect(mock.settingsWrites).toHaveLength(1))
    expect(mock.settingsWrites[0].path).toBe('/d/Lab.fastag-preset.json')
    expect(JSON.parse(mock.settingsWrites[0].text)).toEqual({ fastagPreset: 1, name: 'Lab', preset: { v: 2, base: 'builtin:characterize', diff: { tag_length: ['4'] }, appVersion: APP_VERSION } })
    expect(note().textContent).toContain('The preset “Lab” is written to /d/Lab.fastag-preset.json')
    mock.nextPickInput = '/d/Lab.fastag-preset.json'
    await choose(presets(), '__import')
    await waitFor(() => expect(Object.keys(mock.settings.presets).sort()).toEqual(['Lab', 'Lab (imported)']))
    await waitFor(() => expect(note().textContent).toContain('saved as the preset “Lab (imported)” and loaded'))
    expect(document.querySelector('.origin-name')!.textContent).toContain('preset Lab (imported)')
  })
})
