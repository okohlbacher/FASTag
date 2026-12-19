// The mass-shift chart after D. Tabb's report on 1.23.2 (2026-12-16,
// output/dave-usability-2026-12-16 chart.md M1, M4-M7, M11 and the critique):
// geometry, picking, labels, the legend keys, exact isobars, the drawing
// order, the cut labels and the zoom, on his run (PXD045734 S4_93, the
// 1.23.2 CLI with the Mass-shift survey settings; fixtures/cli-1.23) and on
// small synthetic sets whose answers are worked out by hand.

import { act, fireEvent, render, screen, within } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { parseReport } from '../digestReport'
import { installMockBridge } from '../testing/mockBridge'
import { click, flush } from '../testing/render'
import MassGapChart, {
  MIN_SPAN_DA,
  barWindow,
  binName,
  centralTitle,
  columnsOf,
  cutLabels,
  fitDomain,
  gapDomain,
  groupText,
  panBy,
  pickAt,
  rangeText,
  tickDecimals,
  xTicks,
  zoomBy,
  type GapBin
} from './MassGapChart'
import ReconView, { deltaGapBins } from './ReconView'
import { parseDelta } from './tables'
import { isobarsOf, markLabel, markNames, marksIn, nearestMark } from './unimod'
import { runToleranceUnit } from './overview'
import { NEAREST_MASS_LABEL, SHIFT_SOURCE } from './shiftName'
import daveDelta from '../fixtures/cli-1.23/pxd045734-s4_93-survey/S4_93.delta.tsv?raw'
import daveMassgap from '../fixtures/cli-1.23/pxd045734-s4_93-survey/S4_93.massgap.tsv?raw'

const DELTA = '/r/S4_93.delta.tsv'
const dave = (): GapBin[] => deltaGapBins(parseDelta(daveDelta, DELTA))

// The plot's x of a gap at ±650 Da (W 800, margins 52 and 16), and the SVG
// sized 800 px wide so a client x is an SVG x.
const xAt = (v: number, lo = -650, hi = 650): number => 52 + ((v - lo) / (hi - lo)) * 732
function sizeSvg(c: HTMLElement): SVGSVGElement {
  const svg = c.querySelector('.mg-plot svg') as SVGSVGElement
  vi.spyOn(svg, 'getBoundingClientRect').mockReturnValue({ left: 0, top: 0, width: 800, height: 260, right: 800, bottom: 260, x: 0, y: 0, toJSON: () => ({}) } as DOMRect)
  return svg
}
const footnote = (): string => document.querySelector('.mg-chart .footnote')?.textContent ?? ''
const legend = (): string => [...screen.getByRole('list', { name: 'Legend' }).querySelectorAll('li')].map((l) => (l.textContent ?? '').trim()).join(' | ')

afterEach(() => vi.restoreAllMocks())

describe('geometry', () => {
  it('Central 98 % is taken over the shifted spectra within ±650 Da: never wider than ±650 Da', () => {
    const bins = dave()
    const sorted = [...bins].sort((a, b) => a.gap - b.gap)
    // 1.23.2 took it over every placed spectrum: −2,394 to +1,901 Da on this
    // run, wider than ±650 Da. Over the 2,410 shifted spectra within ±650 Da
    // (python over the file): −624.4 to +649.5 Da.
    const [lo, hi] = gapDomain(sorted, 'central')
    expect(lo).toBeCloseTo(-624.41252, 4)
    expect(hi).toBeCloseTo(649.47502, 4)
    // With no gap within ±650 Da it is taken over every shifted spectrum.
    const far: GapBin[] = [
      { gap: -2000, key: '-2000', spectra: 5 },
      { gap: 0, key: '0', spectra: 100 },
      { gap: 1500, key: '1500', spectra: 5 }
    ]
    const [a, b] = gapDomain(far, 'central')
    expect(a).toBeLessThan(-2000)
    expect(b).toBeGreaterThan(1500)
    // The button's title says which (review of PR 383: it said "within ±650
    // Da" in this case too).
    expect(centralTitle(sorted)).toBe('The central 98 % of the shifted spectra (a gap of 0.5 Da or more) within ±650 Da')
    expect(centralTitle(far)).toBe('The central 98 % of the shifted spectra (a gap of 0.5 Da or more): none lies within ±650 Da, so it is taken over all of them and can be wider')
    expect(centralTitle([{ gap: 0, key: '0', spectra: 9 }])).toBe('The central 98 % of the spectra: none has a gap of 0.5 Da or more')
  })

  it('zoom steps keep the point zoomed about, stay inside every gap, and stop at MIN_SPAN_DA', () => {
    const ext: [number, number] = [-1000, 2000]
    expect(zoomBy([-650, 650], 0.5, ext)).toEqual([-325, 325])
    // About +100: it stays at the same place on the axis (750 of 1300 Da from the left).
    const z = zoomBy([-650, 650], 0.5, ext, 100)
    expect(z[0]).toBeCloseTo(-275, 9)
    expect(z[1]).toBeCloseTo(375, 9)
    expect((100 - z[0]) / (z[1] - z[0])).toBeCloseTo(750 / 1300, 9)
    // Out past every gap: the extent.
    expect(zoomBy([-650, 650], 4, ext)).toEqual(ext)
    // In past the narrowest zoom: MIN_SPAN_DA.
    const tiny = zoomBy([0, 0.06], 0.5, ext)
    expect(tiny[1] - tiny[0]).toBeCloseTo(MIN_SPAN_DA, 9)
    // Panning keeps the width and stops at the ends.
    expect(panBy([-25, 25], 10, ext)).toEqual([-15, 35])
    expect(panBy([-25, 25], -5000, ext)).toEqual([-1000, -950])
    expect(panBy([-25, 25], 5000, ext)).toEqual([1950, 2000])
    // A range typed past the ends is moved inside, its width kept.
    expect(fitDomain([1990, 2010], ext)).toEqual([1980, 2000])
    expect(fitDomain([-5000, 5000], ext)).toEqual(ext)
  })

  it('x ticks carry the decimals of their step, and a range says its own', () => {
    expect(tickDecimals(-650, 650)).toBe(0)
    expect(tickDecimals(-1, 1)).toBe(1) // 0.5 Da steps
    expect(xTicks(-1, 1)).toEqual([-1, -0.5, 0, 0.5, 1])
    expect(tickDecimals(0.9, 1.1)).toBe(2) // 0.05 Da steps
    expect(rangeText(-650, 650)).toBe('−650 to +650 Da')
    expect(rangeText(-25, 25)).toBe('−25 to +25 Da')
    expect(rangeText(0.95, 1.05)).toBe('+0.95 to +1.05 Da')
  })
})

describe('picking: the tallest row within 3 px', () => {
  it('pickAt takes the tallest within the tolerance, else the nearest within 8, else none', () => {
    const xs = [100, 101, 102.5, 110]
    const n = [1, 150, 90, 5]
    expect(pickAt(xs, n, 100)).toEqual({ top: 1, rows: [0, 1, 2] })
    // Nothing within 3: the nearest within 8 alone (102.5 is 3.5 away, 110 is 4).
    expect(pickAt(xs, n, 106)).toEqual({ top: 2, rows: [2] })
    expect(pickAt(xs, n, 200)).toBeNull()
    // A tie goes to the nearer.
    expect(pickAt([10, 12], [5, 5], 11.8)).toEqual({ top: 1, rows: [0, 1] })
    // A shift goes before an unshifted row, however tall (the zero bin).
    expect(pickAt(xs, [973, 150, 90, 5], 100, { shifted: [false, true, true, true] })).toEqual({ top: 1, rows: [0, 1, 2] })
    expect(pickAt(xs, [973, 150, 90, 5], 100, { shifted: [false, false, true, true] })).toEqual({ top: 2, rows: [0, 1, 2] })
    // With no shift there, the tallest.
    expect(pickAt(xs, [973, 150, 90, 5], 100, { shifted: [false, false, false, true] })).toEqual({ top: 0, rows: [0, 1, 2] })
    // The tolerance in SVG units: 3 screen pixels at 2 units per pixel.
    expect(pickAt(xs, n, 106.5, { tol: 6 })).toEqual({ top: 1, rows: [1, 2, 3] })
  })

  it('groupText names the unshifted spectra a shift shown stands beside', () => {
    expect(groupText({ rows: 9, spectra: 30, unshifted: 0 })).toBe('the tallest of 9 rows here (30 spectra)')
    expect(groupText({ rows: 100, spectra: 1547, unshifted: 985 })).toBe('the tallest shifted row of 100 rows here (1,547 spectra, 985 of them unshifted)')
  })

  it('columnsOf groups the rows within 3 units of the first, shown by the tallest', () => {
    expect(columnsOf([0, 1, 3, 3.5, 10], [1, 5, 2, 9, 1])).toEqual([
      { top: 1, rows: [0, 1, 2] },
      { top: 3, rows: [3] },
      { top: 4, rows: [4] }
    ])
    // A shift before an unshifted row; wider stops at 2 units per pixel.
    expect(columnsOf([0, 1, 3, 3.5, 10], [1, 5, 2, 9, 1], { shifted: [true, false, true, true, true] })).toEqual([
      { top: 2, rows: [0, 1, 2] },
      { top: 3, rows: [3] },
      { top: 4, rows: [4] }
    ])
    expect(columnsOf([0, 1, 3, 3.5, 10], [1, 5, 2, 9, 1], { width: 6 })).toEqual([
      { top: 3, rows: [0, 1, 2, 3] },
      { top: 4, rows: [4] }
    ])
  })

  it("the pointer on the oxidation pixel of Dave's run shows the oxidation row, not a one-spectrum row beside it", async () => {
    const { container } = render(<MassGapChart bins={dave()} window={0.02} windowFrom="report" source="S4_93.delta.tsv" />)
    const svg = sizeSvg(container)
    // 1.23.2 showed the row nearest the exact pointer x: on the whole pixel
    // 427 it was +15.981 Da with 1 spectrum. Every row within 3 px now: the
    // tallest is +15.996 Da (67 spectra).
    await act(async () => void fireEvent.pointerMove(svg, { clientX: 427, clientY: 100 }))
    const tip = screen.getByRole('tooltip').textContent ?? ''
    expect(tip).toMatch(/^67 spectraat \+15\.996 Da/)
    expect(tip).toMatch(/the tallest of \d+ rows here \(\d+ spectra\)/)
    expect(tip).toContain('Best name: Oxidation@Y/M/E/F/W')
    expect(tip).toContain('Localized: 8 of 67; sites N-term|M:2, N-term|Y:2, E:1, N-term|F:1, N-term|W:1, Y:1')
    // The −43 Da stick: 35 spectra, the CLI's name (no bundled mark).
    await act(async () => void fireEvent.pointerMove(svg, { clientX: xAt(-42.999), clientY: 100 }))
    expect(screen.getByRole('tooltip').textContent).toMatch(/^35 spectraat −42\.999 Da/)
    expect(screen.getByRole('tooltip').textContent).toContain('Best name: Methyl@C[-Carbamidomethyl]')
    expect(screen.getByRole('tooltip').textContent).toContain('no known mass (bundled list) within 0.02 Da')
  })

  it('at ±650 Da the pointer and the keyboard reach deamidation, not the zero bin that shares its pixels', async () => {
    // Review of PR 383: at +0.985 Da the 973-spectrum zero bin lay within 3
    // px and always won, so the tallest shift (150 spectra, labelled on the
    // chart) could be inspected only after a zoom.
    const { container } = render(<MassGapChart bins={dave()} window={0.02} windowFrom="run" toleranceUnit="ppm" source="S4_93.delta.tsv" />)
    const svg = sizeSvg(container)
    await act(async () => void fireEvent.pointerMove(svg, { clientX: xAt(0.985), clientY: 100 }))
    // The 100 rows within 3 px (python over the file): 1,547 spectra, 985 of them under 0.5 Da.
    const tip = screen.getByRole('tooltip').textContent ?? ''
    expect(tip).toMatch(/^150 spectraat \+0\.985 Da/)
    expect(tip).toContain('the tallest shifted row of 100 rows here (1,547 spectra, 985 of them unshifted)')
    expect(tip).toContain('Best name: Deamidated@Q/N')
    // Right on 0 the same rows: still the shift.
    await act(async () => void fireEvent.pointerMove(svg, { clientX: xAt(0), clientY: 100 }))
    expect(screen.getByRole('tooltip').textContent).toMatch(/^150 spectraat \+0\.985 Da/)
    // The keyboard, unzoomed.
    const plot = screen.getByRole('group', { name: /^Mass-gap chart:/ })
    expect(plot.getAttribute('aria-label')).toContain('the tallest within 3 pixels, a shift before the zero bin')
    await act(async () => void fireEvent.keyDown(plot, { key: 'Home' }))
    for (let i = 0; i < 400 && !/at \+0\.985 Da/.test(screen.getByRole('tooltip').textContent ?? ''); i++)
      await act(async () => void fireEvent.keyDown(plot, { key: 'ArrowRight' }))
    expect(screen.getByRole('tooltip').textContent).toMatch(/^150 spectraat \+0\.985 Da/)
    expect(footnote()).not.toMatch(/zoomed/)
    const said = document.querySelector('.mg-chart .sr-only[aria-live]')?.textContent ?? ''
    expect(said).toMatch(/^\+0\.985 Da: 150 spectra; the tallest shifted row of \d+ rows here \(\d[\d,]* spectra, \d[\d,]* of them unshifted\)/)
  })

  it('a keyboard stop is 3 screen pixels wide, as the pointer pick is, whatever the width the chart is drawn at', async () => {
    // Three rows 4 SVG units apart (7.1 Da at ±650 Da), then one far off.
    const d = (4 / 732) * 1300
    const bins: GapBin[] = [
      { gap: 100, key: '100', spectra: 5 },
      { gap: 100 + d, key: 'b', spectra: 9 },
      { gap: 100 + 2 * d, key: 'c', spectra: 2 },
      { gap: 300, key: '300', spectra: 3 }
    ]
    const stops = async (svgWidth: number | null): Promise<string[]> => {
      if (svgWidth != null) {
        vi.spyOn(Element.prototype, 'getBoundingClientRect').mockReturnValue({ left: 0, top: 0, width: svgWidth, height: 100, right: svgWidth, bottom: 100, x: 0, y: 0, toJSON: () => ({}) } as DOMRect)
        vi.stubGlobal(
          'ResizeObserver',
          class {
            constructor(private cb: () => void) {}
            observe(): void {
              this.cb()
            }
            disconnect(): void {}
          }
        )
      }
      const { unmount } = render(<MassGapChart bins={bins} window={0.02} source="d" />)
      await flush()
      const plot = screen.getByRole('group', { name: /^Mass-gap chart:/ })
      const out: string[] = []
      await act(async () => void fireEvent.keyDown(plot, { key: 'Home' }))
      for (let i = 0; i < 4; i++) {
        out.push((screen.getByRole('tooltip').textContent ?? '').replace(/spectra.*$/, ''))
        await act(async () => void fireEvent.keyDown(plot, { key: 'ArrowRight' }))
      }
      unmount()
      vi.unstubAllGlobals()
      vi.restoreAllMocks()
      return out
    }
    // Unmeasured (or drawn 800 px wide): 3 units, every row its own stop.
    expect(await stops(null)).toEqual(['5 ', '9 ', '2 ', '3 '])
    expect(await stops(800)).toEqual(['5 ', '9 ', '2 ', '3 '])
    // Drawn 400 px wide, 3 pixels are 6 units: the first two rows share a stop.
    expect(await stops(400)).toEqual(['9 ', '2 ', '3 ', '3 '])
  })

  it('the keyboard stops on the tallest row of each stop, and says how many rows it stands for', async () => {
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const plot = screen.getByRole('group', { name: /^Mass-gap chart: 4,027 placed spectra in 1,394 gap peaks/ })
    await click(screen.getByRole('button', { name: '±25 Da' }))
    await act(async () => void fireEvent.keyDown(plot, { key: 'Home' }))
    for (let i = 0; i < 200 && !/at \+0\.985 Da/.test(screen.getByRole('tooltip').textContent ?? ''); i++)
      await act(async () => void fireEvent.keyDown(plot, { key: 'ArrowRight' }))
    const tip = screen.getByRole('tooltip').textContent ?? ''
    expect(tip).toMatch(/^150 spectraat \+0\.985 Da/)
    expect(tip).toContain('Best name: Deamidated@Q/N')
    const said = document.querySelector('.mg-chart .sr-only[aria-live]')?.textContent ?? ''
    expect(said).toMatch(/^\+0\.985 Da: 150 spectra; the tallest of \d+ rows here \(\d+ spectra\); best name Deamidated@Q\/N; 31 localized \(Q:16, N:14, N-term\|I:1\)/)
    // + zooms about the stop and keeps it.
    await act(async () => void fireEvent.keyDown(plot, { key: '+' }))
    // About +0.985: −12.0 to +13.0 Da (0.985 stays 52 % from the left).
    expect(footnote()).toMatch(/shown −12 to \+13 Da \(zoomed\)/)
    expect(screen.getByRole('tooltip').textContent).toMatch(/^150 spectraat \+0\.985 Da/)
  })
})

describe('labels', () => {
  it('a row is named by its best name, else by a reading most of its spectra share, never by a minority one', () => {
    const b = (interps: { name: string; n: number }[], best?: string): GapBin => ({ gap: 16, key: '16', spectra: 67, interps, ...(best ? { best } : {}) })
    expect(binName(b([{ name: '?', n: 54 }, { name: 'sub:A->S', n: 8 }, { name: 'sub:F->Y', n: 5 }]))).toBeNull()
    expect(binName(b([{ name: 'mod:Oxidation (M)', n: 40 }, { name: '?', n: 27 }]))).toBe('mod:Oxidation (M)')
    // Exactly half is no majority.
    expect(binName({ gap: 1, key: '1', spectra: 150, interps: [{ name: 'sub:Q->E', n: 75 }] })).toBeNull()
    expect(binName(b([{ name: '?', n: 54 }, { name: 'sub:A->S', n: 8 }], 'Oxidation@Y/M/E/F/W'))).toBe('Oxidation@Y/M/E/F/W')
  })

  it("Dave's run: the labels carry the CLI's best names, none a substitution", () => {
    const { container } = render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const labels = [...container.querySelectorAll('.mg-label')].map((t) => t.textContent ?? '')
    // 1.23.2: "+15.996 sub:A->S", "+31.993 sub:P->E", "−131.036", "+229.151".
    expect(labels.length).toBeGreaterThan(0)
    expect(labels.some((l) => /sub:/.test(l))).toBe(false)
    expect(labels[0]).toBe('+0.985 Deamidated@Q/N')
    expect(labels).toContain('+15.996 Oxidation@Y/M/E/F/W')
  })
})

describe('legend keys', () => {
  it('keys every line drawn: full, dotted (when one is drawn) and faint, and says what no line means', async () => {
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const keys = legend().split(' | ')
    expect(keys[0]).toBe('Spectra per gap peak')
    expect(keys[1]).toMatch(/^Known mass \(bundled list\) within ±0\.02 Da of a row with ≥ 2 spectra \(\d+\)$/)
    // The isotope error +1 mark (the 1.0060 row, 53 spectra) is drawn dotted.
    expect(keys).toContain('Isotope error or missed-cleavage residue, not a modification')
    expect(document.querySelectorAll('.mg-mark.isotope.hit').length).toBeGreaterThan(0)
    expect(keys[keys.length - 1]).toBe('No line: mass not in the bundled list; see Best name in the Mass-shift table')
    expect(keys.some((k) => k.startsWith('Other known mass'))).toBe(false)
    await click(screen.getByRole('checkbox', { name: 'All Unimod marks' }))
    expect(legend()).toMatch(/Other known mass \(bundled list\) \(\d+\)/)
  })

  it('no dotted key without a dotted line; no Best name pointer without best names; an assumed window says so', () => {
    const bins: GapBin[] = [
      { gap: 0, key: '0.0000', spectra: 100 },
      { gap: 15.995, key: '15.9950', spectra: 10 }
    ]
    render(<MassGapChart bins={bins} window={0.5} windowFrom="assumed" source="d" />)
    expect(legend()).toBe(
      'Spectra per gap peak | Known mass (bundled list) within ±0.5 Da (assumed) of a row with ≥ 2 spectra (1) | No line: mass not in the bundled list'
    )
  })
})

describe('exact isobars are named together', () => {
  it('Dehydrated and Glu->pyro-Glu: one mass, both names, everywhere', async () => {
    const m = nearestMark(-18.0106, 0.02)!
    expect(isobarsOf(m).map((x) => x.name)).toEqual(['Dehydrated', 'Glu->pyro-Glu'])
    expect(markLabel(m)).toBe('Dehydrated (S, T) / Glu->pyro-Glu (N-term E)')
    expect(markNames(m)).toBe('Dehydrated / Glu->pyro-Glu')
    // One line for the mass.
    expect(marksIn(-18.1, -17.9).length).toBe(1)
    // A mark without an isobar keeps its own name.
    expect(markLabel(nearestMark(15.995, 0.02)!)).toBe('Oxidation (M)')
    const bins: GapBin[] = [
      { gap: 0, key: '0.0000', spectra: 100 },
      { gap: -18.011, key: '-18.0110', spectra: 4 }
    ]
    const { container } = render(<MassGapChart bins={bins} window={0.02} source="d" />)
    expect([...container.querySelectorAll('.mg-mark title')].map((t) => t.textContent)).toEqual(['Dehydrated (S, T) / Glu->pyro-Glu (N-term E) −18.0106 Da'])
    expect([...container.querySelectorAll('.mg-label')].map((t) => t.textContent)).toEqual(['−18.011 Dehydrated / Glu->pyro-Glu'])
    await click(screen.getByRole('button', { name: 'Bins' }))
    const row = within(screen.getByRole('grid', { name: 'Gap peaks' })).getAllByRole('row')[1]
    expect(row.textContent).toContain('Dehydrated (S, T) / Glu->pyro-Glu (N-term E)')
  })
})

describe('drawing order and cut sticks', () => {
  it('draws the marks over the sticks, so a mark at a tall or cut stick shows', () => {
    const { container } = render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const sticks = [...container.querySelectorAll('.mg-stick')]
    const marks = [...container.querySelectorAll('.mg-mark')]
    expect(marks.length).toBeGreaterThan(0)
    const last = sticks[sticks.length - 1]
    for (const m of marks) expect(last.compareDocumentPosition(m) & Node.DOCUMENT_POSITION_FOLLOWING).toBeTruthy()
  })

  it("Dave's view (window assumed 0.5 Da): only the zero bin is cut, and its label stands alone", () => {
    // 1.23.2 left the shifts within 2 x 0.5 Da of 0 out of the y scale and
    // drew "⫽ 973", "⫽ 150" and "⫽ 90" over each other at x 422.0 and 422.6.
    // The y scale now takes every shift the tables list (0.5 Da or more).
    const { container } = render(<MassGapChart bins={dave()} window={0.5} windowFrom="assumed" source="S4_93.delta.tsv" />)
    expect([...container.querySelectorAll('.mg-cut')].map((t) => t.textContent)).toEqual(['⫽ 973'])
    expect(footnote()).toMatch(/the zero bin \(973\) is cut at 150;/)
  })

  it('cut labels that would overprint go one line down each and name their gap', () => {
    const l = cutLabels([
      { x: 422.0, gap: 0, spectra: 973 },
      { x: 422.6, gap: 0.985, spectra: 150 },
      { x: 422.6, gap: 0.9905, spectra: 90 },
      { x: 600, gap: 100, spectra: 50 }
    ])
    expect(l.map((c) => [c.text, c.line])).toEqual([
      ['⫽ 973 at 0', 0],
      ['⫽ 150 at +0.985', 1],
      ['⫽ 90 at +0.991', 2],
      ['⫽ 50', 0]
    ])
  })
})

describe('zoom', () => {
  it('a drag across the plot zooms; Reset zoom returns to the range; the range buttons are not pressed while zoomed', async () => {
    const { container } = render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const svg = sizeSvg(container)
    await act(async () => void fireEvent.pointerDown(svg, { button: 0, clientX: xAt(-20), clientY: 100, pointerId: 1 }))
    await act(async () => void fireEvent.pointerMove(svg, { clientX: xAt(40), clientY: 100, pointerId: 1 }))
    expect(container.querySelector('.mg-brush')).not.toBeNull()
    await act(async () => void fireEvent.pointerUp(svg, { clientX: xAt(40), clientY: 100, pointerId: 1 }))
    expect(container.querySelector('.mg-brush')).toBeNull()
    expect(footnote()).toMatch(/shown −20 to \+40 Da \(zoomed\);/)
    expect(screen.getByRole('button', { name: '±650 Da' }).getAttribute('aria-pressed')).toBe('false')
    expect(document.querySelector('.mg-zoom-said')?.textContent).toBe('Zoomed to −20 to +40 Da')
    // The sticks are those of the zoom, the axis in its own steps.
    const shown = dave().filter((b) => b.gap >= -20 && b.gap <= 40)
    expect(container.querySelectorAll('.mg-stick').length).toBe(shown.length)
    await click(screen.getByRole('button', { name: 'Reset zoom' }))
    expect(footnote()).toMatch(/shown −650 to \+650 Da;/)
    expect(screen.getByRole('button', { name: '±650 Da' }).getAttribute('aria-pressed')).toBe('true')
    // A click is no drag.
    await act(async () => void fireEvent.pointerDown(svg, { button: 0, clientX: 300, clientY: 100, pointerId: 1 }))
    await act(async () => void fireEvent.pointerUp(svg, { clientX: 302, clientY: 100, pointerId: 1 }))
    expect(footnote()).not.toMatch(/zoomed/)
  })

  it('the zoom ends where the button comes up, though React has not drawn the last moves yet', async () => {
    // React renders a pointermove's update later, in a task of its own; a
    // fast release can come first (WebKit on Linux, ui.yml 50156650309: a
    // drag to +40 Da zoomed to +4.9 Da, the brush of four moves before).
    // One act() holds the renders back until the button is up.
    const { container } = render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const svg = sizeSvg(container)
    await act(async () => void fireEvent.pointerDown(svg, { button: 0, clientX: xAt(-30), clientY: 100, pointerId: 1 }))
    await act(async () => {
      fireEvent.pointerMove(svg, { clientX: xAt(5), clientY: 100, pointerId: 1 })
      fireEvent.pointerMove(svg, { clientX: xAt(20), clientY: 100, pointerId: 1 })
      fireEvent.pointerUp(svg, { clientX: xAt(40), clientY: 100, pointerId: 1 })
    })
    expect(container.querySelector('.mg-brush')).toBeNull()
    expect(footnote()).toMatch(/shown −30 to \+40 Da \(zoomed\);/)
  })

  it('works without a mouse: + and − on the plot, Shift with the arrows pans, 0 resets; the buttons do the same', async () => {
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const plot = screen.getByRole('group', { name: /^Mass-gap chart:/ })
    expect(plot.getAttribute('tabindex')).toBe('0')
    expect(plot.getAttribute('aria-label')).toMatch(/plus and minus zoom, Shift with the arrows pans, 0 resets the zoom\.$/)
    await act(async () => void fireEvent.keyDown(plot, { key: '+' }))
    expect(footnote()).toMatch(/shown −325 to \+325 Da \(zoomed\)/)
    await act(async () => void fireEvent.keyDown(plot, { key: 'ArrowRight', shiftKey: true }))
    expect(footnote()).toMatch(/shown −260 to \+390 Da \(zoomed\)/)
    await act(async () => void fireEvent.keyDown(plot, { key: '-' }))
    expect(footnote()).toMatch(/shown −585 to \+715 Da \(zoomed\)/)
    await act(async () => void fireEvent.keyDown(plot, { key: '0' }))
    expect(footnote()).toMatch(/shown −650 to \+650 Da;/)
    expect(document.querySelector('.mg-zoom-said')?.textContent).toBe('Zoom reset: ±650 Da, −650 to +650 Da')
    await click(screen.getByRole('button', { name: 'Zoom in' }))
    expect(footnote()).toMatch(/shown −325 to \+325 Da \(zoomed\)/)
    await click(screen.getByRole('button', { name: 'Zoom out' }))
    expect(footnote()).toMatch(/shown −650 to \+650 Da \(zoomed\)/)
    await click(screen.getByRole('button', { name: '±25 Da' }))
    expect(footnote()).toMatch(/shown −25 to \+25 Da \(zoomed\)/)
    // The axis of a ±25 Da zoom in 10 Da steps.
    expect([...document.querySelectorAll('.mg-axis')].map((t) => t.textContent)).toEqual(['−20', '−10', '0', '+10', '+20'])
  })

  it('a range button is announced as a zoom is, and the same words said again are a new announcement', async () => {
    // Review of PR 383: the range buttons cleared the zoom and left "Zoomed
    // to −25 to +25 Da" in the live region; the same zoom again changed nothing.
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    const said = (): Element => document.querySelector('.mg-zoom-said')!
    await click(screen.getByRole('button', { name: '±25 Da' }))
    expect(said().textContent).toBe('Zoomed to −25 to +25 Da')
    await click(screen.getByRole('button', { name: 'All gaps' }))
    expect(said().textContent).toBe('All gaps: −3,045 to +3,782 Da')
    expect(footnote()).toMatch(/shown −3,045 to \+3,782 Da;/)
    await click(screen.getByRole('button', { name: 'Central 98 %' }))
    expect(said().textContent).toBe('Central 98 %: −624 to +649 Da')
    await click(screen.getByRole('button', { name: '±25 Da' }))
    const first = said().firstElementChild
    await click(screen.getByRole('button', { name: '±25 Da' }))
    expect(said().textContent).toBe('Zoomed to −25 to +25 Da')
    expect(said().firstElementChild).not.toBe(first)
  })

  it('the range bar under the plot is a slider: its arrow keys pan, Home and End go to the ends, and it says the range', async () => {
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    await click(screen.getByRole('button', { name: '±25 Da' }))
    const bar = screen.getByRole('slider', { name: 'Gap range shown' })
    expect(bar.getAttribute('tabindex')).toBe('0')
    // Every gap: −2,913.25 to +3,650.73 Da, padded by 2 % (All gaps).
    expect(bar.getAttribute('aria-valuetext')).toBe('−25 to +25 Da, of −3,045 to +3,782 Da')
    await act(async () => void fireEvent.keyDown(bar, { key: 'ArrowRight' }))
    expect(bar.getAttribute('aria-valuetext')).toMatch(/^−20 to \+30 Da, of /)
    await act(async () => void fireEvent.keyDown(bar, { key: 'PageDown' }))
    expect(bar.getAttribute('aria-valuetext')).toMatch(/^−70 to −20 Da, of /)
    await act(async () => void fireEvent.keyDown(bar, { key: 'Home' }))
    expect(bar.getAttribute('aria-valuetext')).toMatch(/^−3,044\.5 to −2,994\.5 Da, of /)
    await act(async () => void fireEvent.keyDown(bar, { key: '+' }))
    expect(bar.getAttribute('aria-valuetext')).toMatch(/^−3,032 to −3,007 Da, of /)
    await act(async () => void fireEvent.keyDown(bar, { key: '0' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('−650 to +650 Da, of −3,045 to +3,782 Da')
  })

  it('the range bar stays inside itself when the range shown is wider than every gap, and its arrows pan there', async () => {
    // Review of PR 383: at ±650 Da over gaps from −20 to +40 Da the window
    // was drawn at left −1,008 %, width 2,083 %, and ArrowLeft zoomed to the gaps.
    const bins: GapBin[] = [
      { gap: -20, key: '-20', spectra: 3 },
      { gap: 0, key: '0', spectra: 100 },
      { gap: 15.995, key: '15.995', spectra: 10 },
      { gap: 40, key: '40', spectra: 4 }
    ]
    const { container } = render(<MassGapChart bins={bins} window={0.02} source="d" />)
    const bar = screen.getByRole('slider', { name: 'Gap range shown' })
    const win = (): string => (container.querySelector('.mg-nav-win') as HTMLElement).getAttribute('style') ?? ''
    expect(bar.getAttribute('aria-valuetext')).toBe('−650 to +650 Da, of −650 to +650 Da')
    expect(win()).toBe('left: 0%; width: 100%;')
    await act(async () => void fireEvent.keyDown(bar, { key: 'ArrowLeft' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('−650 to +650 Da, of −650 to +650 Da')
    await act(async () => void fireEvent.keyDown(bar, { key: '+' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('−325 to +325 Da, of −650 to +650 Da')
    await act(async () => void fireEvent.keyDown(bar, { key: 'ArrowLeft' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('−390 to +260 Da, of −650 to +650 Da')
    // Zoom out goes back to ±650 Da, no further.
    await click(screen.getByRole('button', { name: 'Zoom out' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('−650 to +650 Da, of −650 to +650 Da')
    expect((screen.getByRole('button', { name: 'Zoom out' }) as HTMLButtonElement).disabled).toBe(true)
    // All gaps: the bar is every gap.
    await click(screen.getByRole('button', { name: 'All gaps' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('−21.2 to +41.2 Da, of −21.2 to +41.2 Da')
    expect(win()).toBe('left: 0%; width: 100%;')
    // The window is always inside the bar, at least 0.5 % wide.
    expect(barWindow(-650, 650, [-21.2, 41.2])).toEqual({ left: 0, width: 100 })
    const near = barWindow(10, 10.01, [-100, 100])
    expect(near.left).toBeCloseTo(55, 9)
    expect(near.width).toBe(0.5)
    expect(barWindow(99.99, 100, [-100, 100])).toEqual({ left: 99.5, width: 0.5 })
  })

  it('persists while the view switches to Bins and back; Bins lists the gaps of the zoom, and its fields zoom the chart', async () => {
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    await click(screen.getByRole('button', { name: '±25 Da' }))
    await click(screen.getByRole('button', { name: 'Bins' }))
    // The 174 rows with a shift from −25 to +25 Da (python over the file), of 1,381.
    const grid = screen.getByRole('grid', { name: 'Gap peaks' })
    expect(grid.getAttribute('aria-rowcount')).toBe('175')
    expect(screen.getByText(/^174 of 1,381 rows/)).toBeTruthy()
    const from = screen.getByRole('spinbutton', { name: 'Gap from (Da)' }) as HTMLInputElement
    const to = screen.getByRole('spinbutton', { name: 'to (Da)' }) as HTMLInputElement
    expect([from.value, to.value]).toEqual(['-25', '25'])
    // Typing a range zooms the chart to it.
    await act(async () => void fireEvent.change(from, { target: { value: '-50' } }))
    await act(async () => void fireEvent.change(to, { target: { value: '-40' } }))
    expect(screen.getByRole('grid', { name: 'Gap peaks' }).getAttribute('aria-rowcount')).toBe(String(dave().filter((b) => b.gap >= -50 && b.gap <= -40 && Math.abs(b.gap) >= 0.5).length + 1))
    await click(screen.getByRole('button', { name: 'Chart' }))
    expect(footnote()).toMatch(/shown −50 to −40 Da \(zoomed\)/)
    // Reset on the chart lists every gap again.
    await click(screen.getByRole('button', { name: 'Reset zoom' }))
    await click(screen.getByRole('button', { name: 'Bins' }))
    expect(screen.getByRole('grid', { name: 'Gap peaks' }).getAttribute('aria-rowcount')).toBe('1382')
    expect((screen.getByRole('spinbutton', { name: 'Gap from (Da)' }) as HTMLInputElement).value).toBe('')
  })

  it('a range typed in Bins is taken as typed, past the gaps too: Bins lists exactly its rows', async () => {
    // Review of PR 383: 100 to 5,000 Da was moved inside every gap, to
    // −1,118 to +3,782 Da, and listed 1,264 rows, 816 of them below 100 Da;
    // 5,000 to 6,000 Da listed 3 rows.
    const { container } = render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    await click(screen.getByRole('button', { name: 'Bins' }))
    const from = screen.getByRole('spinbutton', { name: 'Gap from (Da)' }) as HTMLInputElement
    const to = screen.getByRole('spinbutton', { name: 'to (Da)' }) as HTMLInputElement
    await act(async () => void fireEvent.change(from, { target: { value: '100' } }))
    await act(async () => void fireEvent.change(to, { target: { value: '5000' } }))
    // 448 rows from 100 to 5,000 Da (python over the file).
    expect(screen.getByRole('grid', { name: 'Gap peaks' }).getAttribute('aria-rowcount')).toBe('449')
    expect(container.querySelector('.mg-bins-range')?.textContent).toMatch(/^The chart's zoom: \+100 to \+5,000 Da\./)
    expect([from.value, to.value]).toEqual(['100', '5000'])
    // Past every gap: none.
    await act(async () => void fireEvent.change(from, { target: { value: '5000' } }))
    await act(async () => void fireEvent.change(to, { target: { value: '6000' } }))
    expect(screen.queryByRole('grid', { name: 'Gap peaks' })).toBeNull()
    expect(screen.getByText('No gap with a shift from +5,000 to +6,000 Da.')).toBeTruthy()
    // The chart shows the range typed, empty, and the range bar holds it.
    await click(screen.getByRole('button', { name: 'Chart' }))
    expect(footnote()).toMatch(/shown \+5,000 to \+6,000 Da \(zoomed\); 1,394 gap peaks \(4,027 spectra\) lie outside this range/)
    expect(container.querySelectorAll('.mg-stick').length).toBe(0)
    const bar = screen.getByRole('slider', { name: 'Gap range shown' })
    expect(bar.getAttribute('aria-valuetext')).toBe('+5,000 to +6,000 Da, of −3,045 to +6,000 Da')
    const style = (container.querySelector('.mg-nav-win') as HTMLElement).getAttribute('style') ?? ''
    const [left, width] = [...style.matchAll(/([\d.]+)%/g)].map((m) => Number(m[1]))
    expect(left + width).toBeLessThanOrEqual(100 + 1e-9)
    // Its arrows pan back towards the gaps.
    await act(async () => void fireEvent.keyDown(bar, { key: 'ArrowLeft' }))
    expect(bar.getAttribute('aria-valuetext')).toBe('+4,900 to +5,900 Da, of −3,045 to +5,900 Da')
    // One end left empty: that end of every gap.
    await click(screen.getByRole('button', { name: 'Bins' }))
    await act(async () => void fireEvent.change(screen.getByRole('spinbutton', { name: 'Gap from (Da)' }), { target: { value: '' } }))
    await act(async () => void fireEvent.change(screen.getByRole('spinbutton', { name: 'to (Da)' }), { target: { value: '-600' } }))
    expect(screen.getByRole('grid', { name: 'Gap peaks' }).getAttribute('aria-rowcount')).toBe(String(dave().filter((b) => b.gap <= -600).length + 1))
  })

  it('the Bins table: header tooltips, and the bundled-list column says what it is', async () => {
    render(<MassGapChart bins={dave()} window={0.02} source="S4_93.delta.tsv" />)
    await click(screen.getByRole('button', { name: 'Bins' }))
    const heads = within(screen.getByRole('grid', { name: 'Gap peaks' })).getAllByRole('columnheader')
    expect(heads.map((h) => (h.textContent ?? '').replace(/[↑↓]/g, '').trim())).toEqual([
      'Gap (Da)',
      'Best name',
      'Spectra',
      'Nearest known mass (usual site, not observed)',
      'Off by (mDa)',
      'Mass-gap report peak',
      'Placement interpretations'
    ])
    for (const h of heads) expect(h.querySelector('[title]')?.getAttribute('title') ?? h.getAttribute('title') ?? '', h.textContent ?? '').not.toBe('')
    // Each tooltip ends with its source, in the Mass-shift table's words.
    const tip = Object.fromEntries(heads.map((h) => [(h.textContent ?? '').replace(/[↑↓]/g, '').trim(), h.querySelector('[title]')?.getAttribute('title') ?? h.getAttribute('title') ?? '']))
    for (const c of ['Gap (Da)', 'Spectra']) expect(tip[c], c).toContain(SHIFT_SOURCE.bins)
    expect(tip['Best name']).toContain(SHIFT_SOURCE.bestName)
    expect(tip['Best name']).toContain('else the composition')
    for (const c of [NEAREST_MASS_LABEL, 'Off by (mDa)']) expect(tip[c], c).toContain(SHIFT_SOURCE.list)
    expect(tip[NEAREST_MASS_LABEL]).toContain('68 masses of the bundled list')
    expect(tip['Mass-gap report peak']).toContain(SHIFT_SOURCE.massgap)
    expect(tip['Placement interpretations']).toContain(SHIFT_SOURCE.recon)
  })
})

describe('the window from the run', () => {
  it('runToleranceUnit: the reports, else the unit sent, else the default the CLI used; null without parameters', () => {
    expect(runToleranceUnit([], { fragment_tolerance: '20', fragment_tolerance_unit: 'ppm' })).toBe('ppm')
    expect(runToleranceUnit([], { fragment_tolerance: '0.5', fragment_tolerance_unit: 'Da' })).toBe('Da')
    expect(runToleranceUnit([], { extension: '3' })).toBe('ppm')
    expect(runToleranceUnit([], null)).toBeNull()
    // The report states the tolerance the run used.
    expect(runToleranceUnit([parseReport(daveMassgap, '/r/S4_93.massgap.tsv')], { fragment_tolerance: '0.5', fragment_tolerance_unit: 'Da' })).toBe('ppm')
  })

  it("ReconView: a survey run without a mass-gap report matches with the CLI's window for its tolerance unit, and the caption says where it came from", async () => {
    const mock = installMockBridge()
    mock.reportFiles = { [DELTA]: daveDelta }
    const { unmount } = render(<ReconView massgap={null} tables={{ delta: DELTA }} onOpen={vi.fn()} toleranceUnit="ppm" />)
    await flush()
    await flush()
    const cap = document.querySelector('.mg-chart figcaption')?.textContent ?? ''
    expect(cap).toContain("window 0.02 Da, as FASTag sets it for a fragment tolerance in ppm (no mass-gap report)")
    expect(cap).not.toMatch(/assumed/)
    // +54.0105 (15 spectra; the CLI: MG-H1@R at −0.0 ppm) lies 91 mDa from
    // Cation:Fe[II]: no mark within 0.02 Da.
    const row = within(screen.getByRole('grid', { name: 'Mass-shift table' })).getAllByRole('row').find((r) => r.textContent?.startsWith('54.0105'))
    expect(row?.textContent).not.toContain('Cation:Fe[II]')
    unmount()
    // Without the run's parameters (a file opened from disk): assumed, as before.
    render(<ReconView massgap={null} tables={{ delta: DELTA }} onOpen={vi.fn()} />)
    await flush()
    await flush()
    expect(document.querySelector('.mg-chart figcaption')?.textContent).toContain('window assumed 0.5 Da (no mass-gap report)')
    const row2 = within(screen.getByRole('grid', { name: 'Mass-shift table' })).getAllByRole('row').find((r) => r.textContent?.startsWith('54.0105'))
    expect(row2?.textContent).toContain('Cation:Fe[II]')
  })
})
