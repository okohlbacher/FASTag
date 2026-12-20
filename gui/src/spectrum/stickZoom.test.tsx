// The stick plot's zoom and pan when React has not drawn the last step yet.
// React renders a wheel event's update in a task of its own, so several
// wheel events (and a press after them) can come before it: each must start
// from the step before, not from the range last drawn (the same race as the
// mass-shift zoom, PR 408, and the mark-up editor, PR 411). One act() holds
// the renders back. The plot is 1000 client pixels wide here (a client pixel
// is an SVG unit); without labels its left margin is PAD.l (48), its right
// one 12: the plot runs from x 48 to 988.
//
// The range is kept twice: drawn, and in a ref the handlers read. Every way
// it is set must set both; the last tests set it each way, then step.

import { act, fireEvent, render } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { StickPlot } from './SpectrumPanel'
import type { SpectrumPeaks } from './dump'
import type { Ladder, LadderPosition } from './ladder'

// Peaks every 50 from m/z 100 to 1100: the whole spectrum is m/z 70 to 1130.
const MZ = Array.from({ length: 21 }, (_, i) => 100 + 50 * i)
const spectrum: SpectrumPeaks = {
  nativeId: 'scan=1',
  index: 0,
  msLevel: 2,
  rt: null,
  precursor: 800,
  charge: 2,
  chargeGiven: 2,
  tolerance: 10,
  toleranceUnit: 'ppm',
  picked: false,
  deisotoped: true,
  tagged: true,
  nRead: MZ.length,
  mz: MZ,
  int: MZ.map((_, i) => 100 + i)
}

function mount(ladder: Ladder | null = null, s = spectrum) {
  const r = render(<StickPlot spectrum={s} ladder={ladder} />)
  const svg = r.container.querySelector<SVGSVGElement>('svg.sp-svg')!
  vi.spyOn(svg, 'getBoundingClientRect').mockReturnValue({ left: 0, top: 0, width: 1000, height: 300, right: 1000, bottom: 300, x: 0, y: 0, toJSON: () => ({}) } as DOMRect)
  return { ...r, svg }
}
type Mounted = ReturnType<typeof mount>
const plot = (): SVGSVGElement => mount().svg

/// The m/z range shown, as the plot says it (one decimal).
function shown(svg: SVGSVGElement): [number, number] {
  const m = /m\/z ([\d.]+) to ([\d.]+)/.exec(svg.getAttribute('aria-label') ?? '')!
  return [Number(m[1]), Number(m[2])]
}

// A quarter into the plot: m/z 70 + 0.25 × 1060 = 335.
const X = 48 + 0.25 * 940
// fireEvent returns false when the plot cancelled the event (the page does not scroll).
const wheelIn = (svg: SVGSVGElement, x = X): boolean => fireEvent.wheel(svg, { deltaY: -100, clientX: x, clientY: 100 })
const wheelOut = (svg: SVGSVGElement, x = X): boolean => fireEvent.wheel(svg, { deltaY: 100, clientX: x, clientY: 100 })

/// The next step starts from the range drawn: + zooms to 0.8 of it about its middle.
async function stepsFromDrawn(svg: SVGSVGElement): Promise<void> {
  const [a, b] = shown(svg)
  await act(async () => void fireEvent.keyDown(svg, { key: '+' }))
  const [c, d] = shown(svg)
  expect(c).toBeCloseTo((a + b) / 2 - 0.4 * (b - a), 0)
  expect(d).toBeCloseTo((a + b) / 2 + 0.4 * (b - a), 0)
}

// A ladder on the peaks at m/z 400 and 500: Zoom to ladder shows m/z 385 to 515.
const pos = (i: number): LadderPosition => ({ expected: MZ[i], peak: i, mz: MZ[i], deltaPpm: 0, deltaMz: 0 })
const LADDER: Ladder = { series: 'b', charge: 1, positions: [pos(6), pos(8)], residues: ['X'], matched: 2, complete: true }

afterEach(() => vi.restoreAllMocks())

describe('stick plot zoom', () => {
  it('three wheel steps before React draws one zoom as far as three drawn one by one', async () => {
    const drawn = plot()
    for (let i = 0; i < 3; i++) await act(async () => void wheelIn(drawn))
    // Each step 0.8 of the range, about m/z 335 under the pointer.
    const span = 1060 * 0.8 ** 3
    const [lo, hi] = shown(drawn)
    expect(lo).toBeCloseTo(335 - 0.25 * span, 1)
    expect(hi).toBeCloseTo(335 + 0.75 * span, 1)

    const fast = plot()
    await act(async () => {
      for (let i = 0; i < 3; i++) wheelIn(fast)
    })
    expect(shown(fast)).toEqual(shown(drawn))
  })

  it('a fast wheel step zooms about the m/z under the pointer where it is now', async () => {
    // The pointer moves between two steps: the second zooms about the m/z
    // under it in the range of the first step, not in the range drawn.
    const X2 = 48 + 0.75 * 940
    const drawn = plot()
    await act(async () => void wheelIn(drawn))
    await act(async () => void wheelIn(drawn, X2))
    // m/z 123 + 0.75 × 848 = 759 under the pointer, then a span of 678.4.
    expect(shown(drawn)).toEqual([250.2, 928.6])
    const fast = plot()
    await act(async () => {
      wheelIn(fast)
      wheelIn(fast, X2)
    })
    expect(shown(fast)).toEqual(shown(drawn))
  })

  it('a drag that starts before the wheel step is drawn pans the zoomed range', async () => {
    const svg = plot()
    await act(async () => {
      wheelIn(svg)
      fireEvent.pointerDown(svg, { button: 0, clientX: 500, clientY: 100, pointerId: 1 })
      // A tenth of the plot to the left: the range moves a tenth of its span up.
      fireEvent.pointerMove(svg, { clientX: 500 - 94, clientY: 100, pointerId: 1 })
    })
    const span = 1060 * 0.8
    const [lo, hi] = shown(svg)
    expect(lo).toBeCloseTo(335 - 0.25 * span + 0.1 * span, 1)
    expect(hi).toBeCloseTo(335 + 0.75 * span + 0.1 * span, 1)
  })

  it('the wheel zooms instead of scrolling the page, and scrolls it out of the whole spectrum', async () => {
    // React listens to the wheel passively, where preventDefault does nothing.
    // The plot opens at the whole spectrum: a step out cannot zoom there.
    const svg = plot()
    let scrolls = false
    await act(async () => void (scrolls = wheelOut(svg)))
    expect(scrolls).toBe(true)
    expect(shown(svg)).toEqual([70, 1130])
    await act(async () => void (scrolls = wheelIn(svg)))
    expect(scrolls).toBe(false)
    expect(shown(svg)).toEqual([123, 971])
    // Out about the same m/z: back to the whole spectrum, then once more.
    await act(async () => void (scrolls = wheelOut(svg)))
    expect(scrolls).toBe(false)
    expect(shown(svg)).toEqual([70, 1130])
    await act(async () => void (scrolls = wheelOut(svg)))
    expect(scrolls).toBe(true)
  })

  it('a wheel step out of the whole spectrum scrolls the page at m/z with decimals too', async () => {
    // Peaks from m/z 100.3 to 1000.7: the whole spectrum is m/z 73.288 to
    // 1027.712, and the step out of it lands a few ulp off.
    const { svg } = mount(null, { ...spectrum, mz: [100.3, 500, 1000.7], int: [1, 2, 3], nRead: 3 })
    let scrolls = false
    await act(async () => void (scrolls = wheelOut(svg)))
    expect(scrolls).toBe(true)
  })

  it('a wheel step in at the narrowest span scrolls the page', async () => {
    // 35 steps of 0.8 take m/z 1060 down to the narrowest span, 0.5; the 36th cannot zoom.
    const svg = plot()
    const scrolls: boolean[] = []
    await act(async () => {
      for (let i = 0; i < 36; i++) scrolls.push(wheelIn(svg))
    })
    expect(scrolls).toEqual([...Array<boolean>(35).fill(false), true])
    const [lo, hi] = shown(svg)
    expect(hi - lo).toBeCloseTo(0.5, 0)
  })

  it('a sideways wheel or swipe does not zoom and scrolls the page', async () => {
    // Shift+wheel and a sideways trackpad swipe come as deltaX with deltaY 0.
    const svg = plot()
    let scrolls = false
    await act(async () => void (scrolls = fireEvent.wheel(svg, { deltaX: 100, deltaY: 0, clientX: X, clientY: 100 })))
    expect(scrolls).toBe(true)
    expect(shown(svg)).toEqual([70, 1130])
  })

  it('the keys step from the last step too', async () => {
    // Keys are drawn before the next one in a browser (React renders a key's
    // update before the next task), but they read the same range.
    const drawn = plot()
    for (const key of ['+', '+', 'ArrowRight', 'ArrowRight', '-']) await act(async () => void fireEvent.keyDown(drawn, { key }))
    const fast = plot()
    await act(async () => {
      for (const key of ['+', '+', 'ArrowRight', 'ArrowRight', '-']) fireEvent.keyDown(fast, { key })
    })
    expect(shown(fast)).toEqual(shown(drawn))
    expect(shown(drawn)).not.toEqual([70, 1130])
  })

  it('another spectrum opens at its whole range, and the next step starts from there', async () => {
    const r = mount()
    await act(async () => void wheelIn(r.svg))
    expect(shown(r.svg)).toEqual([123, 971])
    // Peaks every 25 from m/z 200 to 700: the whole spectrum is m/z 185 to 715.
    const mz = MZ.map((_, i) => 200 + 25 * i)
    r.rerender(<StickPlot spectrum={{ ...spectrum, nativeId: 'scan=2', mz }} ladder={null} />)
    expect(shown(r.svg)).toEqual([185, 715])
    // A quarter into it, m/z 317.5; 0.8 of 530. From the range of the first
    // spectrum it would show m/z 185 to 715 again.
    await act(async () => void wheelIn(r.svg))
    expect(shown(r.svg)).toEqual([211.5, 635.5])
  })

  // Each other way the range is set (the wheel and + and − are above).
  const setters: [string, (r: Mounted) => void][] = [
    ['Zoom in', (r) => fireEvent.click(r.getByRole('button', { name: 'Zoom in' }))],
    ['Zoom out', (r) => fireEvent.click(r.getByRole('button', { name: 'Zoom out' }))],
    ['Zoom to ladder', (r) => fireEvent.click(r.getByRole('button', { name: 'Zoom to ladder' }))],
    ['Whole spectrum', (r) => fireEvent.click(r.getByRole('button', { name: 'Whole spectrum' }))],
    ['the 0 key', (r) => fireEvent.keyDown(r.svg, { key: '0' })],
    ['the Home key', (r) => fireEvent.keyDown(r.svg, { key: 'Home' })],
    ['the → key', (r) => fireEvent.keyDown(r.svg, { key: 'ArrowRight' })],
    ['the ← key', (r) => fireEvent.keyDown(r.svg, { key: 'ArrowLeft' })],
    [
      'a drag',
      (r) => {
        fireEvent.pointerDown(r.svg, { button: 0, clientX: 500, clientY: 100, pointerId: 1 })
        fireEvent.pointerMove(r.svg, { clientX: 500 - 94, clientY: 100, pointerId: 1 })
        fireEvent.pointerUp(r.svg, { clientX: 500 - 94, clientY: 100, pointerId: 1 })
      }
    ]
  ]
  it.each(setters)('%s sets the range the next step starts from', async (_, set) => {
    const r = mount(LADDER)
    await act(async () => void wheelIn(r.svg))
    const before = shown(r.svg)
    await act(async () => void set(r))
    expect(shown(r.svg)).not.toEqual(before)
    await stepsFromDrawn(r.svg)
  })
})
