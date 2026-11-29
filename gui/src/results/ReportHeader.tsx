// The one header of every report tab (round 4, 19): a title in sentence
// case, a help link, and the file(s) it was read from at the right, so
// reports of different runs cannot be mistaken for one; an optional line
// under it says what the report is of (the run, the rank).

import { useEffect, useState, type JSX, type ReactNode } from 'react'
import { baseName } from '../digestReport'
import { HelpLink } from '../help/HelpLink'
import { showInFolderLabel } from './ProductFiles'

export interface ReportHeaderProps {
  title: ReactNode
  id?: string
  /// The files the tab shows, by full path (their tooltip).
  paths: string[]
  help?: { to: string; label: string }
  /// The help as a (?) button instead of a link (DigestPanel's sections).
  helpButton?: ReactNode
  /// A muted line under the title.
  sub?: ReactNode
}

export default function ReportHeader({ title, id, paths, help, helpButton, sub }: ReportHeaderProps): JSX.Element {
  const [err, setErr] = useState<string | null>(null)
  // A message about another file does not stay over this one.
  const key = paths.join('\n')
  useEffect(() => setErr(null), [key])
  return (
    <div className="report-head">
      <div className="card-head">
        <h2 id={id}>{title}</h2>
        {help && <HelpLink to={help.to}>{help.label}</HelpLink>}
        {helpButton}
        <span className="report-files">
          {/* B m6: each file shows itself in the file manager. */}
          {paths.map((p) => (
            <button
              type="button"
              className="src-reveal"
              key={p}
              aria-label={`${showInFolderLabel()}: ${baseName(p)}`}
              onClick={() => {
                setErr(null)
                window.fastag.revealOutput(p, false).catch((e: unknown) => {
                  const m = e instanceof Error ? e.message : String(e)
                  // The app shows only files its own runs wrote (reveal.rs).
                  setErr(/not an output of a run of this app/.test(m) ? `${showInFolderLabel()} works for files this app's runs wrote; ${baseName(p)} was opened from elsewhere.` : `Cannot show ${baseName(p)}: ${m}`)
                })
              }}
            >
              <code className="src" title={p}>
                {baseName(p)}
              </code>
            </button>
          ))}
        </span>
      </div>
      {err && (
        <p className="warn" role="alert">
          {err}
        </p>
      )}
      {sub && <p className="report-sub">{sub}</p>}
    </div>
  )
}
