// A-4 of the 1.16.5 UI test: a spectra file that is not on disk holds Run as
// a missing FASTA does, with the way back to Inputs; it is asked again when
// the window gets the focus back (the file moved meanwhile).

import { act, fireEvent, screen, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge, type MockBridge } from '../testing/mockBridge'
import { clearRing, recent } from '../feedback/consoleRing'
import { click, currentStep, goTo, pickSingle, renderApp, runButton, runHeld, showStep } from '../testing/render'

/// The path checks answered so far (each list of paths asked), with the
/// files @p gone reports as not there.
function countPathAnswers(mock: MockBridge, gone: () => string | null = () => null): string[][] {
  const answered: string[][] = []
  const status = mock.pathStatus
  mock.pathStatus = (paths) =>
    status(paths).then((st) => {
      answered.push([...paths])
      return st.map((x) => (x.path === gone() ? { ...x, exists: false, kind: null } : x))
    })
  return answered
}

/// As in the app (D. Tabb, 2026-12-16): the file chosen and its check on
/// disk answered, then the window gets the focus (React renders), then the
/// click, before the refresh on focus has answered (200 ms later). On
/// 1.23.2 that render held Run, and the click did nothing.
async function focusThenClickRun(answered: string[][]): Promise<void> {
  await waitFor(() => expect(answered.some((p) => p.includes('/d/run01.mzML'))).toBe(true))
  await waitFor(() => expect(runHeld()).toBe(false))
  const before = answered.length
  await act(async () => void window.dispatchEvent(new Event('focus')))
  expect(answered).toHaveLength(before)
  await act(async () => void fireEvent.click(runButton()))
}

describe('the spectra file is checked before Run', () => {
  it('a spectra file that is not found blocks Run and says so in Inputs and the run bar', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/missing-run.mzML')
    await waitFor(() => expect(runHeld()).toBe(true))
    showStep(2)
    expect(screen.getByText('Not found: /d/missing-run.mzML. Choose the spectra file again.')).toBeDefined()
    expect(document.querySelector('.preflight')!.textContent).toMatch(/Not found: \/d\/missing-run\.mzML/)
    expect(screen.getAllByRole('button', { name: 'Go to Inputs' }).length).toBeGreaterThan(0)
  })

  it('a file moved away after it was chosen is found missing when the window gets the focus back', async () => {
    const mock = installMockBridge()
    let gone = false
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => (gone && x.path === '/d/run01.mzML' ? { ...x, exists: false, kind: null } : x)))
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    await waitFor(() => expect(runHeld()).toBe(false))
    gone = true
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect(runHeld()).toBe(true))
    // Said with the way to Inputs once the refresh has answered.
    await waitFor(() => expect(screen.getAllByRole('button', { name: 'Go to Inputs' }).length).toBeGreaterThan(0))
    await click(screen.getAllByRole('button', { name: 'Go to Inputs' })[0])
    expect(screen.getByText('Not found: /d/run01.mzML. Choose the spectra file again.')).toBeDefined()
  })

  // D. Tabb, 2026-12-16 (Windows): a click on Run right after the window got
  // the focus did nothing, because Run waited for the refresh of the files
  // on disk. Run no longer waits for it: the run looks for its files itself.
  // The test fails on 1.23.2 (df4d7b47): the click was dropped.
  it('a click on Run right after the window gets the focus starts the run', async () => {
    const mock = installMockBridge()
    const answered = countPathAnswers(mock)
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    await focusThenClickRun(answered)
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect(mock.runCalls[0].in).toBe('/d/run01.mzML')
  })

  it('a file gone when Run is clicked right after the focus is refused as the run starts, never run', async () => {
    const mock = installMockBridge()
    let gone: string | null = null
    const answered = countPathAnswers(mock, () => gone)
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    await waitFor(() => expect(answered.some((p) => p.includes('/d/run01.mzML'))).toBe(true))
    gone = '/d/run01.mzML'
    await focusThenClickRun(answered)
    await waitFor(() => expect(screen.getByText(/\/d\/run01\.mzML is not there \(moved or deleted\?\)/)).toBeDefined())
    expect(mock.runCalls).toHaveLength(0)
  })

  // Review of PR 384: an action that runs again from Results (an Overview
  // tile's, Re-run to add Residue conf.) is held as Run is; it says why in
  // Setup instead of doing nothing on Results.
  it('a re-run from Results held by an input not found says why in Setup, with the focus on it, and runs nothing', async () => {
    const mock = installMockBridge()
    let gone: string | null = null
    countPathAnswers(mock, () => gone)
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await goTo('results')
    const again = await screen.findByRole('button', { name: 'Re-run to add Residue conf. (%)' })
    // The file moved away; the app learns it when the window gets the focus.
    gone = '/d/run01.mzML'
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect(document.querySelector('#run-preflight')?.textContent).toContain('Not found: /d/run01.mzML'))
    expect(again.hasAttribute('disabled')).toBe(false)
    clearRing()
    await click(again)
    await act(async () => void (await new Promise((r) => setTimeout(r, 0))))
    expect(mock.runCalls).toHaveLength(1)
    expect(document.querySelector<HTMLElement>('.view[data-view="setup"]')!.hidden).toBe(false)
    expect(currentStep()).toBe(2)
    expect(document.activeElement?.id).toBe('run-preflight')
    expect(recent().map((e) => e.text)).toEqual(['Re-run to add Residue conf. (%) click did nothing: Not found: /d/run01.mzML. Choose it again in Inputs.'])
  })

  it('a held Run says why in its tooltip, moves focus to the reason and logs the click for a feedback report', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    showStep(4)
    const name = document.getElementById('out-name') as HTMLInputElement
    await act(async () => void fireEvent.change(name, { target: { value: '' } }))
    const run = runButton()
    expect(runHeld()).toBe(true)
    expect(run.hasAttribute('disabled')).toBe(false)
    expect(run.getAttribute('title')).toBe('Choose a run name in Outputs before running.')
    clearRing()
    await click(run)
    expect(mock.runCalls).toHaveLength(0)
    expect(document.activeElement?.id).toBe('run-output-required')
    expect(recent().map((e) => e.text)).toEqual(['Run click did nothing: Choose a run name in Outputs before running.'])
    // Run from the menu (as the shortcut) too.
    await act(async () => mock.emitMenu('run'))
    expect(recent().map((e) => e.text)).toContain('Run click did nothing: Choose a run name in Outputs before running.')
    expect(recent()).toHaveLength(2)
    expect(mock.runCalls).toHaveLength(0)
  })
})
