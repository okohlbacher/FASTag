// A-4 of the 1.16.5 UI test: a spectra file that is not on disk holds Run as
// a missing FASTA does, with the way back to Inputs; it is asked again when
// the window gets the focus back (the file moved meanwhile).

import { act, fireEvent, screen, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { clearRing, recent } from '../feedback/consoleRing'
import { click, pickSingle, renderApp, runButton, runHeld, showStep } from '../testing/render'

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
  it('a click on Run right after the window gets the focus starts the run', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    await waitFor(() => expect(runHeld()).toBe(false))
    await act(async () => {
      window.dispatchEvent(new Event('focus'))
      fireEvent.click(runButton())
    })
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect(mock.runCalls[0].in).toBe('/d/run01.mzML')
  })

  it('a file gone when Run is clicked right after the focus is refused as the run starts, never run', async () => {
    const mock = installMockBridge()
    let gone = false
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => (gone && x.path === '/d/run01.mzML' ? { ...x, exists: false, kind: null } : x)))
    await renderApp(mock)
    await pickSingle(mock, '/d/run01.mzML')
    await waitFor(() => expect(runHeld()).toBe(false))
    gone = true
    await act(async () => {
      window.dispatchEvent(new Event('focus'))
      fireEvent.click(runButton())
    })
    await waitFor(() => expect(screen.getByText(/\/d\/run01\.mzML is not there \(moved or deleted\?\)/)).toBeDefined())
    expect(mock.runCalls).toHaveLength(0)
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
