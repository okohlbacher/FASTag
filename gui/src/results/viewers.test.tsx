// The P4c viewers as components (GUI-DESIGN S7, S8): MassGapChart,
// ReconView with its shared DataTable, GlycoTable, and the tabs that show
// them. Real CLI output (src/fixtures/cli); expected counts read off the
// files by hand (see tables.test.ts).

import { act, fireEvent, render, screen, within } from '@testing-library/react'
import { useState, type JSX } from 'react'
import { describe, expect, it, vi } from 'vitest'
import { gapPeaks as gapPeaksOf, parseReport } from '../digestReport'
import { installMockBridge } from '../testing/mockBridge'
import { click, flush } from '../testing/render'
import type { Tab } from '../app/viewStore'
import ResultTabs, { type ResultTabsProps } from './ResultTabs'
import ReconView, { LOW_PLACED, reconExtend, reconRerun } from './ReconView'
import GlycoTable from './GlycoTable'
import MassGapChart, { gapDomain, initialRange, type GapBin } from './MassGapChart'
import DataTable, { sortIds, type Column } from './DataTable'
import humanMassgap from '../fixtures/cli/v112-pxd014764-delta-ext3/run.massgap.tsv?raw'
import humanDelta from '../fixtures/cli/v112-pxd014764-delta-ext3/run.delta.tsv?raw'
import humanRecon from '../fixtures/cli/v112-pxd014764-delta-ext3/run.recon.tsv?raw'
import humanGlyco from '../fixtures/cli/v112-pxd014764-delta-ext3/run.tags.glyco.tsv?raw'
import ext2Massgap from '../fixtures/cli/v112-pxd014764-recon-ext2/run.massgap.tsv?raw'
import ecoliMassgap from '../fixtures/cli/v1111-ecoli-recon-loc/run.massgap.tsv?raw'
import ecoliMzTab from '../fixtures/cli/v1111-ecoli-recon-loc/run.recon.mzTab?raw'
import ecoliRecon from '../fixtures/cli/v1111-ecoli-recon-loc/run.recon.tsv?raw'
import pxd1Delta from '../fixtures/cli-1.16/pxd000001-survey/run.delta.tsv?raw'
import { parseDelta } from './tables'

const P = {
  massgap: '/r/run.massgap.tsv',
  recon: '/r/run.recon.tsv',
  delta: '/r/run.delta.tsv',
  glyco: '/r/run.tags.glyco.tsv',
  ids: '/r/run.recon.mzTab'
}
const human = () => parseReport(humanMassgap, P.massgap)

function deltaBins(): GapBin[] {
  const d = parseDelta(humanDelta, P.delta)
  return Array.from(d.delta, (gap, i) => ({ gap, key: d.keys[i], spectra: d.spectra[i], interps: d.interps[i] }))
}

describe('MassGapChart', () => {
  it('draws one thin stick per gap peak in range, the zero bin cut and labelled', () => {
    const bins = deltaBins()
    // Owner feedback 2026-12-08 (was C-M9: every gap once a shift lay beyond
    // −150 to +400 Da): the chart opens on ±650 Da though 61 of the 273 gap
    // peaks (−4181 Da and others, one spectrum each) lie outside; the caption
    // counts them and says to choose All gaps to see them.
    expect(initialRange(bins)).toBe('mods')
    const [lo, hi] = gapDomain(bins, 'mods') // the default range
    expect([lo, hi]).toEqual([-650, 650])
    const inRange = bins.filter((b) => b.gap >= lo && b.gap <= hi)
    expect([bins.length, inRange.length]).toEqual([273, 212])
    const { container } = render(<MassGapChart bins={bins} window={0.02} source="run.delta.tsv" />)
    expect(screen.getByRole('button', { name: '±650 Da' }).getAttribute('aria-pressed')).toBe('true')
    expect(container.querySelectorAll('.mg-stick').length).toBe(inRange.length)
    expect(container.querySelector('.footnote')?.textContent).toMatch(
      /^475 placed spectra in 273 gap peaks; shown −650 to \+650 Da; the zero bin \(139\) is cut at \d+; 61 gap peaks \(61 spectra\) lie outside this range: choose All gaps to see them\. A mark is a hypothesis/
    )
    // The 0.0000 bin holds 139 of 475; the scale comes from the shifted bins.
    expect(container.querySelector('.mg-stick.cut')).not.toBeNull()
    expect([...container.querySelectorAll('.mg-cut')].map((t) => t.textContent)).toContain('⫽ 139')
    // Hairline grid and a legend of the two layers.
    expect(container.querySelectorAll('.mg-grid line').length).toBeGreaterThanOrEqual(3)
    const legend = screen.getByRole('list', { name: 'Legend' })
    expect(legend.textContent).toMatch(/Spectra per gap peak/)
    expect(legend.textContent).toMatch(/Known mass \(bundled list\) within ±0\.02 Da of a row with ≥ 2 spectra \(\d+\)/)
  })

  // Round 6, 27: only the marks near a gap peak by default; every bundled
  // delta in range on request.
  it('marks the Unimod deltas near gap peaks, and all of them on request', async () => {
    const { container } = render(<MassGapChart bins={deltaBins()} window={0.02} source="d" />)
    const near = container.querySelectorAll('.mg-mark')
    expect(near.length).toBeGreaterThan(0)
    expect([...near].every((m) => m.classList.contains('hit'))).toBe(true)
    expect(screen.getByRole('list', { name: 'Legend' }).textContent).not.toMatch(/Other known mass/)
    await click(screen.getByRole('checkbox', { name: 'All Unimod marks' }))
    const all = container.querySelectorAll('.mg-mark')
    expect(all.length).toBeGreaterThan(near.length)
    expect([...all].map((m) => m.querySelector('title')?.textContent)).toContain('Oxidation (M) +15.9949 Da')
    expect(screen.getByRole('list', { name: 'Legend' }).textContent).toMatch(/Other known mass \(bundled list\) \(\d+\)/)
  })

  it('labels the peak the CLI explains, with its explanation', () => {
    const r = human()
    const { container } = render(<MassGapChart bins={deltaBins()} peaks={[...gapPeaksOf(r)]} window={0.02} source="d" />)
    expect([...container.querySelectorAll('.mg-label')].map((t) => t.textContent)).toContain('+10.009 Label:13C(6)15N(4)')
  })

  it('steps through the sticks with the keyboard, with a tooltip and a spoken description', async () => {
    render(<MassGapChart bins={deltaBins()} peaks={gapPeaksOf(human())} window={0.02} source="d" />)
    const plot = screen.getByRole('group', { name: /^Mass-gap chart: 475 placed spectra in 273 gap peaks/ })
    // At ±650 Da the 10.0090 row shares 3 pixels with the 8.0150 one (12
    // spectra), which the keyboard stops at: zoom in five times (about 0)
    // to −20.3 to +20.3 Da first, where each has its own stop.
    for (let i = 0; i < 5; i++) await act(async () => void fireEvent.keyDown(plot, { key: '+' }))
    expect(document.querySelector('.footnote')?.textContent).toMatch(/shown −20\.3 to \+20\.3 Da \(zoomed\)/)
    await act(async () => void fireEvent.keyDown(plot, { key: 'Home' }))
    expect(screen.getByRole('tooltip').textContent).toMatch(/spectra/)
    // Step to the 10.0090 peak: the tooltip names the CLI's explanation and the mark.
    for (let i = 0; i < 400 && !/at \+10\.009/.test(screen.getByRole('tooltip').textContent ?? ''); i++)
      await act(async () => void fireEvent.keyDown(plot, { key: 'ArrowRight' }))
    const tip = screen.getByRole('tooltip').textContent ?? ''
    expect(tip).toMatch(/10 spectra/)
    expect(tip).toMatch(/Mass-gap report peak 1: Label:13C\(6\)15N\(4\)/)
    expect(tip).toMatch(/Label:13C\(6\)15N\(4\) \(R\), 0\.7 mDa off/)
    expect(document.querySelector('.sr-only[aria-live]')?.textContent).toMatch(/^\+10\.009 Da: 10 spectra; the tallest of 9 rows here \(30 spectra\); peak 1, explained by Label:13C\(6\)15N\(4\)/)
    await act(async () => void fireEvent.keyDown(plot, { key: 'Escape' }))
    expect(screen.queryByRole('tooltip')).toBeNull()
  })

  it('has a table view with every peak, the mark within the window and the CLI peak', async () => {
    render(<MassGapChart bins={deltaBins()} peaks={gapPeaksOf(human())} window={0.02} source="d" />)
    await click(screen.getByRole('button', { name: 'Bins' }))
    const grid = screen.getByRole('grid', { name: 'Gap peaks' })
    // The 3 bins under 0.5 Da (141 spectra, awk) are not listed; the chart still draws the zero bin.
    expect(grid.getAttribute('aria-rowcount')).toBe('271')
    expect(screen.getByText('141 spectra with a gap under 0.5 Da (no shift) not listed.')).toBeTruthy()
    // Sorted by spectra, descending: 8.0150 (12 spectra) first.
    const first = within(grid).getAllByRole('row')[1]
    expect(first.textContent).toMatch(/^8\.015012/)
    const row = within(grid).getAllByRole('row').find((r) => r.textContent?.startsWith('10.0090'))
    expect(row?.textContent).toMatch(/Label:13C\(6\)15N\(4\) \(R\)0\.71: Label:13C\(6\)15N\(4\)\? 10/)
  })

  it('the three ranges: ±650 Da (the default, though shifts lie outside it), central and every gap', async () => {
    const bins = deltaBins()
    const { container } = render(<MassGapChart bins={bins} window={0.02} source="d" />)
    expect([...screen.getByRole('group', { name: 'Gap range' }).querySelectorAll('button')].map((b) => b.textContent)).toEqual(['±650 Da', 'Central 98 %', 'All gaps'])
    expect(screen.getByRole('button', { name: '±650 Da' }).getAttribute('aria-pressed')).toBe('true')
    expect(container.querySelectorAll('.mg-stick').length).toBe(bins.filter((b) => b.gap >= -650 && b.gap <= 650).length)
    await click(screen.getByRole('button', { name: 'Central 98 %' }))
    const [lo, hi] = gapDomain(bins, 'central')
    expect(container.querySelectorAll('.mg-stick').length).toBe(bins.filter((b) => b.gap >= lo && b.gap <= hi).length)
    await click(screen.getByRole('button', { name: 'All gaps' }))
    expect(container.querySelectorAll('.mg-stick').length).toBe(bins.length)
    // Every gap shown: nothing lies outside.
    expect(container.querySelector('.footnote')?.textContent).not.toMatch(/outside/)
    await click(screen.getByRole('button', { name: '±650 Da' }))
    expect(container.querySelectorAll('.mg-stick').length).toBe(bins.filter((b) => b.gap >= -650 && b.gap <= 650).length)
    expect(screen.getByRole('button', { name: '±650 Da' }).getAttribute('aria-pressed')).toBe('true')
  })

  it('PXD000001 (owner feedback 2026-12-08): one stray placement at −4,778 Da no longer stretches the axis; the caption names it', () => {
    const bins: GapBin[] = [
      { gap: -4778.2, key: '-4778.2000', spectra: 1 },
      { gap: 0, key: '0.0000', spectra: 900 },
      { gap: 229.1629, key: '229.1629', spectra: 40 },
      { gap: 458.3259, key: '458.3259', spectra: 6 }
    ]
    // The mass-gap report names TMT6plex and a pair of it (max_mods allows two).
    const peak = (index: number, delta: number, spectra: number, explainedBy: string) => ({ index, delta, spectra, explainedBy, alternatives: [], context: '' })
    const peaks = [peak(1, 229.163, 40, 'TMT6plex'), peak(2, 458.326, 6, 'TMT6plex + TMT6plex')]
    const { container } = render(<MassGapChart bins={bins} peaks={peaks} window={0.02} source="d" />)
    expect(screen.getByRole('button', { name: '±650 Da' }).getAttribute('aria-pressed')).toBe('true')
    expect(container.querySelectorAll('.mg-stick').length).toBe(3)
    expect(container.querySelector('.footnote')?.textContent).toMatch(/; shown −650 to \+650 Da; .*; 1 gap peak \(1 spectrum\) lies outside this range: choose All gaps to see it\. /)
    // Both peaks labelled: 129 units apart at ±650 Da, too close for one row,
    // so the second goes in the row above.
    expect([...container.querySelectorAll('.mg-label')].map((t) => [t.textContent, t.getAttribute('data-row')])).toEqual([
      ['+229.163 TMT6plex', '0'],
      ['+458.326 TMT6plex + TMT6plex', '1']
    ])
  })

  it('PXD000001 as the CLI wrote it (cli-1.16 delta table): ±650 Da, the 17 gap peaks outside counted', () => {
    const d = parseDelta(pxd1Delta, P.delta)
    const bins: GapBin[] = Array.from(d.delta, (gap, i) => ({ gap, key: d.keys[i], spectra: d.spectra[i], interps: d.interps[i] }))
    expect(initialRange(bins)).toBe('mods')
    const { container } = render(<MassGapChart bins={bins} window={0.02} source="run.delta.tsv" />)
    expect(container.querySelector('.footnote')?.textContent).toMatch(
      /^847 placed spectra in 222 gap peaks; shown −650 to \+650 Da; .*17 gap peaks \(18 spectra\) lie outside this range: choose All gaps to see them\. /
    )
    // The TMT6plex sticks and the pair at +458.3 Da are drawn.
    expect(container.querySelectorAll('.mg-stick').length).toBe(222 - 17)
  })
})


describe('DataTable', () => {
  const rows = ['b', 'a', 'c', 'a']
  const cols: Column[] = [
    { id: 'name', label: 'Name', text: (i) => rows[i] },
    { id: 'n', label: 'N', num: true, text: (i) => String(i), key: (i) => [3, NaN, 1, 2][i] }
  ]
  it('sorts stably, numbers with NaN last in both directions', () => {
    expect(sortIds([0, 1, 2, 3], cols[0], false)).toEqual([1, 3, 0, 2])
    expect(sortIds([0, 1, 2, 3], cols[0], true)).toEqual([2, 0, 1, 3])
    expect(sortIds([0, 1, 2, 3], cols[1], false)).toEqual([2, 3, 0, 1])
    expect(sortIds([0, 1, 2, 3], cols[1], true)).toEqual([0, 3, 2, 1])
  })
  it('sorts blank numeric cells last, not as 0', () => {
    const text = ['2', '', '-1', ' ']
    const c: Column = { id: 't', label: 'T', num: true, text: (i) => text[i] }
    expect(sortIds([0, 1, 2, 3], c, false)).toEqual([2, 0, 1, 3])
    expect(sortIds([0, 1, 2, 3], c, true)).toEqual([0, 2, 1, 3])
  })

  it('moves the active row with the keyboard and sorts from the header', async () => {
    const ids = Uint32Array.from({ length: 250 }, (_, i) => i)
    const many: Column[] = [{ id: 'i', label: 'Row', num: true, text: (i) => `r${i}`, key: (i) => i }]
    render(<DataTable label="Rows" columns={many} ids={ids} total={300} />)
    const grid = screen.getByRole('grid', { name: 'Rows' })
    expect(screen.getByText(/250 of 300 rows · showing 1–100/)).toBeTruthy()
    const sel = (): string | undefined => within(grid).getAllByRole('row').find((r) => r.getAttribute('aria-selected') === 'true')?.textContent ?? undefined
    expect(sel()).toBe('r0')
    await act(async () => void fireEvent.keyDown(grid, { key: 'ArrowDown' }))
    expect(sel()).toBe('r1')
    await act(async () => void fireEvent.keyDown(grid, { key: 'PageDown' }))
    expect(sel()).toBe('r21')
    await act(async () => void fireEvent.keyDown(grid, { key: 'End' }))
    expect(sel()).toBe('r249')
    // At most one page of rows in the DOM.
    expect(within(grid).getAllByRole('row').length).toBeLessThanOrEqual(101)
    expect(screen.getByText(/showing 201–250/)).toBeTruthy()
    expect(grid.getAttribute('aria-activedescendant')).toBe(within(grid).getAllByRole('row').find((r) => r.getAttribute('aria-selected') === 'true')?.id)
    await act(async () => void fireEvent.keyDown(grid, { key: 'Home' }))
    expect(sel()).toBe('r0')
    await click(screen.getByRole('button', { name: /^Row/ }))
    expect(screen.getByRole('columnheader').getAttribute('aria-sort')).toBe('ascending')
    await click(screen.getByRole('button', { name: /^Row/ }))
    expect(screen.getByRole('columnheader').getAttribute('aria-sort')).toBe('descending')
    expect(sel()).toBe('r249')
  })
})

describe('DataTable: Enter on a column heading (round 4, 23)', () => {
  it('sorts by the heading and does not open the active row', async () => {
    const onOpen = vi.fn()
    const ids = Uint32Array.from({ length: 3 }, (_, i) => i)
    const many: Column[] = [{ id: 'i', label: 'Row', num: true, text: (i) => `r${i}`, key: (i) => i }]
    render(<DataTable label="Rows" columns={many} ids={ids} total={3} onOpen={onOpen} />)
    const head = screen.getByRole('button', { name: /^Row/ })
    // A real keyboard: Enter goes down to the heading's button, then
    // bubbles to the grid; the button's own click sorts.
    await act(async () => void fireEvent.keyDown(head, { key: 'Enter' }))
    expect(onOpen).not.toHaveBeenCalled()
    await act(async () => void fireEvent.keyDown(screen.getByRole('grid', { name: 'Rows' }), { key: 'Enter' }))
    expect(onOpen).toHaveBeenCalledWith(0)
  })
})

describe('DataTable: no re-sort and no page scroll on a move (review fixes)', () => {
  it('a re-render of its caller or a move of the active row does not sort all rows again', async () => {
    const key = vi.fn((i: number) => (i * 7919) % 1000)
    const ids = Uint32Array.from({ length: 500 }, (_, i) => i)
    // Like every caller: the columns are a new array of new objects each
    // render, and the caller re-renders for its own reasons (the chart's
    // hover above its table view, a sibling table that finished loading).
    function Host(): JSX.Element {
      const [, setHover] = useState(0)
      const cols: Column[] = [{ id: 'k', label: 'Key', num: true, text: (i) => String(i), key }]
      return (
        <>
          <button type="button" onClick={() => setHover((h) => h + 1)}>
            hover
          </button>
          <DataTable label="Keys" columns={cols} ids={ids} total={500} sort={{ column: 'k', desc: false }} />
        </>
      )
    }
    render(<Host />)
    const sorted = key.mock.calls.length
    expect(sorted).toBe(500)
    const grid = screen.getByRole('grid', { name: 'Keys' })
    for (const k of ['ArrowDown', 'ArrowDown', 'PageDown', 'End', 'Home']) {
      await act(async () => void fireEvent.keyDown(grid, { key: k }))
      await click(screen.getByRole('button', { name: 'hover' }))
    }
    expect(key.mock.calls.length).toBe(sorted)
    // A new sort does sort.
    await click(screen.getByRole('button', { name: /^Key/ }))
    expect(key.mock.calls.length).toBe(2 * sorted)
  })

  it('scrolls only its own box, and only when the keyboard moved the row: not on mount or a filter change', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.recon]: humanRecon, [P.delta]: humanDelta }
    const scroll = vi.fn()
    const proto = Element.prototype as { scrollIntoView?: unknown }
    proto.scrollIntoView = scroll
    // jsdom lays nothing out: a 100 px box under a 20 px header, rows of 20 px
    // placed by their aria-rowindex.
    const rect = vi.spyOn(Element.prototype, 'getBoundingClientRect').mockImplementation(function (this: Element) {
      const box = (top: number, h: number): DOMRect => ({ top, bottom: top + h, height: h, left: 0, right: 0, width: 0, x: 0, y: top, toJSON: () => ({}) })
      if (this.classList.contains('dt-wrap')) return box(0, 100)
      if (this.tagName === 'THEAD') return box(0, 20)
      const idx = Number(this.getAttribute('aria-rowindex'))
      if (this.tagName === 'TR' && idx) return box((idx - 1) * 20 - (this.closest('.dt-wrap')?.scrollTop ?? 0), 20)
      return box(0, 0)
    })
    try {
      render(<ReconView massgap={human()} tables={{ recon: P.recon, delta: P.delta }} onOpen={vi.fn()} />)
      await flush()
      await click(screen.getByRole('button', { name: 'Placements' }))
      const grid = screen.getByRole('grid', { name: 'Placements' })
      const wrap = grid.closest('.dt-wrap') as HTMLElement
      expect(scroll).not.toHaveBeenCalled()
      expect(wrap.scrollTop).toBe(0)
      await act(async () => void fireEvent.change(screen.getByRole('searchbox', { name: 'Contains' }), { target: { value: 'HUMAN' } }))
      await click(screen.getByRole('checkbox', { name: /One flank off/ }))
      expect(wrap.scrollTop).toBe(0)
      // Rows 1-4 fit under the header; row 5 needs 20 px more.
      for (let k = 0; k < 4; k++) await act(async () => void fireEvent.keyDown(grid, { key: 'ArrowDown' }))
      expect(wrap.scrollTop).toBe(20)
      await act(async () => void fireEvent.keyDown(grid, { key: 'Home' }))
      expect(wrap.scrollTop).toBe(0)
      expect(scroll).not.toHaveBeenCalled()
    } finally {
      rect.mockRestore()
      delete proto.scrollIntoView
    }
  })
})

describe('ReconView', () => {
  it('shows the human run: placed spectra, placements, the chart and the placement table', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.recon]: humanRecon, [P.delta]: humanDelta }
    render(<ReconView massgap={human()} tables={{ recon: P.recon, delta: P.delta }} onOpen={vi.fn()} />)
    await flush()
    const stat = (l: string): string | null | undefined => screen.getByText(l, { selector: 'dt' }).nextElementSibling?.textContent
    // Round 9, 12: the spectra with a gap, and the gap peaks of 0.5 Da or
    // more as the Overview counts shifts (3 of the 273 bins sit near 0).
    expect(stat('Placed spectra (best placement)')).toBe('475')
    // Round 10 minor: the spectra away from 0 Da (awk over the hist rows).
    expect(stat('Shifted (≥ 0.5 Da)')).toBe('334')
    expect(stat('Placements')).toBe('4,706')
    expect(stat('Spectra with any placement')).toBe('482')
    expect(stat('Mass shifts (≥ 0.5 Da)')).toBe('270')
    expect(screen.queryByRole('status')).toBeNull() // 475 >= LOW_PLACED: no warning
    expect(screen.getByRole('group', { name: /^Mass-gap chart/ })).toBeTruthy()
    // Round 11: the mass-shift table leads; the placements are one click away.
    // The 3 rows under 0.5 Da (141 spectra, awk) are not listed: 270 rows.
    expect(screen.getByRole('grid', { name: 'Mass-shift table' }).getAttribute('aria-rowcount')).toBe('271')
    expect(screen.getByText('141 spectra with a gap under 0.5 Da (no shift) not listed.')).toBeTruthy()
    await click(screen.getByRole('button', { name: 'Placements' }))
    const grid = screen.getByRole('grid', { name: 'Placements' })
    // awk: 4,706 placements, 817 with a gap under 0.5 Da (not listed); every one listed has one flank off.
    expect(grid.getAttribute('aria-rowcount')).toBe('3890')
    expect(screen.getByText('817 placements with a gap under 0.5 Da (no shift) not listed.')).toBeTruthy()
    await click(screen.getByRole('checkbox', { name: /One flank off/ }))
    // Every listed placement has one flank off (awk): the filter keeps them all.
    expect(screen.getByText(/^3,889 rows/)).toBeTruthy()
    await act(async () => void fireEvent.change(screen.getByRole('combobox', { name: 'Interpretation' }), { target: { value: 'sub:' } }))
    // awk: one flank off and a sub: interpretation, 22 rows; 3 of them in UBB_HUMAN.
    expect(screen.getByText(/^22 of 3,889 rows/)).toBeTruthy()
    const subs = within(screen.getByRole('grid', { name: 'Placements' })).getAllByRole('row').slice(1)
    for (const r of subs) expect(r.textContent).toMatch(/sub:/)
    await act(async () => void fireEvent.change(screen.getByRole('searchbox', { name: 'Contains' }), { target: { value: 'UBB_HUMAN' } }))
    expect(screen.getByText(/^3 of 3,889 rows/)).toBeTruthy()
    // The shared table: the gap peaks.
    await click(screen.getByRole('button', { name: 'Mass-shift table' }))
    expect(screen.getByRole('grid', { name: 'Mass-shift table' }).getAttribute('aria-rowcount')).toBe('271')
  })

  it('warns when too few spectra are placed: 0 (ext2) and 8 (E. coli)', async () => {
    installMockBridge()
    const { unmount } = render(<ReconView massgap={parseReport(ext2Massgap, '/r/e2.massgap.tsv')} tables={{}} onOpen={vi.fn()} />)
    expect(screen.getByRole('status').textContent).toMatch(/No spectrum is placed on the database\..*too few for any conclusion/)
    unmount()
    render(<ReconView massgap={parseReport(ecoliMassgap, '/r/e.massgap.tsv')} tables={{}} onOpen={vi.fn()} />)
    expect(screen.getByRole('status').textContent).toMatch(new RegExp(`Only 8 spectra are placed.*asks for ${LOW_PLACED}`))
  })

  it('shows the -recon_localize columns and the mzTab identifications of the E. coli run', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.recon]: ecoliRecon, [P.ids]: ecoliMzTab }
    render(<ReconView massgap={parseReport(ecoliMassgap, P.massgap)} tables={{ recon: P.recon, reconIds: P.ids }} onOpen={vi.fn()} />)
    await flush()
    const grid = screen.getByRole('grid', { name: 'Placements' })
    expect(within(grid).getByRole('button', { name: /^Site score/ })).toBeTruthy()
    // awk: 194 placements, 130 with a gap of 0.5 Da or more; the first of them is the file's second row.
    expect(grid.getAttribute('aria-rowcount')).toBe('131')
    expect(within(grid).getAllByRole('row')[1].textContent).toMatch(/−1660\.9183.*9-29unexplainedR69267/)
    expect(screen.getByText('64 placements with a gap under 0.5 Da (no shift) not listed.')).toBeTruthy()
    await click(screen.getByRole('button', { name: 'Identifications (mzTab)' }))
    const ids = screen.getByRole('grid', { name: 'Identifications' })
    expect(ids.getAttribute('aria-rowcount')).toBe('195')
    expect(screen.getByText(/NOT FDR-controlled/)).toBeTruthy()
  })

  it('names a table it cannot read, and keeps the rest', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.recon]: '<?xml version="1.0"?><IdXML/>', [P.delta]: humanDelta }
    render(<ReconView massgap={null} tables={{ recon: P.recon, delta: P.delta }} onOpen={vi.fn()} />)
    await flush()
    expect(screen.getByRole('alert').textContent).toMatch(/Cannot read \/r\/run\.recon\.tsv: .*idXML/)
    expect(screen.getByRole('grid', { name: 'Mass-shift table' })).toBeTruthy()
  })

  // Review n11: an identifications mzTab over the viewer's 128 MB limit
  // (report.rs read_report, TOO_LARGE_PREFIX) is a valid export all the same:
  // it is listed with Open and Reveal, the size its note, not a red error.
  it('an mzTab over the size limit is listed as a file with Open and Reveal; the placements still show', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.recon]: ecoliRecon }
    mock.reportErrors = { [P.ids]: `too large to show: ${P.ids} is 200 MB (the limit is 128 MB); open it in a spreadsheet or an identification tool` }
    render(<ReconView massgap={parseReport(ecoliMassgap, P.massgap)} tables={{ recon: P.recon, reconIds: P.ids }} onOpen={vi.fn()} />)
    await flush()
    const files = screen.getByRole('group', { name: 'Identification files' })
    expect(files.textContent).toMatch(/mzTab larger than the 128 MB viewer limit: open it in an identification tool or a spreadsheet\./)
    expect(screen.queryByRole('alert')).toBeNull()
    await click(within(files).getByRole('button', { name: 'Open placements as identifications (run.recon.mzTab) with the default app' }))
    expect(mock.openCalls).toEqual([P.ids])
    await click(within(files).getByRole('button', { name: /: placements as identifications \(run\.recon\.mzTab\)$/ }))
    expect(mock.revealCalls).toEqual([{ path: P.ids, folder: false }])
    expect(screen.getByRole('grid', { name: 'Placements' })).toBeTruthy()
  })

  it('an mzTab that cannot be read keeps Open and Reveal, and names the failure', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.recon]: ecoliRecon }
    mock.reportErrors = { [P.ids]: `${P.ids}: Permission denied (os error 13)` }
    render(<ReconView massgap={null} tables={{ recon: P.recon, reconIds: P.ids }} onOpen={vi.fn()} />)
    await flush()
    expect(screen.getByRole('alert').textContent).toMatch(/Cannot read \/r\/run\.recon\.mzTab: .*Permission denied/)
    const files = screen.getByRole('group', { name: 'Identification files' })
    expect(files.textContent).toMatch(/could not be read here/)
    await click(within(files).getByRole('button', { name: 'Open placements as identifications (run.recon.mzTab) with the default app' }))
    expect(mock.openCalls).toEqual([P.ids])
  })

  it('empty: offers the FASTA and the run, and opening a report', async () => {
    installMockBridge()
    const run = vi.fn()
    const onOpen = vi.fn()
    const { rerender } = render(<ReconView massgap={null} tables={{}} action={{ label: 'Choose a FASTA and run again', run, disabled: false }} onOpen={onOpen} />)
    expect(screen.getByRole('heading', { name: 'No mass shifts yet' })).toBeTruthy()
    // Products in words, never a flag.
    expect(screen.getByText(/choose a FASTA and write the Tag placements and the Mass-shift table \(the Mass-shift survey workflow does\); add the Mass-gap report/)).toBeTruthy()
    expect(document.querySelector('code.cli')).toBeNull()
    await click(screen.getByRole('button', { name: 'Choose a FASTA and run again' }))
    expect(run).toHaveBeenCalledTimes(1)
    await click(screen.getByRole('button', { name: 'Open a placements, mass-shift or mass-gap report…' }))
    expect(onOpen).toHaveBeenCalledTimes(1)
    rerender(<ReconView massgap={null} tables={{}} action={{ label: 'Choose a FASTA and run again', run, disabled: true }} onOpen={onOpen} />)
    expect(screen.getByRole('button', { name: 'Choose a FASTA and run again' }).hasAttribute('disabled')).toBe(true)
  })

  it('reconRerun: a FASTA and extension 3 without one, the reports with one', () => {
    expect(reconRerun({ extension: '2' })).toEqual({
      kind: 'add-fasta',
      label: 'Choose a FASTA and run again',
      values: { delta_out: 'delta.tsv', extension: '3' }
    })
    expect(reconRerun({ extension: '4' })).toEqual({ kind: 'add-fasta', label: 'Choose a FASTA and run again', values: { delta_out: 'delta.tsv' } })
    // With a FASTA and extension 3 or more: the reports only.
    expect(reconRerun({ fasta: '/db/h.fasta', extension: '3' })).toEqual({
      kind: 'enable',
      label: 'Write these reports and run again',
      values: { recon_out: 'recon.tsv', delta_out: 'delta.tsv', massgap_out: 'massgap.tsv' }
    })
    // Review fix: with a FASTA and a shorter extension (2, or the CLI's
    // default 0) the run would place nothing again (ext2): extension 3 too.
    for (const params of [{ fasta: '/db/h.fasta', extension: '2' }, { recon_fasta: '/db/h.fasta' }])
      expect(reconRerun(params)).toEqual({
        kind: 'enable',
        label: 'Write these reports and run again',
        values: { recon_out: 'recon.tsv', delta_out: 'delta.tsv', massgap_out: 'massgap.tsv', extension: '3' }
      })
  })

  it('reconExtend: extension 3 for a FASTA run with a shorter one, else nothing', () => {
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2' })).toEqual({ kind: 'enable', label: 'Run again with extension 3', values: { extension: '3' } })
    expect(reconExtend({ recon_fasta: '/db/h.fasta' })).toEqual({ kind: 'enable', label: 'Run again with extension 3', values: { extension: '3' } })
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '3' })).toBeNull()
    expect(reconExtend({ extension: '2' })).toBeNull()
  })

  // Round 10, 16: the extension follows the seed and an explicit shortest placed tag.
  it('reconExtend: the extension the seed needs to reach recon_min_length; a longer seed past 12', () => {
    // Seed 3, shortest placed 10: extension 4 (3 + 2 × 4 = 11), not 3 (9).
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', recon_min_length: '10' })).toEqual({ kind: 'enable', label: 'Run again with extension 4', values: { extension: '4' } })
    // Extension 3 is still too short for 10: offered again.
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '3', recon_min_length: '10' })?.values).toEqual({ extension: '4' })
    // The longest of several seeds counts: 5 + 2 × 3 reaches 10 (-tag_length 3 5 of 1.21, -tag_lengths of a run of 1.20).
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', tag_length: ['3', '5'], recon_min_length: '10' })?.values).toEqual({ extension: '3' })
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', tag_lengths: ['3', '5'], recon_min_length: '10' })?.values).toEqual({ extension: '3' })
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '3', tag_lengths: ['3', '5'], recon_min_length: '10' })).toBeNull()
    // Past 12 the seed grows instead.
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', tag_length: '3', recon_min_length: '30' })).toEqual({
      kind: 'enable',
      label: 'Run again with seed length 6 and extension 12',
      values: { tag_length: ['6'], extension: '12' }
    })
    // Several seeds: no single seed to raise.
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', tag_length: ['3', '4'], recon_min_length: '30' })).toBeNull()
    expect(reconRerun({ recon_fasta: '/db/h.fasta', recon_min_length: '10' }).values).toMatchObject({ extension: '4' })
  })

  // Round 10 minor: with -fasta the CLI checks the filter's floor with every seed.
  it('reconExtend: with -fasta the shortest seed must reach the filter floor too', () => {
    // Seeds 3 and 6, filter floor 12: 6 + 2 × 3 reaches the recon 8, but 3 needs 5 (3 + 10 = 13).
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', tag_lengths: ['3', '6'], fasta_min_length: '12' })?.values).toEqual({ extension: '5' })
    // Derived floor (not set): 8, so seed 3 needs 3.
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '2', tag_lengths: ['3', '6'] })?.values).toEqual({ extension: '3' })
    // recon_fasta alone has no tag filter: the longest seed decides.
    expect(reconExtend({ recon_fasta: '/db/h.fasta', extension: '1', tag_lengths: ['3', '6'], fasta_min_length: '12', recon_min_length: '14' })?.values).toEqual({ extension: '4' })
    expect(reconExtend({ fasta: '/db/h.fasta', extension: '1', tag_lengths: ['3', '6'], fasta_min_length: '12', recon_min_length: '14' })?.values).toEqual({ extension: '5' })
    // Past 12 the seed grows to reach the larger of both floors.
    expect(reconExtend({ fasta: '/db/h.fasta', tag_length: '3', fasta_min_length: '30' })?.values).toEqual({ tag_length: ['6'], extension: '12' })
  })

  // Review fix: the 0-placed case (ext2) has a way forward in the banner.
  it('the low-placed banner offers the run with extension 3', async () => {
    installMockBridge()
    const run = vi.fn()
    const { rerender } = render(
      <ReconView massgap={parseReport(ext2Massgap, '/r/e2.massgap.tsv')} tables={{}} extend={{ label: 'Run again with extension 3', run, disabled: false }} onOpen={vi.fn()} />
    )
    const banner = screen.getByRole('status')
    expect(banner.textContent).toMatch(/No spectrum is placed/)
    await click(within(banner).getByRole('button', { name: 'Run again with extension 3' }))
    expect(run).toHaveBeenCalledTimes(1)
    // Not offered: no button.
    rerender(<ReconView massgap={parseReport(ext2Massgap, '/r/e2.massgap.tsv')} tables={{}} extend={null} onOpen={vi.fn()} />)
    expect(within(screen.getByRole('status')).queryByRole('button')).toBeNull()
  })

  // Review fix: a delta.tsv alone carries no window; the CLI's depends on the
  // run (0.02 Da on ppm, 0.5 Da on a Da tolerance, as the E. coli run).
  it('a delta.tsv opened alone takes the window of its sibling mass-gap report', async () => {
    const mock = installMockBridge()
    const ecoliDelta = '/e/run.delta.tsv'
    mock.reportFiles = { [ecoliDelta]: 'delta\tspectra\ttop_interps\n15.8000\t30\t?:30\n', '/e/run.massgap.tsv': ecoliMassgap }
    render(<ReconView massgap={null} tables={{ delta: ecoliDelta }} onOpen={vi.fn()} />)
    await flush()
    expect(mock.reportCalls).toContain('/e/run.massgap.tsv')
    expect(document.querySelector('figcaption')?.textContent).not.toMatch(/assumed/)
    await click(screen.getAllByRole('button', { name: 'Bins' })[0])
    const grid = screen.getAllByRole('grid', { name: 'Gap peaks' })[0]
    // 15.80 is 0.19 Da off Oxidation: within the run's 0.5 Da, not 0.02.
    expect(within(grid).getAllByRole('row')[1].textContent).toMatch(/^15\.800030Oxidation \(M\)/)
  })

  it('a delta.tsv with no mass-gap report beside it: the window is assumed 0.5 Da, and said so', async () => {
    const mock = installMockBridge()
    const real = '/e/run.delta.tsv'
    mock.reportFiles = { [real]: 'delta\tspectra\ttop_interps\n15.8000\t30\t?:30\n' }
    render(<ReconView massgap={null} tables={{ delta: real }} onOpen={vi.fn()} />)
    await flush()
    expect(document.querySelector('figcaption')?.textContent).toMatch(/window assumed 0\.5 Da \(no mass-gap report\)/)
    const plot = screen.getByRole('group', { name: /^Mass-gap chart/ })
    await act(async () => void fireEvent.keyDown(plot, { key: 'Home' }))
    const tip = screen.getByRole('tooltip').textContent ?? ''
    expect(tip).toMatch(/Oxidation \(M\), 194\.9 mDa off/)
    expect(tip).toMatch(/window assumed 0\.5 Da/)
  })
})

describe('GlycoTable', () => {
  it('shows 44 of 3,016 flagged, the flagged rows by fraction, and every row on request', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.glyco]: humanGlyco }
    render(<GlycoTable path={P.glyco} />)
    await flush()
    expect(screen.getByText('Flagged spectra', { selector: 'dt' }).nextElementSibling?.textContent).toMatch(/^44 of 3,016 processed MS2 spectra/)
    const grid = screen.getByRole('grid', { name: 'Glyco spectra' })
    expect(grid.getAttribute('aria-rowcount')).toBe('45')
    // Sorted by the oxonium fraction, highest first.
    const fr = within(grid).getAllByRole('row').slice(1).map((r) => Number(r.children[2].textContent))
    expect(fr).toEqual([...fr].sort((a, b) => b - a))
    await click(screen.getByRole('checkbox', { name: 'Flagged only' }))
    expect(screen.getByRole('grid', { name: 'Glyco spectra' }).getAttribute('aria-rowcount')).toBe('3017')
    await act(async () => void fireEvent.change(screen.getByRole('combobox', { name: 'With ion' }), { target: { value: 'HexNAc' } }))
    for (const r of within(screen.getByRole('grid', { name: 'Glyco spectra' })).getAllByRole('row').slice(1)) expect(r.children[4].textContent).toMatch(/HexNAc/)
  })

  it('names a missing file', async () => {
    installMockBridge()
    render(<GlycoTable path="/r/none.glyco.tsv" />)
    await flush()
    expect(screen.getByText(/none\.glyco\.tsv is not on disk/)).toBeTruthy()
  })
})

function Harness(p: Partial<ResultTabsProps>): JSX.Element {
  const [tab, setTab] = useState<Tab>(p.tab ?? 'results')
  const props: ResultTabsProps = {
    species: null,
    speciesRun: null,
    speciesOn: false,
    tooShort: null,
    evidence: { contributed: null, ms2: null },
    reports: { list: [], errors: [] },
    batchMiss: null,
    results: null,
    setResults: vi.fn(),
    running: false,
    busy: false,
    failure: null,
    setFailure: vi.fn(),
    copied: null,
    setCopied: vi.fn(),
    openResults: vi.fn(),
    openReport: vi.fn(),
    openLog: vi.fn(),
    ...p,
    tab,
    setTab
  }
  return <ResultTabs {...props} />
}

describe('result tabs: the P4c viewers', () => {
  it('offers Mass shifts with a mass-gap report and Glyco with a glyco table, last in the arrow order', async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [P.glyco]: humanGlyco }
    render(<Harness reports={{ list: [human()], errors: [], tables: { glyco: P.glyco } }} />)
    // No tags table: no Tags tab.
    expect(screen.getAllByRole('tab').map((t) => t.textContent)).toEqual(['Mass shifts', 'Digest', 'Glyco'])
    await act(async () => void fireEvent.keyDown(screen.getByRole('tablist'), { key: 'End' }))
    await flush()
    expect(screen.getByRole('tab', { name: 'Glyco' }).getAttribute('aria-selected')).toBe('true')
    expect(screen.getByRole('heading', { name: 'Glycopeptides: oxonium ions per spectrum' })).toBeTruthy()
    await act(async () => void fireEvent.keyDown(screen.getByRole('tablist'), { key: 'ArrowLeft' }))
    await act(async () => void fireEvent.keyDown(screen.getByRole('tablist'), { key: 'ArrowLeft' }))
    expect(screen.getByRole('heading', { name: 'Mass shifts' })).toBeTruthy()
  })

  it('no viewer tab without a run, a report or a table', () => {
    installMockBridge()
    render(<Harness />)
    expect(screen.getAllByRole('tab').map((t) => t.textContent)).toEqual(['Tags'])
  })

  it('a recon tab whose content went away shows the Tags', () => {
    installMockBridge()
    render(<Harness tab="recon" />)
    expect(screen.getByRole('tab', { name: 'Tags' }).getAttribute('aria-selected')).toBe('true')
  })
})
