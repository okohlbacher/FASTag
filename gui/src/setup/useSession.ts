// The session (GUI-DESIGN 5 sessionStore, P1 PR c; moved from App.tsx): the
// input and output, the form's values, the last-used offer (D6), presets and
// what a run with these values would send.

import { useEffect, useRef, useState, type SetStateAction } from 'react'
import {
  PARAM_BY_NAME,
  RENDERED,
  RECIPE_FIELDS,
  conflicts,
  fillRecipe,
  inertBecause,
  invalidParams,
  isChanged,
  recipeOn,
  speciesReach,
  syncRecipe,
  type ParamSpec
} from '../paramLayout'
import type { ParamValue } from '../ParamField'
import { baseName } from '../digestReport'
import { applyInstrument, INSTRUMENTS, speciesFixes } from './presets'
import { DB_CHOICE_NOTE, PRODUCTS, dbChoiceOf, fileName, hasDatabase, renameSearchConfig } from './products'
import { defaultSpeciesOut, dirName, rebaseOutputs, stripExt } from '../app/paths'
import { cliText, sameValue } from '../app/format'
import { focusLater } from '../app/focus'
import { DEFAULTS, LAST_APP_VERSION, LAST_WORKFLOW, baseOf, baseValues, originText, runValues, startValues, taskById, taskOf, type Origin, type TaskId } from './tasks'
import { applyPreset as presetValues, diffNames, droppedPaths, normalizePreset, presetDiff, readPreset } from './presetDiff'
import { mapRemoved, removedSummary } from './removedOptions'
import { APP_VERSION } from '../releaseAssets'
import { carryInputs, carriedText, missingInputs, setOf, type Step } from './inputs'
import { settingText } from './plan'
import { importReport, iniToValues, parseIni, parsePresetFile, presetFileText } from './iniImport'
import { defaultOut } from '../app/paths'
import { LANDING_TASK } from './tasks'
import { valuesOfParams } from '../inspector/preRun'

// Initial form state IS the tool's own defaults, straight from the manifest.
export function initialValues(): Record<string, ParamValue> {
  const v: Record<string, ParamValue> = {}
  for (const [name, spec] of PARAM_BY_NAME) {
    if (spec.type === 'string-list') v[name] = Array.isArray(spec.default) ? spec.default : []
    else if (spec.type === 'bool') v[name] = spec.default === 'true'
    else v[name] = String(spec.default ?? '')
  }
  return v
}

/// The value of the "Starting from" select for @p o: '' for the defaults,
/// builtin:<task>, or a preset's own name.
export function originKey(o: Origin): string {
  return o.kind === 'defaults' ? '' : o.kind === 'builtin' ? `builtin:${o.id}` : o.name
}

// What a task or preset replaced, for Undo (GUI-DESIGN 5 undoSnapshot).
interface Snapshot {
  values: Record<string, ParamValue>
  origin: Origin
  originValues: Record<string, ParamValue>
  // The recipe fields the user edited (fillRecipe keeps them).
  edited: Set<string>
  // The spectra and tags output, when the replacement changed them (an
  // imported INI that names its spectra).
  files?: { input: string; out: string }
  // Mass-shift survey's None (tags only), as the form had it, and its Your
  // FASTA over a Filter database (review round 4).
  dbNone?: boolean
  dbFilterOk?: boolean
}

/// What the last Import settings… did (B-2 of the 1.16.5 UI test): the
/// file, one line of what was taken, a line per kind of what was not, or
/// why the file could not be read.
export interface ImportNote {
  file: string
  taken: string
  notTaken: string[]
  error?: string
}

/// @p start: where the session's values come from (D1: the app passes the
/// task "Generate tags"; the hook alone starts from the defaults).
/// What the last form replacement kept and dropped (step 2's status line).
export interface CarryNote {
  text: string
  /// A gen of the form: the note goes with the next replacement.
  gen: number
}

export function useSession(start: Origin = DEFAULTS, opts: { confirmed?: boolean } = {}) {
  const [input, setInput] = useState('')
  const [out, setOut] = useState('')
  // Inputs (step 2): one file, or a batch of files run in turn (doc/GUI-WORKFLOWS.md 1).
  const [mode, setMode] = useState<'one' | 'batch'>('one')
  // The inputs a batch has queued (App keeps them in step with the queue):
  // the CLI refuses some options on each mzPeak file of a batch too.
  const [batchInputs, setBatchInputs] = useState<readonly string[]>([])
  // The Advanced disclosure of Setup is open.
  const [advancedOpen, setAdvancedOpen] = useState(false)
  // The Setup wizard (doc/GUI-SETUP-WIZARD.md 5.3): the step shown, whether
  // a task was confirmed on this launch (a launch that names its origin
  // counts), the tile selected in step 1, the optional inputs opened but
  // still empty, and the step the task was changed from.
  const [step, setRawStep] = useState<Step>(opts.confirmed ? 2 : 1)
  const [taskConfirmed, setTaskConfirmed] = useState(!!opts.confirmed)
  const [tile, setTile] = useState<TaskId>(() => taskOf(start)?.id ?? LANDING_TASK)
  const [revealed, setRevealed] = useState<ReadonlySet<string>>(new Set())
  const cameFrom = useRef<Step>(2)
  const setStep = (n: Step): void => {
    setRawStep((cur) => {
      if (n === 1 && cur !== 1) cameFrom.current = cur
      return n
    })
  }
  // A step change asked to focus its heading and say where the user is
  // (SetupForm does it once the step's heading is shown, so a caller in
  // another view can switch to Setup first).
  // The request also renders when @p n is the step shown already (a Go to
  // Inputs from Inputs still moves focus to its heading).
  const stepFocus = useRef(false)
  const [, setStepFocusAsked] = useState(0)
  const goStep = (n: Step): void => {
    stepFocus.current = true
    setStepFocusAsked((k) => k + 1)
    setStep(n)
  }
  const [carried, setCarried] = useState<CarryNote | null>(null)
  // What became of the removed options of settings of an older FASTag the
  // form was just given (removedOptions.ts): one line, gone with the form.
  const [removedNote, setRemovedNote] = useState<string | null>(null)
  // Where the form's values came from, and the values that origin gives
  // (before reports are moved beside the input): the footer's diff is the
  // form against these.
  const [origin, setOrigin] = useState<Origin>(start)
  const [originValues, setOriginValues] = useState<Record<string, ParamValue>>(() => baseValues(baseOf(start)))
  const [values, setRawValues] = useState<Record<string, ParamValue>>(() => baseValues(baseOf(start)))
  // The shortlist recipe fields the user has edited since the form was last
  // replaced: they keep their value when the recipe turns on or off
  // (paramLayout syncRecipe); the others show what the CLI would use.
  const edited = useRef<Set<string>>(new Set())
  const originRef = useRef<Record<string, ParamValue>>({})
  // Every edit of the form goes through here: a change that turns the
  // recipe on or off updates the recipe fields not edited.
  const setValues = (u: SetStateAction<Record<string, ParamValue>>): void =>
    setRawValues((s) => syncRecipe(s, typeof u === 'function' ? u(s) : u, edited.current, originRef.current))
  // A task, preset or run replaces the form: no field is the user's yet.
  // formGen counts the replacements (workflow, preset, reset, undo, a run
  // taken over): what the form remembered of the values before (the
  // Extension the alkylation report raised) is forgotten with them.
  const [formGen, setFormGen] = useState(0)
  // Mass-shift survey's protein database is a required choice (C1 of the
  // 1.16.5 UI test): a FASTA, a shipped proteome or None (tags only). None
  // is the one choice no value records; a replaced form has not made it.
  const [dbNone, setDbNoneRaw] = useState(false)
  // Your FASTA chosen with the Filter database standing in (dbChoiceOf).
  const [dbFilterOk, setDbFilterOk] = useState(false)
  const replaceValues = (v: Record<string, ParamValue>): void => {
    edited.current = new Set()
    setFormGen((g) => g + 1)
    setDbNoneRaw(false)
    setDbFilterOk(false)
    setRawValues(v)
  }
  const [undoSnapshot, setUndoSnapshot] = useState<Snapshot | null>(null)
  // Only the user's own toggles: a group not toggled yet opens as its
  // place says (a workflow's own groups open, SetupForm renderGroup).
  const [openGroups, setOpenGroups] = useState<Record<string, boolean>>({})
  // The parameters of the last session's run (D6): offered with "Apply
  // last-used (n)", never applied on their own. null once applied.
  const [lastUsed, setLastUsed] = useState<Record<string, ParamValue> | null>(null)
  // What mapping its removed options changed (said when it is applied).
  const lastUsedRemoved = useRef('')
  // The workflow those values ran in, when the run recorded one.
  const [lastWorkflow, setLastWorkflow] = useState<TaskId | null>(null)
  const [taxdbK, setTaxdbK] = useState<number | null>(null)
  // The instrument preset last chosen (read-only built-ins, presets.ts).
  const [instrument, setInstrument] = useState('')
  const [presets, setPresets] = useState<string[]>([])
  const [savingName, setSavingName] = useState<string | null>(null) // non-null = the 'save as' input is open
  // Why the last save or delete of a preset was refused (the settings file
  // cannot be written, the name is not allowed); null when it was not.
  const [presetError, setPresetError] = useState<string | null>(null)
  // Where focus goes when the control that had it disappears.
  const presetRef = useRef<HTMLSelectElement>(null)

  useEffect(() => {
    window.fastag.loadSettings().then((st) => {
      setPresets(Object.keys(st.presets).sort())
      // The last session's parameters are an offer (D6): a fresh start runs
      // with FASTag's defaults unless "Continue last run" is clicked. Only
      // parameters the form renders count; in/out paths are never stored.
      // Those of an older FASTag are mapped first (removedOptions.ts).
      if (st.lastUsed) {
        const from = st.lastUsed[LAST_APP_VERSION]
        const m = mapRemoved(st.lastUsed, typeof from === 'string' ? from : null)
        lastUsedRemoved.current = removedSummary(m.changes)
        const known = Object.entries(m.values).filter(([n]) => RENDERED.includes(n)) as [string, ParamValue][]
        if (known.length) setLastUsed(Object.fromEntries(known))
        const wf = st.lastUsed[LAST_WORKFLOW]
        if (typeof wf === 'string' && taskById(wf)) setLastWorkflow(taskById(wf)!.id)
      }
    })
  }, [])

  // Re-read whenever the user points at a different index.
  const taxdbPath = String(values['taxdb'] || '')
  useEffect(() => {
    window.fastag.taxdbInfo(taxdbPath || undefined).then((i) => setTaxdbK(i ? i.k : null))
  }, [taxdbPath])

  const speciesOn = values['species'] === true
  // k comes from the index header, not an assumption: a differently-built index
  // would make a hardcoded 7 quietly wrong. The CLI refuses such a run up front
  // (rc 6); conflicts() below keeps Run disabled for it, and this tells the
  // Species tab why it is empty. The same rule as that conflict.
  const tooShort = speciesReach(values, taxdbK)

  // A changed engine renames its unedited configuration file (.json for
  // Sage, .params for Comet and MSFragger).
  originRef.current = originValues
  const setValue = (name: string, v: ParamValue): void => {
    if (RECIPE_FIELDS.includes(name)) edited.current.add(name)
    setValues((s) => (name === 'search_engine' ? renameSearchConfig({ ...s, [name]: v }, v) : { ...s, [name]: v }))
  }

  // The last session's values that differ from the form's (D6).
  const lastUsedDiff = lastUsed ? Object.keys(lastUsed).filter((n) => !sameValue(lastUsed[n], values[n])) : []
  // Apply the offer. It replaces the form as a preset does (Undo, formGen,
  // no field the user's yet) and keeps the origin: the saved values are
  // set as they ran, so a recipe field they hold is not overwritten by the
  // shortlist recipe (fillRecipe treats every saved key as given). A
  // changed engine renames its unedited configuration file. Report paths go
  // beside the current tags output, or this run would overwrite the last
  // session's reports.
  // The workflow the values ran in comes back with them: its label, the
  // record and the Overview's lead tiles name it, not the form's.
  function applyLastUsed(): void {
    if (!lastUsed) return
    const lu = lastUsed
    let merged: Record<string, ParamValue> = { ...values, ...lu }
    if ('search_engine' in lu && !('search_config_out' in lu)) merged = renameSearchConfig(merged, lu['search_engine'])
    const o: Origin = lastWorkflow ? { kind: 'builtin', id: lastWorkflow } : origin
    const ov = lastWorkflow ? baseValues(`builtin:${lastWorkflow}`) : originValues
    replaceForm(o, ov, fillRecipe(merged, new Set(Object.keys(lu))), true)
    setTaskConfirmed(true)
    if (lastWorkflow) setTile(lastWorkflow)
    setRemovedNote(lastUsedRemoved.current || null)
    setLastUsed(null)
    focusLater(() => presetRef.current)
  }

  async function pickFor(spec: ParamSpec): Promise<void> {
    // Offer the parameter's own formats (FASTA, idXML/mzid/mzTab, TSV, taxdb),
    // not the spectra filter used for inputs or 'Tags (TSV)' for every output.
    const p =
      spec.type === 'output-file'
        ? await window.fastag.saveFile(String(values[spec.name] || ''), spec.formats)
        : await window.fastag.pickFile(spec.formats)
    if (p) setValue(spec.name, p)
  }

  // The reports of @p v beside the current tags output, when there is one.
  const beside = (v: Record<string, ParamValue>): Record<string, ParamValue> => (out ? { ...v, ...rebaseOutputs(v, out) } : v)

  // A task or preset replaces the form. What it replaced can be undone,
  // when it held changes of the user's own. A form without such changes
  // keeps the snapshot taken before it: arrowing through the task radios
  // replaces the form once per task, and the edits made before the first
  // one must survive the second.
  // @p v: the form's new values when they are not the origin's (the
  // last-used offer); @p always: take the snapshot even over a form without
  // edits of the user's, since @p v differs from the origin it keeps.
  // Every replacement keeps the input files the new workflow uses and the
  // common block the user changed (setup/inputs.ts carryInputs), and says
  // so in step 2's status line.
  function replaceForm(o: Origin, ov: Record<string, ParamValue>, v: Record<string, ParamValue> = ov, always = false, common = true): void {
    const snap = always || diffNames(originValues, values).length > 0
    if (snap) setUndoSnapshot({ values, origin, originValues, edited: new Set(edited.current), dbNone, dbFilterOk })
    setPresetError(null)
    // An import's report and its Undo belong to the form it replaced (round 2).
    setImportNote(null)
    setRemovedNote(null)
    const c = carryInputs(values, v, taskOf(o) ?? null, originValues, common)
    // Said when something was kept, dropped or replaced, or when Undo can
    // bring back an earlier form.
    const text = carriedText(c, originText(o), originText(origin)) || (snap || undoSnapshot ? `Now ${originText(o)}.` : '')
    setCarried(text ? { text, gen: formGen + 1 } : null)
    setRevealed(new Set())
    setOrigin(o)
    setOriginValues(ov)
    replaceValues(beside(c.values))
  }
  // The form as it was, unchanged: its output paths (custom ones too) and
  // the recipe fields the user had edited.
  function undo(): void {
    if (!undoSnapshot) return
    setOrigin(undoSnapshot.origin)
    setOriginValues(undoSnapshot.originValues)
    replaceValues(undoSnapshot.values)
    edited.current = new Set(undoSnapshot.edited)
    if (undoSnapshot.files) {
      setInput(undoSnapshot.files.input)
      setOut(undoSnapshot.files.out)
    }
    // After replaceValues, which forgets None: the form's own choice again.
    setDbNoneRaw(!!undoSnapshot.dbNone)
    setDbFilterOk(!!undoSnapshot.dbFilterOk)
    // The task step 1 shows is the form's again (review round 5).
    // FASTag defaults are no task: the landing tile then, as at start
    // (review round 7).
    setTile(taskOf(undoSnapshot.origin)?.id ?? LANDING_TASK)
    setUndoSnapshot(null)
    setCarried(null)
    setImportNote(null)
    setRemovedNote(null)
  }
  // The task already chosen keeps the form as it is, edits and all.
  function chooseTask(id: TaskId): void {
    if (!taskById(id)) return
    setTile(id)
    if (origin.kind === 'builtin' && origin.id === id) return
    replaceForm({ kind: 'builtin', id }, baseValues(`builtin:${id}`))
  }
  function chooseDefaults(): void {
    replaceForm(DEFAULTS, baseValues('defaults'))
  }
  // Back to where the form started: the task, preset or defaults. The input
  // files stay; the instrument goes back too.
  function resetToOrigin(): void {
    const c = carryInputs(values, originValues, taskOf(origin) ?? null, originValues, false)
    setCarried(null)
    setImportNote(null)
    setRemovedNote(null)
    replaceValues(beside(c.values))
    setUndoSnapshot(null)
  }
  // An optional input of step 2: opened, or removed with its set.
  function revealInput(name: string): void {
    setRevealed((r) => new Set([...r, name]))
  }
  function removeInput(name: string): void {
    setRevealed((r) => new Set([...r].filter((n) => n !== name)))
    setValues((v) => ({ ...v, ...Object.fromEntries(setOf(name).map((n) => [n, initialValues()[n]])) }))
  }

  /// @p always: keep an Undo even over a form without edits (an import).
  async function applyPreset(name: string, always = false): Promise<void> {
    if (!name) {
      setTaskConfirmed(true)
      return chooseDefaults()
    }
    if (name.startsWith('builtin:')) {
      setTaskConfirmed(true)
      return chooseTask(name.slice('builtin:'.length) as TaskId)
    }
    const st = await window.fastag.loadSettings()
    // A v1 preset is the full record of the form's values, a v2 one a diff
    // over its base (presetDiff.ts); either way its report paths go beside
    // the current tags output, or this run overwrites that sample's reports.
    // A preset of an older FASTag comes with its removed options mapped.
    const read = readPreset(st.presets[name])
    if (!read) return
    const p = read.preset
    // A recipe field the preset does not store ran at the recipe's value.
    // Its engine names the configuration file it does not store
    // (database-8: a Comet preset writes .params, as choosing Comet does).
    let pv = presetValues(p, '')
    if ('search_engine' in p.diff && !('search_config_out' in p.diff)) pv = renameSearchConfig(pv, p.diff['search_engine'])
    const pf = fillRecipe(pv, new Set(Object.keys(p.diff)))
    replaceForm({ kind: 'preset', name, base: p.base }, pf, pf, always)
    setRemovedNote(removedSummary(read.changes) || null)
    setTaskConfirmed(true)
    const t = taskOf({ kind: 'preset', name, base: p.base })
    if (t) setTile(t.id)
    // Saved over Batch QC: Characterize on a batch.
    if (p.batch) setMode('batch')
  }
  // Import settings… (B-2): an INI (the CLI's -write_ini, Export INI…) or
  // a preset file, picked or dropped. An INI replaces the form's values
  // with FASTag's defaults and the INI's (it lists every parameter), keeps
  // the workflow the form is in, and can be undone; a preset file is saved
  // as a preset (renamed when the name is taken) and loaded.
  const [importNote, setImportNote] = useState<ImportNote | null>(null)
  /// @p dropped: a settings file dropped on the window; none: the open
  /// dialog (the backend reads only what is picked or dropped, ini.rs).
  async function importFile(dropped?: string): Promise<void> {
    let path = dropped ?? ''
    let text: string
    try {
      if (dropped) text = await window.fastag.settingsFileRead(dropped)
      else {
        const f = await window.fastag.settingsFileOpen()
        if (!f) return
        path = f.path
        text = f.text
      }
    } catch (e) {
      setImportNote({ file: baseName(path) || 'the file', taken: '', notTaken: [], error: e instanceof Error ? e.message : String(e) })
      return
    }
    const file = baseName(path)
    if (/\.json$/i.test(path)) {
      const p = parsePresetFile(text)
      if ('error' in p) {
        setImportNote({ file, taken: '', notTaken: [], error: p.error })
        return
      }
      const names = await refreshPresets()
      let name = p.name
      for (let k = 1; names.includes(name); k++) name = `${p.name} (imported${k > 1 ? ` ${k}` : ''})`
      // Saved as this app reads it: its removed options are mapped now.
      const saved = await window.fastag.savePreset(name, { ...p.preset, appVersion: APP_VERSION } as unknown as Record<string, unknown>)
      await refreshPresets()
      if (!saved) {
        setImportNote({ file, taken: '', notTaken: [], error: `the preset “${name}” could not be saved: the settings file cannot be written` })
        return
      }
      await applyPreset(name, true)
      setImportNote({
        file,
        taken: `${file}: saved as the preset “${name}” and loaded.`,
        notTaken: [...(p.removed ? [p.removed] : []), ...(p.dropped.length ? [`Not taken, unknown to this FASTag or refused: ${p.dropped.join(', ')}.`] : [])]
      })
      return
    }
    const parsed = parseIni(text)
    if (parsed.error) {
      setImportNote({ file, taken: '', notTaken: [], error: parsed.error })
      return
    }
    const imp = iniToValues(parsed, initialValues())
    const rep = importReport(file, imp)
    setUndoSnapshot({ values, origin, originValues, edited: new Set(edited.current), files: { input, out }, dbNone, dbFilterOk })
    setPresetError(null)
    let tagsOut = out
    if (imp.input) {
      tagsOut = imp.out || defaultOut(imp.input)
      setInput(imp.input)
      setOut(tagsOut)
    } else if (imp.out) {
      // An INI that names its tags output only: that output.
      tagsOut = imp.out
      setOut(tagsOut)
    }
    // The reports go beside the tags output, unless the INI names its own
    // (a full run's INI keeps its paths, review round 2).
    replaceValues(tagsOut && !imp.out ? { ...imp.values, ...rebaseOutputs(imp.values, tagsOut) } : imp.values)
    setCarried({ text: `Imported ${file}.`, gen: formGen + 1 })
    setRevealed(new Set())
    setTaskConfirmed(true)
    setImportNote({ file, taken: rep.taken, notTaken: rep.notTaken })
    setRemovedNote(null)
  }
  // Export preset… (B-2): the preset the form started from, as a file to
  // share or take to another computer.
  async function exportPreset(): Promise<void> {
    if (origin.kind !== 'preset') return
    const name = origin.name
    const st = await window.fastag.loadSettings()
    const p = normalizePreset(st.presets[name])
    if (!p) return
    try {
      const dest = await window.fastag.settingsFileSave(`${name.replace(/[\\/:*?"<>|]/g, '_')}.fastag-preset.json`, presetFileText(name, p))
      if (!dest) return
      setImportNote({ file: baseName(dest), taken: `The preset “${name}” is written to ${dest}. Import settings… on another computer loads it.`, notTaken: [] })
    } catch (e) {
      setImportNote({ file: name, taken: '', notTaken: [], error: `the preset could not be written: ${e instanceof Error ? e.message : String(e)}` })
    }
  }

  async function refreshPresets(): Promise<string[]> {
    const st = await window.fastag.loadSettings()
    const names = Object.keys(st.presets).sort()
    setPresets(names)
    return names
  }
  // A preset stores its diff over its base and no paths (presetDiff.ts).
  const presetBase = baseOf(origin)
  async function commitPreset(): Promise<void> {
    const name = (savingName ?? '').trim()
    if (!name || name.startsWith('builtin:')) {
      cancelPreset()
      return
    }
    const diff = presetDiff(baseValues(presetBase), values)
    // Under the shortlist recipe its fields are stored as shown, so a
    // loaded preset runs what was saved (fillRecipe reads a missing one as
    // the recipe's).
    if (recipeOn(values)) for (const n of RECIPE_FIELDS) diff[n] = values[n]
    setPresetError(null)
    const saved = await window.fastag.savePreset(name, { v: 2, base: presetBase, diff, appVersion: APP_VERSION })
    await refreshPresets()
    if (!saved) {
      // Nothing was stored: the form keeps its origin and the name input
      // stays open, so the values are not taken for a saved preset.
      setPresetError(`The preset “${name}” could not be saved: the settings file cannot be written, or the name is not allowed.`)
      return
    }
    setOrigin({ kind: 'preset', name, base: presetBase })
    setOriginValues({ ...baseValues(presetBase), ...diff })
    setSavingName(null)
    focusLater(() => presetRef.current)
  }
  function cancelPreset(): void {
    setSavingName(null)
    setPresetError(null)
    focusLater(() => presetRef.current)
  }
  async function removePreset(): Promise<void> {
    if (origin.kind !== 'preset') return
    setPresetError(null)
    const deleted = await window.fastag.deletePreset(origin.name)
    // A preset already gone from the file counts as deleted.
    const left = await refreshPresets()
    if (!deleted && left.includes(origin.name)) {
      setPresetError(`The preset “${origin.name}” could not be deleted: the settings file cannot be written.`)
      return
    }
    // The form stays; it now starts from what the preset was saved over.
    const base = origin.base
    setOrigin(base === 'defaults' ? DEFAULTS : { kind: 'builtin', id: base.slice('builtin:'.length) as TaskId })
    setOriginValues(baseValues(base))
    focusLater(() => presetRef.current)
  }

  // The tags output moved (Outputs: folder or run name): every report goes
  // beside it.
  function moveOut(next: string): void {
    setOut(next)
    if (next) setValues((v) => ({ ...v, ...rebaseOutputs(v, next) }))
  }
  // The folder of the last tags output (database-2): a run name cleared and
  // typed again goes back to the folder chosen, not to the input's. A new
  // input or a run taken over sets it with their output.
  const [keptDir, setKeptDir] = useState('')
  useEffect(() => {
    if (out) setKeptDir(dirName(out))
  }, [out])
  // Outputs' folder and run name, from the tags output; while the run name
  // is empty the folder is still the one chosen.
  const outDir = out ? dirName(out) : input ? keptDir : ''
  const runName = out ? baseName(out).replace(/\.tags\.tsv$/, '').replace(/\.tsv$/, '') : ''

  // A built-in instrument preset sets the tolerance and its unit.
  function chooseInstrument(id: string): void {
    const p = INSTRUMENTS.find((x) => x.id === id)
    setInstrument(id)
    if (p) setValues((v) => applyInstrument(v, p))
  }

  // Settings into form (History, GUI-DESIGN 3 S9): the input, output and
  // parameters of a recorded run replace the form's; only parameters the
  // form renders, with a value of a form type. The form is rebuilt from
  // FASTag's defaults (params.generated.json), not from the workflow's
  // values: a run sends only what differs from what the CLI would use
  // (sentValues), so an option it was not sent ran at the CLI's default (a
  // Database reduction with its E-value put back to 0.1 ran at 0.1, not at
  // the workflow's 10), and a recipe field it was not sent at the recipe's
  // value (fillRecipe). A run recorded with its workflow (@p workflow,
  // history.rs RunRecord.workflow) keeps it as origin only: its label,
  // landing tab and views. A record without one (before 1.15.4) is over
  // FASTag's defaults and stays unlabelled. Returns the Undo, which puts
  // the form, its origin and base back as they were.
  /// @p appVersion: the app that recorded the run (absent before 1.21): the
  /// removed options of an older one are mapped (removedOptions.ts).
  function takeRun(runInput: string, runOut: string, recorded: Record<string, unknown>, workflow?: string | null, appVersion?: string | null): () => void {
    const before = { input, out, values, origin, originValues, edited: new Set(edited.current), dbNone, dbFilterOk }
    const task = workflow ? taskById(workflow) : undefined
    const o: Origin = task ? { kind: 'builtin', id: task.id } : DEFAULTS
    const ov = startValues(baseOf(o), runOut)
    const m = mapRemoved(recorded, appVersion)
    const params = m.values
    const v = valuesOfParams(params)
    // A workflow whose database reports wait for a database (Mass-shift
    // survey, dbOptional) ran them off when it had none: they come back
    // waiting, as the workflow starts (database-1), so choosing a database
    // brings them back.
    const noDb = !!task?.dbOptional && !PRODUCTS.some((p) => p.db && hasDatabase(p, v))
    if (noDb) for (const p of PRODUCTS) if (p.db && String(ov[p.param] ?? '') !== '' && String(v[p.param] ?? '') === '') v[p.param] = ov[p.param]
    setInput(runInput)
    setOut(runOut)
    setOrigin(o)
    setOriginValues(ov)
    setImportNote(null)
    setRemovedNote(removedSummary(m.changes) || null)
    // A recipe field the run did not send ran at the recipe's value.
    replaceValues(fillRecipe(v, new Set(Object.keys(params))))
    // That run chose no database: None again, so its settings run as it did.
    if (noDb) setDbNoneRaw(true)
    setUndoSnapshot(null)
    setCarried(null)
    setRevealed(new Set())
    setTaskConfirmed(true)
    if (task) setTile(task.id)
    // Outputs & run, unless an input of the run is missing (step 2).
    setRawStep(missingInputs(task ?? null, v, { input: runInput, jobs: 0, mode: 'one' }).length ? 2 : 4)
    return () => {
      setInput(before.input)
      setOut(before.out)
      setOrigin(before.origin)
      setOriginValues(before.originValues)
      setRawValues(before.values)
      setFormGen((g) => g + 1)
      // The form's own None again (review round 2).
      setDbNoneRaw(before.dbNone)
      setDbFilterOk(before.dbFilterOk)
      edited.current = before.edited
    }
  }

  // Values the CLI would refuse, field by field, and combinations it refuses
  // before reading a spectrum (rc 6): either keeps Run and Run batch disabled.
  const invalid = invalidParams(values)
  // What a run is sent: Mass-shift survey's shift reports wait for a
  // protein database (tasks.ts runValues), so they neither block nor run.
  const sendable = runValues(taskOf(origin), values)
  const dbOptional = !!taskOf(origin)?.dbOptional
  const dbChoice = dbOptional ? dbChoiceOf(values, dbNone, dbFilterOk) : null
  const refused = [
    ...(dbOptional && dbChoice === null ? [{ params: ['recon_fasta'], note: DB_CHOICE_NOTE, neutral: true as const }] : []),
    ...conflicts(sendable, { taxdbK, input: mode === 'one' ? input : undefined, inputs: batchInputs })
  ]
  const blocked = Object.keys(invalid).length > 0 || refused.length > 0

  // What a run writes, by file name: the tags, then each output it is sent.
  // Species and glyco reports go beside <out> when no path is given.
  const writingFiles: string[] = (() => {
    const files = [out]
    if (speciesOn) files.push(String(sendable['species_out'] || '') || defaultSpeciesOut(out))
    if (sendable['glyco'] === true) files.push(String(sendable['glyco_out'] || '') || `${stripExt(out)}.glyco.tsv`)
    // The identifiability table and its summary, under -census (database-9).
    for (const p of PRODUCTS)
      if (p.flag === 'census' && sendable['census'] === true) files.push(String(sendable[p.param] || '') || fileName(p, sendable, out))
    for (const name of RENDERED) {
      if (name === 'species_out' || name === 'glyco_out' || name === 'census_out' || name === 'census_summary_out' || PARAM_BY_NAME.get(name)?.type !== 'output-file') continue
      const v = String(sendable[name] || '')
      if (v && !inertBecause(name, sendable)) files.push(v)
    }
    return files.filter(Boolean).map(baseName)
  })()
  // The parameters a run sends that differ from the defaults.
  const changedParams = RENDERED.filter((n) => !inertBecause(n, sendable) && isChanged(n, sendable[n])).map((n) => settingText(n, sendable[n]))

  const fixes = speciesFixes(tooShort)

  return {
    input,
    setInput,
    out,
    setOut,
    moveOut,
    outDir,
    runName,
    mode,
    setMode,
    advancedOpen,
    setAdvancedOpen,
    step,
    setStep,
    goStep,
    stepFocus,
    // The step the task was changed from (step 1 returns there).
    cameFrom: (): Step => cameFrom.current,
    taskConfirmed,
    setTaskConfirmed,
    tile,
    setTile,
    revealed,
    revealInput,
    removeInput,
    // The status line of the last replacement, while the form is still it.
    carried: carried && carried.gen === formGen ? carried.text : null,
    lastWorkflow,
    values,
    setValues,
    setValue,
    formGen,
    // Reset… (RunBar): every parameter to FASTag's default.
    reset: (): void => {
      setImportNote(null)
      setRemovedNote(null)
      setOrigin(DEFAULTS)
      setOriginValues(initialValues())
      replaceValues(initialValues())
      setUndoSnapshot(null)
    },
    takeRun,
    importFile,
    exportPreset,
    importNote,
    dismissImport: (): void => setImportNote(null),
    removedNote,
    dismissRemoved: (): void => setRemovedNote(null),
    applyFix: (v: Record<string, ParamValue>): void => setValues((cur) => ({ ...cur, ...v })),
    openGroups,
    setOpenGroups,
    lastUsed,
    lastUsedDiff,
    applyLastUsed,
    presetRef,
    presets,
    // The preset the form started from, by name ('' when none).
    preset: origin.kind === 'preset' ? origin.name : '',
    origin,
    originKey: originKey(origin),
    originText: originText(origin),
    task: taskOf(origin)?.id ?? null,
    chooseTask,
    resetToOrigin,
    undo,
    canUndo: undoSnapshot !== null,
    // What differs from where the form started (the footer, "(modified)"):
    // input paths are not settings of a task or preset (a preset stores
    // none, tags-4), so a FASTA chosen leaves the form unmodified.
    diff: diffNames(originValues, values).filter((n) => PARAM_BY_NAME.get(n)?.type !== 'input-file'),
    // Every field edited off where the form started, input paths too
    // (Advanced's "n changed").
    edits: diffNames(originValues, values),
    // The values the form started from, which a run's command line is
    // measured against (paramLayout sentValues).
    originValues,
    // The built-in workflow's own values under the origin (a preset: its
    // base): the recipe fields a workflow sets go even at the recipe's value.
    workflowValues: baseValues(presetBase),
    presetBaseText: originText(presetBase === 'defaults' ? DEFAULTS : { kind: 'builtin', id: presetBase.slice('builtin:'.length) as TaskId }),
    // The input paths a preset saved now would leave out.
    droppedPaths: droppedPaths(baseValues(presetBase), values),
    savingName,
    setSavingName,
    applyPreset,
    commitPreset,
    cancelPreset,
    removePreset,
    presetError,
    instrument,
    chooseInstrument,
    taxdbK,
    speciesOn,
    tooShort,
    fixes,
    pickFor,
    invalid,
    refused,
    // Mass-shift survey's database choice (null: not made, or another
    // workflow); setDbNone(true) is "None (tags only)".
    dbChoice,
    setDbNone: setDbNoneRaw,
    setDbFilterOk,
    setBatchInputs,
    blocked,
    writingFiles,
    changedParams
  }
}

export type Session = ReturnType<typeof useSession>
