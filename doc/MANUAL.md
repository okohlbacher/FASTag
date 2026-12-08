# FASTag desktop app: user manual

The desktop app runs the FASTag command-line tool for you and shows its results: tags, spectra,
species, digestion and labels. Everything it does can also be done on the command line
([TUTORIAL.md](TUTORIAL.md)); **Export INI…** and **Copy command line** give the exact command.
Screenshots are from FASTag 1.21.3 on macOS (the window's content, without its frame), taken in CI on the
real command-line tool; Windows and Linux look the same apart from the window frame and the fonts.

Install: see the [README](../README.md#install) (macOS disk image or Homebrew cask, Windows
installer, Linux `.deb`, tarball or AppImage).

## 1. A first run on the example data

**File > Open Example Data** copies the example run that ships with the app
([examples/](../examples/README.md): 139 MS2 spectra of an *E. coli* digest) to a folder you can
write to and selects it as input. Any mzML, mzPeak or MGF file works the same way through
**Choose file…** or by dropping it on the window.

![Setup, step Inputs, with the example run selected](images/manual-01-setup.png)

Setup goes through four steps: **Task**, **Inputs**, **Settings** and **Outputs & run**.

1. **Task** asks **What do you want to do?** Keep **Generate tags**, which is selected at start:
   tags for all spectra, with a confidence per residue. It is the quickest run, and the other tasks
   build on its tags. The other six tasks characterize a run (protease, labels, alkylation,
   glycopeptides, species), rank its species, survey its mass shifts, reduce a search database,
   report the run's quality or rank spectra by how identifiable they are. Click
   **Continue with Generate tags ›**.
2. **Inputs**: **Checks before the run** reads the file's metadata. Here the instrument is an LTQ
   Orbitrap XL, which can measure MS2 in either analyser. Its instrument configuration does not say
   which, but the filter strings of its MS2 spectra say `ITMS`: since 1.16.4 the app detects ion-trap MS2 from
   them and warns that they are tagged at 0.5 Da while the reports use the 20 ppm default.
3. The **Instrument** preset under **About these spectra** sets the fragment tolerance. MS2
   spectra that the file marks as ion-trap (in the Thermo filter string, `ITMS`, or in the
   spectrum's instrument configuration) are tagged at the ion-trap tolerance (0.5 Da by default)
   regardless of the preset while Advanced › Fragment tolerance by analyser › **One tolerance for
   every analyser** is off (the default; turned on, the preset applies to every spectrum). The preset's tolerance applies to all
   other spectra and to the placement and mass-shift reports, so it must match the analyser that
   measured the MS2: about 20 ppm for Orbitrap, Astral or TOF MS2, 0.5 Da for ion-trap MS2. This
   file's spectra are marked `ITMS`, so at the defaults its tags are read at 0.5 Da whatever the preset; choose
   **Ion trap CID 0.5 Da**, which also clears the warning and gives the reports of the other
   tasks a Da tolerance.
4. **Settings** keeps the task's values (Seed length 3, Extension 3).
5. **Outputs & run**: by default the tags TSV is written beside the input, named after the run.
6. Click **Run**.

If the tolerance was wrong for ion-trap spectra the file does not mark as such (an MGF file, or any
file with **One tolerance for every analyser** turned on), **Checks after the run** can say so from the peak
spacing it saw (the absence of a warning does not confirm that the tolerance is correct) and offers a re-run with the right setting. (The screenshot
was taken with **One tolerance for every analyser** turned on, so the example's ion-trap spectra were read at
20 ppm.)

![Checks after a run at the wrong tolerance](images/manual-02-checks-after-run.png)

## 2. Tags

**Results > Tags** lists every tag: the spectrum, the residues read (`tag`), the unexplained mass
on each side (`nterm_mass`, `cterm_mass`), the E-value (smaller is better) and, with a FASTA, where
it occurs. Filter by text, length, E-value or database hit; **Export shown rows…** saves what is
shown.

With a FASTA, the command-line option `-fasta_proteins <n>` (which the app sets to 3) also writes which
proteins the tag occurs in and where: `db_proteins` lists up to n of them as
`identifier@start-end` (1-based positions in the protein), `db_genes` their gene names (`GN=` in
the FASTA header, `-` when there is none) and `db_protein_count` how many proteins hold the tag in
all. Only matches in the orientation `fasta_hit` names count; target proteins come before decoys,
and entrapment matches name proteins of the entrapment database. A protein is named by its
identifier only, so give each entry its own: when entries repeat an identifier the run warns, and
the Spectrum tab names such a protein with the positions but does not align the tags on it.

![The tags table](images/manual-03-tags.png)

Select a row and press Enter (or **Open in Spectrum**) to see its evidence. In the Glyco, Triage
and Mass shifts tables, a click on a scan (it has the spectrum icon) opens it the same way.

![A tag drawn on its spectrum](images/manual-04-spectrum.png)

The stick plot shows the peaks FASTag used; the tag's b and y ladders are drawn over them on
their own lines, each labelled in its colour with the series it draws as judged from the peaks (**as b?** and
**as y?** when the series cannot be told apart), a dashed line from each line down to its peaks, and the mass error
of each step. Point at a residue to pick out the two peaks it lies between. Below the plot, a run with a FASTA aligns the tag on its
proteins (**Alignment on the database**), and the table lists the spectrum's other tags.

## 3. Surveying a run

**Characterize a run** reads all spectra and adds the species, digest, label, alkylation and glyco
reports. The screenshots use PXD000001 (an *Erwinia carotovora* lysate, trypsin, TMT; see
[TUTORIAL.md, Part 2](TUTORIAL.md#part-2-pxd000001) for the download).

The **Alkylation report** (step 4, on by default) needs no protein database and no shipped
proteome: it reads the cysteine forms in the tags. Its votes need a cysteine inside a tag, so a
larger Extension gives more; with Spectra to read set to 10 % at Extension 2 it often says "no call"
with the counts. On all of PXD000001 at Extension 2 it calls Methylthio (MMTS): the Overview tile
reads "75.36 % of 69 tag votes (63 for a form, 1 conflicted, 5 abstained)", that is 52 of the 69
votes for Methylthio.

![Characterize a run, step Outputs & run: the five reports it writes](images/manual-05-setup-characterize.png)

**Results > Overview** summarises the reports on one page:

![Overview of a survey](images/manual-06-overview.png)

**Species** ranks taxa by the spectra whose tags occur in their proteomes. The top genus here,
*Pectobacterium*, is the current genus of *Erwinia carotovora*. A ranking is evidence, not a
presence call: short tags cannot resolve close species, and "no call" does not mean absent. Below
200 spectra with taxon evidence (the minimum the experimental species call needs, by default) the app shows
the ranking as too little evidence, and it never suggests a search database from a ranking.

![Species ranking](images/manual-07-species.png)

**Digest** shows which protease the tag ends fit best, as sequence logos around the cut, with
the runner-up model and FASTag's reasoning:

![Protease call](images/manual-08-digest.png)

**Run QC** (`-qc_out`) gives no good or poor verdict: no threshold for one has been validated.
Help gives reference values with their source (the tag yield of profile and centroided conversions
of the same runs). It names the isobaric kit of a labelled run (`reporter_kit`): the label
mass on the tag ends decides TMT (229.163 Da) or TMTpro (304.207 Da), and the kit is the
smallest one of that label that holds every reporter channel seen, so the PXD000001 run is
`tmt6plex` (the original TMT 6-plex reagent, with 127C and 129C; the current one has 127N and
129N, and both count as TMT 6-plex). Larger kits whose extra channels were not seen are not
listed. When the label mass cannot decide (a Da fragment tolerance, too few tags),
`reporter_kit_candidates` lists the smallest kit per label, for example `tmt10plex,tmt16plex`,
marked `reporters_only`. When the label mass and the channels disagree (a TMT label, but a
channel only TMTpro has), no kit is called: `reporter_kit` is `conflict`,
`reporter_family_evidence` is `label_conflict`, and the report names both the label and the
kits the channels allow.
`reporter_channel_<label>` counts the MS/MS spectra with each reporter above the noise
threshold (3x the spectrum's median peak), out of the spectra that can show it.

**Mass-shift survey** measures mass shifts against a protein database. A mass shift is the
precursor mass minus the mass of the database peptide the spectrum's tags are placed on: a tag
spells only a few residues, so the database supplies the rest of the peptide, and with it the
peptide's mass. In Inputs, **Protein database** is one required choice: **Your FASTA**, **A
shipped proteome** (human, mouse, yeast or E. coli) or **None: tags only, no mass shifts**; a
Filter database can stand in for your FASTA
(choose **Your FASTA** to use it; None is then not offered). When a species
report of the same file is open, the line under the choice says what it found: with too little
evidence, or on ion-trap spectra, it suggests nothing; it names a taxon ranked first as a ranking;
and it suggests a shipped proteome only when the species call found the organism present. With None the run
writes no shift report (the tags table, and any other report you chose): the shift reports (placements, mass-shift table, spectra per shift,
accounting, mass-gap report) are off, Outputs & run says why, and Run reads **Run (tags only)**. The shipped proteomes place
tags from 8 residues (human, mouse) or 7 (yeast, E. coli); the workflow's Extension 3 reaches 9.

**Identifiability triage** writes one row per MS/MS spectrum, tagged or not (the identifiability
table, which the command line calls the census), and the **Triage** tab ranks it. Besides figures of
the best tag (its E-value, length and confidence, not the tag itself), the table gives:

| Column in the app | In the file | What it is |
|---|---|---|
| **Longest tag** | `max_len` | The longest tag of the spectrum. |
| **Residues covered** | `res_cover` | How many residues of the peptide the spectrum's tags cover together. A tag read from b ions is placed by its orientation when a Filter database match determines it; otherwise the tags are folded so that a stretch read on b and on y ions counts once, and the cover is a lower bound (`res_cover_exact` 0, marked approximate). A gapped tag makes it a lower bound too, and so does **Mirror-read check** (Identifiability, advanced; off by default) when two database-placed tags read the same residues as mirror images. |
| **Total ion current** | `tic` | The summed intensity of the spectrum's peaks as read (those with a positive intensity), before any peak is removed; 0 for a spectrum without such a peak. |
| **Xrea** | `xrea` | How unevenly that intensity is spread over the same peaks (Na and Paek, J Proteome Res 2006): 0 when all peaks are equally intense or there is only one, higher when a few strong peaks stand out over many weak ones, always below 1; empty for a spectrum without such peaks. |

Total ion current and Xrea are candidate features for predicting identification; FASTag makes no
call from them. A table written before FASTag 1.16.5 (census format 3 or older) has neither. The
run summary gives the cap on the tags per spectrum (Tags per spectrum, `max_tags`). Give the
identifications of the same run (idXML or mzIdentML with q-values; for a file without them see
**Accept hits** under Advanced) under **Add optional input** to mark which
spectra your search identified: an unidentified spectrum whose best tag is at or below the
**Triage E-value** (Settings, 0.01 by default) is a triage candidate, which FASTag marks in the table. The score is experimental and
not an error rate.

## 4. Database reduction

**Database reduction** places the tags on a protein FASTA (**Protein database**, required in
Inputs) and writes a ranked protein shortlist, a reduced FASTA (the shortlisted proteins plus your
**Background proteins**, such as the host proteome and contaminants) and a configuration for Sage,
Comet or MSFragger (for Comet, a fragment to merge into your `comet.params`, unless you give your
own Comet template in Inputs). Choose the engine and the protease under **About these spectra** in Inputs;
Settings holds the variable modifications written into the configuration. Results open on the
**Shortlist** tab, which ranks the proteins and shows where the reduced FASTA and the configuration
were written.

The shortlist narrows the search space; it is not an identification and not FDR-controlled. Search
the reduced FASTA with your engine. Sage and Comet make their own decoys; for MSFragger, FASTag adds
reversed `rev_` decoys to the reduced FASTA, but only while the Search-engine configuration is
written too. The workflow sets the shortlist recipe (`-preset db_reduction`) of
[SHORTLIST.md](SHORTLIST.md) (tag length 4, extension 6, at least 1 spectrum per protein, gapped
placements, E-value 100, shortest placed tag 6 residues, 2 missed cleavages). With E-value 100 it
passed its held-out test on large metaproteome databases (searched with Sage). With MSFragger the recipe is not validated: it
passed its second held-out test and failed the third. When no protein reaches the minimum and no background proteins are given, the
reduced FASTA would be empty: neither it nor the configuration is written, and the run counts as
failed. When the tag ends clearly show a protease that does not fit the one set (Lys-C and Arg-C fit
Trypsin; an inconclusive call, an unspecific protease or a cleavage specificity of none refuses
nothing), a run that asks for the reduced FASTA or the
configuration fails too: FASTag writes neither the
reduced FASTA nor the configuration, the log says why, and
the run counts as failed. Set the protease to the one used, or to Auto;
**Write for non-tryptic runs** (Advanced) writes them anyway.

## 5. Batch runs

Every task can run on several files. In **Inputs**, switch **One file | Batch** to **Batch**, then
**Add files…** or **Add folder…** (the spectra files directly inside the folder). Each file runs in
turn with the same settings, and writes its tags and reports beside its input, named after it
(`sample1.tags.tsv`, `sample1.digest.tsv`); **Change…** beside Output folder sends them elsewhere,
for example when the inputs are read-only. **Run N files** starts the queue; the **Batch** view
lists the files with their state and log, and **Retry failed** runs the failed ones again.
**Stop…**, in the run status at the top right, offers **Stop after this file**, **Stop now** or
**Keep running** while a file is running; completed files keep their results. A cancelled or failed run never
touches earlier results: FASTag gives an output its real name only when the run succeeds. A failed run (any exit
code but 0, 13 included) writes nothing, not even the tags table; its log says why. Identifications cannot be given in Batch mode, since one file of identifications cannot
belong to every input.

The **Summary** in the Batch view compares the files: one row per file, with the task's key
columns (for Run QC, for example, MS/MS count, tag yield, charges, analyser, instrument and
isobaric kit). A ≠ marks a call that differs from its column's majority, which needs at least three
files with calls. **Export summary TSV…** saves the table. **Load SDRF…** (or dropping an
`.sdrf.tsv` on the window) compares the results with the sample annotations of an SDRF file:
organism, cleavage agent, label, modifications, instrument and fragment tolerance.
**Export SDRF corrections TSV…** writes the proposed differences with their evidence for a curator;
the SDRF itself is never changed. After a batch of mass-shift surveys, **Pool the batch** in
Results › Mass shifts › By residue pools the mass-shift tables of the finished files into one
matrix.

## 6. Presets and remembered settings

A task sets the values it needs; every other value starts at FASTag's default. **Presets**, at the
top right of every Setup step, loads FASTag's own defaults (**Load FASTag defaults**) or a preset of
yours; on Settings it also offers **Save as preset…**, which stores what differs from the task or
the defaults under a name. A preset stores no file paths: input files such as a FASTA are left
out, and a report is stored by its name and written next to the tags file of the run that uses it.
Presets are kept on this computer.

The app also remembers the settings of the last run, but never uses them on its own:
**Continue last run (n)** at the top right of step 1 offers its n settings. Choosing another task
replaces the settings but keeps the input files it uses and the instrument; a line in Inputs says
what it kept and dropped, and **Undo** brings back what it replaced. **Reset** on Settings takes
the form back to where it started: the task, the preset or the defaults. **Load FASTag defaults**,
like choosing a task, keeps the input files and an Instrument or Fixed modifications you changed. **History** keeps every run with its settings: its row menu
loads them into Setup again or re-runs them. **Export INI…** writes the parameters of a run as an
INI file for the command line (`FASTag -ini file.ini`); **Import INI…** reads one back into the
form (with Undo; an INI that names a spectra file or outputs brings those paths too).

Every export and save needs a new file name: choosing the name of a file that exists gives "A file
with this name exists. Choose another name."

## 7. Getting help

**Help** (F1) opens a searchable guide beside the results: a getting-started page, every tab,
every setting and every error message, and a glossary of the terms the app uses (E-value, tagged
and strong tags, identifiability table, Total ion current, Xrea and others). The (?) beside a
setting gives a short description, its default and its command-line name; **More in Help** opens
the full entry.

![Help panel](images/manual-09-help.png)

**History** keeps every run with its exact command line, so a result can be reopened or re-run.
Re-run checks the run again as it is now: the checks of Setup's Run run on the recorded settings and
on the files as they are today, and what Setup waits for (a red flag, no E-value cutoff and no tag
limit, outputs to overwrite) is asked again. A check that blocks starts nothing; History says why and
offers **Open its settings in Setup**, where the check shows its fix.

The app runs only the FASTag command-line program of exactly its own version, the one that comes
with it. If the title bar says the FASTag program does not match the app, Run, batches and History
re-runs are held, and the message above Run names both versions and how to fix it (Help, FAQ: "The
title bar says the FASTag program does not match the app").

Questions and bugs: [GitHub issues](https://github.com/okohlbacher/FASTag/issues).
