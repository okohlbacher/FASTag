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
  // The focus generation it was read in (stale once the window was left).
  gen: number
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
  /// Why a pass over @p files alone waits (Run remaining files, Retry
  /// failed: review round 4), or null.
  heldFor(files: readonly string[]): string | null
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

/// As useInspector whyFailed: the exit code first, so a file the CLI cannot
/// read reads as one (checks.ts unreadable-input).
const whyFailed = (r: { supported: boolean; timed_out: boolean; code: number | null; reason: string | null }): string =>
  !r.supported ? (r.reason ?? 'not supported') : r.timed_out ? (r.reason ?? 'timed out') : `exit code ${r.code ?? '?'}${r.reason ? `: ${r.reason}` : ''}`

/// @p settings: the single-file inspector's checks of the settings and the
/// install (taxonomy index, shipped data, engine options), which hold a
/// batch as they hold a single run.
export function useBatchChecks(o: { inputs: readonly string[]; values: Record<string, ParamValue>; binOk: boolean; active: boolean; settings?: readonly Check[] }): BatchChecks {
  const { inputs, values, binOk, active } = o
  const [caps, setCaps] = useState<CliCapabilities | null>(null)
  const [probes, setProbes] = useState<Record<string, Probed>>({})
  // Run anyway, by check id, for the files it named when it was chosen: a
  // file added later with the same flag asks again (review round 1).
  const [answered, setAnswered] = useState<Map<string, readonly string[]>>(() => new Map())
  const busy = useRef<object | null>(null)
  const [retry, setRetry] = useState(0)
  // The files are read again when the window gets the focus back (a file
  // replaced, repaired or moved meanwhile), and a file that left the queue
  // is forgotten.
  // Stale results stay shown (and hold or release Run) while each file is
  // read again, one at a time.
  const [gen, setGen] = useState(0)
  useEffect(() => {
    const onFocus = (): void => setGen((g) => g + 1)
    window.addEventListener('focus', onFocus)
    return () => window.removeEventListener('focus', onFocus)
  }, [])
  const inputsKey = inputs.join('\n')
  useEffect(() => {
    setProbes((m) => {
      const keep = Object.fromEntries(Object.entries(m).filter(([k]) => inputs.includes(k)))
      return Object.keys(keep).length === Object.keys(m).length ? m : keep
    })
  }, [inputsKey])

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
  const next = inputs.find((p) => !(p in probes)) ?? inputs.find((p) => probes[p].gen !== gen)
  // busy: the token of the probe in flight. A probe of an effect run that
  // was cleaned up still holds it until it ends (one probe at a time, review
  // round 2), then asks for the next.
  useEffect(() => {
    if (!active || !caps?.probeInput || !next || busy.current) return
    const token = {}
    busy.current = token
    let live = true
    const at = gen
    const release = (): void => {
      if (busy.current !== token) return
      busy.current = null
      if (!live) setRetry((n) => n + 1)
    }
    const done = (p: Omit<Probed, 'gen'>): void => {
      release()
      if (live) setProbes((m) => ({ ...m, [next]: { ...p, gen: at } }))
    }
    window.fastag
      .probeInput(next, null)
      .then((r) => {
        // Superseded by the single-file inspector's probe (one generation
        // per kind, inspect.rs): asked again shortly, never kept.
        if (!r.ok && r.reason && /superseded/i.test(r.reason)) {
          release()
          setTimeout(() => setRetry((n) => n + 1), 300)
          return
        }
        done(r.supported && r.ok ? { report: parseProbe(r.stdout) } : { error: whyFailed(r) })
      })
      .catch((e: unknown) => done({ error: e instanceof Error ? e.message : String(e) }))
    return () => {
      live = false
    }
  }, [active, caps?.probeInput, next, retry, gen])

  const checks = useMemo(() => {
    // The settings' own checks, once (they name no file), also with a CLI
    // that cannot read the files first (review round 2).
    const own = (o.settings ?? []).filter((c) => c.level !== 'info').map((c) => ({ check: c, files: [] as string[] }))
    if (!caps?.probeInput) return own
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
    return [...own.filter((x) => x.check.level === 'block'), ...mergeChecks(perFile), ...own.filter((x) => x.check.level !== 'block')]
  }, [inputs, probes, values, caps, o.settings])

  // A file read before the window was left counts as not read yet: Run
  // waits until it is read again (review round 2), its earlier checks shown.
  const probed = inputs.filter((p) => p in probes && probes[p].gen === gen).length
  const isAnswered = (c: BatchCheck): boolean => {
    const a = answered.get(c.check.id)
    return !!a && c.files.every((f) => a.includes(f))
  }
  // A check holds a pass when it names a file of that pass, or no file at
  // all (the settings' own).
  const heldFor = (files: readonly string[]): string | null => {
    if (!active) return null
    if (caps === null && binOk) return 'Run waits for the checks of the batch files.'
    const mine = files.filter((p) => inputs.includes(p))
    const read = mine.filter((p) => p in probes && probes[p].gen === gen).length
    if (caps?.probeInput && read < mine.length) return `Checking the batch files with FASTag (${read} of ${mine.length})… Run waits for the checks.`
    const hits = checks.filter((c) => c.files.length === 0 || c.files.some((f) => mine.includes(f)))
    if (hits.some((c) => c.check.level === 'block')) return 'Run waits: a check of the batch files blocks the run; fix the files or settings it names in Inputs.'
    if (hits.some((c) => c.check.level === 'flag' && !isAnswered(c)))
      return 'Run waits for the checks of the batch files: fix them, or choose Run anyway beside each red flag in Inputs.'
    return null
  }
  const heldWhy = heldFor(inputs)
  return {
    checks,
    probed,
    of: inputs.length,
    unsupported: caps !== null && !caps.probeInput,
    held: heldWhy !== null,
    heldWhy,
    heldFor,
    isAnswered: (id) => {
      const c = checks.find((x) => x.check.id === id)
      return !!c && isAnswered(c)
    },
    runAnyway: (id) => setAnswered((s) => new Map(s).set(id, checks.find((x) => x.check.id === id)?.files ?? [])),
    undoRunAnyway: (id) =>
      setAnswered((s) => {
        const n = new Map(s)
        n.delete(id)
        return n
      })
  }
}
