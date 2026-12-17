// Focus a control once the render that brings it has happened.
export const focusLater = (el: () => HTMLElement | null | undefined): void => {
  setTimeout(() => el()?.focus())
}

// Focus fell to the page body: nothing, or a control that was hidden or
// disabled while it had focus. A held Run (aria-disabled: it keeps the focus
// to say why when clicked, RunBar.tsx) counts as disabled here, as Run did
// before 1.24: the batch's summary takes the focus when the pass ends.
export const focusLost = (): boolean => {
  const a = document.activeElement
  return !a || a === document.body || !!a.closest('[hidden]') || (a as HTMLButtonElement).disabled === true || a.getAttribute('aria-disabled') === 'true'
}
