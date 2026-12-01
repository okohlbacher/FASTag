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
import { click, flush, goTo, pickSingle, renderApp, runButton, showStep } from '../testing/render'
import type { RunRecord } from '../types'
import diaPseudoProbe from '../fixtures/probe/dia_pseudo.probe.jsonl?raw'
import diaRawProbe from '../fixtures/probe/dia_raw.probe.jsonl?raw'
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
    argv: ['/mock/FASTag', '-in', input, '-out', out, '-progress'],
    status: 'ok',
    exitCode: 0,
    message: null,
    start: 1762419600000,
    end: 1762419641000,
    cleanup: { removed: [], renamed: [], failed: [] },
    params: { tag_length: '5' },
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
    expect(mock.runCalls[0]).toMatchObject({ in: A, out: '/d/a.tags.tsv', params: { tag_length: '5' } })
    // The snapshot of the input check (decision 18) is the Re-run's own.
    expect(mock.runCalls[0].inputCheck).toMatchObject({ input: A })
    expect(currentView()).toBe('results')
  })

  it('an input that is gone: not started, one line in History, and its settings open in Setup', async () => {
    const mock = installMockBridge()
    mock.history = [rec('1', '/d/missing-a.mzML', { params: { tag_length: '6' } })]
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
    expect((runButton() as HTMLButtonElement).disabled).toBe(true)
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
    expect(ask.getAttribute('aria-describedby')).toBe('overwrite-ask-w overwrite-ask-p')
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
    expect(within(ask).getByRole('heading').textContent).toBe('No E-value cutoff and no tag limit')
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
})
