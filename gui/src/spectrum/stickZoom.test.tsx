// The stick plot's zoom and pan when React has not drawn the last step yet.
// React renders a wheel event's update in a task of its own, so several
// wheel events (and a press after them) can come before it: each must start
// from the step before, not from the range last drawn (the same race as the
// mass-shift zoom, PR 408, and the mark-up editor, PR 411). One act() holds
// the renders back. The plot is 1000 client pixels wide here (a client pixel
// is an SVG unit); without labels its left margin is PAD.l (48), its right
// one 12: the plot runs from x 48 to 988.

import { act, fireEvent, render } from '@testing-library/react'
import { afterEach, describe, expect, it, vi } from 'vitest'
import { StickPlot } from './SpectrumPanel'
import type { SpectrumPeaks } from './dump'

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

function plot(): SVGSVGElement {
  const { container } = render(<StickPlot spectrum={spectrum} ladder={null} />)
  const svg = container.querySelector<SVGSVGElement>('svg.sp-svg')!
  vi.spyOn(svg, 'getBoundingClientRect').mockReturnValue({ left: 0, top: 0, width: 1000, height: 300, right: 1000, bottom: 300, x: 0, y: 0, toJSON: () => ({}) } as DOMRect)
  return svg
}

/// The m/z range shown, as the plot says it (one decimal).
function shown(svg: SVGSVGElement): [number, number] {
  const m = /m\/z ([\d.]+) to ([\d.]+)/.exec(svg.getAttribute('aria-label') ?? '')!
  return [Number(m[1]), Number(m[2])]
}

// A quarter into the plot: m/z 70 + 0.25 × 1060 = 335.
const X = 48 + 0.25 * 940
const wheelIn = (svg: SVGSVGElement, x = X): boolean => fireEvent.wheel(svg, { deltaY: -100, clientX: x, clientY: 100 })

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

  it('the wheel zooms and does not scroll the page', async () => {
    // React listens to the wheel passively, where preventDefault does nothing.
    const svg = plot()
    let scrolls = true
    await act(async () => void (scrolls = wheelIn(svg)))
    expect(scrolls).toBe(false)
    expect(shown(svg)).toEqual([123, 971])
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
})
