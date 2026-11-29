// "Export shown rows…" for every filtered result table (B-3): the rows that
// pass the table's filters, in the order shown, as TSV, or as CSV when the
// file is named .csv. The file a table was read from is never written over
// (the backend refuses it too: report.rs write_summary's protect list).

import { createContext, useCallback, useContext, useRef, useState, type JSX } from 'react'
import { stripExt } from '../app/paths'
import { delimited } from './shiftMatrix'

export interface ExportSpec {
  /// The default file name (beside the table it comes from).
  name: string
  /// The files the table was read from: never a destination.
  protect: readonly string[]
  /// The header and the cells of a row, by row id (the file's own columns
  /// when the caller has them, else what the table shows).
  head: readonly string[]
  row(id: number): readonly string[]
}

/// Every file the Results page reads (tables, reports, summaries, the
/// sibling mass-gap report): no export on the page writes over any of them
/// (review round 4: an export's own sources are not enough, a view reads
/// others beside them). ResultTabs provides it.
export const ReadFilesContext = createContext<readonly string[]>([])

/// A view that reads files of its own beyond the page's (the tables By
/// residue pools) registers them under a key; an empty list removes them.
export const RegisterReadFilesContext = createContext<(key: string, paths: readonly string[]) => void>(() => {})

/// @p own and every file the page reads.
export function useProtect(own: readonly string[]): string[] {
  const page = useContext(ReadFilesContext)
  return [...new Set([...own, ...page])]
}

/// The same, read when called (after a save dialog, when the page may have
/// read more meanwhile).
export function useProtectNow(own: readonly string[]): () => string[] {
  const list = useProtect(own)
  const ref = useRef(list)
  ref.current = list
  return useCallback(() => ref.current, [])
}

/// The default name of an export of @p source's rows: <stem>.<what>.tsv.
export const exportName = (source: string, what: string): string => `${stripExt(source)}.${what}.tsv`

/// One file name, compared as the file system compares it: case-blind on
/// macOS and Windows (their default volumes), exact elsewhere. The backend
/// refuses the same file by any spelling (report.rs same_file) besides.
export function sameFileName(a: string, b: string): boolean {
  const os = typeof navigator === 'undefined' ? '' : navigator.platform || navigator.userAgent
  const norm = (p: string): string => p.replace(/\\/g, '/')
  return /Mac|Win/.test(os) ? norm(a).toLowerCase() === norm(b).toLowerCase() : norm(a) === norm(b)
}

/// Writes @p ids (in that order) as @p spec says to a file the user picks.
/// Resolves with what to tell the user, or null when the dialog was
/// cancelled.
export async function exportRows(spec: ExportSpec, ids: readonly number[]): Promise<{ ok: boolean; text: string } | null> {
  // The rows as they are now, before the save dialog: a table that changes
  // while it is open (a report still loading) must not mix into them.
  let head: readonly string[]
  let body: (readonly string[])[]
  try {
    head = [...spec.head]
    body = ids.map((i) => [...spec.row(i)])
  } catch (e) {
    return { ok: false, text: `Could not read the rows: ${e instanceof Error ? e.message : String(e)}` }
  }
  let dest: string | null
  try {
    dest = await window.fastag.saveFile(spec.name, ['tsv', 'csv'])
  } catch (e) {
    return { ok: false, text: `Could not choose a file: ${e instanceof Error ? e.message : String(e)}` }
  }
  if (!dest) return null
  const format = /\.csv$/i.test(dest) ? 'csv' : /\.tsv$/i.test(dest) ? 'tsv' : null
  if (!format) return { ok: false, text: `Not written: name the file .tsv or .csv (${dest}).` }
  if (spec.protect.some((p) => sameFileName(p, dest))) return { ok: false, text: `Not written: ${dest} is a file this view reads. Choose another name.` }
  const text = delimited(head, body, format)
  try {
    await window.fastag.writeSummary(dest, text, [...spec.protect])
    return { ok: true, text: `${body.length.toLocaleString('en-US')} ${body.length === 1 ? 'row' : 'rows'} written to ${dest}, in the order shown.` }
  } catch (e) {
    return { ok: false, text: `Could not write the rows: ${e instanceof Error ? e.message : String(e)}` }
  }
}

/// The button and its outcome line. @p ids: the rows shown, in their order
/// (a function, read when the button is pressed).
export function ExportShown({ spec: own, ids, label = 'Export shown rows…' }: { spec: ExportSpec; ids: () => readonly number[]; label?: string }): JSX.Element {
  const protectNow = useProtectNow(own.protect)
  // The protect list as it is when the file is written (after the dialog).
  const spec: ExportSpec = {
    ...own,
    get protect() {
      return protectNow()
    }
  }
  const [saved, setSaved] = useState<{ ok: boolean; text: string } | null>(null)
  const [busy, setBusy] = useState(false)
  return (
    <>
      <button
        type="button"
        className="secondary small"
        disabled={busy || ids().length === 0}
        title="Write the rows that pass the filters, in the order shown, to a TSV file (or CSV, when you name it .csv)"
        onClick={() => {
          setSaved(null)
          setBusy(true)
          void exportRows(spec, ids())
            .then((r) => setSaved(r))
            .finally(() => setBusy(false))
        }}
      >
        {label}
      </button>
      {saved && (
        <span className={saved.ok ? 'hint export-note' : 'warn export-note'} role="status">
          {saved.text}
        </span>
      )}
    </>
  )
}
