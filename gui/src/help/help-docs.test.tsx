// @ts-nocheck -- test-only file; uses node APIs outside the app tsconfig
// Help says what the docs say: each key claim of the Help pages is pinned to
// the sentence in README.md, doc/DESIGN-digest.md or doc/SPECIES-DETECTOR.md
// that it restates, so the two cannot drift apart unnoticed.
import { act, render } from '@testing-library/react'
import { readFileSync } from 'node:fs'
import { join } from 'node:path'
import { afterEach, describe, expect, it } from 'vitest'
import HelpView from './HelpView'
import { resetHelp, showHelpPage } from './link'
import { LANDING_TASK, taskById } from '../setup/tasks'
import { FAQ_BY_ID } from './faq'
import { textOf } from './search'

const repo = join(__dirname, '..', '..', '..')
const doc = (f: string): string => readFileSync(join(repo, f), 'utf8').replace(/\s+/g, ' ')

function pageText(page: string): string {
  resetHelp()
  act(() => showHelpPage(page))
  const { container, unmount } = render(<HelpView />)
  // Details bodies are in the DOM while closed, so textContent has them.
  const t = (container.textContent ?? '').replace(/\s+/g, ' ')
  unmount()
  return t
}

afterEach(() => resetHelp())

/// Words of the five-card Setup the wizard replaced.
const CARD_TERMS = ['Input card', 'Outputs card', 'Workflow card', 'Settings card', 'Apply last-used', 'Preset select']

describe('help vs docs', () => {
  it('describes the actual first-run task and existing results views', () => {
    expect(LANDING_TASK).toBe('export-tags')
    expect(taskById(LANDING_TASK)!.values).toEqual({ columns: ['res_conf'], threads: '0', extension: '3' })
    const start = pageText('start')
    expect(start).toContain('Generate tags, the default task')
    expect(start).toContain('tags from all input spectra and includes per-residue confidence')
    expect(start).toContain('Results opens on Tags')
    expect(start).toContain('Open results…')
    // QC remains available as an explicit optional workflow.
    expect(taskById('characterize')!.values).toMatchObject({ species_out: 'auto', extension: '2', digest_out: 'digest.tsv', label_out: 'label.tsv', alkylation_out: 'alkylation.tsv', glyco_out: 'auto' })
    // All spectra (1.16): no share is set, so the CLI default (all) applies.
    expect(taskById('characterize')!.values).not.toHaveProperty('subsample_fraction')
    expect(start).toContain('For run metrics, choose Run QC. For protease, labels, glycopeptides and species, choose Characterize a run')
    expect(start).toContain('Characterize reads all spectra and enables the species, digest, label, alkylation and glyco reports')
    expect(start).not.toContain('10% of the spectra')
    expect(start).toContain('opening on Overview')
    expect(start).not.toContain('Every other setting starts at')
    const files = pageText('files')
    expect(files).toContain('Glyco tab lists these spectra')
    expect(files).not.toContain('report has no tab')
  })

  const readme = doc('README.md')
  const digest = doc('doc/DESIGN-digest.md')
  const species = doc('doc/SPECIES-DETECTOR.md')
  const tagger = doc('src/FASTagger.cpp')

  // [doc text, sentence in the doc, page, sentence in Help]
  const claims: [string, string, string, string][] = [
    [tagger, 'use_compl ? 3 : 2', 'results', 'This component is omitted when the spectrum has no complementary pairs'],
    [tagger, 'pair shares one score', 'results', 'That step counts once in Mean conf., even though its score appears twice in the residue list'],
    [readme, '`auto` reads the activation of mzML and Thermo .raw input', 'tags', 'Automatic selection uses the activation information of mzML and Thermo .raw files'],
    [readme, 'or no call on a Da tolerance or below 175 C-terminal tag ends', 'digest', 'The label call needs at least 175 counted C-terminal ends and a ppm tolerance'],
    [readme, 'A run whose tags mostly come from ion-trap MS2 tagged at 0.5 Da (the per-analyser tolerance, the default) counts as a Da tolerance', 'digest', 'A run whose tags come mostly from ion-trap spectra tagged at 0.5 Da'],
    [readme, 'The 304.2 Da mass is written `TMTpro/iTRAQ8`', 'digest', 'a call at that mass reads TMTpro/iTRAQ8'],
    [readme, '`decoy_qvalue` are not calibrated', 'species', 'neither its calls nor its decoy q-values are calibrated error guarantees'],
    [readme, 'The E-value ranks tags; it is not a calibrated expected count.', 'results', 'The E-value ranks tags; it is not an error rate, and its value does not tell you how many such tags arise by chance'],
    [readme, 'so it can exceed `-max_evalue`; divide by the penalty for the raw E-value', 'results', 'divide it by the gap penalty (100 by default) to compare it with the cutoff'],
    [readme, '`-out run.tags.tsv` gives `run.tags.species.tsv` and `run.tags.glyco.tsv`', 'files', '<name>.tags.species.tsv'],
    [readme, 'is the ranking value, E × `-gap_penalty`', 'tags', 'the E-value printed for it includes that factor'],
    [readme, 'gapped tags take **95% of rank-1 slots while being 3.6x less likely to be correct**', 'tags', 'a gapped tag was the top-ranked tag in 95 % of simulated spectra, yet a top-ranked gapped tag was 3.6 times less likely to be correct'],
    [readme, 'with up to eight spellings', 'tags', 'At most eight spellings'],
    [readme, 'on an ion-trap file, 20 ppm returned 3,007 tags where 0.3 Da returned 824,959', 'troubleshooting', '20 ppm gave 3,007 tags and 0.3 Da gave 824,959'],
    [digest, '`gapped == 0` and `evalue <= 1`', 'digest', 'Only tags without a gap and with an E-value of at most 1 are counted'],
    [digest, '(0.008 Da, `TERMINUS_WINDOW_DA`)', 'digest', 'within 0.008 Da'],
    [readme, 'C counts at its carbamidomethyl mass (160.03065 Da', 'digest', 'C counts at its carbamidomethyl mass (160.031 Da)'],
    [readme, 'Each protease model, mixed with 5 % background', 'digest', 'Each model is mixed with 5 % of a background'],
    [digest, '(100, `TAG_MIN`)', 'digest', 'The N-terminal ends are used only when there are at least 100 of them'],
    [digest, 'the runner-up is the best model of **another class**', 'digest', 'The runner-up is the best model of another class of protease'],
    [digest, 'K+TMT, K+TMTpro, K+iTRAQ4 and K+8 added to K, R+10 left out', 'digest', 'heavy R (Arg10) is left out of the protease counts'],
    [readme, 'first-peak rule needs no metadata', 'troubleshooting', 'so it also works when the file has no instrument information'],
    [species, 'Only ungapped tags count.', 'species', 'Only tags without a gap count by default'],
    [species, 'A tag supports a taxon only if EVERY one of its k-mers is in that taxon', 'species', 'A tag supports an organism only if every one of its pieces occurs in that organism'],
    [readme, 'A taxon needs at least 5 supporting spectra to be tested', 'species', 'with at least 5 spectra are listed, at most 50'],
    [readme, 'showing at most 50 rows', 'species', 'at most 50'],
    [readme, 'admitting gapped tags drops the true genus from rank 1 to rank 20', 'species', 'moved the true genus from rank 1 to rank 20'],
    [species, '| Eclipse ion-trap | Homo | **2** | **38** |', 'species', 'pushed Homo from rank 2 to rank 38'],
    [species, 'Reduced reference = genus/family only.', 'species', 'Genus or family, not species.'],
    [readme, '`q` is a ranking aid, not a calibrated FDR', 'species', 'Neither is a calibrated false discovery rate'],
    [readme, 'hits can outrank the true genus (q stays the better guide there)', 'species', 'there the q-value is the better guide'],
    [readme, '`q_db` is conservative at `<= 0.02`', 'results', 'q_db at 0.02 or below was higher than the real chance rate (on the safe side)'],
    [digest, '`<L>.count` = `near(n, m) + near(c, m)`', 'digest', 'The count adds the N-term and C-term flanks'],
    [readme, 'Each length is tagged, scored and capped by `-max_tags` exactly as on its own', 'results', 'each length has its own limit of 50'],
    [readme, '**underestimates the true false-match rate ~1.6x at 0.05–0.1**', 'results', 'at 0.05 to 0.1 the real rate was about 1.6 times higher'],
    [readme, 'The `residues` column counts localized spectra only.', 'workflows', 'count localized spectra only'],
    [readme, '| `localized` | spectra whose gap the fragments place on one site class (the sum of `residues`) |', 'workflows', 'the site columns of a row add up to its Localized count'],
    // Owner decisions 2026-11-29: QC reference values with their source, the
    // 200-spectrum species display rule, 3 proteins per tag.
    [readme, 'centroided conversions: 0.7-10% vs 25-78%', 'workflows', '0.7–10 % from profile MS2, 25–78 % from centroided MS2'],
    // 1.21: a constant, no longer an option.
    [doc('src/CliParam.h'), 'SPECIES_CALL_MIN_UNITS = 200;', 'species', 'Below the minimum the species call needs (200 spectra with taxon evidence'],
    [doc('doc/MANUAL.md'), '(which the app sets to 3)', 'results', 'a run of this app lists up to 3 proteins per tag']
  ]

  for (const [text, inDoc, page, inHelp] of claims) {
    it(`${page}: "${inHelp}"`, () => {
      expect(text).toContain(inDoc)
      expect(pageText(page)).toContain(inHelp)
    })
  }

  // PR #391: a .mzML.gz is tagged beside its index pass only when the code's
  // gate lets it; Help names the settings of the app that make the run wait.
  it('files: says when tagging of a .mzML.gz waits for the pass', () => {
    expect(doc('src/FASTag.cpp')).toContain('bool gz_live = gz_in && !mgf_in && out_spectra.empty() && !compl_auto && ion_mode != FASTag::IonSeries::Mode::AUTO &&')
    expect(readme).toContain('For an mzML whose spectrumList states its count')
    expect(readme).toContain('runs with `-out_spectra`, runs whose probes measure the spectra before tagging (`-complement_window auto`, which `-fragment_tolerance_unit Da` implies, and `-ion_series auto`)')
    const files = pageText('files')
    expect(files).toContain('For an mzML whose spectrum list states how many spectra it holds, tagging starts while that pass is still running.')
    expect(files).toContain('It waits for the pass when Ion series is “auto”, when Complement window is auto (as it is when left empty with a fragment tolerance in Da), and when Spectra with tags is checked.')
  })
})

describe('settings groups in Help', () => {
  it('every topic link is keyed by a current group title and points at a Help section', async () => {
    const { SECTION_TOPIC, PAGE_OF } = await import('./HelpView')
    const { SECTIONS } = await import('../paramLayout')
    const titles = new Set(SECTIONS.map((s) => s.title))
    for (const [title, [to]] of Object.entries(SECTION_TOPIC)) {
      expect(titles.has(title), title).toBe(true)
      expect(PAGE_OF.has(to), `${title} -> ${to}`).toBe(true)
    }
  })

  it('no Help text names the groups or tasks of the old Setup', async () => {
    const { PAGES } = await import('./content')
    const { renderToStaticMarkup } = await import('react-dom/server')
    const text = PAGES.flatMap((p) => p.sections.map((s) => renderToStaticMarkup(<>{s.body}</>))).join('\n')
    for (const old of ['Sequence matching', 'Reports › ', 'Open results / inspect spectra', 'Batch QC vs SDRF', 'Starting from', ...CARD_TERMS])
      expect(text, old).not.toContain(old)
  })

  // The Setup wizard (doc/GUI-SETUP-WIZARD.md) has steps, not cards: no
  // source file of the app may name the cards again.
  it('no source file names a card of the old Setup', async () => {
    const files = import.meta.glob(['../**/*.tsx', '../**/*.ts', '!../**/*.test.ts', '!../**/*.test.tsx'], { query: '?raw', import: 'default', eager: true }) as Record<string, string>
    expect(Object.keys(files).length).toBeGreaterThan(50)
    const hits = Object.entries(files).flatMap(([f, src]) => CARD_TERMS.filter((t) => src.includes(t)).map((t) => `${f}: ${t}`))
    expect(hits).toEqual([])
  })
})

// 1.16.5 UI test, B-4: the packed taxonomy index. Each fact is pinned to the
// sentence of CHANGELOG.md or README.md it restates.
describe('the packed taxonomy index (1.16.5)', () => {
  it('the missing decoy settings file leads to the taxonomy entry, a failed write does not', async () => {
    const { faqForMessage } = await import('./faq')
    expect(faqForMessage("-species_call decoy: no shipped species_call.tsv in '/x/taxonomy'")).toBe('faq-species-reference')
    expect(faqForMessage('Cannot open output file /read-only/species_call.tsv for writing.')).toBe('faq-cannot-write')
  })
  const entry = (id: string): string => {
    const faq = FAQ_BY_ID.get(id)!
    return textOf([faq.symptoms, ...faq.causes, ...faq.fixes]).replace(/\s+/g, ' ')
  }
  const changelog = doc('CHANGELOG.md')
  const readme = doc('README.md')
  it('no entry says the index is a separate download or missing from the Windows app', () => {
    for (const id of ['faq-species-reference', 'faq-windows-install', 'faq-taxonomy-cache']) {
      expect(entry(id)).not.toMatch(/ships without the index|separate download/)
    }
  })
  it('names the cache folders, the override and the sizes the docs give', () => {
    const t = entry('faq-taxonomy-cache')
    for (const [inDoc, inFaq] of [
      ['`~/Library/Caches/de.openms.fastag/taxdb`', '~/Library/Caches/de.openms.fastag/taxdb'],
      ['`$XDG_CACHE_HOME` or `~/.cache` + `de.openms.fastag/taxdb`', '~/.cache/de.openms.fastag/taxdb'],
      ['`%LOCALAPPDATA%\\de.openms.fastag\\taxdb`', '%LOCALAPPDATA%\\de.openms.fastag\\taxdb'],
      ['`FASTAG_TAXDB_CACHE` overrides it, `off` decodes in memory', 'Set it to off to unpack the index in memory'],
      ['219 MB at zstd level 12 for the 1.14 GB `tax_k7.taxdb`', 'tax_k7.ftz, 219 MB'],
      ['A folder that cannot be used falls back to decoding in memory, with a log line', 'When the folder cannot be used, FASTag unpacks in memory and says so in the log'],
      ['concurrent first runs unpack once', 'If several runs start at the same time, only one unpacks the index'],
      ['(`FASTAG_TAXDB_CACHE_WAIT`, 300 s)', 'for up to 5 minutes']
    ]) {
      expect(changelog).toContain(inDoc)
      expect(t).toContain(inFaq)
    }
  })
  it('says what uninstall on Windows keeps, as README.md does', () => {
    expect(readme).toContain('| `%LOCALAPPDATA%\\de.openms.fastag\\taxdb` | only with "Delete app data" |')
    expect(readme).toContain('| The same, in a folder `FASTAG_TAXDB_CACHE` names | that folder | no, unless it lies inside the app data folders above')
    expect(entry('faq-taxonomy-cache')).toContain('a folder you set with FASTAG_TAXDB_CACHE outside them is not removed')
    expect(entry('faq-windows-install')).toContain('the unpacked index (%LOCALAPPDATA%\\de.openms.fastag\\taxdb, 1.14 GB) unless you tick Delete app data')
    expect(readme).toContain('the installed app takes about 0.6 GB')
    expect(entry('faq-windows-install')).toContain('About 0.6 GB')
  })
})

// 1.16.5 UI test: doc/MANUAL.md covers Batch, Presets and Database reduction
// (B m3), and names the census columns as the Triage table does (B m1, m2).
describe('doc/MANUAL.md', () => {
  const manual = readFileSync(join(repo, 'doc', 'MANUAL.md'), 'utf8')
  const reportTable = readFileSync(join(repo, 'gui', 'src', 'results', 'ReportTable.tsx'), 'utf8')
  it('has the Database reduction, Batch and Presets sections', () => {
    for (const h of ['Database reduction', 'Batch runs', 'Presets and remembered settings']) expect(manual).toMatch(new RegExp(`^## \\d\\. ${h}$`, 'm'))
  })
  it('names each census column by the label the Triage table gives it, with its file name', () => {
    for (const col of ['max_len', 'res_cover', 'tic', 'xrea']) {
      const label = new RegExp(`\\b${col}: \\{ label: '([^']+)'`).exec(reportTable)?.[1]
      expect(label, col).toBeTruthy()
      expect(manual, col).toContain(`| **${label}** | \`${col}\` |`)
    }
  })
  it('names no command-line flag as an instruction outside code', () => {
    expect(manual.replace(/`[^`]*`/g, '')).not.toMatch(/(?:^|\s)-[a-z]+_[a-z_]+\b/m)
  })
})
