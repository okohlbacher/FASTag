// Decision 17: a FASTag older than 1.16.6 (FASTAG_BIN) writes its outputs in
// place, so no question and no Help page may promise that earlier results
// stay unchanged; with the bundled CLI (or 1.16.6 and later) they do.

import { render, screen, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { click, key, pickSingle, renderApp, runButton } from '../testing/render'
import { CancelQuestion, CloseQuestion, OverwriteQuestion } from './Questions'
import HelpView from '../help/HelpView'
import { IN_PLACE_NOTE } from '../app/format'

const noop = (): void => {}
const PROMISE = /earlier results are unchanged|they stay as they were|it stays as it was/

describe('the questions with an atomic and with an older CLI', () => {
  for (const inPlace of [false, true]) {
    it(inPlace ? 'an older CLI: no promise, the in-place note instead' : 'an atomic CLI: earlier results unchanged', () => {
      const close = render(<CloseQuestion what="quit" batch={false} batchRunning={false} onAnswer={noop} inPlace={inPlace} />)
      const cancel = render(<CancelQuestion input="/d/a.mzML" pct={40} ms={61000} batch={null} stopAfter={false} onStopNow={noop} onStopAfter={noop} onKeep={noop} inPlace={inPlace} />)
      const over = render(<OverwriteQuestion ask={{ files: ['/d/a.tags.tsv'], answer: noop } as never} onAnswer={noop} inPlace={inPlace} />)
      for (const r of [close, cancel, over]) {
        const t = r.container.textContent ?? ''
        if (inPlace) {
          expect(t).not.toMatch(PROMISE)
          expect(t).toContain(IN_PLACE_NOTE)
        } else {
          expect(t).toMatch(PROMISE)
          expect(t).not.toContain('older than 1.16.6')
        }
        r.unmount()
      }
    })
  }

  it('Help says so only for an older CLI', () => {
    const atomic = render(<HelpView />)
    expect(screen.queryByTestId('help-in-place')).toBeNull()
    atomic.unmount()
    render(<HelpView inPlace />)
    const note = screen.getByTestId('help-in-place')
    expect(note.textContent).toContain(IN_PLACE_NOTE)
    // Outside the page's article: it stays (sticky) above any section a link jumps to.
    expect(note.closest('article')).toBeNull()
    expect(note.closest('.help-main')?.classList.contains('in-place')).toBe(true)
  })
})

describe('the app reads it from the CLI probe once at start', () => {
  for (const atomicOutputs of [true, false]) {
    it(`atomicOutputs ${atomicOutputs}: the Cancel question ${atomicOutputs ? 'promises' : 'does not promise'} unchanged earlier results`, async () => {
      const mock = installMockBridge()
      // The flag the backend computed decides, not the version string.
      mock.binaryInfo = { ...mock.binaryInfo, version: '1.16.6', atomicOutputs }
      await renderApp(mock)
      await pickSingle(mock, '/d/a.mzML')
      await click(runButton())
      await key({ key: 'Escape' })
      const ask = screen.getByRole('alertdialog', { name: 'Stop a.mzML?' })
      if (atomicOutputs) expect(ask.textContent).toMatch(/earlier results are unchanged/)
      else {
        expect(ask.textContent).not.toMatch(/earlier results are unchanged/)
        expect(within(ask).getByText(/older than 1\.16\.6/)).toBeDefined()
      }
    })
  }
})
