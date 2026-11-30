// The P2a shell (GUI-DESIGN 2 and 3, P2a PR s), App-level: the top bar with
// the four views and the progress pill, Help as a side panel with search,
// the full native menus, drop routing, the notification and toast on finish,
// and the themes. Driven through the window.fastag seam (mockBridge).

import { act, fireEvent, screen, waitFor, within } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { installMockBridge, type MockBridge } from '../testing/mockBridge'
import { stopNow, batchAddButton, addBatch, click, flush, key, pickSingle, renderApp, runButton, startBatch, stopBatchNow } from '../testing/render'
import { formValue } from '../testing/lastUsed'
import { closeHelp, resetHelp } from '../help/link'

afterEach(() => {
  resetHelp()
  document.documentElement.removeAttribute('data-theme')
  vi.restoreAllMocks()
})

const views = (): HTMLElement => screen.getByRole('navigation', { name: 'Views' })
const viewButton = (name: string): HTMLElement => within(views()).getByRole('button', { name: new RegExp(`^${name}`) })
const current = (): string | null | undefined =>
  views().querySelector('[aria-current="page"]')?.getAttribute('data-view')
const shown = (c: HTMLElement): string[] =>
  [...c.querySelectorAll<HTMLElement>('.view')].filter((v) => !v.hidden).map((v) => v.dataset.view ?? '')
const pill = (): HTMLElement => screen.getByRole('group', { name: 'Run status' })

async function finishRun(mock: MockBridge, ok = true): Promise<void> {
  await act(async () => mock.emitDone({ ok, code: ok ? 0 : 1, runId: mock.lastRunId }))
  await flush()
}

describe('shell: views', () => {
  it('starts on Setup; the top bar switches between the four views, one shown at a time', async () => {
    const c = await renderApp(installMockBridge())
    expect(within(views()).getAllByRole('button').map((b) => b.dataset.view)).toEqual(['setup', 'results', 'batch', 'history'])
    expect(current()).toBe('setup')
    expect(shown(c)).toEqual(['setup'])
    await click(viewButton('Results'))
    expect(current()).toBe('results')
    expect(shown(c)).toEqual(['results'])
    expect(screen.getByRole('heading', { name: 'No results yet' })).toBeDefined()
    await click(viewButton('History'))
    expect(shown(c)).toEqual(['history'])
    await click(viewButton('Batch'))
    expect(shown(c)).toEqual(['batch'])
    // Hidden, not unmounted: the form keeps what was typed.
    await click(viewButton('Setup'))
    expect(shown(c)).toEqual(['setup'])
  })

  it('Ctrl+1..4 and the View menu switch views; each button names its shortcut', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await key({ key: '2', ctrlKey: true })
    expect(current()).toBe('results')
    await key({ key: '4', ctrlKey: true })
    expect(current()).toBe('history')
    await act(async () => mock.emitMenu('view-batch'))
    expect(current()).toBe('batch')
    await act(async () => mock.emitMenu('view-setup'))
    expect(current()).toBe('setup')
    expect(viewButton('Results').getAttribute('aria-keyshortcuts')).toMatch(/2$/)
  })

  // P2b: in Results the running state (GUI-DESIGN 3 S2) holds the progress
  // bar, so the pill there shows the phase and the percentage; History (a
  // view without the run) is where the pill keeps its own bar. Cancel has one
  // home on every view: the pill's, an outlined stop control (Codex round 2
  // "Cancel changes region"). Successor of "Run moves to Results; the pill
  // shows the phase, the percentage, the running state the bar and Cancel".
  it('Run moves to Results; the pill shows the phase and the percentage, and holds the one Cancel on every view', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    expect(within(pill()).getByText('Idle')).toBeDefined()
    expect(within(pill()).queryByRole('button', { name: 'Cancel' })).toBeNull()
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect(shown(c)).toEqual(['results'])
    await act(async () => {
      mock.emitPhase('Tagging spectra')
      mock.emitProgress({ done: 50, total: 200, etaSec: 30 })
    })
    await flush()
    const p = pill()
    expect(p.textContent).toMatch(/a\.mzML/)
    expect(p.textContent).toMatch(/Tagging spectra/)
    expect(p.textContent).toMatch(/25 %/)
    // One progress element: in Results the running state's.
    expect(screen.getAllByRole('progressbar')).toHaveLength(1)
    const running = screen.getByRole('region', { name: 'Running' })
    expect(within(running).getByRole('progressbar')).toBeDefined()
    // Cancel looks the same wherever the view is: an outlined stop control,
    // never a filled red button (filled red confirms a delete), and only
    // ever the pill's.
    const oneCancel = (): HTMLElement => {
      const all = screen.getAllByRole('button', { name: 'Cancel' })
      expect(all).toHaveLength(1)
      expect(pill().contains(all[0])).toBe(true)
      expect(all[0].classList.contains('danger-quiet')).toBe(true)
      expect(all[0].classList.contains('danger')).toBe(false)
      expect(all[0].getAttribute('aria-keyshortcuts')).toMatch(/Period Escape$/)
      return all[0]
    }
    oneCancel()
    expect(within(running).queryByRole('button', { name: 'Cancel' })).toBeNull()
    // In a view without the run the pill has its bar too.
    await click(viewButton('History'))
    expect(screen.getAllByRole('progressbar')).toHaveLength(1)
    expect(within(pill()).getByRole('progressbar')).toBeDefined()
    oneCancel()
    // In Setup the run bar shows the progress; the footer has no Cancel.
    await click(viewButton('Setup'))
    expect(within(pill()).queryByRole('progressbar')).toBeNull()
    const bar = document.querySelector<HTMLElement>('.view-setup .runbar')!
    expect(within(bar).queryByRole('button', { name: 'Cancel' })).toBeNull()
    oneCancel()
    // The inert Running… is not the screen's filled action.
    expect(within(bar).getByRole('button', { name: 'Running…' }).classList.contains('primary')).toBe(false)
    await click(viewButton('Batch'))
    oneCancel()
    // With Help open the pill still has it.
    await click(screen.getByRole('button', { name: 'Help' }))
    expect(screen.getByRole('complementary', { name: 'Help' })).toBeDefined()
    await click(oneCancel())
    await stopNow()
    expect(mock.cancelCalls).toBe(1)
    expect(oneCancel().hasAttribute('disabled')).toBe(true)
    expect(pill().textContent).toMatch(/Cancelling…/)
  })

  it('a batch run: the pill holds the one Cancel on Batch and Setup, none in the run bar', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    for (const v of ['Batch', 'Setup', 'Results', 'History']) {
      await click(viewButton(v))
      // In a batch the pill's Cancel is Stop…: after this file, or now (M12).
      const all = screen.getAllByRole('button', { name: 'Stop…' })
      expect(all).toHaveLength(1)
      expect(pill().contains(all[0])).toBe(true)
      expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull()
    }
    await click(viewButton('Batch'))
    await stopBatchNow()
    expect(mock.cancelCalls).toBe(1)
  })

  it('focus on the pill\'s Cancel does not fall to the page body when the run ends: the shown view gets it', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await click(viewButton('History'))
    const cancel = within(pill()).getByRole('button', { name: 'Cancel' })
    cancel.focus()
    await click(cancel)
    await stopNow()
    await act(async () => mock.emitDone({ ok: false, code: null, cancelled: true, runId: mock.lastRunId }))
    expect(within(pill()).queryByRole('button', { name: 'Cancel' })).toBeNull()
    await waitFor(() => expect(document.activeElement).toBe(document.querySelector('.view[data-view="history"]')))
  })

  // A-2 of the 1.16.5 UI test: one stray Esc never ends a run; it asks.
  it('Esc asks before it cancels a run, even a short one; Esc again keeps it running', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await key({ key: 'Escape' })
    expect(mock.cancelCalls).toBe(0)
    const ask = screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })
    await key({ key: 'Escape' }, ask)
    expect(screen.queryByRole('alertdialog')).toBeNull()
    expect(mock.cancelCalls).toBe(0)
    await key({ key: 'Escape' })
    await click(screen.getByRole('button', { name: 'Stop now' }))
    expect(mock.cancelCalls).toBe(1)
  })

  it('Esc first dismisses a drop note shown during a run, and cancels nothing', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await act(async () => mock.emitDrop({ spectra: ['/d/other.mzML'] }))
    expect(screen.getByRole('alert').textContent).toMatch(/while FASTag runs/)
    await key({ key: 'Escape' })
    expect(screen.queryByRole('alert')).toBeNull()
    expect(mock.cancelCalls).toBe(0)
    // The next Esc, with no notice shown, asks to cancel.
    await key({ key: 'Escape' })
    expect(screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })).toBeDefined()
    expect(mock.cancelCalls).toBe(0)
  })

  it('Esc dismisses the finish toast', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await click(viewButton('Setup'))
    await finishRun(mock)
    expect(screen.getByRole('status', { name: 'Run finished' })).toBeDefined()
    await key({ key: 'Escape' })
    expect(screen.queryByRole('status', { name: 'Run finished' })).toBeNull()
  })

  it('a view switch that hides the focused control moves focus into the view shown', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    const inShown = (): boolean => {
      const a = document.activeElement
      return !!a && a !== document.body && !a.closest('[hidden]') && !!a.closest('.view')
    }
    // Run (focused, on Setup) moves to Results.
    await pickSingle(mock, '/d/a.mzML')
    runButton().focus()
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    expect(shown(c)).toEqual(['results'])
    expect(inShown()).toBe(true)
    expect((document.activeElement as HTMLElement).closest('.view')?.getAttribute('data-view')).toBe('results')
    await finishRun(mock)
    // Ctrl+2 from a focused control on Setup.
    await click(viewButton('Setup'))
    ;(c.querySelector('.view[data-view="setup"] button') as HTMLElement).focus()
    await key({ key: '2', ctrlKey: true })
    expect(current()).toBe('results')
    expect(inShown()).toBe(true)
    // A drop of two spectra files moves to Setup, where the batch is set up (M1).
    ;(c.querySelector('.view[data-view="results"]') as HTMLElement).querySelector<HTMLElement>('button, [tabindex]')?.focus()
    await act(async () => mock.emitDrop({ spectra: ['/d/x.mzML', '/d/y.mzML'], batch: true }))
    await flush()
    expect(shown(c)).toEqual(['setup'])
    expect(inShown()).toBe(true)
    expect((document.activeElement as HTMLElement).closest('.view')?.getAttribute('data-view')).toBe('setup')
  })

  it('opening a results file lands on Results', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    mock.nextPickResults = '/d/x.tags.tsv'
    await act(async () => mock.emitMenu('open-results'))
    await flush()
    expect(shown(c)).toEqual(['results'])
    await waitFor(() => expect([...mock.resultsOpenCalls, ...mock.resultsQueryCalls.map((q) => q.path)]).toContain('/d/x.tags.tsv'))
  })

  it('adding batch files in Setup stays in Setup (M1 of the 1.16.5 UI test); the Batch view holds the queue and its Run', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    mock.nextPickInputs = ['/d/a.mzML', '/d/b.mzML']
    await click(batchAddButton())
    expect(shown(c)).toEqual(['setup'])
    // The instrument is beside the queue's card, and the queue's Run is in Setup's bar.
    expect(document.getElementById('instrument')!.closest('[data-step]')!.getAttribute('data-step')).toBe('2')
    expect(screen.getByText(/2 files in the batch/)).toBeDefined()
    await click(screen.getByRole('button', { name: 'Open the batch' }))
    expect(shown(c)).toEqual(['batch'])
    const batch = c.querySelector<HTMLElement>('.view[data-view="batch"]')!
    // Beside its Run: the instrument it runs at, with a way to change it.
    expect(batch.querySelector('.batch-instrument')!.textContent).toMatch(/^Files run at Orbitrap\/TOF HCD 20 ppm Change$/)
    expect(within(batch).getByRole('heading', { name: /Batch · 2 files/ })).toBeDefined()
    expect(within(batch).getByRole('button', { name: /^Run 2 files/ })).toBeDefined()
  })

  it('History lists the recorded runs, newest first, and says so when there are none', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await click(viewButton('History'))
    expect(screen.getByText('Runs you start appear here.')).toBeDefined()
    mock.history = [
      {
        id: '2',
        input: '/d/b.mzML',
        outputs: ['/d/b.tags.tsv'],
        cwd: '/d',
        argv: ['/mock/FASTag', '-in', '/d/b.mzML'],
        status: 'failed',
        exitCode: 1,
        message: null,
        start: 1762419600000,
        end: 1762419641000,
        cleanup: { removed: [], renamed: [], failed: [] }
      },
      {
        id: '1',
        input: '/d/a.mzML',
        outputs: ['/d/a.tags.tsv'],
        cwd: '/d',
        argv: ['/mock/FASTag', '-in', '/d/a.mzML'],
        status: 'ok',
        exitCode: 0,
        message: null,
        start: 1762419500000,
        end: 1762419512000,
        cleanup: { removed: [], renamed: [], failed: [] }
      }
    ]
    await click(viewButton('Setup'))
    await click(viewButton('History'))
    const table = await screen.findByRole('table', { name: 'Run history' })
    const rows = within(table).getAllByRole('row').slice(1)
    expect(rows.map((r) => within(r).getAllByRole('cell')[1].querySelector('.hist-name')!.textContent)).toEqual(['b.mzML', 'a.mzML'])
    expect(rows[0].textContent).toMatch(/Failed/)
    expect(rows[1].textContent).toMatch(/Finished/)
    expect(rows[0].textContent).toMatch(/0:41/)
  })
})

describe('shell: Help panel', () => {
  it('opens beside the view, which stays shown; Close Help gives focus back', async () => {
    vi.useFakeTimers({ shouldAdvanceTime: true })
    const c = await renderApp(installMockBridge())
    const helpBtn = screen.getByRole('button', { name: 'Help' })
    helpBtn.focus()
    await click(helpBtn)
    const panel = screen.getByRole('complementary', { name: 'Help' })
    expect(within(panel).getByRole('navigation', { name: 'Help pages' })).toBeDefined()
    expect(shown(c)).toEqual(['setup'])
    expect(document.getElementById('p-tag_length')).not.toBeNull()
    expect(helpBtn.getAttribute('aria-expanded')).toBe('true')
    await click(within(panel).getByRole('button', { name: 'Close Help' }))
    await act(async () => {
      vi.runAllTimers()
    })
    expect(screen.queryByRole('complementary', { name: 'Help' })).toBeNull()
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'Help' }))
    vi.useRealTimers()
  })

  it('searches the pages, the FAQ and the settings; a hit opens its entry', async () => {
    await renderApp(installMockBridge())
    await click(screen.getByRole('button', { name: 'Help' }))
    const box = screen.getByRole('searchbox', { name: 'Search Help' })
    await act(async () => {
      fireEvent.change(box, { target: { value: 'seed length' } })
    })
    const hits = screen.getByRole('list', { name: 'Search results' })
    const hit = within(hits)
      .getAllByRole('button')
      .find((b) => b.querySelector('.hit-title')?.textContent === 'Seed length')
    expect(hit).toBeDefined()
    await click(hit!)
    const entry = document.getElementById('param-tag_length') as HTMLDetailsElement
    expect(entry.open).toBe(true)
    expect((screen.getByRole('searchbox', { name: 'Search Help' }) as HTMLInputElement).value).toBe('')
    await act(async () => {
      fireEvent.change(screen.getByRole('searchbox', { name: 'Search Help' }), { target: { value: 'qqqzz' } })
    })
    expect(screen.getByText('Nothing in Help matches. Try a shorter term or a command-line parameter name.')).toBeDefined()
  })

  it('the FAQ menu opens Troubleshooting; About shows the version', async () => {
    const mock = installMockBridge()
    mock.binaryInfo = { ...mock.binaryInfo, version: '1.16.9-test', appVersion: '1.16.9-test' }
    await renderApp(mock)
    await act(async () => mock.emitMenu('faq'))
    await flush()
    const nav = screen.getByRole('navigation', { name: 'Help pages' })
    expect(nav.querySelector('[aria-current="page"]')?.textContent).toBe('Troubleshooting')
    await act(async () => closeHelp())
    await act(async () => mock.emitMenu('about'))
    const about = screen.getByRole('dialog', { name: 'About FASTag' })
    expect(about.textContent).toMatch(/1\.16\.9-test/)
    expect(about.textContent).toMatch(/OpenMS/)
    await click(within(about).getByRole('button', { name: 'Close' }))
    expect(screen.queryByRole('dialog', { name: 'About FASTag' })).toBeNull()
  })
})

describe('shell: drop routing', () => {
  it('one spectra file becomes the input; a FASTA and a taxonomy fill their fields', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    await click(viewButton('History'))
    await act(async () => mock.emitDrop({ spectra: ['/d/drop.mzML'], fasta: '/d/h.fasta', taxdb: '/d/t.taxdb' }))
    await flush()
    expect(shown(c)).toEqual(['setup'])
    expect(document.querySelector('.input-card .fname')?.textContent).toBe('drop.mzML')
    expect((c.querySelector('#out-name') as HTMLInputElement).value).toBe('drop')
    expect(await formValue('fasta')).toBe('/d/h.fasta')
    expect(await formValue('taxdb')).toBe('/d/t.taxdb')
  })

  it('two spectra files go to the batch queue, set up in Setup', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    await act(async () => mock.emitDrop({ spectra: ['/d/a.mzML', '/d/b.mzML'], batch: true }))
    await flush()
    expect(shown(c)).toEqual(['setup'])
    expect(screen.getByText(/2 files in the batch/)).toBeDefined()
    await click(screen.getByRole('button', { name: 'Open the batch' }))
    expect(screen.getByRole('heading', { name: /Batch · 2 files/ })).toBeDefined()
  })

  it('a mixed drop stays on its digest report when the tags history lookup finishes later', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    let finishHistory!: () => void
    vi.spyOn(window.fastag, 'historyOf').mockImplementationOnce(() => new Promise((resolve) => {
      finishHistory = () => resolve(null)
    }))
    mock.reportFiles['/d/r.digest.tsv'] = 'run\tversion\t1.11.0\n'
    await act(async () =>
      mock.emitDrop({ results: '/d/r.tags.tsv', reports: [{ kind: 'digest', path: '/d/r.digest.tsv' }] })
    )
    await flush()
    expect(shown(c)).toEqual(['results'])
    expect(mock.reportCalls).toContain('/d/r.digest.tsv')
    expect(screen.getByRole('tab', { selected: true }).id).toBe('tab-digest')
    await act(async () => finishHistory())
    expect(screen.getByRole('tab', { selected: true }).id).toBe('tab-digest')
    await click(c.querySelector('#tab-results')!)
    await waitFor(() => expect(mock.resultsOpenCalls.concat(mock.resultsQueryCalls.map((q) => q.path))).toContain('/d/r.tags.tsv'))
  })

  it('says what it did not take; takes nothing while a run is on', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await act(async () => mock.emitDrop({ ignored: ['/d/readme.txt'] }))
    expect(screen.getByRole('alert').textContent).toMatch(/readme\.txt/)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await act(async () => mock.emitDrop({ spectra: ['/d/other.mzML'] }))
    expect(screen.getByRole('alert').textContent).toMatch(/while FASTag runs/)
    await click(viewButton('Setup'))
    expect(screen.getByRole('button', { name: /^Running…$/ })).toBeDefined()
    expect(mock.runCalls).toHaveLength(1)
  })

  it('shows the drop target while files are dragged over the window', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    await act(async () => mock.emitDragHover(true))
    expect(c.querySelector('.drop-overlay')).not.toBeNull()
    await act(async () => mock.emitDragHover(false))
    expect(c.querySelector('.drop-overlay')).toBeNull()
  })
})

describe('shell: finish', () => {
  it('a finished run notifies the system when the window is in the background, and offers Open results', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    vi.spyOn(document, 'hasFocus').mockReturnValue(false)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await click(viewButton('Setup'))
    await finishRun(mock)
    expect(mock.notifyCalls).toHaveLength(1)
    expect(mock.notifyCalls[0].title).toBe('a.mzML finished')
    const toast = screen.getByRole('status', { name: 'Run finished' })
    await click(within(toast).getByRole('button', { name: 'Open results' }))
    expect(shown(c)).toEqual(['results'])
    expect(screen.queryByRole('status', { name: 'Run finished' })).toBeNull()
  })

  it('no system notification while the window has focus; a failure says so', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    vi.spyOn(document, 'hasFocus').mockReturnValue(true)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    await click(viewButton('Setup'))
    await finishRun(mock, false)
    expect(mock.notifyCalls).toHaveLength(0)
    expect(screen.getByRole('status', { name: 'Run finished' }).textContent).toMatch(/a\.mzML failed/)
  })

  it('a cancelled run neither notifies nor toasts', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    vi.spyOn(document, 'hasFocus').mockReturnValue(false)
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    // Cancel is the run status pill's on every view, Results too.
    await click(within(pill()).getByRole('button', { name: 'Cancel' }))
    await stopNow()
    await act(async () => mock.emitDone({ ok: false, code: null, cancelled: true, runId: mock.lastRunId }))
    await flush()
    expect(mock.notifyCalls).toHaveLength(0)
    expect(screen.queryByRole('status', { name: 'Run finished' })).toBeNull()
  })
})

// A batch's finish, watched from History: the toast offers Open batch there,
// and History reads the record again (historyList) when a pass ends.
describe('shell: batch finish', () => {
  const toastText = (): string | null => screen.queryByRole('status', { name: 'Run finished' })?.textContent ?? null
  async function pass(mock: MockBridge, outcomes: boolean[], start: () => Promise<void>): Promise<void> {
    await start()
    await click(viewButton('History'))
    for (let i = 0; i < outcomes.length; i++) {
      const n = mock.runCalls.length
      await waitFor(() => expect(mock.runCalls.length).toBeGreaterThan(0))
      const ok = outcomes[i]
      await act(async () => mock.emitDone({ ok, code: ok ? 0 : 1, runId: mock.lastRunId }))
      await flush()
      if (i < outcomes.length - 1) await waitFor(() => expect(mock.runCalls.length).toBe(n + 1))
    }
    await waitFor(() => expect(screen.queryByRole('button', { name: 'Running batch…' })).toBeNull())
    await flush()
  }
  const retry = (): Promise<void> => {
    fireEvent.click(viewButton('Batch'))
    return click(screen.getByRole('button', { name: /^Retry failed/ }))
  }
  async function setup(files: string[]): Promise<{ mock: MockBridge; reads: () => number }> {
    const mock = installMockBridge()
    await renderApp(mock)
    vi.spyOn(document, 'hasFocus').mockReturnValue(false)
    const list = vi.spyOn(window.fastag, 'historyList')
    await addBatch(mock, files)
    return { mock, reads: () => list.mock.calls.length }
  }

  it('all done: Batch finished, notified, toast, History read again', async () => {
    const { mock, reads } = await setup(['/d/a.mzML', '/d/b.mzML'])
    await pass(mock, [true, true], startBatch)
    expect(mock.notifyCalls).toEqual([{ title: 'Batch finished', body: '2 of 2 files finished.' }])
    expect(toastText()).toMatch(/Batch finished/)
    expect(within(screen.getByRole('status', { name: 'Run finished' })).getByRole('button', { name: 'Open batch' })).toBeDefined()
    // Once on entering History, once more when the pass ended.
    expect(reads()).toBeGreaterThanOrEqual(2)
  })

  it('some failed: the title counts them', async () => {
    const { mock, reads } = await setup(['/d/a.mzML', '/d/b.mzML'])
    await pass(mock, [false, true], startBatch)
    expect(mock.notifyCalls).toEqual([{ title: 'Batch done, 1 of 2 failed', body: '1 of 2 files finished.' }])
    expect(toastText()).toMatch(/Batch done, 1 of 2 failed/)
    expect(reads()).toBeGreaterThanOrEqual(2)
  })

  it('Retry failed whose job fails again still notifies, toasts and bumps History', async () => {
    const { mock, reads } = await setup(['/d/a.mzML', '/d/b.mzML'])
    await pass(mock, [false, true], startBatch)
    await click(screen.getByRole('button', { name: 'Dismiss' }))
    const before = reads()
    await pass(mock, [false], retry)
    expect(mock.notifyCalls).toHaveLength(2)
    expect(mock.notifyCalls[1]).toEqual({ title: 'Batch done, 1 of 1 failed', body: '0 of 1 file finished.' })
    expect(toastText()).toMatch(/Batch done, 1 of 1 failed/)
    expect(reads()).toBeGreaterThan(before)
  })

  it('Retry failed with mixed results counts both jobs it ran', async () => {
    const { mock, reads } = await setup(['/d/a.mzML', '/d/b.mzML', '/d/c.mzML'])
    await pass(mock, [false, false, true], startBatch)
    await click(screen.getByRole('button', { name: 'Dismiss' }))
    const before = reads()
    await pass(mock, [false, true], retry)
    expect(mock.notifyCalls).toHaveLength(2)
    expect(mock.notifyCalls[1]).toEqual({ title: 'Batch done, 1 of 2 failed', body: '1 of 2 files finished.' })
    expect(toastText()).toMatch(/Batch done, 1 of 2 failed/)
    expect(reads()).toBeGreaterThan(before)
  })
})

describe('shell: themes', () => {
  it('the theme button and the View menu set data-theme; System removes it', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    const btn = (): HTMLElement => screen.getByRole('button', { name: /^Theme: / })
    expect(btn().getAttribute('aria-label')).toBe('Theme: System')
    expect(document.documentElement.hasAttribute('data-theme')).toBe(false)
    await click(btn())
    expect(document.documentElement.dataset.theme).toBe('light')
    await click(btn())
    expect(document.documentElement.dataset.theme).toBe('dark')
    expect(btn().getAttribute('aria-label')).toBe('Theme: Dark')
    await act(async () => mock.emitMenu('theme-light'))
    expect(document.documentElement.dataset.theme).toBe('light')
    await act(async () => mock.emitMenu('theme-system'))
    expect(document.documentElement.hasAttribute('data-theme')).toBe(false)
    expect(btn().getAttribute('aria-label')).toBe('Theme: System')
  })
})
