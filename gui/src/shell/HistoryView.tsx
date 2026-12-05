// The History view (GUI-DESIGN 3 S9, 6.5; the list of P2a PR s, the actions
// of PR h): one row per recorded run, newest first, from the backend's run
// record (history.rs). Each row offers Open (a finished run) and, under
// More (RowMenu), Copy command (the argv the record
// keeps, which is the command line the run was started with), Settings into
// form (with Undo), Re-run (the recorded run again, with the parameters it
// was sent) and Delete record (the record only, never its files; asked
// first, and refused by the backend for a record that alone marks a file
// its run left behind as incomplete); a finished run also Open and Reveal.
// A run that did not finish is marked incomplete and offers neither: its
// outputs were removed, and one its cleanup could not remove opens as
// incomplete wherever it is opened.

import { Fragment, useEffect, useRef, useState, type JSX } from 'react'
import type { ResolvedOutputs, RunRecord } from '../types'
import { baseName } from '../digestReport'
import { PARAM_BY_NAME } from '../paramLayout'
import { dirName, revealLabel, stripExt } from '../app/paths'
import { duration, shellLine } from '../app/format'
import { JobIcon } from '../icons'
import { taskById } from '../setup/tasks'
import './shell-f1.css'
import PageHeader from './PageHeader'
import EmptyState from './EmptyState'
import RowMenu, { type RowMenuItem } from './RowMenu'
import { NotStarted } from '../inspector/preRun'
import { mapRemoved, removedSummary } from '../setup/removedOptions'

/// Why a run failed, in the Batch view's words (m5): FASTag's refusal of
/// raw DIA input exits 11 (inspector/checks.ts refusalOf).
export function failureText(r: Pick<RunRecord, 'status' | 'exitCode'>): string {
  if (r.status !== 'failed' || r.exitCode == null) return ''
  return r.exitCode === 11 ? ' (raw DIA, not tagged; exit 11)' : ` (exit ${r.exitCode})`
}

/// The jobs of one batch pass, newest first as listed: the index of each
/// record's first row in its pass and the pass's size (m5).
export function batchGroups(records: readonly Pick<RunRecord, 'batch'>[]): Map<number, number> {
  const heads = new Map<number, number>()
  for (let i = 0; i < records.length; i++) {
    const b = records[i].batch
    if (!b || (i > 0 && records[i - 1].batch === b)) continue
    let n = 1
    while (i + n < records.length && records[i + n].batch === b) n++
    heads.set(i, n)
  }
  return heads
}

const STATUS: Record<RunRecord['status'], { text: string; icon: 'done' | 'failed' | 'cancelled' }> = {
  ok: { text: 'Finished', icon: 'done' },
  failed: { text: 'Failed', icon: 'failed' },
  cancelled: { text: 'Cancelled', icon: 'cancelled' }
}

/// The tags file of @p r: the -out the CLI was given (absolute for a run the
/// GUI started; a relative one is joined to the run's folder), else its
/// first output.
export function recordOut(r: RunRecord): string | null {
  const i = r.argv.indexOf('-out')
  const p = i > 0 && i + 1 < r.argv.length ? r.argv[i + 1] : (r.outputs[0] ?? null)
  if (!p) return null
  const absolute = p.startsWith('/') || p.startsWith('\\') || /^[A-Za-z]:[\\/]/.test(p)
  if (absolute || !r.cwd) return p
  const sep = r.cwd.includes('\\') && !r.cwd.includes('/') ? '\\' : '/'
  return `${r.cwd.replace(/[\\/]+$/, '')}${sep}${p.replace(/^\.[\\/]/, '')}`
}

// The reports the CLI names from -out when on without a path of their own
// (outputs.rs DERIVED): the switch and the suffix.
const DERIVED: [keyof ResolvedOutputs, string, string][] = [
  ['species_out', 'species', '.species.tsv'],
  ['glyco_out', 'glyco', '.glyco.tsv'],
  ['census_out', 'census', '.census.tsv'],
  ['census_summary_out', 'census', '.census_summary.tsv']
]

// Report options of an older FASTag, no longer in the manifest.
const OLD_OUTPUTS: (keyof ResolvedOutputs)[] = ['alkylation_tags_out']

/// Every output of the recorded run @p r by its option (ResolvedOutputs),
/// its tags at @p out: each output option it was sent, a relative path as
/// the record lists it (else beside the tags), and the reports the CLI
/// derives from -out. A file gone since is named by Results (showResults).
export function recordOutputs(r: RunRecord, out: string): ResolvedOutputs {
  const params = r.params ?? {}
  const o: ResolvedOutputs = { out }
  const absolute = (p: string): boolean => p.startsWith('/') || p.startsWith('\\') || /^[A-Za-z]:[\\/]/.test(p)
  const place = (p: string): string => {
    if (absolute(p)) return p
    const bare = p.replace(/^\.[\\/]/, '')
    return r.outputs.find((x) => x.endsWith(`/${bare}`) || x.endsWith(`\\${bare}`)) ?? `${dirName(out)}${bare}`
  }
  // The path the CLI derives from -out for @p key (auto since 1.21; a switch until 1.20).
  const derived = (key: keyof ResolvedOutputs): string => {
    const suffix = DERIVED.find((d) => d[0] === key)![2]
    return r.outputs.find((x) => x.endsWith(suffix)) ?? `${stripExt(out)}${suffix}`
  }
  for (const [name, spec] of PARAM_BY_NAME) {
    if (spec.type !== 'output-file') continue
    const v = params[name]
    if (typeof v !== 'string' || !v.trim()) continue
    const auto = v.trim() === 'auto' && DERIVED.some((d) => d[0] === name)
    ;(o as unknown as Record<string, string>)[name] = auto ? derived(name as keyof ResolvedOutputs) : place(v.trim())
  }
  // An option 1.21 removed: a run of an older FASTag still opens its report.
  for (const name of OLD_OUTPUTS) {
    const v = params[name]
    if (typeof v === 'string' && v.trim()) o[name] = place(v.trim())
  }
  // Either census path turns the census on and the CLI derives the other (1.21).
  const census = !!o.census_out || !!o.census_summary_out
  for (const [key, on] of DERIVED) {
    if ((params[on] !== true && !(on === 'census' && census)) || o[key]) continue
    o[key] = derived(key)
  }
  return o
}

// What the note under the heading says after an action. Clipboard feedback
// is kept apart (Copied), so a Copy command never drops the Undo of an
// earlier Settings into form.
// removed: what became of the removed options of a run of an older FASTag
// (removedOptions.ts), one line; '' for none.
type Note =
  | { kind: 'settings'; input: string; undo: () => void; removed: string }
  | { kind: 'rerun'; input: string; removed: string }
  | { kind: 'deleted'; input: string }
  | { kind: 'error'; text: string; setup?: { r: RunRecord; out: string } }
  // A Re-run is being checked (decision 20: the checks of Setup's Run).
  | { kind: 'checking'; id: string; input: string }

// What Copy command said: copied, or refused by the clipboard.
interface Copied {
  input: string
  ok: boolean
}

export interface HistoryViewProps {
  // Shown: the list is read again each time the view opens, and after a run.
  active: boolean
  // Bumped when a run ends.
  version: number
  busy: boolean
  // A Re-run is being checked or asked about (useRun rerunChecking).
  checking?: boolean
  onOpenResults(): void
  // Open a recorded run in Results: its tags, its reports and its
  // workflow's views (@p out: its tags file).
  onOpen(r: RunRecord, out: string): void
  // Put a recorded run's input, output and parameters into the form;
  // returns the Undo.
  // @p workflow: the run's own (RunRecord.workflow), null for a record
  // made before workflows were recorded; @p appVersion: the app that
  // recorded it (RunRecord.appVersion), its removed options mapped.
  onSettings(input: string, out: string, params: Record<string, unknown>, workflow?: string | null, appVersion?: string | null): () => void
  // Start the recorded run @p id again (useRun.rerun), checked as Setup's
  // Run is (decision 20). Rejects with why it did not start (NotStarted).
  // @p onRemoved: the line on its removed options (history.rs rerun_params),
  // when it has one, before it starts.
  onRerun(id: string, onRemoved?: (line: string) => void): Promise<unknown>
  onGoSetup(): void
}

/// A file name split for a narrow cell: the stem, cut with an ellipsis, and
/// its extensions, kept (run01.digest.tsv: "run01" + ".digest.tsv"), so the
/// outputs of one run stay apart when their stems are cut.
export function splitName(name: string): { stem: string; ext: string } {
  const m = /(\.[A-Za-z][\w-]{0,15}){1,2}$/.exec(name)
  if (!m || m.index === 0) return { stem: name, ext: '' }
  return { stem: name.slice(0, m.index), ext: m[0] }
}

/// The base name of @p path on one line, its full path on hover.
function FileName({ path }: { path: string }): JSX.Element {
  const { stem, ext } = splitName(baseName(path))
  return (
    <span className="hist-name" title={path}>
      <span className="hist-stem">{stem}</span>
      {ext && <span className="hist-ext">{ext}</span>}
    </span>
  )
}

/// The most runs the view lists (the newest first).
const HISTORY_LIMIT = 200

export default function HistoryView(p: HistoryViewProps): JSX.Element {
  const { active, version, busy } = p
  const [records, setRecords] = useState<RunRecord[] | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [note, setNoteOnly] = useState<Note | null>(null)
  const [copied, setCopied] = useState<Copied | null>(null)
  // A new note replaces the copy feedback too; a copy leaves the note.
  const setNote = (n: Note | null): void => {
    setNoteOnly(n)
    setCopied(null)
  }
  const [reread, setReread] = useState(0)
  // The record whose Delete record asks for confirmation.
  const [confirming, setConfirming] = useState<string | null>(null)
  // Where keyboard focus goes once the list has re-rendered after a delete
  // (WCAG 2.4.3): a row's first action or its More (where Delete record
  // is), else (the list is empty) the heading.
  const [focusTo, setFocusTo] = useState<{ id: string | null; what: 'first' | 'more' } | null>(null)
  const rootRef = useRef<HTMLDivElement>(null)
  const keepRef = useRef<HTMLButtonElement>(null)
  useEffect(() => {
    if (!active) return
    let live = true
    window.fastag
      .historyList(HISTORY_LIMIT)
      .then((r) => {
        if (!live) return
        setRecords(r)
        setError(null)
      })
      .catch((e: unknown) => live && setError(e instanceof Error ? e.message : String(e)))
    return () => {
      live = false
    }
  }, [active, version, reread])

  useEffect(() => {
    if (confirming) keepRef.current?.focus()
  }, [confirming])

  useEffect(() => {
    if (!focusTo) return
    const row = focusTo.id ? rootRef.current?.querySelector(`tr[data-id="${CSS.escape(focusTo.id)}"]`) : null
    const target = row?.querySelector<HTMLElement>(focusTo.what === 'more' ? '[data-action="more"]' : 'button')
    ;(target ?? rootRef.current?.querySelector<HTMLElement>('#history-h'))?.focus()
    setFocusTo(null)
  }, [focusTo, records])

  const fail = (e: unknown): void => setNote({ kind: 'error', text: e instanceof Error ? e.message : String(e) })

  function copy(r: RunRecord): void {
    // Said in the note: the item that did it is gone with the menu.
    navigator.clipboard.writeText(shellLine(r.argv)).then(
      () => setCopied({ input: r.input, ok: true }),
      () => setCopied({ input: r.input, ok: false })
    )
  }

  function remove(r: RunRecord): void {
    // The row that takes its place: the next one, else the one before.
    const rs = records ?? []
    const i = rs.findIndex((x) => x.id === r.id)
    const next = rs[i + 1]?.id ?? rs[i - 1]?.id ?? null
    window.fastag.historyDelete(r.id).then(
      () => {
        setConfirming(null)
        setRecords((list) => list?.filter((x) => x.id !== r.id) ?? list)
        setNote({ kind: 'deleted', input: r.input })
        setFocusTo({ id: next, what: 'first' })
        setReread((n) => n + 1)
      },
      (e: unknown) => {
        // Kept (or the delete failed): the row stays, and so does focus.
        setConfirming(null)
        fail(e)
        setFocusTo({ id: r.id, what: 'more' })
      }
    )
  }

  function keep(id: string): void {
    setConfirming(null)
    setFocusTo({ id, what: 'more' })
  }

  function settings(r: RunRecord, out: string): void {
    const undo = p.onSettings(r.input, out, r.params ?? {}, r.workflow ?? null, r.appVersion ?? null)
    setNote({ kind: 'settings', input: r.input, undo, removed: removedSummary(mapRemoved(r.params ?? {}, r.appVersion).changes) })
  }

  // Re-run, checked first (decision 20): while the checks read the files
  // the note says so; a check that blocks is said in one line, with the
  // run's settings to open in Setup when Setup shows how to fix it.
  function rerun(r: RunRecord, out: string): void {
    setNote({ kind: 'checking', id: r.id, input: r.input })
    p.onRerun(r.id, (removed) => setNote({ kind: 'rerun', input: r.input, removed })).then(
      () => setNoteOnly((n) => (n?.kind === 'checking' && n.id === r.id ? null : n)),
      (e: unknown) =>
        setNote({ kind: 'error', text: e instanceof Error ? e.message : String(e), ...(e instanceof NotStarted && e.inSetup ? { setup: { r, out } } : {}) })
    )
  }

  // What More lists for @p r (RowMenu), in this order; Delete record last,
  // apart.
  function rowItems(r: RunRecord, out: string | null, finished: boolean): RowMenuItem[] {
    const items: RowMenuItem[] = []
    if (finished && out) items.push({ label: revealLabel(), onSelect: () => void window.fastag.revealOutput(out, false).catch(fail) })
    items.push({ label: 'Copy command', title: shellLine(r.argv), onSelect: () => copy(r) })
    if (r.params && out) {
      items.push({ label: 'Use these settings', disabled: busy, onSelect: () => settings(r, out) })
      items.push({ label: 'Re-run', disabled: busy, onSelect: () => rerun(r, out) })
    }
    items.push({ label: 'Delete record', action: 'delete', separatorBefore: true, onSelect: () => setConfirming(r.id) })
    return items
  }

  const groups = batchGroups(records ?? [])
  return (
    <div className="history page-col" ref={rootRef}>
      <PageHeader
        title="History"
        titleId="history-h"
        focusable
        context="Earlier runs: open their results, or load their settings into Setup."
        actions={
          <button type="button" className="secondary" onClick={p.onOpenResults} disabled={busy}>
            Open results…
          </button>
        }
      />
      <div className="page-body">
      <div className="history-note" role="status" aria-label="History">
        {note?.kind === 'settings' && (
          <>
            The settings of {baseName(note.input)} are in the form.{note.removed && ` ${note.removed}`}{' '}
            <button
              type="button"
              className="link"
              onClick={() => {
                note.undo()
                setNote(null)
              }}
            >
              Undo
            </button>{' '}
            <button type="button" className="link" onClick={p.onGoSetup}>
              Go to Setup
            </button>
          </>
        )}
        {note?.kind === 'deleted' && <>The record of {baseName(note.input)} was deleted; its files were kept.</>}
        {note?.kind === 'rerun' && <>Re-run of {baseName(note.input)}. {note.removed}</>}
        {note?.kind === 'error' && <span className="warn">{note.text}</span>}
        {note?.kind === 'error' && note.setup && (
          <>
            {' '}
            <button
              type="button"
              className="link"
              onClick={() => {
                const { r, out } = note.setup!
                settings(r, out)
                p.onGoSetup()
              }}
            >
              Open its settings in Setup
            </button>
          </>
        )}
        {note?.kind === 'checking' && p.checking && <>Checking {baseName(note.input)} before the re-run…</>}
        {copied && (
          <span className="history-copied">
            {note && ' '}
            {copied.ok ? (
              <>Copied the command of {baseName(copied.input)}.</>
            ) : (
              <span className="warn">The clipboard refused the command.</span>
            )}
          </span>
        )}
      </div>
      {error && (
        <p className="warn" role="alert">
          Could not read the run record: {error}
        </p>
      )}
      {records && records.length === 0 && <EmptyState title="No runs yet">Runs you start appear here.</EmptyState>}
      {records && records.length >= HISTORY_LIMIT && (
        <p className="hint" role="note">
          The latest {HISTORY_LIMIT} runs are listed; older ones stay in the history file.
        </p>
      )}
      {records && records.length > 0 && (
        <table className="history-table" aria-label="Run history">
          <thead>
            <tr>
              <th scope="col">Started</th>
              <th scope="col">Input and task</th>
              <th scope="col">Status</th>
              <th scope="col">Duration</th>
              <th scope="col">Tags</th>
              <th scope="col">Outputs</th>
              <th scope="col">
                <span className="sr-only">Actions</span>
              </th>
            </tr>
          </thead>
          <tbody>
            {records.map((r, i) => {
              const st = STATUS[r.status]
              const out = recordOut(r)
              const finished = r.status === 'ok'
              const group = groups.get(i)
              const task = r.workflow ? taskById(r.workflow)?.label : undefined
              return (
                <Fragment key={r.id}>
                {group != null && (
                  <tr className="hist-batch">
                    <th scope="rowgroup" colSpan={7}>
                      Batch of {group} {group === 1 ? 'file' : 'files'}
                      {task ? ` · ${task}` : ''}
                    </th>
                  </tr>
                )}
                <tr data-id={r.id} className={r.batch ? 'in-batch' : undefined}>
                  <td>{new Date(r.start).toLocaleString()}</td>
                  <td className="hist-input">
                    <FileName path={r.input} />
                    {/* The task the run was started from (m5): a line of its own. */}
                    <span className="hist-task muted">{task ?? 'no task recorded'}</span>
                  </td>
                  <td>
                    <span className={`hist-status ${r.status}`}>
                      <JobIcon status={st.icon} /> {st.text}
                      {failureText(r)}
                    </span>
                    {!finished && (
                      <span className="hist-incomplete" title="This run did not finish: its outputs are not complete.">
                        incomplete
                      </span>
                    )}
                  </td>
                  <td>{duration(r.end - r.start)}</td>
                  <td className="num">{finished && r.tags != null ? r.tags.toLocaleString('en-US') : '—'}</td>
                  <td className="hist-outputs">
                    {r.outputs.length === 0 ? (
                      <span className="muted">none</span>
                    ) : (
                      <ul aria-label="Outputs">
                        {r.outputs.map((o) => (
                          <li key={o}>
                            <FileName path={o} />
                          </li>
                        ))}
                      </ul>
                    )}
                  </td>
                  <td className="hist-actions">
                    <div className="hist-actions-row">
                      {finished && out && (
                        <button type="button" className="secondary small" disabled={busy} onClick={() => p.onOpen(r, out)}>
                          Open
                        </button>
                      )}
                      {confirming === r.id ? (
                        <span
                          className="hist-confirm"
                          role="group"
                          aria-label="Delete this record?"
                          onKeyDown={(e) => {
                            if (e.key !== 'Escape') return
                            e.preventDefault()
                            keep(r.id)
                          }}
                        >
                          Delete this record? Its files stay.{' '}
                          <button type="button" className="danger small" onClick={() => remove(r)}>
                            Delete
                          </button>{' '}
                          <button type="button" className="secondary small" ref={keepRef} onClick={() => keep(r.id)}>
                            Keep
                          </button>
                        </span>
                      ) : (
                        <RowMenu label={`More actions for ${baseName(r.input)}`} items={rowItems(r, out, finished)} />
                      )}
                    </div>
                  </td>
                </tr>
                </Fragment>
              )
            })}
          </tbody>
        </table>
      )}
      </div>
    </div>
  )
}
