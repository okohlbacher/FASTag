// The mark-up editor's pointer drawing when React has not drawn the last
// moves yet. React renders a pointermove's update in a task of its own, so
// the last moves and the release can all come before it (WebKit on Linux;
// the same race as the mass-shift zoom, PR 408). One act() holds the renders
// back until the button is up. jsdom has no 2D canvas and a zero-sized
// bounding box: a client pixel is an image pixel here (fit 1), and the
// shapes are read from their rows.

import { act, fireEvent, render, screen, within } from '@testing-library/react'
import { describe, expect, it, vi } from 'vitest'
import MarkupEditor from './MarkupEditor'

function editor(): HTMLCanvasElement {
  const image = document.createElement('canvas')
  image.width = 400
  image.height = 200
  const { container } = render(<MarkupEditor image={image} numberBase={0} onDone={vi.fn()} onCancel={vi.fn()} />)
  return container.querySelector<HTMLCanvasElement>('canvas.fb-canvas')!
}

const at = (x: number, y: number): { clientX: number; clientY: number; pointerId: number } => ({ clientX: x, clientY: y, pointerId: 1 })

/// Shape @p n as its row gives it: left, top, width and height.
function box(n: number): number[] {
  const row = document.querySelector<HTMLElement>(`[data-shape-row="${n}"]`)!
  return ['left', 'top', 'width', 'height'].map((k) => Number((within(row).getByLabelText(`Shape ${n} ${k} in pixels`) as HTMLInputElement).value))
}

describe('drawing with the pointer', () => {
  it('a pen stroke keeps the moves and the release that come before React draws them', async () => {
    const canvas = editor()
    await act(async () => void fireEvent.click(screen.getByRole('button', { name: 'Pen' })))
    await act(async () => void fireEvent.pointerDown(canvas, { button: 0, ...at(10, 10) }))
    await act(async () => void fireEvent.pointerMove(canvas, at(20, 15)))
    await act(async () => {
      fireEvent.pointerMove(canvas, at(30, 20))
      fireEvent.pointerMove(canvas, at(50, 40))
      fireEvent.pointerUp(canvas, at(70, 60))
    })
    expect(document.querySelectorAll('[data-shape-row]')).toHaveLength(1)
    expect(document.querySelector('[data-shape-row="1"]')!.getAttribute('aria-label')).toBe('1: Pen')
    expect(box(1)).toEqual([10, 10, 60, 50])
  })

  it('a rectangle ends where the button comes up', async () => {
    const canvas = editor()
    await act(async () => void fireEvent.pointerDown(canvas, { button: 0, ...at(10, 10) }))
    await act(async () => void fireEvent.pointerMove(canvas, at(30, 30)))
    await act(async () => {
      fireEvent.pointerMove(canvas, at(60, 50))
      fireEvent.pointerUp(canvas, at(80, 70))
    })
    expect(document.querySelector('[data-shape-row="1"]')!.getAttribute('aria-label')).toBe('1: Rectangle')
    expect(box(1)).toEqual([10, 10, 70, 60])
  })

  it('a click draws nothing, with the rectangle or the pen', async () => {
    const canvas = editor()
    await act(async () => void fireEvent.pointerDown(canvas, { button: 0, ...at(10, 10) }))
    await act(async () => void fireEvent.pointerUp(canvas, at(10, 10)))
    await act(async () => void fireEvent.click(screen.getByRole('button', { name: 'Pen' })))
    await act(async () => void fireEvent.pointerDown(canvas, { button: 0, ...at(100, 100) }))
    await act(async () => void fireEvent.pointerUp(canvas, at(100, 100)))
    expect(document.querySelectorAll('[data-shape-row]')).toHaveLength(0)
  })
})
