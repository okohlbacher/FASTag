// App-level tests of the setup form and run bar, moved unchanged from
// App.test.tsx (GUI P1 PR c), plus the wiring checks that the component
// successors (RunBar.test, useSession.test) cannot see.

import { act, fireEvent, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import { installMockBridge, type MockBridge } from '../testing/mockBridge'
import { addBatch, click, openGroup, pickSingle, renderApp, runButton, startBatch, showStep, stopBatchNow } from '../testing/render'
import { applyLastUsed, formValue } from '../testing/lastUsed'

const emitDone = (mock: MockBridge, runId: number | undefined, ok: boolean): Promise<void> =>
  act(async () => mock.emitDone({ ok, code: ok ? 0 : 1, runId }))

describe('redesign: setup and run bar', () => {
  it('locks the form while a run is in flight and lists what the run writes and changes', async () => {
    const mock = installMockBridge()
    mock.settings.lastUsed = { tag_length: '7' }
    const container = await renderApp(mock)
    await applyLastUsed(1)
    expect(await formValue('tag_length')).toBe('7') // guard: the changed value is in the form
    await pickSingle(mock, '/d/a.mzML')
    expect(runButton().textContent).toBe('Run')
    await click(runButton())
    const controls = container.querySelector('.controls')!
    expect(controls.textContent).toContain('locked while FASTag runs')
    expect(controls.textContent).toContain('a.tags.tsv')
    expect(controls.textContent).toContain('Seed length: 7')
    // M6 of the 1.16.5 UI test: the form's words, no command-line flag.
    expect(controls.textContent).not.toContain('-tag_length')
    expect(container.querySelector('#p-tag_length')).toBeNull() // no editable field mid-run
    await emitDone(mock, 1, true)
    expect(container.querySelector('#p-tag_length')).not.toBeNull()
  })

  it('counts the changed values of a group and of Advanced in their headers, and draws a value and its unit as one control', async () => {
    const mock = installMockBridge()
    const container = await renderApp(mock)
    await openGroup('Tagging, advanced')
    const group = [...container.querySelectorAll('summary.disclosure')].find((s) => s.querySelector('.sec-title')?.textContent === 'Tagging, advanced')!
    const adv = container.querySelector('details.advanced > summary')!
    expect(group.textContent).not.toMatch(/changed/)
    expect(adv.textContent).toContain('Advanced (0 changed)')
    await act(async () => {
      fireEvent.change(document.getElementById('p-gaps')!, { target: { value: '0' } })
    })
    expect(group.textContent).toMatch(/1 changed/)
    expect(adv.textContent).toContain('Advanced (1 changed)')
    expect(document.getElementById('h-gaps-c')!.textContent).toMatch(/^Changed \(FASTag default: 1\)$/)
    // The tolerance is the Instrument's Custom: a value and its unit, one control.
    await act(async () => {
      fireEvent.change(document.getElementById('instrument')!, { target: { value: 'custom' } })
    })
    const unit = document.getElementById('p-fragment_tolerance_unit')!
    expect(unit.closest('.with-unit')?.querySelector('#p-fragment_tolerance')).not.toBeNull()
    expect(container.querySelectorAll('label[for="p-fragment_tolerance_unit"]')).toHaveLength(0)
  })

  it('an inert field names what it needs in words', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await openGroup('Tagging, advanced')
    // Orientation and the isobaric tolerance wait for the same thing: one
    // line for both, with a Turn on, and the fields folded until then.
    const group = document.querySelector('[data-group="Tagging, advanced"]')!
    expect(group.querySelector('.group-needs')!.textContent).toMatch(/needs?:? (.*; )?a Filter database, or a report that places tags on a protein database[.;]/)
    expect(document.getElementById('p-isobaric_tolerance')).toBeNull()
    await click(within(group as HTMLElement).getByRole('button', { name: 'Turn on Tag placements' }))
    expect((document.getElementById('p-isobaric_tolerance') as HTMLInputElement).disabled).toBe(false)
  })

  it('the failure banner opens the log and copies the command line', async () => {
    const mock = installMockBridge()
    const writeText = vi.fn().mockResolvedValue(undefined)
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true })
    const container = await renderApp(mock)
    await pickSingle(mock, '/d/my data/a.mzML')
    await click(runButton())
    await act(async () => mock.emitLog('Error: Unable to read file'))
    await emitDone(mock, 1, false)
    const alert = await screen.findByRole('alert')
    expect(alert.querySelector('code.why')?.textContent).toBe('Error: Unable to read file')
    expect((container.querySelector('pre.log') as HTMLElement).hidden).toBe(true)
    await click(screen.getByRole('button', { name: 'Show full log' }))
    expect((container.querySelector('pre.log') as HTMLElement).hidden).toBe(false)
    await click(screen.getByRole('button', { name: 'Copy command' }))
    expect(writeText).toHaveBeenCalledWith("/mock/FASTag -in '/d/my data/a.mzML' -out '/d/my data/a.tags.tsv'")
    expect(screen.getByRole('button', { name: 'Copied' })).toBeDefined()
  })

  it('Retry failed runs only the failed jobs; a cancelled job does not hide an earlier failure', async () => {
    const mock = installMockBridge()
    const container = await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML', '/d/c.mzML'])
    await startBatch()
    await emitDone(mock, 1, false)
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    await emitDone(mock, 2, true)
    await waitFor(() => expect(mock.runCalls).toHaveLength(3))
    await stopBatchNow()
    await act(async () => mock.emitDone({ ok: false, code: null, cancelled: true, runId: 3 }))
    expect(container.querySelector('li.job.cancelled')?.textContent).toContain('Cancelled by you')
    expect((await screen.findByRole('alert')).textContent).toMatch(/^1 of 3 batch jobs failed/)
    // The failed job is Retry failed's: only the cancelled one remains.
    expect(screen.getByRole('button', { name: 'Run 1 remaining file' })).toBeDefined()
    await click(screen.getByRole('button', { name: 'Retry failed' }))
    expect(mock.runCalls.map((c) => c.in)).toEqual(['/d/a.mzML', '/d/b.mzML', '/d/c.mzML', '/d/a.mzML'])
    await emitDone(mock, 4, true)
    expect(container.querySelector('li.job.done')?.textContent).toContain('a.mzML')
  })

  it('a batch whose only leftovers failed: Retry failed takes the filled slot in Batch and in Setup', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await startBatch()
    await emitDone(mock, 1, false)
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    await emitDone(mock, 2, true)
    await screen.findByRole('alert')
    // Batch: no inert Run 0; Retry failed is the one filled button.
    const batchBar = document.querySelector<HTMLElement>('.view[data-view="batch"] .runbar')!
    expect(within(batchBar).queryByRole('button', { name: /^Run \d+ remaining/ })).toBeNull()
    expect(within(batchBar).getByRole('button', { name: 'Retry failed' }).classList.contains('primary')).toBe(true)
    // Setup's last step: the same, in Run's slot of the action bar.
    showStep(4)
    const setupBar = document.querySelector<HTMLElement>('.view-setup .actionbar')!
    const retry = within(setupBar).getByRole('button', { name: 'Retry failed' })
    expect(retry.classList.contains('primary')).toBe(true)
    expect(within(setupBar).queryByRole('button', { name: /^Run \d+ files?$/ })).toBeNull()
    await click(retry)
    expect(mock.runCalls.map((c) => c.in)).toEqual(['/d/a.mzML', '/d/b.mzML', '/d/a.mzML'])
  })

  // The App-level guard of the Reset wiring (App.tsx onReset={session.reset}):
  // RunBar.test checks the confirmation with a stub, useSession.test the
  // defaults reset restores; only this test sees the two joined.
  it('Reset in Settings restores the values the form started from', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    const tl = (): HTMLInputElement => document.getElementById('p-tag_length') as HTMLInputElement
    await act(async () => {
      fireEvent.change(tl(), { target: { value: '6' } })
    })
    showStep(3)
    expect(screen.getByText('(modified)')).toBeDefined()
    await click(screen.getByRole('button', { name: 'Reset to FASTag defaults' }))
    expect(tl().value).toBe('3')
    expect(screen.queryByText('(modified)')).toBeNull()
  })

  // The App-level guard of the run bar wiring (phase={run.phase},
  // startedAt={run.startedAt}, progress={run.progress}): a phase event and the
  // time since the run started reach the run bar.
  it('a phase event and the elapsed time reach the run bar', async () => {
    const mock = installMockBridge()
    const container = await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    const now = vi.spyOn(Date, 'now').mockReturnValue(1_000_000)
    try {
      await click(runButton())
      await waitFor(() => expect(mock.runCalls).toHaveLength(1))
      const what = (): string => container.querySelector('.runbar .what')?.textContent ?? ''
      const pct = (): string => container.querySelector('.runbar .pct')?.textContent ?? ''
      expect(what()).toBe('Starting FASTag')
      await act(async () => mock.emitPhase('Reading spectra'))
      expect(what()).toBe('Reading spectra')
      now.mockReturnValue(1_065_000)
      await act(async () => mock.emitProgress({ done: 5, total: 0 }))
      expect(pct()).toBe('5 spectra · 1:05 elapsed')
    } finally {
      now.mockRestore()
    }
    await emitDone(mock, 1, true)
    expect(container.querySelector('.runbar .what')).toBeNull()
  })
})
