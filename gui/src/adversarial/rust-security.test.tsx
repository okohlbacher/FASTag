// @ts-nocheck -- test-only file; uses node APIs and ES2022 helpers outside the app tsconfig
// The frontend half of the contracts whose backend half lives in src-tauri
// (fastag.rs run/cancel/build_args): paths, cancels and crashes.

import { act, fireEvent, screen } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { stopNow, click, logText, renderApp, runButton, fileButton } from '../testing/render'
import manifest from '../params.generated.json'

describe('rust-security: working directory', () => {
  it('the run name names the outputs in the output folder, and the renderer reads the results there', async () => {
    const mock = installMockBridge()
    await renderApp(mock)
    mock.nextPickInput = '/d/a.mzML'
    await click(fileButton())
    const name = document.getElementById('out-name') as HTMLInputElement
    expect(name.value).toBe('a')
    await act(async () => {
      fireEvent.change(name, { target: { value: 'run/../x' } })
    })
    // A path separator is no part of a name: no way out of the folder.
    expect(name.value).toBe('run..x')
    await act(async () => {
      fireEvent.change(name, { target: { value: 'run' } })
    })
    await click(runButton())
    expect(mock.runCalls.at(-1)?.out).toBe('/d/run.tags.tsv')
    await act(async () => mock.emitDone({ ok: true, code: 0, runId: mock.lastRunId }))
    await screen.findByText(/Showing \d+ of \d+/)
    expect(mock.resultsQueryCalls.at(-1)?.path).toBe('/d/run.tags.tsv')
  })
})

describe('rust-security: cancel exit status', () => {
  it('Child::kill = TerminateProcess(h, 1) gives code 1, yet a cancelled run logs "cancelled", not "failed (exit code 1)"', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    mock.nextPickInput = '/d/a.mzML'
    await click(fileButton())
    await click(runButton())
    await click(screen.getByRole('button', { name: /Cancel/ }))
    await stopNow()
    expect(mock.cancelCalls).toBe(1)
    await act(async () => mock.emitDone({ ok: false, code: 1, cancelled: true, message: 'cancelled', runId: mock.lastRunId }))
    expect(logText(c)).toContain('— cancelled (stopped before it finished) —')
    expect(logText(c)).not.toContain('exit code 1')
    expect(screen.queryByRole('alert')).toBeNull()
  })

  it('a crash by signal with no message from the backend (code null, no Cancel) is reported as "stopped before it finished"', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    mock.nextPickInput = '/d/a.mzML'
    await click(fileButton())
    await click(runButton())
    await act(async () => mock.emitDone({ ok: false, code: null, runId: mock.lastRunId }))
    expect(logText(c)).toContain('stopped before it finished')
    expect((await screen.findByRole('alert')).textContent).toContain('a.mzML failed (stopped before it finished)')
  })
})

describe('rust-security: crash cause', () => {
  it('a crash by signal names the signal fastag.rs read off the exit status', async () => {
    const mock = installMockBridge()
    const c = await renderApp(mock)
    mock.nextPickInput = '/d/a.mzML'
    await click(fileButton())
    await click(runButton())
    await act(async () =>
      mock.emitDone({ ok: false, code: null, message: 'killed by signal 11 (SIGSEGV; the program crashed)', runId: mock.lastRunId })
    )
    expect(logText(c)).toContain('SIGSEGV')
    expect((await screen.findByRole('alert')).textContent).toContain('SIGSEGV')
  })
})

describe('rust-security: build_args allowlist vs app-managed flags', () => {
  // fastag.rs NOT_SETTABLE now lists both, so the app sends exactly one
  // -progress_events (cargo test build_args_progress_and_stream_are_app_managed), and -params_out.
  it('stream, progress_events and params_out are in the manifest, so the backend must manage them', () => {
    const names = (manifest.params as { name: string }[]).map((p) => p.name)
    expect(names).toContain('stream')
    expect(names).toContain('progress_events')
    expect(names).toContain('params_out')
  })
})
