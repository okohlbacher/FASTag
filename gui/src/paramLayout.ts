// Where each CLI parameter appears in the UI, and what it depends on: the
// views of PARAM_UI (paramUi.ts, one entry per parameter) the app uses, and
// the checks built on them.
//
// The manifest (params.generated.json) says what the parameters ARE; PARAM_UI
// says how they are PRESENTED. They are deliberately separate: the manifest is
// regenerated from the tool and must never be hand-edited, while PARAM_UI is
// a human judgement about which knobs belong together and which are inert
// unless another one is set.
//
// TOPP's own advanced="true" flag is not used for this split: it marks the
// TOPPBase boilerplate (log, debug, force, test, ...) and some FASTag options
// (digest_quality, the shortlist ones), yet leaves deep internals like
// gap_penalty non-advanced. The manifest keeps it as `toppAdvanced`.

import manifest from './params.generated.json'
import { DECIMAL } from './digestReport'
import type { ParamValue } from './ParamField'
import { PARAM_UI, type Dependency, type ParamHelp, type ParamUi } from './paramUi'
import { REPORT_SWITCH } from './setup/removedOptions'

export { PARAM_UI, type Dependency, type ParamHelp, type ParamUi }

export interface ParamSpec {
  name: string
  type: string
  default: string | string[]
  description: string
  required: boolean
  toppAdvanced: boolean
  min?: number
  max?: number
  choices?: string[]
  /// File extensions the CLI declares for a file parameter (no dot).
  formats?: string[]
  /// For a string-list: the type of each item as the CLI declares it ("int"
  /// for tag_length). min/max then bound each item.
  itemType?: string
}

/// The entry of @p name, or an empty one for a name PARAM_UI lacks (which
/// paramUi.test.ts reports).
export const uiOf = (name: string): ParamUi => (Object.prototype.hasOwnProperty.call(PARAM_UI, name) ? PARAM_UI[name] : {})

/// The manifest with PARAM_UI's overlays: its `override` (the tool's own
/// default or a plain description) and its `choices`.
export const PARAMS: ParamSpec[] = (manifest.params as ParamSpec[]).map((p) => {
  const ui = uiOf(p.name)
  return { ...p, ...(ui.override ?? {}), ...(ui.choices ? { choices: ui.choices } : {}) }
})
export const PARAM_BY_NAME = new Map(PARAMS.map((p) => [p.name, p]))

import type { TaskId } from './setup/tasks'

/// Where a group belongs (doc/GUI-WORKFLOWS.md section 4): a workflow, whose
/// Advanced part shows it open; `common`, the block every workflow shows in
/// Settings; or `global`, the same settings for every workflow.
export type GroupHome = TaskId | 'common' | 'global'

export interface Section {
  title: string
  /// One line under the heading: what the group does, in plain words.
  blurb: string
  home: GroupHome
  /// Open on first launch. Groups open by workflow instead (SetupForm).
  open: boolean
  /// Every option of the group is experimental in the CLI (README).
  experimental?: true
  /// Kept for older callers: no group has a switch of its own any more; a
  /// report is turned on by its output checkbox (setup/products.ts).
  master?: string
  /// Its parameters, in form order.
  params: string[]
}

/// The groups, in the order of the workflows (doc/GUI-WORKFLOWS.md section 4),
/// then the global ones. Each parameter of the form is in exactly one group;
/// its PARAM_UI `section` names it (paramUi.test.ts holds both to that).
const SECTION_DEFS: Omit<Section, 'open'>[] = [
  { title: 'Common', home: 'common', blurb: 'The fragment tolerance of your analyser and the fixed modifications.', params: ['fragment_tolerance', 'fragment_tolerance_unit', 'fixed_modifications'] },
  { title: 'Tagging', home: 'global', blurb: 'How long the tags are, how good, and how many per spectrum.', params: ['tag_length', 'extension', 'max_evalue', 'max_tags'] },
  { title: 'Tag columns and files', home: 'export-tags', blurb: 'Extra columns in the tags table, the tags it leaves out, and the spectra that carry tags.', params: ['columns', 'keep_subsumed_tags', 'usi_collection', 'out_spectra'] },
  { title: 'Tagging, advanced', home: 'global', blurb: 'Gapped tags, where extension stops, and how tags meet a database.', params: ['extension_da_stop', 'extension_ppm_stop', 'gaps', 'gap_penalty', 'db_orientation', 'isobaric_tolerance'] },
  { title: 'Keep only tags found in a database', home: 'global', blurb: 'Write only tags that occur in sequences you supply.', params: ['fasta', 'fasta_min_length', 'entrapment_fasta'] },
  { title: 'Run QC', home: 'run-qc', blurb: 'Counts, resolution, charges, labels and instrument of the run, in one report.', params: ['qc_out', 'qc_monitor', 'qc_ms1_ref', 'qc_ms2_ref', 'qc_dip_min_s', 'qc_dip_trim_pct', 'qc_psm_calibration'] },
  { title: 'Sampling and checks', home: 'global', blurb: 'How much of the run is read, the check for raw DIA data, and the check of the precursor charges.', params: ['subsample', 'acquisition_check', 'subsample_seed', 'acquisition_probe_spectra', 'check_header_charge', 'check_header_out'] },
  { title: 'Placement on the database', home: 'mass-shift', blurb: 'Place tags on the proteins of a FASTA and keep the mass left over at each end.', params: ['recon_fasta', 'recon_missed_cleavages', 'recon_out', 'recon_id_out'] },
  { title: 'Placement, advanced', home: 'mass-shift', blurb: 'Site localization and the shortest tag placed.', params: ['recon_localize', 'recon_loc_detail', 'recon_loc_neutral_loss', 'recon_min_length'] },
  { title: 'Mass-shift survey', home: 'mass-shift', blurb: 'The mass shifts between tag flanks and the database: a frequency table with sites and Unimod names, and the mass shifts by residue.', params: ['delta_out', 'delta_spectra_out', 'delta_counts_out', 'massgap_out'] },
  { title: 'Mass-shift survey, advanced', home: 'mass-shift', experimental: true, blurb: 'How shifts are localized.', params: ['delta_loc_model', 'delta_loc_min_evidence', 'delta_loc_null'] },
  { title: 'Species', home: 'species', blurb: 'Which taxa the tags point to, from the species index bundled with FASTag.', params: ['species_out', 'species_rank', 'species_call'] },
  { title: 'Species, advanced', home: 'species', blurb: 'Which tags count as evidence, and how a taxon is called present.', params: ['species_min_length', 'species_use_gapped', 'species_deconvolve', 'species_orientation', 'species_call_params'] },
  { title: 'Taxonomy', home: 'species', blurb: 'Your own species index and taxonomy. Leave all three empty to use the bundled ones.', params: ['taxdb', 'taxonomy_nodes', 'taxonomy_names'] },
  { title: 'Shortlist', home: 'db-reduction', blurb: 'A ranked protein shortlist, a reduced FASTA and a configuration for your search engine.', params: ['shortlist_out', 'fasta_out', 'search_config_out', 'shortlist_background', 'shortlist_protease', 'search_engine'] },
  { title: 'Shortlist, advanced', home: 'db-reduction', blurb: 'Which placements count, and which proteins are kept.', params: ['shortlist_min_spectra', 'shortlist_top', 'shortlist_parsimony', 'shortlist_specificity', 'shortlist_gapped', 'shortlist_max_evalue', 'shortlist_force', 'shortlist_decoy_affix'] },
  { title: 'Search configuration', home: 'db-reduction', blurb: 'Settings written into the search-engine configuration.', params: ['search_config_template', 'search_decoy_prefix', 'search_isotope_errors', 'search_missed_cleavages', 'search_nterm_acetyl', 'search_precursor_tolerance', 'search_precursor_unit'] },
  { title: 'Identifiability', home: 'triage', blurb: 'One row per MS/MS spectrum, ranked by how identifiable it is, and marked when your search identified it.', params: ['census_score', 'census_out', 'census_summary_out', 'census_sorted_out', 'census_ids', 'census_ids_fdr', 'census_triage_evalue'] },
  { title: 'Identifiability, advanced', home: 'triage', blurb: 'How the identification file is joined to the spectra, and how residues are counted.', params: ['census_ids_accept', 'census_ids_exact', 'census_mirror_check'] },
  { title: 'Digest and labels', home: 'characterize', blurb: 'The protease the tags fit and the labels they carry.', params: ['digest_out', 'label_out', 'digest_models', 'digest_quality'] },
  { title: 'Alkylation', home: 'characterize', blurb: 'Which reagent alkylated the cysteines, read off the tags; a protein database adds a check.', params: ['alkylation_out', 'alkylation_proteome'] },
  { title: 'Glycopeptides', home: 'characterize', blurb: 'Flag spectra that carry oxonium ions.', params: ['glyco_out', 'glyco_min_fraction'] },
  { title: 'Performance', home: 'global', blurb: 'How much of the computer a run may use.', params: ['threads'] },
  { title: 'Fragment tolerance by analyser', home: 'global', blurb: 'Ion-trap spectra of a mixed run (for example Orbitrap MS1, ion-trap MS2) tagged at their own tolerance; the reports use the fragment tolerance.', params: ['uniform_tolerance', 'fragment_tolerance_itms'] },
  { title: 'Peaks', home: 'global', blurb: 'Which peaks of a spectrum survive preprocessing.', params: ['no_deisotope', 'max_peaks', 'peaks_per_window', 'pick_profile'] },
  { title: 'Charge and ions', home: 'global', blurb: 'The ion series spectra are read as, and the precursor charges tried.', params: ['ion_series', 'ion_series_hybrid', 'unknown_charge', 'charge_min', 'charge_max', 'precursor_isotope_errors'] },
  { title: 'Complement pairs', home: 'global', blurb: 'How b/y complement pairs are found.', params: ['complement_window'] },
  { title: 'Modifications', home: 'global', blurb: 'Variable modifications, tagged as alternatives.', params: ['variable_modifications'] }
]

export const SECTIONS: Section[] = SECTION_DEFS.map((s) => ({ ...s, open: false }))

/// The group of @p title.
export const sectionByTitle = (title: string): Section | undefined => SECTIONS.find((s) => s.title === title)

/// The options a GUI run sends even at their default: the ones the form
/// offered before the workflows (FASTag 1.11 to 1.15.3). Every other option
/// is sent only when it differs from the CLI default, so a command line
/// stays as short as it was and an option the run does not use is not named.
///
/// The options 1.21 removed (diversity, species_evidence, the digest_*
/// and massgap_* thresholds, now constants at the old defaults) are not
/// in it: the CLI refuses their names (exit 6).
///
/// recon_min_length and recon_missed_cleavages are not in it although 1.15.3
/// offered them: until 1.20 the CLI applied its implicit shortlist recipe
/// only to the options not named, so naming them at their default gave a
/// run half the recipe. -species and -glyco went in 1.21 (C1): their output
/// options switch the reports on.
export const ALWAYS_SENT: ReadonlySet<string> = new Set([
  'acquisition_check', 'no_deisotope', 'max_peaks', 'peaks_per_window', 'subsample', 'subsample_seed',
  'tag_length', 'fragment_tolerance', 'fragment_tolerance_unit', 'gaps', 'gap_penalty', 'extension', 'max_tags',
  'max_evalue', 'fasta', 'entrapment_fasta', 'db_orientation', 'isobaric_tolerance', 'fasta_min_length',
  'species_rank', 'species_min_length', 'species_use_gapped', 'species_deconvolve', 'species_out', 'taxdb', 'taxonomy_nodes',
  'taxonomy_names', 'glyco_min_fraction', 'glyco_out', 'digest_out', 'label_out', 'digest_models', 'recon_out',
  'recon_fasta', 'recon_localize', 'delta_out', 'recon_id_out', 'massgap_out', 'fixed_modifications', 'variable_modifications',
  'columns', 'usi_collection', 'out_spectra', 'threads'
])

/// The shipped proteomes -recon_fasta takes by name (1.21; -recon_proteome
/// until 1.20): the name is sent as it is, not as a path.
export const SHIPPED_PROTEOMES: readonly string[] = ['human', 'mouse', 'yeast', 'ecoli']

/// The shipped proteome @p values give as -recon_fasta, or ''.
export function shippedProteome(values: Record<string, unknown>): string {
  const t = typeof values['recon_fasta'] === 'string' ? values['recon_fasta'].trim() : ''
  return SHIPPED_PROTEOMES.includes(t) ? t : ''
}

/// @p v (a -columns value) with @p item added, in the order of the
/// choices (the order the CLI writes them in).
export function withColumn(v: unknown, item: string): string[] {
  const items = Array.isArray(v) ? v.map((x) => String(x).trim()) : []
  return (PARAM_BY_NAME.get('columns')?.choices ?? []).filter((c) => c === item || items.includes(c))
}

/// A run sent @p params wrote the extra column @p item (-columns; the
/// switch -<item> until 1.20).
export function sentColumn(params: Record<string, unknown> | null | undefined, item: string): boolean {
  const c = params?.['columns']
  return params?.[item] === true || (Array.isArray(c) ? c.includes(item) : typeof c === 'string' && c.split(/[\s,]+/).includes(item))
}

/// @p name is a file option and @p v a path, not one of the names it also
/// takes (PARAM_UI named: a shipped proteome for -recon_fasta).
export function isInputPath(name: string, v: unknown): boolean {
  return PARAM_BY_NAME.get(name)?.type === 'input-file' && !(uiOf(name).named ?? []).includes(String(v ?? '').trim())
}

/// The FASTA file @p values give as -recon_fasta (not a shipped proteome's
/// name), or ''.
export function reconFastaFile(values: Record<string, unknown>): string {
  const t = typeof values['recon_fasta'] === 'string' ? values['recon_fasta'].trim() : ''
  return SHIPPED_PROTEOMES.includes(t) ? '' : t
}

/// The value option a unit option belongs to (fragment_tolerance_unit ->
/// fragment_tolerance), or undefined.
export const valueOfUnit = (unit: string): string | undefined => Object.keys(PARAM_UI).find((n) => PARAM_UI[n].unit === unit)

const textOf = (values: Record<string, unknown>, name: string): string => {
  const v = String(values[name] ?? '').trim()
  return v === '' ? listText(PARAM_BY_NAME.get(name)?.default ?? '') : v
}

/// The report of @p report (glyco, species or census) is on in @p values:
/// an option that switches it on holds a path or auto (1.21 C1), or, in the
/// parameters of a run of 1.20 or older, its switch is on.
export function reportOn(values: Record<string, unknown> | null | undefined, report: 'glyco' | 'species' | 'census'): boolean {
  if (!values) return false
  return values[report] === true || REPORT_SWITCH[report].some((n) => listText(values[n]) !== '')
}

/// The value differs from what the CLI would use without it (its default):
/// numbers compare as numbers (10 is 10.0), an empty field is not sent.
function differsFromCli(name: string, value: unknown): boolean {
  const spec = PARAM_BY_NAME.get(name)
  if (!spec) return false
  const d = spec.default
  if (spec.type === 'bool') return (value === true) !== (d === 'true')
  const v = listText(value)
  const dt = listText(d)
  if (v === '' && spec.type !== 'string-list') return false
  if ((spec.type === 'int' || spec.type === 'double') && v !== '' && dt !== '' && Number.isFinite(Number(v)) && Number(v) === Number(dt)) return false
  return v !== dt
}

/// What a run sends of @p values (the rendered options only, so hidden ones
/// like -version never reach the command line):
/// - an option of ALWAYS_SENT, unless it is inert;
/// - any other option only when it differs from the CLI default and is
///   live. The CLI tests whether some options were given at all
///   (optionGiven_): an explicit default changes what it does
///   (-shortlist_specificity full turns the semi-specific Asp-N export of
///   -shortlist_protease auto off), so such a value goes whenever it
///   differs from the default. A value counts as set when it differs from
///   the manifest default or from @p base, the values the session started
///   from (the workflow's): a field left at the manifest default by both
///   is the CLI's to decide. The workflows send their -preset values this
///   way (tasks.ts), never -preset itself;
/// - a value and its unit as one: both when either differs from its
///   default (5 with Da is not 5 ppm), neither when the value is empty (a
///   lone unit would give the CLI's default value that unit).
/// An empty ALWAYS_SENT value without a unit still goes: it asks for the
/// CLI's default.
export function sentValues<T>(values: Record<string, T>, base?: Record<string, unknown>): Record<string, T> {
  const set = (name: string, v: unknown): boolean =>
    isChanged(name, v) || (!!base && name in base && listText(base[name]) !== listText(v))
  const out: Record<string, T> = {}
  for (const name of RENDERED) {
    if (UNIT_PARAMS.has(name)) continue
    const v = values[name]
    if (v !== undefined && (v as unknown) !== '' && inertBecause(name, values)) continue
    const unit = unitOf(name)
    if (unit && String(v ?? '').trim() === '') continue
    const own = set(name, v) && differsFromCli(name, v)
    if (!ALWAYS_SENT.has(name) && !own && !(unit && isChanged(unit, values[unit]))) continue
    if (v === undefined) continue
    out[name] = v
  }
  for (const unit of UNIT_PARAMS) {
    const of = valueOfUnit(unit)
    if (of && of in out && values[unit] !== undefined) out[unit] = values[unit]
  }
  return out
}

/// The dependencies of @p name (PARAM_UI `depends`), none for most.
export const dependsOf = (name: string): Dependency[] => uiOf(name).depends ?? []

/// "Set" for dependency purposes: a checked box, a non-zero number, a non-empty
/// path or list. This is the same test the tool applies -- every master here
/// treats its default (false / 0 / "") as off.
///
/// An empty field is not sent, so the CLI applies its own default: a cleared
/// `gaps` runs with gaps 1. It is therefore read as the manifest default.
export function isActive(name: string, values: Record<string, unknown>): boolean {
  const v = values[name]
  if (typeof v === 'boolean') return v
  let s = (Array.isArray(v) ? v.filter((x) => String(x).trim() !== '').join(',') : String(v ?? '')).trim()
  if (s === '') {
    const d = PARAM_BY_NAME.get(name)?.default ?? ''
    s = (Array.isArray(d) ? d.join(',') : d).trim()
  }
  if (s === '' || s === 'false') return false
  if (s === 'true') return true
  const n = Number(s)
  return Number.isNaN(n) ? true : n !== 0
}

/// The FIRST unmet dependency of @p name right now, or null if it is live:
/// naming one thing to fix beats listing two.
export function inertDependency(name: string, values: Record<string, unknown>): Dependency | null {
  for (const d of dependsOf(name)) {
    const set = masters(d).some((n) => masterSet(d, n, values))
    if (d.replaced ? set : !set) return d
  }
  return null
}

/// Master @p n of @p d is set: by its value where the dependency names one
/// (a choice: species_call decoy), else as isActive says. An empty choice
/// reads as its default, as the CLI does.
export function masterSet(d: Dependency, n: string, values: Record<string, unknown>): boolean {
  const w = d.when?.[n]
  if (!w) return isActive(n, values)
  const v = String(values[n] ?? '').trim() || listText(PARAM_BY_NAME.get(n)?.default ?? '')
  if (w.endsWith) return w.endsWith.some((e) => v.toLowerCase().endsWith(e))
  return w.is ? w.is.includes(v) : !(w.isNot ?? []).includes(v)
}

/// Why @p name is inert right now, or null if it is live.
export function inertBecause(name: string, values: Record<string, unknown>): string | null {
  return inertDependency(name, values)?.note ?? null
}

/// Masters named by a dependency, flattened.
export function masters(d: Dependency): string[] {
  return Array.isArray(d.on) ? d.on : [d.on]
}

/// A value and its unit are one control: the unit parameter is drawn inside
/// the value's field, not as a field of its own.
export const unitOf = (name: string): string | undefined => uiOf(name).unit
export const UNIT_PARAMS = new Set(Object.keys(PARAM_UI).flatMap((n) => (PARAM_UI[n].unit ? [PARAM_UI[n].unit!] : [])))

// Labels in words for options whose CLI name reads as a flag in title case
// (Census ids accept, Species min len). PARAM_UI `label` wins where it is set.
const LABEL_WORDS: Record<string, string> = {
  fasta_min_length: 'Shortest tag matched',
  entrapment_fasta: 'Entrapment database',
  subsample_seed: 'Random seed',
  acquisition_probe_spectra: 'Spectra read by the DIA check',
  check_header_charge: 'Charge check mode',
  check_header_out: 'Charge check report',
  // Units, as the parameter search lists them (M6 of the 1.16.5 UI test:
  // not "Search precursor unit").
  fragment_tolerance_unit: 'Fragment tolerance unit',
  search_precursor_unit: 'Precursor tolerance unit',
  delta_spectra_out: 'Spectra per mass shift',
  delta_counts_out: 'Mass-shift accounting',
  delta_loc_model: 'Localization evidence',
  delta_loc_min_evidence: 'Localization margin',
  delta_loc_null: 'Localization null shift',
  species_out: 'Species report',
  species_min_length: 'Shortest tag looked up',
  species_use_gapped: 'Count gapped tags',
  species_deconvolve: 'Subtract shared evidence',
  species_orientation: 'Tag orientation',
  species_call_params: 'Call settings file',
  taxonomy_nodes: 'Taxonomy tree (nodes.dmp)',
  taxonomy_names: 'Taxonomy names (names.dmp)',
  shortlist_out: 'Protein shortlist',
  fasta_out: 'Reduced FASTA',
  search_config_out: 'Search-engine configuration',
  shortlist_min_spectra: 'Minimum spectra per protein',
  shortlist_top: 'Proteins kept at most',
  shortlist_parsimony: 'Drop subsumed proteins',
  shortlist_specificity: 'Cleavage specificity',
  shortlist_gapped: 'Count gapped placements',
  shortlist_max_evalue: 'E-value cutoff for placements',
  shortlist_force: 'Write for non-tryptic runs',
  shortlist_decoy_affix: 'Decoy name markers',
  search_config_template: 'Comet template',
  search_decoy_prefix: 'Decoy prefix',
  search_isotope_errors: 'Precursor isotope errors',
  search_missed_cleavages: 'Missed cleavages in the search',
  search_nterm_acetyl: 'Protein N-terminal acetylation',
  search_precursor_tolerance: 'Precursor tolerance',
  census_out: 'Identifiability table',
  census_summary_out: 'Identifiability summary',
  census_sorted_out: 'Spectra ranked by identifiability',
  census_ids_accept: 'Accept hits',
  census_ids_exact: 'Exact spectrum match',
  qc_psm_calibration: 'PSM estimate: own calibration table',
  census_mirror_check: 'Mirror-read check',
  digest_out: 'Digest report',
  label_out: 'Label report',
  digest_models: 'Protease models file',
  digest_quality: 'Cleavage quality',
  alkylation_out: 'Alkylation report',
  alkylation_proteome: 'Alkylation proteome',
  glyco_out: 'Glycopeptide report',
  glyco_min_fraction: 'Minimum oxonium intensity',
  max_peaks: 'Peaks kept',
  peaks_per_window: 'Peaks per 100 Da',
  pick_profile: 'Centroid profile spectra',
  ion_series_hybrid: 'Hybrid spectra (EThcD)',
  unknown_charge: 'Precursors without a charge',
  charge_min: 'Lowest charge tried',
  charge_max: 'Highest charge tried',
  precursor_isotope_errors: 'Precursor isotope error'
}

/// The CLI name in words, for the label beside it: tag_length -> Tag length.
export function humanName(name: string): string {
  const s = name.replace(/_/g, ' ')
  return uiOf(name).label ?? LABEL_WORDS[name] ?? s.charAt(0).toUpperCase() + s.slice(1)
}

/// The one line under an Advanced field (doc/GUI-WORKFLOWS.md 3): the first
/// sentence of the plain help, without option names or version history (the
/// (?) popover keeps the full text).
export function hintText(name: string, fallback: string): string {
  const text = uiOf(name).help?.text ?? fallback
  // Sentences about removed or earlier versions go; so does "(as in 1.11)".
  const kept = text
    .split(/(?<=[.!?])\s+/)
    .filter((x) => !/\b(removed|was removed)\b.*\b1\.\d|\b1\.\d+(\.\d+)?\b.*\bremoved\b/i.test(x))
  let first = (kept[0] ?? text)
    .replace(/\s*\((?:[^()]*\b(?:as in|as before|before|since|from|until|of)\s+1\.\d+(?:\.\d+)?[^()]*)\)/g, '')
    .replace(/,?\s*as before 1\.\d+(\.\d+)?/g, '')
  // A flag or snake_case option name reads as its label.
  first = first.replace(/-?\b([a-z]+(?:_[a-z0-9]+)+)\b/g, (m, n: string) => (PARAM_BY_NAME.has(n) ? humanName(n).toLowerCase() : m))
  return first.trim()
}

/// The line under an Advanced field when no curated hint (BRIEF_HINT, a
/// workflow's own) is given: hintText up to its first clause break (a
/// colon, a semicolon, a bracket, ", because ..."), as a sentence, when that
/// fits one line. A break inside quotes is no break. A hint that does not
/// fit is not cut into a fragment: the field shows none, and the full text
/// stays the tooltip and the (?) popover's.
export const BRIEF_MAX = 70
export function briefHint(text: string): string {
  const t = text.trim()
  const quoted = (i: number): boolean => ((t.slice(0, i).match(/["“”]/g) ?? []).length % 2 === 1) || ((t.slice(0, i).match(/(^|\s)'/g) ?? []).length > (t.slice(0, i).match(/'(\s|[.,;:]|$)/g) ?? []).length)
  const re = /(?:[:;]\s|\s\(|,\s(?:because|so|and|but|which|while|as|for|or)\s|\s(?:—|–)\s)/g
  re.lastIndex = 20
  let s = t
  for (let m = re.exec(t); m; m = re.exec(t)) {
    if (quoted(m.index)) continue
    const cut = t.slice(0, m.index).replace(/[,\s]+$/, '')
    s = /[.!?]$/.test(cut) ? cut : `${cut}.`
    break
  }
  return s.length <= BRIEF_MAX ? s : ''
}

/// Curated one-line hints, the same in Settings and in Advanced (a
/// workflow's own hint, tasks.ts help, comes first in its Settings step and
/// in its Advanced groups alike).
export const BRIEF_HINT: Record<string, string> = {
  // Tagging
  tag_length: 'Residues in a seed tag, one length per line; 3 suits most runs.',
  extension: 'Residues read on past each end of a seed; 0 reads none.',
  extension_da_stop: 'On: extension in Da stops where the spectrum cannot tell.',
  extension_ppm_stop: 'On: extension in ppm stops where the spectrum cannot tell.',
  max_evalue: 'Keeps tags at or below this E-value; 0 keeps all.',
  max_tags: 'At most this many per spectrum; 0 sets no limit.',
  isobaric_tolerance: 'Lets a residue stand for a pair of the same mass (N for GG).',
  gaps: 'Lets a tag cross one missing peak.',
  gap_penalty: 'Ranks a gapped tag below an ungapped one of the same E-value.',
  fixed_modifications: 'Modifications every residue of that kind carries.',
  ion_series: 'The ions the spectra are read as: b/y, c/z, or by activation.',
  ion_series_hybrid: 'How EThcD and ETciD spectra are read under Ion series “auto”.',
  unknown_charge: 'How a precursor without a charge in the file is tagged.',
  subsample: 'Tags only a share or a number of the spectra, chosen at random.',
  threads: 'Processor threads a run uses; 0 uses half the logical cores.',
  // Tag columns and files
  columns: 'Adds series and terminus, ProForma or per-residue confidence.',
  keep_subsumed_tags: 'Also writes tags inside a longer tag at least as significant.',
  usi_collection: 'Adds each spectrum’s USI in this dataset (e.g. PXD000001).',
  out_spectra: 'Also writes the spectra that carry a reported tag.',
  // Sampling and checks
  acquisition_check: 'What happens to raw DIA input: refuse, warn or no check.',
  acquisition_probe_spectra: 'MS2 spectra the acquisition check reads.',
  check_header_charge: 'Checks the precursor charge the file gives.',
  check_header_out: 'One row per spectrum with the charge check’s verdict.',
  // Run QC
  qc_out: 'Spectra, resolution, charges, reporters and tag yield per run.',
  // Placement and mass shifts
  recon_out: 'Places each tag in the database’s peptides, one row each.',
  recon_missed_cleavages: 'Missed trypsin sites a database peptide may hold, up to 10.',
  recon_localize: 'Pins each leftover mass to one residue, by its fragment peaks.',
  recon_loc_detail: 'Adds each site’s lead, its tied sites and the peptide start.',
  recon_loc_neutral_loss: 'Counts phosphate-loss ions when placing a phosphorylation.',
  delta_loc_min_evidence: 'How much the best site must lead to count as localized.',
  delta_loc_null: 'Repeats the localization on shifted peaks, as a chance check.',
  // Species
  species_out: 'Which organisms the tags come from, from the bundled index.',
  species_call: 'Calls each taxon present, no call or not detected.',
  species_deconvolve: 'Removes evidence an organism gets only from a stronger one.',
  // Shortlist and search configuration
  shortlist_background: 'Proteins always added to the reduced FASTA (host, contaminants).',
  shortlist_parsimony: 'Drops proteins whose spectra a higher one already has.',
  shortlist_force: 'Writes the reduced FASTA even when the protease does not fit.',
  search_nterm_acetyl: 'Protein N-terminal acetylation as a variable modification.',
  // Identifiability
  census_out: 'One row per MS2 spectrum read, tagged or not, and a run summary.',
  census_ids_fdr: 'The q-value a hit needs for its spectrum to count as identified.',
  census_triage_evalue: 'An unidentified spectrum with a tag this good is marked.',
  // Alkylation and glycopeptides
  alkylation_proteome: 'Where the alkylation call is checked (auto: the run\'s database or none).',
  glyco_out: 'Flags spectra with oxonium ions (glycopeptide sugar fragments).',
  // Peaks, charges and complements
  peaks_per_window: 'Keeps this many of the strongest peaks per 100 Da.',
  charge_min: 'The lowest charge tried for a precursor without a charge.',
  charge_max: 'The highest charge tried for a precursor without a charge.',
  precursor_isotope_errors: 'Also tries precursor masses one or more isotopes lower.',
  complement_window: 'The complement window: in Da, by fragment tolerance, or auto.'
}

// The words a choice is shown as; the CLI token is what is sent.
const CHOICE_WORDS: Record<string, string> = {
  sage: 'Sage',
  comet: 'Comet',
  msfragger: 'MSFragger',
  'lys-c': 'Lys-C',
  'arg-c': 'Arg-C',
  'asp-n': 'Asp-N',
  'glu-c': 'Glu-C',
  'lys-n': 'Lys-N',
  assume2: 'Assume 2+',
  enumerate: 'Try each charge',
  by: 'b/y ions',
  cz: 'c/z ions',
  ax: 'a/x ions',
  both: 'Both',
  ppm: 'ppm',
  Da: 'Da',
  idXML: 'idXML',
  mzid: 'mzIdentML',
  mzTab: 'mzTab',
  tsv: 'TSV',
  human: 'Human',
  mouse: 'Mouse',
  yeast: 'Yeast',
  ecoli: 'E. coli',
  // -columns
  terminus: 'Series and terminus',
  proforma: 'ProForma',
  res_conf: 'Per-residue confidence'
}

/// A choice of @p name in words: Sage for sage, Lys-C for lys-c, Genus for
/// genus. Units and formats keep their spelling.
export function choiceText(name: string, choice: string): string {
  if (UNIT_PARAMS.has(name)) return choice
  // The choice that is not sent: the CLI decides (shortlist_specificity).
  if (choice === '') return 'Automatic'

  if (Object.prototype.hasOwnProperty.call(CHOICE_WORDS, choice)) return CHOICE_WORDS[choice]
  const s = choice.replace(/_/g, ' ')
  return s.charAt(0).toUpperCase() + s.slice(1)
}

const listText = (v: unknown): string =>
  (Array.isArray(v) ? v.map((x) => String(x).trim()).filter((x) => x !== '').join('\n') : String(v ?? '').trim())

/// The manifest default as the form shows it: off for a switch, "not set" for
/// an empty one.
export function defaultText(spec: ParamSpec): string {
  if (spec.type === 'bool') return spec.default === 'true' ? 'on' : 'off'
  const d = listText(spec.default).replace(/\n/g, ', ')
  if (d === '' && spec.choices?.includes('')) return 'automatic'
  return d === '' ? 'not set' : d
}

/// The value differs from the CLI default. An empty field is not sent, so the
/// CLI applies its default: it is unchanged.
export function isChanged(name: string, value: unknown): boolean {
  const spec = PARAM_BY_NAME.get(name)
  if (!spec) return false
  if (spec.type === 'bool') return (value === true) !== (spec.default === 'true')
  const v = listText(value)
  if (v === '' && spec.type !== 'string-list') return false
  return v !== listText(spec.default)
}

/// Deliberately not rendered (PARAM_UI `hidden`), in table order.
export const HIDDEN_PARAMS: string[] = Object.keys(PARAM_UI).filter((n) => PARAM_UI[n].hidden !== undefined)

/// Why @p name is not in the form, or undefined if it is.
export const hiddenReason = (name: string): string | undefined => uiOf(name).hidden

/// The parameters actually shown, and so the only ones a run may send. Hidden
/// entries are not merely invisible: several are not settable at all (`-version`
/// records the tool's version in the INI and the CLI rejects it as an option),
/// so submitting the whole manifest aborts the run.
export const RENDERED: string[] = SECTIONS.flatMap((s) => s.params)

/// Every parameter must have its PARAM_UI entry, placed in a section or
/// hidden. A new CLI option then shows up as a loud failure instead of
/// silently never appearing in the GUI -- the whole point of generating the
/// manifest from the tool.
export function unplacedParams(): string[] {
  const titles = new Set(SECTIONS.map((s) => s.title))
  return PARAMS.map((p) => p.name).filter((n) => {
    const ui = Object.prototype.hasOwnProperty.call(PARAM_UI, n) ? PARAM_UI[n] : undefined
    return !ui || (ui.hidden === undefined) === (ui.section === undefined) || (ui.section !== undefined && !titles.has(ui.section))
  })
}

/// An entry that names a parameter the tool does not have is the other half
/// of the same bug, and it fails silently: the field simply never renders (a
/// stale manifest is only visible from this direction). Masters and units
/// count too.
export function unknownParams(): string[] {
  return [
    ...Object.keys(PARAM_UI),
    ...Object.values(PARAM_UI).flatMap((u) => [...(u.depends ?? []).flatMap(masters), ...(u.unit ? [u.unit] : [])]),
    ...SECTIONS.flatMap((s) => s.params)
  ].filter((n, i, all) => !PARAM_BY_NAME.has(n) && all.indexOf(n) === i)
}

// ---------------------------------------------------------------------------
// Values the CLI would refuse.
//
// A number field is a text field: <input type=number> turns `0,02` into `002`
// under an English WebKit locale and sends '' for a half-typed `5e`, which the
// CLI then replaces by its default. So the text is checked here, the way the
// CLI parses it, and a value it would refuse is flagged instead of sent.

// A leading '+' is accepted, as the CLI accepts it (-max_peaks +400).
const INT = /^[+-]?\d+$/
// TOPP options are C++ ints.
const INT_LIMIT = 2147483647

function badNumber(type: string, s: string, min?: number, max?: number): string | null {
  if (type === 'int') {
    if (!INT.test(s)) return 'a whole number is required'
  } else if (s.includes(',') && DECIMAL.test(s.replace(',', '.'))) {
    // Rejected rather than converted: `1,500` may mean 1500.
    return 'use a decimal point, not a comma'
  } else if (!DECIMAL.test(s)) {
    return 'not a number'
  }
  const n = Number(s)
  if (!Number.isFinite(n)) return 'must be a finite number'
  if (type === 'int' && Math.abs(n) > INT_LIMIT) return 'too large'
  if (min !== undefined && n < min) return `must be at least ${min}`
  if (max !== undefined && n > max) return `must be at most ${max}`
  return null
}

/// Why the CLI would refuse @p value for @p spec, or null. An empty field is
/// always fine: it is not sent, and the CLI applies its default.
export function invalidBecause(spec: ParamSpec, value: unknown): string | null {
  if (spec.type === 'string-list') {
    const items = Array.isArray(value) ? value.map((x) => String(x).trim()) : []
    if (spec.choices?.length) {
      const bad = items.find((x) => x !== '' && !spec.choices!.includes(x))
      return bad ? `${bad}: not one of ${spec.choices.join(', ')}` : null
    }
    if (spec.itemType !== 'int' && spec.itemType !== 'double') return null
    for (const item of items) {
      if (item === '') continue
      // `7, 8` on one line is one argv item, which the CLI cannot convert.
      if (/[\s,;]/.test(item)) return 'one value per line'
      const bad = badNumber(spec.itemType, item, spec.min, spec.max)
      if (bad) return `${item}: ${bad}`
    }
    return null
  }
  const s = typeof value === 'boolean' ? '' : String(value ?? '').trim()
  if (s === '') return null
  if (spec.choices?.length && !spec.choices.includes(s)) return `not one of ${spec.choices.join(', ')}`
  const format = FORMATS[spec.name]
  if (format) return format(s)
  if (spec.type === 'int' || spec.type === 'double') {
    const positive = uiOf(spec.name).positive === true
    const bad = badNumber(spec.type, s, positive ? undefined : spec.min, spec.max)
    if (bad) return bad
    if (positive) {
      const n = Number(s)
      if (!(n > 0)) return 'must be greater than 0'
      if (spec.min !== undefined && n < spec.min) return `must be at least ${spec.min}`
    }
  }
  return null
}

// A number of at least 1e-9 as the CLI reads one (CliValues.h positive).
const POSITIVE = (s: string): boolean => /^[0-9.eE+-]{1,64}$/.test(s) && DECIMAL.test(s) && Number.isFinite(Number(s)) && Number(s) >= 1e-9

/// The string options whose value has a form of its own (CliValues.h): why
/// the CLI would refuse @p s, or null.
const FORMATS: Record<string, (s: string) => string | null> = {
  // The acquisition monitor's numbers (FASTag.cpp: "nonnegative -qc_dip_min_s and -qc_dip_trim_pct in [0,50)",
  // "finite nonnegative reference masses"): the manifest states no range for them.
  qc_ms1_ref: (s) => badNumber('double', s, 0),
  qc_ms2_ref: (s) => badNumber('double', s, 0),
  qc_dip_min_s: (s) => badNumber('double', s, 0),
  qc_dip_trim_pct: (s) => badNumber('double', s, 0) ?? (Number(s) >= 50 ? 'must be below 50' : null),
  // "" or 0 (all), a count up to 2147483647, or a share N% (N a plain decimal, 0 < N <= 100).
  subsample: (s) => {
    if (s.endsWith('%')) {
      const n = s.slice(0, -1)
      // The CLI moves the decimal point as text (CliValues.h percentToFraction) and reads that: so does this.
      const [ip, fp = ''] = n.split('.')
      const whole = ip.padStart(2, '0')
      const f = Number(`${whole.slice(0, -2)}.${whole.slice(-2)}${fp}`)
      return /^\d+(\.\d+)?$/.test(n) && n.length <= 40 && f > 0 && f <= 1 ? null : 'a share above 0 and at most 100 %'
    }
    return /^\+?\d{1,10}$/.test(s) && Number(s) <= 2147483647 ? null : 'a number of spectra (5000) or a share (10 %)'
  },
  // auto, auto:<x>Da, <x>Da or <k>fragment, each number above 0.
  complement_window: (s) => {
    const m = /^(?:auto:(.*)Da|(.*)Da|(.*)fragment)$/.exec(s)
    const n = m ? (m[1] ?? m[2] ?? m[3]) : undefined
    return s === 'auto' || (n !== undefined && POSITIVE(n)) ? null : 'auto, auto:<x>Da, <x>Da or <k>fragment, such as 0.02Da'
  }
}

/// Every rendered, live parameter whose value the CLI would refuse, with the
/// reason. An inert one is not sent, so it cannot fail the run. Run should stay
/// disabled while this is non-empty.
export function invalidParams(values: Record<string, unknown>): Record<string, string> {
  const out: Record<string, string> = {}
  for (const name of RENDERED) {
    const spec = PARAM_BY_NAME.get(name)
    if (!spec || inertBecause(name, values)) continue
    const bad = invalidBecause(spec, values[name])
    if (bad) out[name] = bad
  }
  return out
}

// ---------------------------------------------------------------------------
// Combinations the CLI refuses up front (FASTag.cpp, before reading any
// spectrum), each with rc 6. Every value here is valid on its own, so the
// field checks above cannot see them.

/// What a preflight check may need beyond the form: the k of the species
/// index, read from its header (taxdb_info), null while unknown.
export interface PreflightContext {
  taxdbK?: number | null
  /// The input file (its format: the CLI refuses some options on mzPeak).
  input?: string
  /// The inputs queued in a batch: checked as @p input is, each.
  inputs?: readonly string[]
}

export interface Conflict {
  /// The parameters involved, CLI names. The first is the one to change.
  params: string[]
  /// Why the CLI would refuse, phrased like the CLI's own message.
  note: string
  /// A required input not chosen yet, not a wrong value: shown in a
  /// neutral colour (a fresh form is no error).
  neutral?: true
  /// The one-click change that resolves it.
  fix?: { label: string; values: Record<string, ParamValue> }
  /// Another one, beside it.
  alt?: { label: string; values: Record<string, ParamValue> }
}

const int = (v: unknown): number | null => (INT.test(String(v ?? '').trim()) ? Number(String(v).trim()) : null)

/// The distinct seed lengths of a -tag_length value (a list, or one value
/// as an older record holds it), ascending.
export function lengthsOf(v: unknown): number[] {
  const list = Array.isArray(v) ? v : typeof v === 'string' || typeof v === 'number' ? String(v).split(/[\s,]+/) : []
  return [...new Set(list.map(int).filter((n): n is number => n !== null))].sort((a, b) => a - b)
}

/// The seed lengths the CLI tags at: the distinct -tag_length values (its
/// default when cleared); for a run of 1.20 or older, its -tag_lengths when
/// given.
function seedLengths(values: Record<string, unknown>): { lengths: number[]; option: string } {
  const old = lengthsOf(values['tag_lengths'])
  const lengths = old.length ? old : lengthsOf(values['tag_length'])
  return { lengths: lengths.length ? lengths : lengthsOf(PARAM_BY_NAME.get('tag_length')?.default), option: 'tag_length' }
}

/// The shortest seed the CLI tags at, or null when none is a whole number.
export function shortestSeed(values: Record<string, unknown>): number | null {
  const { lengths } = seedLengths(values)
  return lengths.length ? lengths[0] : null
}

/// The longest seed the CLI tags at, or null when none is a whole number.
export function longestSeed(values: Record<string, unknown>): number | null {
  const { lengths } = seedLengths(values)
  return lengths.length ? lengths[lengths.length - 1] : null
}

/// With species detection on: how far the longest tag reaches (longest seed
/// + 2 × extension) when that is short of the species index's k, else null.
/// FASTag.cpp: "-species_out: tag_length (3) + 2*extension (0) = 3 cannot reach the index k = 7".
export function speciesReach(
  values: Record<string, unknown>,
  taxdbK: number | null | undefined
): { reach: number; k: number; option: string; seed: number; ext: number } | null {
  if (!reportOn(values, 'species') || !taxdbK || taxdbK <= 0) return null
  const { lengths, option } = seedLengths(values)
  if (!lengths.length) return null
  const seed = lengths[lengths.length - 1]
  const ext = int(values['extension']) ?? int(PARAM_BY_NAME.get('extension')?.default) ?? 0
  const reach = seed + 2 * ext
  return reach >= taxdbK ? null : { reach, k: taxdbK, option, seed, ext }
}

/// The fragment tolerance in Da as the CLI checks it for isotope offsets
/// (PrecursorHypotheses.cpp: ppm at 1000 m/z).
function fragmentDa(values: Record<string, unknown>): number | null {
  const t = Number(textOf(values, 'fragment_tolerance'))
  if (!Number.isFinite(t)) return null
  return textOf(values, 'fragment_tolerance_unit') === 'ppm' ? t * 1000 * 1e-6 : t
}
const ISOTOPE_MAX_FRAGMENT_TOL_DA = 0.05
const isMzPeak = (input: string | undefined): boolean => /\.mzpeak[\\/]?$/i.test(String(input ?? '').trim())
/// The mzPeak files among the single input and a batch's queued inputs.
function mzPeakInputs(ctx: PreflightContext): string[] {
  return [...new Set([ctx.input, ...(ctx.inputs ?? [])].filter((p): p is string => isMzPeak(p)))]
}
/// "FASTag does not measure it on mzPeak input", naming a batch's files.
function notOnMzPeak(ctx: PreflightContext, files: string[]): string {
  if (!ctx.inputs?.length) return 'FASTag does not measure it on mzPeak input'
  const names = files.map((p) => p.replace(/[\\/]+$/, '').split(/[\\/]/).pop() ?? p)
  const shown = names.length > 3 ? `${names.slice(0, 3).join(', ')} and ${names.length - 3} more` : names.join(', ')
  return `FASTag does not measure it on mzPeak input (${shown} in this batch)`
}

export const CONFLICTS: ((values: Record<string, unknown>, ctx: PreflightContext) => Conflict | null)[] = [
  (values, { taxdbK }) => {
    const r = speciesReach(values, taxdbK)
    if (!r) return null
    const { reach, option, seed, ext } = r
    return {
      params: [option, 'extension', 'species_out'],
      note:
        `${option} (${seed}) + 2 × extension (${ext}) = ${reach} cannot reach the species index k = ${taxdbK}, ` +
        `so every tag would be too short to look up. Set ${option} to ${taxdbK} (or raise extension).`
    }
  },
  // "-entrapment_fasta calibrates q_db over one seed length; run each of -tag_length's lengths separately."
  (values) =>
    !inertBecause('entrapment_fasta', values) && isActive('entrapment_fasta', values) && seedLengths(values).lengths.length > 1
      ? { params: ['entrapment_fasta', 'tag_length'], note: 'entrapment_fasta estimates the false-match rate (q_db) for one tag length at a time; run each of tag_length\'s lengths separately.' }
      : null,
  // "-entrapment_fasta cannot be combined with -species_out".
  (values) =>
    !inertBecause('entrapment_fasta', values) && isActive('entrapment_fasta', values) && reportOn(values, 'species')
      ? {
          params: ['entrapment_fasta', 'species_out'],
          note: 'entrapment_fasta cannot be combined with the species report: entrapment matches would be counted as species evidence.'
        }
      : null,
  // "-recon_out needs a database: give -recon_fasta (a FASTA file or a
  // shipped proteome's name) or -fasta."
  (values) =>
    isActive('recon_out', values) && !isActive('recon_fasta', values) && !isActive('fasta', values)
      ? { params: ['recon_fasta', 'recon_out', 'fasta'], note: 'The placements need a protein database: choose one in Inputs.', neutral: true }
      : null,
  // "-shortlist_out needs a database: give -recon_fasta (or -fasta)"; a
  // shipped proteome's name is no FASTA file for the search engine.
  (values) =>
    ['shortlist_out', 'fasta_out', 'search_config_out'].some((n) => isActive(n, values)) && !reconFastaFile(values) && !isActive('fasta', values)
      ? { params: ['recon_fasta', 'shortlist_out', 'fasta'], note: 'The shortlist needs a protein database: choose one in Inputs.', neutral: true }
      : null,
  // "-census_ids_exact needs every spectrum read: it cannot be combined with subsampling."
  (values) =>
    !inertBecause('census_ids_exact', values) && isActive('census_ids_exact', values) && isActive('subsample', values)
      ? {
          params: ['subsample', 'census_ids_exact'],
          note: 'census_ids_exact needs every spectrum read: it cannot be combined with subsampling. Set Spectra to read to All, or turn exact matching off.'
        }
      : null,
  // "QC monitoring requires a full run".
  (values) =>
    !inertBecause('qc_monitor', values) && isActive('qc_monitor', values) && isActive('subsample', values)
      ? {
          params: ['subsample', 'qc_monitor'],
          note: 'The acquisition monitor needs every spectrum read: it cannot be combined with subsampling. Set Spectra to read to All, or turn the monitor off.',
          fix: { label: 'Turn the monitor off', values: { qc_monitor: false } }
        }
      : null,
  // "-search_config_template is a `comet -p` parameter file; it needs
  // -search_engine comet": no entry here, the template depends on Comet
  // (paramUi.ts), so a template left over from Comet is inert and not sent.
  // "-precursor_isotope_errors other than 0 needs a high-resolution fragment tolerance
  // (below 0.05 Da, or the ppm equivalent at 1000 m/z)".
  (values) => {
    const raw = values['precursor_isotope_errors']
    const list = (Array.isArray(raw) ? raw : String(raw ?? '').split(/[\s,]+/)).map((x) => String(x).trim()).filter(Boolean)
    if (!list.some((k) => Number(k) !== 0)) return null
    const da = fragmentDa(values)
    if (da === null || da < ISOTOPE_MAX_FRAGMENT_TOL_DA) return null
    return {
      params: ['precursor_isotope_errors', 'fragment_tolerance'],
      note: `Isotope offsets other than 0 need a high-resolution fragment tolerance, below 0.05 Da (50 ppm at 1000 m/z); this run's is ${Number(da.toPrecision(3))} Da. Set Isotope error to 0, or lower the fragment tolerance.`,
      fix: { label: 'Set Isotope error to 0', values: { precursor_isotope_errors: ['0'] } }
    }
  },
  // "-complement_window auto needs mzML or MGF input; FASTag does not
  // measure the window on mzPeak input." An empty window (auto at a Da
  // fragment tolerance) keeps the Da window on mzPeak.
  (values, ctx) => {
    const mz = mzPeakInputs(ctx)
    return mz.length && /^auto(:|$)/.test(textOf(values, 'complement_window'))
      ? {
          params: ['complement_window'],
          note: `Complement window auto needs mzML or MGF input: ${notOnMzPeak(ctx, mz)}. Give a window in Da or by fragment tolerance.`,
          fix: { label: 'Use 0.02 Da', values: { complement_window: '' } }
        }
      : null
  },
  // "-taxdb, -taxonomy_nodes and -taxonomy_names are one set: give all three, or none (to use the bundled taxonomy)."
  (values) => {
    if (!reportOn(values, 'species')) return null
    const set = ['taxdb', 'taxonomy_nodes', 'taxonomy_names']
    const missing = set.filter((n) => !isActive(n, values))
    return missing.length === 0 || missing.length === set.length
      ? null
      : {
          params: missing,
          note: 'taxdb, taxonomy_nodes and taxonomy_names are one set: give all three, or none to use the bundled taxonomy.'
        }
  }
]

/// Every combination in @p values the CLI would refuse before starting. Run
/// should stay disabled, with these notes beside it, while this is non-empty.
export function conflicts(values: Record<string, unknown>, ctx: PreflightContext = {}): Conflict[] {
  return CONFLICTS.map((c) => c(values, ctx)).filter((c): c is Conflict => c !== null)
}

/// The section a parameter is in.
export const SECTION_OF: Map<string, Section> = new Map(SECTIONS.flatMap((s) => s.params.map((n) => [n, s] as [string, Section])))
