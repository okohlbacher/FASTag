// The checks before a batch (M1 of the 1.16.5 UI test): each queued file is
// probed as a single input is (inspector/useInspector.ts, -probe_input), one
// file at a time, and checked against the form's values with the same pure
// checks (inspector/checks.ts preStartChecks). A check that holds a single
// run holds the batch: a block until it is fixed, a red flag until it is
// fixed or answered with "Run anyway" (for every file it names). A check of
// the settings alone (species at a Da tolerance) names every file probed.
// The taxonomy and shipped-data checks need their status, which only the
// single-file inspector asks for: they are not shown here.

import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import type { ParamValue } from '../ParamField'
import { capabilitiesOf, NO_CAPABILITIES, type CliCapabilities } from '../inspector/capabilities'
import { preStartChecks, type Check } from '../inspector/checks'
import { parseProbe, type ProbeReport } from '../inspector/probe'
import { baseName } from '../digestReport'

interface Probed {
  report?: ProbeReport
  error?: string
  // The file's size and mtime when it was read: a file changed on disk is
  // read again, one that is not is not (round 5).
  stamp: string
}

/// One check of the batch: the check as the first file it holds gives it,
/// and every queued file it holds.
export interface BatchCheck {
  check: Check
  files: string[]
}

export interface BatchChecks {
  /// The probe of a batch file that answered (the snapshot its job keeps,
  /// #172); null while it is being read or when it failed.
  reportOf(path: string): ProbeReport | null
  /// The checks that need an answer or a fix (block, flag) and the warnings,
  /// most severe first, each once with the files it holds.
  checks: BatchCheck[]
  /// The files the input check read but could not check (a Thermo .raw or
  /// a timsTOF .d: the run reads them), by the sentence that says why; they
  /// hold nothing (Dave's report, 2026-12-16).
  notChecked: { text: string; files: string[] }[]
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
  /// Why @p file may not run now (changed since its checks, or its checks,
  /// read now if it was never read, hold it), or null.
  beforeJob(file: string): Promise<string | null>
  /// Ask the size and mtime of @p files (default: every queued file) again;
  /// a changed file is read again. True when one changed or is still read
  /// again (a pass about to start, or its next job, waits for it).
  refresh(files?: readonly string[]): Promise<boolean>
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
/// A file's size and mtime as one key (a file changed on disk differs).
const stampOf = (x: { exists: boolean; size?: number; mtime?: number }): string => (x.exists ? `${x.size ?? '?'}:${x.mtime ?? '?'}` : 'gone')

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
  // When the window gets the focus back, each file's size and mtime are
  // asked (cheap) and only a file that changed is read again (the issue
  // review: no re-probe of 50 RAW files per Cmd-Tab); a file that left the
  // queue is forgotten.
  const inputsRef = useRef(inputs)
  inputsRef.current = inputs
  // Also before a batch starts (refresh): a file changed while the window
  // kept the focus is read again, not run on its old probe (review round 6).
  // True when one changed.
  const probesRef = useRef(probes)
  probesRef.current = probes
  const [rechecking, setRechecking] = useState<ReadonlySet<string>>(() => new Set())
  const recheckingRef = useRef(rechecking)
  recheckingRef.current = rechecking
  // @p files (default: the whole queue): those whose size or mtime changed
  // since their probe are read again, and a Run anyway given for one of
  // them no longer counts (review round 8: the new file asks again). True
  // when one of @p files changed or is still read again.
  const refresh = useCallback(async (files?: readonly string[]): Promise<boolean> => {
    const all = (files ?? inputsRef.current).filter((p) => inputsRef.current.includes(p))
    if (!all.length || typeof window.fastag.pathStatus !== 'function') return false
    const st = await window.fastag.pathStatus([...all]).catch(() => [])
    const stale = st.filter((x) => probesRef.current[x.path] && probesRef.current[x.path].stamp !== stampOf(x)).map((x) => x.path)
    // A file read again after a change holds its pass until it is (review
    // round 7: a second Run while it is read must not run the new file
    // unchecked); a file never read yet still holds nothing.
    if (stale.length) {
      setRechecking((r) => new Set([...r, ...stale]))
      setProbes((m) => {
        const n = { ...m }
        for (const p of stale) delete n[p]
        return n
      })
      setAnswered((a) => {
        const n = new Map<string, readonly string[]>()
        for (const [id, fs] of a) n.set(id, fs.filter((f) => !stale.includes(f)))
        return n
      })
    }
    return stale.length > 0 || all.some((p) => recheckingRef.current.has(p))
  }, [])
  // Before each job of a pass (useRun hooks.beforeJob): changed since its
  // checks, or never read yet (Run does not wait for a probe): read now, and
  // its own checks hold it as they would have held Run (review round 9).
  const latest = useRef({ caps, values, answered })
  latest.current = { caps, values, answered }
  const beforeJob = useCallback(
    async (file: string): Promise<string | null> => {
      if (await refresh([file])) return `${file} changed on disk after its checks; it is checked again in Inputs. Run the remaining files once it is.`
      const { caps: c, values: v } = latest.current
      if (!c?.probeInput || probesRef.current[file] || typeof window.fastag.probeInput !== 'function') return null
      const stat = async (): Promise<string> => {
        const st = typeof window.fastag.pathStatus === 'function' ? await window.fastag.pathStatus([file]).catch(() => []) : []
        return st[0] ? stampOf(st[0]) : ''
      }
      const stamp = await stat()
      // Superseded by the single-file inspector's probe: asked again (round
      // 10: never a pass on no answer).
      let r: Awaited<ReturnType<typeof window.fastag.probeInput>> | null = null
      for (let n = 0; n < 5; n++) {
        r = await window.fastag.probeInput(file, null).catch((e: unknown) => ({ ok: false, supported: true, timed_out: false, code: null, reason: e instanceof Error ? e.message : String(e), stdout: '' }))
        if (r.ok || !r.reason || !/superseded/i.test(r.reason)) break
        await new Promise((res) => setTimeout(res, 300))
      }
      if (!r || (!r.ok && r.reason && /superseded/i.test(r.reason))) return `${baseName(file)} could not be checked before its job; run the remaining files again.`
      // Changed while it was read: not run on that answer (round 10).
      if ((await stat()) !== stamp) return `${file} changed on disk while it was checked; it is checked again in Inputs. Run the remaining files once it is.`
      const probed: Probed = { ...(r.supported && r.ok ? { report: parseProbe(r.stdout) } : { error: whyFailed(r) }), stamp }
      // At once too: its job starts before React renders this answer, and
      // the job keeps it as its snapshot (reportOf; #172).
      probesRef.current = { ...probesRef.current, [file]: probed }
      setProbes((m) => ({ ...m, [file]: probed }))
      const found = preStartChecks({ input: file, values: v, supported: true, probe: probed.report ?? null, probeError: probed.error ?? null }).checks
      const answered = latest.current.answered
      const hit = found.find((x) => x.level === 'block') ?? found.find((x) => x.level === 'flag' && !(answered.get(x.id) ?? []).includes(file))
      return hit ? `${baseName(file)}: ${hit.title} Fix it in Inputs, or choose Run anyway there, then run the remaining files.` : null
    },
    [refresh]
  )
  useEffect(() => {
    const onFocus = (): void => void refresh()
    window.addEventListener('focus', onFocus)
    return () => window.removeEventListener('focus', onFocus)
  }, [refresh])
  const inputsKey = inputs.join('\n')
  useEffect(() => {
    setProbes((m) => {
      const keep = Object.fromEntries(Object.entries(m).filter(([k]) => inputs.includes(k)))
      return Object.keys(keep).length === Object.keys(m).length ? m : keep
    })
    setRechecking((r) => ([...r].every((p) => inputs.includes(p)) ? r : new Set([...r].filter((p) => inputs.includes(p)))))
    // A Run anyway goes with its file: one queued again may be another file
    // (review round 11).
    setAnswered((a) => {
      const n = new Map<string, readonly string[]>()
      let changed = false
      for (const [id, fs] of a) {
        const keep = fs.filter((f) => inputs.includes(f))
        if (keep.length !== fs.length) changed = true
        n.set(id, keep)
      }
      return changed ? n : a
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
  const next = inputs.find((p) => !(p in probes))
  // busy: the token of the probe in flight. A probe of an effect run that
  // was cleaned up still holds it until it ends (one probe at a time, review
  // round 2), then asks for the next.
  useEffect(() => {
    if (!active || !caps?.probeInput || !next || busy.current) return
    const token = {}
    busy.current = token
    let live = true
    const release = (): void => {
      if (busy.current !== token) return
      busy.current = null
      if (!live) setRetry((n) => n + 1)
    }
    let stamp = ''
    // Kept only when the file is as it was when its probe began: one that
    // changed meanwhile is read again (review round 6).
    const done = (p: Omit<Probed, 'stamp'>): void => {
      void Promise.resolve()
        .then(() => (typeof window.fastag.pathStatus === 'function' ? window.fastag.pathStatus([next]) : []))
        .catch(() => [])
        .then((st) => {
          const now = st[0] ? stampOf(st[0]) : ''
          release()
          if (!live) return
          if (now !== stamp) setRetry((n) => n + 1)
          else {
            setProbes((m) => ({ ...m, [next]: { ...p, stamp } }))
            setRechecking((r) => {
              if (!r.has(next)) return r
              const n = new Set(r)
              n.delete(next)
              return n
            })
          }
        })
    }
    Promise.resolve()
      .then(() => (typeof window.fastag.pathStatus === 'function' ? window.fastag.pathStatus([next]) : []))
      .then((st) => {
        stamp = st[0] ? stampOf(st[0]) : ''
      })
      .catch(() => {})
      .then(() => window.fastag.probeInput(next, null))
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
  }, [active, caps?.probeInput, next, retry])

  const { checks, notChecked } = useMemo(() => {
    // The settings' own checks, once (they name no file), also with a CLI
    // that cannot read the files first (review round 2).
    const own = (o.settings ?? []).filter((c) => c.level !== 'info').map((c) => ({ check: c, files: [] as string[] }))
    if (!caps?.probeInput) return { checks: own, notChecked: [] }
    const perFile = inputs
      .filter((p) => probes[p])
      .map((p) => ({
        input: p,
        ...preStartChecks({
          input: p,
          values,
          supported: true,
          probe: probes[p].report ?? null,
          probeError: probes[p].error ?? null
        })
      }))
    const why = new Map<string, string[]>()
    for (const f of perFile) if (f.notChecked) why.set(f.notChecked, [...(why.get(f.notChecked) ?? []), f.input])
    return {
      checks: [...own.filter((x) => x.check.level === 'block'), ...mergeChecks(perFile), ...own.filter((x) => x.check.level !== 'block')],
      notChecked: [...why].map(([text, files]) => ({ text, files }))
    }
  }, [inputs, probes, values, caps, o.settings])

  // A file read before the window was left counts as not read yet: Run
  // waits until it is read again (review round 2), its earlier checks shown.
  const probed = inputs.filter((p) => p in probes).length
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
    const again = mine.filter((p) => rechecking.has(p) && !probes[p])
    if (again.length) return `Run waits while ${filesText(again)} ${again.length === 1 ? 'is' : 'are'} checked again: ${again.length === 1 ? 'it' : 'they'} changed since the last check.`
    // Files still being read hold nothing (the issue review): each is
    // checked on disk when its job starts, and a check that comes in holds
    // the pass from then on.
    const hits = checks.filter((c) => c.files.length === 0 || c.files.some((f) => mine.includes(f)))
    if (hits.some((c) => c.check.level === 'block')) return 'Run waits: a check of the batch files blocks the run; fix the files or settings it names in Inputs.'
    // Answered for the files of this pass (round 5: a flag answered for A
    // holds no Retry of A because B raised it too).
    const answeredHere = (c: BatchCheck): boolean => {
      const a = answered.get(c.check.id)
      return !!a && c.files.filter((f) => mine.includes(f)).every((f) => a.includes(f))
    }
    if (hits.some((c) => c.check.level === 'flag' && !answeredHere(c)))
      return 'Run waits for the checks of the batch files: fix them, or choose Run anyway beside each red flag in Inputs.'
    return null
  }
  const heldWhy = heldFor(inputs)
  return {
    // The probe of a batch file that answered (the snapshot its job keeps,
    // #172); null while it is being read or when it failed.
    reportOf: (path) => {
      const r = probesRef.current[path]?.report
      return r && r.status === 'ok' ? r : null
    },
    checks,
    notChecked,
    probed,
    of: inputs.length,
    unsupported: caps !== null && !caps.probeInput,
    held: heldWhy !== null,
    heldWhy,
    heldFor,
    refresh,
    beforeJob,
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
