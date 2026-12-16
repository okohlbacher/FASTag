// One table for the P4c viewers (GUI-DESIGN S7: "one shared DataTable for
// recon_out, delta_out and recon_id_out"; S8 the glyco table): the rows the
// caller's typed-array filter kept, sorted by a column, with an active row
// moved by the keyboard (↑ ↓ PgUp PgDn Home End) and at most PAGE rows in
// the DOM (the 200-row rule of section 7). The data stays in the caller's
// typed columns; a column reads a row by its id.

import { useEffect, useId, useMemo, useRef, useState, type CSSProperties, type JSX, type KeyboardEvent, type ReactNode } from 'react'
import { useSticky } from './tableStore'
import { useSpectrumLink } from './spectrumLink'
import { IconSpectrum } from '../icons'
import { ExportShown, type ExportSpec } from './exportRows'
import './viewers.css'

export interface Column {
  id: string
  label: string
  /// Right-aligned, sorted as a number (NaN and missing last).
  num?: boolean
  mono?: boolean
  /// The text of row @p i.
  text(i: number): string
  /// The sort key of row @p i; text() when absent.
  key?(i: number): number | string
  title?: string
  /// A tooltip for the cell of row @p i (the full native ID behind a scan number).
  cellTitle?(i: number): string | undefined
  /// The spectrum (native ID) of row @p i: the cell links it to the
  /// Spectrum tab, as the Tags table's scan cell does, when the Results
  /// page can show spectra (spectrumLink.ts); else plain, the tooltip says why.
  spectrum?(i: number): string
  /// A share from 0 to 1 that shades the cell of row @p i (a count of a
  /// matrix against its largest); undefined or 0: no shade.
  heat?(i: number): number | undefined
}

export const PAGE = 100
const JUMP = 20

export interface DataTableProps {
  /// The accessible name of the table.
  label: string
  /// The columns may be rebuilt on every render, but must read the data
  /// that @p ids indexes: the sorted order is kept until @p ids or the sort
  /// changes (a new array of the same columns does not sort again).
  columns: Column[]
  /// The rows to show (after the filters), as row ids.
  ids: ArrayLike<number>
  /// The rows before the filters, for "n of m".
  total: number
  /// What shows when no row passed the filters.
  empty?: ReactNode
  sort?: { column: string; desc: boolean } | null
  /// The parsed table the rows come from: the sort is kept with it
  /// (tableStore.ts useSticky), so a tab switch does not reset it.
  keep?: object | null
  /// Open row @p id (the Triage ranking: its spectrum): on Enter, on a
  /// double-click, and from a button over the table named @p openLabel.
  onOpen?(id: number): void
  openLabel?: string
  /// Told the rows in the order shown (after the user's sort), for an export.
  onOrder?(order: readonly number[]): void
  /// A class of the table besides "taxa dt" (the residue matrix: "matrix").
  className?: string
  /// "Export shown rows…" (B-3): the default name and the files read; the
  /// file's own columns when given, else the columns as shown.
  exportAs?: (Omit<ExportSpec, 'head' | 'row'> & Partial<Pick<ExportSpec, 'head' | 'row'>>) | null
}

/// A cell as an export writes it: as shown, a count without its thousands
/// separators ("1,234" reads 1234 in a spreadsheet, not text). The sort key
/// is no stand-in: some columns sort by another quantity than they show.
export function exportCell(c: Column, id: number): string {
  const t = c.text(id)
  return c.num ? t.replace(/(\d),(?=\d{3}(?!\d))/g, '$1') : t
}

/// The ids of @p ids in the order of @p col (stable: ties keep file order).
export function sortIds(ids: ArrayLike<number>, col: Column | undefined, desc: boolean): number[] {
  const out = Array.from(ids)
  if (!col) return out
  const key = col.key ?? col.text
  if (col.num) {
    const k = new Float64Array(out.length)
    out.forEach((id, j) => {
      const v = key(id)
      // A blank cell is no value and sorts last (Number('') is 0).
      k[j] = typeof v === 'number' ? v : String(v).trim() === '' ? NaN : Number(v)
    })
    const order = out.map((_, j) => j)
    order.sort((a, b) => {
      const x = k[a]
      const y = k[b]
      const nx = Number.isNaN(x)
      const ny = Number.isNaN(y)
      if (nx || ny) return nx === ny ? a - b : nx ? 1 : -1
      return (desc ? y - x : x - y) || a - b
    })
    return order.map((j) => out[j])
  }
  const k = out.map((id) => String(key(id)))
  const order = out.map((_, j) => j)
  order.sort((a, b) => (k[a] < k[b] ? (desc ? 1 : -1) : k[a] > k[b] ? (desc ? -1 : 1) : a - b))
  return order.map((j) => out[j])
}

export default function DataTable({ label, columns, ids, total, empty, sort: initial = null, keep, onOpen: openRow, openLabel: rowLabel, onOrder, className, exportAs }: DataTableProps): JSX.Element {
  // A spectrum column links its scans; without a row action of its own the
  // table opens the active row's spectrum (Enter, double-click, the button).
  const link = useSpectrumLink()
  const opener = link && 'open' in link ? link : null
  const specCol = columns.find((c) => c.spectrum)
  const openSpec = opener && specCol ? (id: number): void => {
    const sp = specCol.spectrum!(id)
    if (sp !== '') opener.open(sp)
  } : undefined
  const onOpen = openRow ?? openSpec
  const openLabel = rowLabel ?? (openRow ? 'Open' : 'Open in Spectrum')
  const [sort, setSort] = useSticky(keep, `sort:${label}`, initial)
  const [active, setActive] = useState(0)
  const base = useId()
  const gridRef = useRef<HTMLTableElement>(null)
  const wrapRef = useRef<HTMLDivElement>(null)
  // Set when the keyboard, a page button or a click moved the active row:
  // only then is the row scrolled into the table's view.
  const moved = useRef(false)
  // The callers build their columns anew on each render; keyed on the
  // column id, moving the active row does not sort all rows again.
  const columnsNow = useRef(columns)
  columnsNow.current = columns
  const sortColumn = sort?.column
  const sortDesc = !!sort?.desc
  const order = useMemo(
    () => sortIds(ids, columnsNow.current.find((c) => c.id === sortColumn), sortDesc),
    [ids, sortColumn, sortDesc]
  )
  const onOrderNow = useRef(onOrder)
  onOrderNow.current = onOrder
  useEffect(() => {
    onOrderNow.current?.(order)
  }, [order])
  const n = order.length
  // A new filter or sort starts at the first row.
  useEffect(() => setActive(0), [ids, sort])
  const at = Math.min(active, Math.max(0, n - 1))
  const start = Math.floor(at / PAGE) * PAGE
  const shown = order.slice(start, start + PAGE)
  const rowId = (j: number): string => `${base}-r${j}`

  // Bring the active row into view within the table's own scroll box, and
  // only after the user moved it there: never on mount, a new filter or any
  // other render, and never by scrolling the page around the table
  // (scrollIntoView would scroll every ancestor too).
  useEffect(() => {
    if (!moved.current) return
    moved.current = false
    const wrap = wrapRef.current
    const el = document.getElementById(rowId(at))
    if (!wrap || !el) return
    const w = wrap.getBoundingClientRect()
    const r = el.getBoundingClientRect()
    // The sticky header covers the top of the box.
    const head = wrap.querySelector('thead')?.getBoundingClientRect().height ?? 0
    if (r.top < w.top + head) wrap.scrollTop -= w.top + head - r.top
    else if (r.bottom > w.bottom) wrap.scrollTop += r.bottom - w.bottom
  }, [at, start])

  function move(to: number): void {
    if (n === 0) return
    const j = Math.max(0, Math.min(n - 1, to))
    // A move that stays put leaves no flag for a later render to act on.
    moved.current = j !== at
    setActive(j)
  }
  function onKey(e: KeyboardEvent<HTMLTableElement>): void {
    // Keys of the grid itself only: Enter on a sortable column heading
    // sorts, it does not open a row (round 4, 23).
    if (e.target !== e.currentTarget) return
    if (e.key === 'Enter' && onOpen && n > 0) {
      e.preventDefault()
      onOpen(order[at])
      return
    }
    const to =
      e.key === 'ArrowDown' ? at + 1
      : e.key === 'ArrowUp' ? at - 1
      : e.key === 'PageDown' ? at + JUMP
      : e.key === 'PageUp' ? at - JUMP
      : e.key === 'Home' ? 0
      : e.key === 'End' ? n - 1
      : null
    if (to == null) return
    e.preventDefault()
    move(to)
  }
  function sortBy(c: Column): void {
    setSort(sort?.column === c.id ? (sort.desc ? null : { column: c.id, desc: true }) : { column: c.id, desc: false })
  }

  return (
    <div className="dtable">
      <div className="dt-bar">
        <span className="dt-count" aria-live="polite">
          {n === total ? `${n.toLocaleString('en-US')} ${total === 1 ? 'row' : 'rows'}` : `${n.toLocaleString('en-US')} of ${total.toLocaleString('en-US')} ${total === 1 ? 'row' : 'rows'}`}
          {n > PAGE && ` · showing ${(start + 1).toLocaleString('en-US')}–${Math.min(n, start + PAGE).toLocaleString('en-US')}`}
        </span>
        {onOpen && n > 0 && (
          <button type="button" className="secondary small" onClick={() => onOpen(order[at])}>
            {openLabel}
          </button>
        )}
        {exportAs && (
          <ExportShown
            spec={{
              name: exportAs.name,
              head: exportAs.head ?? columnsNow.current.map((c) => c.label),
              row: exportAs.row ?? ((id) => columnsNow.current.map((c) => exportCell(c, id)))
            }}
            ids={() => order}
          />
        )}
        {n > PAGE && (
          <span className="dt-pages">
            <button type="button" className="secondary" disabled={start === 0} onClick={() => move(start - PAGE)}>
              Previous {PAGE}
            </button>
            <button type="button" className="secondary" disabled={start + PAGE >= n} onClick={() => move(start + PAGE)}>
              Next {PAGE}
            </button>
          </span>
        )}
      </div>
      {n === 0 ? (
        <div className="dt-empty">{empty ?? 'No rows match.'}</div>
      ) : (
        <div
          className="dt-wrap"
          ref={wrapRef}
          title={`Click a column to sort; in the table ↑ ↓, Page Up/Down, Home and End move the active row${onOpen ? `; Enter or a double-click: ${openLabel.toLowerCase()}` : ''}.`}
        >
          <table
            ref={gridRef}
            className={className ? `taxa dt ${className}` : 'taxa dt'}
            role="grid"
            aria-label={label}
            aria-rowcount={n + 1}
            aria-activedescendant={rowId(at)}
            tabIndex={0}
            onKeyDown={onKey}
          >
            <thead>
              <tr role="row" aria-rowindex={1}>
                {columns.map((c) => {
                  const on = sort?.column === c.id
                  return (
                    <th
                      key={c.id}
                      role="columnheader"
                      scope="col"
                      className={c.num ? 'num' : undefined}
                      aria-sort={on ? (sort!.desc ? 'descending' : 'ascending') : 'none'}
                      title={c.title}
                    >
                      {/* The heading's title for the keyboard and screen readers too: a title on the th reaches only the mouse. */}
                      <button type="button" className="th-sort" aria-description={c.title} onClick={() => sortBy(c)}>
                        {c.label}
                        <span className="sort-mark" aria-hidden="true">
                          {on ? (sort!.desc ? ' ↓' : ' ↑') : ''}
                        </span>
                      </button>
                    </th>
                  )
                })}
              </tr>
            </thead>
            <tbody>
              {shown.map((id, k) => {
                const j = start + k
                const on = j === at
                return (
                  <tr
                    key={id}
                    id={rowId(j)}
                    role="row"
                    aria-rowindex={j + 2}
                    aria-selected={on}
                    className={on ? 'active' : undefined}
                    onClick={() => {
                      moved.current = j !== at
                      setActive(j)
                      gridRef.current?.focus({ preventScroll: true })
                    }}
                    onDoubleClick={onOpen ? () => onOpen(id) : undefined}
                  >
                    {columns.map((c) => {
                      const sp = c.spectrum?.(id) ?? ''
                      const tip = c.cellTitle?.(id)
                      const heat = c.heat?.(id)
                      const hot = heat != null && heat > 0
                      return (
                        <td
                          key={c.id}
                          role="gridcell"
                          className={[c.num ? 'num' : '', c.mono ? 'mono' : '', hot ? 'heat' : ''].join(' ').trim() || undefined}
                          style={hot ? ({ '--heat': Math.min(1, heat) } as CSSProperties) : undefined}
                          title={sp !== '' && link && 'off' in link ? `${tip ?? sp}\n${link.off}.` : tip}
                        >
                          {sp !== '' && opener ? (
                            // The scan itself opens the spectrum, its icon as in Tags;
                            // the keyboard opens it with Enter on the row.
                            <button
                              type="button"
                              className="dt-spec"
                              tabIndex={-1}
                              title={`Show this spectrum${tip ? ` (${tip})` : ''}`}
                              aria-label={`Open spectrum ${c.text(id)}`}
                              onClick={(e) => {
                                e.stopPropagation()
                                moved.current = j !== at
                                setActive(j)
                                gridRef.current?.focus({ preventScroll: true })
                                opener.open(sp)
                              }}
                              onDoubleClick={(e) => e.stopPropagation()}
                            >
                              <IconSpectrum />
                              <span>{c.text(id)}</span>
                            </button>
                          ) : (
                            c.text(id)
                          )}
                        </td>
                      )
                    })}
                  </tr>
                )
              })}
            </tbody>
          </table>
        </div>
      )}
    </div>
  )
}
