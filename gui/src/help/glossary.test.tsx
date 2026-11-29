// 1.16.5 UI test: the glossary keys other screens link to (M5), and Help's
// first run agrees with the task step (M7).
import { act, render } from '@testing-library/react'
import { afterEach, describe, expect, it } from 'vitest'
import { GLOSSARY } from './content'
import HelpView from './HelpView'
import { resetHelp, showHelpPage } from './link'
import { textOf } from './search'
import { LANDING_TASK, TASKS, taskById } from '../setup/tasks'
import { HISTORY_USE_SETTINGS } from './terms'
import historySource from '../shell/HistoryView.tsx?raw'

afterEach(() => resetHelp())

/// The keys published for the setup and results screens (FIX-F3.md): a
/// tooltip links to one with HelpLink to="gloss-…".
const PUBLISHED = ['gloss-e-value', 'gloss-tagged', 'gloss-strong-tag', 'gloss-census', 'gloss-complement', 'gloss-gapped', 'gloss-mass-gap', 'gloss-tic', 'gloss-xrea', 'gloss-q-value']

const term = (id: string): string => textOf(GLOSSARY.find((g) => g.id === id)!.text)

function page(id: string): HTMLElement {
  resetHelp()
  act(() => showHelpPage(id))
  return render(<HelpView />).container
}

describe('glossary (M5)', () => {
  it('has every published key', () => {
    const ids = new Set(GLOSSARY.map((g) => g.id))
    expect(PUBLISHED.filter((k) => !ids.has(k))).toEqual([])
  })

  it('defines the E-value as a score where lower is better, not as a count of chance tags', () => {
    const t = term('gloss-e-value')
    expect(t).toContain('Lower is better')
    expect(t).toContain('not a calibrated count of chance tags')
    expect(t).not.toMatch(/expected number of chance tags/i)
  })

  it('tagged and strong tag are told apart by their cutoffs', () => {
    expect(term('gloss-tagged')).toContain('E-value cutoff (20 by default)')
    expect(term('gloss-strong-tag')).toContain('E-value of 0.01 or below')
  })

  it('lists the terms alphabetically', () => {
    const terms = [...page('glossary').querySelectorAll('dl.glossary dt')].map((d) => d.textContent ?? '')
    expect(terms.length).toBe(GLOSSARY.length)
    expect(terms).toEqual([...terms].sort((a, b) => a.localeCompare(b, 'en')))
  })

  it('Triage help explains Total ion current and Xrea', () => {
    const t = (page('workflows').textContent ?? '').replace(/\s+/g, ' ')
    expect(t).toContain('Total ion current (the summed peak intensity, as read)')
    expect(t).toContain('Xrea (how unevenly that intensity is spread over the peaks')
  })
})

describe('the first run (M7)', () => {
  it('Help names the task step 1 selects, and says where Start here is', () => {
    const t = (page('start').textContent ?? '').replace(/\s+/g, ' ')
    const landing = taskById(LANDING_TASK)!.label
    expect(t).toContain(`Step 1 selects ${landing}, the default task`)
    expect(t).toContain(`Click Continue with ${landing}.`)
    const rec = TASKS.find((x) => x.recommended)
    if (rec && rec.id === LANDING_TASK) expect(t).toContain('Its tile is marked Start here')
    else if (rec) expect(t).toContain(`The Start here chip marks ${rec.label}`)
  })
})

// The History labels come with the setup track's change (#165); the pin
// waits only while this tree still has the old label (before the owner's
// integration of #163, #164 and #165), then holds for good.
const historyRenamed = !historySource.includes("label: 'Settings into form'")
describe('Help names the History actions as the screen does (m3)', () => {
  it.skipIf(!historyRenamed)('History uses the labels Help names', () => {
    expect(historySource).toContain(`label: '${HISTORY_USE_SETTINGS}'`)
    expect(historySource).toMatch(/label: revealLabel\(\)/)
  })
  it('revealLabel says Show in Finder, Show in Explorer or Show in folder', async () => {
    const { revealLabel } = await import('../app/paths')
    expect(['Show in Finder', 'Show in Explorer', 'Show in folder']).toContain(revealLabel())
  })
})

describe('Help on the setup track features and owner decisions (2026-11-29)', () => {
  const text = (id: string): string => (page(id).textContent ?? '').replace(/\s+/g, ' ')
  it('names Import INI…, the database choice with None (tags only), Stop… and Run anyway', () => {
    const start = text('start')
    for (const s of ['Import INI…', 'Import settings (INI or preset file)…', 'Stop after this file', 'Stop now', 'Run anyway', 'Keep running', 'Earlier results stay as they are until a run succeeds']) expect(start, s).toContain(s)
    const wf = text('workflows')
    for (const s of ['None: tags only, no mass shifts', 'Run (tags only)', 'Your FASTA', 'A shipped proteome']) expect(wf, s).toContain(s)
  })
  it('QC gives no verdict and names the source of its reference values', () => {
    const wf = text('workflows')
    expect(wf).toContain('No verdict.')
    expect(wf).toContain('README.md (Run QC, Tag yield)')
    expect(wf).not.toMatch(/1,000 tagged spectra/)
  })
  it('no database is suggested from a ranking', () => {
    expect(text('species')).toContain('The app never suggests a search database from a ranking.')
    expect(text('workflows')).toContain('no database is suggested from a ranking')
  })
})
