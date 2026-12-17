// The inspector's checks (GUI-DESIGN 3 S1 "Pre-start checks", P2b): before a
// run from the CLI metadata probe (probe.ts) and the form, after a run from
// the reports and the log lines the CLI wrote. Every check states where its
// evidence comes from. Nothing here reads a spectra file, and nothing here
// makes a call the CLI did not make: an instrument is only proposed, and the
// user chooses.
//
// Levels: block (Run is disabled), flag (Run waits for "Run anyway" or the
// fix), warn (shown, Run unaffected), info.

import type { ParamValue } from '../ParamField'
import { humanName, inertBecause, isActive, PARAM_BY_NAME, reportOn, reconFastaFile, sentValues, shippedProteome, SHIPPED_PROTEOMES } from '../paramLayout'
import { value, type Report } from '../digestReport'
import { INSTRUMENTS, presetText } from '../setup/presets'
import { familyOf, instrumentFromReports, instrumentText, presetFor, type Family } from './instrument'
import { PROBE_FORMAT, type ProbeInstrument, type ProbeReport } from './probe'
import type { DataStatus, FastaStats, TaxonomyStatus } from '../types'
import { PRODUCT_OF } from '../setup/products'
import { TAXONOMY_ASSET } from '../releaseAssets'

export type Level = 'block' | 'flag' | 'warn' | 'info'

export interface CheckFix {
  label: string
  // An instrument preset to choose (setup/presets.ts id).
  instrument?: string
  // Parameters to set instead (the form's values).
  params?: Record<string, ParamValue>
  // Run again once the fix is applied (after a run).
  rerun?: boolean
}

export interface Check {
  id: string
  level: Level
  title: string
  detail: string
  // The Help entry (faq.tsx) that explains it.
  faq: string
  // Where the evidence comes from, in words: "the probe", "the digest
  // report", "FASTag's log", "the settings".
  source: string
  fix?: CheckFix
  // A command to copy (the DIAspeXtract call for raw DIA).
  command?: string[]
}

// The instrument the inspector proposes, and from what.
export interface Detected {
  family: Family
  text: string | null
  preset: string | null
  source: string
}

export interface PreStart {
  checks: Check[]
  detected: Detected | null
  // Why the file was not checked before the run; null when it was.
  notChecked: string | null
  // The probe is running.
  pending: boolean
}

const unitOf = (values: Record<string, ParamValue>): string =>
  String(values['fragment_tolerance_unit'] || PARAM_BY_NAME.get('fragment_tolerance_unit')?.default || 'ppm')
const tolOf = (values: Record<string, ParamValue>): string => {
  const t = String(values['fragment_tolerance'] || PARAM_BY_NAME.get('fragment_tolerance')?.default || '').trim()
  // "20.0" (the manifest's default) reads as 20.
  return t !== '' && Number.isFinite(Number(t)) ? String(Number(t)) : t
}
const pct = (n: number, of: number): string => `${Math.round((100 * n) / of)} %`
const IONTRAP = INSTRUMENTS.find((p) => p.id === 'iontrap-cid')!

/// <stem>.pseudo.mzML, the name FASTag's own refusal proposes
/// (Acquisition.cpp pseudoPath): the extension is cut only inside the name.
export function pseudoPath(input: string): string {
  const slash = Math.max(input.lastIndexOf('/'), input.lastIndexOf('\\'))
  const dot = input.lastIndexOf('.')
  return `${dot > slash ? input.slice(0, dot) : input}.pseudo.mzML`
}

/// The DIAspeXtract call for a raw-DIA input.
export const diaspextract = (input: string): string[] => ['DIAspeXtract', '-in', input, '-out', pseudoPath(input)]

// M11: the reason it was not checked, not only what happens instead.
export const NOT_CHECKED_NO_PROBE = 'This FASTag program cannot read a file before the run, so the instrument and the checks come from its reports afterwards.'

/// The release asset with the taxonomy k-mer index (versioned, see releaseAssets.ts).
export { TAXONOMY_ASSET }

/// The species report without its index (a fresh install: the index is a
/// separate release asset): FASTag would stop with exit 6, "-species_out: no
/// taxdb". Null when the index is there or not known yet.
export function noTaxdbCheck(values: Record<string, ParamValue>, taxonomy: TaxonomyStatus | null | undefined): Check | null {
  if (!reportOn(values, 'species') || !taxonomy || taxonomy.index) return null
  const explicit = String(values['taxdb'] ?? '').trim() !== ''
  const where = taxonomy.expected ? `at ${taxonomy.expected}` : 'beside FASTag (there is no taxonomy folder)'
  const how = explicit
    ? 'Point the taxonomy index field at an existing tax_k7.taxdb, or clear it to use the one beside FASTag.'
    : `Reinstall FASTag: its installers carry the index. Or download ${TAXONOMY_ASSET} from the FASTag release page, unpack it, and copy tax_k7.taxdb from its share-FASTag-taxonomy folder into ${
        taxonomy.dir ?? 'a folder of your choice'
      }${taxonomy.fromEnv ? ' (the folder FASTAG_TAXONOMY_DIR names)' : ''}${
        /^[A-Za-z]:\\Program Files/i.test(taxonomy.dir ?? '') ? ' (writing there needs an administrator)' : ''
      } and press Check again. Or keep it in a folder of your own, set the environment variable FASTAG_TAXONOMY_DIR to that folder and start FASTag again.`
  return {
    id: 'no-taxdb',
    level: 'block',
    title: 'The species report needs the taxonomy index',
    detail: `The species report needs the taxonomy k-mer index (tax_k7.ftz, packed, 219 MB, as the installers ship it, or tax_k7.taxdb, about 1.1 GB), and it is not found ${where}. FASTag would stop before tagging. ${how} Or run without the species report.`,
    faq: 'faq-species-reference',
    source: 'the settings and the installed files',
    fix: { label: 'Run without the species report', params: { species_out: '' } }
  }
}

/// A shipped data file a run needs (FASTag.cpp): the digest tables of the
/// mass-gap and digest reports and of the hand-off's protease check, and the
/// alkylation report's proteome and a shipped one named as -recon_fasta.
export interface DataNeed {
  // The output that needs it (its option).
  option: string
  // The file: a digest table, or <name>.fasta.gz.
  file: string
  // For a proteome: its name (human, mouse, yeast, ecoli).
  proteome?: string
}

// Alkylation proteome auto reads no proteome (the tags alone, or
// -recon_fasta / -fasta).
const SHIPPED_PROTEOME_NAMES = new Set(SHIPPED_PROTEOMES)
const HANDOFF = ['shortlist_out', 'fasta_out', 'search_config_out']

/// The shipped data @p values need, by the CLI's rules (FASTag.cpp, where
/// the digest data and the proteomes are read). An option that gives its own
/// file (-digest_models, a protein database for the
/// alkylation report) needs none, and nor does Alkylation proteome auto.
export function shippedDataNeeds(values: Record<string, ParamValue>): DataNeed[] {
  // As the run sends them (paramLayout sentValues): an inert option (the
  // mass-gap report without placements) is not sent, so it reads nothing.
  const on = (n: string): boolean => isActive(n, values) && !inertBecause(n, values)
  const text = (n: string): string => String(values[n] ?? PARAM_BY_NAME.get(n)?.default ?? '').trim()
  const needs: DataNeed[] = []
  if (on('massgap_out')) needs.push({ option: 'massgap_out', file: 'massgap_mods.tsv' })
  if (on('digest_out') && !on('digest_models')) needs.push({ option: 'digest_out', file: 'digest_models.tsv' })
  const handoff = HANDOFF.filter(on)
  // With -digest_out the hand-off uses that report's models (above).
  if (handoff.length && !on('digest_out')) needs.push({ option: handoff[0], file: 'digest_models.tsv' })
  // -recon_fasta <name> (feedback 422372a2; -recon_proteome until 1.20):
  // the placements read a shipped proteome when there is no hand-off (it
  // needs a FASTA file; the CLI then ignores the name). The alkylation
  // report's placement check reads the same file.
  const reconProt = shippedProteome(values)
  if (on('recon_out') && reconProt && !handoff.length) needs.push({ option: 'recon_fasta', file: `${reconProt}.fasta.gz`, proteome: reconProt })
  // The alkylation report reads a shipped proteome only when one is named
  // (auto, the default, reads none) and it places its tags on its own
  // database: no -recon_fasta, no placements, no hand-off.
  const prot = (text('alkylation_proteome') || 'auto').toLowerCase()
  if (on('alkylation_out') && !reconFastaFile(values) && !on('recon_out') && !handoff.length && SHIPPED_PROTEOME_NAMES.has(prot)) {
    needs.push({ option: 'alkylation_out', file: `${prot}.fasta.gz`, proteome: prot })
  }
  return needs
}

/// Whether @p data has what @p need asks for.
function hasData(need: DataNeed, data: DataStatus): boolean {
  if (need.proteome) return data.proteomes.includes(need.proteome)
  const f = data.files
  const has: Record<string, boolean> = {
    'digest_models.tsv': f.digestModels,
    'massgap_mods.tsv': f.massgapMods
  }
  return has[need.file] ?? false
}

const productText = (option: string): string => {
  const l = PRODUCT_OF.get(option)?.label ?? option
  return `the ${l.charAt(0).toLowerCase()}${l.slice(1)}`
}

/// Where the file was looked for, in words.
function lookedIn(need: DataNeed, data: DataStatus): string {
  if (need.proteome)
    return data.alkylationDir
      ? `It is not in ${data.alkylationDir}.`
      : data.digestDir
        ? `There is no alkylation folder beside FASTag's digest data in ${data.digestDir}.`
        : 'There is no alkylation folder beside the FASTag program.'
  if (data.fromEnv && !data.digestDir) return `FASTAG_DIGEST_DIR names ${data.searched[0] ?? 'a folder'}, which is not a folder.`
  if (data.digestDir) return `It is not in ${data.digestDir}${data.fromEnv ? ' (the folder FASTAG_DIGEST_DIR names)' : ''}.`
  return `It is not found next to the FASTag program (looked in ${data.searched.join(', ')}).`
}

/// The run needs FASTag's shipped data and it is not there (an engine from a
/// build tree or a copied binary, FASTAG_BIN): FASTag would stop with exit
/// 6 a moment after Run. One check per output that needs it; none while
/// @p data is not known.
export function missingDataChecks(values: Record<string, ParamValue>, data: DataStatus | null | undefined): Check[] {
  if (!data) return []
  const checks: Check[] = []
  const seen = new Set<string>()
  for (const need of shippedDataNeeds(values)) {
    if (seen.has(need.option) || hasData(need, data)) continue
    seen.add(need.option)
    const handoff = HANDOFF.includes(need.option)
    // A shipped proteome as -recon_fasta: the placements need it; without
    // it they are off (Mass-shift survey) or read -fasta.
    const recon = need.option === 'recon_fasta'
    const what = handoff ? 'the database reduction' : productText(recon ? 'recon_out' : need.option)
    const Cap = what.charAt(0).toUpperCase() + what.slice(1)
    const how = need.proteome
      ? `Give a protein database (FASTA) for the run, or use an installed FASTag (it has the proteomes in share/FASTag/alkylation), or set FASTAG_ALKYLATION_DIR to a folder that holds ${need.file} (data/alkylation in the FASTag sources) and start FASTag again.`
      : `Use an installed FASTag (cmake --install puts it in <prefix>/share/FASTag/digest), or set FASTAG_DIGEST_DIR to a folder that holds it (data/digest in the FASTag sources) and start FASTag again.`
    const without = handoff
      ? 'Or run without the protein shortlist, the reduced FASTA and the search-engine configuration.'
      : recon
        ? 'Or choose no shipped proteome: the placements then wait for a protein database.'
        : `Or run without ${what}.`
    checks.push({
      id: `no-shipped-data-${need.option}`,
      level: 'block',
      title: need.proteome
        ? `${Cap} ${recon ? 'need' : 'needs'} the shipped ${need.proteome} proteome (${need.file})`
        : `${Cap} needs FASTag's shipped data (${need.file})`,
      detail: `${lookedIn(need, data)} FASTag would stop before tagging. ${how} ${without}`,
      faq: 'faq-shipped-data',
      source: 'the settings and the installed files',
      fix: handoff ? undefined : recon ? { label: 'Use no shipped proteome', params: { recon_fasta: '' } } : { label: `Run without ${what}`, params: { [need.option]: '' } }
    })
  }
  return checks
}

// ---- The database tags are placed on (D. Tabb, 2026-12-16) ----

/// The floor -recon_min_length 0 derives from @p residues (FastaFilter.cpp
/// autoMinFilterLen, both orientations): ceil(ln(40 R) / ln 14.7), 1 to 25.
export function derivedFloor(residues: number): number {
  if (residues <= 0) return 1
  return Math.max(1, Math.min(25, Math.ceil(Math.log(40 * residues) / Math.log(14.7))))
}

/// The FASTA file a run with @p values places its tags on (FASTag.cpp:
/// -recon_fasta, else -fasta) for the mass shifts, when the app counts it:
/// not a shipped proteome or a .gz, and no hand-off (the shortlist says
/// what its decoys do itself). '' when there is none.
export function placementDb(values: Record<string, ParamValue>): string {
  const on = (n: string): boolean => isActive(n, values) && !inertBecause(n, values)
  if (!on('recon_out') || HANDOFF.some(on)) return ''
  const recon = String(values['recon_fasta'] ?? '').trim()
  if (SHIPPED_PROTEOMES.includes(recon)) return ''
  const db = recon || String(values['fasta'] ?? '').trim()
  return /\.(fasta|fa|faa)$/i.test(db) ? db : ''
}

/// The decoy affixes of @p values (-shortlist_decoy_affix, else its default).
export function decoyAffixes(values: Record<string, ParamValue>): string[] {
  const v = values['shortlist_decoy_affix']
  const list = Array.isArray(v) ? v.map(String) : String(v ?? '').split(/[\s,]+/)
  const given = list.map((a) => a.trim()).filter(Boolean)
  if (given.length) return given
  const d = PARAM_BY_NAME.get('shortlist_decoy_affix')?.default
  return Array.isArray(d) ? d.map(String) : []
}

/// Before a run that places tags on @p db (placementDb): its decoys are
/// placed like targets and raise the floor, and a large database raises it
/// above 8. Warnings, never a block; the CLI logs the same (1.24).
export function placementDbChecks(values: Record<string, ParamValue>, db: string, st: FastaStats): Check[] {
  const name = db.slice(Math.max(db.lastIndexOf('/'), db.lastIndexOf('\\')) + 1)
  const set = Number(String(values['recon_min_length'] ?? '0').trim()) || 0
  const floor = derivedFloor(st.residues)
  const out: Check[] = []
  if (st.decoys > 0) {
    const without = derivedFloor(st.residues - st.decoyResidues)
    const how = st.affix ? ` (${st.affix.startsWith('_') && !st.affix.endsWith('_') ? 'suffix' : 'prefix'} ${st.affix})` : ''
    out.push({
      id: 'recon-decoys',
      level: 'warn',
      title: 'Decoys in the database tags are placed on',
      detail:
        `${name} holds ${st.decoys.toLocaleString('en-US')} decoy ${st.decoys === 1 ? 'entry' : 'entries'}${how}: tags are placed on them as on targets, in the mass shifts and the reports built on the placements. ` +
        (floor === without
          ? `Derived from the database size, the shortest placed tag is ${floor} residues, with or without them`
          : `Derived from the database size, the shortest placed tag is ${floor} residues with the decoys and ${without} without them`) +
        (set > 0 ? `; this run places from ${set} (${humanName('recon_min_length')})` : '') +
        '. Give a target-only FASTA to place on targets alone.',
      faq: 'faq-placement-db',
      source: 'the database file'
    })
  }
  if (set === 0 && floor > 8) {
    out.push({
      id: 'recon-floor',
      level: 'warn',
      title: `A large database: tags place from ${floor} residues`,
      detail: `${name} holds ${st.residues.toLocaleString('en-US')} residues, so the shortest placed tag is derived as ${floor} residues (8 up to 54.5 million residues, 9 up to 801 million, 10 above): only tags of ${floor} or more residues place, and fewer spectra place than on a smaller database. ${humanName('recon_min_length')} sets the floor; a shorter one lets more tags place by chance.`,
      faq: 'faq-placement-db',
      source: 'the database file'
    })
  }
  return out
}

/// ETD/ECD spectra are read as b/y ions, so their tags are unreliable:
/// under the ion series by (the default), or
/// under auto on an input without activation metadata (MGF and mzPeak are
/// read as b/y). Under cz, or auto on mzML, the CLI reads them as c/z.
export function electronReadAsBy(ionSeries: unknown, input: string): boolean {
  const s = String(ionSeries ?? '').trim() || 'by'
  if (s === 'auto') return noActivationMeta(input)
  return s !== 'cz'
}

/// An input without activation per spectrum: MGF (also .mgf.gz) and mzPeak,
/// read as b/y under Ion series auto, and without -ion_series_hybrid (mzML only).
export const noActivationMeta = (input: string): boolean => /\.(mgf(\.gz)?|mzpeak)$/i.test(input.trim())

/// Hybrid-activated spectra (EThcD, ETciD) are read as b/y alone: under by,
/// under auto with Hybrid ion series by (the default) on mzML, and under
/// auto on MGF or mzPeak. Under cz, or auto with hybrid both on mzML, their
/// c/z ions are read too.
export function hybridReadAsByOnly(ionSeries: unknown, ionSeriesHybrid: unknown, input: string): boolean {
  const s = String(ionSeries ?? '').trim() || 'by'
  if (s === 'cz') return false
  if (s !== 'auto') return true
  if (noActivationMeta(input)) return true
  return (String(ionSeriesHybrid ?? '').trim() || 'by') !== 'both'
}

/// Which activated spectra a run of @p input with @p values reads wrongly,
/// from counts of electron- and hybrid-activated spectra.
function misread(values: Record<string, unknown>, input: string, electron: number, hybrid: number): { electron: boolean; hybrid: boolean } {
  return {
    electron: electron > 0 && electronReadAsBy(values['ion_series'], input),
    hybrid: hybrid > 0 && hybridReadAsByOnly(values['ion_series'], values['ion_series_hybrid'], input)
  }
}

/// The fix for ETD/ECD or hybrid spectra read as b/y alone. It sets the ion
/// settings only, never the tolerance. On mzML: Ion series auto (ETD/ECD
/// as c/z), with Hybrid ion series both when hybrid spectra are there
/// (the Orbitrap EThcD preset's reading). On MGF or mzPeak auto reads b/y,
/// so the fix is cz, which reads every spectrum as c/z.
function etdFix(input: string, hybrid: boolean): CheckFix {
  if (noActivationMeta(input)) return { label: 'Read every spectrum as c/z (Ion series “cz”)', params: { ion_series: 'cz' } }
  return hybrid
    ? { label: 'Read ETD as c/z, EThcD as both (Ion series “auto”, Hybrid ion series “both”)', params: { ion_series: 'auto', ion_series_hybrid: 'both' } }
    : { label: 'Read ETD/ECD spectra as c/z (Ion series “auto”)', params: { ion_series: 'auto' } }
}

/// What to change, by input format. MGF and mzPeak carry no activation per
/// spectrum: auto reads them as b/y, and cz reads the HCD spectra of a
/// mixed run as c/z too.
function etdAdvice(input: string, hybrid: boolean): string {
  if (noActivationMeta(input))
    return 'This format carries no activation per spectrum, so Ion series “auto” reads them as b/y too. Set Ion series to “cz” if the run is all electron-activated (“cz” reads every spectrum as c/z, collisional ones included), or convert the run to mzML and use “auto”.'
  return hybrid
    ? 'Choose the Orbitrap EThcD preset under Instrument, or set Ion series to “auto” and Hybrid ion series to “both” (Advanced, Charge and ions).'
    : 'Choose the Orbitrap ETD preset under Instrument, or set Ion series to “auto” or “cz” (Advanced, Charge and ions).'
}

/// A probe that ended with the exit code of a file a run cannot read
/// (useInspector whyFailed: "exit code 3: …"): 1 to 4 (TOPP's
/// INPUT_FILE_NOT_FOUND, _NOT_READABLE, _CORRUPT, _EMPTY) and 6 (a format
/// FASTag refuses: compressed, not a spectra file). Not 5
/// (CANNOT_WRITE_OUTPUT_FILE: the probe could not write its own stdout,
/// which says nothing of the file).
const UNREADABLE = /^exit code [1-46]\b/

/// A vendor input: a Thermo .raw file, a Bruker timsTOF .d folder or .d.zip.
export const isVendorInput = (p: string): boolean => /\.(raw|d|d\.zip)[\\/]?$/i.test(p.trim())

/// Why a vendor input was not checked before the run (Dave's report,
/// 2026-12-16: the .raw red flag "could not read this file" was false; the
/// run reads it).
export const NOT_CHECKED_VENDOR =
  'Not checked before the run: the input check does not read Thermo .raw / timsTOF files yet; the run reads them and the checks come from its reports afterwards.'

/// FASTag 1.16.6 to 1.23 refused a vendor input in the probe with exit 6
/// ("-probe_input does not read Thermo .raw files yet; tag the run directly
/// with -in ..."); 1.24 says "not_probed" instead. The same meaning.
const VENDOR_NOT_YET = /^exit code 6: -probe_input does not read (Thermo \.raw files|Bruker timsTOF runs)[^;]* yet\b/
/// A build that cannot read the vendor input at all: exit 6, "this build
/// cannot read ...". Built without the Thermo or Bruker reader, or (1.24,
/// Thermo::readerMissing) a Thermo reader whose managed files
/// (openms_thermo_bridge/managed) or .NET 8 runtime are not found, as in the
/// Linux AppImage. The probe and a run stop with the same message.
const CANNOT_READ_HERE = /^exit code 6: (?:[^:]*: )?this build cannot read\b/i
/// The 1.24 message of a Thermo reader without its managed files or runtime.
const THERMO_READER_MISSING = /\bmanaged files\b|\.NET 8\b/

/// The checks before a run of @p input with @p values. @p probe: the probe's
/// output, null when there is none (no -probe_input, or not run yet);
/// @p probeError: why the probe failed; @p taxonomy: where the taxonomy index
/// is (species.rs taxonomy_status), undefined while unknown; @p data: where
/// the shipped digest data and proteomes are (data.rs data_status),
/// undefined while unknown. @p values are those the run is sent
/// with (tasks.ts runValues), so the checks see the command launch runs.
export function preStartChecks(o: {
  input: string
  values: Record<string, ParamValue>
  supported: boolean
  probe: ProbeReport | null
  probeError?: string | null
  taxonomy?: TaxonomyStatus | null
  data?: DataStatus | null
}): PreStart {
  const { values, probe } = o
  const checks: Check[] = []
  const unit = unitOf(values)

  // From the settings and the install: needs no probe.
  const taxdb = noTaxdbCheck(values, o.taxonomy)
  if (taxdb) checks.push(taxdb)
  checks.push(...missingDataChecks(values, o.data))

  // From the settings alone: needs no probe.
  if (reportOn(values, 'species') && unit === 'Da') {
    checks.push({
      id: 'da-species',
      level: 'flag',
      title: 'Species detection with a tolerance in Da',
      detail: `The fragment tolerance is ${tolOf(values)} Da. Species calls are not validated on ion-trap or other Da-tolerance data and are often wrong there.`,
      faq: 'faq-inspector',
      source: 'the settings'
    })
  }

  // The species report counts b/y tags only (FASTag.cpp species_cz_excluded):
  // under Ion series cz every tag is c/z, so the report stays empty. Under
  // auto on mzML the ETD/ECD spectra are read as c/z and left out too (the
  // probe's counts say how many); on MGF and mzPeak auto stays b/y.
  const series = String(values['ion_series'] ?? '').trim()
  if (reportOn(values, 'species') && series === 'cz') {
    checks.push({
      id: 'cz-species',
      level: 'warn',
      title: 'Species detection with c/z ions',
      detail: 'Ion series “cz” reads every spectrum as c/z ions, and the species report counts b/y tags only: it will be empty. Use Ion series “auto” (ETD spectra as c/z, the others as b/y), or run species detection separately with b/y ions.',
      faq: 'faq-inspector',
      source: 'the settings'
    })
  } else if (reportOn(values, 'species') && series === 'auto' && !noActivationMeta(o.input) && probe?.status === 'ok' && probe.activation) {
    const a = probe.activation
    // Hybrid spectra keep their b/y tags (under Hybrid both as well).
    const cz = a.electron
    // Over 1% of the MS2, as the electron check and the CLI judge.
    if (a.of > 0 && cz * 100 > a.of) {
      const all = cz >= a.of - a.unknown
      checks.push({
        id: 'cz-species',
        level: 'warn',
        title: all ? 'Species detection with c/z ions' : 'Species detection leaves the ETD spectra out',
        detail: all
          ? `All ${a.of.toLocaleString('en-US')} MS2 spectra probed were activated by ETD or ECD. Ion series “auto” reads them as c/z ions, and the species report counts b/y tags only: it will be empty. Run species detection on a collisionally activated run instead.`
          : `${cz.toLocaleString('en-US')} of ${a.of.toLocaleString('en-US')} MS2 spectra probed were activated by ETD or ECD. Ion series “auto” reads them as c/z ions, and the species report counts b/y tags only, so it rests on the other ${pct(a.of - cz, a.of)}.`,
        faq: 'faq-inspector',
        source: 'the input check and the settings'
      })
    }
  }

  let notChecked: string | null = null
  if (!o.supported) notChecked = NOT_CHECKED_NO_PROBE
  else if (probe?.status === 'not_probed')
    // The run reads it; nothing holds Run (a vendor input, 1.24 contract).
    notChecked =
      isVendorInput(o.input) || !probe.notProbed
        ? NOT_CHECKED_VENDOR
        : `Not checked before the run: the input check did not read this file (${probe.notProbed}); the checks come from the run's reports afterwards.`
  else if (o.probeError && VENDOR_NOT_YET.test(o.probeError)) notChecked = NOT_CHECKED_VENDOR
  else if (o.probeError && CANNOT_READ_HERE.test(o.probeError)) {
    const why = o.probeError.replace(/^exit code \d+: /, '')
    checks.push({
      id: 'vendor-unreadable',
      level: 'flag',
      title: 'This FASTag cannot read this file',
      detail: THERMO_READER_MISSING.test(why)
        ? `The input check says: ${why.replace(/\.$/, '')}. A run with this FASTag stops with the same error. Every FASTag download but the Linux AppImage carries the Thermo reader's files and a .NET runtime, so reinstalling FASTag restores them. Otherwise convert the run to mzML first (for example with msconvert or ThermoRawFileParser).`
        : `The input check says: ${why.replace(/\.$/, '')}. A run with this FASTag stops with the same error. Convert the run to mzML first (for example with msconvert or ThermoRawFileParser), or use a FASTag download that reads it: every download but the Linux AppImage reads Thermo .raw, and every one reads timsTOF .d.`,
      faq: 'faq-input',
      source: 'the input check'
    })
    return { checks, detected: null, notChecked: null, pending: false }
  } else if (o.probeError && UNREADABLE.test(o.probeError)) {
    // The probe reads the file as a run does and exits as a run would (1 to
    // 4 and 6: not found, not readable, not a spectra file): a red flag, so Run
    // waits for the fix or Run anyway (A-4 of the 1.16.5 UI test; the issue
    // review: a probe failure the run would not hit must not stop it).
    checks.push({
      id: 'unreadable-input',
      level: 'flag',
      title: 'FASTag could not read this file',
      detail: `Reading the file before the run failed (${o.probeError}); a run would most likely stop with the same error. Check that the file exists, can be read and is a complete spectra file, then choose Check again, or Run anyway.`,
      faq: 'faq-inspector',
      source: 'the input check'
    })
    return { checks, detected: null, notChecked: null, pending: false }
  } else if (o.probeError) notChecked = `Not checked before the run: the input check failed (${o.probeError}).`
  else if (probe && probe.status === 'newer')
    notChecked = `Not checked before the run: the input check writes format ${probe.format}, newer than this app reads (${PROBE_FORMAT}).`
  else if (probe && probe.status !== 'ok') notChecked = 'Not checked before the run: the output of the input check is incomplete.'
  if (notChecked || !probe || probe.status !== 'ok') return { checks, detected: null, notChecked, pending: !notChecked }

  const sp = probe.spectra
  if (sp && sp.ms2 === 0) {
    checks.push({
      id: 'no-ms2',
      level: 'block',
      title: 'No MS2 spectra',
      detail: `The input check found ${sp.ms1 ?? 0} MS1 and no MS2 spectra. FASTag tags MS2 spectra only, so this run would write no tags.`,
      faq: 'faq-no-ms2',
      source: 'the input check'
    })
  }
  const acq = probe.acquisition
  // The probe judges under the default policy (refuse); the run uses the
  // form's DIA input setting: refuse blocks, warn tags with a warning, off
  // does not check.
  const policy = String(values['acquisition_check'] ?? '').trim() || String(PARAM_BY_NAME.get('acquisition_check')?.default ?? 'refuse')
  if (acq?.refuse && policy === 'warn') {
    checks.push({
      id: 'raw-dia',
      level: 'warn',
      title: 'Raw DIA: tagged with a warning',
      detail: `The acquisition check calls it ${acq.mode} (${acq.why}). DIA input is set to Warn, so FASTag tags it anyway, but its MS2 "precursors" are isolation windows that mix several peptides: the tags get wrong flanks and complements. Generate pseudo-DDA spectra with DIAspeXtract first (diaTracer also works for .d).`,
      faq: 'faq-raw-dia',
      source: 'the input check and the settings',
      command: diaspextract(probe.input ?? o.input)
    })
  } else if (acq?.refuse && policy === 'off') {
    checks.push({
      id: 'raw-dia',
      level: 'info',
      title: 'Raw DIA: not checked by the run',
      detail: `The input check calls it ${acq.mode} (${acq.why}). DIA input is set to Off, so the run does not check the acquisition and tags the isolation windows as precursors.`,
      faq: 'faq-raw-dia',
      source: 'the input check and the settings'
    })
  } else if (acq?.refuse) {
    checks.push({
      id: 'raw-dia',
      level: 'block',
      title: 'Raw DIA: FASTag will not tag this file',
      detail: `The acquisition check calls it ${acq.mode} (${acq.why}). Its MS2 "precursors" are isolation windows that mix several peptides. Generate pseudo-DDA spectra with DIAspeXtract first (diaTracer also works for .d), then run FASTag on that file.`,
      faq: 'faq-raw-dia',
      source: 'the input check',
      command: diaspextract(probe.input ?? o.input)
    })
  } else if (acq?.warn && policy !== 'off') {
    checks.push({
      id: 'dia-like',
      level: 'warn',
      title: `Acquisition: ${acq.mode}`,
      detail: `${acq.why}. If this is raw DIA, its tags have wrong flanks and complements; generate pseudo-DDA spectra with DIAspeXtract first.`,
      faq: 'faq-raw-dia',
      source: 'the input check'
    })
  }

  const facts: Partial<ProbeInstrument> = probe.instrument ?? {}
  const family = familyOf(facts)
  const preset = presetFor(family)
  const detected: Detected = { family, text: instrumentText(facts), preset, source: 'the input check' }
  // The MS2's filter strings say ITMS and -uniform_tolerance is off (the
  // CLI default): the run tags those spectra at -fragment_tolerance_itms
  // whatever the fragment tolerance (RunQC::factsOf reads the same filter
  // strings), so the tags are fine and nothing holds Run; only the reports
  // (placement, mass shifts) use the ppm tolerance. A warning, as 1.16.3
  // gave these files (test/fixtures/Ecoli_MS2_small.mzML).
  const settingOf = (n: string): string => {
    const v = String(values[n] ?? '').trim()
    return v === '' ? String(PARAM_BY_NAME.get(n)?.default ?? '') : v
  }
  const byFilter = (facts.ms2FilterItms ?? 0) > (facts.ms2FilterFtms ?? 0)
  const taggedByAnalyzer = byFilter && values['uniform_tolerance'] !== true
  if (family === 'ion-trap' && unit === 'ppm' && taggedByAnalyzer) {
    const itmsTol = settingOf('fragment_tolerance_itms') || '0.5'
    checks.push({
      id: 'iontrap-ppm-tagged',
      level: 'warn',
      title: `Ion-trap MS2 with a ${tolOf(values)} ppm tolerance: tagged at ${itmsTol} Da`,
      detail: `The filter strings of ${facts.ms2FilterItms} probed MS2 of ${instrumentText(facts) ?? 'this instrument'} say ITMS (read in the ion trap). One tolerance for every analyser is off (the default), so FASTag tags them at ${itmsTol} Da; the placement and mass-shift reports use the ${tolOf(values)} ppm fragment tolerance. ${presetText(IONTRAP)} is the preset for them.`,
      faq: 'faq-tolerance-warning',
      source: 'the input check',
      fix: { label: `Use ${presetText(IONTRAP)}`, instrument: IONTRAP.id }
    })
  } else if (family === 'ion-trap' && unit === 'ppm') {
    checks.push({
      id: 'iontrap-ppm',
      level: 'flag',
      title: `Ion-trap MS2 with a ${tolOf(values)} ppm tolerance`,
      detail: `The input check says the MS2 of ${instrumentText(facts) ?? 'this instrument'} are read in the ion trap${
        facts.ms2FilterItms ? ` (the filter strings of ${facts.ms2FilterItms} probed MS2 say ITMS)` : ''
      }. A ppm tolerance finds almost no tags on ion-trap spectra; ${presetText(IONTRAP)} is the preset for them.`,
      faq: 'faq-tolerance-warning',
      source: 'the input check',
      fix: { label: `Use ${presetText(IONTRAP)}`, instrument: IONTRAP.id }
    })
  } else if (family === 'hybrid-ion-trap' && unit === 'ppm') {
    // A hybrid whose metadata do not say where the MS2 were read (no
    // configuration per MS2, or none at all): nothing is "detected", and the
    // ppm tolerance is only questioned. FASTag's run checks the peak spacing
    // and says after the run whether the MS2 look like ion trap.
    const runDefault = facts.ms2AnalyzerFrom === 'run_default' && !!facts.ms2Analyzer
    checks.push({
      id: 'hybrid-ppm',
      level: 'warn',
      title: 'The MS2 may be read in the ion trap',
      detail: `${instrumentText(facts) ?? 'This instrument'} can read its MS2 in the ion trap or in the high-resolution analyser, and the file's metadata do not say which${
        runDefault ? ` (the run's only instrument configuration names the ${facts.ms2Analyzer}, but no MS2 spectrum references it)` : ''
      }. If they are ion-trap MS2, a ${tolOf(values)} ppm tolerance finds almost no tags; ${presetText(IONTRAP)} is the preset for them. The run checks the peak spacing and says so after it.`,
      faq: 'faq-tolerance-warning',
      source: 'the input check',
      fix: { label: `Use ${presetText(IONTRAP)}`, instrument: IONTRAP.id }
    })
  }
  // FASTag centroids profile MS2 of mzPeak input itself (-pick_profile's
  // default, legacy, as 1.11 did): only mzML and MGF input are flagged.
  const fmt = (probe.fileFormat ?? '').toLowerCase()
  if (fmt !== 'mzpeak' && sp && sp.profile != null && sp.probed && sp.profile * 2 > sp.probed) {
    checks.push({
      id: 'profile',
      level: 'flag',
      title: 'Profile MS2 spectra',
      detail: `${pct(sp.profile, sp.probed)} of the ${sp.probed.toLocaleString('en-US')} MS2 spectra probed are profile data. They give fewer tags than centroided spectra. ${
        fmt === 'mgf'
          ? 'Centroid them first, or convert the run to mzML or mzPeak.'
          : 'FASTag does not centroid profile mzML: centroid them first (e.g. msconvert with the vendor peakPicking filter), or convert the run to mzPeak, which FASTag centroids on read.'
      }`,
      faq: 'faq-no-tags',
      source: 'the input check'
    })
  }
  // A warning, not a red flag (a deviation from GUI-DESIGN S1, which lists
  // the stale index as one): FASTag scans the file instead, in seconds, and
  // the results are the same.
  if (probe.index && (probe.index.state === 'stale' || probe.index.state === 'absent')) {
    checks.push({
      id: 'stale-index',
      level: 'warn',
      title: probe.index.state === 'stale' ? 'The mzML index does not match the file' : 'The mzML file has no index',
      // A-3 of the 1.16.5 UI test: a stale index is also what a damaged
      // file shows, and the run then stops; no promise about the results.
      detail:
        probe.index.state === 'stale'
          ? 'The file was changed after it was indexed, or it is damaged. FASTag finds the spectra by reading the whole file once more; if a spectrum cannot be read, the run stops with an error. Re-indexing an intact file (for example with OpenMS FileConverter) skips that pass.'
          : 'FASTag finds the spectra by reading the whole file once more, which takes a little longer. Indexing the file (for example with OpenMS FileConverter) skips that pass.',
      faq: 'faq-stale-index',
      source: 'the input check'
    })
  }
  // Electron (ETD, ECD) and hybrid (EThcD, ETciD) spectra are judged
  // apart: Ion series auto reads the first as c/z on mzML, the second only
  // with Hybrid ion series both. Over 1% of the MS2, as the CLI warns.
  const act = probe.activation
  const wrong = act && act.of > 0 ? misread(values, o.input, act.electron, act.hybrid) : null
  const n = act && wrong ? (wrong.electron ? act.electron : 0) + (wrong.hybrid ? act.hybrid : 0) : 0
  if (act && wrong && n * 100 > act.of) {
    const what = wrong.electron && wrong.hybrid ? 'ETD, ECD or a hybrid method (EThcD, ETciD)' : wrong.electron ? 'ETD or ECD' : 'a hybrid method (EThcD, ETciD)'
    const how =
      series === 'auto'
        ? noActivationMeta(o.input)
          ? 'This file carries no activation per spectrum, so Ion series “auto” reads them as b/y ions'
          : 'With Ion series “auto” and Hybrid ion series “by”, FASTag reads the hybrid spectra as b/y ions only'
        : 'With Ion series “by”, FASTag reads them as b/y ions'
    checks.push({
      id: 'electron',
      level: 'warn',
      title: wrong.electron ? 'Electron activation' : 'Hybrid activation',
      detail: `${n.toLocaleString('en-US')} of ${act.of.toLocaleString('en-US')} MS2 spectra probed were activated by ${what}. ${how}, and their tags are unreliable. ${etdAdvice(o.input, wrong.hybrid)}`,
      faq: 'faq-inspector',
      source: 'the input check',
      fix: etdFix(o.input, wrong.hybrid)
    })
  }
  const fa = probe.fasta
  if (fa && fa.decoys === 0 && (fa.proteins ?? 0) > 0) {
    checks.push({
      id: 'fasta-decoys',
      level: 'warn',
      title: 'The FASTA has no decoys',
      detail: `${(fa.proteins ?? 0).toLocaleString('en-US')} proteins and no decoy entries. A search with these settings needs a target-decoy database, or an engine that adds the decoys.`,
      faq: 'faq-inspector',
      source: 'the input check'
    })
  }
  return { checks, detected, notChecked: null, pending: false }
}

// The log lines of a run the inspector keeps (useRun): FASTag's own words
// on the acquisition, the tolerance, the activation and the index.
export const NOTE_LINE =
  /^(Acquisition check: |FASTAG_REFUSED |No two peaks anywhere in this file|Electron activation: |Hybrid activation: |Collisional activation: |Ion series: \d+ electron-activated MS2 spectra were tagged as b\/y)|' is raw DIA[: ]|has no index, or one that no longer matches| is only read (for|with) [^;]+; it is ignored here\.$/

/// The CLI's warning for an option the run gave but did not read (FASTag.cpp
/// IgnoredOption table): shown after the run, not only in the log (1.21,
/// cli-review PROPOSAL 7).
export const IGNORED_LINE = / is only read (for|with) [^;]+; it is ignored here\.$/

/// The CLI's activation warnings under Ion series auto and cz (IonSeries.h
/// hybridAutoWarning, autoNoColumnWarning, collisionalCzWarning).
export const HYBRID_AUTO_LINE = /^Hybrid activation: (\d+) of (\d+) MS2 spectra/
export const AUTO_NO_COLUMN_LINE = /^Ion series: (\d+) electron-activated MS2 spectra were tagged as b\/y/
export const COLLISIONAL_CZ_LINE = /^Collisional activation: (\d+) of (\d+) MS2 spectra/

/// The fix for collisional spectra read as c/z under Ion series cz: auto on
/// mzML (each spectrum by its activation), by on MGF or mzPeak.
export function collisionalCzFix(input: string): CheckFix {
  return noActivationMeta(input)
    ? { label: 'Read every spectrum as b/y (Ion series “by”)', params: { ion_series: 'by' } }
    : { label: 'Read each spectrum by its activation (Ion series “auto”)', params: { ion_series: 'auto' } }
}

const LOWRES = /^No two peaks anywhere in this file are closer than ([\d.]+) Th/

/// The checks after a run, from its reports (the digest report's meta and
/// run rows) and the CLI lines it kept (NOTE_LINE). @p species: the form
/// asks for the species report; a re-run in Da then leaves it out, as
/// species calls are not validated with a tolerance in Da (the da-species
/// check would hold that re-run otherwise).
/// @p ionSeries and @p input: the run's (electronReadAsBy); left out, the
/// default b/y reading.
export function postRunChecks(o: {
  reports: Report[]
  notes: string[]
  species?: boolean
  ionSeries?: unknown
  ionSeriesHybrid?: unknown
  input?: string
  /// The MS2 spectra the run tagged (its summary line), when known: Ion
  /// series cz is offered as a re-run only for a run all electron-activated.
  ms2?: number | null
}): { checks: Check[]; detected: Detected | null } {
  const checks: Check[] = []
  const inst = instrumentFromReports(o.reports)
  const runReport = o.reports.find((r) => value(r, 'run', 'fragment_tolerance_unit'))
  const unit = runReport ? value(runReport, 'run', 'fragment_tolerance_unit') : undefined
  const tol = runReport ? value(runReport, 'run', 'fragment_tolerance') : undefined
  const lowres = o.notes.map((l) => LOWRES.exec(l)).find((m) => m)
  const detected: Detected | null = inst
    ? { family: inst.family, text: inst.text, preset: presetFor(inst.family), source: 'the digest report' }
    : null
  const iontrapish = inst?.family === 'ion-trap' || (!!lowres && (inst == null || inst.family === 'hybrid-ion-trap' || inst.family === 'unknown'))
  // Without a report (a plain tags run) the log note alone counts: FASTag
  // writes it only when the tolerance is far narrower than the tightest
  // peak spacing in the file.
  if ((unit === 'ppm' && iontrapish) || (!runReport && !!lowres)) {
    const why: string[] = []
    if (inst) {
      why.push(
        inst.family === 'ion-trap'
          ? `The digest report names the instrument ${inst.text}, an ion trap.`
          : `The digest report names the instrument ${inst.text}, which can read its MS2 in the ion trap.`
      )
    }
    if (lowres) why.push(`FASTag's log says no two peaks in the file are closer than ${Number(lowres[1]).toFixed(3)} Th, as on low-resolution (ion-trap) MS2.`)
    checks.push({
      id: 'iontrap-ppm',
      level: 'flag',
      title: unit === 'ppm' ? `This run used ${tol ?? ''} ppm; the MS2 look like ion trap` : 'The fragment tolerance is too narrow; the MS2 look like ion trap',
      detail: `${why.join(' ')} A ppm tolerance finds almost no tags on ion-trap spectra; ${presetText(IONTRAP)} is the preset for them.${
        o.species ? ' Species calls are not validated with a tolerance in Da, so the re-run leaves the species report out.' : ''
      }`,
      faq: 'faq-tolerance-warning',
      source: [inst ? 'the digest report' : null, lowres ? "FASTag's log" : null].filter(Boolean).join(' and '),
      fix: o.species
        ? {
            label: `Re-run with ${IONTRAP.tolerance} ${IONTRAP.unit}, without species`,
            instrument: IONTRAP.id,
            params: { species_out: '' },
            rerun: true
          }
        : { label: `Re-run with ${IONTRAP.tolerance} ${IONTRAP.unit}`, instrument: IONTRAP.id, rerun: true }
    })
    if (detected && !detected.preset && lowres) detected.preset = IONTRAP.id
  }
  const ignored = o.notes.filter((l) => IGNORED_LINE.test(l))
  if (ignored.length)
    checks.push({
      id: 'ignored-options',
      level: 'warn',
      title: ignored.length === 1 ? 'A setting had no effect' : `${ignored.length} settings had no effect`,
      detail: `FASTag did not read ${ignored.length === 1 ? 'it' : 'them'}: ${ignored.map((l) => l.replace(/^Warning: /, '')).join(' ')}`,
      faq: 'faq-inspector',
      source: "FASTag's log"
    })
  const electron = o.notes.find((l) => l.startsWith('Electron activation: '))
  // The line names the counts per class (IonSeries.h byModeWarning):
  // electron and hybrid spectra are judged apart, as before the run.
  const per = electron ? /(\d+) collisional, (\d+) electron, (\d+) hybrid/.exec(electron) : null
  const input = o.input ?? ''
  const wrong = per
    ? misread({ ion_series: o.ionSeries, ion_series_hybrid: o.ionSeriesHybrid }, input, Number(per[2]), Number(per[3]))
    : { electron: electronReadAsBy(o.ionSeries, input), hybrid: false }
  if (electron && (wrong.electron || wrong.hybrid)) {
    const m = /^Electron activation: (\d+) of (\d+) MS2 spectra/.exec(electron)
    checks.push({
      id: 'electron',
      level: 'warn',
      title: 'Electron activation',
      detail: m
        ? `${Number(m[1]).toLocaleString('en-US')} of ${Number(m[2]).toLocaleString('en-US')} tagged MS2 spectra were activated by ETD, ECD or a hybrid method and read as b/y ions, so their tags and flanks are unreliable. ${etdAdvice(input, wrong.hybrid)}`
        : electron,
      faq: 'faq-inspector',
      source: "FASTag's log",
      fix: { ...etdFix(input, wrong.hybrid), rerun: true }
    })
  }
  // Under Ion series auto and cz the CLI warns in lines of its own.
  const find = (re: RegExp): RegExpExecArray | null => o.notes.map((l) => re.exec(l)).find((m) => m) ?? null
  const of = (a: string, b: string): string => `${Number(a).toLocaleString('en-US')} of ${Number(b).toLocaleString('en-US')}`
  const hyb = find(HYBRID_AUTO_LINE)
  if (hyb)
    checks.push({
      id: 'hybrid-auto',
      level: 'warn',
      title: 'Hybrid activation',
      detail: `${of(hyb[1], hyb[2])} MS2 spectra were activated by a hybrid method (EThcD, ETciD) and tagged as b/y ions only: under Ion series “auto” their c/z ions were not read. ${etdAdvice(input, true)}`,
      faq: 'faq-inspector',
      source: "FASTag's log",
      fix: { ...etdFix(input, true), rerun: true }
    })
  const noCol = find(AUTO_NO_COLUMN_LINE)
  // cz reads every spectrum as c/z: a fix only for a run that is all
  // electron-activated; a mixed run would go to the collisional warning.
  const allElectron = !!noCol && o.ms2 != null && Number(noCol[1]) === o.ms2
  if (noCol)
    checks.push({
      id: 'auto-no-column',
      level: 'warn',
      title: 'Electron activation read as b/y',
      detail: `${Number(noCol[1]).toLocaleString('en-US')} electron-activated MS2 spectra were tagged as b/y ions: Ion series “auto” reads the activation of mzML input only, so their tags are unreliable. Set Ion series to “cz” if the run is all electron-activated (“cz” reads every spectrum as c/z), or convert the run to mzML and use “auto”.`,
      faq: 'faq-inspector',
      source: "FASTag's log",
      ...(allElectron ? { fix: { label: 'Read every spectrum as c/z (Ion series “cz”)', params: { ion_series: 'cz' }, rerun: true } } : {})
    })
  const coll = find(COLLISIONAL_CZ_LINE)
  if (coll)
    checks.push({
      id: 'collisional-cz',
      level: 'warn',
      title: 'Collisional activation read as c/z',
      detail: `${of(coll[1], coll[2])} MS2 spectra were activated by collision (CID, HCD), which yields b/y ions, but Ion series “cz” reads every spectrum as c/z ions, so their tags are unreliable. ${
        noActivationMeta(input)
          ? 'This format carries no activation per spectrum: use Ion series “by”, or convert the run to mzML and use “auto”.'
          : 'Use Ion series “auto”, which reads each spectrum by its activation.'
      }`,
      faq: 'faq-inspector',
      source: "FASTag's log",
      fix: { ...collisionalCzFix(input), rerun: true }
    })
  return { checks, detected }
}

// A run FASTag refused (exit 11, -acquisition_check refuse).
export interface Refusal {
  kind: 'raw_dia'
  input: string | null
  windows: number | null
  medianWidth: number | null
  // FASTag's own reason (the refusal message), when the log kept it.
  message: string | null
  // The DIAspeXtract call to run first.
  command: string[] | null
}

const SENTINEL = /^FASTAG_REFUSED reason=(\S+)(?: windows=(\d+))?(?: median_width=([\d.]+))?/
const REFUSAL = /^'(.*)' is raw DIA[: ]/
const PROPOSED = /e\.g\. DIAspeXtract -in (.+) -out (.+?) \(diaTracer/

/// The refusal in the kept lines of a run that exited with @p code, or null.
/// The sentinel line (FASTAG_REFUSED reason=raw_dia ...) is what decides;
/// without it, exit 11 with FASTag's raw-DIA message does.
export function refusalOf(notes: string[], code: number | null | undefined): Refusal | null {
  const s = notes.map((l) => SENTINEL.exec(l)).find((m) => m)
  const msgLine = notes.find((l) => REFUSAL.test(l)) ?? null
  if (s ? s[1] !== 'raw_dia' : !(code === 11 && msgLine)) return null
  const input = msgLine ? REFUSAL.exec(msgLine)![1] : null
  const p = msgLine ? PROPOSED.exec(msgLine) : null
  return {
    kind: 'raw_dia',
    input,
    windows: s?.[2] != null ? Number(s[2]) : null,
    medianWidth: s?.[3] != null ? Number(s[3]) : null,
    message: msgLine,
    command: p ? ['DIAspeXtract', '-in', p[1], '-out', p[2]] : input ? diaspextract(input) : null
  }
}
