// The questions of the window (moved from App.tsx, P2a PR s): the close
// guard's "Cancel run and quit" or "Keep running", the overwrite question
// asked before a run, never after, and Cancel's question (1.16.5 UI test
// M12) for a run that has gone a while or a batch.

import { useRef, type JSX } from 'react'
import { useModal } from './useModal'
import type { OverwriteAsk } from '../run/runReducer'
import { baseName } from '../digestReport'
import { duration, IN_PLACE_NOTE } from '../app/format'

export interface CloseQuestionProps {
  // What was asked: closing the window or quitting.
  what: 'close' | 'quit'
  // A batch is queued or running.
  batch: boolean
  batchRunning: boolean
  // true: cancel the run and quit; false: keep running.
  onAnswer(quit: boolean): void
  // The CLI writes in place (older than 1.16.6): no promise about earlier results.
  inPlace?: boolean
}

/// The backend's close guard: closing or quitting would kill the run.
export function CloseQuestion({ what, batch, batchRunning, onAnswer, inPlace }: CloseQuestionProps): JSX.Element {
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
            {inPlace ? `. ${IN_PLACE_NOTE}` : '; it keeps none of the files it has written so far, and earlier results are unchanged.'}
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

/// Outputs that already exist: asked before the run, never after.
export function OverwriteQuestion({ ask, onAnswer, inPlace }: { ask: OverwriteAsk; onAnswer(overwrite: boolean): void; inPlace?: boolean }): JSX.Element {
  // Escape does not run: the safe answer.
  const box = useRef<HTMLDivElement>(null)
  const onKeyDown = useModal(box, () => onAnswer(false))
  const warnings = ask.warnings ?? []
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
          aria-describedby={ask.files.length === 0 ? 'overwrite-ask-w' : warnings.length ? 'overwrite-ask-w overwrite-ask-p' : 'overwrite-ask-p'}
        >
          <h2 id="overwrite-ask-h">
            {ask.files.length === 0
              ? (warnings[0]?.title ?? 'Start the run?')
              : ask.files.length === 1 ? 'An output already exists' : `${ask.files.length} outputs already exist`}
          </h2>
          {/* A History Re-run's capability warnings (#182), as Setup shows them before Run. */}
          {warnings.length > 0 && (
            <div id="overwrite-ask-w" className="overwrite-warnings">
              {warnings.map((w, i) => (
                <p key={w.title} className="warn">
                  {ask.files.length > 0 || i > 0 ? <strong>{w.title}. </strong> : null}
                  {w.detail}
                </p>
              ))}
            </div>
          )}
          {ask.files.length === 0 ? null : inPlace ? (
            <p id="overwrite-ask-p">
              The run writes over {ask.files.length === 1 ? 'this file' : 'these files'} as it goes. {IN_PLACE_NOTE}
            </p>
          ) : (
            <p id="overwrite-ask-p">
              The run replaces {ask.files.length === 1 ? 'this file' : 'these files'} once it has finished. Until then{' '}
              {ask.files.length === 1 ? 'it is' : 'they are'} kept; if the run is cancelled or fails,{' '}
              {ask.files.length === 1 ? 'it stays' : 'they stay'} as {ask.files.length === 1 ? 'it was' : 'they were'}.
            </p>
          )}
          {ask.files.length > 0 && <ul className="overwrite-list">
            {ask.files.slice(0, 12).map((f) => (
              <li key={f}>
                <code>{f}</code>
              </li>
            ))}
            {ask.files.length > 12 && <li>and {ask.files.length - 12} more</li>}
          </ul>}
          <div className="row actions">
            <button
              className="danger"
              onClick={() => {
                onAnswer(true)
              }}
            >
              {ask.files.length > 0 ? 'Overwrite and run' : 'Run anyway'}
            </button>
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
  // The CLI writes in place (older than 1.16.6): no promise about earlier results.
  inPlace?: boolean
}

/// Cancel, always asked first (stop after this file in a batch, or now).
/// Escape keeps running: the safe answer.
export function CancelQuestion(p: CancelQuestionProps): JSX.Element {
  const box = useRef<HTMLDivElement>(null)
  const onKeyDown = useModal(box, p.onKeep)
  const name = p.input ? baseName(p.input) : 'the run'
  const where = `${p.pct != null ? `at ${p.pct} %` : 'running'} after ${duration(p.ms)}`
  const kept = p.inPlace ? IN_PLACE_NOTE : 'It keeps none of the files it has written so far; earlier results are unchanged.'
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
