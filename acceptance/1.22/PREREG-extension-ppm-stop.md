# PREREG: `-extension_ppm_stop` on fresh Orbitrap data (held-out test of a new opt-in)

Status: **DRAFT r1h, freeze-ready on FASTag 1.25.0, not frozen** (2026-12-16; dev dry run and freeze-checklist test
§10; r1c the same day: shared exclusion tool, mzid binding, `P`, §9, and a new owner question on the pool, §11 Q7;
r1d: the shared tool's r3d changes and a date error in §3; r1e: the shared tool's r3e changes and §3's RAW-count rule
against the recorded search lists; r1f: the owner's PRIDE rule of 2026-12-16, §3, §11 Q3 and Q8; r1g, 2026-12-18: the
option shipped in 1.25.0, §1, §4, §8, §11 Q2; r1h, 2026-12-18: the owner's answers of 2026-12-17 (§11), author files,
eligibility, draw and manifest after the tag (`optins-common/postfreeze.py`, §3, §8), the bundle's own .NET, §8
rewritten as the freeze checklist; §9). Not reviewed yet (§8 step 1). The owner's order of 2026-12-18: "freeze the
ppm-stop prereg on 1.25.0". No held-out file of any kind has been fetched or opened, and no FASTag run of a held-out
project exists. Frozen when the tag `prereg/extension-ppm-stop-1` names a commit that holds this file,
`optins-common/` and `extension-ppm-stop/`: run.sh, score.py, pride_search.py, pick.py, selftest_pick.py,
`fixed-exclusions.txt`, `controls.tsv`, the selection (`exclusions.tsv`, `exclusions-mirror.tsv`,
`exclusions-report.tsv`, `sel/`, `planned.tsv`, `studies.tsv`) and `FROZEN.sha256` (§8 step 8 lists what it hashes);
`*.tsv` is gitignored, so each is added with `git add -f`. After the tag, as dated amendments in this order:
`eligibility.tsv`, `drawn.tsv`, `draw.log`, `runs.tsv` and `postfreeze.sha256` (the post-tag step, §8 step 13; the
runner reproduces them before any job), then `FROZEN-RAW.sha256`. Author files and RAWs are fetched only after the
tag. Scored once. Later changes are dated amendments; an amendment after any held-out output was opened says so.

Origin: #151 follow-up (BACKLOG Science). The #151 rule was chosen on Da and ppm dev data, but shipped (1.21,
`-extension_da_stop`) for Da MS2 only; at ppm it raised Pandey dev best-tag agreement 65.5 → 81.6 %. Owner
decisions that apply: 2026-12-05/08 (each opt-in gets a preregistered held-out test; a default change needs its own
preregistration, Species and shortlist included), 2026-12-09 (options may be added or removed at any time; a removal
is a row in `data/cli/removed-options.tsv` in the next minor release).

## 1. The option and the claim

- **Option (new, opt-in, default off; #376, merged 2026-12-17, shipped in 1.25.0).**
  `-extension_ppm_stop`. With `-extension > 0`, on MS2 tagged at a ppm fragment tolerance (Orbitrap and TOF under
  the default per-analyser tolerance, 20 ppm), extension stops at a step where more than one residue mass fits among
  the graph's retained edges, or whose peak has no complementary ion: the rule of `-extension_da_stop`, gated by the
  MS2's tolerance unit (`extendPath()`: `stop = tol_ppm ? extension_ppm_stop : extension_da_stop`). The stopped
  walk is a prefix of the greedy one. Da MS2 are never touched, and `-extension_da_stop` does not act on ppm MS2
  (ctest `extension_ppm_stop_cli_test`; test 25 of `fastag_test` checks the complement rule and, since r1b, the
  ambiguity rule at ppm). Without the flag every output is byte-identical to main before the change (26 cases, 107
  files, §10); the parameter files (`-write_ini`, and `-params_out`, which the app writes on every run) and
  `--helphelp` differ by the new option's entry only.
- **Claim under test.** On public Orbitrap HCD data that FASTag's development never saw, at the default tolerance and
  `-extension 6`, the flag raises the share of author-identified spectra whose best tag agrees with the authors'
  peptide (P1, primary), keeps chance agreement low (P2), raises any-of-5 agreement (P3), is not worse at the app
  presets' `-extension 2` and `3` (P4), and is a no-op where it claims to be one (I1, I2).
- **Not claimed.** That the flag should be the default: the shortlist recipe, Species and Characterize are
  **default conditions** (§5.3) that only decide whether a default change may be proposed (owner's call). That
  extension beats no extension: in the dev data `-extension 0` agrees slightly more often than the stopped walk
  (83.1 vs 81.6 %), with tags of 3 residues instead of ~4 (reported, §5.4).

## 2. Development evidence (why these thresholds)

#151 dev runs (8 Pandey PXD000561 Orbitrap runs, `output/ext151/`; truth: D. Tabb's MSFragger re-search, q ≤ 0.01),
`-extension 6 -max_tags 25`, the #151 dev build with the rule switched on at ppm:

| arm | best tag @1 | any of 5 | chance @1 | best length |
|---|---|---|---|---|
| greedy (1.23 default) | 65.5 % | 82.4 % | 0.11 % | 8.07 |
| stop at ppm | 81.6 % | 93.3 % | 0.53 % | 4.28 |
| no extension (`-extension 0`) | 83.1 % | | | 3 |

**Dev dry run with the branch build (2026-12-16, §10; 12 runs of 3 development studies, one with the authors' own
MaxQuant `msms.txt`):** P1 +16.9 pp pooled (study-stratified bootstrap 2.5-97.5 %: +15.9 to +18.0 pp), per study
+14.2 to +20.2 pp, per run +10.8 to +22.5 pp; chance @1 0.58 % (greedy 0.15 %); any of 5 +11.7 pp; P4 at
`-extension 2` +7.3 pp, at `-extension 3` +10.5 pp (every study ≥ +6.3 pp).

**Thresholds.** P1 asks for half the dev effect pooled (+8 pp), a bootstrap lower bound of +4 pp and +2 pp in every
study: the smallest dev run gained +10.8 pp, so a study below +2 pp means the rule does not carry over to it. P2's
1 % ceiling is above the dev value (0.5-0.6 %) and equals what tags of 3 residues give (dry run e0: 1.0 %). P3 +5 pp
is less than half the dev gain. P4 is non-inferiority (−1 pp pooled, −3 pp per study), as in PREREG-extension-da-stop.

**Power.** At 6-8 runs per study and ≥ 300 truth scans per run, the bootstrap half-width at 12 runs was ~1 pp; the
dev effect is twice P1's pooled margin. What can fail P1 is a real difference between Orbitrap studies (instrument
generation, acquisition, search), which is the question.

## 3. Held-out data (public; selection fixed before the freeze, eligibility and draw after the tag)

**Pool rule.** PRIDE Archive v3 projects (metadata only: titles, instruments, organisms, protocols, file names and
sizes), as the committed `extension-ppm-stop/pride_search.py` (written 2026-12-16) selects them when run once,
unchanged, as `pride_search.py <dir> 15 exclusions.tsv` at the freeze (§11 Q7, decided; §8 step 4): every instrument
one of the script's Orbitrap models with HCD MS2 (Q Exactive, Q Exactive Plus, HF, HF-X; Orbitrap Exploris 240, 480;
Orbitrap Fusion, Fusion Lumos; Orbitrap Eclipse: its `INSTR`; r1-r1g's text left out the Orbitrap Fusion, which the
script admits); one organism among human, mouse, rat, yeast, *E. coli*, *Arabidopsis*, fly, zebrafish; MaxQuant
named in the metadata; no labelling (TMT, iTRAQ, SILAC), PTM (phospho, glyco, ubiquitin, acetylome), cross-linking,
DIA, single-cell or immunopeptidomics term in it; a MaxQuant `msms.txt` or txt archive in the file list; 6-60 RAW
files, ≤ 60 GB; no PXD of `exclusions.tsv`. Sorted by publication date, newest first.

**Exclusions** (never eligible; `optins-common/exclusions.py`, its output `exclusions.tsv` hashed), as
PREREG-extension-da-stop §3: (1) `extension-ppm-stop/fixed-exclusions.txt`: the #151 sets (PXD000561, PXD001945,
PXD000865), this draft's dev studies (PXD066863), PREREG-extension-da-stop's S1-S4 and reserves and its fixed list,
PXD085156 (phosphotyrosine enrichment by file name) and, since r1h, PXD037803 (PREREG-census-mirror-check, frozen
2026-12-18: under §11 Q6 the first preregistration frozen keeps a shared study); (2) any PXD in a FASTag run record;
(3) any PXD with a RAW in the group mirror. The two extension pools are disjoint by construction (ion trap here is a
control only; each fixed list names the other's studies). A 1.22 preregistration frozen before this one adds its
studies and reserves to `fixed-exclusions.txt` (§8 step 3).

**Studies** (`extension-ppm-stop/pick.py` applies this rule to `pride_search.py`'s output, r1h: newest first, ties by
accession, the first four of the pool after exclusions with distinct instrument models (a project sharing any model
with a study already taken is skipped); reserves: the next two after the fourth by date, whatever their instruments,
in that order; pick.py also writes `planned.tsv`, `studies.tsv` and the proteome list. A first search of the 400
newest projects per instrument term found 26 candidates, 25 of them already used; the search of 1,500 per term found
64 unused. Both searches allowed 4-60 RAWs, not this rule's 6-60 (r1e, below); with 6-60 the counts are 24, 23 and
60):

| study | PXD (published) | instrument, organism | truth (author) | RAWs | runs planned | genus taxid |
|---|---|---|---|---|---|---|
| S1 | PXD064112 (2026-12-11) | Q Exactive HF; human | MaxQuant `txt.zip` | 21, 46.3 GB | 8 | 9605 |
| S2 | PXD076516 (2026-12-10) | Orbitrap Exploris 480; human (HEK interactome) | MaxQuant `msms.txt` | 12, 4.2 GB | 8 | 9605 |
| S3 | PXD076514 (2026-12-10) | Q Exactive; mouse | MaxQuant `msms.txt` | 18, 29.9 GB | 8 | 10088 |
| S4 | PXD064734 (2026-10-21) | Orbitrap Fusion Lumos; mouse liver pull-down | MaxQuant `msms.txt` | 7, 8.7 GB | 8 (n = 7) | 10088 |
| R1, R2 | PXD074273 (Orbitrap Eclipse; human; `msms.txt`), then PXD064460 (Exploris 480; human; `txt.7z`) | | | 8 / 6 | 8 each | 9605 |

r1h: this table is r1b's selection, kept as the record. Under Q7 (decided) the freeze replaces it by `pick.py`'s
output on the new search; the expected result, a check and not an input, is S1-S4 as above with the reserves
PXD074919 (2026-10-15, Q Exactive HF, 24 RAWs), then PXD074273 (r1c, r1e below). `planned.tsv` on this branch is still
r1b's and is rewritten by `pick.py` in §8 step 5.

Skipped on the way (pool rule or instrument already taken): PXD081865 (Q Exactive, taken by S3), PXD062363 (4 RAWs).
Check of 2026-12-16 (`output/w1216-prereg-extension/selection/`), repeated at 14:08 with the §8 step 3 command in the
freeze-checklist test (18,503 PXDs excluded: 18 fixed, 18,498 in run records, 600 with RAWs in the mirror): the six
are in no run record and have no RAW in the mirror; besides this draft's own files they occur only in PRIDE listings
of the PSM-v2 selection (`work/scratch/wave-1216/psm-v2/a5l-search/listing/`), a selection record. Proteomes: UniProt
UP000005640 (human), UP000000589 (mouse).
**r1c: the shared exclusion tool changed, and with it the pool.** `exclusions.py` (r3c of PREREG-extension-da-stop §3)
now counts draw orders, pools, PRIDE project records and other harnesses' exclusion lists as selection records. Its scan
of 16:18 CET excludes 3,638 PXDs (18 fixed, 3,577 in run records, 600 with RAWs in the mirror); the six still pass. But
the pool above was built with r1b's list: of the 25 first-search candidates it counted as used, 19 are not excluded now
(they were only in the alkylation draw's order, pool and PRIDE records or in the PSM-v2 exclusion list), 18 of them
with 6-60 RAWs, and the widened search skipped every PXD r1b's list excluded without recording it. On the recorded
lists the §3 rule still gives S1-S4: two of the 18 are newer than S4, but PXD074149 is an Exploris 480 like S2 and
PXD076462 a Q Exactive HF like S1; PXD080235 (2026-11-02, Q Exactive HF) has 4 RAWs and fails the 6-60 rule (r1d
named it as ruled out by its instrument only; corrected in r1e). Between S4 (2026-10-21) and R2 PXD064460
(2026-09-06) by date lie two of the 18: PXD074919 (2026-10-15, Q
Exactive HF), newer than R1 PXD074273 (2026-10-07), and PXD074288 (2026-09-21, Q Exactive HF-X), older than R1 (r1c
said both were newer than R1; corrected in r1d). So the reserves by the rule would be PXD074919, then PXD074273;
PXD074288 would come next. The table above is unchanged pending §11 Q7. Records:
`work/scratch/wave-1216/prereg-trio/exclusions-r3c-b-first26-report.tsv`; dates and instruments:
`output/w1216-prereg-extension/selection/pride-candidates-4pages.tsv` and `-15pages.tsv`. The r3d tool (scan
of 16:48 CET, PREREG-extension-da-stop §3) excludes the same 3,638 PXDs; PXD064520 (2026-03-17), the one first-search
candidate excluded only through PSM-v2 records, is now held only by the three A5-L `stage1.tsv` screens (its PRIDE file
listing no longer counts), and is older than both reserves either way.
**r1e: the recorded lists were searched with 4-60 RAWs.** `pride-candidates-4pages.tsv` and `-15pages.tsv` were written
by a copy of `pride_search.py` that kept 4-60 RAWs (`output/w1216-prereg-extension/selection/pride_search.py:74`);
the pool rule above and the committed `extension-ppm-stop/pride_search.py:74` say 6-60. Six listed projects have
fewer than 6: PXD080235 and PXD083032 (4 each) in the first search, PXD062363, PXD066260, PXD058847 (4 each) and
PXD038660 (5) in the second. None is a study or a reserve: S1-S4 have 21, 12, 18 and 7 RAWs, R1 and R2 8 and 6, and
the rule's reserves on the recorded lists, PXD074919 and PXD074273, 24 and 8 (PXD074288, next, 8); the selection does
not change. Q7's pool redo starts from a new search with the committed `pride_search.py` (6-60), not from these lists.
**r1f: the owner's PRIDE rule of 2026-12-16** (PREREG-extension-da-stop §11 Q6, decided): "Reading the fields a frozen
selection rule reads (description, organism part, instrument, file list) keeps a PXD eligible; reading result or
search files, or browsing a project by hand (an agent reading its text to develop a rule counts), spends it." For this
pool: S1-S4, R1, R2 and the rule's reserves PXD074919 and PXD074273 were seen only as rows of `pride_search.py`'s
output (published date, organism, instruments, RAW count and size, MaxQuant file names, title), while the script was
written on 2026-12-16. No description, protocol, result or search file of any of them was printed or read: the session
records of the 2026-12-16 agents were checked, and the PSM-v2 agent's record names none of them. The PSM-v2 listings
that name them are metadata (selection records). So they stay eligible, unless the owner counts rows seen while the
script was being written as reading by hand (§11 Q8). PXD085156 was set aside by hand from a file name
(`Robbins-pY-TXT.zip`), a field the rule reads; it stays in `fixed-exclusions.txt`. Q7's redo, the committed
`pride_search.py` run unchanged, is the frozen metadata rule the owner's rule names. The eligibility step below reads
author tables before the freeze, which under the rule spends the candidates: §11 Q3.
**r1h: decided 2026-12-17 (§11).** Q8 (a): the metadata rows seen while `pride_search.py` was written keep the PXDs
eligible. Q7: before the freeze the committed `pride_search.py` runs once, unchanged (6-60 RAWs, PRIDE metadata only),
with the freeze's `exclusions.tsv`, and §3's study rule is applied to its output as written, by `pick.py` (committed
before that run, metadata rows only; §8 steps 4-5). Q3 (a), with the PRIDE rule as the owner extended it on
2026-12-17 (a committed script's read of an author's result file before the freeze spends the PXD too): the author
files are fetched, and eligibility, draw and `runs.tsv` are computed, only after the tag, as part of the frozen
protocol (`optins-common/postfreeze.py`, below and §8 steps 12-14). `studies.tsv` is still written before the tag,
by `pick.py` from metadata alone: each truth path is a fixed place, `$P/author/<PXD>/msms.txt`, that the post-tag step
fills by a frozen rule. Q6: the first preregistration frozen keeps a shared study. PREREG-census-mirror-check was
frozen on 2026-12-18 (PXD037803 added to `fixed-exclusions.txt`; PXD000865 was there); PREREG-delta-shifts has run, so
its projects are in run records; PREREG-extension-da-stop and the localization draft have no pool yet.

**Eligibility, on the author files only, after the tag** (`optins-common/postfreeze.py write`, run once in a checkout
of the tag, runs `optins-common/eligibility.py --analyzer FTMS --fragmentation any` (run.sh's
`OPTINS_POSTFREEZE_ELIGIBILITY`), output `eligibility.tsv`, hashed in `postfreeze.sha256`; MaxQuant labels HCD on some
Orbitraps as "CID", so the fragmentation column is not used): (a) ≥ 90 % of the run's PSMs have "Mass analyzer" =
FTMS; (b) ≥ 300 truth scans after the frozen reader's filters; (c) PSM FDR ≤ 0.01 (`parameters.txt` "PSM FDR" or
`mqpar.xml` `psmFdr`); (d) every passing PSM maps to a RAW scan through the frozen reader. **Placement (r1h):** the
files fetched for a study (its MaxQuant files and any `parameters.txt` or `mqpar.xml` of PRIDE's file list; archives
unpacked) lie under `$P/author/<PXD>/files/`; the one file named `msms.txt` there is copied to the study's truth path
`$P/author/<PXD>/msms.txt`, and `parameters.txt` from its folder, else the one `mqpar.xml` under `files/`, beside it.
No `msms.txt` or more than one: the study is unreadable (one ineligible row in `eligibility.tsv`); no parameter file:
rule (c) fails. A study whose files the reader cannot read, or with fewer than 3 eligible runs, is replaced by the next
reserve.

**Draw** (by the same post-tag step: `optins-common/draw.py` with `planned.tsv`, S1-S4 8 each, R1, R2 reserves of 8 in
that order; then `optins-common/runs_tsv.py` writes `runs.tsv` from `studies.tsv`, `drawn.tsv` and `controls.tsv`;
`draw.log` holds the placement and the scripts' messages): as PREREG-extension-da-stop §3 (byte order,
`n = min(8, N)`, integer rounding, ≥ 3 runs, wrap-around replacement of an unreadable RAW, recorded). Fewer than 3
usable studies: not decidable (`postfreeze.py write` exits 3), reported to the owner before any RAW is fetched.
`postfreeze.sha256` hashes every file under each study's author directory (fetched and placed) and the four outputs;
`run.sh` (through `run_lib.sh`) is INVALID unless the file verifies, lists the manifest, the author files are exactly
those it lists, and `postfreeze.py check` reproduces `eligibility.tsv`, `drawn.tsv`, `runs.tsv` and `draw.log` byte
for byte from them, in a checkout that descends from the tag and holds the tag's `FROZEN.sha256`.

**Controls C2 (development data, fixed in `extension-ppm-stop/controls.tsv`):** the first four PXD000865 0247
ion-trap runs by name, as in the dev dry run (0247_F1_R1_P74830B01, B02, B03, B04; Tabb truth, read from the mirror;
the RAWs are copied from the mirror in §8 step 15). Every MS2 must be ITMS (`-qc_out` of i6off), else INVALID.

## 4. Pipeline (`extension-ppm-stop/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The first FASTag linux-x64 release that ships `-extension_ppm_stop` (1.25.0; §11 Q2, decided),
  installed under `/ceph/ibmi/abi/oliver/opt/fastag-1.25.0` on 2026-12-18 from the v1.25.0 asset (sha256
  `5ab8d25056247691dee1e7390b4254aa452034db3cd271cd622a978fb0d524c7`; `FASTag/FASTag.bin`
  `ef8f05be1ee9a5bfef49b6644d3302b944e68f657aa76a6c3aac83512a9799b2`), made read-only in §8 step 2; every file of the
  bundle in `FROZEN.sha256`, its .NET runtime (`FASTag/dotnet/`, 8.0.34, 187 files) included. r1h: run.sh sets
  `OPTINS_DOTNET_BUNDLED=1`, so FASTag reads RAWs with that runtime and `run_lib.sh` is INVALID if a file under it is
  not in `FROZEN.sha256` (before, `run_lib.sh` set `DOTNET_ROOT` to `/ceph/ibmi/abi/oliver/opt/dotnet-8`, outside
  `FROZEN.sha256`: the #374 verifier's finding).
- **Arms** (each run in its own directory; `-threads 16 -no_progress`; `*on` adds `-extension_ppm_stop`):

| arm | options |
|---|---|
| e6off / e6on | `-extension 6 -max_tags 25` (+ `-census_out`, `-qc_out`: join check, analyzer rule) |
| e3off / e3on, e2off / e2on | `-extension 3` / `2` `-max_tags 25` |
| e0 / e0on | `-max_tags 25` |
| spoff / spon | `-preset species -species_out species.tsv` |
| sloff / slon | `-preset db_reduction -recon_fasta <proteome> -shortlist_out shortlist.tsv` |
| choff / chon | `-preset characterize -digest_out -label_out -alkylation_out` |
| C2: i6off / i6on | `-extension 6 -max_tags 25` on ion-trap runs (+ `-census_out`, `-qc_out`) |

- **Proteomes:** UniProt reference proteomes of the studies' and the controls' organisms (`sel/proteomes.tsv`,
  written by `pick.py`), fetched before the freeze, hashed.
- **Execution:** as PREREG-extension-da-stop §4 (freeze and RAW hashes checked before the binary first runs,
  literal path checks, INVALID without FROZEN.sha256 unless `OPTINS_DRY_RUN=1` marks a development dry run,
  preflight, INVALID, `PREREG_DONE`). r1h: with `OPTINS_POSTFREEZE_TAG=prereg/extension-ppm-stop-1` in run.sh, the
  manifest must be listed in `postfreeze.sha256` (not in `FROZEN.sha256`), and the post-tag step must verify and
  reproduce (§3, Draw) before the binary first runs; STATUS records it.

## 5. Measures and gates (`extension-ppm-stop/score.py`, `optins-common/common.py`)

**Analyzer rule (before any agreement, outcome-blind).** A held-out run with < 90 % FTMS MS2 by `-qc_out` of e6off
is dropped and recorded, never replaced; every study keeps ≥ 3 scored runs and ≥ 3 studies remain, else INVALID.
**Truth, join, unit, bootstrap:** as PREREG-extension-da-stop §5 (`msms.txt` rows of the run, `Reverse` ≠ `+`;
≥ 300 truth scans, ≥ 95 % of them MS2 of the run; first 25 tag rows; I = L; either direction; 2,000 study-stratified
resamples, seed 20261208).

### 5.1 Keep/remove gates (all must hold)

| gate | measure | threshold | dev value (#151 / dry run) |
|---|---|---|---|
| P1 primary | best @1, e6on − e6off | pooled ≥ +8 pp, bootstrap 2.5 % ≥ +4 pp, every study ≥ +2 pp | +16.1 pp; +16.9 pp (14.2-20.2 per study) |
| P2 chance | chance @1 of e6on | pooled ≤ 1 % | 0.53 %; 0.58 % |
| P3 any of 5 | any of 5, e6on − e6off | pooled ≥ +5 pp | +10.9 pp; +11.7 pp |
| P4 presets | best @1, e2on − e2off and e3on − e3off | pooled ≥ −1 pp and every study ≥ −3 pp, each | +7.3 / +10.5 pp |

### 5.2 Integrity (all must hold)

- I1: e0 and e0on `tags.tsv` byte-identical on every run (no extension, no effect); each with tag rows.
- I2: C2 i6off and i6on byte-identical (Da MS2 untouched); each with tag rows; all MS2 ITMS.

### 5.3 Default conditions (no keep/remove verdict)

- S1 shortlist recipe (`-preset db_reduction`, which extends by 6): author protein groups with ≥ 2 PSMs holding a
  proteome accession, recalled when a member is a kept row; median over runs of slon − sloff ≥ −0.02 with ≥ 3 runs.
  Shortlist sizes reported.
- S2 Species: as PREREG-extension-da-stop D1 (first row, q ≤ 0.01, genus taxid; spon ≥ spoff right calls, no more
  wrong calls, right calls in ≥ half the runs).
- S3 Characterize: the digest call (status, protease), the label call (status, label, SILAC) and the alkylation call
  (status, reagent) identical between choff and chon on every run.
- All three hold → a default change may be proposed (a new negative flag; presets cannot set a flag). Any fails → the
  option stays opt-in. Dev dry run: S1 fails (median −0.089; shortlists about half the size), S2 holds (12 of 12 runs
  right in both arms), S3 fails (the alkylation call is lost in 2 of 4 PXD000865 runs).

### 5.4 Reported without a verdict

e0 vs e6on (dry run: 82.0 vs 80.2 %); best length (dry run 7.19 → 4.01); agreement at E ≤ 0.01; per-study tables;
per-spectrum longest tag on vs off; runs dropped by the analyzer rule.

## 6. Outcome

- **All of 5.1 and 5.2 pass:** the option stays (opt-in); its help and README say "validated by
  PREREG-extension-ppm-stop"; §5.3 goes to the owner.
- **Any fails:** reported as failed; the option is removed in the next minor release (owner's OK). No retuning on
  these runs.
- **INVALID** is rerun from scratch after the cause is fixed and recorded as an amendment.

## 7. Cost and staging

Proteomes at the freeze; author tables and RAWs after the tag (`pxd get`, `--dry-run` first, `pxd stage` to dax
`/scratch`). The sizes below are r1b's studies' (PRIDE file sizes); the study rule's result is sized the same way. 8 RAWs per study: ~18 GB (S1), ~3 GB (S2), ~13 GB (S3), ~9 GB (S4), **~43 GB** in all. Node time: the dry run's 176 jobs (12 runs × 14 arms + 4 × 2 controls) took ~1 min of
FASTag and ~3 min of scoring on dax.

## 8. Freeze checklist (r1h; in this order; steps 1-11 are the freeze, 12-16 the frozen protocol after the tag)

The command lines run as written. The r1b freeze-checklist test (§10) ran the earlier order on a scratch copy; the
steps r1h adds (`pick.py`, `postfreeze.py`, `run_lib.sh`'s opt-ins, `freeze.py --studies`) are covered by their
selftests (§10), which step 7 runs again on dax. Manual steps say so. `*.tsv` is gitignored, so every TSV is added
with `git add -f`. Set these first, on the laptop and in the dax session alike:

```
R=/Users/kohlbach/AI/OpenMS/Tools/FASTag
L=$R/work/FASTag/.worktrees/f1218-ppm-stop-freeze   # laptop checkout of G
G=prereg/extension-ppm-stop-freeze                   # the branch to be frozen, pushed
T=prereg/extension-ppm-stop-1                        # the freeze tag (run.sh's OPTINS_POSTFREEZE_TAG)
P=/scratch/kohlbach/prereg-extension-ppm-stop        # must be the directory controls.tsv names (below)
V=1.25.0                                             # the first release with -extension_ppm_stop (§4, §11 Q2)
I=/ceph/ibmi/abi/oliver/opt/fastag-$V
```

`P` is not free: `extension-ppm-stop/controls.tsv` holds absolute paths under
`/scratch/kohlbach/prereg-extension-ppm-stop` (its `raw` and `proteome` columns), and `pick.py` writes `studies.tsv`
and `sel/proteomes.tsv` under the `P` it is given. Keep `P` as set. This line, run in `acceptance/1.22`, prints every
control row whose paths are not under `$P`, and nothing when they agree:
```
awk -F'\t' -v p="$P/" 'NR > 1 && (index($3, p) != 1 || index($7, p) != 1)' extension-ppm-stop/controls.tsv
```

**Before the tag (the freeze)**

1. Review and OK. r1h is reviewed (codex, kimi) and its findings are settled; §11 was answered on 2026-12-17; the
   owner's order of 2026-12-18 is "freeze the ppm-stop prereg on 1.25.0". Nothing below runs before the review.
2. Binary (dax). The install of 2026-12-18 is checked and made read-only (if `$I` is missing, install it first:
   `mkdir -p "$I/dl" && curl -fsSL -o "$I/dl/FASTag-$V-linux-x64.tar.gz" https://github.com/okohlbacher/FASTag/releases/download/v$V/FASTag-$V-linux-x64.tar.gz && tar -xzf "$I/dl/FASTag-$V-linux-x64.tar.gz" -C "$I"`):
   ```
   sha256sum $I/dl/FASTag-$V-linux-x64.tar.gz $I/FASTag/FASTag.bin   # the two hashes of §4, else stop
   chmod -R a-w "$I" && $I/FASTag/FASTag --version
   ```
3. Exclusions (laptop). First §11 Q6: a 1.22 preregistration frozen since PREREG-census-mirror-check (a new tag in
   `git -C "$L" fetch -q --tags origin && git -C "$L" tag -l 'prereg/*'`) gets its studies and reserves into
   `extension-ppm-stop/fixed-exclusions.txt`, one `PXD  # reason` line each. Then the scan (the report covers r1b's six
   and the expected reserve PXD074919, for the record; it selects nothing):
   ```
   cd "$L/acceptance/1.22" && mkdir extension-ppm-stop/sel
   ssh dax python3 -I -B - --dump-mirror /ceph/ibmi/abi/data/PXD/catalog.sqlite < optins-common/exclusions.py > extension-ppm-stop/exclusions-mirror.tsv
   python3 -I -B optins-common/exclusions.py --roots "$L" "$R/output" "$R/work" --fixed extension-ppm-stop/fixed-exclusions.txt --mirror extension-ppm-stop/exclusions-mirror.tsv --out extension-ppm-stop/exclusions.tsv --candidates PXD064112,PXD076516,PXD076514,PXD064734,PXD074919,PXD074273,PXD064460 --report extension-ppm-stop/exclusions-report.tsv > extension-ppm-stop/sel/exclusions.out
   ```
4. PRIDE search, once (laptop; §11 Q7: the committed `pride_search.py`, unchanged, 6-60 RAWs, PRIDE metadata only).
   A run that stops with an error before it writes `pride-candidates.tsv` has selected nothing and is repeated (noted
   in §3); a finished run is the run. The raw listing (all project records, tens of MB) goes to `$R/output`, its hash
   into the branch:
   ```
   python3 -I -B extension-ppm-stop/pride_search.py extension-ppm-stop/sel 15 extension-ppm-stop/exclusions.tsv > extension-ppm-stop/sel/pride_search.out
   (cd extension-ppm-stop/sel && sha256sum pride-search-raw.json > pride-search-raw.json.sha256)
   mkdir -p "$R/output/prereg-extension-ppm-stop" && mv extension-ppm-stop/sel/pride-search-raw.json "$R/output/prereg-extension-ppm-stop/"
   ```
5. §3's study rule (laptop): `pick.py` writes `planned.tsv`, `studies.tsv` and `sel/proteomes.tsv`; exit 3 (fewer
   than four studies or two reserves) stops the freeze: report to the owner (§11 Q5).
   ```
   python3 -I -B extension-ppm-stop/pick.py extension-ppm-stop "$P" > extension-ppm-stop/sel/pick.log; echo "pick.py exit $?"
   ```
   Check, not input: on the lists of 2026-12-16 the rule gives S1-S4 = PXD064112, PXD076516, PXD076514, PXD064734
   and the reserves PXD074919, then PXD074273 (§3 r1c, §11 Q7). `pick.log` decides. Each difference from the check
   (a project published after 2026-12-16, a changed PRIDE record, the day's exclusions) is explained in §3 from the
   committed `sel/` files, and §3's table and §7's sizes are updated to `pick.log`, in the same commit (manual:
   text only). Then:
   ```
   git add -f extension-ppm-stop/exclusions.tsv extension-ppm-stop/exclusions-mirror.tsv extension-ppm-stop/exclusions-report.tsv extension-ppm-stop/planned.tsv extension-ppm-stop/studies.tsv extension-ppm-stop/sel/pride-candidates.tsv extension-ppm-stop/sel/proteomes.tsv
   git add extension-ppm-stop/fixed-exclusions.txt extension-ppm-stop/sel PREREG-extension-ppm-stop.md
   git commit -m "PREREG-extension-ppm-stop: exclusion scan, PRIDE search (Q7), studies by the section 3 rule" && git push origin "$G"
   ```
6. Checkout and proteomes (dax):
   ```
   mkdir -p $P/proteomes && cd $P && git clone -q --branch "$G" https://github.com/okohlbacher/FASTag.git FASTag
   tail -n +2 $P/FASTag/acceptance/1.22/extension-ppm-stop/sel/proteomes.tsv | while IFS=$'\t' read -r f u; do curl -fsSL "$u" | gunzip > "$f" || echo "FAILED $f"; done
   ```
7. Selftests and the development dry run with `$I` and the scripts to be frozen (dax; development data only, the
   manifest of §10):
   ```
   cd $P/FASTag/acceptance/1.22
   python3 -I -B optins-common/selftest_postfreeze.py && python3 -I -B optins-common/selftest_sd_stem.py && python3 -I -B extension-ppm-stop/selftest_pick.py
   OPTINS_DRY_RUN=1 extension-ppm-stop/run.sh $I/FASTag/FASTag /scratch/kohlbach/w1216-prereg-extension/runs/b-runs.tsv $P/dry-run 6
   ```
   Each selftest prints `ok N checks`; STATUS names the bundle's `dotnet` and ends in `PREREG_DONE`, and I1 and I2
   hold (they do not depend on the data). Otherwise stop and report. The dry run's numbers go into §10 (development
   data: no evidential value; differences from §10's branch-build numbers are recorded, not acted on).
8. `FROZEN.sha256` (dax, same directory; the control check above prints nothing first):
   ```
   python3 -I -B optins-common/freeze.py write extension-ppm-stop extension-ppm-stop/controls.tsv $I/FASTag --studies extension-ppm-stop/studies.tsv --out extension-ppm-stop/FROZEN.sha256 --extra extension-ppm-stop/planned.tsv extension-ppm-stop/fixed-exclusions.txt extension-ppm-stop/exclusions.tsv extension-ppm-stop/exclusions-mirror.tsv extension-ppm-stop/exclusions-report.tsv extension-ppm-stop/sel/exclusions.out extension-ppm-stop/sel/pride_search.out extension-ppm-stop/sel/pride-candidates.tsv extension-ppm-stop/sel/pride-candidates.json extension-ppm-stop/sel/pride-search-raw.json.sha256 extension-ppm-stop/sel/pick.log extension-ppm-stop/sel/proteomes.tsv
   git -C $P/FASTag status --porcelain   # only: ?? acceptance/1.22/extension-ppm-stop/FROZEN.sha256
   ```
   `FROZEN.sha256` then holds, by absolute path on dax: every file of the bundle `$I/FASTag` (launcher, `FASTag.bin`,
   `lib/` with its 48 links hashed by content, `dotnet/`, `share-*`, licences, examples: 460 files and 48 links, 508
   entries, on 2026-12-18);
   `controls.tsv` (in the manifest's place), the four C2 Tabb tables under
   `/ceph/ibmi/abi/data/PXD/PXD000865/refs/tabb-pepxml/psms-itms/` and the human proteome; `studies.tsv` and every
   proteome it names; `extension-ppm-stop/` run.sh, score.py, pride_search.py, pick.py, selftest_pick.py;
   `optins-common/` common.py, draw.py, eligibility.py, exclusions.py, freeze.py, postfreeze.py, runs_tsv.py,
   selftest_postfreeze.py, selftest_sd_stem.py, run_lib.sh; and the twelve `--extra` files. Not in it: `runs.tsv`
   (its header only at the tag), the author files, `eligibility.tsv`, `drawn.tsv`, `draw.log`, `postfreeze.sha256`
   (all after the tag, step 13), the RAWs (step 15), this file (the tag names its commit).
9. Commit (laptop). The status line of this file becomes "frozen" and §10 gets step 7's results (text only):
   ```
   cd "$L/acceptance/1.22" && scp -q dax:$P/FASTag/acceptance/1.22/extension-ppm-stop/FROZEN.sha256 extension-ppm-stop/
   git add extension-ppm-stop/FROZEN.sha256 PREREG-extension-ppm-stop.md && git commit -m "PREREG-extension-ppm-stop: freeze on FASTag $V (FROZEN.sha256)" && git push origin "$G"
   ```
10. Tag (laptop). Pushed by the agent on the owner's word of 2026-12-18 ("freeze the ppm-stop prereg on 1.25.0"), on
    the commit of step 9 (the two hashes printed are equal):
    ```
    git -C "$L" tag -a "$T" -m "PREREG-extension-ppm-stop frozen on FASTag $V" && git -C "$L" rev-parse "$T^{commit}" HEAD && git -C "$L" push origin "$T"
    ```
11. The tagged checkout (dax; prints `OK`). The freeze ends here.
    ```
    cd $P/FASTag && git fetch -q --tags origin && git checkout -q -f "$T" && python3 -I -B acceptance/1.22/optins-common/freeze.py check acceptance/1.22/extension-ppm-stop/FROZEN.sha256
    ```

**After the tag (the frozen protocol; in the node session that also runs PREREG-extension-da-stop, §11).** Every
input below is frozen or hashed when it is read, so nothing depends on how long after the tag it runs.

12. Author files (dax; never a RAW). Manual (file names differ per study): for each study of `studies.tsv` (S1-S4,
    R1, R2), the MaxQuant files its `sel/pride-candidates.tsv` row names (`mq_files`) and every `parameters.txt` or
    `mqpar.xml` in PRIDE's file list (metadata): `pxd get <PXD> --files <names> --dry-run`, then without
    `--dry-run`; copy them from the mirror (`pxd` prints where) into `$P/author/<PXD>/files/` and unpack archives
    there (`unzip -q`, `7z x`), nothing else. No author file is opened by hand; only step 13 reads them.
13. The post-tag step (dax, in the tagged checkout of step 11; once). Exit 0: done; 3: fewer than 3 studies drawn,
    stop and report to the owner (§11 Q5) before any RAW is fetched; 2: refused, nothing written (the reason is
    printed):
    ```
    cd $P/FASTag/acceptance/1.22 && python3 -I -B optins-common/postfreeze.py write extension-ppm-stop; echo "postfreeze.py exit $?"
    ```
14. Its amendment (laptop):
    ```
    cd "$L/acceptance/1.22" && for f in eligibility.tsv drawn.tsv runs.tsv draw.log postfreeze.sha256; do scp -q dax:$P/FASTag/acceptance/1.22/extension-ppm-stop/$f extension-ppm-stop/; done
    git add -f extension-ppm-stop/eligibility.tsv extension-ppm-stop/drawn.tsv extension-ppm-stop/runs.tsv && git add extension-ppm-stop/draw.log extension-ppm-stop/postfreeze.sha256
    git commit -m "PREREG-extension-ppm-stop: post-tag eligibility, draw and manifest (amendment)" && git push origin "$G"
    ```
15. RAWs (dax). Manual: `pxd get` the drawn RAWs of `runs.tsv` (`--dry-run` first) and copy each to the `raw` path
    `runs.tsv` names. Then the controls and the RAW hashes (dax), and their amendment (laptop):
    ```
    mkdir -p $P/raw/PXD000865 && for r in $(tail -n +2 $P/FASTag/acceptance/1.22/extension-ppm-stop/controls.tsv | cut -f1); do cp /ceph/ibmi/abi/data/PXD/PXD000865/raw/$r.raw $P/raw/PXD000865/; done
    cd $P/FASTag/acceptance/1.22 && python3 -I -B optins-common/freeze.py raws extension-ppm-stop/runs.tsv --out extension-ppm-stop/FROZEN-RAW.sha256
    ```
    ```
    cd "$L/acceptance/1.22" && scp -q dax:$P/FASTag/acceptance/1.22/extension-ppm-stop/FROZEN-RAW.sha256 extension-ppm-stop/
    git add extension-ppm-stop/FROZEN-RAW.sha256 && git commit -m "PREREG-extension-ppm-stop: RAW hashes (amendment)" && git push origin "$G"
    ```
16. The run (dax), from the amended branch (it descends from the tag):
    ```
    cd $P/FASTag && git fetch -q origin && git checkout -q -f "origin/$G" && cd acceptance/1.22 && extension-ppm-stop/run.sh $I/FASTag/FASTag extension-ppm-stop/runs.tsv $P/run-1 8
    ```
    STATUS: `dotnet: all 187 files in FROZEN.sha256`, `post-tag step reproduced`, `freeze verified`, ...,
    `PREREG_DONE`; `result.json` and the RESULT go to the owner.

## 9. Reviews

No review of this draft yet. The shared harness (`optins-common/`) carries the r2/r3/r3b fixes of
PREREG-extension-da-stop §9. **r1b (2026-12-16), after an adversarial verification of r1:** §8 holds exact commands
(tested, §10) with `git add -f` for the TSVs and `freeze.py --out` (atomic); C2's runs named as the dry run ran them
(B01-B04; r1 named B01, B09, B17, B25, the da-stop dry run's 0247 runs); test 25 (d) covers the ambiguity rule at
ppm; `-params_out` listed among the outputs that differ by the new option. **r1c (2026-12-16):** the shared
`exclusions.py` and `common.sd_stem` changes of PREREG-extension-da-stop §9 r3c (the pool consequence: §3, §11 Q7);
§8 says that `P` must match `controls.tsv`. **r1d (2026-12-16):** the shared tool's r3d changes (PRIDE file records
as selection records, a longer `sd_stem` extension list with `selftest_sd_stem.py`, `--allow`; PREREG-extension-da-stop
§9 r3d; no exclusion changes); §3's dates of PXD074288 corrected (older than R1, newer only than R2). **r1e
(2026-12-16):** the shared tool's r3e changes (each scanned file counted once, by real path; vendor and peak-list
`sd_stem` extensions; PREREG-extension-da-stop §9 r3e; the same excluded PXDs, and the six studies still pass); §3:
PXD080235 has 4 RAWs and fails the 6-60 rule, the recorded search lists were built with 4-60 RAWs, and Q7's redo
starts from a 6-60 search (S1-S4 and the reserves all have 6-60 RAWs). **r1f (2026-12-16, night):** the owner's PRIDE
rule (§3 r1f): the six studies and the rule's reserves stay eligible (seen as metadata rows only); Q3 now reads against
the rule; new Q8 (rows seen while the selection script was written). No tool, threshold, gate or study changed.
**r1g (2026-12-18):** the option shipped in 1.25.0 (#376), not in 1.24.0 as r1f expected: §1, §4, §8's `V` and §11 Q2
name that release. No tool, threshold, gate or study changed.
**r1h (2026-12-18), freeze-ready on 1.25.0:** the owner's answers of 2026-12-17 recorded (§11: every recommendation)
and applied. §3: the pool by the committed `pride_search.py`, run once unchanged at the freeze (Q7), and the study
rule by a new committed `extension-ppm-stop/pick.py` (with `selftest_pick.py`; metadata rows only; it also writes
`planned.tsv`, `studies.tsv` and the proteome list); the text's instrument list made the script's (r1-r1g left out the
Orbitrap Fusion); PXD037803 into `fixed-exclusions.txt` (Q6: PREREG-census-mirror-check was frozen first). Eligibility,
draw and manifest after the tag (Q3 (a); the PRIDE rule as extended 2026-12-17) by a new shared
`optins-common/postfreeze.py`: it refuses to run except once, in a clean checkout of the tag whose `FROZEN.sha256`
verifies; places the fetched author files by a fixed rule; runs `eligibility.py`, `draw.py` and `runs_tsv.py`; and
writes `postfreeze.sha256`, which `run_lib.sh` checks, with a byte-for-byte rerun, before any job (modelled on
PREREG-census-mirror-check's post-tag re-draw, whose frozen path is unchanged). The two #374 verifier points:
`DOTNET_ROOT` now names the bundle's own runtime, every file of which must be in `FROZEN.sha256`
(`OPTINS_DOTNET_BUNDLED`); and the post-tag step reads no directory listing outside its hashes: its inputs are frozen
(`studies.tsv`, `planned.tsv`, `controls.tsv`) or listed in `postfreeze.sha256` (every file in the study's author
directory, checked as a set: none added, none gone). Shared changes, backward-compatible (an option whose run.sh sets
neither opt-in runs as before; PREREG-extension-da-stop and the localization draft are unchanged): `run_lib.sh`'s two
opt-ins, `freeze.py write --studies`, and `eligibility.py` records a study it cannot read as one ineligible row instead
of stopping with a traceback (§3 always said such a study is replaced by the next reserve). §4 names the installed
release by its hashes; §7; §8 rewritten as the ordered freeze checklist. No threshold, gate, arm or measure changed.

## 10. Development dry run (2026-12-16, dax, development data only)

Binary: the branch build (`prereg/optins-freeze-ready-ext`, FASTag 1.23.2 + `-extension_ppm_stop`, built on dax
against the OpenMS develop build of 2026-12-08; the release uses that of 2026-12-14) with the 1.23.2 release's
species index, digest models and .NET; every arm, off and on, ran on this one binary. Runs drawn by `draw.py` from development candidates
(`output/w1216-prereg-extension/dry-run-b/`): PXD000561 (4 of the 8 #151 Pandey dev runs; Tabb truth), PXD000865
FTMS label-free (4 of 667; Tabb truth), PXD066863 (4 of 6 mirrored runs; used up by the SILAC held-out test; truth:
the authors' MaxQuant `msms.txt`, PSM FDR 0.01, the held-out format); C2 as §3. 176 jobs, `PREREG_DONE`, scorer verdict
PASS (development data: no evidential value). Eligibility tool on PXD066863's `msms.txt`: 32 of 32 runs eligible
(3,312-8,074 truth scans, 100 % FTMS); with the ion-trap rule (`--analyzer ITMS --fragmentation CID`) 0 of 32, as
it should be. The `msms` reader needed one fix (a UTF-8 byte-order mark at the start of MaxQuant's tables).

**Default identity (Mac, branch build vs a build of main df4d7b47, after 1.23.2):** 26 cases on four test inputs
(Ecoli_MS2_small, profile_ms2_small, wwa_dda_like, census_edge): the default, `-extension 6` (with and without
`-uniform_tolerance`), `-extension 3 -extension_da_stop`, the characterize reports, the shortlist recipe at the
per-analyser and a ppm tolerance, `-out_spectra`: 107 output files, 0 different. `-write_ini` and `--helphelp`
differ only by the new option, and so does the `-params_out` file (checked again 2026-12-16 on Ecoli_MS2_small: one
added `extension_ppm_stop` item). Full ctest (152
tests, -j6): all passed; again after r1b (test 25 (d) added; with the ambiguity branch switched off at ppm it fails).

**Rerun after r1b** (`OPTINS_DRY_RUN=1`, 14:09): `result.json` byte-identical to the dry run above; again after r1c
(the shared `common.py` changed; 15:39-15:42): byte-identical; again after r1d (`SPECTRA_EXT`; 16:59-17:02): byte-identical.
Not rerun after r1e (no new dax runs: its `/scratch` is 98 % full), although `common.py`'s hash changed: this draft
has no mzid truth (dev: Tabb and `msms.txt`; held-out: MaxQuant only), so `SPECTRA_EXT` cannot change `result.json`,
and `exclusions.py` takes no part in a run.

**Freeze-checklist test (r1b, same day):** every command block of §8, extracted from this file and run unchanged on a
scratch clone, with the stand-ins of PREREG-extension-da-stop §10 and the branch build as `I` (no release ships the flag
yet, so the install line was skipped; `I` was a symbolic link to the dry run's development bundle, so step 4's block was
not run as written, and `controls.tsv` was rewritten to the scratch `P`). Results: step 3 (exclusions) as in §3; step 5:
all 12 runs eligible (3,576-7,069 truth scans per run), all drawn, and `runs.tsv`'s held-out rows equal the dry run's
manifest; step 6 (dry run on `I`): `result.json` byte-identical; step 7: the first write hashed only 2 bundle files,
because the development bundle links its share directories and `freeze.py` skipped links; `freeze.py` now follows them
(same day) and the command wrote 346 hashes; after commit, tag and `git checkout -f` on dax `freeze.py check` printed
`OK`; step 8: 16 RAW hashes, and the frozen run ended `freeze verified`, `PREREG_DONE`, with a `result.json`
byte-identical to the dry run's (14:27-14:31).

**r1h (2026-12-18, laptop; no node run).** `optins-common/selftest_postfreeze.py`: ok 34 checks (synthetic data in a
temporary git repository: the refusals of `write`, placement, eligibility, draw, manifest and `postfreeze.sha256`,
`check` and its five failure cases, `run_lib.sh`'s guard and .NET listing, the unchanged default path, the dry-run
branch, exit 3); `extension-ppm-stop/selftest_pick.py`: ok 11 checks; `selftest_sd_stem.py`: ok 762 checks
(unchanged). Each new guard was switched off once in a scratch copy, and the selftest then failed (eleven guards, one
at a time). The development dry run with the release binary and the r1h scripts is §8 step 7; its result is added here
at the freeze. The r1b freeze-checklist test above ran r1g's order (eligibility before the tag); r1h's order is
checked by the selftests and by steps 7-11.

## 11. Owner questions (answered by the owner on 2026-12-17: every recommendation)

- **Q1. Primary measure: best tag @1 at `-extension 6`, although no extension agrees slightly more often (dev 83.1 vs
  81.6 %)?** The option's purpose is longer correct tags for database search (4 vs 3 residues), not beating
  `-extension 0`. **Recommended: keep P1 as is; e0 vs e6on reported.**
  **Decided 2026-12-17: keep P1; e0 vs e6on reported (§5.4).**
- **Q2. Binary: the flag shipped, opt-in, in 1.25.0 (#376, 2026-12-18).** **Recommended: freeze this draft on 1.25.0;
  PREREG-extension-da-stop may use the same release.**
  **Decided 2026-12-17: freeze on 1.25.0** (the newest release binary; the owner's order of 2026-12-18 repeats it).
  PREREG-extension-da-stop and this draft are frozen separately and run in one node session (§8, after the tag).
- **Q3. Read the candidates' author tables for eligibility before the freeze?** Same as PREREG-extension-da-stop Q1.
  **Recommended: yes, only through `eligibility.py`.** **Since 2026-12-16:** under the owner's PRIDE rule, reading
  author result or search files before the freeze spends the candidates. As in PREREG-extension-da-stop Q1: (a) move
  §8 step 5 after the tag, as part of the frozen protocol, or (b) an owner exception for the committed
  `eligibility.py`. **Recommended: (a).** No author file of this pool has been read.
  **Decided 2026-12-17: (a).** The owner also extended the PRIDE rule: a committed script's read of an author's
  result file before the freeze spends the PXD too, so every such read (eligibility, draw, sizing) moves after the
  tag, its outputs hashed and checked by the runner. Applied: author files, eligibility, draw and `runs.tsv` after the
  tag by `postfreeze.py`, hashed in `postfreeze.sha256`, INVALID unless reproduced (§3, §4, §8 steps 12-16). This
  draft sizes from PRIDE file sizes only (§7).
- **Q4. S1 and S3 will probably fail (dry run).** **Recommended: keep them; the option stays opt-in either way; a
  default change would need the shortlist recipe and Characterize carved out, which is the owner's call later.**
  **Decided 2026-12-17: keep S1 and S3.**
- **Q5. Pool thinness:** r1b's list counted 25 of the first 26 candidates as used by other selections (alkylation,
  SILAC, PSM v2); r1c's list, which no longer counts pools, draw orders, PRIDE records and exclusion lists as use,
  excludes 6 of them, one by this draft's fixed list (Q7). (These lists allowed 4-60 RAWs; with §3's 6-60, 23 of the
  first 24, of which r1c's list excludes 5; §3 r1e.) **Recommended: accept the four studies of §3 (or the rule's
  result after Q7); if eligibility removes two, widen the pool rule to mzIdentML studies by amendment before the
  freeze.**
  **Decided 2026-12-17: accept; widen to mzIdentML by amendment only if eligibility removes two.** Applied: eligibility
  now runs after the tag (Q3), so such a widening is a dated amendment after the tag and before any RAW is fetched;
  `draw.log` names every study eligibility removed, and `postfreeze.py write` exits 3 below three studies.
- **Q6. Overlap with other selections in flight:** the six studies occur in PRIDE listings of the PSM-v2 selection (a
  selection record, not a use). **Recommended: the first preregistration frozen keeps a shared study; the other
  replaces it by its next reserve before its own freeze, through a line in its `fixed-exclusions.txt` (run lists of
  the 1.22 preregistrations are selection records, so the scan alone does not catch them).**
  **Decided 2026-12-17: as recommended.** Applied: PREREG-census-mirror-check, frozen 2026-12-18, keeps PXD037803
  (now in `fixed-exclusions.txt`; its other project, PXD000865, was there already); §8 step 3 adds the studies of any
  1.22 preregistration frozen before this one; a later one replaces this draft's studies through its own fixed list.
- **Q7. Redo the pool with the r1c exclusion list?** (§3, r1c.) The studies were picked newest first from a pool
  that r1b's over-broad list had thinned (25 of the first 26 candidates "used"; 19 of those 25 pass now; with §3's
  6-60 RAWs, 23 of 24 and 18 of those 23). The rule is fixed, so the pool should be the one the frozen list gives.
  **Recommended: before the freeze, rerun the committed `extension-ppm-stop/pride_search.py` (6-60 RAWs, as §3; the
  recorded lists came from a 4-60 copy, §3 r1e; PRIDE metadata only) with the r1c `exclusions.tsv` and apply the §3
  rule as written; on the recorded lists that keeps S1-S4 and makes the reserves PXD074919, then PXD074273.** The
  alternative, keeping the six as selected, departs from the written rule and needs a dated note.
  **Decided 2026-12-17: before the freeze, rerun the committed `pride_search.py` unchanged, once (6-60 RAWs, PRIDE
  metadata only), with the `exclusions.tsv` of the r1c tool, and apply §3's rule as written.** Applied: §8 steps 3-5
  (the scan, the one run, `pick.py`); the reserves above are the check, not an input.
- **Q8 (r1f). Do metadata rows seen while the selection script was written spend a PXD?** The owner's rule of
  2026-12-16 keeps a PXD eligible when only the fields a frozen selection rule reads were read, and spends it when an
  agent reads its text to develop a rule. This pool's projects were seen as rows of `pride_search.py`'s output (title,
  date, organism, instruments, RAW count and size, MaxQuant file names) before the script was final; no description,
  protocol or author file was read (§3 r1f). Options: (a) eligible: the rows hold only fields the rule reads, and Q7
  reruns the committed script unchanged before the freeze; (b) spent: every PXD in the recorded lists
  (`pride-candidates-4pages.tsv`, `-15pages.tsv`) is excluded, and the pool comes from a later run of the frozen script.
  **Recommended: (a).** The same answer decides PREREG-extension-da-stop Q8's 117 screening rows of 2026-12-08.
  **Decided 2026-12-17: (a), the PXDs stay eligible.**
