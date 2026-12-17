// The run bar: the action bar of Setup steps 2-4 and of Batch (moved from
// App.tsx, P1 PR c; doc/GUI-WORKFLOWS.md 3, doc/GUI-SETUP-WIZARD.md 1): at
// the left what is missing and the plan line with Copy command line and
// Export INI…; at the right ‹ Back, Run, and the step's Next. One button is
// filled: Next while the wizard has a next step, else Run.

import { useEffect, useState, type JSX, type ReactNode } from 'react'
import type { Progress } from '../runJob'
import { humanName, type Conflict } from '../paramLayout'
import type { ParamValue } from '../ParamField'
import { IconError } from '../icons'
import type { SpeciesFix } from '../setup/presets'
import { isMac, keyText } from '../setup/shortcuts'
import { duration } from '../app/format'
import { deadClick } from '../feedback/consoleRing'

/// The wizard's part of the action bar (Setup).
export interface ActionNav {
  /// At the left: "Still missing: …", or what is chosen.
  status?: ReactNode
  back?(): void
  /// The step's filled button (Next: …); Run is then secondary.
  next?: { label: string; onClick(): void }
}

/// The action bar of Setup while the Batch view holds the queue: Back, Next
/// and, in Run's slot, the queue's run (App.tsx).
/// What blocks the queue (Preflight) shows above, the plan beside the
/// status, as in the run bar.
export function NavBar({ nav, run, preflight, plan }: { nav: ActionNav; run?: ReactNode; preflight?: ReactNode; plan?: ReactNode }): JSX.Element {
  return (
    <div className="actionbar">
      <div className="actionbar-col page-col">
        {preflight}
        <div className="actionbar-row">
          <div className="actionbar-lead">
            {nav.status}
            {plan}
          </div>
          <div className="actionbar-nav">
            <NavButtons nav={nav} run={run} />
          </div>
        </div>
      </div>
    </div>
  )
}

function NavButtons({ nav, run }: { nav: ActionNav; run?: ReactNode }): JSX.Element {
  return (
    <>
      {nav.back && (
        <button type="button" className="ghost back" onClick={nav.back}>
          ‹ Back
        </button>
      )}
      {run}
      {nav.next && (
        <button type="button" className="primary next" onClick={nav.next.onClick}>
          {nav.next.label}
        </button>
      )}
    </>
  )
}

/// What blocks a run, and the way to each fix (Go to Inputs, Go to
/// Settings, one-click fixes): the run bar's, and the Setup footer's beside
/// the queue's Run while the Batch view holds the queue (App.tsx).
export function Preflight({
  invalid,
  refused,
  fixes,
  onFix,
  goTo,
  id
}: {
  invalid: Record<string, string>
  refused: Conflict[]
  fixes: SpeciesFix[]
  onFix(values: Record<string, ParamValue>): void
  goTo?(c: Conflict): { label: string; go(): void } | null
  id?: string
}): JSX.Element {
  const nInvalid = Object.keys(invalid).length
  return (
        <div className="preflight" role="status" id={id}>
          {nInvalid > 0 && (
            <p className="warn">
              <IconError />
              <span>
                {nInvalid} {nInvalid === 1 ? 'value' : 'values'} to fix before running:{' '}
                {Object.entries(invalid).map(([n, why]) => `${humanName(n)} (${why})`).join('; ')}.
              </span>
            </p>
          )}
          {refused.map((c) => {
            const to = goTo?.(c)
            const link = to ? (
              <>
                {' '}
                <button type="button" className="link small" onClick={to.go}>
                  {to.label}
                </button>
              </>
            ) : null
            return (
            <div key={c.params.join(',') + c.note}>
              {c.neutral ? (
                <p className="hint">
                  <span>{c.note}</span>
                  {link}
                </p>
              ) : (
                <p className="warn">
                  <IconError />
                  <span>{c.note}</span>
                  {link}
                </p>
              )}
              {c.fix && (
                <div className="row fixes">
                  <button type="button" className="small" onClick={() => onFix(c.fix!.values)}>
                    {c.fix.label}
                  </button>
                  {c.alt && (
                    <button type="button" className="secondary small" onClick={() => onFix(c.alt!.values)}>
                      {c.alt.label}
                    </button>
                  )}
                </div>
              )}
              {/* The species reach conflict: one-click fixes. */}
              {c.params.includes('species_out') && c.params.includes('extension') && fixes.length > 0 && (
                <div className="row fixes">
                  {fixes.map((f, i) => (
                    <button
                      key={f.label}
                      type="button"
                      className={i === 0 ? 'small' : 'secondary small'}
                      onClick={() => onFix(f.values)}
                      title={f.note}
                    >
                      {f.label}
                      {f.note ? ` (${f.note})` : ''}
                    </button>
                  ))}
                </div>
              )}
            </div>
            )
          })}
        </div>
  )
}

export interface RunBarProps {
  // What a screen reader hears of a run.
  announce: string
  // The app keeps the live region in its top bar, which is always shown
  // (the run bar sits in one view of four).
  announceElsewhere?: boolean
  running: boolean
  busy: boolean
  batchRunning: boolean
  progress: Progress | null
  phase: string | null
  // When the run in flight started (ms since the epoch).
  startedAt: number
  // Values the CLI would refuse, and combinations it refuses (rc 6).
  invalid: Record<string, string>
  refused: Conflict[]
  // One-click fixes of the species reach conflict.
  fixes: SpeciesFix[]
  onFix(values: Record<string, ParamValue>): void
  /// The Setup step that fixes a refusal (Go to Inputs, Go to Settings).
  goTo?(c: Conflict): { label: string; go(): void } | null
  input: string
  out: string
  // Batch input mode: the queue is the input, never the single file.
  batchMode?: boolean
  // The number of queued batch jobs, those not run yet and the failed ones.
  jobs: number
  remaining: number
  failedJobs: number
  binOk: boolean
  canRun: boolean
  // Run waits for the inspector: a block, or a red flag not yet answered.
  inspectorHeld?: boolean
  // ... because the checks are not known yet (--helphelp or the probe runs).
  inspectorChecking?: boolean
  // ... of which this many are blocks, which no Run anyway overrides.
  inspectorBlocks?: number
  /// The Setup step shown (the checks and their Run anyway are on step 2).
  step?: number
  /// Show the checks: Inputs, focus on the first held check.
  onReviewChecks?(): void
  onRun(): void
  onRunBatch(only?: 'failed'): void
  /// The plan row (setup/PlanFooter.tsx): what a run does, Copy command
  /// line and Export INI…; shown while no run goes.
  plan?: ReactNode
  /// Setup: the still-missing status, Back and Next.
  nav?: ActionNav
  /// What Run does when it is not the workflow's whole run: " (tags only)"
  /// for a Mass-shift survey with None as its database (C1).
  runSuffix?: string
  /// What holds Run that only App knows (the FASTag program, a History
  /// Re-run being checked), or null.
  holdNote?: string | null
  /// The batch's Run waits for the checks of its files (M1): why, or null.
  batchHeld?: string | null
  /// Retry failed waits for the checks of the failed files (round 4).
  retryHeld?: string | null
  /// The instrument preset a batch runs at, beside its Run, and the way to
  /// change it (Setup › Inputs).
  batchInstrument?: { text: string; change(): void } | null
}

const HELD_CHECKING = 'Checking the input with FASTag… Run waits for the checks before the run.'
const HELD_BLOCK = 'Run waits for the checks before the run: an input check blocks the run; fix the file or settings it names.'
const HELD_FLAG = 'Run waits for the checks before the run: fix them, or choose Run anyway beside each red flag in Inputs.'

/// What holds a Run: the reason, and which kind (the line that says it).
/// done: a batch whose files have all run (its button says so).
export interface RunHold {
  text: string
  kind: 'busy' | 'note' | 'fix' | 'missing' | 'out' | 'checks' | 'done'
}

const HELD_BUSY = 'FASTag is running; Run is free again when the run ends.'
const fixText = (n: number): string => `${n} ${n === 1 ? 'value' : 'values'} to fix before running.`

/// Why the single Run does nothing now, or null when it runs (D. Tabb,
/// 2026-12-16: a click on Run is never ignored silently). App asks it for
/// the Run shortcut and the menu too.
export function runHoldOf(
  p: Pick<RunBarProps, 'canRun' | 'running' | 'batchRunning' | 'holdNote' | 'binOk' | 'invalid' | 'refused' | 'batchMode' | 'input' | 'out' | 'inspectorHeld' | 'inspectorChecking' | 'inspectorBlocks'>
): RunHold | null {
  if (p.canRun) return null
  if (p.running || p.batchRunning) return { text: HELD_BUSY, kind: 'busy' }
  if (p.holdNote) return { text: p.holdNote, kind: 'note' }
  const n = Object.keys(p.invalid).length
  if (n > 0) return { text: fixText(n), kind: 'fix' }
  // A FASTag program of another version is a refusal (App.tsx versionNote).
  if (p.refused.length) return { text: p.refused[0].note, kind: 'fix' }
  if (!p.binOk) return { text: 'The FASTag program cannot start.', kind: 'note' }
  if (p.batchMode) return { text: 'Add files or a folder to run.', kind: 'missing' }
  if (!p.input) return { text: 'Choose an input file to run.', kind: 'missing' }
  if (!p.out) return { text: 'Choose a run name in Outputs before running.', kind: 'out' }
  if (p.inspectorHeld) return { text: p.inspectorChecking ? HELD_CHECKING : (p.inspectorBlocks ?? 0) > 0 ? HELD_BLOCK : HELD_FLAG, kind: 'checks' }
  return { text: 'Run is not ready yet.', kind: 'note' }
}

/// Why the batch's Run (@p only unset) or its Retry failed (@p only
/// 'failed') does nothing now, or null when it starts: as runHoldOf, with
/// the batch checks of the pass's files (@p p.held). App asks it for the
/// Run shortcut and the menu, and for the Setup footer's queue buttons.
export function batchHoldOf(
  p: Pick<RunBarProps, 'running' | 'batchRunning' | 'holdNote' | 'binOk' | 'invalid' | 'refused' | 'remaining'> & { held?: string | null },
  only?: 'failed'
): RunHold | null {
  if (p.running || p.batchRunning) return { text: HELD_BUSY, kind: 'busy' }
  if (p.holdNote) return { text: p.holdNote, kind: 'note' }
  const n = Object.keys(p.invalid).length
  if (n > 0) return { text: fixText(n), kind: 'fix' }
  if (p.refused.length) return { text: p.refused[0].note, kind: 'fix' }
  if (!p.binOk) return { text: 'The FASTag program cannot start.', kind: 'note' }
  if (!only && p.remaining === 0) return { text: 'Every file in the queue has run: add files to run more.', kind: 'done' }
  if (p.held) return { text: p.held, kind: 'checks' }
  return null
}

/// A click on a held Run (@p what names it in the log): logged with its
/// reason for a feedback report, and focus moves to the line that says why
/// (@p at, a selector), when it is shown.
export function heldClick(what: string, hold: RunHold, at: string | null): void {
  deadClick(what, hold.text)
  const el = at ? document.querySelector<HTMLElement>(at) : null
  if (!el) return
  if (!el.hasAttribute('tabindex')) el.tabIndex = -1
  el.focus()
}

export default function RunBar(p: RunBarProps): JSX.Element {
  const { running, busy, progress, invalid, refused, fixes, jobs, remaining } = p
  // Re-renders the run bar once a second, so the elapsed time runs on between
  // progress events (loading spectra and building the index print none).
  const [, setTick] = useState(0)
  useEffect(() => {
    if (!running) return
    const t = setInterval(() => setTick((n) => n + 1), 1000)
    return () => clearInterval(t)
  }, [running])

  const nav = p.nav ?? {}
  const nInvalid = Object.keys(invalid).length
  const blocked = nInvalid > 0 || refused.length > 0
  const single = jobs === 0 && !p.batchMode
  const held = !busy && !blocked && single && !!p.input && !!p.inspectorHeld
  // After a batch whose failed jobs are all that is left, Retry failed is
  // the one action: it takes the filled slot, and no inert Run 0 is shown.
  const retryOnly = !busy && remaining === 0 && p.failedJobs > 0
  // Why each Run does nothing, and the line that says it: its own line,
  // the wizard's "Still missing", or #run-hold (a run going: its progress;
  // a batch run: the button's own label).
  const hold = jobs === 0 ? runHoldOf(p) : null
  const queueHold = jobs > 0 && !retryOnly ? batchHoldOf({ ...p, held: p.batchHeld }) : null
  const retryHold = jobs > 0 && !busy && p.failedJobs > 0 ? batchHoldOf({ ...p, held: p.retryHeld }, 'failed') : null
  const lineOf = (h: RunHold | null): string | null =>
    !h
      ? null
      : {
          busy: null,
          done: null,
          note: '#run-hold',
          fix: '#run-preflight',
          missing: nav.status ? '.runbar .still-missing' : '#run-hold',
          out: '#run-output-required',
          checks: jobs > 0 ? '#batch-held' : '#run-held'
        }[h.kind]
  const holdAt = lineOf(hold)
  const noteHold = [hold, queueHold, retryHold].find((h) => lineOf(h) === '#run-hold') ?? null
  // A held Run takes the click (aria-disabled, not disabled): it says why in
  // the log a feedback report carries, and moves focus to the reason (the
  // held check itself on Inputs). The batch's Run and Retry failed too.
  function clickRun(): void {
    if (!hold) return p.onRun()
    if (hold.kind === 'checks' && !p.inspectorChecking && p.onReviewChecks) {
      deadClick('Run', hold.text)
      return p.onReviewChecks()
    }
    heldClick('Run', hold, holdAt)
  }
  const clickBatch = (only?: 'failed'): void => {
    const h = only ? retryHold : queueHold
    if (h) heldClick(only ? 'Retry failed' : 'Run (batch)', h, lineOf(h))
    else if (only) p.onRunBatch(only)
    else p.onRunBatch()
  }
  // The line under the batch's buttons: what holds the Run by the checks,
  // else what holds Retry failed (named so, as Run is free).
  const batchLine =
    remaining > 0 ? (p.batchHeld ?? (p.failedJobs > 0 && p.retryHeld ? p.retryHeld.replace(/^Run waits/, 'Retry failed waits') : null)) : p.retryHeld
  const describedBy = (h: RunHold | null): string | undefined => {
    const at = lineOf(h)
    return at?.startsWith('#') ? at.slice(1) : undefined
  }

  const pct = progress && progress.total > 0 ? Math.round((progress.done / progress.total) * 100) : null
  const elapsed = running && p.startedAt ? ` · ${duration(Date.now() - p.startedAt)} elapsed` : ''
  // The time left at the run's weighted rate (progress.rs), once measured.
  const eta = running && progress?.etaSec != null ? ` · about ${duration(progress.etaSec * 1000)} left` : ''

  // Run is the filled button unless the wizard offers a next step, or a run
  // goes (an inert Running… is not the screen's action; the pill's Cancel
  // is).
  const runClass = nav.next || busy ? 'run-btn' : 'primary run-btn'
  const runButtons =
    jobs > 0 ? (
      retryOnly ? (
        <button className={runClass} onClick={() => clickBatch('failed')} aria-disabled={retryHold ? true : undefined} title={retryHold?.text} aria-describedby={describedBy(retryHold)}>
          Retry failed
        </button>
      ) : (
        <>
          {!busy && p.failedJobs > 0 && (
            <button className="secondary" onClick={() => clickBatch('failed')} aria-disabled={retryHold ? true : undefined} title={retryHold?.text} aria-describedby={describedBy(retryHold)}>
              Retry failed
            </button>
          )}
          <button
            className={runClass}
            onClick={() => clickBatch()}
            aria-disabled={queueHold ? true : undefined}
            title={queueHold?.text}
            aria-describedby={describedBy(queueHold)}
          >
            {p.batchRunning
              ? 'Running batch…'
              : remaining === 0
                ? 'All files run'
                : `Run ${remaining}${remaining < jobs ? ' remaining' : ''} ${remaining === 1 ? 'file' : 'files'}${p.runSuffix ?? ''}`}
          </button>
        </>
      )
    ) : (
      <button
        className={runClass}
        onClick={clickRun}
        aria-disabled={hold ? true : undefined}
        data-run=""
        aria-describedby={[...new Set([held ? 'run-held' : '', single && p.input && !p.out ? 'run-output-required' : '', holdAt?.startsWith('#') ? holdAt.slice(1) : ''])].filter(Boolean).join(' ') || undefined}
        aria-keyshortcuts={isMac() ? 'Meta+Enter' : 'Control+Enter'}
        title={hold?.text ?? `Run (${keyText(isMac() ? '⏎' : 'Enter')})`}
      >
        {running ? 'Running…' : `Run${p.runSuffix ?? ''}`}
      </button>
    )

  return (
    <div className="runbar actionbar">
      <div className="actionbar-col page-col">
      {/* Always in the page, so its changes are announced. */}
      {!p.announceElsewhere && (
        <p className="sr-only" role="status">
          {p.announce}
        </p>
      )}
      {running && (
        <div className="progress">
          <div className="progress-text">
            <span className="what">{p.phase ?? 'Starting FASTag'}</span>
            <span className="pct">
              {pct != null && progress
                ? `${pct} % · ${progress.done.toLocaleString('en-US')} of ${progress.total.toLocaleString('en-US')} spectra${elapsed}${eta}`
                : progress
                  ? `${progress.done.toLocaleString('en-US')} spectra${elapsed}`
                  : `starting…${elapsed}`}
            </span>
          </div>
          {pct != null && progress ? (
            <div
              className="bar"
              role="progressbar"
              aria-label="Run progress"
              aria-valuemin={0}
              aria-valuemax={progress.total}
              aria-valuenow={progress.done}
              aria-valuetext={`${progress.done.toLocaleString('en-US')} of ${progress.total.toLocaleString('en-US')} spectra`}
            >
              <div className="fill" style={{ width: `${pct}%` }} />
            </div>
          ) : (
            <div
              className="bar indeterminate"
              role="progressbar"
              aria-label="Run progress"
              aria-valuetext={progress ? `${progress.done.toLocaleString('en-US')} spectra` : 'starting'}
            >
              <div className="fill" />
            </div>
          )}
        </div>
      )}

      {!busy && blocked && <Preflight id="run-preflight" invalid={invalid} refused={refused} fixes={fixes} onFix={p.onFix} goTo={p.goTo} />}
      {/* What holds Run without a line of its own. What is missing shows
          once, at the left of the bar (Setup); the Batch view has no
          wizard, so it says it here. */}
      {noteHold && (
        <p className="hint" id="run-hold">
          {noteHold.text}
        </p>
      )}
      {!busy && single && !!p.input && !p.out && <p className="warn" id="run-output-required">Choose a run name in Outputs before running.</p>}
      {!busy && jobs > 0 && !!batchLine && (
        <p className="warn" id="batch-held">
          <IconError />
          <span>{batchLine}</span>
          {p.onReviewChecks && (
            <>
              {' '}
              <button type="button" className="link small" onClick={p.onReviewChecks}>
                Review input checks
              </button>
            </>
          )}
        </p>
      )}
            {/* No live region of its own: the checks' summary (InspectorPanel) is
          announced; Run's aria-describedby names this line. */}
      {held && p.inspectorChecking && (
        <p className="hint" id="run-held">
          {HELD_CHECKING}
        </p>
      )}
      {held && !p.inspectorChecking && (
        <p className="warn" id="run-held">
          <IconError />
          <span>
            {(p.inspectorBlocks ?? 0) > 0 ? HELD_BLOCK : HELD_FLAG}
          </span>
          {/* The checks are on Inputs: a way there from Settings and Outputs. */}
          {p.onReviewChecks && p.step !== 2 && (
            <>
              {' '}
              <button type="button" className="link small" onClick={p.onReviewChecks}>
                Review input checks
              </button>
            </>
          )}
        </p>
      )}

      {/* Two groups: what is missing and the plan at the left, the buttons
          at the right. When both no longer fit in one row, the left group
          takes its own row above, so the buttons never move or overlap. */}
      <div className="row actions actionbar-row">
        <div className="actionbar-lead">
          {!busy && nav.status}
          {!busy && p.plan}
          {!busy && p.batchInstrument && (
            <span className="batch-instrument">
              Files run at <strong>{p.batchInstrument.text}</strong>{' '}
              <button type="button" className="link small" onClick={p.batchInstrument.change}>
                Change
              </button>
            </span>
          )}
        </div>
        <div className="actionbar-nav">
        {/* No Cancel here: the run status pill in the app bar holds the
            run's one Cancel on every view. */}
        <NavButtons nav={busy ? {} : nav} run={runButtons} />
        </div>
      </div>
      </div>
    </div>
  )
}
