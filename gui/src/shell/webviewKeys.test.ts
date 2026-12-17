// The keys parts of the page handle themselves (webviewKeys.json). menu.rs
// checks that no native menu accelerator is one of them (GTK runs a window
// accelerator before the webview sees the key: the Linux Undo item's Ctrl+Z
// took the mark-up editor's undo, review of #375, 2026-12-16). This side
// checks that the handlers take no Ctrl key the list leaves out.

import { describe, expect, it } from 'vitest'
import { historyKey } from '../feedback/shapes'
import { fieldEditOfKey } from './fieldUndo'
import webviewKeys from './webviewKeys.json'

const listed = new Set(webviewKeys.keys.map((k) => k.key))
const notation = (k: string, shift: boolean): string => `CmdOrCtrl+${shift ? 'Shift+' : ''}${k.toUpperCase()}`

describe('webviewKeys.json', () => {
  it('is in menu.rs notation, once each, with where it is handled', () => {
    expect(listed.size).toBe(webviewKeys.keys.length)
    for (const k of webviewKeys.keys) {
      expect(k.key).toMatch(/^CmdOrCtrl\+(Shift\+)?[A-Z]$/)
      expect(k.where.length).toBeGreaterThan(0)
    }
  })

  it('lists every Ctrl key of the field undo (Linux) and the mark-up editor', () => {
    const field = document.createElement('input')
    const taken: string[] = []
    for (const k of 'abcdefghijklmnopqrstuvwxyz0123456789') {
      for (const shift of [false, true]) {
        const e = {
          key: shift ? k.toUpperCase() : k,
          ctrlKey: true,
          metaKey: false,
          shiftKey: shift,
          altKey: false,
          defaultPrevented: false,
          isComposing: false,
          target: field
        }
        if (fieldEditOfKey(e, true) || historyKey(e)) taken.push(notation(k, shift))
      }
    }
    expect(taken.sort()).toEqual(['CmdOrCtrl+Shift+Y', 'CmdOrCtrl+Shift+Z', 'CmdOrCtrl+Y', 'CmdOrCtrl+Z'])
    for (const t of taken) expect(listed).toContain(t)
  })
})
