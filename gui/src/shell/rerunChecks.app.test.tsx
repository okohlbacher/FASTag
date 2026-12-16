// Owner decision 20 (2026-12-01): a History Re-run repeats Setup's checks
// instead of replaying the run unchecked. It is checked on its files and the
// install as they are now (the input is there and readable, the input check
// again, the settings FASTag would refuse, the shipped data, D-03), and no
// answer given for the run it repeats is reused: red flags, warnings and the
// outputs it would replace are asked again. A check that blocks starts
// nothing; History says why in one line and offers the run's settings in
// Setup, where the check shows its fix.

import { act, screen, within } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { installMockBridge, type MockBridge } from '../testing/mockBridge'
import { click, flush, goTo, pickSingle, renderApp, runButton, runHeld, showStep } from '../testing/render'
import { addBatch } from '../testing/render'
import type { RunRecord } from '../types'
import diaPseudoProbe from '../fixtures/probe/dia_pseudo.probe.jsonl?raw'
import diaRawProbe from '../fixtures/probe/dia_raw.probe.jsonl?raw'
import orbitrapProbe from '../fixtures/probe/orbitrap.probe.jsonl?raw'
import iontrapProbe from '../fixtures/probe/iontrap.probe.jsonl?raw'

afterEach(() => {
  vi.restoreAllMocks()
})

const A = '/d/a.mzML'
const B = '/d/b.mzML'

function rec(id: string, input: string, extra: Partial<RunRecord> = {}): RunRecord {
  const out = input.replace(/\.mzML$/, '.tags.tsv')
  return {
    id,
    input,
    outputs: [out],
    cwd: input.slice(0, input.lastIndexOf('/')),
    argv: ['/mock/FASTag', '-in', input, '-out', out, '-progress_events'],
    status: 'ok',
    exitCode: 0,
    message: null,
    start: 1762419600000,
    end: 1762419641000,
    cleanup: { removed: [], renamed: [], failed: [] },
    params: { tag_length: ['5'] },
    ...extra
  }
}

/// A CLI with -probe_input, whose input check reads @p input as @p probe.
function withProbe(mock: MockBridge, input: string, probe: string): void {
  if (!mock.cliOptions.options.includes('probe_input')) mock.cliOptions = { ...mock.cliOptions, options: [...mock.cliOptions.options, 'probe_input'] }
  mock.probeOutputs[input] = probe
}

async function historyRows(): Promise<HTMLElement[]> {
  await goTo('history')
  const table = await screen.findByRole('table', { name: 'Run history' })
  return within(table).getAllByRole('row').filter((r) => r.hasAttribute('data-id'))
}
const row = async (input: string): Promise<HTMLElement> => {
  const hit = (await historyRows()).find((r) => r.querySelector('.hist-name')?.getAttribute('title') === input)
  if (!hit) throw new Error(`no History row for ${input}`)
  return hit
}
async function rerun(input: string): Promise<void> {
  const r = await row(input)
  const more = within(r).getByRole('button', { name: /^More actions for / })
  if (more.getAttribute('aria-expanded') !== 'true') await click(more)
  await click(within(r).getByRole('menuitem', { name: 'Re-run' }))
  await flush()
}
const note = (): HTMLElement => screen.getByRole('status', { name: 'History' })
const question = (): HTMLElement | null => screen.queryByRole('alertdialog')
const currentView = (): string | null | undefined =>
  screen.getByRole('navigation', { name: 'Views' }).querySelector('[aria-current="page"]')?.getAttribute('data-view')

describe('History Re-run repeats the checks of Setup (decision 20)', () => {
  it('unchanged inputs: it is checked, starts with no question, and keeps the input check it was checked with', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, diaPseudoProbe)
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    expect(mock.probeCalls).toContainEqual({ input: A, fasta: null })
    expect(question()).toBeNull()
    expect(mock.runCalls).toHaveLength(1)
    expect(mock.runCalls[0]).toMatchObject({ in: A, out: '/d/a.tags.tsv', params: { tag_length: ['5'] } })
    // The snapshot of the input check (decision 18) is the Re-run's own.
    expect(mock.runCalls[0].inputCheck).toMatchObject({ input: A })
    expect(currentView()).toBe('results')
  })

  it('an input that is gone: not started, one line in History, and its settings open in Setup', async () => {
    const mock = installMockBridge()
    mock.history = [rec('1', '/d/missing-a.mzML', { params: { tag_length: ['6'] } })]
    await renderApp(mock)
    await rerun('/d/missing-a.mzML')
    expect(mock.runCalls).toHaveLength(0)
    expect(question()).toBeNull()
    expect(note().textContent).toMatch(/^Not started: \/d\/missing-a\.mzML is not there \(moved or deleted\?\)/)
    await click(within(note()).getByRole('button', { name: 'Open its settings in Setup' }))
    await flush()
    expect(currentView()).toBe('setup')
    expect(document.querySelector('.input-card .fname')?.textContent).toBe('missing-a.mzML')
  })

  it('an input that now reads as ion trap: the red flag is asked again, though Run anyway was chosen for the run it repeats', async () => {
    const mock = installMockBridge()
    mock.recordRuns = true
    withProbe(mock, A, iontrapProbe)
    await renderApp(mock)
    await pickSingle(mock, A)
    await flush()
    // Setup: the red flag holds Run until Run anyway.
    expect(runHeld()).toBe(true)
    showStep(2)
    const flag = [...document.querySelectorAll<HTMLElement>('li.check')].find((li) => /Ion-trap MS2 with a 20 ppm/.test(li.textContent ?? ''))!
    await click(within(flag).getByRole('button', { name: 'Run anyway' }))
    await click(runButton())
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await flush()
    expect(mock.runCalls).toHaveLength(1)

    // Re-run: the same flag, asked again; Don't run starts nothing.
    await rerun(A)
    let ask = question()!
    expect(ask).not.toBeNull()
    expect(within(ask).getByRole('heading').textContent).toBe('Checks before this run')
    expect(ask.textContent).toMatch(/Red flag: Ion-trap MS2 with a 20 ppm tolerance/)
    expect(ask.textContent).toMatch(/Warning: The mzML index does not match/)
    await click(within(ask).getByRole('button', { name: "Don't run" }))
    await flush()
    expect(mock.runCalls).toHaveLength(1)
    // Asked again on the next Re-run; Run anyway starts it.
    await rerun(A)
    ask = question()!
    await click(within(ask).getByRole('button', { name: 'Run anyway' }))
    await flush()
    expect(mock.runCalls).toHaveLength(2)
    expect(mock.runCalls[1]).toMatchObject({ in: A, params: mock.runCalls[0].params })
    expect('overwrite' in mock.runCalls[1]).toBe(false)
  })

  it('outputs that exist: the overwrite question is asked, with the checks in it', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, iontrapProbe)
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    const ask = question()!
    expect(within(ask).getByRole('heading').textContent).toBe('An output already exists')
    expect(ask.textContent).toContain('/d/a.tags.tsv')
    expect(ask.textContent).toMatch(/Red flag: Ion-trap MS2/)
    // The run it repeats wrote the file (D. Tabb, 2026-12-16: the question names it).
    expect(ask.getAttribute('aria-describedby')).toBe('overwrite-ask-w overwrite-ask-p overwrite-ask-e')
    expect(ask.querySelector('#overwrite-ask-e')!.textContent).toMatch(/^Written on .+ by the run of a\.mzML.*: a\.tags\.tsv\./)
    // A Re-run repeats its record's names: no new name is offered.
    expect(within(ask).queryByRole('button', { name: /^Run under a new name/ })).toBeNull()
    expect(mock.runCalls).toHaveLength(0)
    await click(within(ask).getByRole('button', { name: 'Overwrite and run' }))
    await flush()
    expect(mock.runCalls).toEqual([expect.objectContaining({ in: A, overwrite: true, approved: ['/d/a.tags.tsv'] })])
  })

  it('outputs that exist and no check: the overwrite question alone', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    const ask = question()!
    expect(within(ask).getByRole('heading').textContent).toBe('An output already exists')
    expect(ask.querySelector('.overwrite-checks')).toBeNull()
    await click(within(ask).getByRole('button', { name: "Don't run" }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
  })

  it('D-03, no E-value cutoff and no tag limit: the warning is asked before it starts', async () => {
    const mock = installMockBridge()
    mock.history = [rec('1', A, { params: { max_evalue: '0', max_tags: '0' } })]
    await renderApp(mock)
    await rerun(A)
    const ask = question()!
    expect(within(ask).getByRole('heading').textContent).toBe('Checks before this run')
    expect(ask.textContent).toContain('Warning: No E-value cutoff and no tag limit.')
    expect(ask.textContent).toContain('Every candidate tag is kept — slow and large on real data.')
    expect(mock.runCalls).toHaveLength(0)
    await click(within(ask).getByRole('button', { name: 'Run anyway' }))
    await flush()
    expect(mock.runCalls).toEqual([expect.objectContaining({ in: A, params: { max_evalue: '0', max_tags: '0' } })])
  })

  it('a check that blocks (raw DIA): not started, said in one line, with the settings to open in Setup', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, diaRawProbe)
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    expect(question()).toBeNull()
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: Raw DIA: FASTag will not tag this file.')
    expect(within(note()).getByRole('button', { name: 'Open its settings in Setup' })).toBeDefined()
  })

  it('settings FASTag would refuse (placements without a database): not started, said why', async () => {
    const mock = installMockBridge()
    mock.history = [rec('1', A, { params: { recon_out: 'recon.tsv' } })]
    await renderApp(mock)
    await rerun(A)
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: The placements need a protein database: choose one in Inputs.')
  })

  it('a shipped proteome that is not installed: not started', async () => {
    const mock = installMockBridge()
    mock.dataStatusResult = { ...mock.dataStatusResult, proteomes: [] }
    mock.history = [rec('1', A, { params: { recon_out: 'recon.tsv', recon_proteome: 'human' } })]
    await renderApp(mock)
    await rerun(A)
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toMatch(/^Not started: The tag placements need the shipped human proteome \(human\.fasta\.gz\)\./)
  })

  it('a batch of two files, one of them bad now: its Re-run is not started, the other one starts', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, diaPseudoProbe)
    withProbe(mock, B, diaRawProbe)
    mock.history = [rec('2', B, { batch: '1762419600000' }), rec('1', A, { batch: '1762419600000' })]
    await renderApp(mock)
    await rerun(B)
    expect(mock.runCalls).toHaveLength(0)
    expect(note().textContent).toMatch(/^Not started: Raw DIA: FASTag will not tag this file\./)
    await rerun(A)
    expect(question()).toBeNull()
    expect(mock.runCalls).toEqual([expect.objectContaining({ in: A })])
  })

  // Review round 1 (vibe 1, kimi 6): a warning alone is shown by Setup and
  // never asked, so it asks nothing; it is listed when a question is asked.
  it('a warning alone (stale mzML index) asks nothing, as Setup does not', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, orbitrapProbe)
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    expect(question()).toBeNull()
    expect(mock.runCalls).toHaveLength(1)
  })

  // Review round 1 (kimi 2): the recorded params are checked as they were
  // sent, never stripped again by the workflow (Mass-shift survey).
  it('a Mass-shift record that sends placements without a database is refused, as the CLI would', async () => {
    const mock = installMockBridge()
    mock.history = [rec('1', A, { params: { recon_out: 'recon.tsv' }, workflow: 'mass-shift' })]
    await renderApp(mock)
    await rerun(A)
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: The placements need a protein database: choose one in Inputs.')
  })

  // Review round 1 (kimi 1): a check superseded by a newer one (Setup's,
  // a batch file's) is asked again, never read as "not checked".
  it('an input check superseded by a newer one is asked again; still superseded, nothing starts', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, diaRawProbe)
    mock.history = [rec('1', A)]
    const real = window.fastag.probeInput
    let left = 2
    const superseded = { supported: true, ok: false, code: null, timed_out: false, stdout: '', reason: 'superseded by a newer probe' }
    vi.spyOn(window.fastag, 'probeInput').mockImplementation((i, f) => (left-- > 0 ? Promise.resolve(superseded) : real(i, f)))
    await renderApp(mock)
    await rerun(A)
    await act(async () => {
      await new Promise((r) => setTimeout(r, 700))
    })
    await flush()
    // The third answer is the real one: raw DIA blocks.
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: Raw DIA: FASTag will not tag this file.')
    left = 99
    await rerun(A)
    await act(async () => {
      await new Promise((r) => setTimeout(r, 1500))
    })
    await flush()
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: the input check of a.mzML was interrupted by another check. Re-run it again.')
    expect(mock.runCalls).toHaveLength(0)
  })

  // Review round 1 (kimi 3 and 4): what changes while the question is open
  // keeps the run from starting, and History says so, not Results.
  it('the input changes on disk while the question is open: not started, said in History', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A)]
    let mtime = 1
    const real = window.fastag.pathStatus
    vi.spyOn(window.fastag, 'pathStatus').mockImplementation(async (ps) => (await real(ps)).map((x) => ({ ...x, size: 10, mtime })))
    await renderApp(mock)
    await rerun(A)
    mtime = 2
    await click(within(question()!).getByRole('button', { name: 'Overwrite and run' }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    expect(currentView()).toBe('history')
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: a.mzML changed on disk after it was checked. Re-run it again to check it as it is now.')
  })

  it('the input is deleted while the question is open: not started, said in History with its settings to open', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A)]
    let gone = false
    const real = window.fastag.pathStatus
    vi.spyOn(window.fastag, 'pathStatus').mockImplementation(async (ps) => (await real(ps)).map((x) => (gone && x.path === A ? { ...x, exists: false, kind: null } : x)))
    await renderApp(mock)
    await rerun(A)
    gone = true
    await click(within(question()!).getByRole('button', { name: 'Overwrite and run' }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    expect(currentView()).toBe('history')
    expect(note().textContent).toMatch(/^Not started: \/d\/a\.mzML is not there/)
    expect(within(note()).getByRole('button', { name: 'Open its settings in Setup' })).toBeDefined()
  })

  it('the FASTag program is replaced by another version while the question is open: not started, said in History', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    mock.binaryInfo = { ...mock.binaryInfo, ok: false, version: '1.16.6', detail: 'This app is FASTag X; the FASTag program it found is 1.16.6.', versionMismatch: true }
    await click(within(question()!).getByRole('button', { name: 'Overwrite and run' }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: This app is FASTag X; the FASTag program it found is 1.16.6.')
  })

  // Review round 1 (vibe 2, kimi 5): while a Re-run is checked, Setup's Run
  // waits visibly (disabled) instead of being dropped.
  it('while a Re-run is checked, Run in Setup is off and Re-run is off in History', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, diaPseudoProbe)
    withProbe(mock, B, diaPseudoProbe)
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await pickSingle(mock, B)
    await flush()
    expect(runHeld()).toBe(false)
    mock.holdProbes = true
    await rerun(A)
    expect(note().textContent).toBe('Checking a.mzML before the re-run…')
    const r = await row(A)
    await click(within(r).getByRole('button', { name: /^More actions for / }))
    expect((within(r).getByRole('menuitem', { name: 'Re-run' }) as HTMLButtonElement).disabled).toBe(true)
    await goTo('setup')
    expect(runHeld()).toBe(true)
    await act(async () => mock.releaseProbes())
    await flush()
    expect(mock.runCalls).toEqual([expect.objectContaining({ in: A })])
  })

  it('a file queued in the batch while it is checked is not re-run', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, diaPseudoProbe)
    mock.history = [rec('1', A)]
    await renderApp(mock)
    mock.holdProbes = true
    await rerun(A)
    await addBatch(mock, [A, B])
    await act(async () => mock.releaseProbes())
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    await goTo('history')
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: a.mzML is queued in the batch. Run the batch, or remove the file from the queue first.')
  })

  // Review round 2 (kimi 2, vibe 2): an output that appears while a
  // question of red flags only is open is never written over unasked.
  it('an output that appears while a red-flag question is open: not started, said in History', async () => {
    const mock = installMockBridge()
    withProbe(mock, A, iontrapProbe)
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    mock.existingOutputs = ['/d/a.tags.tsv']
    await click(within(question()!).getByRole('button', { name: 'Run anyway' }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toMatch(/^Not started: \/d\/a\.tags\.tsv was not there when you were asked/)
  })

  // Review round 2 (kimi 3): a version check that cannot be asked is no pass.
  it('a FASTag program that cannot be asked just before it starts: not started', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A)]
    await renderApp(mock)
    await rerun(A)
    vi.spyOn(window.fastag, 'probe').mockRejectedValue(new Error('the program did not answer'))
    await click(within(question()!).getByRole('button', { name: 'Overwrite and run' }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: FASTag cannot start: the program did not answer')
  })

  // Review round 2 (kimi 5): every file the run reads, not only its spectra.
  it('a FASTA that changes while the question is open: not started', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    mock.history = [rec('1', A, { params: { fasta: '/d/db.fasta' } })]
    let mtime = 1
    const real = window.fastag.pathStatus
    vi.spyOn(window.fastag, 'pathStatus').mockImplementation(async (ps) => (await real(ps)).map((x) => ({ ...x, size: 10, mtime: x.path === '/d/db.fasta' ? mtime : 1 })))
    await renderApp(mock)
    await rerun(A)
    mtime = 2
    await click(within(question()!).getByRole('button', { name: 'Overwrite and run' }))
    await flush()
    expect(mock.runCalls).toHaveLength(0)
    expect(note().querySelector('.warn')?.textContent).toBe('Not started: db.fasta changed on disk after it was checked. Re-run it again to check it as it is now.')
  })

  // Review round 2 (kimi 9): only the backend's own words mean superseded.
  it('an unreadable file whose name says "superseded" is a red flag, not an interrupted check', async () => {
    const mock = installMockBridge()
    const S = '/d/superseded.mzML'
    mock.cliOptions = { ...mock.cliOptions, options: [...mock.cliOptions.options, 'probe_input'] }
    mock.history = [rec('1', S)]
    await renderApp(mock)
    await rerun(S)
    expect(question()!.textContent).toMatch(/Red flag: FASTag could not read this file/)
  })
})
