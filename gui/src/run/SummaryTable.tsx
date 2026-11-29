// The batch summary table (GUI-DESIGN 3 S6, 10 P2b): one row per job with
// the calls FASTag made for it, ≠ where a call differs from its column's
// majority (batchSummary.ts: at least 3 calls, more than half), and the
// summary TSV export, which writes the table's text.

import { useState, type JSX } from 'react'
import { dirName } from '../app/paths'
import { folderPath } from './batch'
import type { SdrfComparison } from '../sdrf/compare'
import { samePath } from '../sdrf/SdrfPanel'
import { columnLabel, majorityWords, MIN_CALLS, summaryTsv, type Summary } from './batchSummary'

export interface SummaryTableProps {
  summary: Summary
  busy: boolean
  // The batch's output folder, where the export is offered first.
  outDir: string | null
  // A done job's results, in Results.
  onShow(input: string): void
  // The SDRF comparison (P4), when an SDRF is loaded: an SDRF column with
  // each job's verdict (the SDRF panel has the fields).
  sdrf?: SdrfComparison | null
  // The files the export must never write (the loaded SDRF, App's list):
  // refused here and passed to the backend, which refuses them too.
  protect?: string[]
}

const count = (n: number | null): string => (n == null ? '—' : n.toLocaleString('en-US'))

// A job's SDRF verdict (sdrf/compare.ts): ✗ and the fields that differ.
function SdrfCell({ v }: { v: SdrfComparison['jobs'][number]['verdict'] | undefined }): JSX.Element {
  const text = v?.text ?? '—'
  const bad = v?.state === 'checked' && v.mismatches.length > 0
  return (
    <td data-text={text} className={`call-cell ${bad ? 'differs' : v?.state === 'checked' ? 'called' : 'muted'}`}>
      {text}
    </td>
  )
}

export default function SummaryTable({ summary, busy, outDir, onShow, sdrf, protect = [] }: SummaryTableProps): JSX.Element {
  const [note, setNote] = useState<{ ok: boolean; text: string } | null>(null)
  // Each cell's cutoff or caveat: always in the cell's text for a screen
  // reader, shown under its value on request (they make rows tall).
  const [showNotes, setShowNotes] = useState(false)
  const { rows } = summary
  const verdict = new Map(sdrf?.jobs.map((j) => [j.input, j.verdict]) ?? [])
  // A done job whose reports are still being read would export "reading…".
  const reading = rows.some((r) => Object.values(r.cells).some((c) => c.text === 'reading…'))

  async function exportTsv(): Promise<void> {
    setNote(null)
    const dir = outDir ? folderPath(outDir) : rows[0] ? dirName(rows[0].input) : ''
    const dest = await window.fastag.saveFile(`${dir}batch-summary.tsv`, ['tsv'])
    if (!dest) return
    if (protect.some((p) => samePath(dest, p))) {
      setNote({ ok: false, text: `Not written: ${dest} is a file of this batch (an input, a report it wrote or the loaded SDRF), which is never replaced. Choose another name for the summary.` })
      return
    }
    try {
      await window.fastag.writeSummary(dest, summaryTsv(summary), protect.length ? protect : undefined)
      setNote({ ok: true, text: `Summary of ${rows.length} ${rows.length === 1 ? 'job' : 'jobs'} written to ${dest}.` })
    } catch (e) {
      setNote({ ok: false, text: `Could not write the summary: ${e instanceof Error ? e.message : String(e)}` })
    }
  }

  return (
    <section className="block batch-table" aria-labelledby="sum-h">
      <div className="block-head">
        {/* Focusable: focus lands here when a batch pass ends (App.tsx). */}
        <h2 id="sum-h" tabIndex={-1}>
          Summary
        </h2>
        <button type="button" className="secondary small" aria-pressed={showNotes} onClick={() => setShowNotes((v) => !v)}>
          Show cutoffs and caveats
        </button>
        <button
          type="button"
          className="secondary small"
          onClick={() => void exportTsv()}
          disabled={rows.length === 0 || reading}
          title={reading ? 'Wait until the reports of every finished job are read' : undefined}
        >
          Export summary TSV…
        </button>
      </div>
      <div className="summary-wrap" tabIndex={0} role="group" aria-label="Batch summary table">
        <table className="summary-table">
          <caption className="sr-only">Batch summary · {rows.length} {rows.length === 1 ? 'job' : 'jobs'}</caption>
          <thead>
            <tr>
              <th scope="col">File</th>
              <th scope="col">Status</th>
              <th scope="col" className="num">
                Tags
              </th>
              {summary.columns.map((k) => (
                <th scope="col" key={k}>
                  {columnLabel(k, summary.rank)}
                </th>
              ))}
              {sdrf && <th scope="col">SDRF</th>}
            </tr>
          </thead>
          <tbody>
            {rows.map((r) => (
              <tr key={r.input} className={`st-${r.status}`}>
                <td data-text={r.file} title={r.input}>
                  {r.canOpen && !busy ? (
                    <button type="button" className="link file-name" aria-label={`Open ${r.file} in Results`} title={r.input} onClick={() => onShow(r.input)}>
                      {r.file}
                    </button>
                  ) : (
                    // Bounded like the link: a long name is cut, never wider than the view.
                    <span className="file-name">{r.file}</span>
                  )}
                </td>
                <td data-text={r.statusText} className="status" title={r.statusText}>
                  {/* Wrapped, at most three lines; the whole text in the title, the job's Log and the banner. */}
                  <span className="status-text">{r.statusText}</span>
                </td>
                <td data-text={count(r.tags)} className="num">
                  {count(r.tags)}
                </td>
                {summary.columns.map((k) => {
                  const c = r.cells[k]
                  const differs = r.differs[k]
                  return (
                    <td key={k} data-text={c.text} className={`call-cell ${c.call != null ? 'called' : 'muted'}${differs ? ' differs' : ''}`}>
                      <span className="cell-value">{c.text}</span>
                      {differs && (
                        <>
                          <span className="flag-mark" aria-hidden="true">
                            {' '}≠
                          </span>
                          <span className="sr-only"> differs from the majority {summary.majority[k].value}</span>
                        </>
                      )}
                      {/* Its cutoff or caveat, not only on hover: every call names it. */}
                      {c.note && (
                        <span className={showNotes ? 'cell-note' : 'sr-only'}>
                          <span className="sr-only">; </span>
                          {c.note}
                        </span>
                      )}
                    </td>
                  )
                })}
                {sdrf && <SdrfCell v={verdict.get(r.input)} />}
              </tr>
            ))}
          </tbody>
          <tfoot>
            <tr>
              <th scope="row" colSpan={3}>
                Majority (n ≥ {MIN_CALLS} calls)
              </th>
              {summary.columns.map((k) => (
                <td key={k}>{majorityWords(summary.majority[k])}</td>
              ))}
              {sdrf && <td />}
            </tr>
          </tfoot>
        </table>
      </div>
      {note && (
        <p className={note.ok ? 'hint' : 'hint note-flag'} role={note.ok ? 'status' : 'alert'}>
          {note.text}
        </p>
      )}
      {/* Two short lines and the rest behind a (?) (m6 of the 1.16.5 UI
          test): a disclosure of its own, not a parameter's pop-up (no
          command-line option or default to show: review round 7). */}
      <div className="hint summary-foot">
        <p>≠: the call differs from the majority of its column.</p>
        <p>Calls are not validated: read each with its cutoff (Show cutoffs and caveats).</p>
        <details>
          <summary aria-label="About the batch summary">(?)</summary>
          <p>
            A column&apos;s majority needs at least {MIN_CALLS} jobs with a call and more than half of them; a no call, too little evidence, a ranking and a job without reports never count. These are the calls FASTag wrote, not validated; each cell&apos;s cutoff or caveat is shown under it with Show cutoffs and caveats, as the run&apos;s Overview states them, and is read with the cell by a screen reader.
          </p>
        </details>
      </div>
    </section>
  )
}
