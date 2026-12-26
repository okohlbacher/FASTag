// PARAM_UI: how each CLI parameter is presented, one entry per parameter
// (GUI-DESIGN P5).
//
// The manifest (params.generated.json) says what the parameters ARE; this
// table says how they are PRESENTED: where each one sits in the form (or why
// it is not in the form), its label, the parameters it depends on, its unit,
// the value overlays where the manifest is not the tool's own truth, the
// extra value checks, and its plain-language help. They are deliberately
// separate: the manifest is regenerated from the tool and must never be
// hand-edited, while this table is a human judgement.
//
// Before P5 this lived in ten tables keyed by parameter name (CHOICES,
// OVERRIDES, the section lists, DEPENDS, UNIT_OF, LABEL, HIDDEN, POSITIVE,
// BELOW_MAX and help/params.ts PARAM_HELP). paramLayout.ts derives every view
// the app uses from this one table.
//
// paramUi.test.ts holds the table to the manifest in both directions: every
// parameter of params.generated.json has exactly one entry, and no entry,
// master or unit names a parameter the manifest lacks. Regenerating the
// manifest (npm run params) is therefore a table edit only: each new option
// gets one entry here -- `{ hidden: '<why>' }` keeps it out of the form, and
// the CLI default applies; `{ section: '<title>', help: {...} }` puts it in.
//
// Order matters: the form shows a section's parameters in the order of
// their entries here.
//
// Help text. Reader: someone who has measured MS2 spectra but has not used a
// tagger. `text` says what the setting does; `tip` says when to change it,
// with a number where one helps. The CLI's own description is shown in the
// (?) only when it adds to this text (help/HelpPopover popoverTexts; none
// with cliCovered), so this text must stand on its own.
// Every fact in it must match src/FASTag.cpp, README.md, doc/DESIGN-digest.md
// or doc/SPECIES-DETECTOR.md. It must not claim: that a tag, a database
// match, a species call, a mass gap or a glyco flag is an identification;
// that the E-value or a species q-value is an error rate. Every parameter
// has help, hidden ones too: Help lists them under "Not in the form"
// (help.test.tsx).

/// A parameter's plain-language help (Help > Settings).
export interface ParamHelp {
  text: string
  tip?: string
  /// The text says all the CLI description does: the (?) leaves the
  /// description out (HelpPopover popoverTexts).
  cliCovered?: true
}

/// Parameters that do nothing unless another parameter is set.
///
/// Without this a user could set `gap_penalty` with `gaps` at 0, or fill in
/// three taxonomy paths with the species report off, and the run would silently ignore
/// all of it. Each dependency is the one stated in the option's own help text.
export interface Dependency {
  /// The parameter that has to be set, or a list of which any one will do.
  on: string | string[]
  /// Inverted: the parameter is inert while any of `on` IS set, because that
  /// one replaces it (-recon_fasta replaces -fasta for the placements).
  replaced?: true
  /// Shown in place of the field's help when unmet. Phrased as the consequence,
  /// not the rule: a user wants to know what would happen, not what to obey.
  note: string
  /// What the field says it needs, in place of the masters' names (two
  /// masters that are one control: Spectra to read).
  say?: string
  /// A master that is a choice counts as set by its value, not by being
  /// non-empty: `is` lists the values that set it, `isNot` those that do
  /// not (an empty field reads as its default); `endsWith` the endings, in
  /// lower case, of a path that sets it (an .mzQC report). A master without
  /// an entry is set as paramLayout isActive says.
  when?: Record<string, { is?: string[]; isNot?: string[]; endsWith?: string[] }>
}

export interface ParamUi {
  /// The form section (paramLayout.ts SECTIONS) the parameter is shown in.
  /// Exactly one of `section` and `hidden` is set.
  section?: string
  /// Deliberately not rendered, and why. Not merely invisible: a hidden
  /// parameter is never sent (several are not settable at all: `-version`
  /// records the tool's version in the INI and the CLI rejects it).
  hidden?: string
  /// The option in words, for one whose CLI name is an abbreviation. The CLI
  /// name is shown beside it. Default: the name with spaces.
  label?: string
  /// The unit parameter drawn inside this value's field (one control).
  unit?: string
  /// Replaces the manifest's choices: a known small set of useful values the
  /// tool does not itself declare as restrictions.
  choices?: string[]
  /// Replaces the manifest's default or description where the manifest is
  /// not the tool's truth, or its text is written for developers.
  override?: { default?: string; description?: string }
  /// The declared minimum is a tiny floor standing for "greater than 0": 0
  /// and negatives are reported as such rather than as "must be at least".
  positive?: true
  /// The parameters it needs (paramLayout.ts inertDependency).
  depends?: Dependency[]
  /// Experimental in the CLI (README): the form marks it so.
  experimental?: true
  /// Named values offered in a select, with Custom for any other: a bare
  /// number would read wrong (0 spectra to read means all of them).
  steps?: { label: string; value: string }[]
  /// Names a file option also takes, offered beside Browse (a shipped
  /// proteome for -recon_fasta): the name is sent as it is, not as a path.
  named?: string[]
  /// A value that stands for "not set" (-1: by engine): its field is shown
  /// empty with this placeholder, and an emptied field goes back to it.
  unset?: { value: string; placeholder: string }
  help?: ParamHelp
  /// More words the parameter search finds it by, as a help-text match:
  /// what users call the view its output feeds ("residue matrix").
  keywords?: string
}

/// A -subsample share as the CLI takes it (10%): a token, without the space
/// the app's text puts before %.
const share = (n: number): string => `${n}${SHARE_SIGN}`
const SHARE_SIGN = '%'

// 1.21 C1: an output option switches its report on (the flags -species,
// -glyco and -census until 1.20).
const SPECIES_OFF: Dependency = { on: 'species_out', note: 'species detection is off' }
const GLYCO_OFF: Dependency = { on: 'glyco_out', note: 'oxonium flagging is off' }
const RECON_OFF: Dependency = { on: 'recon_out', note: 'tags are placed only when the placements are written' }
const DB_UNUSED: Dependency = {
  on: ['recon_out', 'shortlist_out', 'fasta_out', 'search_config_out', 'alkylation_out'],
  note: 'nothing places tags on the database: turn on the placements, the shortlist or the alkylation report'
}
/// Read wherever tags meet protein sequences: the database filter and every
/// report that places tags (FASTag.cpp: the filter and TagReconciler take the
/// orientation and the isobaric tolerance).
// The alkylation report places only with a database (FASTag.cpp
// alk_place): with a Filter database (in the list), a Protein database (then
// DB_UNUSED's readers) or a named proteome, never on its own.
const TAGS_ON_DB: Dependency = {
  on: ['fasta', 'recon_out', 'shortlist_out', 'fasta_out', 'search_config_out', 'alkylation_proteome'],
  when: { alkylation_proteome: { isNot: ['auto'] } },
  say: 'a Filter database, or a report that places tags on a protein database',
  note: 'keep only tags found in a database, or turn on the placements or the shortlist'
}
const MONITOR_OFF: Dependency = { on: 'qc_monitor', note: 'only the acquisition monitor uses it' }
/// What the monitor itself needs. Its settings need it too: a dependency is
/// not followed through its master, and the CLI refuses a drop setting
/// without -qc_monitor ("Dip options require -qc_monitor").
const MONITOR_NEEDS: Dependency[] = [
  { on: 'qc_out', note: 'the monitor adds its rows to the QC report' },
  { on: 'qc_out', replaced: true, when: { qc_out: { endsWith: ['.mzqc'] } }, say: 'QC report saved as .tsv', note: 'beside a tags table the monitor needs a .tsv report' }
]
const DELTA_OFF: Dependency = { on: 'delta_out', note: 'only the mass-shift table uses it' }
const SHORTLIST_OFF: Dependency = { on: ['shortlist_out', 'fasta_out', 'search_config_out'], note: 'no shortlist is written' }
/// Read for the shortlist and the reduced FASTA only, not for the search
/// configuration alone (FASTag.cpp IgnoredOption: shortlist_on).
const SHORTLIST_READ: Dependency = { on: ['shortlist_out', 'fasta_out'], note: 'only the shortlist and the reduced FASTA use it' }
const TRYPSIN_ONLY: Dependency = {
  on: 'shortlist_protease',
  when: { shortlist_protease: { is: ['trypsin'] } },
  say: 'Protease set to Trypsin',
  note: 'ignored with any other protease'
}
const NOT_TRYPSIN: Dependency = {
  on: 'shortlist_protease',
  when: { shortlist_protease: { isNot: ['trypsin'] } },
  say: 'Protease set to a rule other than Trypsin',
  note: 'Trypsin always counts fully specific placements'
}
const HEADER_CHECK_OFF: Dependency = {
  on: 'check_header_charge',
  when: { check_header_charge: { isNot: ['off'] } },
  say: 'Charge check mode set to warn or both',
  note: 'the charge check is off'
}
const CALL_OFF: Dependency = {
  on: 'species_call',
  when: { species_call: { is: ['decoy'] } },
  say: 'Presence call set to Decoy',
  note: 'the presence call is None'
}
const CHARGES_TRIED: Dependency = {
  on: ['unknown_charge', 'check_header_charge'],
  when: { unknown_charge: { isNot: ['assume2'] }, check_header_charge: { isNot: ['off'] } },
  say: 'Precursors without a charge set to try other charges, or the Charge check on',
  note: 'charge 2 is assumed for spectra without a charge'
}
const SEARCH_OFF: Dependency = { on: 'search_config_out', note: 'no search configuration is written' }
const CENSUS_OFF: Dependency = { on: ['census_out', 'census_summary_out'], note: 'no identifiability table is written' }
const IDS_OFF: Dependency = { on: 'census_ids', note: 'only used with an identification file' }
const ALKYLATION_OFF: Dependency = { on: 'alkylation_out', note: 'no alkylation report is written' }
const DIGEST_OFF: Dependency = { on: 'digest_out', note: 'only the digest report uses it' }

export const PARAM_UI: Record<string, ParamUi> = {
  // ---- Spectra
  // 1.12: the one changed default (raw DIA is refused), so the form offers
  // warn and off, or a GUI user could not tag raw DIA at all.
  acquisition_check: {
    section: 'Sampling and checks',
    label: 'DIA input',
    help: {
      text: 'Before tagging, FASTag checks whether the file is raw DIA data, whose MS2 spectra each mix several peptides. By default (refuse) a file classified as raw DIA is not tagged: the run stops with exit code 11 before any file is written. warn tags it anyway, with a warning in the log; off skips the check. The revised 1.13 check passed its second held-out test on Thermo files: 0 of 58 non-DIA files and 35 of 37 DIA files were refused. A third test on Astral, timsTOF and SCIEX files refused 0 of 75 non-DIA and 60 of 60 DIA files; it is inconclusive because it had only 3 Astral DDA files and no closed-window DIA file. A fourth test refused 0 of 86 non-DIA files (12 Astral DDA) and 70 of 71 DIA files; it is also inconclusive, with only 1 closed-window DIA file. If a known DDA file is refused, inspect the acquisition metadata before choosing warn or off.',
      tip: 'Better than warn: make pseudo-DDA spectra with DIAspeXtract (or diaTracer for timsTOF .d) first, and tag those. Tags of raw DIA spectra get wrong flanking masses and complement statistics.'
    }
  },
  no_deisotope: {
    section: 'Peaks',
    label: 'Skip deisotoping',
    help: {
      text: 'Skips deisotoping and charge reduction. FASTag normally merges each isotope cluster into its first (monoisotopic) peak and moves fragments of charge 2 or 3 to the mass they would have at charge 1, before it picks peaks. This switch turns both steps off.',
      tip: 'Leave it off. Turn it on only for the fastest possible run, or to compare with a tool that has no such step.'
    }
  },
  max_peaks: {
    section: 'Peaks',
    override: { description: 'Peaks kept per spectrum, at most 1024; 0 means 1024. More peaks need more memory.' },
    help: {
      text: 'How many peaks of each spectrum are kept, at most 1024. 0 also means 1024. More peaks need more memory.',
      tip: '400 suits most data. With peaks per window on, this is also the ceiling for that budget.'
    }
  },
  peaks_per_window: {
    section: 'Peaks',
    help: {
      text: 'Keep this many of the strongest peaks in every 100 Da window, instead of the strongest peaks of the whole spectrum. A wide spectrum then keeps more peaks than a narrow one. 0 turns it off.',
      tip: '10 is the default. Set 0 to keep simply the strongest "Peaks kept" peaks.'
    }
  },
  // 1.21: one option for a count or a share (-subsample_spectra and
  // -subsample_fraction until 1.20).
  subsample: {
    section: 'Sampling and checks',
    label: 'Spectra to read',
    keywords: 'subsample_spectra subsample_fraction',
    steps: [
      { label: 'All spectra', value: '' },
      { label: '10 %', value: share(10) },
      { label: '25 %', value: share(25) }
    ],
    help: {
      // m11 of the 1.16.5 UI test: in % as the choices are.
      text: 'Tag only some of the spectra, chosen at random: 10 %, 25 %, a custom share such as 5 %, or a number of spectra such as 5000. All spectra is the default.',
      tip: '10 % gives a faster species call on a large run, but too few cysteines may vote for an alkylation call.',
      cliCovered: true
    }
  },
  subsample_seed: {
    section: 'Sampling and checks',
    depends: [{ on: 'subsample', note: 'nothing is being subsampled', say: 'Spectra to read set to a share or a count' }],
    help: {
      text: 'The starting number of the random choice. The same seed picks the same spectra again.',
      tip: 'Change it to draw a different random subset.'
    }
  },

  // ---- Tagging
  // 1.21: one or more lengths (-tag_lengths until 1.20).
  tag_length: {
    section: 'Tagging',
    label: 'Seed length',
    keywords: 'tag_lengths',
    help: {
      text: 'The length of the tags FASTag looks for, in residues. Every tag starts as a seed of this length; extension can make it longer. Several lengths, one per line, are tagged in one pass: each as if run on its own, with its own "Tags per spectrum" limit, and a tag that several lengths find is kept once, from the length that scores it best.',
      tip: '3 is the default. Species detection needs tags of 7 residues: seed 3 with extension 2 (the Species workflow) reaches them, or set 7 here. Several lengths cannot be combined with the entrapment database.'
    }
  },
  fragment_tolerance: {
    // Its declared minimum (1e-9) stands for "greater than 0"; it carries its
    // unit inside its field.
    section: 'Common',
    label: 'Fragment tolerance',
    unit: 'fragment_tolerance_unit',
    positive: true,
    help: {
      text: 'How far a peak may lie from the mass FASTag expects and still count. The unit beside the number is ppm (parts per million of the mass) or Da.',
      tip: 'Set it to match the instrument that measured the MS2: 20 ppm for Orbitrap, Astral and TOF data; 0.5 Da for an ion trap. A ppm tolerance on ion-trap data gives almost no tags.'
    }
  },
  fragment_tolerance_unit: {
    section: 'Common',
    help: {
      text: 'The unit of the fragment tolerance: ppm or Da.',
      tip: 'ppm for high-resolution MS2, Da for an ion trap. With Da, the Digest tab makes no protease call.'
    }
  },
  gaps: {
    section: 'Tagging, advanced',
    help: {
      text: 'With 1, a tag may cross one missing peak: two peaks whose distance is the mass of two residues are joined, and both residue orders are written as separate tags. 0 turns this off.',
      tip: 'Leave it at 1; it lets a tag continue past a fragment that was not measured. Spectra tagged in Da get no gapped tags.'
    }
  },
  gap_penalty: {
    // -gaps 0 means no gapped tags exist, so nothing can be penalised.
    section: 'Tagging, advanced',
    depends: [{ on: 'gaps', note: 'only applies when tags may cross a gap' }],
    help: {
      text: 'Gapped tags are ranked as if their E-value were this many times worse, because they claim a peak nobody saw. The printed E-value of a gapped tag includes this factor. It never removes a tag at the E-value cutoff, but it decides which tags fill the "Tags per spectrum" places.',
      tip: '100 is the default. 1 turns the penalty off.'
    }
  },
  extension: {
    section: 'Tagging',
    label: 'Extension',
    help: {
      text: 'After a seed is found, FASTag tries to read up to this many more residues at each end, and scores the longer tag again. 0 turns extension off; the maximum is 12.',
      tip: 'Raise it for longer tags, for example 3 to let a seed of 3 grow to 9.',
      // The CLI line only repeats the text and the facts row (0 turns it off).
      cliCovered: true
    }
  },
  extension_da_stop: {
    // #151 (2026-12-04): opt-in (off by default, the extension of 1.19.0 and earlier) until a preregistered held-out test.
    section: 'Tagging, advanced',
    label: 'Careful extension in Da',
    // No depends on extension: a waiting field would join the group's
    // "more settings appear with" line, which then reads as if the others
    // needed Extension too. The text says it.
    help: {
      text: 'With Extension above 0, for spectra tagged with a tolerance in Da (ion-trap spectra while One tolerance for every analyser is off, the default, or every spectrum when the fragment tolerance is in Da), extension stops at a step that more than one residue fits within the tolerance, or whose peak has no complementary ion. Off appends the closest fit at every step. Spectra tagged in ppm are not affected.',
      tip: 'Off by default (the tags of earlier versions). At 0.5 Da almost every peak has a neighbour one residue away, and off often appends wrong residues: on 143 ion-trap runs (CPTAC) the best extended tag agreed with the database search in 5 % of identified spectra with it off, against about half with it on. Not yet tested on held-out data for species and database reduction.'
    }
  },
  extension_ppm_stop: {
    // #151 follow-up (2026-12-16): opt-in (off by default, the extension of 1.24 and earlier) until a preregistered
    // held-out test (acceptance/1.22/PREREG-extension-ppm-stop.md).
    section: 'Tagging, advanced',
    label: 'Careful extension in ppm',
    help: {
      text: 'With Extension above 0, for spectra tagged with a tolerance in ppm (Orbitrap and TOF spectra while One tolerance for every analyser is off, the default, or every spectrum when the fragment tolerance is in ppm), extension stops at a step that more than one residue fits within the tolerance, or whose peak has no complementary ion. Off appends the closest fit at every step. Spectra tagged in Da are not affected (Careful extension in Da).',
      tip: 'Off by default (the tags of earlier versions). On 8 Orbitrap development runs the best extended tag agreed with the database search in 66 % of identified spectra with it off, against 82 % with it on. Not yet tested on held-out data, nor for species and database reduction.'
    }
  },
  max_tags: {
    section: 'Tagging',
    label: 'Tags per spectrum',
    help: {
      text: 'How many tags are written per spectrum, best first; with several tag lengths, per length. 0 writes all of them.',
      // M11 of the 1.16.5 UI test: one description in the (?), not the CLI's again.
      cliCovered: true,
      tip: '50 is the default. Lower it for smaller files when only the best tags matter.'
    }
  },
  max_evalue: {
    section: 'Tagging',
    label: 'E-value cutoff',
    help: {
      // M5 of the 1.16.5 UI test: what an E-value is first, as F3's glossary
      // and the README say it (a score that ranks tags, no calibrated count).
      text: "The E-value is FASTag's score for a tag: lower is better, and it ranks tags; it is not a calibrated count of chance tags and not an error rate. Tags with an E-value above this cutoff are not written (for a gapped tag the value before the gap penalty counts). 0 turns the cutoff off.",
      tip: '20 is the default. Lower it, for example to 1, to keep only the stronger tags.'
    }
  },

  // ---- Sequence matching
  fasta: {
    section: 'Keep only tags found in a database',
    label: 'Filter database',
    help: {
      text: 'A protein file (FASTA). Only tags that occur in these sequences are written (and, with an entrapment database, the entrapment-only matches, marked efwd/erev). I and L count as the same, tags are also tried reversed, and some residue pairs may stand in for a residue of the same mass.',
      tip: 'Very short tags occur in almost any protein by chance, so FASTag sets a minimum length from the size of the file: about 4 for one protein, 7 or 8 for a proteome. Set extension so that tag length + 2 × extension reaches it, or the run is refused. The log shows how many matches chance alone would give.'
    }
  },
  entrapment_fasta: {
    section: 'Keep only tags found in a database',
    depends: [{ on: 'fasta', note: 'the entrapment database is only searched together with fasta' }],
    help: {
      text: 'A second protein file from organisms the sample cannot contain. Matches to it estimate how often a tag matches the database by chance, written as a q_db column. Needs a sequence database.',
      tip: 'Use a distant proteome, for example archaea for a human sample. Cannot be combined with species detection or with several tag lengths.'
    }
  },
  db_orientation: {
    // Read by the fasta filter AND by reconciliation (FASTag.cpp: TagReconciler
    // takes the orientation, the proteome index the isobaric tolerance).
    section: 'Tagging, advanced',
    depends: [TAGS_ON_DB],
    override: {
      description:
        'Match tags as written, or also reversed, against the protein database. Tags are written N- to C-terminal, so tags read from the other ion series match only reversed.'
    },
    help: {
      text: 'Whether a tag is matched only as written, or also reversed. Tags are written N- to C-terminal as if read from y ions; a tag read from b ions matches only reversed.',
      tip: 'Keep "both" unless you know the tags come from one ion series.'
    }
  },
  isobaric_tolerance: {
    section: 'Tagging, advanced',
    depends: [TAGS_ON_DB],
    help: {
      text: 'When tags are matched against or placed on a protein database, a residue may stand for a pair of residues of the same mass within this tolerance (for example N for GG). 0 asks for exact sequences.',
      tip: '0.04 Da is the default.'
    }
  },
  fasta_min_length: {
    section: 'Keep only tags found in a database',
    depends: [{ on: 'fasta', note: 'only affects matching against a sequence database' }],
    help: {
      text: 'Tags shorter than this are not matched against the sequence database. 0 lets FASTag choose a length from the size of the database, where chance matches become rare.',
      tip: 'Leave it at 0 unless the chance table in the log says otherwise.'
    }
  },

  // ---- Species detection
  species_rank: {
    // The CLI accepts any rank and reports nothing for one the bundled taxonomy
    // lacks, so the list holds only ranks its nodes.dmp has: NCBI names the top
    // rank `domain` there, and `superkingdom` gives an empty report.
    section: 'Species',
    label: 'Report rank',
    choices: ['species', 'genus', 'family', 'order', 'class', 'phylum', 'kingdom', 'domain'],
    depends: [SPECIES_OFF],
    help: {
      text: 'The level of the taxonomy at which organisms are reported: genus, family, and so on.',
      tip: 'genus is the default and the finest level the reference supports; species names are not reliable.'
    }
  },
  species_min_length: {
    section: 'Species, advanced',
    depends: [SPECIES_OFF],
    help: {
      text: 'Tags shorter than this are not used for species detection. Values below the index length (7 for the bundled index) use that length.',
      tip: 'Leave it at 0.'
    }
  },
  species_use_gapped: {
    // Two masters: a gapped tag has to exist before it can be let into the index.
    section: 'Species, advanced',
    depends: [SPECIES_OFF, { on: 'gaps', note: 'no gapped tags are produced' }],
    help: {
      text: 'Let gapped tags count as species evidence. Off by default, because the two residues across a gap are inferred, not seen, and an exact lookup cannot tell the difference.',
      tip: 'Leave it off: gapped tags pushed the true genus far down on a public test run.'
    }
  },
  species_deconvolve: {
    section: 'Species, advanced',
    depends: [SPECIES_OFF],
    help: {
      text: 'Subtract the evidence an organism collects only because it shares protein sequence with a stronger one. Adds an Adjusted column to the Species tab.',
      tip: 'Try it on high-resolution data when close relatives are in the reference. Leave it off for ion-trap data and when rare organisms matter: it can remove real ones.'
    }
  },
  species_out: {
    section: 'Species',
    help: {
      text: 'Work out which organisms the tags come from, using the species reference index bundled with FASTag, and write the ranked taxa to this file. The result appears in the Species tab. Turned on, the report goes beside the tags file, named <name>.tags.species.tsv (auto: the name FASTag derives from the tags file); empty: no species report.',
      tip: 'Tags must reach 7 residues: tag length + 2 × extension. The Species and Characterize workflows use extension 2 (seed 3 + 2 × 2), the setting validated in the paper; tag length 7 also works. Subsample a large run (fraction 0.1) for a fast answer.'
    }
  },
  taxdb: {
    section: 'Taxonomy',
    label: 'Species reference index',
    depends: [SPECIES_OFF],
    override: { description: 'Species reference index. Default: the one bundled with FASTag.' },
    help: {
      text: 'A species reference index of your own (built with buildtaxdb). Empty: the index bundled with FASTag.',
      tip: 'Give it together with both taxonomy files, or leave all three empty.'
    }
  },
  taxonomy_nodes: {
    section: 'Taxonomy',
    depends: [SPECIES_OFF],
    help: {
      text: 'The NCBI taxonomy tree (nodes.dmp) that goes with your own index. Empty: the bundled one.',
      tip: 'Give all three of index, nodes and names, or none.'
    }
  },
  taxonomy_names: {
    section: 'Taxonomy',
    depends: [SPECIES_OFF],
    help: {
      text: 'The NCBI taxonomy names (names.dmp) that go with your own index. Empty: the bundled one.',
      tip: 'Give all three of index, nodes and names, or none.'
    }
  },

  // ---- Glycopeptides
  glyco_min_fraction: {
    section: 'Glycopeptides',
    depends: [GLYCO_OFF],
    help: {
      text: 'The summed oxonium intensity a flagged spectrum needs, as a fraction of its strongest peak.',
      tip: '0.10, the threshold from the literature.'
    }
  },
  glyco_out: {
    section: 'Glycopeptides',
    help: {
      text: 'Write a report that flags spectra with oxonium ions, the small sugar fragments that glycopeptides and glycans give off. A spectrum is flagged when at least 2 different oxonium ions are found and their summed intensity reaches the minimum fraction of the base peak; the fragments of HexNAc count only when HexNAc itself (204.087) is found. Turned on, the report goes beside the tags file, named <name>.tags.glyco.tsv (auto); empty: no report.',
      tip: 'A flag means a sugar broke apart in that spectrum; it does not identify a glycopeptide. On TMT data at 0.3 Da, a TMT reporter ion (126.128) overlaps a sugar fragment (126.055), so read the flags with care. Keep the tolerance that suits the MS2 analyser.'
    }
  },

  // ---- Digest and labels
  digest_out: {
    section: 'Digest and labels',
    help: {
      text: 'Write the digest report: which residues sit at the ends of the tags, and which protease that pattern fits best (or why no call is made). Shown in the Digest tab.',
      tip: 'Run it without a sequence or entrapment database: with one, only the written rows are counted.'
    }
  },
  label_out: {
    section: 'Digest and labels',
    help: {
      text: 'Write the label report: how many tag ends carry a TMT, TMTpro or iTRAQ4 mass, and the share of heavy K and R (SILAC). Shown in the Digest tab.'
    }
  },
  digest_models: {
    section: 'Digest and labels',
    depends: [{ on: 'digest_out', note: 'only the digest report uses the models' }],
    help: {
      text: 'A table of protease models of your own, replacing the shipped ones (Trypsin, Lys-C, Arg-C, Glu-C, Chymotrypsin, Asp-N, Lys-N and unspecific). Its columns: model, class, end, residue, freq.',
      tip: 'Needed only for other models, such as HLA ligands or the proteasome.'
    }
  },

  // ---- Reconciliation
  recon_out: {
    section: 'Placement on the database',
    label: 'Tag placements',
    help: {
      text: 'Place each tag in the peptides of a protein database, using the masses on either side of it, and write one row per placement. When one side does not fit, the leftover mass is written with a guess at what it could be.',
      tip: 'Needs a protein database: the placement database, or else the filter database. The rows are candidates, not identifications. Placement uses tryptic peptides (cut after K and R, with up to 1 missed cleavage by default) whatever the protease call says, so for other proteases the placements and mass gaps are incomplete.'
    }
  },
  recon_fasta: {
    section: 'Placement on the database',
    label: 'Protein database',
    depends: [DB_UNUSED],
    // 1.21: also a shipped proteome by its name (-recon_proteome until 1.20).
    named: ['human', 'mouse', 'yeast', 'ecoli'],
    keywords: 'recon_proteome shipped proteome',
    help: {
      text: 'The protein database tags are placed on: a FASTA file, or a proteome shipped with FASTag, the UniProt reference proteome of human, mouse, yeast or E. coli (reviewed entries). Empty: the database of Keep only tags found in a database is used.',
      tip: 'A shipped proteome serves the placements and the mass-shift reports; tags place on it from 8 residues (human, mouse) or 7 (yeast, E. coli). The shortlist, the reduced FASTA and the search configuration need a FASTA file.'
    }
  },
  recon_missed_cleavages: {
    section: 'Placement on the database',
    label: 'Missed cleavages',
    depends: [DB_UNUSED],
    help: {
      text: 'How many skipped trypsin cleavage sites a database peptide may contain, at most 10. With Sage or Comet the same number goes into the search-engine configuration.',
      tip: 'FASTag uses 1 by default. Database reduction sets 2 (the shortlist recipe).'
    }
  },
  recon_min_length: {
    section: 'Placement, advanced',
    label: 'Shortest tag placed',
    depends: [DB_UNUSED],
    help: {
      text: 'Tags shorter than this are not placed. 0 lets FASTag choose the length at which chance matches fall below 5 %: 8 residues up to 54.5 million database residues, 9 up to 801 million, 10 above. Decoy entries count toward the size.',
      tip: 'FASTag uses 0 by default. Database reduction sets 6 (the shortlist recipe); keep 6 there.'
    }
  },
  recon_localize: {
    section: 'Placement, advanced',
    label: 'Localize mass gaps',
    depends: [RECON_OFF],
    help: {
      text: 'Try to pin each leftover mass to one residue, by the fragment peaks it would shift. Adds the columns loc_site, loc_score and loc_ties.'
    }
  },
  recon_loc_detail: {
    section: 'Placement, advanced',
    label: 'Localization detail',
    depends: [RECON_OFF, { on: 'recon_localize', note: 'only localized gaps have it' }],
    help: {
      text: 'Adds three columns to the placements: loc_evidence, how many more fragment ions the best residue explains than the next best one (0 when residues tie), loc_sites, every residue that ties for the best, and pep_start, where the peptide starts in its protein.',
      tip: 'When loc_sites names more than one residue, they tie and loc_site is only the first of them. A one-residue gap has loc_evidence 0 but its site is the only one possible. loc_site minus pep_start is the site’s place in the peptide, counted from 0.'
    }
  },
  recon_loc_neutral_loss: {
    section: 'Placement, advanced',
    label: 'Phosphate loss ions',
    depends: [RECON_OFF, { on: 'recon_localize', note: 'it changes the localization' }],
    help: {
      text: 'For a leftover mass of a phosphorylation (+79.966 Da), also count the fragment ions that lost phosphoric acid (97.977 Da), for a site on S or T. These ions often dominate phosphopeptide spectra.',
      tip: 'Only the localization of phosphorylation gaps changes; loc_score and loc_evidence then include the loss ions. Tested on development data only.'
    }
  },
  delta_out: {
    section: 'Mass-shift survey',
    label: 'Mass-shift table',
    depends: [{ on: 'recon_out', note: 'the histogram is built from the placements' }],
    help: {
      text: 'Write a histogram of the leftover masses, one count per spectrum, with the sites and names of each mass shift. Results › Mass shifts › By residue shows its residues column as a matrix: the mass shifts by residue.',
      tip: 'Read it as candidates: no peak here is an identified modification.'
    },
    keywords: 'mass shifts by residue, residue matrix, site matrix'
  },
  recon_id_out: {
    section: 'Placement on the database',
    label: 'Placements as identifications',
    depends: [{ on: 'recon_out', note: 'it writes the placements as identifications' }],
    help: {
      text: 'Write the placements as identifications, for tools that read them. The file extension chooses the format: .mzTab (the default here, shown under Mass shifts), .idXML or .mzid (.mzIdentML is not accepted). An idXML or mzid file is listed under Mass shifts, to reveal or open in another tool.',
      tip: 'These are not filtered by a false discovery rate.'
    }
  },
  massgap_out: {
    section: 'Mass-shift survey',
    label: 'Mass-gap report',
    depends: [{ on: 'recon_out', note: 'the mass gaps come from the placements' }],
    help: {
      text: 'Write the mass-gap report: the leftover masses, cysteine alkylation counts, frequent gaps explained as combinations of known modifications, and SILAC labels among them. Shown in the Digest tab.',
      tip: 'To see the cysteine alkylation, run it without fixed modifications.'
    }
  },

  // ---- Modifications
  fixed_modifications: {
    section: 'Common',
    label: 'Fixed modifications',
    help: {
      text: "Modifications present on every residue of a kind, by their OpenMS (Unimod) name, one per line. They change that residue's mass and are not written in the tag.",
      // M11 of the 1.16.5 UI test: one description in the (?), not the CLI's again.
      cliCovered: true,
      tip: 'The default is Carbamidomethyl (C), for iodoacetamide alkylation. For a TMT sample add, for example, TMT6plex (K) and TMT6plex (N-term). A terminal one (N-term) appears in the mass-gap report as a peak at its mass.'
    }
  },
  variable_modifications: {
    section: 'Modifications',
    label: 'Variable modifications',
    help: {
      text: 'Modifications that may or may not be present, one per line. A modified residue is written in the tag as X[Name], for example S[Phospho].',
      tip: 'Each one adds candidate masses, so add only those you expect.'
    }
  },

  // ---- Output
  // 1.21: one option for the extra columns (-terminus, -proforma and
  // -res_conf until 1.20).
  columns: {
    section: 'Tag columns and files',
    label: 'Extra columns',
    keywords: 'terminus series proforma res_conf per-residue confidence',
    help: {
      text: "Extra columns in the tags table. Series and terminus: FASTag reads each tag both ways, as y ions (z under c/z) and as b ions (c), and tests whether either reading reaches a peptide terminus, at most one residue away (for example a low peak that is y1 of a C-terminal K); terminus names every terminus found, such as C+K or N, and series is the one reading that reaches a terminus in a way that was measured to hold (b, y, c or z), - when no reading or both do. ProForma: each tag in ProForma 2.0 notation, a standard way to write peptides that other tools can read (I and L are written as J). Per-residue confidence: a confidence from 0 to 100 for each residue of the tag, which tools that build full peptide sequences from tags can use.",
      tip: 'None by default. Above 25 ppm or 0.02 Da (ion-trap data, 0.5 Da) series is always -, as a terminus is often found by chance there; terminus is still filled.',
      // M11 of the 1.16.5 UI test: one description in the (?), not the CLI's again.
      cliCovered: true
    }
  },
  // 1.21 (Q21): a flag; -subsume_tags off until 1.20.
  keep_subsumed_tags: {
    section: 'Tag columns and files',
    label: 'Keep tags inside longer tags',
    keywords: 'subsume_tags',
    help: {
      text: 'Write every tag to the tags table. Off (the default) leaves out a tag whose peaks and residues all lie in a longer tag of the same spectrum, with the same fragment charge, ion series and precursor hypothesis, when the longer tag is at least as significant (its E-value is no higher). A longer tag with a worse E-value keeps the shorter one. Of two identical tags the one with the lower E-value stays. Only the tags table changes: the reports and placements still count every tag.',
      tip: 'Off by default. Tags inside longer tags occur only when tags of several lengths are made (Seed lengths, Extension).'
    }
  },
  usi_collection: {
    section: 'Tag columns and files',
    label: 'USI column (PRIDE accession)',
    help: {
      text: "Add a column naming each tag's spectrum as a Universal Spectrum Identifier (USI) in this dataset, for example PXD000001.",
      tip: 'Use USI000000 until the dataset has an accession.'
    }
  },
  out_spectra: {
    section: 'Tag columns and files',
    label: 'Spectra with tags',
    help: {
      text: 'Also write the spectra that carry at least one reported tag that is not an entrapment match, as mzML or mzPeak (chosen by the extension).',
      tip: 'This needs memory in proportion to the size of the file. With a sequence database, it collects the spectra whose tags match.'
    }
  },

  // ---- Performance
  threads: {
    // TOPPBase registers -threads itself with default 1, and FASTag applies its
    // real default -- 0, half the logical cores -- to argv in main(), because
    // TOPPBase offers no hook to change a common option. The manifest is a dump
    // of -write_ini, so it carries TOPPBase's number and text; this is the tool's.
    section: 'Performance',
    label: 'Threads',
    override: {
      default: '0',
      description: 'Threads to use. 0 (the default) means half the logical cores.'
    },
    help: {
      text: 'How many processor threads a run uses. 0, the default, means half of the logical cores, so the computer stays usable.',
      tip: 'The output is the same at every thread count.'
    }
  },

  // ---- Not in the form
  in: {
    hidden: 'dedicated input picker',
    help: {
      text: 'The spectra file. Chosen with Choose file… under Input.'
    }
  },
  out: {
    hidden: 'dedicated output field',
    help: {
      text: 'The tags file. Set under Output as "Tags TSV".'
    }
  },
  fasta_proteins: {
    hidden: 'set by the GUI: 3 whenever a filter database is given, so the tables name the proteins of each database hit',
    help: {
      text: 'Proteins listed per database hit. With a filter database the app asks for up to 3 proteins per tag, with the position of the tag in each, and shows them in the Tags and Spectrum tables.'
    }
  },
  // -progress until 1.20 (Q22).
  progress_events: {
    hidden: 'forced on; the GUI consumes the progress stream',
    help: {
      text: 'The progress messages the progress bar reads. The app always turns them on.'
    }
  },
  version: {
    hidden: 'TOPP boilerplate',
    help: {
      text: 'The FASTag version that wrote a parameter file. Not a setting.'
    }
  },
  log: {
    hidden: 'TOPP boilerplate',
    help: {
      text: 'A standard OpenMS option that writes the log to a file. The app shows the log itself.'
    }
  },
  debug: {
    hidden: 'TOPP boilerplate',
    help: {
      text: 'A standard OpenMS option for more detailed log messages.'
    }
  },
  no_progress: {
    hidden: 'TOPP boilerplate; unrelated to the progress option',
    help: {
      text: "A standard OpenMS option that hides OpenMS's own progress messages."
    }
  },
  force: {
    hidden: 'TOPP boilerplate',
    help: {
      text: 'A standard OpenMS option that skips some of its checks.'
    }
  },
  test: {
    hidden: 'TOPP boilerplate',
    help: {
      text: 'A standard OpenMS option for its internal tests.'
    }
  },
  stream: {
    hidden: 'stdin/stdout resident mode; meaningless under a GUI',
    help: {
      text: 'A mode that reads spectra one at a time from another program. It does not work from the app.'
    }
  },

  // ---- Options added since 1.12, each in its workflow group
  acquisition_probe_spectra: {
    section: 'Sampling and checks',
    depends: [{ on: 'acquisition_check', when: { acquisition_check: { isNot: ['off'] } }, say: 'DIA input set to refuse or warn', note: 'the DIA check is off' }],
    help: {
      text: 'How many MS2 spectra at the start of the run the acquisition check reads (metadata only).'
    }
  },
  alkylation_alias_needs_database: {
    // 1.21.3: the alias budget of the database-free alkylation call (wave 2026-12-02; opt-in
    // -alkylation_alias_budget until 1.21) is the default; this flag is its command-line off-switch.
    hidden: 'command-line off-switch of the alias budget of the database-free alkylation call (default since 1.21.3)',
    help: {
      text: 'Leaves Carbamidomethyl and Propionamide to a database in the alkylation call from the tags, as FASTag 1.21 and earlier did. Without it (the default since 1.21.3) the call names them without a database when their readings exceed a budget set by the unmodified-cysteine votes; its preregistered held-out test passed (47 of 49 calls right).'
    }
  },
  alkylation_immonium_gate: {
    hidden: 'experimental, opt-in command-line option of the database-free alkylation call',
    help: {
      text: 'A reagent call from the tags needs this share of its spectra, among those that could show it, to show the immonium ion of the reagent. Experimental and opt-in; on held-out data it lost no right call.'
    }
  },
  alkylation_out: {
    section: 'Alkylation',
    help: {
      text: 'Write a report of which reagent alkylated the cysteines, or none. No database is needed: every spectrum is tagged a second time with unmodified and alkylated cysteine (carbamidomethyl, propionamide, N-ethylmaleimide, methylthio, carboxymethyl) as alternatives, and the cysteine forms inside the best tags vote. With too few votes the report says no call and why, with the counts; give tag extension for more votes (tested with tag length 4 and Extension 6). With a protein database (Protein database, Filter database or a proteome named here) it also places peptides with one cysteine on it as a check.'
    }
  },
  alkylation_proteome: {
    section: 'Alkylation',
    // FASTag.cpp alkylation_only_db: read only when the alkylation report
    // is the one user of placements and no protein database is given;
    // otherwise the CLI logs "-alkylation_proteome is ignored".
    depends: [
      { on: 'alkylation_out', note: 'only the alkylation report uses it' },
      {
        on: ['recon_fasta', 'recon_out', 'shortlist_out', 'fasta_out', 'search_config_out'],
        replaced: true,
        say: 'a protein database for the placements or the shortlist',
        note: 'the alkylation report places on the Protein database, or on the Filter database when no Protein database is set'
      }
    ],
    help: {
      text: 'The database the alkylation report places peptides with one cysteine on, as a check of its call from the tags. auto (the default): the Protein database or the Filter database when one is given, else none (the call from the tags alone). Or human, mouse, yeast or ecoli for the UniProt reference proteomes shipped with FASTag (reviewed entries; the release is in the report), or a FASTA file (.gz allowed). Tags place on the shipped proteomes from 8 residues (human, mouse) or 7 (yeast, E. coli) (or Shortest tag placed, when set above 0), so tag length + 2 × Extension must reach that: at tag length 3, Extension 3 for human or mouse, 2 for yeast or E. coli; otherwise no tag places and there is no call (reason tags_too_short). A FASTA file, here or as Protein database, is indexed with a minimum length that grows with its size (8 for a human-sized one, 4 for a few proteins). Shortest tag placed sets that length; it is in Advanced, group “Placement, advanced”, which is under Other analyses in every workflow but Mass-shift survey. Extension is not raised for a FASTA file, and a run on it that places nothing gives no tags_too_short reason.'
    }
  },
  census_ids: {
    section: 'Identifiability',
    label: 'Identifications',
    depends: [CENSUS_OFF],
    help: {
      text: 'Identifications of the same run (idXML or mzid) for the census: each spectrum is then marked identified, not identified or unknown. Needs q-values, unless Accept hits (Advanced) is threshold or all.'
    }
  },
  census_ids_fdr: {
    section: 'Identifiability',
    label: 'ID q-value',
    depends: [CENSUS_OFF, IDS_OFF, { on: 'census_ids_accept', when: { census_ids_accept: { is: ['qvalue'] } }, say: 'Accept hits set to q-value', note: 'only read when hits are accepted by q-value' }],
    help: {
      text: 'The q-value a target hit needs for its spectrum to count as identified in the census.'
    }
  },
  census_out: {
    section: 'Identifiability',
    help: {
      text: 'Write a census: one row for every MS2 spectrum read, tagged or not, and a run summary. By default next to the tags file, ending in .census.tsv (auto). A status in the census is not a quality call.'
    }
  },
  census_summary_out: {
    section: 'Identifiability',
    help: {
      text: 'Where the census run summary goes; it turns the census on too. By default next to the tags file, ending in .census_summary.tsv.'
    }
  },
  delta_counts_out: {
    section: 'Mass-shift survey',
    experimental: true,
    depends: [DELTA_OFF],
    help: {
      text: 'An accounting of the mass-shift survey: how many MS2 spectra reach each step, with sum checks.'
    }
  },
  delta_loc_min_evidence: {
    section: 'Mass-shift survey, advanced',
    experimental: true,
    depends: [DELTA_OFF],
    help: {
      text: 'How much more evidence the best site needs than the next one before a mass shift counts as localized by the fragments.'
    }
  },
  delta_loc_null: {
    section: 'Mass-shift survey, advanced',
    experimental: true,
    depends: [DELTA_OFF],
    help: {
      text: 'Repeat the localization on peaks moved by this many m/z units, to see how often a site is found by chance.'
    }
  },
  delta_spectra_out: {
    section: 'Mass-shift survey',
    experimental: true,
    depends: [DELTA_OFF],
    help: {
      text: 'One line per spectrum behind the mass-shift survey: the shift, its row, peptide, site and provenance, for comparison with a search engine.'
    }
  },
  qc_out: {
    section: 'Run QC',
    label: 'QC report',
    help: {
      text: 'A run QC report: spectra per MS level and analyser, resolution, precursor charges, isobaric reporters, SILAC labels (experimental; TSV reports only), tag yield and redundancy.'
    }
  },
  qc_psm_calibration: {
    section: 'Run QC',
    experimental: true,
    // The CLI warns and ignores it with an .mzQC report (TSV only).
    depends: [
      { on: 'qc_out', note: 'only the QC report holds the estimate' },
      { on: 'qc_out', replaced: true, when: { qc_out: { endsWith: ['.mzqc'] } }, say: 'QC report saved as .tsv', note: 'an .mzQC report holds no PSM estimate' }
    ],
    help: {
      text: 'Estimates how many MS2 spectra a search would identify, from a calibration table of your own, made by tools/psm_anchor.py from a few runs of the same lab and instrument that a search engine identified. FASTag ships no calibration: a level does not carry over between labs. TSV QC reports only.'
    }
  },
  // 1.20.1 (G14): a CLI provenance file; the app keeps its own History record.
  params_out: {
    hidden: 'set by the app on every run (1.21): the parameters beside the tags table, <name>.params.ini',
    help: {
      text: 'Write the parameters a run used as an INI file that FASTag can read back. The app writes one beside the tags table of every run.'
    }
  },
  census_ids_accept: {
    section: 'Identifiability, advanced',
    depends: [CENSUS_OFF, IDS_OFF],
    help: {
      text: 'Which hits of the identification file mark a spectrum identified: those passing a q-value, those the file marks as passing its own threshold (Mascot), or every target hit.'
    }
  },
  census_ids_exact: {
    section: 'Identifiability, advanced',
    depends: [CENSUS_OFF, IDS_OFF],
    help: {
      text: 'Join the identifications one to one: exact spectrum ids only, and refuse a file that does not belong to this run.'
    }
  },
  census_mirror_check: {
    section: 'Identifiability, advanced',
    depends: [CENSUS_OFF, { on: 'fasta', note: 'the database gives the tags their orientation' }],
    help: {
      text: 'With a database: when two tags of a spectrum read the same residues as mirror images (a near-palindromic stretch read once as a y and once as a b series), count the residues covered as a lower bound instead of counting them twice. Experimental: off by default until tested on held-out data.'
    }
  },
  census_score: {
    section: 'Identifiability',
    label: 'Identifiability score',
    depends: [CENSUS_OFF],
    help: {
      text: 'Add an identifiability score to the census: a ranking of the MS2 spectra by how likely a standard database search identifies them. Experimental: not validated on held-out data. Not a quality call.'
    }
  },
  census_sorted_out: {
    section: 'Identifiability',
    depends: [CENSUS_OFF, { on: 'census_score', note: 'the table is ordered by the identifiability score' }],
    help: {
      text: 'The census rows ordered by the identifiability score, highest first.'
    }
  },
  census_triage_evalue: {
    section: 'Identifiability',
    label: 'Triage E-value',
    depends: [CENSUS_OFF, IDS_OFF],
    help: {
      text: 'The E-value at or below which an unidentified spectrum with a tag is marked for a second look in the census. It is a threshold, not a quality call.'
    }
  },
  charge_max: {
    section: 'Charge and ions',
    depends: [CHARGES_TRIED],
    help: {
      text: 'The highest charge tried for a precursor without a charge, when it is not tagged as 2+.'
    }
  },
  charge_min: {
    section: 'Charge and ions',
    depends: [CHARGES_TRIED],
    help: {
      text: 'The lowest charge tried for a precursor without a charge, when it is not tagged as 2+, and by the charge check. 1 lets the charge check test 1+ too.'
    }
  },
  check_header_charge: {
    section: 'Sampling and checks',
    experimental: true,
    help: {
      text: "Checks the precursor charge the file gives. It is checked against the isotope spacing of the precursor in the preceding MS1 scan and against its fragment pairs: off, warn (report disagreements only) or both (tag a disagreeing spectrum under the file's charge and under the charge the check found). Experimental."
    }
  },
  check_header_out: {
    section: 'Sampling and checks',
    depends: [HEADER_CHECK_OFF],
    experimental: true,
    help: {
      text: 'Where the header charge check writes one row per spectrum with a given charge: the given charge, the supported charge, the evidence and the verdict.'
    }
  },
  // 1.21: one option (-complement_tolerance, -complement_tol_factor and
  // -complement_tolerance_unit until 1.20).
  complement_window: {
    section: 'Complement pairs',
    label: 'Complement window',
    keywords: 'complement_tolerance complement_tol_factor complement_tolerance_unit',
    help: {
      text: 'The mass window for a complement partner: a width in Da (0.02Da), a multiple of the fragment tolerance (0.5fragment), or auto, measured on the run from the complement pairs of confident tags (auto:0.03Da sets the width it falls back to and never goes below). Empty: 0.02 Da, and auto at a fragment tolerance in Da.',
      tip: 'Auto is validated: its third held-out test passed (+3.3 points of correct rank-1 tags on ion trap, not worse on timsTOF); the first, with an earlier estimator, failed, and the second was inconclusive.'
    }
  },
  digest_quality: {
    section: 'Digest and labels',
    experimental: true,
    depends: [DIGEST_OFF],
    help: {
      text: 'Add missed-cleavage and non-specific-end measurements for one enzyme (or the call: auto) to the digest report. Experimental.'
    }
  },
  dump_spectrum: {
    hidden: 'spectrum dump for programs; prints JSON lines and exits',
    help: {
      text: 'Print the peaks FASTag tags in one spectrum and exit. It writes no output file and is for other programs.'
    }
  },
  fasta_out: {
    section: 'Shortlist',
    help: {
      text: 'Write a smaller FASTA with the proteins of the shortlist, for a database search. For Sage and Comet no decoys are added (the engine makes them); for MSFragger, FASTag appends reversed rev_ decoys. When it would hold no protein, it is not written and the run fails with exit code 13.'
    }
  },
  ion_series: {
    section: 'Charge and ions',
    choices: ['by', 'cz', 'auto'],
    help: {
      text: 'Read the spectra as b/y ions (the default), as c/z ions of ETD or ECD, or choose per spectrum from its activation (“auto”).'
    }
  },
  ion_series_hybrid: {
    section: 'Charge and ions',
    depends: [{ on: 'ion_series', when: { ion_series: { is: ['auto'] } }, say: 'Ion series set to “auto”', note: 'only read when the ion series follows each spectrum\'s activation' }],
    experimental: true,
    help: {
      text: 'Under Ion series “auto”: read hybrid EThcD/ETciD spectra as b/y ions (the default) or tag them twice, as b/y and as c/z ions, and merge the rows (“both”). Experimental; passed its held-out test (5 projects: +43 points of identified spectra with a correct tag, 1.6x CPU time).'
    }
  },
  precursor_isotope_errors: {
    section: 'Charge and ions',
    help: {
      text: 'Also consider precursor masses lowered by one or more isotope spacings (1.00336 Da each), for precursors picked on the wrong isotope peak. Needs a fragment tolerance below 0.05 Da.'
    }
  },
  pick_profile: {
    section: 'Peaks',
    choices: ['legacy', 'off'],
    help: {
      text: 'Centroid profile MS2 spectra before tagging. By default only mzPeak input is centroided (as in 1.11); off never centroids. Spectra that are already centroided are never picked again.'
    }
  },
  data_paths: {
    hidden: 'capability check for the app; prints JSON and exits',
    help: {
      text: 'Print the folders this FASTag reads its shipped data from and exit. It writes no output file; the app reads it before a run.'
    }
  },
  qc_read: {
    hidden: 'reader for the app; prints the run QC of an mzQC file and exits',
    help: {
      text: 'Print the run QC of an mzQC file as the rows of the QC report and exit. The app reads a run QC report saved as .mzQC with it.'
    }
  },
  qc_merge: {
    hidden: 'command-line mode: combines mzQC files and tags nothing',
    help: {
      text: 'Combine the run QC of several runs (.mzQC files) into one mzQC file with a set summary, or a comparison table. On the command line only; it tags nothing.'
    }
  },
  qc_merge_out: {
    hidden: 'output of the command-line QC merge mode',
    help: { text: 'When combining mzQC files: the combined mzQC file (every run, and the five-number summary of each metric across the runs).' }
  },
  qc_merge_tsv: {
    hidden: 'output of the command-line QC merge mode',
    help: { text: 'When combining mzQC files: a table with one row per metric and one column per run, then the summary across the runs.' }
  },
  qc_monitor: {
    section: 'Run QC',
    label: 'Acquisition monitor',
    // The CLI refuses it without a TSV report beside a tags table (FASTag.cpp: "For mzQC monitoring omit -out").
    depends: MONITOR_NEEDS,
    help: {
      text: 'Add how the run went over time to the QC report: MS2 spectra and tag yield per minute, drops of the MS1 total ion current, gaps between MS1 scans and the mass error of a reference ion. Needs every spectrum read.',
      tip: 'The thresholds are exploratory: a drop or a gap is a place to look, not a fault found.'
    }
  },
  qc_no_silac: {
    section: 'Run QC',
    label: 'Leave out the SILAC call',
    // The CLI reads it only for a QC report that holds the call (FASTag.cpp: the IgnoredOption row of qc_no_silac):
    // a .tsv report (an .mzQC beside the tags has no SILAC rows), and no subsample.
    depends: [
      { on: 'qc_out', note: 'only the QC report holds the SILAC call' },
      { on: 'qc_out', replaced: true, when: { qc_out: { endsWith: ['.mzqc'] } }, say: 'QC report saved as .tsv', note: 'an .mzQC report beside the tags holds no SILAC call' },
      { on: 'subsample', replaced: true, note: 'a subsample gives no SILAC call' }
    ],
    help: {
      text: 'Leave out the experimental SILAC call of the QC report: its two rows read n/a, and FASTag skips the second read of every MS1 spectrum the call needs (about a second per Orbitrap RAW file).'
    }
  },
  qc_ms1_ref: {
    section: 'Run QC',
    label: 'MS1 reference m/z',
    depends: [MONITOR_OFF, ...MONITOR_NEEDS],
    help: { text: 'Acquisition monitor: the m/z of an MS1 ion expected in every run, for its mass error. 0 leaves it out.', tip: '445.120025 (polysiloxane) is common in nano-ESI; use it only when the ion is expected.' }
  },
  qc_ms2_ref: {
    section: 'Run QC',
    label: 'MS2 reference m/z',
    depends: [MONITOR_OFF, ...MONITOR_NEEDS],
    help: { text: 'Acquisition monitor: the m/z of an MS2 ion expected in the run, for its mass error (by default the y1 ion of lysine). 0 leaves it out.' }
  },
  qc_dips_out: {
    hidden: 'command-line only: the drop table and the peer runs of the acquisition monitor (doc/QC-MONITOR.md)',
    help: { text: 'QC monitor: a table with one line per dip of the MS1 total ion current, with the tag yield beside it.' }
  },
  qc_dip_min_s: {
    section: 'Run QC',
    label: 'Shortest TIC drop',
    depends: [MONITOR_OFF, ...MONITOR_NEEDS],
    help: { text: 'Acquisition monitor: the shortest drop of the MS1 total ion current that counts, in seconds.' }
  },
  qc_dip_trim_pct: {
    section: 'Run QC',
    label: 'Run ends left out',
    depends: [MONITOR_OFF, ...MONITOR_NEEDS],
    help: { text: 'Acquisition monitor: the share of the run left out at its start and at its end when looking for drops, in percent (0 to below 50).' }
  },
  qc_dip_refs: {
    hidden: 'command-line only: the drop table and the peer runs of the acquisition monitor (doc/QC-MONITOR.md)',
    help: { text: 'QC monitor: dip tables of other runs with the same instrument and method. A long dip that recurs in them is not counted as an alert.' }
  },
  probe_input: {
    hidden: 'metadata probe for programs; prints JSON lines and exits',
    help: {
      text: 'Print what a spectra file contains (instrument, activation, spectrum counts, profile or centroided) and exit. It writes no output file and is for other programs.'
    }
  },
  search_config_out: {
    section: 'Shortlist',
    help: {
      text: 'Write search-engine settings (Sage, Comet, or MSFragger, experimental) for the smaller FASTA.'
    }
  },
  search_config_template: {
    section: 'Search configuration',
    depends: [SEARCH_OFF, { on: 'search_engine', when: { search_engine: { is: ['comet'] } }, say: 'Search engine set to Comet', note: 'a Sage or MSFragger configuration is written complete' }],
    help: {
      text: 'For Comet only: your comet.params (comet -p writes one). The written settings are merged into it, giving a complete file; without it FASTag writes a fragment of the managed keys to merge by hand.'
    }
  },
  search_decoy_prefix: {
    section: 'Search configuration',
    depends: [SEARCH_OFF],
    help: {
      text: 'The decoy prefix the search engine uses. Empty means the engine default.'
    }
  },
  search_engine: {
    section: 'Shortlist',
    label: 'Search engine',
    depends: [SEARCH_OFF],
    help: {
      text: 'The search engine the settings are written for: Sage, Comet or MSFragger (experimental; needs decoys in the database). The shortlist recipe at E-value 10 (tag length 4, extension 6, at least 1 spectrum per protein, gapped placements, shortest placed tag 6, 2 missed cleavages; until 1.20 FASTag applied it to every tryptic shortlist run) is not validated with MSFragger: it passed the second held-out test and failed the third. The Database reduction workflow sends the recipe at E-value 100 for every engine and protease. MSFragger mass calibration (calibrate_mass 2) failed its held-out test and is not exported.'
    }
  },
  search_isotope_errors: {
    section: 'Search configuration',
    unset: { value: '-1', placeholder: 'engine default' },
    depends: [SEARCH_OFF],
    help: {
      text: 'How many precursor isotope errors the search engine should consider; -1 leaves it to the engine: none for Sage and Comet, up to 3 for MSFragger.'
    }
  },
  search_missed_cleavages: {
    section: 'Search configuration',
    unset: { value: '-1', placeholder: 'engine default' },
    depends: [SEARCH_OFF],
    help: {
      text: 'How many missed cleavages the search engine should allow; -1 leaves it to the engine: the tag placement setting for Sage and Comet, 2 for MSFragger with trypsin.'
    }
  },
  search_nterm_acetyl: {
    section: 'Search configuration',
    depends: [SEARCH_OFF],
    help: {
      text: 'Whether protein N-terminal acetylation is written into the search settings as a variable modification; "engine" means yes for MSFragger and no for Sage and Comet.'
    }
  },
  search_precursor_tolerance: {
    section: 'Search configuration',
    unset: { value: '-1', placeholder: 'engine default' },
    unit: 'search_precursor_unit',
    depends: [SEARCH_OFF],
    help: {
      text: 'The precursor tolerance written into the search settings; -1 leaves it to the engine: 10, or 20 ppm for MSFragger.'
    }
  },
  search_precursor_unit: {
    section: 'Search configuration',
    help: {
      text: 'The unit of that precursor tolerance.'
    }
  },
  shortlist_background: {
    section: 'Shortlist',
    label: 'Background proteins',
    depends: [{ on: 'fasta_out', note: 'only the reduced FASTA uses it' }],
    help: {
      text: 'Proteins that are always added to the smaller FASTA, such as the host proteome or contaminants.'
    }
  },
  shortlist_decoy_affix: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_READ],
    help: {
      text: 'The name prefixes and suffixes that mark a decoy entry; decoys never enter the shortlist.'
    }
  },
  shortlist_force: {
    section: 'Shortlist, advanced',
    // FASTag.cpp: read for the reduced FASTA and the search configuration only.
    depends: [{ on: ['fasta_out', 'search_config_out'], note: 'only the reduced FASTA and the search configuration use it' }],
    help: {
      text: 'Write the smaller FASTA and the search settings even when the protease of the run does not fit tryptic placement.'
    }
  },
  // 1.21 (Q21): a flag; -tolerance_by_analyzer off until 1.20.
  uniform_tolerance: {
    section: 'Fragment tolerance by analyser',
    label: 'One tolerance for every analyser',
    keywords: 'tolerance_by_analyzer',
    help: {
      text: 'Tags every MS2 spectrum with the fragment tolerance, ion-trap spectra included, as before 1.15.5. Off (the default) tags each spectrum with the tolerance of its analyser: ion-trap spectra with the ion-trap tolerance (0.5 Da) and a complement window measured on them, Orbitrap and TOF spectra with the fragment tolerance.'
    }
  },
  fragment_tolerance_itms: {
    section: 'Fragment tolerance by analyser',
    label: 'Ion-trap fragment tolerance (Da)',
    depends: [{ on: 'uniform_tolerance', replaced: true, say: 'One tolerance for every analyser off', note: 'with one tolerance for every analyser, every spectrum uses the fragment tolerance' }],
    help: {
      text: 'Fragment tolerance (Da) of ion-trap MS2 spectra when tolerances follow the analyser.'
    }
  },
  preset: {
    hidden: '1.21 option, not in the form: each workflow sends its preset\'s values itself (setup/tasks.ts)',
    help: {
      text: 'The settings of an app workflow, for each of its options a run does not give.'
    }
  },
  shortlist_protease: {
    section: 'Shortlist',
    label: 'Protease',
    experimental: true,
    depends: [SHORTLIST_OFF],
    help: {
      text: 'The cleavage rule the shortlist places tags with: trypsin (as in 1.12), the protease the run calls (auto), a named protease, or none (unspecific). Experimental; auto passed its held-out test (9 runs, 5 proteases: median protein recall 0.25 against the full search, +0.12 over the trypsin shortlist); a named rule and unspecific have no held-out test. The Asp-N call of auto and its semi-specific export are not validated: their held-out test failed on one criterion only, an empty trypsin comparison export (+0.37 protein recall over the trypsin shortlist, Asp-N called in 11 of 12 Asp-N runs). It has no second test: PRIDE has no unused eligible Asp-N project. With a protease other than trypsin only exact placements count; gapped placements are ignored.'
    }
  },
  shortlist_specificity: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_OFF, NOT_TRYPSIN],
    // '' (Automatic) is not sent: the CLI then chooses (full, but semi for a
    // run Auto calls Asp-N). An explicit full is sent, and the CLI keeps it.
    choices: ['', 'full', 'semi', 'none'],
    override: { default: '' },
    help: {
      text: 'How many window ends must be cleavage sites of the protease rule: both (full), one (semi) or none. Automatic is full, except that a run the Auto protease calls Asp-N is placed and exported semi-specific (not validated: its held-out test failed, see Protease). Choose Full to keep full specificity for such a run too.'
    }
  },
  shortlist_gapped: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_READ, TRYPSIN_ONLY],
    help: {
      text: 'Let placements with one mismatched flank count for the shortlist (On), or only exact ones (Off). Recipe, FASTag\'s default, is On only under its Database reduction preset, which the app does not send: here it is Off, and Database reduction sets On. Only with trypsin: with another protease gapped placements are ignored.'
    }
  },
  shortlist_max_evalue: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_READ],
    help: {
      text: 'The E-value a tag needs for its placements to count for the shortlist. Database reduction sets 100, as for a metaproteome database (held-out test: 96 % of the full-search peptides kept with 23 % of an 870k-protein database).'
    }
  },
  shortlist_min_spectra: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_READ],
    help: {
      text: 'How many spectra a protein needs to stay on the shortlist.'
    }
  },
  shortlist_out: {
    section: 'Shortlist',
    help: {
      text: 'Write a ranked list of the proteins the tags were placed on. It narrows a later database search; it is not an identification and has no FDR control.'
    }
  },
  shortlist_parsimony: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_READ],
    help: {
      text: 'Whether proteins whose spectra a higher-ranked protein already has are dropped from the shortlist.'
    }
  },
  shortlist_top: {
    section: 'Shortlist, advanced',
    depends: [SHORTLIST_READ],
    help: {
      text: 'Keep at most this many proteins on the shortlist. 0 means no limit.'
    }
  },
  species_call: {
    section: 'Species',
    label: 'Presence call',
    experimental: true,
    depends: [SPECIES_OFF],
    choices: ['none', 'decoy'],
    help: {
      text: 'Call each taxon of the species report present, no call or not detected (experimental). Decoy compares its evidence with decoy tags; None only ranks the taxa.',
      tip: 'The decision settings are provisional. These calls and their decoy q-values are not calibrated error guarantees; not detected never proves biological absence.'
    }
  },
  species_call_params: {
    section: 'Species, advanced',
    depends: [SPECIES_OFF, CALL_OFF],
    help: {
      text: 'A file with the decision settings of the organism call. By default the one in the taxonomy folder.'
    }
  },
  species_orientation: {
    section: 'Species, advanced',
    depends: [SPECIES_OFF],
    help: {
      text: 'Look up each tag in the species index as written (the default) or also reversed. When reversed readings are used, the log p-value and q-value columns are NA.',
      tip: 'The optional decoy-based calls and decoy q-values remain experimental and uncalibrated.'
    }
  },
  unknown_charge: {
    section: 'Charge and ions',
    help: {
      text: 'How a precursor whose charge the file does not give is tagged: as 2+ (the default, as before 1.12) or at each possible charge. A charge given in the file is never replaced (the experimental header charge check in both mode can add a second charge).'
    }
  }
}
