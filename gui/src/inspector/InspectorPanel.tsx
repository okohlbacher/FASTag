// The inspector's checks on the Setup screen (GUI-DESIGN 3 S1, P2b) and,
// after a run, over the result tabs. Each check names its evidence and its
// Help entry; a red flag offers "Run anyway" (before a run) and its fix; a
// block names what to do instead.

import { useRef, useState, type JSX } from 'react'
import { IconError, IconFlag, IconWarning } from '../icons'
import { HelpLink } from '../help/HelpLink'
import { shellLine } from '../app/format'
import { focusLater } from '../app/focus'
import { INSTRUMENTS, presetText } from '../setup/presets'
import { NOT_CHECKED_NO_PROBE, type Check, type CheckFix, type Detected, type Level } from './checks'
import type { ParamValue } from '../ParamField'
import { DiaspextractLink } from './DiaspextractLink'

const LEVEL_WORD: Record<Level, string> = { block: 'Blocks the run', flag: 'Red flag', warn: 'Warning', info: 'Note' }

function LevelIcon({ level }: { level: Level }): JSX.Element {
  if (level === 'block') return <IconError />
  if (level === 'flag') return <IconFlag />
  return <IconWarning />
}

function CopyCommand({ argv, label }: { argv: string[]; label: string }): JSX.Element {
  const [copied, setCopied] = useState<'yes' | 'no' | null>(null)
  return (
    <div className="check-command">
      <code className="why">{shellLine(argv)}</code>
      <button
        type="button"
        className="secondary small"
        onClick={() =>
          navigator.clipboard.writeText(shellLine(argv)).then(
            () => setCopied('yes'),
            () => setCopied('no')
          )
        }
      >
        {copied === 'yes' ? 'Copied' : label}
      </button>
      {copied === 'no' && <span className="muted">The clipboard refused the command.</span>}
    </div>
  )
}

export function CheckItem(p: {
  check: Check
  answered?: boolean
  // Run anyway, and taking it back (a pressed toggle).
  onRunAnyway?(): void
  onUndoRunAnyway?(): void
  onFix?(): void
  fixDisabled?: boolean
}): JSX.Element {
  const c = p.check
  const open = c.level === 'flag' && !!p.onRunAnyway && !p.answered
  return (
    <li className={`check check-${c.level}`} data-check={c.id} data-unanswered={open || undefined}>
      <div className="check-head">
        <LevelIcon level={c.level} />
        <strong>
          {LEVEL_WORD[c.level]}: {c.title}
        </strong>
      </div>
      <p>{c.detail}</p>
      <p className="hint">From {c.source}.</p>
      {c.command && <CopyCommand argv={c.command} label={`Copy ${c.command[0]} command`} />}
      {c.faq === 'faq-raw-dia' && c.level !== 'info' && <DiaspextractLink />}
      <div className="row tight check-actions">
        {c.fix && p.onFix && (
          <button type="button" className="small" onClick={p.onFix} disabled={p.fixDisabled}>
            {c.fix.label}
          </button>
        )}
        {c.level === 'flag' && p.onRunAnyway && (
          <button
            type="button"
            className="secondary small"
            aria-pressed={!!p.answered}
            onClick={p.answered ? p.onUndoRunAnyway : p.onRunAnyway}
            title={p.answered ? 'Chosen: press again to take it back' : undefined}
          >
            {p.answered ? 'Run anyway: chosen' : 'Run anyway'}
          </button>
        )}
        <HelpLink to={c.faq}>What this means</HelpLink>
      </div>
    </li>
  )
}

/// "Instrument: LTQ Orbitrap XL · Ion trap CID 0.5 Da suggested (from the input check)".
function DetectedLine(p: { detected: Detected; chosen: string; onUse?(id: string): void }): JSX.Element | null {
  const { detected } = p
  const preset = INSTRUMENTS.find((x) => x.id === detected.preset)
  if (!detected.text && !preset) return null
  return (
    <p className="detected">
      <span>
        Instrument: {detected.text ?? 'not named'}
        {preset ? (
          <>
            {' '}
            · <strong>{presetText(preset)}</strong> <span className="chip">suggested</span>
          </>
        ) : (
          detected.family === 'hybrid-ion-trap' && ' · its MS2 may be read in the ion trap or in the high-resolution analyser; the metadata do not say which'
        )}
        <span className="hint"> (from {detected.source})</span>
      </span>
      {preset && p.onUse && p.chosen !== preset.id && (
        <button type="button" className="secondary small" onClick={() => p.onUse!(preset.id)}>
          Use {presetText(preset)}
        </button>
      )}
    </p>
  )
}

export interface PreStartPanelProps {
  checks: Check[]
  detected: Detected | null
  notChecked: string | null
  pending: boolean
  // The instrument preset whose values the form holds ('' when none).
  chosenInstrument: string
  isAnswered(id: string): boolean
  onRunAnyway(id: string): void
  onUndoRunAnyway(id: string): void
  onInstrument(id: string): void
  // A fix that sets parameters (CheckFix.params).
  onParams?(values: Record<string, ParamValue>): void
  onRecheck(): void
  // A spectra file is chosen: the summary is announced only then.
  hasInput: boolean
}

const count = (n: number, one: string, many: string): string => `${n} ${n === 1 ? one : many}`

/// What the live region says of the checks before the run.
export function checksSummary(p: Pick<PreStartPanelProps, 'checks' | 'notChecked' | 'pending' | 'hasInput'>): string {
  if (!p.hasInput) return ''
  if (p.pending) return 'Checking the file with FASTag…'
  const by = (l: Level): number => p.checks.filter((c) => c.level === l).length
  const parts = [
    by('block') && count(by('block'), 'block', 'blocks'),
    by('flag') && count(by('flag'), 'red flag', 'red flags'),
    by('warn') && count(by('warn'), 'warning', 'warnings')
  ].filter(Boolean)
  if (!parts.length) return p.notChecked ?? 'Checks before the run: no problem found.'
  const what = `Checks before the run: ${parts.join(', ')}.`
  return p.notChecked ? `${what} ${p.notChecked}` : what
}

/// Where focus goes once a fix or Run anyway was chosen (the control pressed
/// may be gone): the next red flag still open, else Run, else the heading.
function focusNext(section: HTMLElement | null, heading: HTMLElement | null): void {
  focusLater(
    () =>
      section?.querySelector<HTMLElement>('li.check[data-unanswered] .check-actions button') ??
      document.querySelector<HTMLButtonElement>("button[data-run]:not(:disabled):not([aria-disabled='true'])") ??
      heading
  )
}

/// Focus the first check that holds Run (Review input checks, RunBar): a
/// block, else the first red flag not yet answered, else the heading; once
/// the render that shows Inputs has happened.
export function focusHeldCheck(): void {
  focusLater(() => {
    const s = document.querySelector<HTMLElement>('section.inspector')
    return (
      s?.querySelector<HTMLElement>('li.check-block button, li.check-block a') ??
      s?.querySelector<HTMLElement>('li.check[data-unanswered] .check-actions button') ??
      document.getElementById('inspector-h')
    )
  })
}

/// The pre-start checks of the Spectra card.
export function PreStartPanel(p: PreStartPanelProps): JSX.Element {
  // The fix of a check names the preset; the detected line offers it only
  // when no check does.
  const fixed = new Set(p.checks.map((c) => c.fix?.instrument).filter(Boolean))
  const sectionRef = useRef<HTMLElement>(null)
  const headingRef = useRef<HTMLHeadingElement>(null)
  const next = (): void => focusNext(sectionRef.current, headingRef.current)
  return (
    <section className="inspector" aria-labelledby={p.notChecked ? undefined : 'inspector-h'} aria-label={p.notChecked ? 'Checks before the run' : undefined} ref={sectionRef}>
      {/* Always in the page, so each new result of the checks is announced. */}
      <p className="sr-only" role="status" data-testid="checks-summary">
        {checksSummary(p)}
      </p>
      {/* No heading over checks that did not run: one muted line says why
          (round 4, 17). */}
      {!p.notChecked && (
        <div className="block-head">
          <h3 id="inspector-h" tabIndex={-1} ref={headingRef}>
            Checks before the run
          </h3>
          {!p.pending && (
            <button type="button" className="link" onClick={p.onRecheck}>
              Check again
            </button>
          )}
        </div>
      )}
      {p.pending && <p className="hint">Checking the file with FASTag…</p>}
      {/* A CLI without the probe is no problem to act on: its sentence sits
          behind the (?) of the Instrument brief (NotCheckedHelp); a failed or
          unreadable probe stays a line here. */}
      {p.notChecked && p.notChecked !== NOT_CHECKED_NO_PROBE && <p className="hint not-checked">{p.notChecked}</p>}
      {p.detected && (
        <DetectedLine
          detected={p.detected}
          chosen={p.chosenInstrument}
          onUse={
            fixed.has(p.detected.preset ?? '')
              ? undefined
              : (id) => {
                  p.onInstrument(id)
                  next()
                }
          }
        />
      )}
      {p.checks.length > 0 ? (
        <ul className="checks" aria-label="Checks before the run">
          {p.checks.map((c) => (
            <CheckItem
              key={c.id}
              check={c}
              answered={p.isAnswered(c.id)}
              onRunAnyway={() => {
                p.onRunAnyway(c.id)
                next()
              }}
              onUndoRunAnyway={() => p.onUndoRunAnyway(c.id)}
              onFix={
                c.fix?.instrument
                  ? () => {
                      p.onInstrument(c.fix!.instrument!)
                      next()
                    }
                  : c.fix?.params && p.onParams
                    ? () => {
                        p.onParams!(c.fix!.params!)
                        next()
                      }
                    : undefined
              }
            />
          ))}
        </ul>
      ) : (
        !p.pending && !p.notChecked && <p className="hint">No problem found in the file's metadata.</p>
      )}
    </section>
  )
}

export interface AfterRunPanelProps {
  checks: Check[]
  detected: Detected | null
  // The input of the run the checks are about.
  input: string
  // Re-run that input with this fix (its instrument preset, and its
  // parameters when it has any); null: not possible now.
  onRerun: ((fix: CheckFix) => void) | null
}

/// The checks after a run (over the result tabs): from its reports and log.
export function AfterRunPanel(p: AfterRunPanelProps): JSX.Element | null {
  if (p.checks.length === 0) return null
  return (
    <section className="inspector after-run" aria-labelledby="after-run-h">
      <h3 id="after-run-h">Checks after the run</h3>
      {p.detected && <DetectedLine detected={p.detected} chosen="" />}
      <ul className="checks" aria-label="Checks after the run">
        {p.checks.map((c) => (
          <CheckItem
            key={c.id}
            check={c}
            onFix={c.fix?.rerun && (c.fix.instrument || c.fix.params) ? () => p.onRerun?.(c.fix!) : undefined}
            fixDisabled={!p.onRerun}
          />
        ))}
      </ul>
    </section>
  )
}

export interface RefusalProps {
  windows: number | null
  medianWidth: number | null
  command: string[] | null
}

/// FASTag refused a raw-DIA input (exit 11): what it is and what to run
/// first, inside the failure banner.
export function RefusalBlock(p: RefusalProps): JSX.Element {
  const scheme =
    p.windows != null ? ` (${p.windows} isolation windows${p.medianWidth != null ? `, median width ${p.medianWidth} Th` : ''})` : ''
  return (
    <div className="refusal" data-refusal="raw_dia">
      {/* One short explanation and one command (the CLI's own sentence,
          which says the same, is behind a disclosure in the banner). */}
      <p>
        FASTag did not tag this file: it is raw DIA{scheme}. Make pseudo-DDA spectra with <strong>DIAspeXtract</strong>{' '}
        first (diaTracer for .d), then run FASTag on the .pseudo.mzML file.
      </p>
      {p.command && <CopyCommand argv={p.command} label="Copy DIAspeXtract command" />}
      <DiaspextractLink />
    </div>
  )
}
