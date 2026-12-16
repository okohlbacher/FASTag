// The checks before a batch, in Setup › Inputs under the batch's files (M1
// of the 1.16.5 UI test): the single file's checks (inspector), each once
// with the files it holds, with its fix and Run anyway.

import type { JSX } from 'react'
import { CheckItem } from '../inspector/InspectorPanel'
import type { CheckFix } from '../inspector/checks'
import { filesText, type BatchChecks as State } from './useBatchChecks'

export default function BatchChecks({ state, onFix }: { state: State; onFix(fix: CheckFix): void }): JSX.Element | null {
  if (state.of === 0) return null
  const pending = state.probed < state.of && !state.unsupported
  // Read by the input check but not checked (vendor input): not "nothing to fix".
  const unchecked = state.notChecked.reduce((n, x) => n + x.files.length, 0)
  const checked = `${state.of} ${state.of === 1 ? 'file' : 'files'} checked`
  return (
    <section className="batch-checks" aria-labelledby="batch-checks-h">
      <h3 id="batch-checks-h" className="section-label">
        Checks before the batch
      </h3>
      <p className="hint" role="status">
        {state.unsupported
          ? 'Not checked before the run: this FASTag program cannot read the files before a run; the checks come from the reports after each file.'
          : pending
            ? `Checking the files with FASTag: ${state.probed} of ${state.of} read…`
            : unchecked > 0
              ? `${state.of - unchecked} of ${state.of} ${state.of === 1 ? 'file' : 'files'} checked${state.checks.length === 0 ? ': nothing to fix' : ''}.`
              : state.checks.length === 0
                ? `All ${checked}: nothing to fix.`
                : `${checked}.`}
      </p>
      {!state.unsupported &&
        state.notChecked.map((x) => (
          <p key={x.text} className="hint not-checked">
            {filesText(x.files)}: {x.text}
          </p>
        ))}
      {state.checks.length > 0 && (
        <ul className="checks">
          {state.checks.map(({ check, files }) => (
            <CheckItem
              key={check.id}
              check={{ ...check, title: files.length === 0 ? check.title : `${check.title} (${files.length === state.of && state.of > 1 ? `all ${state.of} files` : filesText(files)})` }}
              answered={state.isAnswered(check.id)}
              onRunAnyway={() => state.runAnyway(check.id)}
              onUndoRunAnyway={() => state.undoRunAnyway(check.id)}
              onFix={check.fix ? () => onFix(check.fix!) : undefined}
            />
          ))}
        </ul>
      )}
    </section>
  )
}
