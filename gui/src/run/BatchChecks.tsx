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
            : state.checks.length === 0
              ? `All ${state.of} ${state.of === 1 ? 'file' : 'files'} checked: nothing to fix.`
              : `${state.of} ${state.of === 1 ? 'file' : 'files'} checked.`}
      </p>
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
