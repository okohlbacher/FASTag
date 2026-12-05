// #175: the 8 findings of the 1.16.5 UI test that the integration re-run
// found partly fixed (output/ui-test-1.16.5/RETEST.md), one test each.

import { act, fireEvent, render, screen, waitFor, within } from '@testing-library/react'
import { describe, expect, it } from 'vitest'
import DigestPanel from './DigestPanel'
import SpeciesPanel from './SpeciesPanel'
import { columnLabel, columnTitle, confPct } from './ResultsTable'
import { parseReport } from './digestReport'
import { installMockBridge } from './testing/mockBridge'
import { chooseTask, click, flush, pickSingle, renderApp, renderColdApp, showStep } from './testing/render'
import { parseProbe } from './inspector/probe'
import { preStartChecks } from './inspector/checks'
import { prose, qcTiles } from './results/qcModel'
import { qcSummary } from './results/ReportTable'
import { commonName } from './results/commonNames'
import { taskById } from './setup/tasks'
import digestTsv from './fixtures/digest.tsv?raw'
import labelTsv from './fixtures/label.tsv?raw'
import iontrapProbe from './fixtures/probe/iontrap.probe.jsonl?raw'
import velosQc from './fixtures/cli-dev/pxd000001-qc/run.qc.tsv?raw'
import ecoliQc from './fixtures/cli-dev/ecoli-run-qc/run01.qc.tsv?raw'
import checksSrc from './inspector/checks.ts?raw'
import overviewSrc from './results/overview.ts?raw'
import paramUiSrc from './paramUi.ts?raw'
import paramLayoutSrc from './paramLayout.ts?raw'
import speciesSrc from './SpeciesPanel.tsx?raw'
import helpSrc from './help/content.tsx?raw'

describe('#175 B-3: the Digest tab exports its rows', () => {
  it('each report section has a filter and Export shown rows…, which writes the rows shown', async () => {
    const mock = installMockBridge()
    mock.nextPickOutput = '/d/a.digest.rows_shown.tsv'
    render(<DigestPanel reports={[parseReport(digestTsv, '/d/a.digest.tsv'), parseReport(labelTsv, '/d/a.label.tsv')]} errors={[]} onOpen={() => {}} />)
    const raws = [...document.querySelectorAll<HTMLElement>('details.raw')]
    expect(raws).toHaveLength(2)
    for (const r of raws) expect(within(r).getByRole('button', { name: 'Export shown rows…' })).toBeDefined()
    const digest = raws[0]
    const n = digest.querySelectorAll('tbody tr').length
    const filter = within(digest).getByRole('searchbox')
    await act(async () => {
      fireEvent.change(filter, { target: { value: 'call' } })
    })
    const shown = digest.querySelectorAll('tbody tr').length
    expect(shown).toBeGreaterThan(0)
    expect(shown).toBeLessThan(n)
    await click(within(digest).getByRole('button', { name: 'Export shown rows…' }))
    await waitFor(() => expect(mock.summaryWrites).toHaveLength(1))
    const lines = mock.summaryWrites[0].text.trim().split('\n')
    expect(lines[0]).toBe('section\tkey\tvalue\tn\tdescription')
    expect(lines).toHaveLength(shown + 1)
    // The rows the filter shows, in their order: section, key and value as the table has them.
    const dom = [...digest.querySelectorAll('tbody tr')].map((tr) => [...tr.querySelectorAll('td')].slice(0, 3).map((td) => td.textContent))
    expect(lines.slice(1).map((l) => l.split('\t').slice(0, 3))).toEqual(dom)
    // n as the file writes it: "-" where the table shows "–".
    const ns = [...digest.querySelectorAll('tbody tr')].map((tr) => tr.querySelectorAll('td')[3].textContent!.replace('–', '-'))
    expect(lines.slice(1).map((l) => l.split('\t')[3])).toEqual(ns)
  })
})

describe('#175 B-5 D4: the Identifiability triage Settings card says what its fields wait for', () => {
  it('no Identifications: the card names ID q-value and Triage E-value, and Add Identifications opens the input', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Identifiability triage')
    await act(async () => showStep(3))
    const card = document.querySelector<HTMLElement>('#step-3 .settings')!
    const note = card.querySelector<HTMLElement>('.settings-wait')
    expect(note?.textContent).toMatch(/^ID q-value and Triage E-value wait for Identifications in Inputs: they show here once it has its file\./)
    await click(within(note!).getByRole('button', { name: 'Add Identifications' }))
    await flush()
    expect(document.activeElement?.id).toBe('p-census_ids')
  })
})

describe('#175 C-M5: the confidence columns of the Tags table on one scale', () => {
  it('Min. and Mean conf. read in percent, as Residue conf. (%)', () => {
    expect([columnLabel('min_conf'), columnLabel('mean_conf'), columnLabel('res_conf')]).toEqual(['Min. conf. (%)', 'Mean conf. (%)', 'Residue conf. (%)'])
    expect(confPct('0.636')).toBe('63.6')
    expect(confPct('1')).toBe('100.0')
    expect(confPct('-')).toBe('-')
    expect(confPct('0x1')).toBe('0x1')
    expect(confPct('.5')).toBe('50.0')
    expect(columnTitle('min_conf')).toMatch(/in percent, on the scale of Residue conf\. \(%\); the file holds it from 0 to 1/)
  })
})

describe('#175 C-m1: the input check, in plain words', () => {
  it('the source is "the input check", the preset is "suggested", and a value of Ion series is quoted', async () => {
    const r = preStartChecks({ input: '/data/run01.mzML', values: { fragment_tolerance: '0.3', fragment_tolerance_unit: 'Da' }, supported: true, probe: parseProbe(iontrapProbe) })
    expect(r.detected?.source).toBe('the input check')
    expect(r.checks.every((c) => !c.source || !/probe/.test(c.source))).toBe(true)
    expect(r.checks.find((c) => c.id === 'electron')!.detail).toMatch(/With Ion series “by”, FASTag reads them as b\/y ions/)
    const mock = installMockBridge()
    mock.cliOptions = { options: [...mock.cliOptions.options, 'probe_input'], ok: true, detail: '' }
    mock.probeOutputs['/data/run01.mzML'] = iontrapProbe
    await renderApp(mock)
    await pickSingle(mock, '/data/run01.mzML')
    await flush()
    const line = document.querySelector<HTMLElement>('p.detected')!.textContent ?? ''
    expect(line).toMatch(/Ion trap CID 0\.5 Da suggested \(from the input check\)/)
    expect(line).not.toMatch(/detected|the probe/)
  })

  it('every text that names a value of Ion series or Hybrid ion series quotes it (the ETD, hybrid and collisional checks too)', () => {
    // The user-facing sources of these texts, comments left out.
    const sources: Record<string, string> = { checksSrc, overviewSrc, paramUiSrc, paramLayoutSrc, speciesSrc, helpSrc }
    // Any case ("under ion series auto"), and the values in brackets of the two fields' own help.
    const bare = /\b(?:hybrid ion series|ion series)(?: to| set to)? (?:auto|cz|by|both)\b|\buse (?:auto|cz|by|both)\b|hybrid both\b|ion series: (?:auto|cz|by|both)\b/i
    const field = (name: string): string => paramUiSrc.slice(paramUiSrc.indexOf(`  ${name}: {`), paramUiSrc.indexOf('\n  },', paramUiSrc.indexOf(`  ${name}: {`)))
    for (const name of ['ion_series', 'ion_series_hybrid']) expect(field(name), name).not.toMatch(/\((?:auto|both|by|cz|ax)\)/)
    for (const [name, src] of Object.entries(sources)) {
      const code = src.split('\n').filter((l) => !/^\s*(\/\/|\/?\*)/.test(l))
      expect(code.filter((l) => bare.test(l)), name).toEqual([])
    }
  })
})

describe('#175 C-m2: common names beside the scientific ones', () => {
  it('Homo (humans) in the headline and the table; a taxon not listed has none', () => {
    expect(commonName('Homo')).toBe('humans')
    expect(commonName('Escherichia')).toBeNull()
    // A genus is named for the whole genus, not one species in it.
    expect(commonName('Canis')).toBe('wolves, dogs, coyotes and jackals')
    const report = {
      path: '/x.species.tsv',
      empty: false,
      taxa: [
        { rank: 'genus', taxid: 9605, name: 'Homo', observed: 900, adjusted: 900, expected: 0.6, logP: -17, q: 1e-8 },
        { rank: 'genus', taxid: 561, name: 'Escherichia', observed: 300, adjusted: 300, expected: 0.6, logP: -10, q: 1e-4 }
      ]
    }
    render(<SpeciesPanel report={report} enabled tooShort={null} contributed={null} totalMs2={null} />)
    const head = document.querySelector<HTMLElement>('section[aria-label="Taxon ranking"] .headline')!
    // The taxon itself stays the report's name (the replay oracle reads it).
    expect(head.querySelector('.taxon')!.textContent).toBe('Homo')
    expect(head.querySelector('.call')!.textContent).toContain('Homo (humans)')
    const rows = screen.getAllByRole('row').slice(1)
    expect(rows[0].textContent).toContain('Homo (humans)')
    expect(rows[1].textContent).not.toMatch(/\(/)
  })
})

describe('#175 C-m7: the QC tooltips in the page notation', () => {
  it('≤ for <=, a space before %, a timestamp without T', () => {
    expect(prose('a tag at E <= 0.01, in at least 20% of them; started 2010-02-22T16:21:17Z.')).toBe('a tag at E ≤ 0.01, in at least 20 % of them; started 2010-02-22 16:21:17 UTC.')
    // A file name keeps its characters; a timestamp keeps its fraction.
    expect(prose('The spectra were read from Run<=5%20-2026-11-30T13:00:00Z.mzML.')).toBe('The spectra were read from Run<=5%20-2026-11-30T13:00:00Z.mzML.')
    expect(prose('Started 2026-11-30T13:00:00.124Z.')).toBe('Started 2026-11-30 13:00:00.124 UTC.')
    expect(prose('The spectra were read from sample 20%.mzML.')).toBe('The spectra were read from sample 20%.mzML.')
    expect(prose('The spectra were read from 2026-11-30T13:00:00Z.mzML.')).toBe('The spectra were read from 2026-11-30T13:00:00Z.mzML.')
    const rows = velosQc
      .split('\n')
      .slice(1)
      .filter((l) => l.trim())
      .map((l) => {
        const [sec, key, value, n, desc] = l.split('\t')
        return { sec, key, value, n, desc }
      })
    // No option names in any QC tooltip (the wording rule): the tiles' and
    // every All values row's sentence.
    for (const r of rows) expect(prose(r.desc), r.key).not.toMatch(/(^|[\s(])-[a-z][a-z_]+/)
    // Both real QC fixtures, the auto-complement one too (round 2 of the follow-up).
    for (const line of ecoliQc.split('\n').slice(1).filter((l) => l.trim())) {
      const desc = line.split('\t')[4] ?? ''
      expect(prose(desc), line.split('\t')[1]).not.toMatch(/(^|[\s(])-[a-z][a-z_]+/)
    }
    expect(prose('The complement window in force was 0.17 Da (-complement_tolerance_unit auto).')).not.toContain('-complement_tolerance_unit')
    // A whole "… under -option value." sentence: the Settings label and choice.
    expect(prose('Profile MS2 was centroided under -pick_profile legacy.')).toBe(
      'Centroid profile spectra: Legacy (FASTag centroids the profile MS2 of mzPeak input; mzML and MGF are tagged as read).'
    )
    expect(prose('Profile MS2 was centroided under -pick_profile off.')).toBe('Centroid profile spectra: Off (FASTag did not centroid profile MS2).')
    expect(prose('MS2 spectra were read under -ion_series by.')).toBe('Ion series: b/y ions.')
    expect(prose('Precursors without a charge were tagged under -unknown_charge assume2.')).toBe('Precursors without a charge: Assume 2+.')
    // After the CLI's connecting words, inside a sentence; no value taken that is no choice.
    expect(prose('The measured window was below -complement_tolerance, the lower bound.')).toBe('The measured window was below Complement tolerance, the lower bound.')
    expect(prose('Below -complement_tolerance for this run.')).toBe('Below Complement tolerance for this run.')
    // A file name with an option-like word, and what is no option of the app: as they are.
    expect(prose('The spectra were read from /tmp/my -pick_profile off.mzML.')).toBe('The spectra were read from /tmp/my -pick_profile off.mzML.')
    expect(prose('The spectra were read from /data/Study -in sample.mzML.')).toBe('The spectra were read from /data/Study -in sample.mzML.')
    expect(prose('pH -1.5 and a -not_an_option')).toBe('pH -1.5 and a -not_an_option')
    const titles = qcTiles(rows, qcSummary(rows)).map((t) => t.title ?? '').join(' ')
    expect(titles).not.toMatch(/<=|\d%|\dT\d/)
    expect(titles).toContain('Started 2010-06-15 19:01:07 UTC.')
  })
})

describe('#175 C-m12: the Characterize Settings line says why all spectra', () => {
  it('no "on a share"', () => {
    const help = taskById('characterize')!.help['subsample']
    expect(help).toBe('All spectra, so that enough cysteines vote.')
  })
})

describe('#175 C-m14: the ProForma and USI columns say what they hold, in view', () => {
  it('on Outputs & run of Generate tags', async () => {
    const mock = installMockBridge()
    await renderColdApp(mock)
    await chooseTask('Generate tags')
    // 1.21: ProForma is one of the Extra columns of Settings (-columns), by name.
    await act(async () => showStep(3))
    expect(document.getElementById('p-columns-proforma')!.closest('label')!.textContent).toMatch(/ProForma/)
    await act(async () => showStep(4))
    expect(document.getElementById('out-proforma')).toBeNull()
    expect(document.getElementById('out-usi_collection-d')!.textContent).toBe("Each spectrum as a Universal Spectrum Identifier, with the data set's accession (a placeholder until it has one).")
  })
})
