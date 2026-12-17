// Where DIAspeXtract comes from (D. Tabb, 2026-12-16: the raw-DIA block named
// the program but not where to get it): its GitHub releases, opened in the
// browser from a fixed URL (api.ts openDiaspextract, scoped in
// capabilities/default.json).

import type { JSX } from 'react'

export function DiaspextractLink(): JSX.Element {
  return (
    <p className="hint dia-get">
      DIAspeXtract is free: its releases on GitHub (okohlbacher/diaspextract) have the command-line program and a desktop
      app with installers for Windows, macOS and Linux.{' '}
      <button type="button" className="link small" onClick={() => void window.fastag.openDiaspextract()}>
        Open download page
      </button>
    </p>
  )
}
