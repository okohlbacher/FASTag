// A-4 of the 1.16.5 UI test: a spectra file that is not on disk holds Run as
// a missing FASTA does, with the way back to Inputs; it is asked again when
// the window gets the focus back (the file moved meanwhile).

import { act, screen, waitFor } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { click, pickSingle, renderApp, runButton, showStep } from '../testing/render'

describe('the spectra file is checked before Run', () => {
  it('a spectra file that is not found blocks Run and says so in Inputs and the run bar', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/missing-run.mzML')
    await waitFor(() => expect((runButton() as HTMLButtonElement).disabled).toBe(true))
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
    await waitFor(() => expect((runButton() as HTMLButtonElement).disabled).toBe(false))
    gone = true
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect((runButton() as HTMLButtonElement).disabled).toBe(true))
    // Held while the refresh is on its way, then said with the way to Inputs.
    await waitFor(() => expect(screen.getAllByRole('button', { name: 'Go to Inputs' }).length).toBeGreaterThan(0))
    await click(screen.getAllByRole('button', { name: 'Go to Inputs' })[0])
    expect(screen.getByText('Not found: /d/run01.mzML. Choose the spectra file again.')).toBeDefined()
  })
})
