// The (?) of a parameter (doc/GUI-WORKFLOWS.md 3, help layer 2): a popover,
// opened by click or keyboard, with one short description (at most three
// sentences), the default and the command-line flag, and a link to the
// parameter's Help entry, which has the full text and the CLI description.
// The form itself names no CLI option; this is where the flag is shown.

import { useEffect, useId, useLayoutEffect, useRef, useState, type JSX } from 'react'
import { HelpLink } from './HelpLink'

export interface HelpPopoverProps {
  /// The option, without its dash.
  name: string
  /// The option in words.
  label: string
  /// The CLI's description, option names without their dash.
  description: string
  /// The default as the form shows it ("20 ppm", "off").
  deflt: string
  /// A longer plain-language text (PARAM_UI help), when there is one.
  more?: string
  /// A tip below it (PARAM_UI help.tip), when there is one.
  tip?: string
  /// The plain text says all the CLI description does (PARAM_UI
  /// help.cliCovered): the description is not shown.
  covered?: boolean
  /// More flags the control sets (the Instrument sets three), each with its
  /// default.
  flags?: { name: string; deflt: string }[]
  /// The Help section "More in Help" opens: by default the parameter's entry,
  /// and for a control that sets several flags (the Instrument) the section
  /// on that control, INSTRUMENT_HELP.
  helpTo?: string
}

/// The Help section on the Instrument presets (content.tsx tags-instrument),
/// which says what each preset sets.
export const INSTRUMENT_HELP = 'tags-instrument'

/// The pane a popover must stay inside: the nearest ancestor that scrolls
/// or clips (the Setup form's pane), else the window.
function clipBox(el: HTMLElement): { left: number; right: number } {
  for (let p = el.parentElement; p; p = p.parentElement) {
    const o = getComputedStyle(p)
    if (/(auto|scroll|hidden|clip)/.test(`${o.overflowX}${o.overflow}`)) {
      const r = p.getBoundingClientRect()
      return { left: r.left, right: r.right }
    }
  }
  return { left: 0, right: document.documentElement.clientWidth || window.innerWidth }
}

/// The most sentences a popover shows (text and tip together); the rest is
/// in the Help entry its "More in Help" opens.
export const POPOVER_SENTENCES = 3

/// @p t split into sentences: at a full stop, question or exclamation mark
/// (also inside a closing quote or bracket) followed by a space. A full stop
/// after a common abbreviation ("e.g.", "i.e.", "vs.", "Fig.", "et al.") or
/// inside a number ("0.5") ends none.
export function sentences(t: string): string[] {
  const out: string[] = []
  for (const piece of t.trim().split(/(?<=[.!?]["'”’)\]]{0,2})\s+/)) {
    const prev = out[out.length - 1]
    // An abbreviation, or a single capital ("E. coli", "J. Proteome").
    if (prev !== undefined && (/(?:^|[\s(])(?:e\.g|i\.e|vs|cf|approx|ca|fig|figs|no|al|resp)\.$/i.test(prev) || /(?:^|[\s(])[A-Z]\.$/.test(prev))) out[out.length - 1] = `${prev} ${piece}`
    else out.push(piece)
  }
  return out.filter((x) => x.trim() !== '')
}

/// The popover's texts without what its facts row says: a sentence that
/// only states the default ("20 is the default.") goes, as does the value
/// that turns the option off ("0 turns the cutoff off"), which the row
/// names once.
///
/// One description only (1.16.5 UI test, M11): the plain text (PARAM_UI
/// help) when there is one, else the CLI's description. The CLI's
/// description is never shown beside the plain text; @p cli says that it
/// holds facts the plain text lacks (it is not marked @p covered, PARAM_UI
/// help.cliCovered, and has words the plain text does not), which the Help
/// entry's "Command-line description" shows. Text and tip together keep at
/// most POPOVER_SENTENCES sentences: a tip of one or two sentences is kept
/// whole (never cut before a qualifier), the text gets what is left (at
/// least one sentence); a longer tip is left to Help. @p cut says that
/// sentences were left out. Only text Help also has is cut (@p inHelp: the
/// popover of a parameter or of the Instrument); a popover with no Help
/// entry of its own (a product note, the settings that wait on a report)
/// shows its description whole. Pure, for vitest.
export function popoverTexts(
  description: string,
  more?: string,
  tip?: string,
  covered?: boolean,
  inHelp = more !== undefined
): { text: string; cli?: string; tip?: string; off?: string; cut?: true } {
  let off: string | undefined
  const clean = (t: string | undefined): string | undefined => {
    if (!t) return t
    const kept: string[] = []
    for (const s of sentences(t)) {
      if (/^\S+ is the default\.?$/i.test(s.trim())) continue
      // Clauses of a sentence (";"): the one that names the off value goes.
      const parts = s.replace(/[.!?]$/, '').split(/;\s*/)
      const rest = parts.filter((c) => {
        const m = /^(-?[\d.]+) (?:turns (?:the |it )?[\w -]+ off|disables(?: it)?)$/i.exec(c.trim())
        if (m) off = m[1]
        return !m
      })
      if (rest.length === 0) continue
      const joined = rest.join('; ')
      // Upper case only where a clause was dropped before this one.
      const first = rest[0] === parts[0] ? joined : `${joined.charAt(0).toUpperCase()}${joined.slice(1)}`
      kept.push(`${first}${/[.!?]$/.test(s) ? s.slice(-1) : ''}`)
    }
    const out = kept.join(' ').trim()
    return out === '' ? undefined : out
  }
  const m = clean(more)
  const t = clean(tip)
  const d = clean(description) ?? ''
  // Against the text as written: its off sentence goes to the facts row,
  // and still says what the CLI line does.
  const cli = m && d && !covered && !saysNothingNew(d, `${more ?? ''} ${tip ?? ''}`) ? d : undefined
  const tipS = t ? sentences(t) : []
  const tipKept = !inHelp || tipS.length <= POPOVER_SENTENCES - 1 ? tipS : []
  // An empty plain text is none: the CLI description stands in.
  const textS = sentences(m || d)
  const textKept = inHelp ? textS.slice(0, Math.max(1, POPOVER_SENTENCES - tipKept.length)) : textS
  const cut = textKept.length < textS.length || tipKept.length < tipS.length
  return {
    text: textKept.join(' '),
    ...(cli ? { cli } : {}),
    ...(tipKept.length ? { tip: tipKept.join(' ') } : {}),
    ...(off ? { off } : {}),
    ...(cut ? { cut: true as const } : {})
  }
}

/// Every word of @p cli (4 letters or more, numbers too) is in @p plain:
/// the CLI line repeats it.
function saysNothingNew(cli: string, plain: string): boolean {
  const words = (x: string): string[] => x.toLowerCase().match(/[a-z0-9][a-z0-9+-]*/g) ?? []
  const have = new Set(words(plain))
  return words(cli).every((w) => (w.length < 4 && !/\d/.test(w)) || have.has(w))
}

export default function HelpPopover({ name, label, description, deflt, more, tip, covered, flags, helpTo }: HelpPopoverProps): JSX.Element {
  const [open, setOpen] = useState(false)
  const id = useId()
  const box = useRef<HTMLSpanElement>(null)
  const btn = useRef<HTMLButtonElement>(null)
  const pop = useRef<HTMLSpanElement>(null)
  // Opened at the left of its (?), or at its right when the popover would
  // run past the pane's right edge (a field of the third column): never
  // cut off mid-word by the scrolling pane.
  const [align, setAlign] = useState<'left' | 'right'>('left')
  useLayoutEffect(() => {
    if (!open || !box.current || !pop.current) return
    const pane = clipBox(box.current)
    const at = box.current.getBoundingClientRect()
    const w = pop.current.getBoundingClientRect().width
    setAlign(at.left + w > pane.right - 8 && at.right - w >= pane.left ? 'right' : 'left')
  }, [open])
  const shown = popoverTexts(description, more, tip, covered, more !== undefined || flags !== undefined || helpTo !== undefined)
  // A click outside, or Escape, closes it; Escape gives focus back.
  useEffect(() => {
    if (!open) return
    const down = (e: MouseEvent): void => {
      if (box.current && !box.current.contains(e.target as Node)) setOpen(false)
    }
    document.addEventListener('mousedown', down)
    return () => document.removeEventListener('mousedown', down)
  }, [open])
  return (
    <span
      className="help-pop-wrap"
      ref={box}
      onKeyDown={(e) => {
        if (e.key === 'Escape' && open) {
          e.stopPropagation()
          setOpen(false)
          btn.current?.focus()
        }
      }}
    >
      <button
        ref={btn}
        type="button"
        className="help-q"
        aria-label={`About ${label}`}
        aria-expanded={open}
        aria-controls={open ? id : undefined}
        // Focus stays on the (?) when it opens: its description is the
        // pop-up's text, tip and facts, so a screen reader reads them there.
        aria-describedby={open ? `${id}-text${shown.tip ? ` ${id}-tip` : ''} ${id}-facts` : undefined}
        data-param-help={name}
        onClick={() => {
          // WebKit does not focus a clicked button: focused here, so Escape
          // reaches the wrapper's handler however it was opened.
          btn.current?.focus()
          setOpen((o) => !o)
        }}
      >
        ?
      </button>
      {open && (
        <span id={id} ref={pop} className={`help-pop${align === 'right' ? ' right' : ''}`} role="dialog" aria-label={`About ${label}`} aria-describedby={`${id}-text${shown.tip ? ` ${id}-tip` : ''} ${id}-facts`}>
          <span className="help-pop-text" id={`${id}-text`}>
            {shown.text}
          </span>
          {shown.tip && (
            <span className="help-pop-more help-pop-tip" id={`${id}-tip`}>
              {shown.tip}
            </span>
          )}
          {/* The dash is written here, once: copied, the flag is what the
              CLI takes (-max_evalue, never --max_evalue). */}
          {flags ? (
            <span className="help-pop-facts" id={`${id}-facts`}>
              <span>Command line:</span>
              {flags.map((f) => (
                <span key={f.name}>
                  <code className="flag">-{f.name}</code> default <strong>{f.deflt}</strong>
                  {/* Read as separate facts by a screen reader. */}
                  <span className="sr-only">. </span>
                </span>
              ))}
            </span>
          ) : (
            <span className="help-pop-facts" id={`${id}-facts`}>
              <span>
                Default: <strong>{deflt}</strong>
                <span className="sr-only">. </span>
              </span>
              {shown.off && (
                <span>
                  <strong>{shown.off}</strong> turns it off
                  <span className="sr-only">. </span>
                </span>
              )}
              <span>
                Command line: <code className="flag">-{name}</code>
              </span>
            </span>
          )}
          <HelpLink to={helpTo ?? (flags ? INSTRUMENT_HELP : `param-${name}`)}>More in Help</HelpLink>
        </span>
      )}
    </span>
  )
}
