// Cancel (M12 of the 1.16.5 UI test): always asked first (Stop now / Keep
// running, as Help says), with how far the run got; a batch also offers
// Stop after this file (the rest stay queued). Esc and Cmd+. take the same
// path, and Esc in the question keeps running. The log says which earlier
// results the stopped run left unchanged.

import { act, fireEvent, screen, waitFor, within } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { addBatch, click, key, logText, pickSingle, renderApp, runButton, startBatch } from '../testing/render'

const pill = (): HTMLElement => screen.getByRole('group', { name: 'Run status' })
const pillStop = (): HTMLElement => pill().querySelector<HTMLElement>('button.danger-quiet')!
const later = (ms: number): void => {
  vi.setSystemTime(Date.now() + ms)
}

afterEach(() => {
  vi.useRealTimers()
})

describe('Cancel always asks first', () => {
  it('a short run asks too: Stop now / Keep running', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await click(within(pill()).getByRole('button', { name: 'Cancel' }))
    const ask = screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })
    expect(mock.cancelCalls).toBe(0)
    await click(within(ask).getByRole('button', { name: 'Stop now' }))
    expect(mock.cancelCalls).toBe(1)
  })

  it('a run asks with its progress; Esc keeps running, Stop now stops it; the log names the earlier result left unchanged', async () => {
    vi.useFakeTimers({ shouldAdvanceTime: true })
    const mock = installMockBridge()
    const c = await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await act(async () => mock.emitProgress({ done: 50, total: 100 }))
    later(61_000)
    await click(within(pill()).getByRole('button', { name: 'Cancel' }))
    const ask = screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })
    expect(ask.textContent).toMatch(/It is at 50 % after 1:0\d\./)
    expect(ask.textContent).toContain('earlier results are unchanged')
    expect(document.activeElement).toBe(within(ask).getByRole('button', { name: 'Keep running' }))
    // Esc is the safe answer.
    await key({ key: 'Escape' }, ask)
    expect(screen.queryByRole('alertdialog')).toBeNull()
    expect(mock.cancelCalls).toBe(0)
    // Esc outside the question asks too (one path with the pill).
    await key({ key: 'Escape' })
    await click(within(screen.getByRole('alertdialog')).getByRole('button', { name: 'Stop now' }))
    expect(mock.cancelCalls).toBe(1)
    await act(async () =>
      mock.emitDone({ ok: false, code: null, cancelled: true, runId: mock.lastRunId, cleanup: { removed: [], renamed: [], failed: [], unchanged: ['/d/a.tags.tsv'] } })
    )
    expect(logText(c)).toContain('The run was stopped; the earlier result /d/a.tags.tsv is unchanged')
  })

  it('a batch: Stop after this file lets it finish and keeps the rest queued; Stop now stops at once', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML', '/d/c.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect(pill().textContent).toMatch(/File 1 of 3/)
    await click(pillStop())
    const ask = screen.getByRole('alertdialog', { name: 'Stop the batch?' })
    expect(ask.textContent).toMatch(/a\.mzML \(file 1 of 3\)/)
    await click(within(ask).getByRole('button', { name: 'Stop after this file' }))
    expect(mock.cancelCalls).toBe(0)
    expect(pill().textContent).toContain('stops after this file')
    // Asked again: the choice can be taken back, or made Stop now.
    await click(pillStop())
    expect(screen.getByRole('alertdialog', { name: 'The batch stops after this file' })).toBeDefined()
    await click(screen.getByRole('button', { name: 'Keep running' }))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(screen.getByRole('button', { name: 'Run 2 remaining files' })).toBeDefined())
    expect(mock.runCalls).toHaveLength(1)
    expect(mock.cancelCalls).toBe(0)
    // The next pass: Stop now.
    await click(screen.getByRole('button', { name: 'Run 2 remaining files' }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    await click(pillStop())
    await click(within(screen.getByRole('alertdialog')).getByRole('button', { name: 'Stop now' }))
    expect(mock.cancelCalls).toBe(1)
  })

  it('Run the whole batch takes Stop after this file back', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await click(pillStop())
    await click(screen.getByRole('button', { name: 'Stop after this file' }))
    await click(pillStop())
    await click(screen.getByRole('button', { name: 'Run the whole batch' }))
    expect(pill().textContent).not.toContain('stops after this file')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
  })
})

describe('Cancel: review round 1', () => {
  it('a question asked for one batch file closes when the batch moves on to the next', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await click(pillStop())
    expect(screen.getByRole('alertdialog', { name: 'Stop the batch?' }).textContent).toContain('a.mzML')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    // b.mzML runs now: Stop now must not stop it unasked.
    expect(screen.queryByRole('alertdialog')).toBeNull()
    expect(mock.cancelCalls).toBe(0)
  })
})

describe('Cancel: review round 2', () => {
  it('the close question takes over from an open cancel question: one modal at a time', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await key({ key: 'Escape' })
    expect(screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })).toBeDefined()
    await act(async () => mock.emitCloseRequested('close'))
    expect(screen.getAllByRole('alertdialog')).toHaveLength(1)
    expect(screen.getByRole('alertdialog', { name: 'FASTag is running' })).toBeDefined()
  })
})

describe('Run start: review round 3', () => {
  it('a spectra file moved while the overwrite question was open is not run', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    const ask = screen.getByRole('alertdialog')
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => (x.path === '/d/a.mzML' ? { ...x, exists: false, kind: null } : x)))
    await click(within(ask).getByRole('button', { name: 'Overwrite and run' }))
    await waitFor(() => expect(screen.getByRole('alert').textContent).toMatch(/Not started: a file this run reads is not found/))
    expect(mock.runCalls).toHaveLength(0)
  })

  it('an output that appeared while the overwrite question was open is not replaced on that answer (integration review)', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    const ask = screen.getByRole('alertdialog')
    const check = mock.outputsCheck
    mock.outputsCheck = (p) => check(p).then((c) => ({ ...c, existing: [...c.existing, '/d/a.digest.tsv'] }))
    await click(within(ask).getByRole('button', { name: 'Overwrite and run' }))
    await waitFor(() => expect(screen.getByRole('alert').textContent).toMatch(/Not started: an output appeared while you were asked/))
    expect(screen.getByRole('alert').textContent).toMatch(/\/d\/a\.digest\.tsv was not there/)
    expect(mock.runCalls).toHaveLength(0)
    mock.outputsCheck = check
  })

  it('Cancel between two batch jobs stops the queue before the next', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    // Job a ends; while b's files are looked up, nothing runs: Stop… stops the queue.
    const status = mock.pathStatus
    let release: () => void = () => {}
    mock.pathStatus = (paths) => new Promise((res) => { release = () => void status(paths).then(res) })
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await click(pillStop())
    expect(screen.queryByRole('alertdialog')).toBeNull()
    await act(async () => release())
    await waitFor(() => expect(screen.getByRole('button', { name: 'Run 1 remaining file' })).toBeDefined())
    expect(mock.runCalls).toHaveLength(1)
  })
})

describe('Run start: review round 4', () => {
  it('a relative database path is checked beside the spectra, as the CLI reads it', async () => {
    const mock = installMockBridge()
    const asked: string[][] = []
    const status = mock.pathStatus
    mock.pathStatus = (paths) => {
      asked.push(paths)
      return status(paths)
    }
    await renderApp(mock)
    await pickSingle(mock, '/data/a.mzML')
    // A relative Filter database, as an imported INI may give it.
    const add = screen.getByRole('combobox', { name: 'Add optional input' })
    await act(async () => void fireEvent.change(add, { target: { value: 'fasta' } }))
    await act(async () => void fireEvent.change(document.getElementById('p-fasta')!, { target: { value: 'db.fasta' } }))
    await click(runButton())
    await waitFor(() => expect(asked.some((a) => a.includes('/data/db.fasta'))).toBe(true))
  })

  it('a stray Esc between two batch jobs does nothing', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    const status = mock.pathStatus
    let release: () => void = () => {}
    mock.pathStatus = (paths) => new Promise((res) => { release = () => void status(paths).then(res) })
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await key({ key: 'Escape' })
    // Later lookups (the check of b before it runs) answer at once.
    await act(async () => {
      mock.pathStatus = status
      release()
    })
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
  })
})
