// The questions of the window (moved from App.tsx, P2a PR s): the close
// guard's "Cancel run and quit" or "Keep running", the overwrite question
// asked before a run, never after, and Cancel's question (1.16.5 UI test
// M12) for a run that has gone a while or a batch.

import { useRef, type JSX } from 'react'
import { useModal } from './useModal'
import type { EarlierRun, OverwriteAsk } from '../run/runReducer'
import { baseName } from '../digestReport'
import { duration } from '../app/format'
import { taskById } from '../setup/tasks'

/// Which run wrote the files: "Written on 16/12/2026, 14:03 by the run of
/// run01.mzML (Characterize a run): run01.tags.tsv. Its 4 other files stay,
/// but no longer match the new run's files." (D. Tabb, 2026-12-16).
function earlierText(e: EarlierRun): string {
  const what = e.workflow ? ` (${taskById(e.workflow)?.label ?? e.workflow})` : ''
  const when = new Date(e.at).toLocaleString([], { dateStyle: 'short', timeStyle: 'short' })
  const others =
    e.others > 0
      ? ` Its ${e.others === 1 ? 'other file stays' : `${e.others} other files stay`}, but no longer ${e.others === 1 ? 'matches' : 'match'} the new run's files.`
      : ''
  return `Written on ${when} by the run of ${baseName(e.input)}${what}: ${e.files.map(baseName).join(', ')}.${others}`
}

/// The run name of a tags output: /d/run01.mass-shift.tags.tsv -> run01.mass-shift.
const runName = (out: string): string => baseName(out).replace(/\.tags\.tsv$/, '')

export interface CloseQuestionProps {
  // What was asked: closing the window or quitting.
  what: 'close' | 'quit'
  // A batch is queued or running.
  batch: boolean
  batchRunning: boolean
  // true: cancel the run and quit; false: keep running.
  onAnswer(quit: boolean): void
}

/// The backend's close guard: closing or quitting would kill the run.
export function CloseQuestion({ what, batch, batchRunning, onAnswer }: CloseQuestionProps): JSX.Element {
  // Escape keeps running: the safe answer.
  const box = useRef<HTMLDivElement>(null)
  const onKeyDown = useModal(box, () => onAnswer(false))
  return (
      // The backend's close guard: closing or quitting would kill the run.
      <div className="modal-backdrop">
        <div ref={box} onKeyDown={onKeyDown} className="modal" role="alertdialog" aria-modal="true" aria-labelledby="close-ask-h" aria-describedby="close-ask-p">
          <h2 id="close-ask-h">{batch ? 'A batch is running' : 'FASTag is running'}</h2>
          <p id="close-ask-p">
            {what === 'quit' ? 'Quitting' : 'Closing the window'} stops the run
            {batchRunning ? ' and the rest of the batch' : ''}
            ; it keeps none of the files it has written so far, and earlier results are unchanged.
          </p>
          <div className="row actions">
            <button
              className="danger"
              onClick={() => {
                onAnswer(true)
              }}
            >
              Cancel run and quit
            </button>
            <button
              className="secondary"
              autoFocus
              onClick={() => {
                onAnswer(false)
              }}
            >
              Keep running
            </button>
          </div>
        </div>
      </div>
  )
}

/// Outputs that already exist: asked before the run, never after. A History
/// Re-run's red flags and warnings (owner decision 20) are asked in the same
/// question, with or without files to replace.
export function OverwriteQuestion({ ask, onAnswer }: { ask: OverwriteAsk; onAnswer(overwrite: boolean | 'rename'): void }): JSX.Element {
  // Escape does not run: the safe answer.
  const box = useRef<HTMLDivElement>(null)
  const onKeyDown = useModal(box, () => onAnswer(false))
  const asks = ask.asks ?? []
  const files = ask.files.length
  const earlier = ask.earlier ?? []
  const describedBy = [...(asks.length ? ['overwrite-ask-w'] : []), ...(files ? ['overwrite-ask-p'] : []), ...(earlier.length ? ['overwrite-ask-e'] : [])].join(' ')
  return (
      // Outputs that already exist: asked before the run, never after.
      <div className="modal-backdrop">
        <div
          ref={box}
          onKeyDown={onKeyDown}
          className="modal"
          role="alertdialog"
          aria-modal="true"
          aria-labelledby="overwrite-ask-h"
          aria-describedby={describedBy}
        >
          <h2 id="overwrite-ask-h">
            {files === 0
              ? 'Checks before this run'
              : files === 1
                ? 'An output already exists'
                : `${files} outputs already exist`}
          </h2>
          {asks.length > 0 && (
            <div id="overwrite-ask-w" className="overwrite-checks">
              <p>The checks of Setup, on this run&apos;s files and settings as they are now:</p>
              <ul>
                {asks.map((a, i) => (
                  <li key={`${i} ${a.title}`} className={a.level === 'flag' ? 'warn' : undefined}>
                    <strong>
                      {a.level === 'flag' ? 'Red flag' : 'Warning'}: {a.title}.
                    </strong>{' '}
                    {a.detail}
                  </li>
                ))}
              </ul>
            </div>
          )}
          {files > 0 && (
          <p id="overwrite-ask-p">
            The run replaces {ask.files.length === 1 ? 'this file' : 'these files'} once it has finished. Until then{' '}
            {ask.files.length === 1 ? 'it is' : 'they are'} kept; if the run is cancelled or fails,{' '}
            {ask.files.length === 1 ? 'it stays' : 'they stay'} as {ask.files.length === 1 ? 'it was' : 'they were'}.
          </p>
          )}
          {files > 0 && (
            <ul className="overwrite-list">
              {ask.files.slice(0, 12).map((f) => (
                <li key={f}>
                  <code>{f}</code>
                </li>
              ))}
              {ask.files.length > 12 && <li>and {ask.files.length - 12} more</li>}
            </ul>
          )}
          {earlier.length > 0 && (
            <div id="overwrite-ask-e" className="overwrite-earlier">
              {earlier.map((e) => (
                <p key={`${e.at} ${e.files[0]}`}>{earlierText(e)}</p>
              ))}
            </div>
          )}
          <div className="row actions">
            <button
              className="danger"
              onClick={() => {
                onAnswer(true)
              }}
            >
              {files > 0 ? 'Overwrite and run' : 'Run anyway'}
            </button>
            {ask.rename && (
              <button className="secondary" onClick={() => onAnswer('rename')}>
                Run under a new name ({runName(ask.rename)})
              </button>
            )}
            <button
              className="secondary"
              autoFocus
              onClick={() => {
                onAnswer(false)
              }}
            >
              Don't run
            </button>
          </div>
        </div>
      </div>
  )
}

export interface CancelQuestionProps {
  // The file in flight.
  input: string | null
  // Its progress in % (null: not known yet), and how long it has run.
  pct: number | null
  ms: number
  // A batch: the file's place in it, and whether Stop after this file was
  // already chosen.
  batch: { at: number; of: number } | null
  stopAfter: boolean
  onStopNow(): void
  onStopAfter(on: boolean): void
  onKeep(): void
}

/// Cancel, always asked first (stop after this file in a batch, or now).
/// Escape keeps running: the safe answer.
export function CancelQuestion(p: CancelQuestionProps): JSX.Element {
  const box = useRef<HTMLDivElement>(null)
  const onKeyDown = useModal(box, p.onKeep)
  const name = p.input ? baseName(p.input) : 'the run'
  const where = `${p.pct != null ? `at ${p.pct} %` : 'running'} after ${duration(p.ms)}`
  const kept = 'It keeps none of the files it has written so far; earlier results are unchanged.'
  return (
    <div className="modal-backdrop">
      <div ref={box} onKeyDown={onKeyDown} className="modal" role="alertdialog" aria-modal="true" aria-labelledby="cancel-ask-h" aria-describedby="cancel-ask-p">
        <h2 id="cancel-ask-h">{p.batch ? (p.stopAfter ? 'The batch stops after this file' : 'Stop the batch?') : `Stop ${name}?`}</h2>
        {p.batch ? (
          <p id="cancel-ask-p">
            {name} (file {p.batch.at} of {p.batch.of}) is {where}.{' '}
            {p.stopAfter
              ? 'It finishes, then the batch stops; the files not run stay in the queue. Stop now stops it at once.'
              : 'Stop after this file lets it finish and keeps the rest in the queue. Stop now stops it at once.'}{' '}
            {kept}
          </p>
        ) : (
          <p id="cancel-ask-p">
            It is {where}. {kept}
          </p>
        )}
        <div className="row actions">
          <button className="danger" onClick={p.onStopNow}>
            Stop now
          </button>
          {p.batch &&
            (p.stopAfter ? (
              <button className="secondary" onClick={() => p.onStopAfter(false)}>
                Run the whole batch
              </button>
            ) : (
              <button className="secondary" onClick={() => p.onStopAfter(true)}>
                Stop after this file
              </button>
            ))}
          <button className="secondary" autoFocus onClick={p.onKeep}>
            Keep running
          </button>
        </div>
      </div>
    </div>
  )
}
