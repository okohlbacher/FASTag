# FASTag GUI: workflow-based Setup (spec)

Status: design spec of 2026-11-19 (branch `feat/gui-workflows`), kept as the
reference for the workflows, their values and the Advanced layout of the
desktop app. It merged three proposals (workflows, peer tools, adversarial
critique); decisions on conflicts are marked **Decision**. The Setup wizard
(doc/GUI-SETUP-WIZARD.md, 2026-11-23) replaced the cards of section 3.

The lists marked *generated* are written from the app's own tables
(`tasks.ts`, `presets.ts`, `products.ts`, `paramLayout.ts`, `paramUi.ts`) by
`gui/src/help/workflowsDoc.test.ts`, which fails in `npm test` when they no
longer match the app. To refresh them, run
`UPDATE_DOCS=1 npx vitest run src/help/workflowsDoc.test.ts` in `gui/`.

<!-- generated:param-count -->
The manifest (`gui/src/params.generated.json`, written from FASTag's own parameter list by `npm run params`) has 211 parameters: 165 in the form, in 30 groups (the Advanced headings), and 46 not in the form. A run sends the 66 parameters the form had before the workflows (`ALWAYS_SENT` in `paramLayout.ts`) at their value unless they are inert (a setting whose prerequisite is off), every other one only when it differs from FASTag's default.
<!-- /generated:param-count -->

## 0. Principles

1. Setup reads top to bottom: **Input -> Workflow -> Settings -> Outputs ->
   Run**, then **Results**. This matches SearchGUI, PEAKS, FragPipe and
   MaxQuant: the files come first, because defaults can depend on the data.
2. A workflow is a named preset. Its values are a diff over the CLI defaults.
   It shows only the fields that a typical user changes for that question
   (2 to 5). Everything else is under one collapsed **Advanced** disclosure.
3. Products are checkboxes with derived file names. There is no free path
   field per output.
4. Dependencies are wiring, not choices. Example: checking "Mass-shift
   table" also checks the placements file (greyed, with the reason). No
   field exists only to enable another field.
5. Every parameter can be reached from every run workflow, through Advanced
   or the parameter search (Cmd+K). Hiding is only for boilerplate, options
   the GUI manages itself, and options removed from the CLI.

## 1. Workflows (task chooser)

Step 1 (Task) shows the seven run workflows as tiles in three groups (Look at
the tags; Learn about the sample; Check run quality), in this order
(*generated*, `TILE_ORDER` in `tasks.ts`). "Open results" is not a tile; see
the Decision at the end of this section.

<!-- generated:tiles -->
| Tile (in step 1 order) | # | Group | Blurb |
|---|---|---|---|
| **Generate tags** (selected at start, “Start here”) | W1 | Look at the tags | Sequence tags from every spectrum, with per-residue confidence, for de novo assembly and export. |
| **Characterize a run** | W7 | Learn about the sample | Protease, labels, alkylation, glycopeptides and species, from all spectra. |
| **Species** | W4 | Learn about the sample | Which taxa the sample contains, from the bundled taxonomy index. No FASTA needed. |
| **Mass-shift survey** | W3 | Learn about the sample | Blind modification search: mass shifts between tags and a protein database (your FASTA or a shipped proteome), with sites and Unimod names, and the mass shifts by residue. |
| **Database reduction** | W5 | Learn about the sample | A protein shortlist, a reduced FASTA and a Sage, Comet or MSFragger configuration for your search. |
| **Run QC** | W2 | Check run quality | QC of one run: MS/MS counts and resolution by analyser, charges, isobaric kit, tag yield and instrument. |
| **Identifiability triage** | W6 | Check run quality | Rank MS/MS spectra by how identifiable they are (experimental score), and mark those your search identified. |
<!-- /generated:tiles -->

The table below numbers the workflows W1 to W7, as the rest of this spec does.

| # | Workflow (label) | Purpose | Required inputs | Outputs, on by default (off) | Results tabs opened |
|---|---|---|---|---|---|
| W1 | **Generate tags** (selected at start) | Sequence tags from every spectrum, with per-residue confidence, for de novo assembly and export. | spectra | tags.tsv (spectra with tags .mzML) | Overview, Tags, Spectrum |
| W2 | **Run QC** | QC of one run: MS/MS counts and resolution by analyser, charges, isobaric kit (one call, with the count of each reporter channel), tag yield, instrument, serial and start time. | spectra | qc.tsv; tags.tsv (always) | Overview, QC, Tags, Spectrum |
| W3 | **Mass-shift survey** (blind modification search) | Mass shifts between tags and a protein database (your FASTA or a shipped proteome): a frequency table, sites and Unimod names, and the mass shifts by residue. | spectra; a protein database choice: FASTA, shipped proteome or none (tags only, the shift reports off) | recon.tsv, delta.tsv, delta_spectra.tsv, delta_counts.tsv (massgap.tsv, recon_id.mzTab) | Overview, Mass shifts, Tags, Spectrum |
| W4 | **Species** | Which taxa the sample contains, from the bundled taxonomy index. No FASTA needed. | spectra | species.tsv | Overview, Species, Tags, Spectrum |
| W5 | **Database reduction** | A protein shortlist, a reduced FASTA and a Sage, Comet or MSFragger configuration for your search. | spectra, protein FASTA | shortlist.tsv, reduced.fasta, engine config | Overview, Shortlist, Tags, Spectrum |
| W6 | **Identifiability triage** | Rank MS/MS spectra by how identifiable they are (experimental score), and mark those your search identified. | spectra (IDs optional) | census.tsv, census_summary.tsv, census_sorted.tsv | Overview, Triage, Tags, Spectrum |
| W7 | **Characterize a run** | Protease, isobaric and SILAC labels, alkylation, glycopeptides and species, from all spectra. | spectra | digest.tsv, label.tsv, alkylation.tsv, glyco.tsv, species.tsv | Overview, Digest, Species, Glyco, Tags, Spectrum |

- **Tabs.** Every run writes its tags table, so Tags and Spectrum follow
  the workflow's own tabs in every workflow (results/ResultTabs.tsx
  WORKFLOW_TABS). A tab is shown only when its file exists, and Spectrum
  only with a CLI that has -dump_spectrum, beside the Tags table or the
  Triage ranking.
- **Batch.** Batch is an input mode of every run workflow, not a separate
  workflow: step 2 (Inputs) has a **One file | Batch** switch. Batch mode
  shows "Add files… / Add folder…", an output folder, and an **SDRF file
  (optional)** field. Results open on the Batch view: one row per file, the
  workflow's key columns, and the SDRF check. The top-level Batch view stays
  as the queue and summary view. Identifications (`census_ids`) are disabled
  in Batch mode: one file of identifications cannot belong to every input.
  Batch mode is described for users in doc/MANUAL.md, section 5.
  **Decision:** batch is an input mode, as in FragPipe and MaxQuant. A
  separate W8 duplicated W2 and W7 and gave a single-file `-out` in a batch.
- **Open results.** Open earlier results from the header (Results > Open…,
  File > Open) and from "Open results…" in the page header of every
  Setup step. It is not a card.
  **Decision:** it is navigation, not a run.
- **Task IDs.** New IDs: `run-qc`, `mass-shift`, `species`, `db-reduction`,
  `triage`. The IDs `export-tags` and `characterize` stay. Saved presets
  with `batch-qc` load as `characterize` in Batch mode; presets with
  `open-results` load as `export-tags`.
- **Species and Database reduction stay separate.** Species needs no FASTA
  and answers "what is in it". Database reduction needs a FASTA and hands
  off to a search engine. Merging them would make the database "optional
  but required for half the outputs".
- **No "Custom" workflow.** Any workflow plus Advanced reaches every option.
  Editing a value marks the workflow "(modified)", and "Save as preset…"
  keeps it.

### Values each workflow sets (diff over CLI defaults)

| Workflow | Values |
|---|---|
| all run workflows | `threads 0` (half the logical cores, FASTag's effective default: it puts 0 on argv; the manifest lists 1, inherited), `progress true` |
| W1 | `res_conf true`, `extension 3` (a seed of 3 grows to 9 residues, so the assembly reads of 8+ residues are not empty) |
| W2 | `qc_out` |
| W3 | `recon_out`, `delta_out`, `delta_spectra_out`, `delta_counts_out`, `extension 3` |
| W4 | `species true`, `extension 2` (validated in the paper: seed 3 + 2 x 2 = k 7) |
| W5 | `shortlist_out`, `fasta_out`, `search_config_out`, plus the shortlist recipe of doc/SHORTLIST.md: `tag_length 4`, `extension 6`, `shortlist_min_spectra 1`, `shortlist_gapped true`, `recon_min_length 6`, `shortlist_max_evalue 100`, `recon_missed_cleavages 2` (from 1.16.2; 1.16.1 and earlier sent `extension 3` at tag length 3; E-value 100 from 1.16.4, the value of the metaproteome held-out PASS, 10 before; with MSFragger, trypsin and the search configuration on, the form shows the CLI's recipe value 10). The recipe is **not validated**: with MSFragger and the tryptic shortlist it passed its second held-out test and failed the third. The GUI sets it for every engine and protease as its default recipe, and the workflow help says so. |
| W6 | `census true`, `census_score true`, `census_sorted_out` |
| W7 | `digest_out`, `label_out`, `alkylation_out`, `glyco true`, `species true`, `extension 2`; all spectra (no `subsample_fraction`). From 1.16 the alkylation report is on and every spectrum is read: the report needs no database (its call is read off the tags), and on all spectra at extension 2 enough cysteines vote (PXD000001: methylthio, 52 of 69 votes), where 10 % of the spectra (the earlier default) gave 8 votes and no call. Before 1.16 it placed on the shipped human proteome, which needs tags of 8+ residues. |

## 2. Parameters per workflow

### 2.1 Common block (Inputs › About these spectra, the same in every run workflow)

| Field | Params | One-line help |
|---|---|---|
| Instrument | `fragment_tolerance`, `fragment_tolerance_unit`, `ion_series`, `ion_series_hybrid` | Sets the fragment tolerance for your analyser, its unit, the ion series and how hybrid spectra are read; the presets are listed below. |
| Fixed modifications | `fixed_modifications` | Modifications on every such residue. Remove Carbamidomethyl (C) if cysteines were not alkylated; add TMT for labelled runs. |

The Instrument presets (*generated*, `INSTRUMENTS` in `presets.ts`;
"unvalidated" ones are not validated against the paper's benchmark and say
so where they are offered):

<!-- generated:presets -->
- Orbitrap/TOF HCD 20 ppm: b/y ions
- Orbitrap ETD 20 ppm (unvalidated): c/z ions for electron-activated spectra (`ion_series auto`), hybrid spectra as b/y
- Orbitrap EThcD 20 ppm (unvalidated): c/z ions for electron-activated spectra (`ion_series auto`), hybrid spectra as b/y and c/z (`ion_series_hybrid both`)
- Ion trap CID 0.5 Da: b/y ions
- timsTOF 30 ppm (unvalidated): b/y ions
- Astral 20 ppm (unvalidated): b/y ions
- Custom: the tolerance and its unit as fields
<!-- /generated:presets -->

- The Instrument preset is matched by value: 20 ppm with b/y ions shows
  "Orbitrap/TOF HCD", not "custom" (Astral at 20 ppm has the same values:
  it shows as Astral when chosen, else as Orbitrap/TOF HCD).
- While `tolerance_by_analyzer` is on (the default; Advanced › Fragment
  tolerance by analyser), ion-trap MS2 that the file marks as such is
  tagged at the ion-trap tolerance (`fragment_tolerance_itms`, 0.5 Da by
  default) whatever the preset; the preset's tolerance applies to every
  other spectrum and to the placement and mass-shift reports. With it off,
  the preset's tolerance applies to every spectrum.
- Custom shows the value and unit fields inline.
- The tolerance preset is removed from the Run bar.

### 2.2 Inputs and settings per workflow

Step 2 (Inputs) asks for the spectra, the workflow's required inputs and,
under **Add optional input**, its optional ones; **About these spectra**
holds the Instrument, Fixed modifications and the workflow's own sample
settings. Step 3 (Settings) shows only the workflow's basic settings; every
other option is under Advanced. *Generated* from `tasks.ts` (`about`,
`required`, `optionalInputs`, `basic`):

<!-- generated:settings -->
| W | Workflow | Inputs › About these spectra (besides Instrument, Fixed modifications) | Required inputs | Optional inputs | Settings (step 3) |
|---|---|---|---|---|---|
| W1 | Generate tags | – | – | Filter database (`fasta`), Entrapment database (`entrapment_fasta`) | Seed length (`tag_length`), Extension (`extension`), E-value cutoff (`max_evalue`), Tags per spectrum (`max_tags`), Per-residue confidence (`res_conf`) |
| W2 | Run QC | – | – | – | Spectra to read (`subsample_fraction`) |
| W3 | Mass-shift survey | – | Protein database, one choice: your FASTA (`recon_fasta`), a shipped proteome (`recon_proteome`) or none (tags only) | Filter database (`fasta`) | Extension (`extension`), Missed cleavages (`recon_missed_cleavages`) |
| W4 | Species | – | – | Species reference index (`taxdb`) | Report rank (`species_rank`), Spectra to read (`subsample_fraction`) |
| W5 | Database reduction | Search engine (`search_engine`), Comet template (`search_config_template`), Protease (`shortlist_protease`) | Protein database (`recon_fasta`) | Background proteins (`shortlist_background`) | Variable modifications (`variable_modifications`) |
| W6 | Identifiability triage | – | – | Identifications (`census_ids`) | ID q-value (`census_ids_fdr`), Triage E-value (`census_triage_evalue`) |
| W7 | Characterize a run | – | – | Species reference index (`taxdb`) | Spectra to read (`subsample_fraction`) |
<!-- /generated:settings -->

- W3 asks for the protein database as one required choice: your FASTA, a
  shipped proteome or None (tags only; the shift reports off). A Filter
  database stands in for the Protein database in W3 and W5 (`STANDS_IN` in
  `setup/inputs.ts`; FASTag takes `-recon_fasta` or `-fasta`).
- W6: ID q-value (`census_ids_fdr`) and Triage E-value
  (`census_triage_evalue`) act only on identifications: until
  Identifications (`census_ids`) are added in Inputs, Settings says that
  they wait for them, with **Add Identifications** (it opens the input on
  Inputs). In Batch mode it says that Batch mode does not take them.
- W4: Spectra to read is a share, 0 = all (the default). W7 reads all
  spectra; a share reads faster, but too few cysteines may vote for an
  alkylation call.
- W5: the shortlist recipe values (section 1) are workflow values, not
  basic fields; Advanced › Shortlist, advanced shows them.

### 2.3 Outputs & run (step 4, per workflow)

The step has two fields:

- **Output folder.** Defaults to the input's folder.
- **Run name.** The stem; defaults to the input name.

Below them is a checklist of products. Each row is "Label -> stem.suffix" in
grey monospace, with "Change…" behind a small link. The list holds the
workflow's products from section 1, followed by its tags-table columns:

- W1: ProForma column (`proforma`), USI column (`usi_collection`, which asks
  for the PRIDE accession), Spectra with tags (`out_spectra`).
- The tags table (`out`) is always written because the CLI needs it. Outside
  W1 it shows as a checked, greyed row: "Tags table (always written)".

Wiring rules (the checkbox drives the boolean; there is no separate field):

| Checked output | Also set or required |
|---|---|
| species.tsv | `species true` |
| glyco.tsv | `glyco true` |
| any census_* | `census true` |
| census_sorted.tsv | `census_score true` |
| delta.tsv, massgap.tsv, recon_id.mzTab | recon.tsv checked and greyed ("needed by …") |
| delta_spectra.tsv, delta_counts.tsv | delta.tsv |
| shortlist, reduced FASTA, engine config | Protein database required |
| check_header.tsv | `check_header_charge` set |

### 2.4 Advanced (one disclosure, collapsed; header "Advanced (n changed)")

Order inside Advanced:

1. **This workflow's groups** (section 4), open.
2. **Global** (the same in every workflow): the groups whose home is
   "global" in section 4 (Tagging, Tagging, advanced, Keep only tags found
   in a database, Sampling and checks, Performance, Fragment tolerance by
   analyser, Peaks, Charge and ions, Complement pairs, Isobaric reporters,
   Modifications).
3. **Other analyses** (collapsed): the remaining workflow groups, with their
   outputs as checkboxes. A tagging run can still add a species report.

- Experimental options carry an "experimental" badge, taken from the README
  wording.
- A dependent field whose prerequisite is off stays visible but disabled,
  with its reason ("needs Mass-shift table").
- Parameter search (Cmd+K) covers all reachable params. A hit inside
  Advanced expands the disclosure and its group and focuses the field.

### 2.5 Global settings, one place

These are always among the **Global** groups of Advanced:

- `threads`: the GUI sends 0, meaning half the logical cores (`-threads 0: using 8 of 16 logical cores`); 0 is FASTag's effective default, although the manifest lists 1.
- Peaks, charge, ion series details and complement tolerances.

The Instrument control (2.1) is the only basic global setting. Preferences
does not duplicate any of these.

## 3. Screen flow, layout, help

> **Superseded by the Setup wizard (2026-11-23):** the five stacked cards
> described here are now four steps (Task, Inputs, Settings, Outputs & run);
> see doc/GUI-SETUP-WIZARD.md for the layout, the inputs each task asks for
> and where every control of this section went (its section 7). The
> workflows, their values, the product wiring and Advanced below are
> unchanged.
>
> **UI refresh (2026-11-24):** every view shares one frame: the app bar
> (views, run status, Search settings ⌘K, Help, Feedback, Theme), a page
> header (title, one context line, page actions, then the steps or the
> result tabs), the 1200 px content column and, in Setup and Batch, a sticky
> action bar with one filled button. Help is the app bar's Help button (F1),
> which opens the page of the screen shown; the per-field (?) popovers stay,
> and the page-level "Learn more" links of the layers below are gone. The
> "How to read…" links stay on the QC, Shortlist and Triage pages, where they
> open the Help page of their report. See doc/GUI-SETUP-WIZARD.md section 1a.

```
[Header: Setup | Run | Results | Batch | History      Open… | ? Help]
1 Input        file chip + probe line (instrument, MS2 count, DIA check)  [One file | Batch]
2 Workflow     7 cards in a 4+3 grid, each: label, one-line blurb, "-> products"
               row: "Generate tags (modified)"  Reset | Presets ▾ (Save as…, Load, Delete)
3 Settings     required inputs of the workflow, then Common (Instrument, Fixed mods),
               then the 2 to 5 workflow fields
4 Outputs      folder, run name, product checklist
5 Advanced (n changed) ▸
[Run bar:  "Run QC on run01.mzML · 2 reports"   Copy command line   Export INI…   [Run]]
```

Rules:

- One column, at most 960 px wide, cards numbered 1 to 5. At the default
  window size (1280x800), cards 1 to 4 fit without scrolling for every
  workflow except W5.
- Removed: the "Starting from" select, the "Same as …" line, the plan footer
  that repeats the cards, the tolerance preset in the Run bar, "Checks before
  the run" as a separate section (probe results go into the Input card),
  and the "Or choose one file…" link in Batch.
- **Help, three layers:**
  - Layer 1: one gray line under each basic field (section 2.2), and the
    workflow blurb under the chooser.
  - Layer 2: a (?) popover per field, opened by click or keyboard. It shows
    one description of at most three sentences (the plain text; the CLI
    description only stands in where there is none), the default, and the
    flag (`-delta_out`) in monospace after "Command line:"; "More in Help"
    opens the field's Help entry, which has the full text and the CLI
    description (1.16.5 UI test, M11).
  - Layer 3: a "Learn more" link on each card to its README or doc section:
    | Workflow | Link target |
    |---|---|
    | W1 | Assembly export |
    | W2 | Run QC report |
    | W3 | Reconciliation and mass shifts |
    | W4 | Species detection |
    | W5 | Database reduction |
    | W6 | Identifiability triage |
    | W7 | Digest, label and mass-gap reports |
  - Advanced fields show the description inline under the label, one line,
    truncated, with more in (?) and the full text in Help.
- **Results tabs:**
  - Show only tabs whose report exists, in the order of section 1.
  - Rename "Mass gaps & recon" to **Mass shifts**.
  - New tabs: **QC** (qc.tsv as a short page: tiles for MS2 spectra, tag
    yield, instrument with serial and start time, isobaric kit and
    redundancy; small charts, each with a Table view, for spectra per MS
    level by analyser, precursor charge, resolution by m/z band, reporter
    assessability and reporter channels; every other row under a closed
    **All values** with a filter; older `qc_version` reports get the same
    page, the kit from their compatible kits and the channels from
    `reporter_observed_*`), **Triage**
    (census_sorted, else the census table sorted by its identifiability
    score when it has one, with an identified/unidentified filter), and **Shortlist**
    (ranked proteins, "Show in Finder" (Show in Explorer, Show in folder) for the reduced FASTA and engine config).
  - Triage opens with an **Overview** of every row (collapsible; the filter
    does not change it): tiles for MS2 spectra, processed, the strong-tag
    share (best E-value at or below the Triage E-value; the headline),
    tagged (a tag passed -max_evalue; not a quality call) and identified
    (only with -census_ids). Three charts: the peptide length the precursor
    implies (averagine, 111.1254 Da per residue, by charge) with the tag
    lengths on top; tags reported per spectrum by peaks (median, middle
    half, the -max_tags cap); and the share of the peptide the tags cover by
    estimated length (res_cover and max_len of census 2 and 3, else
    best_len and the tag_cover m/z span, marked approximate; a census 3
    res_cover with res_cover_exact 0 is marked approximate: a lower bound,
    orientation unresolved (folded) or a gap's residues left out; a census 2 res_cover as placed by y
    reads only). The -max_tags cap is per seed length; the number of
    lengths is read from the summary's run/tag_length first.
  - Until a view exists, the file opens in the generic table.
  - The Overview names the workflow, shows the evidence-cutoff caveat once
    at the top, and replaces CLI flags with "Run again with …" buttons.
  - A missing report gives a styled empty state with an action, never a bare
    flag.
- **Harness first:** the e2e bridge must report the version of the manifest it plays
  and list every manifest option. The baseline screenshots show 1.11.0 gating
  ("needs FASTag 1.12", "With tags: not counted"), so a review of them
  judges a stale UI.

## 4. Parameter-to-workflow mapping (all 211)

*Generated* from `paramLayout.ts` (`SECTIONS`: the Advanced headings, in
form order, and their parameters), `paramUi.ts` (field names, hidden
parameters and why), `tasks.ts` and `products.ts`. "Where it is" lists every
place the parameter can be set, per workflow. Advanced shows a parameter
under its heading in every workflow whose earlier steps do not already show
it (open in its home workflow, under "Other analyses" in the others). A workflow that writes another home's report by default
leads with that home's groups too (`Task.leadGroups` in `tasks.ts`): W7
writes the species report, so the groups "Species", "Species, advanced" and "Taxonomy" follow
Digest and labels, Alkylation and Glycopeptides in W7, open, and are not
under "Other analyses" there.

<!-- generated:params -->
| Advanced heading (home) | Parameter | Field | Where it is | Set by the workflow |
|---|---|---|---|---|
| Common (all) | `fragment_tolerance` | Fragment tolerance | Instrument preset, Inputs › About these spectra (all) |  |
| Common (all) | `fragment_tolerance_unit` | Fragment tolerance unit | Instrument preset, Inputs › About these spectra (all); the unit beside Fragment tolerance |  |
| Common (all) | `fixed_modifications` | Fixed modifications | Inputs › About these spectra (all) |  |
| Tagging (global) | `tag_length` | Seed length | Settings (W1); Advanced (W2, W3, W4, W5, W6, W7) | W5 4 |
| Tagging (global) | `extension` | Extension | Settings (W1, W3); Advanced (W2, W4, W5, W6, W7) | W1 3, W3 3, W4 2, W5 6, W7 2 |
| Tagging (global) | `max_evalue` | E-value cutoff | Settings (W1); Advanced (W2, W3, W4, W5, W6, W7) |  |
| Tagging (global) | `max_tags` | Tags per spectrum | Settings (W1); Advanced (W2, W3, W4, W5, W6, W7) |  |
| Tagging (global) | `res_conf` | Per-residue confidence | Settings (W1); Advanced (W2, W3, W4, W5, W6, W7) | W1 true |
| Tag columns and files (W1) | `proforma` | ProForma column | output “ProForma column” (W1); Advanced (W2, W3, W4, W5, W6, W7) |  |
| Tag columns and files (W1) | `terminus` | Series and terminus columns | Advanced (all) |  |
| Tag columns and files (W1) | `subsume_tags` | Drop tags inside longer tags | Advanced (all) |  |
| Tag columns and files (W1) | `usi_collection` | USI column (PRIDE accession) | output “USI column” (W1); Advanced (W2, W3, W4, W5, W6, W7) |  |
| Tag columns and files (W1) | `out_spectra` | Spectra with tags | output “Spectra with tags” (W1); Advanced (W2, W3, W4, W5, W6, W7) |  |
| Tagging, advanced (global) | `tag_lengths` | Tag lengths | Advanced (all) |  |
| Tagging, advanced (global) | `extension_da_stop` | Careful extension in Da | Advanced (all) |  |
| Tagging, advanced (global) | `gaps` | Gaps | Advanced (all) |  |
| Tagging, advanced (global) | `gaps_da` | Gaps at a Da tolerance | Advanced (all); needs Gaps |  |
| Tagging, advanced (global) | `gap_groups` | Keep equal-mass gap spellings together | Advanced (all); needs Gaps |  |
| Tagging, advanced (global) | `gap_penalty` | Gap penalty | Advanced (all); needs Gaps |  |
| Tagging, advanced (global) | `diversity` | Diversity | Advanced (all) |  |
| Tagging, advanced (global) | `orientation` | Orientation | Advanced (all); needs a Filter database, or a report that places tags on a protein database |  |
| Tagging, advanced (global) | `isobaric_tolerance` | Isobaric tolerance | Advanced (all); needs a Filter database, or a report that places tags on a protein database |  |
| Keep only tags found in a database (global) | `fasta` | Filter database | Inputs, stands in for Protein database (W3, W5); Inputs, optional (W1, W3); Advanced (W2, W4, W6, W7) |  |
| Keep only tags found in a database (global) | `min_filter_length` | Shortest tag matched | Advanced (W2, W4, W6, W7); Inputs, under Filter database once set (W1, W3, W5); needs Filter database |  |
| Keep only tags found in a database (global) | `entrapment_fasta` | Entrapment database | Inputs, optional (W1); Advanced (W2, W4, W6, W7); needs Filter database |  |
| Run QC (W2) | `qc_out` | QC report | output “QC report” (W2); Advanced (W1, W3, W4, W5, W6, W7) | W2 qc.tsv |
| Run QC (W2) | `qc_psm_estimate` | PSM estimate (not validated) | Advanced (all); needs QC report |  |
| Run QC (W2) | `qc_psm_estimate_v2` | PSM estimate v2 (not validated) | Advanced (all); needs QC report |  |
| Run QC (W2) | `qc_psm_calibration` | PSM estimate: own calibration table | Advanced (all); needs QC report |  |
| Sampling and checks (global) | `subsample_fraction` | Spectra to read | Settings (W2, W4, W7); Advanced (W1, W3, W5, W6) |  |
| Sampling and checks (global) | `acquisition_check` | DIA input | Advanced (all) |  |
| Sampling and checks (global) | `subsample_spectra` | Spectra to read, count | Spectra to read › Custom count… |  |
| Sampling and checks (global) | `subsample_seed` | Random seed | Advanced (all); needs Spectra to read set to a share or a count |  |
| Sampling and checks (global) | `acquisition_probe_spectra` | Spectra read by the DIA check | Advanced (all); needs DIA input set to refuse or warn |  |
| Sampling and checks (global) | `check_header_charge` | Charge check mode | set by “Precursor charge check”; Advanced (all) |  |
| Sampling and checks (global) | `check_header_margin` | Charge check margin | Advanced (all); needs Charge check mode set to warn or both |  |
| Sampling and checks (global) | `check_header_out` | Charge check report | output “Precursor charge check”; Advanced (all); needs Charge check mode set to warn or both |  |
| Placement on the database (W3) | `recon_fasta` | Protein database | Inputs, required (W5); Inputs, the Protein database choice (W3); Advanced (W1, W2, W4, W6, W7); needs Tag placements or Protein shortlist or Reduced FASTA or Search-engine configuration or Alkylation report |  |
| Placement on the database (W3) | `recon_missed_cleavages` | Missed cleavages | Settings (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Tag placements or Protein shortlist or Reduced FASTA or Search-engine configuration or Alkylation report | W5 2 |
| Placement on the database (W3) | `recon_out` | Tag placements | output “Tag placements” (W3); Advanced (W1, W2, W4, W5, W6, W7) | W3 recon.tsv |
| Placement on the database (W3) | `recon_id_out` | Placements as identifications | output “Placements as identifications” (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Tag placements |  |
| Placement, advanced (W3) | `recon_proteome` | Shipped proteome | Inputs, the Protein database choice (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Tag placements |  |
| Placement, advanced (W3) | `recon_localize` | Localize mass gaps | Advanced (all); needs Tag placements |  |
| Placement, advanced (W3) | `recon_loc_detail` | Localization detail | Advanced (all); needs Tag placements and Localize mass gaps |  |
| Placement, advanced (W3) | `recon_loc_neutral_loss` | Phosphate loss ions | Advanced (all); needs Tag placements and Localize mass gaps |  |
| Placement, advanced (W3) | `recon_min_length` | Shortest tag placed | Advanced (all); needs Tag placements or Protein shortlist or Reduced FASTA or Search-engine configuration or Alkylation report | W5 6 |
| Placement, advanced (W3) | `recon_sub_tolerance` | Substitution tolerance | Advanced (all); needs Tag placements |  |
| Placement, advanced (W3) | `recon_sub_tolerance_unit` | Substitution tolerance unit | the unit beside Substitution tolerance |  |
| Mass-shift survey (W3) | `delta_out` | Mass-shift table | output “Mass-shift table” (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Tag placements | W3 delta.tsv |
| Mass-shift survey (W3) | `delta_spectra_out` | Spectra per mass shift | output “Spectra per mass shift” (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Mass-shift table | W3 delta_spectra.tsv |
| Mass-shift survey (W3) | `delta_counts_out` | Mass-shift accounting | output “Mass-shift accounting” (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Mass-shift table | W3 delta_counts.tsv |
| Mass-shift survey (W3) | `massgap_out` | Mass-gap report | output “Mass-gap report” (W3); Advanced (W1, W2, W4, W5, W6, W7); needs Tag placements |  |
| Mass-shift survey, advanced (W3) | `delta_select` | Placement counted | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_group` | Row width (Da) | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_isobar_tolerance` | Isobar tolerance | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_isotope_flank` | Isotope-error rows | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_loc_model` | Localization evidence | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_loc_min_evidence` | Localization margin | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_loc_null` | Localization null shift | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_name_tolerance` | Naming tolerance | Advanced (all); needs Mass-shift table |  |
| Mass-shift survey, advanced (W3) | `delta_name_tolerance_unit` | Naming tolerance unit | the unit beside Naming tolerance |  |
| Mass-gap report (W3) | `massgap_max_mods` | Modifications per gap | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_min_bin` | Spectra per histogram row | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_min_share` | Minimum share of a peak | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_min_spectra` | Minimum spectra of a peak | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_silac_min` | SILAC: minimum shifted spectra | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_silac_share` | SILAC: minimum share of shifted spectra | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_top` | Most frequent modifications listed | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_window` | Gap window (ppm runs) | Advanced (all); needs Tag placements and Mass-gap report |  |
| Mass-gap report (W3) | `massgap_window_da` | Gap window (Da runs) | Advanced (all); needs Tag placements and Mass-gap report |  |
| Species (W4) | `species` | Species report | set by “Species report” | W4 true, W7 true |
| Species (W4) | `species_out` | Species report file | output “Species report” (W4, W7); Advanced (W1, W2, W3, W5, W6); needs Species report |  |
| Species (W4) | `species_rank` | Report rank | Settings (W4); Advanced (W1, W2, W3, W5, W6, W7); needs Species report |  |
| Species (W4) | `species_call` | Presence call | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_evidence` | Tags counted per spectrum | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_min_len` | Shortest tag looked up | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_use_gapped` | Count gapped tags | Advanced (all); needs Species report and Gaps |  |
| Species, advanced (W4) | `species_deconvolve` | Subtract shared evidence | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_max_kmer_share` | Maximum taxon share of a k-mer | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_min_margin` | Minimum lead over runner-up taxon | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_orientation` | Tag orientation | Advanced (all); needs Species report |  |
| Species, advanced (W4) | `species_call_decoys` | Decoys per tag | Advanced (all); needs Species report and Presence call set to Decoy |  |
| Species, advanced (W4) | `species_call_min_units` | Minimum spectra for a call | Advanced (all); needs Species report and Presence call set to Decoy |  |
| Species, advanced (W4) | `species_call_params` | Call settings file | Advanced (all); needs Species report and Presence call set to Decoy |  |
| Species, advanced (W4) | `species_pi0` | Share of absent taxa (pi0) | Advanced (all); needs Species report and Presence call set to Decoy |  |
| Taxonomy (W4) | `taxdb` | Species reference index | Inputs, optional (W4, W7); Advanced (W1, W2, W3, W5, W6); needs Species report |  |
| Taxonomy (W4) | `taxonomy_nodes` | Taxonomy tree (nodes.dmp) | Advanced (W1, W2, W3, W5, W6); needs Species report |  |
| Taxonomy (W4) | `taxonomy_names` | Taxonomy names (names.dmp) | Advanced (W1, W2, W3, W5, W6); needs Species report |  |
| Shortlist (W5) | `shortlist_out` | Protein shortlist | output “Protein shortlist” (W5); Advanced (W1, W2, W3, W4, W6, W7) | W5 shortlist.tsv |
| Shortlist (W5) | `fasta_out` | Reduced FASTA | output “Reduced FASTA” (W5); Advanced (W1, W2, W3, W4, W6, W7) | W5 reduced.fasta |
| Shortlist (W5) | `search_config_out` | Search-engine configuration | output “Search-engine configuration” (W5); Advanced (W1, W2, W3, W4, W6, W7) | W5 search.json |
| Shortlist (W5) | `shortlist_background` | Background proteins | Inputs, optional (W5); Advanced (W1, W2, W3, W4, W6, W7); needs Reduced FASTA |  |
| Shortlist (W5) | `shortlist_protease` | Protease | Inputs › About these spectra (W5); Advanced (W1, W2, W3, W4, W6, W7); needs Protein shortlist or Reduced FASTA or Search-engine configuration |  |
| Shortlist (W5) | `search_engine` | Search engine | Inputs › About these spectra (W5); Advanced (W1, W2, W3, W4, W6, W7); needs Search-engine configuration |  |
| Shortlist, advanced (W5) | `shortlist_min_spectra` | Minimum spectra per protein | Advanced (all); needs Protein shortlist or Reduced FASTA | W5 1 |
| Shortlist, advanced (W5) | `shortlist_top` | Proteins kept at most | Advanced (all); needs Protein shortlist or Reduced FASTA |  |
| Shortlist, advanced (W5) | `shortlist_parsimony` | Drop subsumed proteins | Advanced (all); needs Protein shortlist or Reduced FASTA |  |
| Shortlist, advanced (W5) | `shortlist_specificity` | Cleavage specificity | Advanced (all); needs (Protein shortlist or Reduced FASTA or Search-engine configuration) and Protease set to a rule other than Trypsin |  |
| Shortlist, advanced (W5) | `shortlist_gapped` | Count gapped placements | Advanced (all); needs (Protein shortlist or Reduced FASTA) and Protease set to Trypsin | W5 true |
| Shortlist, advanced (W5) | `shortlist_max_evalue` | E-value cutoff for placements | Advanced (all); needs Protein shortlist or Reduced FASTA | W5 100 |
| Shortlist, advanced (W5) | `shortlist_force` | Write for non-tryptic runs | Advanced (all); needs Reduced FASTA or Search-engine configuration |  |
| Shortlist, advanced (W5) | `shortlist_decoy_affix` | Decoy name markers | Advanced (all); needs Protein shortlist or Reduced FASTA |  |
| Search configuration (W5) | `search_config_template` | Comet template | Inputs › About these spectra (W5); Advanced (W1, W2, W3, W4, W6, W7); needs Search-engine configuration and Search engine set to Comet |  |
| Search configuration (W5) | `search_decoy_prefix` | Decoy prefix | Advanced (all); needs Search-engine configuration |  |
| Search configuration (W5) | `search_isotope_errors` | Precursor isotope errors | Advanced (all); needs Search-engine configuration |  |
| Search configuration (W5) | `search_missed_cleavages` | Missed cleavages in the search | Advanced (all); needs Search-engine configuration |  |
| Search configuration (W5) | `search_nterm_acetyl` | Protein N-terminal acetylation | Advanced (all); needs Search-engine configuration |  |
| Search configuration (W5) | `search_precursor_tolerance` | Precursor tolerance | Advanced (all); needs Search-engine configuration |  |
| Search configuration (W5) | `search_precursor_unit` | Precursor tolerance unit | the unit beside Precursor tolerance |  |
| Identifiability (W6) | `census` | Identifiability table | set by “Identifiability table”, “Identifiability summary”, “Spectra ranked by identifiability” | W6 true |
| Identifiability (W6) | `census_score` | Identifiability score | set by “Spectra ranked by identifiability”; needs Identifiability table | W6 true |
| Identifiability (W6) | `census_out` | Identifiability table | output “Identifiability table” (W6); Advanced (W1, W2, W3, W4, W5, W7); needs Identifiability table |  |
| Identifiability (W6) | `census_summary_out` | Identifiability summary | output “Identifiability summary” (W6); Advanced (W1, W2, W3, W4, W5, W7); needs Identifiability table |  |
| Identifiability (W6) | `census_sorted_out` | Spectra ranked by identifiability | output “Spectra ranked by identifiability” (W6); Advanced (W1, W2, W3, W4, W5, W7); needs Identifiability table and Identifiability score | W6 census_sorted.tsv |
| Identifiability (W6) | `census_ids` | Identifications | Inputs, optional (W6); Advanced (W1, W2, W3, W4, W5, W7); needs Identifiability table |  |
| Identifiability (W6) | `census_ids_fdr` | ID q-value | Settings (W6); Advanced (W1, W2, W3, W4, W5, W7); needs Identifiability table and Identifications and Accept hits set to q-value |  |
| Identifiability (W6) | `census_triage_evalue` | Triage E-value | Settings (W6); Advanced (W1, W2, W3, W4, W5, W7); needs Identifiability table and Identifications |  |
| Identifiability, advanced (W6) | `census_ids_accept` | Accept hits | Advanced (all); needs Identifiability table and Identifications |  |
| Identifiability, advanced (W6) | `census_ids_exact` | Exact spectrum match | Advanced (all); needs Identifiability table and Identifications |  |
| Identifiability, advanced (W6) | `census_mirror_check` | Mirror-read check | Advanced (all); needs Identifiability table and Filter database |  |
| Digest and labels (W7) | `digest_out` | Digest report | output “Digest report” (W7); Advanced (W1, W2, W3, W4, W5, W6) | W7 digest.tsv |
| Digest and labels (W7) | `label_out` | Label report | output “Label report” (W7); Advanced (W1, W2, W3, W4, W5, W6) | W7 label.tsv |
| Digest and labels (W7) | `digest_models` | Protease models file | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_models_version` | Protease models | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_calibration` | Calibration file | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_detection` | Per-instrument weights | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_flank2` | Use two residues before the cut | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_min_confidence` | Minimum call confidence | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_tag_min` | Minimum tag ends for a call | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_window` | Mass window at tag ends | Advanced (all); needs Digest report or Label report or QC report |  |
| Digest and labels (W7) | `digest_background_share` | Background share | Advanced (all); needs Digest report |  |
| Digest and labels (W7) | `digest_silac_min` | Heavy-label check: minimum K and R ends | Advanced (all); needs Label report |  |
| Digest and labels (W7) | `digest_quality` | Cleavage quality | Advanced (all); needs Digest report |  |
| Alkylation (W7) | `alkylation_out` | Alkylation report | output “Alkylation report” (W7); Advanced (W1, W2, W3, W4, W5, W6) | W7 alkylation.tsv |
| Alkylation (W7) | `alkylation_tags_out` | Alkylation from tags | output “Alkylation from tags”; Advanced (all) |  |
| Alkylation (W7) | `alkylation_proteome` | Alkylation proteome | Advanced (all); needs Alkylation report |  |
| Alkylation (W7) | `alkylation_min_share` | Minimum share for a call | Advanced (all); needs Alkylation report or Alkylation from tags |  |
| Alkylation (W7) | `alkylation_min_spectra` | Minimum spectra for a call | Advanced (all); needs Alkylation report or Alkylation from tags |  |
| Alkylation (W7) | `alkylation_window` | Mass window | Advanced (all); needs Alkylation report and (a protein database or a named proteome) |  |
| Glycopeptides (W7) | `glyco` | Oxonium flagging | set by “Glycopeptide report” | W7 true |
| Glycopeptides (W7) | `glyco_out` | Glycopeptide report file | output “Glycopeptide report” (W7); Advanced (W1, W2, W3, W4, W5, W6); needs Oxonium flagging |  |
| Glycopeptides (W7) | `glyco_min_fraction` | Minimum oxonium intensity | Advanced (all); needs Oxonium flagging |  |
| Performance (global) | `threads` | Threads | Advanced (all) | W1 0, W2 0, W3 0, W4 0, W5 0, W6 0, W7 0 |
| Fragment tolerance by analyser (global) | `tolerance_by_analyzer` | Tolerance by analyser | Advanced (all) |  |
| Fragment tolerance by analyser (global) | `fragment_tolerance_itms` | Ion-trap fragment tolerance (Da) | Advanced (all); needs Tolerance by analyser on |  |
| Peaks (global) | `no_deisotope` | Skip deisotoping | Advanced (all) |  |
| Peaks (global) | `max_peaks` | Peaks kept | Advanced (all) |  |
| Peaks (global) | `peaks_per_window` | Peaks per 100 Da | Advanced (all) |  |
| Peaks (global) | `pick_profile` | Centroid profile spectra | Advanced (all) |  |
| Charge and ions (global) | `ion_series` | Ion series | Instrument preset, Inputs › About these spectra (all); Advanced (all) |  |
| Charge and ions (global) | `ion_series_hybrid` | Hybrid spectra (EThcD) | Instrument preset, Inputs › About these spectra (all); Advanced (all); needs Ion series set to “auto” |  |
| Charge and ions (global) | `unknown_charge` | Precursors without a charge | Advanced (all) |  |
| Charge and ions (global) | `charge_min` | Lowest charge tried | Advanced (all); needs Precursors without a charge set to try other charges, or the Charge check on |  |
| Charge and ions (global) | `charge_max` | Highest charge tried | Advanced (all); needs Precursors without a charge set to try other charges, or the Charge check on |  |
| Charge and ions (global) | `charge_infer_margin` | Charge margin | Advanced (all); needs Precursors without a charge set to try other charges, or the Charge check on |  |
| Charge and ions (global) | `isotope_error` | Precursor isotope error | Advanced (all) |  |
| Complement pairs (global) | `complement_rule` | Complement pairs | Advanced (all) |  |
| Complement pairs (global) | `complement_tolerance` | Complement tolerance | Advanced (all) |  |
| Complement pairs (global) | `complement_tolerance_unit` | Complement tolerance unit | Advanced (all) |  |
| Complement pairs (global) | `complement_tol_factor` | Complement tolerance factor | Advanced (all) |  |
| Complement pairs (global) | `complement_probe` | Spectra for the auto window | Advanced (all) |  |
| Complement pairs (global) | `complement_midp` | Mid-p complement test | Advanced (all) |  |
| Isobaric reporters (global) | `tmt_pseudo_filter` | TMT pseudo-tag filter | Advanced (all) |  |
| Isobaric reporters (global) | `tmt_reporter_filter` | TMT reporter filter | Advanced (all) |  |
| Modifications (global) | `variable_modifications` | Variable modifications | Settings (W5); Advanced (W1, W2, W3, W4, W6, W7) |  |
| not in the form | `alkylation_alias_budget` | Alkylation alias budget | hidden: experimental, opt-in command-line option of the database-free alkylation call |  |
| not in the form | `alkylation_immonium_gate` | Alkylation immonium gate | hidden: experimental, opt-in command-line option of the database-free alkylation call |  |
| not in the form | `alkylation_resolved_alias` | Alkylation resolved alias | hidden: experimental, opt-in command-line option of the database-free alkylation call |  |
| not in the form | `data_paths` | Data paths | hidden: capability check for the app; prints JSON and exits |  |
| not in the form | `debug` | Debug | hidden: TOPP boilerplate |  |
| not in the form | `dump_spectrum` | Dump spectrum | hidden: spectrum dump for programs; prints JSON lines and exits |  |
| not in the form | `fasta_proteins` | Fasta proteins | hidden: set by the GUI: 3 whenever a filter database is given, so the tables name the proteins of each database hit |  |
| not in the form | `force` | Force | hidden: TOPP boilerplate |  |
| not in the form | `in` | In | hidden: dedicated input picker |  |
| not in the form | `ion_series_photo` | Ion series photo | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_call_min_tags` | Label call min tags | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_depth` | Label discovery depth | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_max_flank` | Label discovery max flank | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_min_share` | Label discovery min share | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_min_spectra` | Label discovery min spectra | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_out` | Label discovery out | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_unimod_top` | Label discovery unimod top | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_window_c` | Label discovery window c | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_discovery_window_n` | Label discovery window n | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `label_format` | Label format | hidden: experimental label report format for the command line only (not validated on held-out data) |  |
| not in the form | `log` | Log | hidden: TOPP boilerplate |  |
| not in the form | `mzpeak_read_memory` | Mzpeak read memory | hidden: ignored by FASTag: mzPeak is read in file order without a decode cache |  |
| not in the form | `no_progress` | No progress | hidden: TOPP boilerplate; unrelated to the progress option |  |
| not in the form | `out` | Out | hidden: dedicated output field |  |
| not in the form | `params_out` | Params out | hidden: 1.20.1 option, not in the form (the app records each run in History) |  |
| not in the form | `pick_unknown_type` | Pick unknown type | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `probe_input` | Probe input | hidden: metadata probe for programs; prints JSON lines and exits |  |
| not in the form | `progress` | Progress | hidden: forced on; the GUI consumes the progress stream |  |
| not in the form | `qc_merge` | Qc merge | hidden: command-line mode: combines mzQC files and tags nothing |  |
| not in the form | `qc_merge_out` | Qc merge out | hidden: output of the command-line QC merge mode |  |
| not in the form | `qc_merge_tsv` | Qc merge tsv | hidden: output of the command-line QC merge mode |  |
| not in the form | `qc_read` | Qc read | hidden: reader for the app; prints the run QC of an mzQC file and exits |  |
| not in the form | `search_shifts` | Search shifts | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `search_shifts_out` | Search shifts out | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shift_expand_sites` | Shift expand sites | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shift_max_offsets` | Shift max offsets | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shift_max_variable` | Shift max variable | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shift_site_min_count` | Shift site min count | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shift_site_min_ions` | Shift site min ions | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shift_site_min_share` | Shift site min share | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `shortlist_defaults` | Shortlist defaults | hidden: 1.15.4 option, not in the form (FASTag’s default applies: the shortlist recipe) |  |
| not in the form | `shortlist_exact_only` | Shortlist exact only | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `species_reagents` | Species reagents | hidden: removed in 1.14 (failed its held-out test); the command line accepts it with a warning, no effect |  |
| not in the form | `stream` | Stream | hidden: stdin/stdout resident mode; meaningless under a GUI |  |
| not in the form | `test` | Test | hidden: TOPP boilerplate |  |
| not in the form | `version` | Version | hidden: TOPP boilerplate |  |
<!-- /generated:params -->

Implementation notes:

- Encode this table in `paramUi.ts` as
  `{ group, tier: 'basic'|'advanced'|'output'|'wired'|'hidden', basicIn?: TaskId[] }`.
- `paramUi.test.ts` asserts that every manifest name has exactly one entry,
  and that nothing hidden is basic or output in a workflow.
- Help texts in `paramUi.ts` must name a released version or none.
- Alkylation: the Overview must not say "needs a FASTA".
  `alkylation_proteome auto` reads no proteome: the call is read off the tags
  (the run's Protein or Filter database, when given, adds a check).

## 5. Acceptance criteria (checkable on screenshots)

Screenshots per workflow: empty, with a file, Advanced open, Batch mode, and
every results tab.

1. Step 1 shows exactly 7 workflow tiles in the order of section 1, each
   with a blurb of at most 1 line and its products. "Open results" is not a
   tile; Open results… is in the page header.
2. Setup shows the four steps in this order: Task, Inputs, Settings,
   Outputs & run, with Advanced in Settings (doc/GUI-SETUP-WIZARD.md). The
   action bar holds the plan line, Copy command line, Export INI…, Back,
   Run and Next.
3. Per workflow, Inputs shows the Common block (About these spectra) and
   the inputs of section 2.2, and Settings exactly its basic fields and
   nothing else. Generate tags shows
   no Species, Glyco, Digest or Reconciliation field.
4. Every basic field has a one-line help under it and a (?) control. The
   (?) popover shows the CLI flag and default.
5. Advanced is collapsed on load and reads "Advanced (0 changed)". After one
   edit inside it, the header reads "Advanced (1 changed)" when collapsed.
6. The fragment tolerance appears once (Instrument), and with 20 ppm the
   preset reads "Orbitrap/TOF HCD".
7. Outputs shows a folder, a run name and checkboxes with derived file
   names. There is no per-output path field. In W3, unchecking recon.tsv is
   impossible while delta.tsv is checked, and the row says why.
8. W5 marks "Protein database" as required (a Filter database stands in);
   Run is disabled with the reason until it is set. In W3 the database is a
   choice that includes None: then the shift reports are off (the tags
   and any other report chosen are written).
9. Batch mode shows Add files/folder, Output folder and SDRF (optional).
   There is no single-file Output stem or "Or choose one file…".
10. No screen text names a CLI option as an instruction ("-census", "FASTag
    1.12") outside the (?) popovers and the command line preview. No screen
    shows "Spectrum view needs a working FASTag program" with the e2e bridge.
11. Results show only tabs for reports that exist. Mass shifts, QC, Triage
    and Shortlist appear after W3, W2, W6 and W5 runs. Missing reports show
    a padded empty state with an action button.
12. All UI text is English, sentence case, and uses no abbreviations a
    first-time user cannot resolve (unexplained "recon" or "census" as a
    heading counts as a failure).

## 6. Implementation order (small commits on feat/gui-workflows; history)

1. e2e bridge: version and options from the manifest; screens.spec.ts shots
   per workflow (section 5).
2. `paramUi.ts`: tiers and groups for every parameter (185 then), plus the test.
3. `tasks.ts`: 7 workflows with `values`, `basic`, `outputs`, `inputs` and
   `docs`; preset ID migration.
4. `SetupForm.tsx` / `plan.ts`: five numbered cards, Common block with the
   Instrument preset; remove duplicate controls.
5. Outputs checklist and wiring rules.
6. Batch as an input mode with SDRF.
7. Results: tab gating, rename Mass shifts, generic table for QC, Triage and
   Shortlist, then dedicated views; empty states.
8. Help text pass, cross-model screenshot review, then iterate.

## 7. Round 2 (review of 2026-11-20)

Changes after the second review, beyond the table edits above:

- **What a run sends.** Options of the 1.15.3 GUI set (`ALWAYS_SENT`) go
  at their value; every other option only when it differs from the CLI
  default, and a unit only with its value. The CLI reads some options by
  whether they were given (`-shortlist_specificity` under
  `-shortlist_protease auto`, the MSFragger defaults of `-search_engine`).
- **Outputs.** The backend's output list is the manifest's output-file
  options, plus the census table and summary the CLI derives from `-out`:
  every workflow report is confirmed before an overwrite, written under a
  temporary name and given its real name only when the run succeeds
  (owner decision 2026-11-29: a failed or cancelled run leaves earlier
  files unchanged), recorded and revealable.
- **Batch.** Run needs queued files in Batch mode; the output folder is in
  the Input card; `census_ids` is disabled (one file of identifications
  cannot belong to every input). The summary has each workflow's key
  columns (Run QC: MS/MS count, tag yield, charges, analyser, instrument,
  isobaric kit, read from each job's QC report).
- **Results.** A tab only for a report that exists, the workflow's tabs
  first in the order of section 1; a requested report that was not written
  is named in the Overview. The Overview names the workflow and shows only
  the tiles of the reports the run asked for, plus MS2 spectra and tags;
  a run with a QC report also shows a Run QC row (share of MS2 with a strong
  tag, precursor charge mix, instrument and serial, profile or centroided, ion
  current, run duration with MS2 rate and cycle time, injection times, peaks per MS2
  (the run-level rows of qc_version 5), kit and redundancy when the report has them, the PSM estimate only
  when its rows are there, labelled "estimate, opt-in"): read from the QC TSV,
  no verdict or colour of good and poor (owner decision 2), a value the report
  does not give reads n/a with its reason, each tile opens its section of the QC
  tab (src/results/runQcTiles.ts); actions name the report they add. Opened files are told by their content
  (QC, shortlist, identifiability, survey tables) and open in their view;
  another run's tags close the reports of the run shown. The alkylation
  report is read (Digest and the Overview tile).
- **Setup.** Cards 1 to 4 fit 1280 x 800 for every workflow but Database
  reduction (three-column Settings, two-column products, one-row run bar,
  the workflow row in the Workflow card's head). A group waiting for a
  report says so once with Turn on. Choice values are shown in words.
