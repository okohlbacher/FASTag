# PREREG: Mass-shift survey on a targets-only index (decoys by affix not indexed; tag floor from target residues)

Status: **DRAFT r3, not frozen; freeze-ready** (2026-12-17). r3 records the owner's answers of 2026-12-17: the
switch is `-recon_decoys index|skip`, default `index`; hand-off runs keep decoys; Q4 as proposed (§9). No owner
question is open. What is left are the freeze steps of §8 (2-6): the candidate code (not written yet), the exclusion
tool, the pool and the adversarial review of the freeze checklist. r2 fixed the findings of a first review of r1. No
candidate data have been selected, fetched or opened. No PRIDE description or file listing of a candidate project has
been read. The pool is defined by rule only and built only by the frozen `pool.py` (§3); by the owner's rule of
2026-12-16 (§9 Q1) a hand reading spends a PXD, and by its extension of 2026-12-17 so does a script's read of a
deposited result or search file before the freeze tag (§3). Frozen when the tag `prereg/survey-targets-only-1`
names a commit that holds this file, `survey-targets-only/` (run.sh, score.py, pool.py, `fixed-exclusions.txt`,
`exclusions.tsv`, `runs.tsv`, `fastas.tsv`, `FROZEN.sha256`) and the shared tools (§3). Scored once. Later changes
are dated amendments. An amendment written after any held-out output was opened says so.

Origin: D. Tabb's notes on the 1.23.2 GUI, "no decoy warning" (`output/dave-usability-2026-12-16/science.md` §1,
measure 1c; `critique.md`, "Science 1c" and "Output changes and preregistration"). Owner decisions that apply:
2026-12-16 (everything ships as 1.24.0; a scientific default change needs a preregistered held-out test; PXD045734 is
development data and never part of a preregistration), 2026-12-07 (semver: a changed default or output is a minor
version).

## 1. The change and the claim

**Today (1.23.2).** `-recon_fasta` (and `-fasta` when it is the placement database) is indexed whole, so decoys are
placed like targets. Decoys are recognized by accession affix (`Shortlist::isDecoy`, the `-shortlist_decoy_affix`
list: `DECOY_ decoy_ rev_ REV_ reverse_ XXX_ shuffled_ random_` as prefixes, `_DECOY _rev` as suffixes,
case-insensitive), but only for the hand-off outputs (`-shortlist_out`, `-fasta_out`, `-search_config_out`;
`src/FASTag.cpp:1635-1672`). The derived placement floor (`-recon_min_length 0`) is `ceil(ln(40 R) / ln 14.7)`
over all R indexed residues, decoys included (`autoMinFilterLen`, `src/FastaFilter.cpp:54-61`;
`ProteomeIndex::autoMinLen`). It steps from 8 to 9 residues at R = 54.5 M.

**Candidate (for 1.24.0 or later; not written yet).**
- C1. In a run that writes no hand-off output, entries whose accession the affix list classes as decoys are not
  indexed for placement. `-recon_out`, `-recon_id_out` and every `-delta_*` output therefore never name a decoy.
  The log's index line gives the number of decoy entries left out.
- C2. The derived floor counts the indexed (target) residues only. The hand-off already counts only target residues
  for its digest (`FASTag.cpp:1659-1660`).
- C3. Runs with a hand-off output are unchanged and keep decoys, which they list by design (owner 2026-12-17,
  §9 Q2). The switch applies to survey runs only: `-recon_decoys skip` beside a hand-off output is refused with
  exit 6.
- C4. C1 and C2 are behind the switch `-recon_decoys index|skip` (owner 2026-12-17, §9 Q3), which is **off by
  default** (`index`) until this test passes. With `index`, a run behaves as in 1.23. So the release that carries the
  code changes no default, and the test sets `-recon_decoys skip` explicitly (§4).

**Claim under test.** On public runs and databases that FASTag's development never saw:
- (a) the survey outputs of a target-decoy database equal those of its target part, byte for byte;
- (b) on a database without decoys, turning the switch on changes no output;
- (c) the affix list classes no real target accession as a decoy.

**Not claimed.** That decoys distorted earlier surveys much: on D. Tabb's run they were 0.4 % of the samples (§2).
That the affix list finds every decoy convention: a FASTA whose decoys carry an affix outside the list keeps them as
targets. 1.23 already warns about that case when the database looks target-decoy (`DecoyHelper`, hand-off only
today); the candidate should warn in every placement run (§5.2 S4).

## 2. Development evidence (PXD045734, development data; not used below)

D. Tabb's run S4_93 (93 y lens, urea-soluble), 1.23.2 Linux, the GUI's Mass-shift survey command
(`output/dave-usability-2026-12-16/science.md` §1, dax `/scratch/kohlbach/w1216-dave/science/runs/`):

| database | entries | residues | derived floor | MS2 placed | samples | localized gaps | decoy samples |
|---|---|---|---|---|---|---|---|
| UP000005640 2026_04 | 20,414 | 11.4 M | 8 | 4,166 | 4,027 | 426 | – |
| the same + reversed `rev_` | 40,828 | 22.8 M | 8 | 4,180 | 4,042 | 427 | 16 |
| authors' FASTA (Swiss-Prot + TrEMBL) | 80,581 | 29.0 M | 8 | 4,169 | 4,030 | 426 | – |
| the same + reversed `rev_` | 161,162 | 57.9 M | **9** | **2,680** | **2,590** | **253** | 6 |

- Decoy placements: 16 of 4,042 samples (0.4 %), one of them taken from a target (scan 22837, CRBB2 +156.10 → its
  reversed decoy +330.22).
- The floor step: on the TrEMBL-sized target-decoy FASTA the survey lost 36 % of its placed spectra and 41 % of its
  localized gaps, with nothing in the log but `min tag length 9 (derived)`.
- Expected under the candidate: each target-decoy row equals the row above it.

## 3. Held-out data (selection by rule; nothing selected yet)

The test has two parts: runs, which exercise the survey's code paths, and databases, which exercise the affix rule
and the floor step.

**Runs: pool rule.** PRIDE Archive projects with:
- DDA MS2 that FASTag reads: Thermo `.raw`, Bruker `.d`, or mzML;
- one organism in PRIDE's structured organism field, with a UniProt reference proteome (selection reads that
  field; no deposited result file is opened, and no project description is read);
- 1-200 RAW files, ≤ 100 GB.

One run per project, from six projects, one per stratum:
- (1) Orbitrap HCD, label-free, human;
- (2) Orbitrap HCD, label-free, any other organism among mouse, rat, yeast, *E. coli*, *Arabidopsis*, fly, zebrafish;
- (3) Orbitrap HCD, TMT or iTRAQ;
- (4) ion-trap MS2 (CID, LTQ or Orbitrap with ITMS MS2);
- (5) timsTOF DDA-PASEF;
- (6) Orbitrap HCD, SILAC.

Within a stratum the newest eligible project is drawn: by publication date, after the exclusions below. Within a
project, the first RAW in byte order of the file name. Reserves: the next two projects per stratum. The pool is built
at the freeze step by a committed, frozen script (`survey-targets-only/pool.py`, to be written).

**PRIDE metadata (owner decision 2026-12-16).** Reading the PRIDE fields a frozen selection rule reads (the owner
names description, organism part, instrument and file list) keeps a PXD eligible. Reading a deposited result or
search file, or browsing a project by hand, spends it; an agent that reads a project's text to develop or check a
rule counts as browsing by hand. So the pool is built only by the frozen script (`survey-targets-only/pool.py`), run
once at the freeze step: nobody, person or agent, reads a candidate project's PRIDE page, description or file listing
before or beside it, and a PXD read by hand is spent and goes on the fixed exclusion list. This rule reads organism,
instrument, labelling, file list and publication date, and never a project description or a deposited result file.

**Script reads of deposited files (owner decision 2026-12-17).** The rule extends to committed scripts: a script
that reads a candidate project's deposited result or search file before the freeze tag spends that PXD, as a hand
reading does. Such reads (for eligibility, the draw or sizing) therefore move after the freeze tag, into the frozen
pipeline; their outputs are hashed, and the runner checks the hashes. Before the tag, scripts read only PRIDE
metadata (the fields above, the file list included). Here this concerns the authors' deposited FASTAs (D_auth and
database (v) below), which are treated as search files. Whether a project holds a FASTA is read from its file list.
No deposited FASTA is fetched or opened before the tag: `run.sh` fetches those of the drawn projects and their
reserves after the tag (PRIDE checksums), and writes `fastas-deposited.tsv` (file, sha256, and the decoy check that
decides D_auth). `score.py` checks those hashes before it scores.

**Databases** (`fastas.tsv`, fixed at the freeze; sha256 of each; the deposited FASTAs D_auth and (v) are fetched
after the tag and hashed into `fastas-deposited.tsv`, as above):
- T_s: the UniProt reference proteome (canonical) of the run's organism, release current at the freeze.
- T_l: T_s, then UniProtKB/Swiss-Prot entries of other organisms in file order, until the target residues first
  exceed 40 M. Then T_l is below the 54.5 M step and T_l + reversed is above it.
- Decoy variants of each T: D_rev (reversed, prefix `rev_`), D_mq (reversed, prefix `REV__`, MaxQuant style),
  D_shuf (shuffled with a fixed seed, prefix `DECOY_`), D_suf (reversed, accession + suffix `_rev`).
- D_auth: the authors' deposited FASTA of the run's project, when the project holds one and it contains decoys by
  any convention.
- For the false-hit test only, real target accessions: (i) UniProtKB/Swiss-Prot complete, (ii) the UniProt
  reference proteomes, canonical and isoforms, of the eight organisms above, (iii) UniProtKB/TrEMBL human, (iv)
  RefSeq proteins of the eight organisms above and Ensembl human proteins (RefSeq of the other seven added by §9 Q4,
  owner 2026-12-17), (v) every FASTA deposited by the six drawn projects and their reserves (fetched after the tag).
  (i)-(iv) are current at the freeze and hold no decoys.

**Exclusions (never eligible).** PXD045734 and every run examined in this or any earlier FASTag development are
excluded. Implemented with the shared exclusion tool of the 1.21 opt-in preregistrations,
`acceptance/1.22/optins-common/exclusions.py` (PR #376, branch `prereg/optins-freeze-ready-ext`, r5, commit
80b5c175; it enters this test as a copy hashed at the freeze, or from main once #376 is merged):
1. fixed: `survey-targets-only/fixed-exclusions.txt`: PXD045734 with all its runs (D. Tabb's run, the six 1.16
   development runs, the 171 spent held-out runs of `acceptance/1.16/RESULT-dha.md`, the GUI fixture
   `gui/src/fixtures/cli-1.16/pxd045734-lens/`), and every PXD of a FASTag development, test or benchmark record
   that the owner names before the freeze;
2. run record: any PXD in a FASTag run record under the repository, `output/` and `work/` (the tool's rule 2: run
   lists, logs, outputs, result tables, dry runs, scripts that ran it; a file that is neither run record nor
   selection record counts as a run record);
3. mirror: any PXD with a RAW file in the group mirror.

The tool's selection globs name `acceptance/1.22`. Before the freeze they gain the `acceptance/1.24` drafts and
lists, so that a PXD named only as screened or excluded here stays a selection record. That is a dated change of the
copy, and it is reviewed with this draft. `exclusions.tsv` (its output) and the tool are hashed into
`FROZEN.sha256`.

## 4. Pipeline (`survey-targets-only/run.sh`, to be written; frozen)

- **Binary.** One binary: A, the first FASTag release with C1-C4 (switch off by default), the Linux x64 bundle,
  installed read-only under `/ceph/ibmi/abi/oliver/opt/` and hashed. Every comparison is within A: arm **on** sets
  `-recon_decoys skip`, arm **off** leaves it at its default `index`. A second release is not used as the control,
  because the release that carries C1-C4 may change other text (for example option descriptions in `params.ini`)
  for reasons unrelated to this test. Freeze step 2 checks that A with `index` reproduces the 1.23.2 base build.
- **Command** (both arms, every run × database): the GUI's Mass-shift survey,
  `-in <run> -out tags.tsv -recon_fasta <db> -recon_out recon.tsv -delta_out delta.tsv -delta_spectra_out
  delta_spectra.tsv -delta_counts_out delta_counts.tsv -extension 3 -threads 16 -params_out params.ini`, plus
  `-recon_decoys skip` in arm on. No hand-off option. Each arm runs in its own directory with these relative output
  names and the same absolute `<run>` path, so that the paths written to `params.ini` and the log agree between
  arms.
- **Arms.** on(T), on(D) and off(T) for T ∈ {T_s, T_l} and every decoy variant D of that T, plus D_auth where it
  exists. off(D) is run too, but only reported (§5.3).
- **Normalization.** The data outputs (`tags.tsv`, `recon.tsv`, `delta.tsv`, `delta_spectra.tsv`,
  `delta_counts.tsv`) hold no path, version or time (checked on 1.23.2 outputs), so they are compared byte for byte
  without any change. In `params.ini`, `score.py` removes exactly one line: the database path (`recon_fasta`) for E1,
  the switch (`recon_decoys`) for E2. Every other byte is compared. The log is not gating: it is compared after
  removing timing lines, the index line (`Recon index: ...`) and C1's decoy line, and its remaining differences are
  reported.
  Constructed variants keep the targets in T's order, with the decoys after them, so that the target part of each
  indexed database is T itself.

## 5. Endpoints (`survey-targets-only/score.py`, to be written)

### 5.1 Primary (all must hold)

| # | endpoint | criterion |
|---|---|---|
| E1 | equivalence: on(D) against on(T) for every run, T and variant D of T (constructed decoys) | every data output and `params.ini` byte-identical after normalization, in every pair |
| E2 | no change without decoys: on(T) against off(T) for every run and T | every data output and `params.ini` byte-identical after normalization |
| E3 | no false hit: target accessions of databases (i)-(iv) that the affix list classes as decoys | 0 |

E1 is the critique's criterion: the survey of a target-decoy database equals the target-only run, minus the decoy
placements. The constructed variants cover the four affix conventions and both sides of the floor step. E3 is a full
census, not a sample: every accession is tested.

### 5.2 Secondary

- S1. D_auth: on(D_auth) against on(T_auth). T_auth is the part of D_auth that the affix list classes as targets.
  Reported per project. If not identical, the cause (an undetected decoy convention, or duplicates) is reported.
- S2. Affix hits in the deposited FASTAs (v): each hit is listed with its accession. A hit is called false when its
  sequence is not the reversal of another entry of the same file and the file's other decoys use another affix.
  Reported, not gating, because the truth is not known for every deposited file.
- S3. Recall on the constructed variants: the share of decoy entries classed as decoys. Expected 1.0, reported.
- S4. Warning: an arm-on run whose database holds decoys under an affix outside the list logs the warning that 1.23
  writes only with a hand-off (`FASTag.cpp:1670-1674`, OpenMS `DecoyHelper`). Constructed check: T plus reversed decoys
  under one affix that `DecoyHelper` recognizes and the list lacks, chosen from the OpenMS source at the freeze;
  one run per stratum. Reported separately from E1-E3; it gates only the claim that such databases are flagged.

### 5.3 Reported without a verdict (what the switch changes)

Per run and database, off(D) against off(T) (1.23 behaviour):
- decoy samples;
- samples moved from a target to a decoy;
- the derived floor;
- MS2 placed, samples and localized gaps, with the relative loss at the floor step.

This is the effect size that motivates the change. It is not a criterion.

## 6. Outcome

- **PASS**: E1, E2 and E3 hold. `skip` may then become the default of `-recon_decoys` (survey runs only; C3) in a
  later minor release. CHANGELOG and README say that decoys are not placed and that the floor counts targets.
- **FAIL**: any of E1-E3 fails. Nothing ships. An E3 hit is a defect of the affix list: a fix needs a new
  preregistration on new data.
- **INVALID**: a frozen file's hash differs, a binary is not the frozen one, or fewer than 4 of the 6 strata
  yield a run after reserves. Reported to the owner, not scored.

## 7. Analysis plan

- `score.py` reads only the run directories and the frozen lists. It is run once. It writes `verdict.json` and
  `pairs.tsv` (one line per comparison: files compared, files differing, first differing line).
- E3 streams each database once and counts accessions by `isDecoy` with the frozen affix list. The decoy test is
  re-implemented in Python, and a self-test checks it against FASTag's
  (the `isDecoy` cases of `test/shortlist_test.cpp` plus 1,000 random accessions).
- No threshold here is tuned on held-out output. Deviations are amendments.

## 8. Freeze checklist (in order)

1. Owner answers §9 Q2-Q4 (Q1 answered 2026-12-16) and approves this draft. **Done 2026-12-17:** Q2-Q4 answered,
   the draft accepted as proposed.
2. Candidate code merged with `-recon_decoys` defaulting to `index` (C4). With `index`, the CLI outputs on the test
   fixtures are byte-identical to the 1.23.2 base build; ctest and the GUI tests green; binary A installed.
   Dry run of `run.sh` and `score.py` on D. Tabb's run (spent, §2) with UP000005640 and its `rev_` variant: E1 and
   E2 hold there, and arm on logs C1's decoy line. A failure there is a defect to fix before the freeze. The numbers
   are reported in the freeze notes, not used.
3. The tool copy with the `acceptance/1.24` globs. `exclusions.tsv` written from the repository, `output/`, `work/`
   and the mirror dump. The fixed list hashed.
4. The pool built by rule (§3); `runs.tsv` and `fastas.tsv` written; T_s, T_l, their constructed variants and
   databases (i)-(iv) downloaded or built and hashed. No run file and no deposited FASTA fetched yet (§3, owner
   decision 2026-12-17).
5. Adversarial review of steps 1-4; `FROZEN.sha256`; tag `prereg/survey-targets-only-1`; push.
6. Fetch the runs (checksums), run `run.sh` (it fetches the deposited FASTAs and writes `fastas-deposited.tsv`),
   score once.

## 9. Owner questions (each with a recommendation)

- Q1. Does reading PRIDE metadata (project description, file listing) spend a PXD? **Answered by the owner,
  2026-12-16:** reading the fields a frozen selection rule reads (description, organism part, instrument, file list)
  keeps a PXD eligible; reading result or search files, or browsing a project by hand (an agent reading its text to
  develop a rule counts), spends it. So the pool is built only by the frozen `pool.py` (§3), and rule R (projects
  published after the freeze) is not needed. This rule still reads no description and no result file. **Extended by
  the owner, 2026-12-17:** a committed script's read of a deposited result or search file before the freeze tag
  spends the PXD too; such reads move after the tag, with hashed outputs that the runner checks. Here: the deposited
  FASTAs (D_auth, database (v)) are fetched only after the tag (§3).
- Q2. Should hand-off runs also skip decoys? They list decoys in the shortlist today. Recommendation: keep C3 for
  1.24, and decide separately. **Answered by the owner, 2026-12-17:** hand-off runs keep decoys; the switch applies
  to survey runs only (C3).
- Q3. Switch name and form. Recommendation: `-recon_decoys index|skip`, default `index` (1.23 behaviour) until
  this test passes; arm on runs `-recon_decoys skip`. `skip` is refused with exit 6 when combined with a hand-off
  output if Q2 keeps decoys there. **Answered by the owner, 2026-12-17:** as recommended: `-recon_decoys
  index|skip`, default `index` until this test passes; `skip` beside a hand-off output is refused with exit 6 (C3,
  C4).
- Q4. Is E3's census over (i)-(iv) enough, or should NCBI nr be added (about 1 billion accessions, many formats)?
  Recommendation: not nr. Add the eight organisms' RefSeq proteins. **Answered 2026-12-17** by the owner's
  acceptance of the drafts as proposed: not nr; the RefSeq proteins of the eight organisms are in (iv) (§3).
