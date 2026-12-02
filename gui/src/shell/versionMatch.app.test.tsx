// Decision 19: the app runs only the FASTag program of exactly its own
// version. The backend compares the versions (cli_version.rs) and refuses
// any other program, also for a run it is asked to start; these tests check
// what the window does with the probe's answer: Run, the batch and Re-run
// are held, nothing starts the program, and one message names both versions
// and the fix. With the program of its own version every question promises
// that earlier results stay unchanged (decision 17's notices for older
// programs are gone).

import { render, screen, waitFor, within } from '@testing-library/react'
import App from '../App'
import { DEFAULTS } from '../setup/tasks'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { addBatch, click, flush, key, pickSingle, renderApp, runButton, showView, startBatch } from '../testing/render'
import { CancelQuestion, CloseQuestion, OverwriteQuestion } from './Questions'
import HelpView from '../help/HelpView'
import { act } from 'react'
import pkg from '../../package.json'

const noop = (): void => {}

/// The app with a program it refuses: no "FASTag ready" to wait for.
async function renderRefused(): Promise<HTMLElement> {
  const { container } = render(<App start={DEFAULTS} />)
  await screen.findByTestId('version-mismatch')
  await flush()
  return container
}
const PROMISE = /earlier results are unchanged|they stay as they were|it stays as it was/
const APP = pkg.version

// The backend's message (cli_version.rs refusal) for a program from FASTAG_BIN.
const mismatch = (cli: string): string =>
  `This app is FASTag ${APP}; the FASTag program it found is ${cli} (FASTAG_BIN=/opt/fastag/FASTag). It runs only with the program of its own version. Use the program that came with the app (remove FASTAG_BIN), or set FASTAG_BIN to a FASTag program of version ${APP}.`
const unreadable = `This app is FASTag ${APP}; the FASTag program it found (FASTAG_BIN=/opt/fastag/FASTag) does not say which version it is. It runs only with the program of its own version. Use the program that came with the app (remove FASTAG_BIN), or set FASTAG_BIN to a FASTag program of version ${APP}.`

describe('the questions and Help with the program of the app’s version', () => {
  it('every question promises that earlier results stay unchanged', () => {
    const close = render(<CloseQuestion what="quit" batch={false} batchRunning={false} onAnswer={noop} />)
    const cancel = render(<CancelQuestion input="/d/a.mzML" pct={40} ms={61000} batch={null} stopAfter={false} onStopNow={noop} onStopAfter={noop} onKeep={noop} />)
    const over = render(<OverwriteQuestion ask={{ files: ['/d/a.tags.tsv'], answer: noop } as never} onAnswer={noop} />)
    for (const r of [close, cancel, over]) {
      const t = r.container.textContent ?? ''
      expect(t).toMatch(PROMISE)
      expect(t).not.toMatch(/older than|does not say its version/)
      r.unmount()
    }
  })

  it('Help has no notice about older programs', () => {
    render(<HelpView />)
    expect(screen.queryByTestId('help-in-place')).toBeNull()
    expect(document.querySelector('.help-main.in-place')).toBeNull()
  })

  it('the same version: ready, Run starts the program, and Cancel promises unchanged earlier results', async () => {
    const mock = installMockBridge()
    expect(mock.binaryInfo.version).toBe(APP)
    await renderApp(mock)
    expect(screen.getByText('FASTag ready')).toBeDefined()
    expect(screen.queryByTestId('version-mismatch')).toBeNull()
    await pickSingle(mock, '/d/a.mzML')
    await click(runButton())
    expect(mock.runCalls).toHaveLength(1)
    await key({ key: 'Escape' })
    const ask = screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })
    expect(ask.textContent).toMatch(/earlier results are unchanged/)
  })
})

describe('a program of another version is refused with one message', () => {
  const cases: [string, string | null, string][] = [
    ['older', '1.16.6', mismatch('1.16.6')],
    ['newer', '99.0.0', mismatch('99.0.0')],
    ['a dev build of another suffix', `${APP}-dev`, mismatch(`${APP}-dev`)],
    ['unreadable', null, unreadable]
  ]
  for (const [what, cli, message] of cases) {
    it(`${what}: Run and the batch are held, the message names both versions, and nothing starts the program`, async () => {
      const mock = installMockBridge()
      mock.binaryInfo = { ...mock.binaryInfo, ok: false, version: cli, detail: message, versionMismatch: true }
      mock.cliOptions = { ...mock.cliOptions, options: [...mock.cliOptions.options, 'probe_input'] }
      const container = await renderRefused()
      const chip = screen.getByTestId('version-mismatch')
      expect(chip.textContent).toBe(`FASTag ${cli ?? 'of unknown version'} does not match the app (${APP})`)
      expect(chip.getAttribute('title')).toBe(message)
      expect(screen.queryByText('FASTag ready')).toBeNull()
      await pickSingle(mock, '/d/a.mzML')
      expect(runButton()).toHaveProperty('disabled', true)
      // Above Run: the backend's message, whole.
      const pre = container.querySelector('.preflight')
      expect(pre?.textContent).toContain(message)
      expect(message).toContain(`This app is FASTag ${APP}`)
      if (cli) expect(message).toContain(`the FASTag program it found is ${cli}`)
      // The only name of a setting in it is the environment variable.
      expect(message.split(/\s+/).some((w) => w.startsWith('-'))).toBe(false)
      await click(runButton())
      // Neither the input check nor a run starts the program.
      expect(mock.runCalls).toHaveLength(0)
      expect(mock.probeCalls).toHaveLength(0)
      // A batch is held too.
      await addBatch(mock, ['/d/b.mzML', '/d/c.mzML'])
      for (const b of screen.getAllByRole('button', { name: /^Run \d+ files?$/ })) expect(b).toHaveProperty('disabled', true)
      expect(mock.runCalls).toHaveLength(0)
    })
  }

  it('a program replaced while the app runs is asked again when the window gets the focus', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    expect(screen.getByText('FASTag ready')).toBeDefined()
    mock.binaryInfo = { ...mock.binaryInfo, ok: false, version: '1.16.6', detail: mismatch('1.16.6'), versionMismatch: true }
    await act(async () => window.dispatchEvent(new Event('focus')))
    await flush()
    expect(screen.getByTestId('version-mismatch').textContent).toContain('1.16.6')
    await pickSingle(mock, '/d/a.mzML')
    expect(runButton()).toHaveProperty('disabled', true)
    // And back: the program of the app's version again.
    mock.binaryInfo = { ...mock.binaryInfo, ok: true, version: APP, detail: `FASTag ${APP} (from FASTAG_BIN)`, versionMismatch: false }
    await act(async () => window.dispatchEvent(new Event('focus')))
    await flush()
    expect(screen.queryByTestId('version-mismatch')).toBeNull()
    expect(runButton()).toHaveProperty('disabled', false)
  })

  it('About names the app’s version and the message', async () => {
    const mock = installMockBridge()
    mock.binaryInfo = { ...mock.binaryInfo, ok: false, version: '1.16.6', detail: mismatch('1.16.6'), versionMismatch: true }
    await renderRefused()
    await act(async () => mock.emitMenu('about'))
    const about = screen.getByRole('dialog', { name: 'About FASTag' })
    expect(within(about).getByText(new RegExp(`^FASTag ${APP.replace(/\./g, '\\.')}:`))).toBeDefined()
    expect(about.textContent).toContain(mismatch('1.16.6'))
    expect(about.textContent).not.toMatch(/cannot start/)
  })

  it('a program replaced by another version during a batch: the pass stops at the refusal, the rest stays queued', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML', '/d/c.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    // The backend refuses the next job: the program is now 1.16.6.
    mock.failNextRun = mismatch('1.16.6')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    await flush()
    // c.mzML is not started, and the one reason is the version.
    expect(mock.runCalls).toHaveLength(2)
    showView('batch')
    const alert = await screen.findByRole('alert')
    expect(alert.textContent).toContain('Stopped before b.mzML')
    expect(alert.textContent).toContain(mismatch('1.16.6'))
    expect(alert.textContent).not.toMatch(/batch jobs failed/)
    // b.mzML never started: it is queued again with c.mzML, and the next pass runs both.
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(3))
    expect(mock.runCalls[2].in).toBe('/d/b.mzML')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(4))
    expect(mock.runCalls[3].in).toBe('/d/c.mzML')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
  })

  it('a version refusal after a failed job: the banner keeps the version reason first, and the failed job with it', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    await addBatch(mock, ['/d/a.mzML', '/d/b.mzML', '/d/c.mzML'])
    await startBatch()
    await waitFor(() => expect(mock.runCalls).toHaveLength(1))
    mock.failNextRun = mismatch('1.16.6')
    await act(async () => mock.emitDone({ ok: false, code: 3, runId: 1 }))
    await waitFor(() => expect(mock.runCalls).toHaveLength(2))
    await flush()
    expect(mock.runCalls).toHaveLength(2)
    showView('batch')
    const alert = await screen.findByRole('alert')
    expect(alert.textContent).toContain('Stopped before b.mzML')
    expect(alert.textContent).toContain(mismatch('1.16.6'))
    expect(alert.textContent).toContain('a.mzML')
  })

  it('focus while a probe is out: one probe at a time, and the newest answer wins', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    let calls = 0
    const answers: ((b: typeof mock.binaryInfo) => void)[] = []
    window.fastag.probe = () => {
      calls++
      return new Promise((res) => answers.push(res))
    }
    await act(async () => window.dispatchEvent(new Event('focus')))
    await act(async () => window.dispatchEvent(new Event('focus')))
    await act(async () => window.dispatchEvent(new Event('focus')))
    expect(calls).toBe(1)
    // The first answer (a mismatch, now stale) is not taken; one more probe is asked.
    await act(async () => answers[0]({ ...mock.binaryInfo, ok: false, version: '1.16.6', detail: mismatch('1.16.6'), versionMismatch: true }))
    await flush()
    expect(calls).toBe(2)
    expect(screen.queryByTestId('version-mismatch')).toBeNull()
    await act(async () => answers[1]({ ...mock.binaryInfo, ok: false, version: '99.0.0', detail: mismatch('99.0.0'), versionMismatch: true }))
    await flush()
    expect(screen.getByTestId('version-mismatch').textContent).toContain('99.0.0')
  })
})
