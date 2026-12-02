// The Run QC row of the Overview (runQcTiles.ts, OverviewPanel): its tiles
// open the QC tab at their section, a missing value says why in the tile
// and its tooltip, the PSM estimate is labelled, and no tile is coloured as
// good or poor (owner decision 2). The QC page has the sections they open.

import { cleanup, render, screen, within } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import { installMockBridge } from '../testing/mockBridge'
import { click } from '../testing/render'
import { buildOverview } from './overview'
import OverviewPanel from './OverviewPanel'
import ReportTable from './ReportTable'
import { PSM_KEYS } from './runQcTiles'
import { QC_SECTION } from './tileLinks'
import pxd from '../fixtures/cli-dev/pxd000001-qc/run.qc.tsv?raw'

const V4 = pxd.replace('qc\tqc_version\t3', 'qc\tqc_version\t4') +
  'qc\ttic_area\t4568737535807.213\t7534\tThe area under the TIC.\n' +
  'qc\tbase_peak_intensity_max\t1748255104\t7534\tThe highest base peak intensity.\n' +
  'qc\thalf_tic_median_ms2\t0.0568\t6103\tThe median half-TIC of the MS2 spectra.\n'
const RUN5 = 'qc\trun_duration\t4716\t132\tThe run duration.\nqc\tms2_rate\t1.5267\t120\tr\nqc\tempty_ms2\t0\t120\te\nqc\tpeak_density_median_ms2\t25\t120\tp\nqc\tinjection_time_median_ms1\t12.5\t11\ti\nqc\tinjection_time_median_ms2\t54\t120\ti\nqc\tcycle_time_median_ms1\t6.6\t11\tc\n'
const PSM = `qc\t${PSM_KEYS.cls}\tFTMS\t6103\tThe class.\nqc\t${PSM_KEYS.count}\t2100\t6103\tThe estimated PSMs.\nqc\t${PSM_KEYS.low}\t1800\t6103\tlow\nqc\t${PSM_KEYS.high}\t2500\t6103\thigh\nqc\t${PSM_KEYS.validated}\t0\t-\tNot validated.\n`
const model = (qc: string) => buildOverview({ log: ['6103 MS2 spectra, 100 tags'], reports: [], species: null, census: null, instrument: null, params: { qc_out: '/d/r.qc.tsv' }, qc })
const row = (): HTMLElement => screen.getByRole('list', { name: 'Run QC' })
const tile = (name: string): HTMLElement => within(row()).getByRole('region', { name })
const panel = (qc: string, tabs: Parameters<typeof OverviewPanel>[0]['tabs'] = ['overview', 'qc'], onOpen = vi.fn(), workflowId: string | null = 'run-qc') =>
  render(<OverviewPanel overview={model(qc)} input="/d/a.mzML" busy={false} onAction={vi.fn()} params={{ qc_out: '/d/r.qc.tsv' }} workflowId={workflowId} tabs={tabs} onOpen={onOpen} />)

describe('the Run QC row', () => {
  it('shows the tiles with their values, under the heading Run QC', () => {
    panel(V4)
    expect(screen.getByText('Run QC', { selector: 'p' })).toBeDefined()
    expect(within(tile('Strong tag (E ≤ 0.01)')).getByText('48.9 %')).toBeDefined()
    expect(within(tile('Precursor charge')).getByText('2+ 61.4 % · 3+ 32.0 %')).toBeDefined()
    expect(within(tile('Instrument')).getByText('LTQ Orbitrap Velos')).toBeDefined()
    expect(within(tile('Instrument')).getByText(/serial Slot 144/)).toBeDefined()
    expect(within(tile('Ion current')).getByText('4.57 × 10¹²')).toBeDefined()
    expect(within(tile('Spectrum type')).getByText('Not counted')).toBeDefined()
  })

  it('each tile has a keyboard-reachable button that opens the QC tab at its section', async () => {
    const onOpen = vi.fn()
    panel(V4, ['overview', 'qc'], onOpen)
    const b = within(tile('Precursor charge')).getByRole('button', { name: 'Precursor charge: open the QC tab' })
    b.focus()
    expect(document.activeElement).toBe(b)
    await click(b)
    expect(onOpen).toHaveBeenLastCalledWith({ tab: 'qc', sections: [QC_SECTION.charge] })
    await click(within(tile('Ion current')).getByText('4.57 × 10¹²'))
    expect(onOpen).toHaveBeenLastCalledWith({ tab: 'qc', sections: [QC_SECTION.ion] })
    await click(within(tile('Isobaric kit')).getByRole('button', { name: /open the QC tab/ }))
    expect(onOpen).toHaveBeenLastCalledWith({ tab: 'qc', sections: [QC_SECTION.reporters] })
    await click(within(tile('Instrument')).getByRole('button', { name: /open the QC tab/ }))
    expect(onOpen).toHaveBeenLastCalledWith({ tab: 'qc', sections: [QC_SECTION.summary] })
  })

  it('without a QC tab no tile is a link', () => {
    panel(V4, ['overview', 'results'])
    expect(within(row()).queryAllByRole('button')).toHaveLength(0)
  })

  it('a value the report does not give is muted and says why, visibly and in the tooltip', () => {
    panel(pxd)
    const t = tile('Ion current')
    const v = within(t).getByText('n/a')
    expect(v.className).toMatch(/muted/)
    expect(within(t).getByText('not in this report')).toBeDefined()
    // The tooltip is on the value and the line, not on the whole tile (a screen reader would read it as the tile's description).
    expect(t.getAttribute('title')).toBeNull()
    expect(within(t).getByText('n/a').getAttribute('title')).toMatch(/no ion current rows/)
    expect(within(tile('Spectrum type')).getByText('the report does not count it for this input')).toBeDefined()
    expect(within(tile('Spectrum type')).getByText('Not counted').getAttribute('title')).toMatch(/not counted for this run/)
  })

  it('the PSM estimate is a tile only with its rows, with its interval and its label', () => {
    const { unmount } = panel(V4)
    expect(within(row()).queryByRole('region', { name: 'PSM estimate' })).toBeNull()
    unmount()
    panel(V4 + PSM)
    const t = tile('PSM estimate')
    expect(within(t).getByText('2,100')).toBeDefined()
    expect(within(t).getByText('estimate, opt-in')).toBeDefined()
    expect(within(t).getByText('90 % interval 1,800 to 2,500 · development calibration')).toBeDefined()
  })

  it('the run tiles open the Run section, which holds the same values', async () => {
    const onOpen = vi.fn()
    panel(V4 + RUN5, ['overview', 'qc'], onOpen)
    expect(within(tile('Run duration')).getByText('1 h 19 min')).toBeDefined()
    expect(within(tile('Injection time (median)')).getByText('MS1 12.5 ms · MS2 54 ms')).toBeDefined()
    await click(within(tile('Run duration')).getByRole('button', { name: /open the QC tab/ }))
    expect(onOpen).toHaveBeenLastCalledWith({ tab: 'qc', sections: [QC_SECTION.run] })
    cleanup()
    const mock = installMockBridge()
    mock.reportFiles['/d/run.qc.tsv'] = V4 + RUN5
    render(<ReportTable kind="qc" path="/d/run.qc.tsv" />)
    await screen.findByLabelText('QC summary')
    const sec = screen.getByRole('region', { name: 'Run' })
    expect(document.getElementById(QC_SECTION.run)?.textContent).toBe('Run')
    expect(within(sec).getByText('1 h 19 min')).toBeDefined()
    expect(within(sec).getByText('6.6 s')).toBeDefined()
    // Said there: not again among the values.
    expect(screen.queryByText('Run duration', { selector: 'summary *, details dt' })).toBeNull()
  })

  it('the PSM tile opens a section of the QC page that holds the same values', async () => {
    const onOpen = vi.fn()
    panel(V4 + PSM, ['overview', 'qc'], onOpen)
    await click(within(tile('PSM estimate')).getByRole('button', { name: 'PSM estimate: open the QC tab' }))
    expect(onOpen).toHaveBeenLastCalledWith({ tab: 'qc', sections: [QC_SECTION.psm] })
    const mock = installMockBridge()
    mock.reportFiles['/d/run.qc.tsv'] = V4 + PSM
    cleanup()
    render(<ReportTable kind="qc" path="/d/run.qc.tsv" />)
    await screen.findByLabelText('QC summary')
    expect(document.getElementById(QC_SECTION.psm)?.textContent).toMatch(/PSM estimate/)
    const sec = screen.getByRole('region', { name: 'PSM estimate' })
    expect(within(sec).getByText('2,100')).toBeDefined()
    expect(within(sec).getByText('1,800 to 2,500')).toBeDefined()
    expect(within(sec).getByText('FTMS')).toBeDefined()
  })

  it('has no verdict: no flagged, warning or call state on any tile', () => {
    panel(V4 + PSM)
    for (const li of within(row()).getAllByRole('region')) {
      expect(li.className).not.toMatch(/tone-(low|call|nocall)|warn|flag/)
      expect(li.textContent).not.toMatch(/\b(good|poor|bad|pass|fail)\b/i)
      for (const e of li.querySelectorAll('[title]')) expect(e.getAttribute('title')).not.toMatch(/\b(good|poor|bad|pass|fail)\b/i)
    }
  })

  it('a run that did not ask for the QC report has no row', () => {
    render(<OverviewPanel overview={model(V4)} input="/d/a.mzML" busy={false} onAction={vi.fn()} params={{ digest_out: 'd' }} />)
    expect(screen.queryByRole('list', { name: 'Run QC' })).toBeNull()
  })

  it('in Characterize, the row follows the key figures; in Run QC it comes first', () => {
    const { container, unmount } = panel(V4, ['overview', 'qc'], vi.fn(), 'characterize')
    const lists = [...container.querySelectorAll('ul.tiles')].map((u) => u.getAttribute('aria-label'))
    expect(lists.indexOf('Run QC')).toBeGreaterThan(lists.indexOf('Key figures'))
    unmount()
    const again = panel(V4)
    const l2 = [...again.container.querySelectorAll('ul.tiles')].map((u) => u.getAttribute('aria-label'))
    expect(l2.indexOf('Run QC')).toBeLessThan(l2.indexOf('Key figures'))
  })
})

describe('the QC page sections the tiles open', () => {
  it('has Summary, Ion current, Spectra, Precursor charge and Reporter ions headings, and ion current without e notation', async () => {
    const mock = installMockBridge()
    mock.reportFiles['/d/run.qc.tsv'] = V4
    render(<ReportTable kind="qc" path="/d/run.qc.tsv" />)
    await screen.findByLabelText('QC summary')
    for (const [id, name] of [[QC_SECTION.summary, 'Summary'], [QC_SECTION.ion, 'Ion current'], [QC_SECTION.spectra, 'Spectra'], [QC_SECTION.charge, 'Precursor charge'], [QC_SECTION.reporters, 'Reporter ions']] as const)
      expect(document.getElementById(id)?.textContent, id).toBe(name)
    const ion = screen.getByRole('region', { name: 'Ion current' })
    expect(within(ion).getByText('4.57 × 10¹²')).toBeDefined()
    expect(within(ion).getByText('5.7 % of the peaks')).toBeDefined()
    // Said here: not again among the values.
    expect(ion.textContent).not.toMatch(/\de[+-]?\d/)
  })
})
