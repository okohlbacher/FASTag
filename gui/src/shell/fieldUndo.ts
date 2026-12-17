// Undo and redo in a text field on Linux (menu.rs EDIT_LINUX). WebKitGTK
// binds no key to undo and redo, so Ctrl+Z did nothing in a field. A GTK
// accelerator on the Edit menu's Undo is no way out: GTK runs it before the
// webview sees the key, so it took Ctrl+Z from the parts of the page with an
// undo of their own, the Feedback mark-up editor's (review of #375,
// 2026-12-16). So the Linux Edit menu only shows Ctrl+Z and Ctrl+Shift+Z,
// and this handler runs the undo or redo editing command when a text field
// has the key, as the webview does itself on macOS and Windows. Any other
// target keeps its keys. The keys are listed in webviewKeys.json.

import { useEffect } from 'react'
import { isWebKitGtk } from '../setup/shortcuts'

export type FieldEditKey = Pick<
  KeyboardEvent,
  'key' | 'metaKey' | 'ctrlKey' | 'shiftKey' | 'altKey' | 'target' | 'defaultPrevented' | 'isComposing'
>

// Input types without text to edit.
const NOT_TEXT = /^(button|checkbox|color|file|hidden|image|radio|range|reset|submit)$/

/// Whether @p t is a text field the user can edit.
export function editableField(t: EventTarget | null): boolean {
  if (!(t instanceof HTMLElement)) return false
  if (t instanceof HTMLTextAreaElement) return !t.readOnly && !t.disabled
  if (t instanceof HTMLInputElement) return !NOT_TEXT.test(t.type) && !t.readOnly && !t.disabled
  return t.isContentEditable === true
}

/// The editing command of key event @p e on Linux (@p linux): Ctrl+Z undo
/// and Ctrl+Shift+Z redo, in a text field only, unless an earlier handler
/// took the key (defaultPrevented).
export function fieldEditOfKey(e: FieldEditKey, linux = isWebKitGtk()): 'undo' | 'redo' | null {
  if (!linux || e.defaultPrevented || e.isComposing || !e.ctrlKey || e.metaKey || e.altKey) return null
  if (e.key.toLowerCase() !== 'z' || !editableField(e.target)) return null
  return e.shiftKey ? 'redo' : 'undo'
}

/// Installs the handler on Linux (@p linux). It listens on the window in the
/// capture phase: a dialog that stops its keys from reaching the window (the
/// parameter search does, so that typing runs no window shortcut) still gets
/// undo in its field. No part of the page has a Ctrl+Z of its own in a text
/// field (the mark-up editor leaves its fields alone).
export function useFieldUndo(linux = isWebKitGtk()): void {
  useEffect(() => {
    if (!linux) return
    const onKey = (e: globalThis.KeyboardEvent): void => {
      const cmd = fieldEditOfKey(e, true)
      if (!cmd) return
      e.preventDefault()
      // WebKit's own undo and redo of the field's edits (as Edit > Undo and
      // Redo run them, menu.rs editing_command).
      document.execCommand(cmd)
    }
    window.addEventListener('keydown', onKey, true)
    return () => window.removeEventListener('keydown', onKey, true)
  }, [linux])
}
