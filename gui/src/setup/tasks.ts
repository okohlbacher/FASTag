// The workflows of the Setup screen (doc/GUI-WORKFLOWS.md section 1): named,
// read-only presets a session starts from. Each is a diff over FASTag's own
// defaults; a user preset is a diff over one of them or over the defaults
// (presetDiff.ts). "Generate tags" is where the app lands.
//
// A workflow shows only the fields a typical user changes for its question
// (`basic`, Settings) and its products (`outputs`, the Outputs checklist).
// Every other option stays reachable under Advanced.

import manifest from '../params.generated.json'
import type { ParamValue } from '../ParamField'
import { initialValues } from './useSession'
import { rebaseOutputs } from '../app/paths'
import { withoutDatabase } from './products'

export type TaskId = 'export-tags' | 'run-qc' | 'mass-shift' | 'species' | 'db-reduction' | 'triage' | 'characterize'

/// The three groups of step 1.
export type TaskGroup = 'tags' | 'sample' | 'quality'
export const TASK_GROUPS: readonly { id: TaskGroup; title: string }[] = [
  { id: 'tags', title: 'Look at the tags' },
  { id: 'sample', title: 'Learn about the sample' },
  { id: 'quality', title: 'Check run quality' }
]

export interface Task {
  id: TaskId
  label: string
  /// One line under the chooser: what the workflow answers.
  blurb: string
  /// The products, as the chooser card lists them: a word or two that fit
  /// beside the label (the outputs are listed in full under Outputs).
  products: string
  /// What the workflow changes from FASTag's defaults: its -preset values
  /// (presetValues) and its reports. A report is switched on by its output
  /// name (qc.tsv), which goes beside the tags output once there is one
  /// (rebaseOutputs), or by auto: the path the CLI derives from the tags
  /// output (glyco, species, census).
  values: Record<string, ParamValue>
  /// The -preset whose values it sends (presetValues).
  preset?: PresetName
  /// The settings step 3 shows, in order (no input files: those are
  /// `required` and `optionalInputs`, step 2).
  basic: string[]
  /// Input files the run cannot do without (step 2). The Filter database
  /// stands in for the Protein database (setup/inputs.ts STANDS_IN).
  required?: string[]
  /// Input files the workflow can use but does not need, by name, in the
  /// order of step 2's Add optional input menu (setup/inputs.ts INPUTS has
  /// each one's effect line).
  optionalInputs?: string[]
  /// Settings that describe the sample rather than tune the workflow:
  /// step 2's "About these spectra", beside Instrument and Fixed
  /// modifications.
  about?: string[]
  /// Step 1's tile and its detail panel (doc/GUI-SETUP-WIZARD.md 3): the
  /// question it answers, what it gives, when to use it and when not, and a
  /// run-time class (never a number: only tagging speed is measured).
  question: string
  gets: string
  use: string
  notFor: string
  time: 'short' | 'longer'
  timeNote: string
  group: TaskGroup
  /// The "Start here" chip on its tile (title: TaskStep START_WHY): the
  /// landing task, so the chip, the preselected tile and Help agree.
  recommended?: true
  /// One gray line under each basic field, for this workflow.
  help: Record<string, string>
  /// Its products in the Outputs checklist (setup/products.ts), in order.
  outputs: string[]
  /// A line beside a product of this workflow that is off by default: what
  /// it needs here.
  productNotes?: Record<string, string>
  /// Its database reports (products.ts db) wait for a protein database
  /// instead of blocking Run: while none is chosen they are off, and the
  /// run writes what needs none (runValues).
  dbOptional?: true
  /// Optional inputs step 2 shows open, not behind Add optional input.
  openInputs?: string[]
  /// Groups of Advanced with another home (paramLayout SECTIONS) that lead
  /// with the workflow's own, by title: the settings of a report it writes
  /// by default (Characterize: species).
  leadGroups?: string[]
  /// A caveat of the workflow's defaults, shown at the end of Settings.
  settingsNote?: string
  /// The Help section its "Learn more" link opens, and its name.
  docs: { to: string; label: string }
}

/// What every run workflow sets: threads 0 (FASTag uses half the logical
/// cores; the manifest lists 1).
const ALL: Record<string, ParamValue> = { threads: '0' }

/// The -preset names of the CLI (data/cli/presets.tsv, owner decision Q20).
export type PresetName = 'export_tags' | 'species' | 'mass_shift' | 'db_reduction' | 'characterize'

/// The settings of -preset @p name, from the one table the CLI compiles in
/// (gen-params.mjs copies it into the manifest), as form values: a list
/// option as its items. A workflow sends them as values, never -preset, so
/// its command line and outputs stay those of 1.20.
export function presetValues(name: PresetName): Record<string, ParamValue> {
  const table = (manifest as { presets?: Record<string, Record<string, string>> }).presets?.[name] ?? {}
  const type = (n: string): string | undefined => (manifest.params as { name: string; type: string }[]).find((p) => p.name === n)?.type
  return Object.fromEntries(Object.entries(table).map(([k, v]) => [k, type(k) === 'string-list' ? v.split(' ').filter((x) => x !== '') : v]))
}

export const TASKS: readonly Task[] = [
  {
    id: 'export-tags',
    label: 'Generate tags',
    question: 'Which sequence tags do my spectra carry?',
    gets: 'A table of tags per spectrum with a confidence per residue, for assembly or other tools.',
    use: 'De novo assembly, or export of tags to other tools.',
    notFor: 'Identifying peptides: these are tags, not identifications.',
    time: 'short',
    timeNote: 'tagging only',
    group: 'tags',
    // The task step 1 selects, and the first run of Help and the manual (M7).
    recommended: true,
    blurb: 'Sequence tags from every spectrum, with per-residue confidence, for de novo assembly and export.',
    products: 'tags table',
    // Extension 3 (round 11): a seed of 3 can grow to 9 residues, so the
    // assembly reads (8 residues and more by default) are not empty.
    values: { ...ALL, ...presetValues('export_tags') },
    preset: 'export_tags',
    basic: ['tag_length', 'extension', 'max_evalue', 'max_tags', 'columns'],
    optionalInputs: ['fasta', 'entrapment_fasta'],
    help: {
      tag_length: 'Residues in a seed tag; 3 suits most runs.',
      extension: '3 lets a seed of 3 grow to 9.',
      max_evalue: 'Keeps tags at or below this E-value; 0 keeps all.',
      max_tags: 'At most this many per spectrum; 0 sets no limit.',
      columns: 'Per-residue confidence is on, for assembly.'
    },
    outputs: ['out', 'usi_collection', 'out_spectra'],
    docs: { to: 'results-export', label: 'Assembly export' }
  },
  {
    id: 'run-qc',
    label: 'Run QC',
    question: 'How did this run tag, and how does it compare with reference values?',
    gets: 'A QC report: spectra counts and resolution per analyser, charges, labels, tag yield and the instrument.',
    use: 'Checking a run before analysis, or comparing the runs of a batch.',
    notFor: 'What the sample contains: use Characterize a run.',
    time: 'short',
    timeNote: 'tagging only',
    group: 'quality',
    blurb: 'QC of one run: MS/MS counts and resolution by analyser, charges, isobaric kit, tag yield and instrument.',
    products: 'QC report',
    values: { ...ALL, qc_out: 'qc.tsv' },
    // The DIA check is a safety switch, not a QC setting: under Advanced.
    basic: ['subsample', 'qc_monitor'],
    help: {
      subsample: 'The counts cover only the spectra read.',
      qc_monitor: 'Adds tag yield per minute and MS1 signal drops.'
    },
    outputs: ['out', 'qc_out'],
    docs: { to: 'workflow-run-qc', label: 'Run QC report' }
  },
  {
    id: 'mass-shift',
    label: 'Mass-shift survey',
    question: 'Which modifications does my sample carry, without guessing them first?',
    gets: 'The mass shifts between tags and your proteins, with sites and modification names, and the mass shifts by residue.',
    use: 'Unexpected or unknown modifications.',
    notFor: 'Confirmed identifications: shifts and placements are candidates without FDR control.',
    time: 'longer',
    timeNote: 'places every tag on the protein database',
    group: 'sample',
    blurb: 'Blind modification search: mass shifts between tags and a protein database (your FASTA or a shipped proteome), with sites and Unimod names, and the mass shifts by residue.',
    products: 'shift table',
    values: {
      ...ALL,
      recon_out: 'recon.tsv',
      delta_out: 'delta.tsv',
      delta_spectra_out: 'delta_spectra.tsv',
      delta_counts_out: 'delta_counts.tsv',
      ...presetValues('mass_shift')
    },
    preset: 'mass_shift',
    basic: ['extension', 'recon_missed_cleavages'],
    // Feedback 422372a2: the shifts are measured against a protein database,
    // a FASTA of the user's or a shipped proteome. Without one the shift
    // reports are off and the run writes the tags only (dbOptional).
    optionalInputs: ['recon_fasta', 'fasta'],
    openInputs: ['recon_fasta'],
    dbOptional: true,
    help: {
      recon_fasta: 'Your FASTA the tags are placed on (tryptic peptides); shifts are measured against it. Or choose a shipped proteome below.',
      extension: 'Longer tags place better.',
      recon_missed_cleavages: 'Missed trypsin cleavages per placement, 0 to 10.'
    },
    outputs: ['out', 'recon_out', 'delta_out', 'delta_spectra_out', 'delta_counts_out', 'massgap_out', 'recon_id_out'],
    docs: { to: 'workflow-reconciliation', label: 'Reconciliation and mass shifts' }
  },
  {
    id: 'species',
    label: 'Species',
    question: 'Which organisms does my sample contain?',
    gets: 'Only the species, ranked at a rank you choose. Characterize a run includes this.',
    use: 'Contamination checks, mixed or unknown samples.',
    notFor: 'Ion-trap data: the calls are unreliable at the wide tolerances it needs.',
    time: 'short',
    timeNote: 'tagging plus a lookup in the bundled index',
    group: 'sample',
    blurb: 'Which taxa the sample contains, from the bundled taxonomy index. No FASTA needed.',
    products: 'species report',
    // Extension 2 is the paper-validated setting (Q1): seed 3 plus 2 x 2
    // reaches the bundled index's k = 7.
    values: { ...ALL, species_out: 'auto', ...presetValues('species') },
    preset: 'species',
    // The presence call is experimental: under Advanced (Species).
    basic: ['species_rank', 'subsample'],
    optionalInputs: ['taxdb'],
    help: {
      species_rank: 'The taxonomic level of the report.',
      subsample: 'All spectra by default; a share reads faster.'
    },
    outputs: ['out', 'species_out'],
    docs: { to: 'species-howto', label: 'Species detection' }
  },
  {
    id: 'db-reduction',
    label: 'Database reduction',
    question: 'Can my search use a smaller database?',
    gets: 'Files to run your own Sage, Comet or MSFragger search with: a protein shortlist, a reduced FASTA and its settings.',
    use: 'Large or multi-species databases, before a search.',
    notFor: 'A final result: it may drop proteins your full search would find. Compare with a full search before relying on it.',
    time: 'longer',
    timeNote: 'places every tag on the FASTA',
    group: 'sample',
    blurb: 'A protein shortlist, a reduced FASTA and a Sage, Comet or MSFragger configuration for your search.',
    products: 'shortlist',
    // The shortlist recipe of doc/SHORTLIST.md, whole (database-6), as
    // -preset db_reduction: -tag_length 4 -extension 6
    // -shortlist_min_spectra 1 -shortlist_gapped on, shortest placed tag 6
    // and 2 missed cleavages, at E-value 100 (1.16.4; 10 before): the
    // recipe with -shortlist_max_evalue 100 is the one configuration that
    // passed its held-out test on large databases (PREREG-shortlist,
    // PXD045390, Sage), the databases this workflow is for. Until 1.20 the
    // CLI applied the recipe (at E-value 10) to every tryptic shortlist run;
    // since 1.21 only -preset db_reduction does. The GUI sends it for every
    // engine and protease, and says so.
    values: {
      ...ALL,
      shortlist_out: 'shortlist.tsv',
      fasta_out: 'reduced.fasta',
      search_config_out: 'search.json',
      ...presetValues('db_reduction')
    },
    preset: 'db_reduction',
    // The protease is a search setting as in any search tool (round 11);
    // the Comet template shows only with Comet (it waits on Search engine).
    basic: ['variable_modifications'],
    // What the search will be: step 2, About these spectra.
    about: ['search_engine', 'search_config_template', 'shortlist_protease'],
    required: ['recon_fasta'],
    optionalInputs: ['shortlist_background'],
    help: {
      recon_fasta: 'The FASTA to shortlist from.',
      search_config_template: 'Your comet.params (from comet -p); without it a fragment to merge by hand.',
      shortlist_protease: 'Trypsin; Auto for another or unknown digest.',
      search_engine: 'The engine the configuration is for.',
      variable_modifications: 'Tagged as alternatives and written for the engine.'
    },
    outputs: ['out', 'shortlist_out', 'fasta_out', 'search_config_out'],
    settingsNote:
      'The shortlist recipe this workflow sets (tag length 4, extension 6, at least 1 spectrum per protein, gapped placements, E-value 100, shortest placed tag 6, 2 missed cleavages) passed its held-out test with Sage on large metaproteome databases (96 % of the full-search peptides kept with 20–33 % of the proteins); FASTag’s own recipe default, E-value 10, passed one held-out test with MSFragger and failed the next. Neither has a held-out test with Comet or another protease. Its values are under Advanced: Tagging (tag length, extension), Shortlist, advanced (spectra per protein, E-value, gapped), Placement, advanced (shortest tag) and Placement on the database (missed cleavages).',
    docs: { to: 'workflow-db-reduction', label: 'Database reduction' }
  },
  {
    id: 'triage',
    label: 'Identifiability triage',
    question: 'Which spectra could be identified but were not?',
    gets: 'Every spectrum ranked by how identifiable it is, and marked when your search found it.',
    use: 'Finding missed identifications after a search.',
    notFor: 'Batch mode with identifications: one ID file cannot belong to every input.',
    time: 'short',
    timeNote: 'tagging plus one row per spectrum',
    group: 'quality',
    blurb: 'Rank MS/MS spectra by how identifiable they are (experimental score), and mark those your search identified.',
    products: 'ranking',
    values: { ...ALL, census_out: 'auto', census_score: true, census_sorted_out: 'census_sorted.tsv' },
    basic: ['census_ids_fdr', 'census_triage_evalue'],
    optionalInputs: ['census_ids'],
    help: {
      census_ids_fdr: 'The q-value a hit needs to count as identified.',
      census_triage_evalue: 'An unidentified spectrum this good is a candidate.'
    },
    outputs: ['out', 'census_out', 'census_summary_out', 'census_sorted_out'],
    docs: { to: 'workflow-triage', label: 'Identifiability triage' }
  },
  {
    id: 'characterize',
    label: 'Characterize a run',
    question: 'What was done to this sample before it was measured?',
    gets: 'The protease, labels, alkylation, glycopeptides and species, from all spectra.',
    use: 'An unknown or legacy data set, before choosing search settings.',
    notFor: 'Naming the species from very few spectra: the species ranking then says \'too little evidence\'.',
    time: 'short',
    timeNote: 'tagging plus the survey reports',
    group: 'sample',
    blurb: 'Protease, labels, alkylation, glycopeptides and species, from all spectra.',
    products: '5 reports',
    // All spectra and the alkylation report by default (user decision,
    // 1.16): the report needs no proteome (its call is read off the tags),
    // and on all spectra at Extension 2 enough cysteines vote (PXD000001:
    // methylthio, 52 of 69 votes); on 10% they did not (8 votes, no call).
    values: {
      ...ALL,
      digest_out: 'digest.tsv',
      label_out: 'label.tsv',
      alkylation_out: 'alkylation.tsv',
      glyco_out: 'auto',
      species_out: 'auto',
      ...presetValues('characterize')
    },
    preset: 'characterize',
    basic: ['subsample'],
    optionalInputs: ['taxdb'],
    help: {
      subsample: 'All spectra, so that enough cysteines vote.'
    },
    outputs: ['out', 'digest_out', 'label_out', 'alkylation_out', 'glyco_out', 'species_out'],
    productNotes: {
      alkylation_out:
        'The alkylation report needs no protein database: it counts the cysteines the tags read in each form (unmodified, carbamidomethyl, propionamide, N-ethylmaleimide, methylthio, carboxymethyl) and calls the reagent when enough spectra vote; otherwise it says no call and why, with the counts. Votes need a cysteine inside a tag, so longer tags give more (tested with tag length 4 and Extension 6); on all spectra at Extension 2 there are usually enough, on a share of them often too few. A protein database adds the placements of single-cysteine peptides as a check. A shipped proteome named as the proteome needs tags of 8 residues (human, mouse) or 7 (yeast, E. coli) (or Shortest tag placed, when set above 0): turning the report on then raises Extension so that tag length + 2 × Extension reaches that length; this changes every tag of the run. The species and digest calls are validated at Extension 2. A FASTA of your own (as the proteome or as Protein database) needs a length that grows with its size (8 for a human-sized one): Extension is not raised, and the note says what a human-sized one needs. With another report that places tags, Extension is left as it is.'
    },
    leadGroups: ['Species', 'Species, advanced', 'Taxonomy'],
    docs: { to: 'digest', label: 'Digest, label and mass-gap reports' }
  }
]

export const LANDING_TASK: TaskId = 'export-tags'

/// The order of the tiles in step 1, by group: the recommended start first.
export const TILE_ORDER: readonly TaskId[] = ['export-tags', 'characterize', 'species', 'mass-shift', 'db-reduction', 'run-qc', 'triage']

/// The key of the last-used values that names the workflow they ran in
/// (not a parameter: the form renders no such field).
export const LAST_WORKFLOW = 'workflow'
/// The key of the last-used values that names the app version that saved
/// them (absent: before 1.21; removedOptions.ts maps older ones).
export const LAST_APP_VERSION = 'appVersion'

/// Workflow ids of earlier versions, as saved presets name them: Batch QC is
/// Characterize in Batch mode, Open results is navigation now.
const RENAMED: Record<string, { id: TaskId; batch?: true }> = {
  'batch-qc': { id: 'characterize', batch: true },
  'open-results': { id: 'export-tags' }
}

/// The workflow @p id names, an old id read as its successor.
export function migrateTaskId(id: string): { id: TaskId; batch?: true } | undefined {
  if (TASKS.some((t) => t.id === id)) return { id: id as TaskId }
  return Object.prototype.hasOwnProperty.call(RENAMED, id) ? RENAMED[id] : undefined
}

export const taskById = (id: string): Task | undefined => {
  const m = migrateTaskId(id)
  return m ? TASKS.find((t) => t.id === m.id) : undefined
}

/// What a preset is a diff over: FASTag's defaults or a built-in workflow.
export type PresetBase = 'defaults' | `builtin:${TaskId}`

/// Where the form's values came from (GUI-DESIGN 5 sessionStore.origin).
export type Origin =
  | { kind: 'defaults' }
  | { kind: 'builtin'; id: TaskId }
  | { kind: 'preset'; name: string; base: PresetBase }

export const DEFAULTS: Origin = { kind: 'defaults' }
export const LANDING: Origin = { kind: 'builtin', id: LANDING_TASK }

/// The base a preset saved from @p o is a diff over.
export function baseOf(o: Origin): PresetBase {
  if (o.kind === 'builtin') return `builtin:${o.id}`
  if (o.kind === 'preset') return o.base
  return 'defaults'
}

/// The values of @p base: the defaults, or a workflow's values over them.
export function baseValues(base: PresetBase): Record<string, ParamValue> {
  const task = base.startsWith('builtin:') ? taskById(base.slice('builtin:'.length)) : undefined
  return { ...initialValues(), ...(task?.values ?? {}) }
}

/// The workflow an origin belongs to (a preset: the one it was saved over).
export function taskOf(o: Origin): Task | undefined {
  const b = baseOf(o)
  return b.startsWith('builtin:') ? taskById(b.slice('builtin:'.length)) : undefined
}

/// "FASTag defaults", "Characterize a run", "preset Lab default".
export function originText(o: Origin): string {
  if (o.kind === 'builtin') return taskById(o.id)?.label ?? o.id
  if (o.kind === 'preset') return `preset ${o.name}`
  return 'FASTag defaults'
}

/// The values a run of @p task is sent: for a workflow whose database
/// reports wait for a database (dbOptional), those without one are off.
export function runValues<T extends Record<string, ParamValue>>(task: Task | null | undefined, values: T): T {
  return task?.dbOptional ? (withoutDatabase(values) as T) : values
}

/// The values a session starting from @p base has, its reports beside
/// @p tagsOut when there is one.
export function startValues(base: PresetBase, tagsOut: string): Record<string, ParamValue> {
  const v = baseValues(base)
  return tagsOut ? { ...v, ...rebaseOutputs(v, tagsOut) } : v
}
