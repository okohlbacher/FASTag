// Help: every link lands on a section that exists, every parameter has a
// settings entry, the troubleshooting covers what the app can show, and the
// view is reachable and usable from the keyboard.
import { act, fireEvent, render, screen, waitFor, within } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import App from '../App'
import DigestPanel, { REASON } from '../DigestPanel'
import { parseReport } from '../digestReport'
import { PARAM_BY_NAME, RENDERED, SECTIONS, defaultText } from '../paramLayout'
import manifest from '../params.generated.json'
import { installMockBridge } from '../testing/mockBridge'
import { click, flush, goTo, key, renderApp as renderSetupApp, renderColdApp, showStep } from '../testing/render'
import { isMac } from '../setup/shortcuts'
import qcTsv from '../fixtures/cli-1.15/ecoli_ms2_small_0.3da.qc.tsv?raw'
import nocallTsv from '../fixtures/digest_nocall.tsv?raw'
import digestTsv from '../fixtures/digest.tsv?raw'
import labelTsv from '../fixtures/label.tsv?raw'
import massgapTsv from '../fixtures/massgap.tsv?raw'
import { GLOSSARY, PAGES } from './content'
import { CLASSES, FAQ, FAQ_GROUPS, faqForMessage } from './faq'
import HelpView, { COMMON, PAGE_OF, slug } from './HelpView'
import { PARAM_UI } from '../paramUi'
import { closeHelp, helpBack, openHelp, resetHelp, showHelpPage, useHelp } from './link'

// The help of every PARAM_UI entry that has one (help/params.ts before P5).
const PARAM_HELP = Object.fromEntries(Object.entries(PARAM_UI).flatMap(([n, u]) => (u.help ? [[n, u.help]] : [])))

afterEach(() => {
  resetHelp()
  vi.restoreAllMocks()
})

/// Each page rendered on its own: the ids it holds and the targets it links to.
function renderPages(): { ids: Map<string, Set<string>>; links: Set<string> } {
  const ids = new Map<string, Set<string>>()
  const links = new Set<string>()
  for (const p of PAGES) {
    resetHelp()
    act(() => showHelpPage(p.id))
    const { container, unmount } = render(<HelpView />)
    ids.set(p.id, new Set([...container.querySelectorAll('[id]')].map((e) => e.id)))
    container.querySelectorAll('[data-help]').forEach((e) => links.add(e.getAttribute('data-help')!))
    unmount()
  }
  return { ids, links }
}

// The app's own source, for the link targets written in it.
const SOURCES = import.meta.glob(['../**/*.tsx', '../**/*.ts', '!../**/*.test.*'], {
  query: '?raw',
  import: 'default',
  eager: true
}) as Record<string, string>

describe('help: settings reference', () => {
  it('every parameter of the CLI has a plain-language entry, and every entry names a parameter', () => {
    const names = (manifest.params as { name: string }[]).map((p) => p.name)
    expect(names.filter((n) => !PARAM_HELP[n])).toEqual([])
    expect(Object.keys(PARAM_HELP).filter((n) => !names.includes(n))).toEqual([])
    for (const [n, h] of Object.entries(PARAM_HELP)) {
      expect(h.text, n).toMatch(/\.$/)
      if (h.tip) expect(h.tip, n).toMatch(/[.)]$/)
    }
  })

  // Cancel has one home, the run status pill in the app bar (shell/TopBar.tsx):
  // Help says where it is, and never sends the user to a second Cancel.
  it('Help places Cancel in the run status at the top right, on every view', () => {
    let text = ''
    for (const p of PAGES) {
      resetHelp()
      act(() => showHelpPage(p.id))
      const { container, unmount } = render(<HelpView />)
      text += ' ' + (container.textContent ?? '')
      unmount()
    }
    expect(text).toMatch(/Cancel, in the run status at the top right on every view/)
    expect(text).not.toMatch(/Cancel (in|on) the (action|run) bar|running state'?s? Cancel/i)
  })

  it('a default named in a tip is the CLI default', () => {
    for (const [n, h] of Object.entries(PARAM_HELP)) {
      const m = /^([\d.]+)(?: Da)? is the default/.exec(h.tip ?? '')
      if (m) expect(Number(m[1]), n).toBe(Number(PARAM_BY_NAME.get(n)!.default))
    }
  })

  it('the settings page has the form sections, in the form order, then the options not in the form', () => {
    act(() => openHelp('param-tag_length'))
    const { container } = render(<HelpView />)
    const groups = [...container.querySelectorAll('.help-page section > h3')].map((h) => h.textContent)
    expect(groups).toEqual(['What to set first', ...SECTIONS.map((s) => s.title), 'Not in the form'])
    // Every rendered parameter has its entry, with the default the form shows.
    for (const n of RENDERED) {
      const d = container.querySelector(`details#param-${n}`)
      expect(d, n).not.toBeNull()
      expect(d!.querySelector('.meta')!.textContent).toContain(`Default: ${defaultText(PARAM_BY_NAME.get(n)!)}`)
    }
  })

  it('a deep link to a hidden option explains that it is unavailable in the form', () => {
    act(() => openHelp('param-probe_input'))
    const { container } = render(<HelpView />)
    const entry = container.querySelector<HTMLDetailsElement>('#param-probe_input')!
    expect(entry.open).toBe(true)
    expect(entry.textContent).toContain(`Not in the settings form: ${PARAM_UI.probe_input.hidden}`)
  })
})

describe('help: links', () => {
  it('every link on a Help page, and every page id, lands on a section of the page it names', () => {
    const { ids, links } = renderPages()
    for (const [id, page] of PAGE_OF) {
      if (id === page) continue
      expect(ids.get(page)!.has(id), `${id} on ${page}`).toBe(true)
    }
    const unknown = [...links].filter((t) => !PAGE_OF.has(t))
    expect(unknown).toEqual([])
  })

  it('every link target written in the app source exists', () => {
    const targets = new Set<string>()
    for (const text of Object.values(SOURCES)) {
      for (const m of text.matchAll(/\b(?:to|help)="([a-z0-9_-]+)"|openHelp\('([a-z0-9_-]+)'\)/g)) targets.add(m[1] ?? m[2])
      // Every quoted string with a link-target prefix, wherever it is written (arrays, maps).
      for (const m of text.matchAll(/'((?:faq|param|tags|results|digest|species|files|start|gloss|workflow)-[a-z0-9_]+(?:-[a-z0-9_]+)*)'/g))
        targets.add(m[1])
    }
    for (const id of COMMON) expect(targets.has(id), id).toBe(true)
    expect(targets.size).toBeGreaterThan(50)
    expect([...targets].filter((t) => !PAGE_OF.has(t))).toEqual([])
  })

  it('every Help button on the Digest tab lands on a section that exists', () => {
    installMockBridge()
    const reports = [digestTsv, labelTsv, massgapTsv, nocallTsv].map((t, i) => parseReport(t, `/r/${i}.tsv`))
    const { container } = render(<DigestPanel reports={reports} errors={[]} onOpen={() => {}} />)
    const targets = [...container.querySelectorAll('[data-help]')].map((e) => e.getAttribute('data-help')!)
    expect(targets).toEqual(expect.arrayContaining(['digest-protease', 'digest-labels', 'digest-gaps']))
    expect(targets.filter((t) => !PAGE_OF.has(t))).toEqual([])
  })

  it('every failure class leads to a troubleshooting entry', () => {
    for (const [re, id] of CLASSES) expect(PAGE_OF.get(id), String(re)).toBe('troubleshooting')
  })

  it('links built from data exist: each parameter, each form section, each digest no-call reason', () => {
    for (const n of RENDERED) expect(PAGE_OF.has(`param-${n}`), n).toBe(true)
    for (const s of SECTIONS) expect(PAGE_OF.has(`param-sec-${slug(s.title)}`), s.title).toBe(true)
    for (const r of Object.keys(REASON)) expect(PAGE_OF.has(`faq-digest-${r}`), r).toBe(true)
  })

  it('every glossary entry is linked from somewhere, and links back to a section', () => {
    const { links } = renderPages()
    expect(GLOSSARY.filter((g) => !links.has(g.id)).map((g) => g.id)).toEqual([])
    resetHelp()
    act(() => showHelpPage('glossary'))
    const { container } = render(<HelpView />)
    for (const g of GLOSSARY) {
      const dd = container.querySelector(`#${g.id}`)!.nextElementSibling!
      expect(dd.querySelector('[data-help]'), g.id).not.toBeNull()
    }
  })
})

describe('help: troubleshooting', () => {
  it('inside an entry, the two sub-labels are headings', () => {
    act(() => showHelpPage('troubleshooting'))
    const { container } = render(<HelpView />)
    for (const entry of container.querySelectorAll('details.help-entry')) {
      expect([...entry.querySelectorAll('h4')].map((h) => h.textContent)).toEqual([
        'Possible causes, the usual ones first',
        'What to do'
      ])
    }
    expect(container.querySelector('p.sub-h')).toBeNull()
  })

  it('entries have unique ids, a known group, causes and fixes', () => {
    const ids = FAQ.map((f) => f.id)
    expect(new Set(ids).size).toBe(ids.length)
    for (const f of FAQ) {
      expect(f.id).toMatch(/^faq-[a-z0-9_-]+$/)
      expect(FAQ_GROUPS).toContain(f.group)
      expect(f.causes.length, f.id).toBeGreaterThan(0)
      expect(f.fixes.length, f.id).toBeGreaterThan(0)
    }
  })

  it('a failure message leads to the entry for it, as FASTag and the app word it', () => {
    const cases: [string, string][] = [
      ['-species: tag_length (3) + 2*extension (0) = 3 cannot reach the index k = 7', 'faq-species-short'],
      ["-species: no taxdb. Looked in '/x'. Pass -taxdb explicitly, or set FASTAG_TAXONOMY_DIR.", 'faq-species-reference'],
      [
        "-massgap_out needs massgap_mods.tsv from FASTag's shipped digest data, and it was not found (looked in /b/share/FASTag/digest, /b/bin/share-FASTag-digest, /b/bin/digest). To fix: use an installed FASTag",
        'faq-shipped-data'
      ],
      ["-alkylation_out: no shipped human proteome found (it is not in '/a'). Give -alkylation_proteome <fasta> or -recon_fasta", 'faq-shipped-data'],
      ["-digest_out needs digest_models.tsv from FASTag's shipped digest data, and it was not found (FASTAG_DIGEST_DIR is set to '/x', which is not a folder)", 'faq-shipped-data'],
      ["Input 'run.raw' is neither .mzML, .mzpeak nor .mgf.", 'faq-input'],
      ["Input 'run.mgf.bz2' is bzip2-compressed; FASTag reads compressed spectra only as gzip-compressed mzML or MGF (.mzML.gz, .mgf.gz). Decompress it first.", 'faq-input'],
      ["Input 'run.mzML.gz' ends in .gz but is not gzip-compressed (it does not start with the gzip bytes 1F 8B). Name it without .gz, or compress it with gzip.", 'faq-input'],
      ["Cannot read 'run.mzML.gz': the gzip stream ends early: the file is truncated (an incomplete download or copy?). No output was written.", 'faq-input'],
      ["this build cannot read Thermo .raw files: the OpenMS it uses was built without WITH_THERMO_RAW. Convert the file to mzML first (ThermoRawFileParser).", 'faq-input'],
      ["this build cannot read Thermo .raw files: no .NET 8 (or newer) runtime was found (looked in /usr/share/dotnet). The release bundles carry one (dotnet/ beside the executable); otherwise install it, or set DOTNET_ROOT to where it is. Or convert the file to mzML first (ThermoRawFileParser).", 'faq-input'],
      ["-probe_input: 'run.raw' is a directory, not a Thermo .raw file (a Waters .raw run is a directory; FASTag does not read it). Convert it to mzML first.", 'faq-input'],
      ["-probe_input: 'run.raw' does not start as a Thermo .raw file does (01 A1 \"Finnigan\"): it is no Thermo .raw file, or a damaged one. Convert the run to mzML first.", 'faq-input'],
      ["-probe_input: 'run.d' has no analysis.tdf: not a timsTOF .d directory.", 'faq-input'],
      ['Error: File not found (the file /d/a.mzML could not be found)', 'faq-input'],
      ['Cannot open output file /ro/a.tags.tsv for writing.', 'faq-cannot-write'],
      ['-digest_out and -label_out name the same file (/d/a.tsv).', 'faq-cannot-write'],
      ["Unknown modification 'Carbamidomethyl' (not in OpenMS's", 'faq-modification'],
      ['No spectrum carried a reported tag; not writing hits.mzML', 'faq-out-spectra-none'],
      ['No reportable tag can reach the minimum filter length. This database of 300 residues needs tags of at least 4', 'faq-min-filter'],
      ['The entrapment database shares its entire key space', 'faq-entrapment'],
      ['Reduced FASTA: no protein has 2 qualifying spectra and there is no -shortlist_background, so the reduced database would be empty. Not writing -fasta_out', 'faq-empty-database'],
      ['FASTag could not start: no such file', 'faq-will-not-start'],
      ['This app is FASTag 1.16.9; the FASTag program it found is 1.16.6 (FASTAG_BIN=/x/FASTag). It runs only with the program of its own version. Use the program that came with the app (remove FASTAG_BIN), or set FASTAG_BIN to a FASTag program of version 1.16.9.', 'faq-version-mismatch'],
      ['The FASTag program (FASTAG_BIN=/x/FASTag) cannot run: killed by signal 6 (SIGABRT).', 'faq-will-not-start'],
      ['FASTAG_REFUSED reason=raw_dia windows=33 median_width=25', 'faq-raw-dia'],
      ["'/d/run.mzML' is raw DIA: 33 isolation windows. Each MS2 mixes several peptides", 'faq-raw-dia'],
      ['stopped before it finished', 'faq-run-failed']
    ]
    for (const [msg, id] of cases) expect(faqForMessage(msg), msg).toBe(id)
    for (const [, id] of cases) expect(PAGE_OF.get(id)).toBe('troubleshooting')
  })
})

async function renderApp(): Promise<HTMLElement> {
  installMockBridge()
  const { container } = render(<App />)
  await screen.findByText('FASTag ready')
  await flush()
  return container
}

describe('help: in the app', () => {
  // P2a: Help is a side panel beside the view (GUI-DESIGN 2), no longer a
  // page in place of it; "Close Help" replaces "Back to FASTag".
  const setupView = (c: HTMLElement): HTMLElement => c.querySelector('.view[data-view="setup"]') as HTMLElement

  it('the Help button opens Getting started beside the view; Close Help returns focus to the Help button', async () => {
    vi.useFakeTimers({ shouldAdvanceTime: true })
    const c = await renderApp()
    const helpBtn = screen.getByRole('button', { name: 'Help' })
    helpBtn.focus()
    await click(helpBtn)
    expect(screen.getByRole('complementary', { name: 'Help' })).toBeDefined()
    expect(setupView(c).hidden).toBe(false)
    const nav = screen.getByRole('navigation', { name: 'Help pages' })
    expect(nav.querySelector('[aria-current="page"]')?.textContent).toBe('Getting started')
    expect(document.activeElement?.id).toBe('help-page-h')
    // The page is the main landmark, named by its heading.
    expect(screen.getByRole('main', { name: 'Getting started' })).toBeDefined()
    // Every section is named by its heading.
    for (const s of c.querySelectorAll('.help-page section')) {
      expect(document.getElementById(s.getAttribute('aria-labelledby')!)?.textContent).toBeTruthy()
    }
    // The page itself is named once, by the main landmark, not again by its article.
    expect(c.querySelector('.help-page')?.hasAttribute('aria-labelledby')).toBe(false)
    // A figure is named by its title.
    for (const svg of c.querySelectorAll('.help-page svg[role="img"]')) {
      expect(document.getElementById(svg.getAttribute('aria-labelledby')!)?.tagName).toBe('title')
    }
    await click(screen.getByRole('button', { name: 'Close Help' }))
    await act(async () => {
      vi.runAllTimers()
    })
    expect(screen.queryByRole('complementary', { name: 'Help' })).toBeNull()
    expect(setupView(c).hidden).toBe(false)
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'Help' }))
    vi.useRealTimers()
  })

  it.each(['hidden', 'disabled', 'removed'] as const)('closing Help recovers focus when its opener is %s', async (state) => {
    await renderApp()
    const opener = document.createElement('button')
    document.body.append(opener)
    opener.focus()
    act(() => openHelp())
    if (state === 'hidden') opener.hidden = true
    else if (state === 'disabled') opener.disabled = true
    else opener.remove()
    act(() => closeHelp())
    await act(async () => { await new Promise((resolve) => setTimeout(resolve, 0)) })
    expect(document.activeElement).toBe(screen.getByRole('button', { name: 'Help' }))
    opener.remove()
  })

  it('F1 opens Help, Esc closes it; ? typed in a field does not open it', async () => {
    const c = await renderApp()
    const out = document.getElementById('p-tag_length')!
    await act(async () => {
      fireEvent.keyDown(out, { key: '?' })
    })
    expect(screen.queryByRole('navigation', { name: 'Help pages' })).toBeNull()
    await act(async () => {
      fireEvent.keyDown(window, { key: 'F1' })
    })
    expect(screen.getByRole('navigation', { name: 'Help pages' })).toBeDefined()
    await act(async () => {
      fireEvent.keyDown(window, { key: 'Escape' })
    })
    expect(screen.queryByRole('navigation', { name: 'Help pages' })).toBeNull()
    expect(setupView(c).hidden).toBe(false)
  })

  it('? with Help open keeps the place; Back returns to the last place', async () => {
    let state = { page: '', target: null as { id: string } | null }
    function Probe(): null {
      const h = useHelp()
      state = { page: h.page, target: h.target }
      return null
    }
    await renderApp()
    render(<Probe />)
    await act(async () => openHelp('tags-gapped'))
    await act(async () => {
      fireEvent.keyDown(window, { key: '?' })
    })
    expect(state.target?.id).toBe('tags-gapped')
    await act(async () => openHelp('gloss-ms2'))
    await click(screen.getByRole('button', { name: /Back to Tags and gapped tags/ }))
    expect(state.target?.id).toBe('tags-gapped')
    act(() => helpBack())
    expect(state.target?.id).toBe('tags-gapped')
  })

  it('a field\'s ? shows its CLI option and default, and More in Help opens its settings entry; the form keeps its values', async () => {
    await renderApp()
    const tl = document.getElementById('p-tag_length') as HTMLInputElement
    await act(async () => {
      fireEvent.change(tl, { target: { value: '5' } })
    })
    showStep(3)
    await click(screen.getByRole('button', { name: 'About Seed length' }))
    const pop = screen.getByRole('dialog', { name: 'About Seed length' })
    expect(pop.textContent).toContain('-tag_length')
    expect(pop.textContent).toContain('Default: 3')
    await click(within(pop).getByRole('button', { name: 'More in Help' }))
    const entry = document.getElementById('param-tag_length') as HTMLDetailsElement
    expect(entry.open).toBe(true)
    expect(document.activeElement).toBe(entry.querySelector('summary'))
    expect(screen.getByRole('navigation', { name: 'Help pages' }).querySelector('[aria-current="page"]')?.textContent).toBe(
      'Settings reference'
    )
    // A page picked by hand starts at its top, with focus on its heading.
    await click(screen.getByRole('button', { name: 'Glossary' }))
    expect(document.activeElement?.id).toBe('help-page-h')
    expect(document.activeElement?.textContent).toBe('Glossary')
    await click(screen.getByRole('button', { name: 'Close Help' }))
    expect((document.getElementById('p-tag_length') as HTMLInputElement).value).toBe('5')
  })

  it('scrolls smoothly, unless the system asks for reduced motion', async () => {
    const scroll = vi.fn()
    Element.prototype.scrollIntoView = scroll
    for (const reduce of [false, true]) {
      // jsdom has no matchMedia.
      window.matchMedia = vi.fn(() => ({ matches: reduce }) as MediaQueryList)
      resetHelp()
      const { unmount } = render(<HelpView />)
      await act(async () => openHelp('tags-gapped'))
      expect(scroll).toHaveBeenLastCalledWith({ behavior: reduce ? 'auto' : 'smooth', block: 'start' })
      unmount()
    }
    // @ts-expect-error -- restore jsdom's absence of both
    delete window.matchMedia
    // @ts-expect-error -- see above
    delete Element.prototype.scrollIntoView
  })

  it('a digest no-call links to its troubleshooting entry', async () => {
    installMockBridge()
    render(
      <>
        <DigestPanel reports={[parseReport(nocallTsv, '/r/a.digest.tsv')]} errors={[]} onOpen={() => {}} />
        <HelpView />
      </>
    )
    await click(screen.getByRole('button', { name: /What this no-call means/ }))
    const entry = document.getElementById('faq-digest-low_resolution') as HTMLDetailsElement
    expect(entry.open).toBe(true)
    expect(entry.querySelector('summary')?.textContent).toMatch(/the fragment tolerance is in Da/)
  })
})

// Help state, read beside the App.
let probed = { open: false, target: null as { id: string } | null }
function HelpProbe(): null {
  const h = useHelp()
  probed = { open: h.open, target: h.target }
  return null
}
const helpButton = (): HTMLElement => screen.getByRole('button', { name: 'Help' })
const panelOpen = (): boolean => !!screen.queryByRole('navigation', { name: 'Help pages' })

describe('help: one page per screen, whichever way it opens', () => {
  it('F1, ? and the app bar\'s Help open the page of the step shown, not the last page seen', async () => {
    installMockBridge()
    await renderSetupApp()
    render(<HelpProbe />)
    const openers: [string, () => Promise<void>][] = [
      ['the app bar', () => click(helpButton())],
      ['F1', () => key({ key: 'F1' })],
      ['?', () => key({ key: '?' }, document.body)]
    ]
    for (const [, open] of openers) {
      // The last page seen is another one.
      await act(async () => openHelp('glossary'))
      await act(async () => closeHelp())
      await open()
      expect(panelOpen()).toBe(true)
      expect(probed.target?.id).toBe('files-inputs')
      await key({ key: 'Escape' }, document.body)
      expect(panelOpen()).toBe(false)
    }
  })

  it('in Results, Help opens the page of the tab shown, not a stored tab that is gone', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/old/run07.qc.tsv'] = qcTsv
    mock.nextPickReport = '/old/run07.qc.tsv'
    await renderColdApp(mock)
    render(<HelpProbe />)
    await goTo('results')
    await click(screen.getByRole('button', { name: 'Open report…' }))
    const selected = (): string | undefined => screen.getAllByRole('tab').find((t) => t.getAttribute('aria-selected') === 'true')?.textContent ?? undefined
    await waitFor(() => expect(selected()).toBe('QC'))
    // Export asks for the Tags tab, which this report has none of: QC stays shown.
    await act(async () => mock.emitMenu('export'))
    expect(screen.getAllByRole('tab').map((t) => t.textContent)).not.toContain('Tags')
    expect(selected()).toBe('QC')
    await click(helpButton())
    expect(probed.target?.id).toBe('workflow-run-qc')
  })
})

describe('search settings: one path from the button, the keys and the menu', () => {
  const box = (): HTMLElement | null => screen.queryByRole('combobox', { name: /Search parameters/ })
  const searchBtn = (): HTMLElement => screen.getByRole('button', { name: /Search settings…/ })
  const mod = isMac() ? { metaKey: true } : { ctrlKey: true }
  for (const [what, press] of [
    ['Cmd/Ctrl+K', () => key({ key: 'k', ...mod }, document.body)],
    ['/', () => key({ key: '/' }, document.body)]
  ] as const) {
    it(`${what} with Help open closes Help and opens the search; Esc returns to the Search button`, async () => {
      installMockBridge()
      await renderSetupApp()
      render(<HelpProbe />)
      await click(helpButton())
      expect(panelOpen()).toBe(true)
      await press()
      expect(panelOpen()).toBe(false)
      expect(box()).not.toBeNull()
      // Closing Help gives focus to no opener: the search input keeps it.
      await act(async () => { await new Promise((resolve) => setTimeout(resolve, 0)) })
      expect(document.activeElement).toBe(box())
      await act(async () => {
        fireEvent.keyDown(box()!, { key: 'Escape' })
      })
      await act(async () => { await new Promise((resolve) => setTimeout(resolve, 0)) })
      expect(box()).toBeNull()
      expect(document.activeElement).toBe(searchBtn())
    })
  }

  it('the native menu item with Help open does the same', async () => {
    const mock = installMockBridge()
    await renderSetupApp()
    await click(helpButton())
    await act(async () => mock.emitMenu('search-params'))
    expect(panelOpen()).toBe(false)
    expect(box()).not.toBeNull()
  })
})
