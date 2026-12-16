// The checks before a batch (M1 of the 1.16.5 UI test): each queued file is
// probed as a single input is, the checks show in Setup › Inputs under the
// queue with the files they hold, and they hold the batch's Run as they hold
// a single run: a red flag until fixed or answered with Run anyway. Adding
// the files from Setup stays in Setup.

import { act, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge, type MockBridge } from '../testing/mockBridge'
import { addBatch, click, renderApp, showStep } from '../testing/render'
import { filesText, mergeChecks } from './useBatchChecks'
import type { Check } from '../inspector/checks'
import iontrapProbe from '../fixtures/probe/iontrap.probe.jsonl?raw'
import orbitrapProbe from '../fixtures/probe/orbitrap.probe.jsonl?raw'

function withProbes(mock: MockBridge, probes: Record<string, string>): void {
  mock.cliOptions = { options: [...mock.cliOptions.options, 'probe_input'], ok: true, detail: '' }
  Object.assign(mock.probeOutputs, probes)
}
const queueRun = (): HTMLButtonElement => screen.getByRole('button', { name: /^Run \d+ files?$/ }) as HTMLButtonElement
const section = (): HTMLElement => screen.getByRole('region', { name: 'Checks before the batch' })

describe('checks before a batch', () => {
  it('merges the checks of the files by id, most severe first, and names the files', () => {
    const c = (id: string, level: Check['level']): Check => ({ id, level, title: id, detail: '', faq: '', source: 'the probe' })
    const m = mergeChecks([
      { input: '/d/a.mzML', checks: [c('profile', 'warn'), c('iontrap-ppm', 'flag')] },
      { input: '/d/b.mzML', checks: [c('iontrap-ppm', 'flag'), c('raw-dia', 'block'), c('x', 'info')] }
    ])
    expect(m.map((x) => [x.check.id, x.files])).toEqual([
      ['raw-dia', ['/d/b.mzML']],
      ['iontrap-ppm', ['/d/a.mzML', '/d/b.mzML']],
      ['profile', ['/d/a.mzML']]
    ])
    expect(filesText(['/d/a.mzML'])).toBe('a.mzML')
    expect(filesText(['/d/a.mzML', '/d/b.mzML'])).toBe('a.mzML and b.mzML')
    expect(filesText(['/d/a.mzML', '/d/b.mzML', '/d/c.mzML', '/d/e.mzML'])).toBe('a.mzML, b.mzML and 2 more')
  })

  it('an ion-trap file in a 20 ppm batch is a red flag that holds Run; the fix clears it', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': iontrapProbe, '/d/b.mzML': orbitrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    // Added in Setup: still Setup, on Inputs, the instrument in view.
    expect(document.querySelector('.view[data-view="setup"]')!.hasAttribute('hidden')).toBe(false)
    await waitFor(() => expect(within(section()).getByText(/2 files checked\./)).toBeDefined())
    expect(mock.probeCalls.map((p) => p.input)).toEqual(['/d/a.mzML', '/d/b.mzML'])
    const flag = section().querySelector<HTMLElement>('li.check[data-check="iontrap-ppm"]')!
    expect(flag.textContent).toMatch(/Red flag: Ion-trap MS2 with a 20 ppm tolerance \(a\.mzML\)/)
    expect(queueRun().disabled).toBe(true)
    expect(document.getElementById('queue-preflight')!.textContent).toMatch(/Run waits for the checks of the batch files/)
    await click(within(flag).getByRole('button', { name: 'Use Ion trap CID 0.5 Da' }))
    await waitFor(() => expect(section().querySelector('li.check[data-check="iontrap-ppm"]')).toBeNull())
    expect(queueRun().disabled).toBe(false)
  })

  // Dave Tabb's report: a .raw or .d is read by the run, not by the input
  // check; it holds nothing in a batch either, and is named as not checked.
  it('a .raw and a .d the input check does not read hold nothing and are named as not checked', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/b.mzML': orbitrapProbe })
    const took = 'FASTag took 0.00 s (wall), 0.00 s (CPU), 0.00 s (system), 0.00 s (user); Peak Memory Usage: 42 MB.'
    mock.probeFailures['/d/a.raw'] = { code: 6, stderr: `-probe_input does not read Thermo .raw files yet; tag the run directly with -in, or convert it to mzML first.\n${took}\n` }
    mock.probeOutputs['/d/c.d'] = '{"record":"probe","format":1,"input":"/d/c.d","status":"not_probed","reason":"-probe_input does not read Bruker timsTOF runs (.d, .d.zip) yet; the run reads them."}\n{"record":"end"}\n'
    await renderApp(mock)
    await addBatch(mock, ['/d/a.raw', '/d/b.mzML', '/d/c.d'])
    // b.mzML's index warning is its only check.
    await waitFor(() => expect(within(section()).getByText('1 of 3 files checked.')).toBeDefined())
    expect([...section().querySelectorAll('li.check')].map((li) => li.getAttribute('data-check'))).toEqual(['stale-index'])
    expect(section().querySelector('p.not-checked')!.textContent).toBe(
      'a.raw and c.d: Not checked before the run: the input check does not read Thermo .raw / timsTOF files yet; the run reads them and the checks come from its reports afterwards.'
    )
    expect(queueRun().disabled).toBe(false)
    await click(queueRun())
    expect(mock.runCalls.map((c) => c.in)).toEqual(['/d/a.raw'])
  })

  it('Run anyway answers the flag for the whole batch, and can be taken back', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': iontrapProbe, '/d/b.mzML': iontrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    const flag = await waitFor(() => section().querySelector<HTMLElement>('li.check[data-check="iontrap-ppm"]')!)
    expect(flag.textContent).toMatch(/\(all 2 files\)/)
    await click(within(flag).getByRole('button', { name: 'Run anyway' }))
    expect(queueRun().disabled).toBe(false)
    await click(queueRun())
    expect(mock.runCalls).toHaveLength(1)
  })

  // The issue review: a file still being read holds nothing (each is checked
  // on disk when its job starts).
  it('a file still being read does not hold Run', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': iontrapProbe })
    mock.holdProbes = true
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML'])
    await waitFor(() => expect(within(section()).getByText(/Checking the files with FASTag: 0 of 1 read/)).toBeDefined())
    await waitFor(() => expect(queueRun().disabled).toBe(false))
  })

  it('a CLI without the probe says the files are not checked and holds nothing', async () => {
    const plain = installMockBridge()
    await renderApp(plain)
    await addBatch(plain, ['/d/a.mzML', '/d/b.mzML'])
    await waitFor(() => expect(within(section()).getByText(/^Not checked before the run/)).toBeDefined())
    expect(queueRun().disabled).toBe(false)
  })
})

// Review round 1 of the F1 fixes.
describe('checks before a batch: review round 1', () => {
  it('a file the CLI cannot read (probe exit 1 to 6, with its reason) holds the batch as a red flag', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': orbitrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/gone.mzML'])
    const li = await waitFor(() => section().querySelector<HTMLElement>('li.check[data-check="unreadable-input"]')!)
    expect(li.textContent).toMatch(/FASTag could not read this file \(gone\.mzML\)/)
    expect(queueRun().disabled).toBe(true)
    // A red flag: Run anyway releases it (the issue review).
    await click(within(li).getByRole('button', { name: 'Run anyway' }))
    expect(queueRun().disabled).toBe(false)
  })

  it('Run anyway holds only for the files it named: a file added later with the same flag asks again', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': iontrapProbe, '/d/b.mzML': iontrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML'])
    const flag = await waitFor(() => section().querySelector<HTMLElement>('li.check[data-check="iontrap-ppm"]')!)
    await click(within(flag).getByRole('button', { name: 'Run anyway' }))
    expect(queueRun().disabled).toBe(false)
    await addBatch(mock, ['/d/b.mzML'])
    showStep(2)
    await waitFor(() => expect(section().querySelector('li.check[data-check="iontrap-ppm"]')!.textContent).toMatch(/all 2 files/))
    expect(screen.getByRole('button', { name: /^Run \d+ files?$/ }).hasAttribute('disabled')).toBe(true)
  })

  it('the files are read again when the window gets the focus back', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': orbitrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML'])
    await waitFor(() => expect(within(section()).getByText(/1 file checked/)).toBeDefined())
    // Replaced by an ion-trap file meanwhile (its mtime changed): read again;
    // an unchanged file is not (the issue review).
    const before = mock.probeCalls.length
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await act(async () => new Promise((r) => setTimeout(r, 50)))
    expect(mock.probeCalls.length).toBe(before)
    mock.probeOutputs['/d/a.mzML'] = iontrapProbe
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => ({ ...x, size: 1, mtime: 2 })))
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect(section().querySelector('li.check[data-check="iontrap-ppm"]')).not.toBeNull())
  })
})

describe('Batch summary export: review round 3 (F2 rule)', () => {
  it('never writes over a file of the batch: its inputs and its reports', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML'])
    await click(screen.getByRole('button', { name: /^Run 1 file$/ }))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    showStep(2)
    const { showView } = await import('../testing/render')
    showView('batch')
    mock.nextPickOutput = '/d/a.tags.tsv'
    const exp = await waitFor(() => screen.getByRole('button', { name: /Export summary TSV/ }))
    await click(exp)
    await waitFor(() => expect(document.body.textContent).toMatch(/Not written: \/d\/a\.tags\.tsv is a file of this batch/))
    expect(mock.summaryWrites).toEqual([])
  })
})

describe('checks before a batch: review round 4', () => {
  it('Retry failed is held by the checks of the failed files; Run remaining files by the others', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': orbitrapProbe, '/d/b.mzML': orbitrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await waitFor(() => expect(queueRun().disabled).toBe(false))
    await click(queueRun())
    await act(async () => mock.emitDone({ ok: false, code: 3, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 2 }))
    // a.mzML failed; it is now an ion-trap file (changed on disk): Retry failed waits for its check.
    mock.probeOutputs['/d/a.mzML'] = iontrapProbe
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => (x.path === '/d/a.mzML' ? { ...x, size: 1, mtime: 2 } : x)))
    await act(async () => void window.dispatchEvent(new Event('focus')))
    showStep(2)
    const retry = await waitFor(() => screen.getByRole('button', { name: 'Retry failed' }) as HTMLButtonElement)
    await waitFor(() => expect(section().querySelector('li.check[data-check="iontrap-ppm"]')).not.toBeNull())
    expect(retry.disabled).toBe(true)
  })
})

describe('checks before a batch: review round 8', () => {
  it('a Run anyway does not carry over to a file replaced at the same path', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': iontrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML'])
    const flag = await waitFor(() => section().querySelector<HTMLElement>('li.check[data-check="iontrap-ppm"]')!)
    await click(within(flag).getByRole('button', { name: 'Run anyway' }))
    expect(queueRun().disabled).toBe(false)
    // Replaced by another ion-trap file: read again, and asked again.
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => ({ ...x, size: 1, mtime: 2 })))
    await act(async () => void window.dispatchEvent(new Event('focus')))
    await waitFor(() => expect(within(section().querySelector<HTMLElement>('li.check[data-check="iontrap-ppm"]')!).getByRole('button', { name: 'Run anyway' })).toBeDefined())
    expect(queueRun().disabled).toBe(true)
  })

  it('a file that changes while an earlier job runs stops the pass before it', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': orbitrapProbe, '/d/b.mzML': orbitrapProbe })
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await waitFor(() => expect(within(section()).getByText(/2 files checked/)).toBeDefined())
    await click(queueRun())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    const status = mock.pathStatus
    mock.pathStatus = (paths) => status(paths).then((st) => st.map((x) => (x.path === '/d/b.mzML' ? { ...x, size: 1, mtime: 2 } : x)))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(screen.getByRole('alert').textContent).toMatch(/Stopped before b\.mzML.*changed on disk after its checks/))
    expect(mock.runCalls).toHaveLength(1)
  })

  // Review round 9: a file Run did not wait for is read before its job, and
  // its red flag stops the pass there as it would have held Run.
  it('a file not read yet when Run is pressed is read before its job; its flag stops the pass', async () => {
    const mock = installMockBridge()
    withProbes(mock, { '/d/a.mzML': orbitrapProbe, '/d/b.mzML': iontrapProbe })
    const probe = mock.probeInput
    let release: () => void = () => {}
    const held = new Promise<void>((r) => (release = r))
    let first = true
    mock.probeInput = (input, fasta) => (input === '/d/b.mzML' && first ? ((first = false), held.then(() => ({ supported: true, ok: false, code: null, timed_out: false, stdout: '', reason: 'superseded' }))) : probe(input, fasta))
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await waitFor(() => expect(within(section()).getByText(/1 file checked|1 of 2/)).toBeDefined())
    expect(queueRun().disabled).toBe(false)
    await click(queueRun())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(screen.getByRole('alert').textContent).toMatch(/Stopped before b\.mzML/))
    expect(mock.runCalls).toHaveLength(1)
    release()
  })
})

describe('the overwrite answer of a batch (integration review, round 1)', () => {
  it('covers only the jobs whose outputs were in the question', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv']
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await click(screen.getByRole('button', { name: /^Run 2 files$/ }))
    const ask = await waitFor(() => screen.getByRole('alertdialog'))
    await click(within(ask).getByRole('button', { name: 'Overwrite and run' }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    // The backend is told which files the answer covers (it refuses others).
    expect(mock.runCalls[0]).toMatchObject({ in: '/d/a.mzML', overwrite: true, approved: ['/d/a.tags.tsv'] })
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    expect(mock.runCalls[1].in).toBe('/d/b.mzML')
    expect(mock.runCalls[1].overwrite).toBeFalsy()
  })

  it('a job whose output check fails starts without the answer (the backend then refuses what exists)', async () => {
    const mock = installMockBridge()
    mock.existingOutputs = ['/d/a.tags.tsv', '/d/b.tags.tsv']
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await click(screen.getByRole('button', { name: /^Run 2 files$/ }))
    const ask = await waitFor(() => screen.getByRole('alertdialog'))
    await click(within(ask).getByRole('button', { name: 'Overwrite and run' }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    const check = mock.outputsCheck
    mock.outputsCheck = () => Promise.reject(new Error('disk gone'))
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    expect(mock.runCalls[1].overwrite).toBeFalsy()
    mock.outputsCheck = check
  })
})
