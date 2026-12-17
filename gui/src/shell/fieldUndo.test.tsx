// Undo and redo in a text field on Linux (fieldUndo.ts; review of #375,
// 2026-12-16): Ctrl+Z and Ctrl+Shift+Z run the editing command in a text
// field, also in a dialog that keeps its keys from the window, and a part of
// the page with an undo of its own keeps the key outside its fields.

import { act, render } from '@testing-library/react'
import type { JSX, KeyboardEvent as ReactKeyboardEvent } from 'react'
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest'
import { historyKey } from '../feedback/shapes'
import { isWebKitGtk } from '../setup/shortcuts'
import { editableField, fieldEditOfKey, useFieldUndo, type FieldEditKey } from './fieldUndo'

const ev = (target: EventTarget | null, init: Partial<FieldEditKey> = {}): FieldEditKey => ({
  key: 'z',
  metaKey: false,
  ctrlKey: true,
  shiftKey: false,
  altKey: false,
  defaultPrevented: false,
  isComposing: false,
  target,
  ...init
})

const input = (type = 'text', more: { readOnly?: boolean; disabled?: boolean } = {}): HTMLInputElement => Object.assign(document.createElement('input'), { type, ...more })

describe('fieldEditOfKey', () => {
  it('Ctrl+Z undoes and Ctrl+Shift+Z redoes in a text field on Linux', () => {
    const ta = document.createElement('textarea')
    expect(fieldEditOfKey(ev(input()), true)).toBe('undo')
    expect(fieldEditOfKey(ev(input('search'), { key: 'Z', shiftKey: true }), true)).toBe('redo')
    expect(fieldEditOfKey(ev(ta), true)).toBe('undo')
    expect(fieldEditOfKey(ev(input('number')), true)).toBe('undo')
  })

  it('leaves the key alone elsewhere', () => {
    // Not Linux: the webview has its own undo key.
    expect(fieldEditOfKey(ev(input()), false)).toBeNull()
    // Not a text field: the mark-up editor's toolbar, a button, a checkbox, the page.
    for (const t of [document.createElement('div'), document.createElement('button'), input('checkbox'), document.body, null]) {
      expect(fieldEditOfKey(ev(t), true)).toBeNull()
    }
    expect(fieldEditOfKey(ev(input('text', { readOnly: true })), true)).toBeNull()
    expect(fieldEditOfKey(ev(input('text', { disabled: true })), true)).toBeNull()
    // A handler on the page took it first.
    expect(fieldEditOfKey(ev(input(), { defaultPrevented: true }), true)).toBeNull()
    // Other keys and modifiers.
    expect(fieldEditOfKey(ev(input(), { key: 'y' }), true)).toBeNull()
    expect(fieldEditOfKey(ev(input(), { ctrlKey: false }), true)).toBeNull()
    expect(fieldEditOfKey(ev(input(), { metaKey: true }), true)).toBeNull()
    expect(fieldEditOfKey(ev(input(), { altKey: true }), true)).toBeNull()
    expect(fieldEditOfKey(ev(input(), { isComposing: true }), true)).toBeNull()
  })

  it('knows a text field', () => {
    expect(editableField(input('email'))).toBe(true)
    expect(editableField(input('radio'))).toBe(false)
    expect(editableField(document.createElement('select'))).toBe(false)
    expect(editableField(window)).toBe(false)
  })
})

describe('isWebKitGtk', () => {
  const as = (platform: string, ua: string): boolean => {
    const p = vi.spyOn(navigator, 'platform', 'get').mockReturnValue(platform)
    const u = vi.spyOn(navigator, 'userAgent', 'get').mockReturnValue(ua)
    try {
      return isWebKitGtk()
    } finally {
      p.mockRestore()
      u.mockRestore()
    }
  }
  it('is the Linux WebKit webview only', () => {
    expect(as('Linux aarch64', 'Mozilla/5.0 (X11; Linux aarch64) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Safari/605.1.15')).toBe(true)
    // Chromium on Linux, WebKit on macOS, WebView2 on Windows.
    expect(as('Linux x86_64', 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0 Safari/537.36')).toBe(false)
    expect(as('MacIntel', 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko)')).toBe(false)
    expect(as('Win32', 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0 Safari/537.36 Edg/130.0')).toBe(false)
  })
})

describe('useFieldUndo', () => {
  let exec: ReturnType<typeof vi.fn>
  const had = 'execCommand' in document
  beforeEach(() => {
    exec = vi.fn(() => true)
    Object.defineProperty(document, 'execCommand', { value: exec, configurable: true, writable: true })
  })
  afterEach(() => {
    if (!had) delete (document as { execCommand?: unknown }).execCommand
  })

  // A part of the page with an undo of its own, as the mark-up editor
  // (MarkupEditor.tsx onKeyDown): it takes the key outside its fields.
  let own = 0
  function Page({ linux }: { linux: boolean }): JSX.Element {
    useFieldUndo(linux)
    const onKeyDown = (e: ReactKeyboardEvent): void => {
      if (/^(INPUT|TEXTAREA)$/.test((e.target as HTMLElement).tagName)) return
      if (historyKey(e)) {
        e.preventDefault()
        own++
      }
    }
    return (
      <div>
        <input aria-label="Title" />
        {/* A dialog that keeps its keys from the window (ParamSearch.tsx). */}
        <div onKeyDown={(e) => e.stopPropagation()}>
          <input aria-label="Search" />
        </div>
        <div onKeyDown={onKeyDown}>
          <button type="button">Rectangle</button>
          <input aria-label="Shape 1 left" type="number" />
        </div>
      </div>
    )
  }

  const press = (t: Element, init: KeyboardEventInit): KeyboardEvent => {
    const e = new KeyboardEvent('keydown', { bubbles: true, cancelable: true, ...init })
    act(() => {
      t.dispatchEvent(e)
    })
    return e
  }

  it('runs undo and redo in a text field, and leaves a component with its own undo alone', () => {
    own = 0
    const { getByLabelText, getByRole } = render(<Page linux />)
    const title = getByLabelText('Title')
    expect(press(title, { key: 'z', ctrlKey: true }).defaultPrevented).toBe(true)
    press(title, { key: 'Z', ctrlKey: true, shiftKey: true })
    expect(exec.mock.calls).toEqual([['undo'], ['redo']])
    // The component's own key: it undoes, the field command does not run.
    press(getByRole('button', { name: 'Rectangle' }), { key: 'z', ctrlKey: true })
    press(getByRole('button', { name: 'Rectangle' }), { key: 'Z', ctrlKey: true, shiftKey: true })
    expect(own).toBe(2)
    expect(exec).toHaveBeenCalledTimes(2)
    // A field inside that component is a text field again.
    press(getByLabelText('Shape 1 left'), { key: 'z', ctrlKey: true })
    expect(exec.mock.calls[2]).toEqual(['undo'])
    expect(own).toBe(2)
    // A field in a dialog that stops its keys.
    press(getByLabelText('Search'), { key: 'z', ctrlKey: true })
    expect(exec.mock.calls[3]).toEqual(['undo'])
    // Other keys pass.
    expect(press(title, { key: 'c', ctrlKey: true }).defaultPrevented).toBe(false)
    expect(exec).toHaveBeenCalledTimes(4)
  })

  it('does nothing off Linux', () => {
    const { getByLabelText } = render(<Page linux={false} />)
    expect(press(getByLabelText('Title'), { key: 'z', ctrlKey: true }).defaultPrevented).toBe(false)
    expect(exec).not.toHaveBeenCalled()
  })
})
