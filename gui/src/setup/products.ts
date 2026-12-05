// The products of a run as Outputs & run (step 4) lists them (doc/GUI-WORKFLOWS.md
// 2.3): one checkbox per report or tags-table column, with the file name it
// gets beside the tags table. A checkbox is the only control of its report:
// it sets the path (auto for a report the CLI names itself), and whatever
// else that report needs (the wiring rules of 2.3). Pure: the card renders
// what these say.

import type { ParamValue } from '../ParamField'
import { isActive, longestSeed, PARAM_BY_NAME, reconFastaFile, shippedProteome } from '../paramLayout'
import { baseName } from '../digestReport'
import { outputKind, rebaseOutputs, stripExt } from '../app/paths'

type V = Record<string, ParamValue>

export interface Product {
  /// The option that names its file (or, for a column, its switch).
  param: string
  label: string
  /// What it holds, one line (the row's title).
  what: string
  /// A column of the tags table, not a file of its own.
  column?: true
  /// Checked, it is auto: the CLI puts it beside the tags table, named after
  /// it (1.21 C1; the switches -species, -glyco and -census until 1.20).
  auto?: true
  /// The options any of which turns it on (the census: its table or its
  /// summary); unchecked, all of them are cleared. Default: its own.
  by?: string[]
  /// Values set with it (census_sorted_out needs census_score).
  also?: V
  /// Products it is made from: checking it checks them, and they cannot be
  /// unchecked while it is on.
  needs?: string[]
  /// Needs the protein database.
  db?: true
  experimental?: true
  /// Written with another product and not on its own: its row follows that one.
  follows?: string
}

/// The options that turn the census on: its table or its summary.
const CENSUS = ['census_out', 'census_summary_out']

export const PRODUCTS: readonly Product[] = [
  { param: 'out', label: 'Tags table', what: 'Every tag with its spectrum, masses and E-value.' },
  { param: 'usi_collection', label: 'USI column', what: 'Each spectrum as a Universal Spectrum Identifier, with the data set\'s accession (a placeholder until it has one).', column: true },
  { param: 'out_spectra', label: 'Spectra with tags', what: 'The spectra that carry a reported tag, as mzML.' },
  { param: 'qc_out', label: 'QC report', what: 'MS/MS counts, resolution, charges, labels, tag yield and instrument.' },
  { param: 'recon_out', label: 'Tag placements', what: 'Each tag placed on the database, with the mass left at each end.', db: true },
  { param: 'delta_out', label: 'Mass-shift table', what: 'How often each mass shift occurs, with Unimod names and the mass shifts by residue (Mass shifts › By residue).', needs: ['recon_out'], db: true },
  { param: 'delta_spectra_out', label: 'Spectra per mass shift', what: 'The spectra behind each mass shift, with the site.', needs: ['delta_out'], db: true, experimental: true },
  { param: 'delta_counts_out', label: 'Mass-shift accounting', what: 'How many spectra reach each step of the survey.', needs: ['delta_out'], db: true, experimental: true },
  { param: 'massgap_out', label: 'Mass-gap report', what: 'Peaks of the mass gaps, explained as Unimod combinations.', needs: ['recon_out'], db: true },
  { param: 'recon_id_out', label: 'Placements as identifications', what: 'The placements as mzTab (shown under Mass shifts) for other tools: candidates, not FDR-controlled. Name the file .idXML or .mzid for those formats.', needs: ['recon_out'], db: true },
  { param: 'species_out', label: 'Species report', what: 'The taxa the tags point to, ranked.', auto: true },
  { param: 'shortlist_out', label: 'Protein shortlist', what: 'Proteins ranked by the spectra placed on them.', db: true },
  { param: 'fasta_out', label: 'Reduced FASTA', what: 'The shortlisted proteins plus your background proteins.', db: true },
  { param: 'search_config_out', label: 'Search-engine configuration', what: 'Settings for Sage, Comet or MSFragger with the reduced FASTA.', db: true },
  { param: 'census_out', label: 'Identifiability table', what: 'One row per MS/MS spectrum, tagged or not.', auto: true, by: CENSUS },
  { param: 'census_summary_out', label: 'Identifiability summary', what: 'The counts of the run, written with the table.', auto: true, by: CENSUS, follows: 'census_out' },
  // The CLI writes the ranking from the census rows: without the census it
  // ignores census_sorted_out, so the table is needed (and locked) with it.
  { param: 'census_sorted_out', label: 'Spectra ranked by identifiability', what: 'The table ordered by the identifiability score (experimental).', needs: ['census_out'], experimental: true, also: { census_score: true } },
  { param: 'digest_out', label: 'Digest report', what: 'Terminal residues and the protease they fit.' },
  { param: 'label_out', label: 'Label report', what: 'Isobaric and SILAC labels the tags carry.' },
  { param: 'alkylation_out', label: 'Alkylation report', what: 'The reagent that alkylated the cysteines, read off the tags (no database needed).' },
  { param: 'glyco_out', label: 'Glycopeptide report', what: 'Spectra with oxonium ions.', auto: true },
  { param: 'check_header_out', label: 'Precursor charge check', what: 'Each precursor charge of the file against the MS1 isotope spacing.', also: { check_header_charge: 'warn' }, experimental: true }
]

/// The tag length the shipped human and mouse proteomes need (alkylation
/// report); yeast and E. coli need one less.
export const ALKYLATION_TAG = 8

/// The accession the CLI takes until a data set has one (usi_collection):
/// checking USI column writes the column at once, never an empty option.
export const USI_PLACEHOLDER = 'USI000000'

/// The extension of a search-engine configuration: Sage reads JSON, Comet
/// and MSFragger a .params file.
export const searchConfigExt = (engine: unknown): string => (engine === 'comet' || engine === 'msfragger' ? 'params' : 'json')

/// After the engine changed to @p engine: an unedited default configuration
/// name (<stem>.search.json) gets the engine's extension; a name the user
/// chose stays.
export function renameSearchConfig(values: V, engine: unknown): V {
  const cur = text(values['search_config_out'])
  const m = /^(.*(?:^|[\\/.])search)\.(json|params)$/.exec(cur)
  if (!m) return values
  return { ...values, search_config_out: `${m[1]}.${searchConfigExt(engine)}` }
}

export const PRODUCT_OF: ReadonlyMap<string, Product> = new Map(PRODUCTS.map((p) => [p.param, p]))

/// The report an option writes or switches on, in words (species_out:
/// Species report); undefined for an option that is no product.
export function productLabel(name: string): string | undefined {
  return (PRODUCT_OF.get(name) ?? PRODUCTS.find((p) => p.also && name in p.also))?.label ?? OLD_PRODUCTS[name]
}

/// Reports of options 1.21 removed, named for a run of an older FASTag
/// (the switches of 1.20 by the report they wrote).
const OLD_PRODUCTS: Record<string, string> = {
  alkylation_tags_out: 'Alkylation from tags',
  species: 'Species report',
  glyco: 'Glycopeptide report',
  census: 'Identifiability table'
}

const text = (v: unknown): string => (Array.isArray(v) ? '' : typeof v === 'boolean' ? '' : String(v ?? '').trim())

/// The product is on in @p values.
export function isOn(p: Product, values: V): boolean {
  if (p.param === 'out') return true
  if (p.by) return p.by.some((n) => text(values[n]) !== '')
  if (p.column && PARAM_BY_NAME.get(p.param)?.type === 'bool') return values[p.param] === true
  return text(values[p.param]) !== ''
}

/// The checked products that need @p p, by label; empty when it is free.
export function neededBy(p: Product, values: V, among: readonly Product[] = PRODUCTS): string[] {
  return among.filter((q) => q.needs?.includes(p.param) && isOn(q, values)).map((q) => q.label)
}

/// The file name a product gets beside @p tagsOut ('' while there is none).
export function fileName(p: Product, values: V, tagsOut: string): string {
  if (p.column) return ''
  if (p.param === 'out') return tagsOut ? baseName(tagsOut) : ''
  const set = text(values[p.param])
  if (set && /[\\/]/.test(set)) return baseName(set)
  const stem = tagsOut ? baseName(tagsOut.endsWith('.tags.tsv') ? tagsOut.slice(0, -'.tags.tsv'.length) : stripExt(tagsOut)) : ''
  // A report the CLI derives from -out (auto, or a census path beside the
  // other): <out> with its extension replaced.
  if (p.auto && (set === 'auto' || !set)) return tagsOut ? `${baseName(stripExt(tagsOut))}.${outputKind(p.param)}.tsv` : ''
  const ext = set ? set.slice(stripExt(set).length) : `.${defaultExt(p.param, values['search_engine'])}`
  return stem ? `${stem}.${outputKind(p.param)}${ext || '.tsv'}` : ''
}

/// The default file of a product before it has a folder: its kind and
/// extension (qc.tsv), moved beside the tags table by rebaseOutputs.
function bareName(p: Product, engine?: unknown): string {
  return `${outputKind(p.param)}.${defaultExt(p.param, engine)}`
}

/// The extension the GUI gives a product it names itself. -recon_id_out is
/// mzTab, the form the Mass shifts tab reads (the CLI lists idXML first, but
/// a file the GUI chose must be one it can show); idXML and mzid stay a
/// choice of the user's, for other tools.
export function defaultExt(param: string, engine?: unknown): string {
  if (param === 'out_spectra') return 'mzML'
  if (param === 'search_config_out') return searchConfigExt(engine)
  if (param === 'recon_id_out') return 'mzTab'
  return PARAM_BY_NAME.get(param)?.formats?.[0] ?? 'tsv'
}

/// The shipped proteomes of -alkylation_proteome. auto is none of them: it
/// reads no proteome (the tags alone, or the run's -recon_fasta or -fasta).
const SHIPPED_PROTEOMES = new Set(['human', 'mouse', 'yeast', 'ecoli'])

/// The proteome the alkylation report is sent, lower case (its default
/// when cleared).
const proteomeOf = (values: V): string =>
  (text(values['alkylation_proteome']) || String(PARAM_BY_NAME.get('alkylation_proteome')?.default ?? 'auto')).toLowerCase()

/// The tag length the alkylation report's database needs (FASTag.cpp: the
/// placement index's minimum, -recon_min_length when it is above 0, else
/// derived from the database): 8 residues on the shipped human or mouse
/// proteome, 7 on yeast or E. coli. A FASTA of the user's
/// (an -alkylation_proteome file or -recon_fasta) is indexed with a minimum
/// that grows with its size: 8 for a human-sized one, the length used for
/// the note, never for a raise (alkylationShipped).
export function alkylationTarget(values: V): number {
  const min = Number(text(values['recon_min_length']))
  if (Number.isInteger(min) && min > 0) return min
  if (alkylationShipped(values)) {
    const prot = proteomeOf(values)
    if (prot === 'yeast' || prot === 'ecoli') return ALKYLATION_TAG - 1
  }
  return ALKYLATION_TAG
}

/// The alkylation report places its tags on a shipped proteome: no protein
/// database is given and -alkylation_proteome names one (not a FASTA, not
/// auto). Only then is its length known before the run (and only then does
/// the CLI give tags_too_short), so only then does the report raise Extension.
export function alkylationShipped(values: V): boolean {
  return !reconFastaFile(values) && SHIPPED_PROTEOMES.has(proteomeOf(values))
}

/// Whether another report places the run's tags on a database (placements,
/// shortlist, reduced FASTA, search configuration): the alkylation report
/// then reads those placements too, and needs no length of its own.
export function alkylationTagsPlaced(values: V): boolean {
  return ['recon_out', 'shortlist_out', 'fasta_out', 'search_config_out'].some((n) => isActive(n, values))
}

/// The alkylation report reads no database at all (FASTag.cpp alk_place
/// false): -alkylation_proteome auto, no Protein or Filter database and no
/// other report that places tags. Its call is then read off the tags.
export function alkylationTagOnly(values: V): boolean {
  const prot = proteomeOf(values)
  return (prot === '' || prot === 'auto') && !reconFastaFile(values) && !isActive('fasta', values) && !alkylationTagsPlaced(values)
}

/// The extension the alkylation report needs in @p values, whatever
/// Extension holds now; null when it needs none. The CLI places the
/// alkylation report's tags on its own database (the shipped proteome or
/// the FASTA of -alkylation_proteome, or -recon_fasta when given) only when
/// no other report places tags (placements, shortlist, reduced FASTA,
/// search configuration); those set the index up themselves. The extension
/// rises so that the longest seed plus both ends reach the tag length.
export function alkylationNeed(values: V): number | null {
  // auto with no database: the call is read off the tags, nothing places
  // (feedback 202dbcf4), so no length is needed.
  if (alkylationTagsPlaced(values) || alkylationTagOnly(values)) return null
  const target = alkylationTarget(values)
  const seed = longestSeed(values)
  if (seed == null) return null
  const need = Math.ceil((target - seed) / 2)
  return need > 0 ? need : null
}

/// The extension the alkylation report would need when Extension is short
/// of it, on any database; null when Extension reaches it.
export function alkylationShort(values: V): string | null {
  const need = alkylationNeed(values)
  const ext = Number(text(values['extension']) || PARAM_BY_NAME.get('extension')?.default || 0)
  return need != null && Number.isFinite(ext) && ext < need ? String(need) : null
}

/// The extension the alkylation report raises @p values to, when it must
/// rise; null when it need not (Extension already reaches it) or may not
/// (a FASTA of the user's: its length depends on its size, alkylationShort
/// says it in a note instead).
export function alkylationExtension(values: V): string | null {
  return alkylationShipped(values) ? alkylationShort(values) : null
}

/// Extension for the alkylation report, worked out again from the value
/// before any raise: while the report is on, raised to what the proteome
/// and the tag length need now (human to yeast lowers a raise of 3 to 2; a
/// lower tag length raises it further); put back once no raise is needed
/// (another report places the tags, a protein database is set, the report
/// is off). @p raised is the raise in force; an Extension edited since
/// (it no longer holds raised.to) is the user's, and the base of any new
/// raise.
export function alkylationRaise(
  values: V,
  raised: { from: ParamValue; to: ParamValue } | null
): { values: V; raised: { from: ParamValue; to: ParamValue } | null } {
  const kept = raised && text(values['extension']) === text(raised.to) ? raised : null
  const base: ParamValue = kept ? kept.from : (values['extension'] ?? '')
  const before: V = { ...values, extension: base }
  const alk = PRODUCT_OF.get('alkylation_out')
  const to = alk && isOn(alk, values) ? alkylationExtension(before) : null
  if (to) return { values: text(values['extension']) === to ? values : { ...values, extension: to }, raised: { from: base, to } }
  if (kept) return { values: text(values['extension']) === text(base) ? values : before, raised: null }
  return { values, raised: null }
}

/// What turning product @p p on or off does beyond itself: on, the
/// extension the alkylation report raises (@p raised remembers it); off,
/// the extension restored when it is still the raised one (not edited
/// since). Another product that places tags makes the raise unneeded, and
/// restores it too. Used by the toggle of Outputs & run.
export function toggleProduct(
  p: Product,
  on: boolean,
  values: V,
  tagsOut: string,
  raised: { from: ParamValue; to: ParamValue } | null
): { values: V; raised: { from: ParamValue; to: ParamValue } | null } {
  const next = setProduct(p, on, values, tagsOut)
  if (p.param !== 'alkylation_out') return alkylationRaise(next, raised)
  if (on) return { values: next, raised: next['extension'] !== values['extension'] ? { from: values['extension'] ?? '', to: next['extension'] } : null }
  if (raised && text(values['extension']) === text(raised.to)) next['extension'] = raised.from
  return { values: next, raised: null }
}

/// The values after checking (@p on) or unchecking product @p p: its path or
/// switch, what it needs, and, when it is turned off, nothing it needs
/// (a needed product stays as it was).
export function setProduct(p: Product, on: boolean, values: V, tagsOut: string): V {
  const next: V = { ...values }
  const turnOn = (q: Product): void => {
    for (const n of q.needs ?? []) {
      const need = PRODUCT_OF.get(n)
      if (need && !isOn(need, next)) turnOn(need)
    }
    // A value set with it fills an option still at its default only: the
    // charge check in mode both stays both (warn would drop the tagging
    // at the alternative charge).
    for (const [k, v] of Object.entries(q.also ?? {})) {
      const cur = text(next[k])
      const d = PARAM_BY_NAME.get(k)?.default
      if (typeof v === 'string' && cur !== '' && cur !== (typeof d === 'string' ? d : '')) continue
      next[k] = v
    }
    const raised = q.param === 'alkylation_out' ? alkylationExtension(next) : null
    if (raised) next['extension'] = raised
    // A report the CLI names: auto, unless an option that turns it on holds a path.
    if (q.auto) {
      const by = q.by ?? [q.param]
      if (!by.some((n) => text(next[n]) !== '')) next[by[0]] = 'auto'
    } else if (PARAM_BY_NAME.get(q.param)?.type === 'bool') next[q.param] = true
    else if (q.param === 'usi_collection' && !text(next[q.param])) next[q.param] = USI_PLACEHOLDER
    else if (!q.column && !text(next[q.param])) {
      const bare = bareName(q, next['search_engine'])
      next[q.param] = tagsOut ? rebaseOutputs({ [q.param]: bare }, tagsOut)[q.param] ?? bare : bare
    }
  }
  if (on) turnOn(p)
  else if (p.by) for (const n of p.by) next[n] = ''
  else if (PARAM_BY_NAME.get(p.param)?.type === 'bool') next[p.param] = false
  else next[p.param] = ''
  // Off, it takes back the values it set (database-5: census_score with the
  // ranking), unless a product still on sets them; a value changed since is
  // the user's.
  if (!on)
    for (const [k, v] of Object.entries(p.also ?? {})) {
      if (next[k] !== v) continue
      if (PRODUCTS.some((q) => q !== p && isOn(q, next) && q.also && k in q.also)) continue
      next[k] = defaultValue(k)
    }
  return next
}

/// The form's value of @p name at the CLI default (useSession initialValues).
function defaultValue(name: string): ParamValue {
  const spec = PARAM_BY_NAME.get(name)
  if (spec?.type === 'bool') return spec.default === 'true'
  if (spec?.type === 'string-list') return Array.isArray(spec.default) ? spec.default : []
  return String(spec?.default ?? '')
}

/// The products checked in @p values among @p params, excluding the tags table.
export function productsOn(params: readonly string[], values: V): Product[] {
  return params.map((n) => PRODUCT_OF.get(n)).filter((p): p is Product => !!p && p.param !== 'out' && !p.column && isOn(p, values))
}

/// The products a shipped proteome (-recon_fasta <name>) serves: the placements
/// and what is made from them. The shortlist, reduced FASTA and engine
/// configuration name their database to the engine: they need a FASTA file.
const PROTEOME_SERVES = new Set(['recon_out', 'delta_out', 'delta_spectra_out', 'delta_counts_out', 'massgap_out', 'recon_id_out'])

/// The database product @p p has one in @p values: a Protein or Filter
/// database, or for the placements a shipped proteome.
export function hasDatabase(p: Product, values: V): boolean {
  return reconFastaFile(values) !== '' || isActive('fasta', values) || (PROTEOME_SERVES.has(p.param) && shippedProteome(values) !== '')
}

/// A product is on and its report needs the protein database, which is not set.
export function missingDatabase(values: V): boolean {
  return PRODUCTS.some((p) => p.db && isOn(p, values) && !hasDatabase(p, values))
}

/// The products on in @p values that wait for a protein database (none is
/// chosen for them), by label.
export function waitingForDatabase(values: V): Product[] {
  return PRODUCTS.filter((p) => p.db && isOn(p, values) && !hasDatabase(p, values))
}

/// @p values with every product that has no database off: what a workflow
/// whose database reports wait for one (tasks.ts dbOptional) runs. The form
/// keeps them on, so choosing a database brings them back.
export function withoutDatabase(values: V): V {
  const off = waitingForDatabase(values)
  if (!off.length) return values
  const next: V = { ...values }
  for (const p of off) for (const n of p.by ?? [p.param]) next[n] = ''
  return next
}

/// The protein database of a workflow whose database reports wait for one
/// (tasks.ts dbOptional, Mass-shift survey), as one required choice of
/// three (1.16.5 UI test C1): a FASTA of the user's (Protein database, or
/// the Filter database standing in for it), a shipped proteome, or none
/// (the tags table only). null: not chosen yet, which holds the run.
export type DbChoice = 'fasta' | 'shipped' | 'none'

/// The choice @p values make, in the CLI's order (-recon_fasta, a FASTA
/// file or a shipped proteome's name, then -fasta); @p none: the user chose
/// None, which no value records.
/// @p filterOk: the user chose Your FASTA with a Filter database standing
/// in (review round 3: a Filter database carried over from another workflow
/// is no choice made here; it filters the tags too).
export function dbChoiceOf(values: V, none: boolean, filterOk = false): DbChoice | null {
  if (shippedProteome(values) !== '') return 'shipped'
  if (text(values['recon_fasta']) !== '') return 'fasta'
  if (text(values['fasta']) !== '') return filterOk ? 'fasta' : null
  return none ? 'none' : null
}

/// @p values with @p choice made: a shipped proteome is the Protein
/// database by its name (@p proteome, unless one is chosen); a FASTA clears
/// the name, None the Protein database. The Filter database is an input of
/// its own and stays.
export function withDbChoice(values: V, choice: DbChoice, proteome = 'human'): V {
  if (choice === 'shipped') return { ...values, recon_fasta: shippedProteome(values) || proteome }
  if (choice === 'fasta') return { ...values, recon_fasta: reconFastaFile(values) }
  return { ...values, recon_fasta: '' }
}

/// The refusal while the choice is open: Run waits for it.
export const DB_CHOICE_NOTE = 'Choose the protein database the mass shifts are measured against: your FASTA, a shipped proteome, or None (tags only).'
