// The checks before a batch (M1 of the 1.16.5 UI test): each queued file is
// probed as a single input is (inspector/useInspector.ts, -probe_input), one
// file at a time, and checked against the form's values with the same pure
// checks (inspector/checks.ts preStartChecks). A check that holds a single
// run holds the batch: a block until it is fixed, a red flag until it is
// fixed or answered with "Run anyway" (for every file it names). A check of
// the settings alone (species at a Da tolerance) names every file probed.
// The taxonomy and shipped-data checks need their status, which only the
// single-file inspector asks for: they are not shown here.

import { useEffect, useMemo, useRef, useState } from 'react'
import type { ParamValue } from '../ParamField'
import { capabilitiesOf, NO_CAPABILITIES, type CliCapabilities } from '../inspector/capabilities'
import { preStartChecks, type Check } from '../inspector/checks'
import { parseProbe, type ProbeReport } from '../inspector/probe'
import { baseName } from '../digestReport'

interface Probed {
  report?: ProbeReport
  error?: string
}

/// One check of the batch: the check as the first file it holds gives it,
/// and every queued file it holds.
export interface BatchCheck {
  check: Check
  files: string[]
}

export interface BatchChecks {
  /// The checks that need an answer or a fix (block, flag) and the warnings,
  /// most severe first, each once with the files it holds.
  checks: BatchCheck[]
  /// Files probed so far, of how many.
  probed: number
  of: number
  /// The CLI cannot probe files before a run (no -probe_input).
  unsupported: boolean
  /// The batch's Run waits: a block, a red flag not answered, or the probe
  /// of a file still running.
  held: boolean
  /// Why, in one sentence (the run bar's note), or null.
  heldWhy: string | null
  isAnswered(id: string): boolean
  runAnyway(id: string): void
  undoRunAnyway(id: string): void
}

const RANK: Record<Check['level'], number> = { block: 0, flag: 1, warn: 2, info: 3 }

/// The checks of the files probed, merged by check id. Pure, for vitest.
export function mergeChecks(perFile: { input: string; checks: Check[] }[]): BatchCheck[] {
  const by = new Map<string, BatchCheck>()
  for (const f of perFile)
    for (const c of f.checks) {
      if (c.level === 'info') continue
      const hit = by.get(c.id)
      if (hit) {
        if (!hit.files.includes(f.input)) hit.files.push(f.input)
      } else by.set(c.id, { check: c, files: [f.input] })
    }
  return [...by.values()].sort((a, b) => RANK[a.check.level] - RANK[b.check.level])
}

/// "run01.mzML", "run01.mzML and run02.mzML", "run01.mzML, run02.mzML and 3 more".
export function filesText(files: string[]): string {
  const names = files.map(baseName)
  if (names.length <= 2) return names.join(' and ')
  return `${names.slice(0, 2).join(', ')} and ${names.length - 2} more`
}

export function useBatchChecks(o: { inputs: readonly string[]; values: Record<string, ParamValue>; binOk: boolean; active: boolean }): BatchChecks {
  const { inputs, values, binOk, active } = o
  const [caps, setCaps] = useState<CliCapabilities | null>(null)
  const [probes, setProbes] = useState<Record<string, Probed>>({})
  const [answered, setAnswered] = useState<Set<string>>(() => new Set())
  const busy = useRef(false)

  useEffect(() => {
    if (!binOk || !active || caps) return
    let live = true
    window.fastag
      .cliCapabilities()
      .then((c) => live && setCaps(c.ok ? capabilitiesOf(c.options) : NO_CAPABILITIES))
      .catch(() => live && setCaps(NO_CAPABILITIES))
    return () => {
      live = false
    }
  }, [binOk, active, caps])

  // One probe at a time, the queue's order: the next once one has ended.
  const next = inputs.find((p) => !(p in probes))
  useEffect(() => {
    if (!active || !caps?.probeInput || !next || busy.current) return
    busy.current = true
    let live = true
    const done = (p: Probed): void => {
      busy.current = false
      if (live) setProbes((m) => ({ ...m, [next]: p }))
    }
    window.fastag
      .probeInput(next, null)
      .then((r) => done(r.supported && r.ok ? { report: parseProbe(r.stdout) } : { error: r.reason ?? `exit code ${r.code ?? '?'}` }))
      .catch((e: unknown) => done({ error: e instanceof Error ? e.message : String(e) }))
    return () => {
      live = false
      busy.current = false
    }
  }, [active, caps?.probeInput, next])

  const checks = useMemo(() => {
    if (!caps?.probeInput) return []
    const perFile = inputs
      .filter((p) => probes[p])
      .map((p) => ({
        input: p,
        checks: preStartChecks({
          input: p,
          values,
          supported: true,
          options: caps.options.length ? caps.options : null,
          probe: probes[p].report ?? null,
          probeError: probes[p].error ?? null
        }).checks
      }))
    return mergeChecks(perFile)
  }, [inputs, probes, values, caps])

  const probed = inputs.filter((p) => p in probes).length
  const pending = !!caps?.probeInput && probed < inputs.length
  const blocks = checks.filter((c) => c.check.level === 'block')
  const open = checks.filter((c) => c.check.level === 'flag' && !answered.has(c.check.id))
  const heldWhy = !active
    ? null
    : caps === null && binOk
      ? 'Run waits for the checks of the batch files.'
      : pending
        ? `Checking the batch files with FASTag (${probed} of ${inputs.length})… Run waits for the checks.`
        : blocks.length
          ? 'Run waits: a check of the batch files blocks the run; fix the files or settings it names in Inputs.'
          : open.length
            ? 'Run waits for the checks of the batch files: fix them, or choose Run anyway beside each red flag in Inputs.'
            : null
  return {
    checks,
    probed,
    of: inputs.length,
    unsupported: caps !== null && !caps.probeInput,
    held: heldWhy !== null,
    heldWhy,
    isAnswered: (id) => answered.has(id),
    runAnyway: (id) => setAnswered((s) => new Set(s).add(id)),
    undoRunAnyway: (id) =>
      setAnswered((s) => {
        const n = new Set(s)
        n.delete(id)
        return n
      })
  }
}
