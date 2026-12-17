// The run bar as a component (P1 PR c): progress text, the plan row and the
// actions (Reset moved to the Workflow card, doc/GUI-WORKFLOWS.md 3). "names the phase and, once measured, the time left"
// moved here from p1a.test.tsx ("the run bar"); the events that feed it are
// tested on useRun (useRun.test.tsx). "Reset… asks first" moved here from
// App.test.tsx, with the defaults it restores tested on useSession; the
// App-level test stays too (setup/setup.app.test.tsx) and guards the wiring.

import { render, screen } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import RunBar, { batchHoldOf, type RunBarProps } from './RunBar'
import { click } from '../testing/render'
import { clearRing, recent } from '../feedback/consoleRing'

function bar(p: Partial<RunBarProps> = {}): { c: HTMLElement; props: RunBarProps; rerender: (q: Partial<RunBarProps>) => void } {
  const base: RunBarProps = {
    announce: '',
    running: false,
    busy: false,
    batchRunning: false,
    progress: null,
    phase: null,
    startedAt: 0,
    invalid: {},
    refused: [],
    fixes: [],
    onFix: vi.fn(),
    input: '/d/a.mzML',
    out: '/d/a.tags.tsv',
    jobs: 0,
    remaining: 0,
    failedJobs: 0,
    binOk: true,
    canRun: true,
    onRun: vi.fn(),
    onRunBatch: vi.fn(),
    ...p
  }
  const r = render(<RunBar {...base} />)
  return { c: r.container, props: base, rerender: (q) => r.rerender(<RunBar {...base} {...q} />) }
}

const what = (c: HTMLElement): string => c.querySelector('.runbar .what')?.textContent ?? ''
const pct = (c: HTMLElement): string => c.querySelector('.runbar .pct')?.textContent ?? ''

describe('the run bar', () => {
  it('names the phase and, once measured, the time left', () => {
    const run = { running: true, busy: true, startedAt: Date.now() }
    const { c, rerender } = bar(run)
    expect(what(c)).toBe('Starting FASTag')
    rerender({ ...run, phase: 'Reading spectra' })
    expect(what(c)).toBe('Reading spectra')
    expect(pct(c)).toMatch(/^starting…/)
    rerender({ ...run, phase: 'Tagging spectra', progress: { done: 50, total: 200, ratePerSec: null, etaSec: null } })
    expect(what(c)).toBe('Tagging spectra')
    expect(pct(c)).toMatch(/^25 % · 50 of 200 spectra/)
    expect(pct(c)).not.toContain('left')
    rerender({ ...run, phase: 'Tagging spectra', progress: { done: 100, total: 200, ratePerSec: 10, etaSec: 10 } })
    expect(pct(c)).toMatch(/^50 % · 100 of 200 spectra .* · about 0:10 left$/)
  })

  it('a progress without a total is an indeterminate bar with a count', () => {
    const { c } = bar({ running: true, busy: true, startedAt: Date.now(), progress: { done: 7, total: 0, ratePerSec: null, etaSec: null } })
    expect(pct(c)).toMatch(/^7 spectra/)
    expect(c.querySelector('.bar.indeterminate')?.getAttribute('aria-valuetext')).toBe('7 spectra')
  })

  it('holds only the plan row, the reasons Run waits and Run: no tolerance preset, no Reset', () => {
    bar({ plan: <p>the plan</p> })
    expect(screen.getByText('the plan')).toBeDefined()
    expect(screen.queryByRole('button', { name: 'Reset…' })).toBeNull()
    expect(screen.queryByRole('combobox')).toBeNull()
    expect(screen.getByRole('button', { name: 'Run' })).toBeDefined()
  })

  it('behind a batch queue: Run N remaining, and Retry failed only while idle with a failed job', async () => {
    const { props, rerender } = bar({ jobs: 3, remaining: 2, failedJobs: 1 })
    // Files remain: Run is the filled button, Retry failed secondary.
    expect(screen.getByRole('button', { name: 'Run 2 remaining files' }).classList.contains('primary')).toBe(true)
    expect(screen.getByRole('button', { name: 'Retry failed' }).classList.contains('primary')).toBe(false)
    await click(screen.getByRole('button', { name: 'Run 2 remaining files' }))
    expect(props.onRunBatch).toHaveBeenCalledWith()
    await click(screen.getByRole('button', { name: 'Retry failed' }))
    expect(props.onRunBatch).toHaveBeenCalledWith('failed')
    rerender({ jobs: 3, remaining: 2, failedJobs: 1, busy: true, batchRunning: true, running: true })
    expect(screen.queryByRole('button', { name: 'Retry failed' })).toBeNull()
    expect(screen.getByRole('button', { name: 'Running batch…' }).getAttribute('aria-disabled')).toBe('true')
  })

  it('after a batch with only failed files left, Retry failed is the one filled button; no Run 0', async () => {
    const { props, rerender } = bar({ jobs: 3, remaining: 0, failedJobs: 2 })
    const retry = screen.getByRole('button', { name: 'Retry failed' })
    expect(retry.classList.contains('primary')).toBe(true)
    expect(screen.queryByRole('button', { name: /^Run \d+ remaining/ })).toBeNull()
    expect(document.querySelectorAll('.runbar button.primary')).toHaveLength(1)
    await click(retry)
    expect(props.onRunBatch).toHaveBeenCalledWith('failed')
    // Nothing failed and nothing left: a held All files run, which says so.
    rerender({ jobs: 3, remaining: 0, failedJobs: 0 })
    expect(screen.queryByRole('button', { name: 'Retry failed' })).toBeNull()
    const done = screen.getByRole('button', { name: 'All files run' })
    expect(done.getAttribute('aria-disabled')).toBe('true')
    expect(done.getAttribute('title')).toBe('Every file in the queue has run: add files to run more.')
  })

  // D. Tabb, 2026-12-16: a click on Run is never ignored silently; the
  // batch's Run and Retry failed neither (review of PR 384).
  it("a held batch Run or Retry failed takes the click: its tooltip, the line and the log say why, nothing starts", async () => {
    const held = 'Run waits for the checks of the batch files: fix them, or choose Run anyway beside each red flag in Inputs.'
    const { props, rerender } = bar({ jobs: 3, remaining: 2, failedJobs: 1, batchHeld: held })
    const run = screen.getByRole('button', { name: 'Run 2 remaining files' })
    const retry = screen.getByRole('button', { name: 'Retry failed' })
    for (const b of [run, retry]) expect(b.hasAttribute('disabled')).toBe(false)
    expect(run.getAttribute('aria-disabled')).toBe('true')
    expect(run.getAttribute('title')).toBe(held)
    expect(run.getAttribute('aria-describedby')).toBe('batch-held')
    // Retry failed is free: the checks of its files hold nothing.
    expect(retry.getAttribute('aria-disabled')).toBeNull()
    clearRing()
    await click(run)
    expect(props.onRunBatch).not.toHaveBeenCalled()
    expect(document.activeElement?.id).toBe('batch-held')
    expect(recent().map((e) => e.text)).toEqual([`Run (batch) click did nothing: ${held}`])

    // Only Retry failed held: the line names it, as Run is free.
    rerender({ jobs: 3, remaining: 2, failedJobs: 1, batchHeld: null, retryHeld: held })
    expect(document.getElementById('batch-held')!.textContent).toContain('Retry failed waits for the checks of the batch files')
    expect(screen.getByRole('button', { name: 'Run 2 remaining files' }).getAttribute('aria-disabled')).toBeNull()
    clearRing()
    await click(screen.getByRole('button', { name: 'Retry failed' }))
    expect(props.onRunBatch).not.toHaveBeenCalled()
    expect(recent().map((e) => e.text)).toEqual([`Retry failed click did nothing: ${held}`])

    // A refused value: the preflight says it, and takes the focus.
    rerender({ jobs: 3, remaining: 2, failedJobs: 0, invalid: { tol: 'below 0' } })
    const b = screen.getByRole('button', { name: 'Run 2 remaining files' })
    expect(b.getAttribute('title')).toBe('1 value to fix before running.')
    clearRing()
    await click(b)
    expect(document.activeElement?.id).toBe('run-preflight')
    expect(recent()).toHaveLength(1)

    // What only App knows (a History Re-run being checked): its own line.
    rerender({ jobs: 3, remaining: 2, failedJobs: 0, holdNote: 'A History Re-run is being checked; Run waits for it.' })
    expect(document.getElementById('run-hold')!.textContent).toBe('A History Re-run is being checked; Run waits for it.')
    expect(screen.getByRole('button', { name: 'Run 2 remaining files' }).getAttribute('aria-describedby')).toBe('run-hold')
    expect(props.onRunBatch).not.toHaveBeenCalled()
  })

  it('batchHoldOf: the order of the batch holds, and none when it starts', () => {
    const p = { running: false, batchRunning: false, holdNote: null, binOk: true, invalid: {}, refused: [], remaining: 2, held: null }
    expect(batchHoldOf(p)).toBeNull()
    expect(batchHoldOf({ ...p, remaining: 0 }, 'failed')).toBeNull()
    expect(batchHoldOf({ ...p, remaining: 0 })?.kind).toBe('done')
    expect(batchHoldOf({ ...p, held: 'x' })).toEqual({ text: 'x', kind: 'checks' })
    expect(batchHoldOf({ ...p, held: 'x', binOk: false })?.kind).toBe('note')
    expect(batchHoldOf({ ...p, held: 'x', refused: [{ params: ['in_file'], note: 'Not found: /d/a.mzML.' }] })).toEqual({ text: 'Not found: /d/a.mzML.', kind: 'fix' })
    expect(batchHoldOf({ ...p, held: 'x', holdNote: 'n', invalid: { a: 'b' } })).toEqual({ text: 'n', kind: 'note' })
    expect(batchHoldOf({ ...p, held: 'x', holdNote: 'n', batchRunning: true })?.kind).toBe('busy')
  })

  // Cancel has one home, the run status pill in the app bar
  // (shell/TopBar.tsx, shell.app.test.tsx); the run bar keeps the progress.
  it('while busy, the bar has no Cancel of its own and Running… is not filled', () => {
    bar({ running: true, busy: true, startedAt: Date.now() })
    expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull()
    expect(screen.getByRole('button', { name: 'Running…' }).classList.contains('primary')).toBe(false)
    expect(document.querySelectorAll('.runbar button.primary, .runbar button.danger')).toHaveLength(0)
  })

  it('Run held by checks: a block never offers Run anyway; off Inputs, Review input checks goes there', async () => {
    const onReviewChecks = vi.fn()
    const { rerender } = bar({ inspectorHeld: true, canRun: false, step: 3, onReviewChecks })
    const held = (): string => document.getElementById('run-held')?.textContent ?? ''
    expect(held()).toMatch(/^Run waits for the checks before the run: fix them, or choose Run anyway beside each red flag in Inputs\./)
    await click(screen.getByRole('button', { name: 'Review input checks' }))
    expect(onReviewChecks).toHaveBeenCalledTimes(1)
    rerender({ inspectorHeld: true, canRun: false, step: 4, onReviewChecks, inspectorBlocks: 1 })
    expect(held()).toMatch(/^Run waits for the checks before the run: an input check blocks the run/)
    expect(held()).not.toContain('Run anyway')
    expect(screen.getByRole('button', { name: 'Review input checks' })).toBeDefined()
    // On Inputs the checks are on screen: no link.
    rerender({ inspectorHeld: true, canRun: false, step: 2, onReviewChecks })
    expect(screen.queryByRole('button', { name: 'Review input checks' })).toBeNull()
  })

  it('while busy or between batch jobs: no Cancel and no Reset…, the progress stays', () => {
    const { rerender } = bar({ running: true, busy: true, startedAt: Date.now(), phase: 'Tagging spectra' })
    expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull()
    expect(what(document.body)).toMatch(/Tagging spectra/)
    rerender({ running: false, busy: true, batchRunning: true, jobs: 2, remaining: 1 })
    expect(screen.queryByRole('button', { name: 'Cancel' })).toBeNull()
    expect(screen.queryByRole('button', { name: 'Reset…' })).toBeNull()
  })

  it('a value to fix blocks Run and says why', () => {
    const { c } = bar({ invalid: { tag_length: 'below 1' }, canRun: false })
    expect(c.querySelector('.preflight .warn')?.textContent).toMatch(/^1 value to fix before running: .+ \(below 1\)\.$/)
    expect(screen.getByRole('button', { name: 'Run' }).getAttribute('aria-disabled') === 'true').toBe(true)
  })

  // D. Tabb, 2026-12-16: a held Run takes the click, never runs, and says why.
  it('a held Run is aria-disabled, names its reason and moves focus to it on a click', async () => {
    const onRun = vi.fn()
    const { c, rerender } = bar({ canRun: false, holdNote: 'Waiting for the FASTag program to answer…', onRun })
    const run = screen.getByRole('button', { name: 'Run' })
    expect(run.hasAttribute('disabled')).toBe(false)
    expect(run.getAttribute('aria-disabled')).toBe('true')
    expect(run.getAttribute('title')).toBe('Waiting for the FASTag program to answer…')
    expect(run.getAttribute('aria-describedby')).toBe('run-hold')
    await click(run)
    expect(onRun).not.toHaveBeenCalled()
    expect(document.activeElement).toBe(c.querySelector('#run-hold'))
    // A value to fix is said first, in the preflight.
    rerender({ canRun: false, holdNote: null, invalid: { tag_length: 'below 1' }, onRun })
    expect(run.getAttribute('title')).toBe('1 value to fix before running.')
    await click(run)
    expect(document.activeElement).toBe(c.querySelector('#run-preflight'))
    rerender({ canRun: true, holdNote: null, onRun })
    expect(run.hasAttribute('aria-disabled')).toBe(false)
    await click(run)
    expect(onRun).toHaveBeenCalledTimes(1)
  })

  it('the announcement is always in the page', () => {
    bar({ announce: 'Run started on a.mzML.' })
    expect(screen.getByRole('status').textContent).toBe('Run started on a.mzML.')
  })
})
