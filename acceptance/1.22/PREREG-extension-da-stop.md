# PREREG: `-extension_da_stop` on fresh ion-trap data (held-out test of a 1.21 opt-in)

Status: **WITHDRAWN: option removed** (owner decision 2026-12-24: `-extension_da_stop` is removed in 1.29.0 without this
test; `data/cli/removed-options.tsv`, CHANGELOG "Removed"). Never frozen, never run on held-out data; kept as the
record. `extension-da-stop/run.sh` refuses to start. Earlier status follows.

Earlier status: **DRAFT r3f, not frozen and not freeze-ready: under the owner's PRIDE rule of 2026-12-16 (§11 Q6, decided)
the six candidates of §3 are spent, so the pool must be drawn again (§3 r3f, §11 Q8)** (2026-12-16; r2 2026-12-08,
review §9; dev dry run and freeze-checklist test §10; r3c the same day: selection records, mzid binding, `P`; r3d:
PRIDE file listings, more `sd_stem` extensions, owner exceptions; r3e: each scanned file counted once, vendor and
peak-list `sd_stem` extensions; r3f: the owner's PRIDE rule; §9). No RAW of a held-out project has been fetched and
no FASTag run of a held-out project exists. Author result files were read once: on 2026-12-08 the research for draft
r1 downloaded and read S2's and S3's `msms.txt` and one S4 mzid (§3 r3f). r2-r3e said that no held-out file of any
kind had been fetched or opened; that was wrong. Frozen when the tag
`prereg/extension-da-stop-1` names a commit that holds this file, `extension-da-stop/` (run.sh, score.py, `runs.tsv`,
`fixed-exclusions.txt`, `planned.tsv`, `controls.tsv`, `exclusions.tsv`, `exclusions-mirror.tsv`,
`exclusions-report.tsv`, `studies.tsv`, `eligibility.tsv`, `drawn.tsv`, `FROZEN.sha256`; `*.tsv` is gitignored, so each
is added with `git add -f`) and `optins-common/` (§8). RAWs are fetched only after the freeze. Scored once. Later
changes are dated amendments; an amendment after any held-out output was opened says so.

Owner decisions: 2026-12-05 (Q23) and 2026-12-08: each 1.21 opt-in gets a preregistered held-out test; this one
decides keep or remove only (a later default change needs its own preregistration, Species and shortlist
included). 2026-12-09: no removal deadlines; an option may be added or removed at any time. A removal is a row in
`data/cli/removed-options.tsv` in the next minor release.

## 1. The option and the claim

- **Option (shipped, unchanged).** `-extension_da_stop` (flag since 1.21; `src/FASTagOptions.cpp`, `extendPath()` in
  `src/FASTagger.cpp`). With `-extension > 0`, on MS2 tagged at a Da tolerance (ion trap under the default
  per-analyser tolerance, 0.5 Da), extension stops at a step where more than one residue mass fits among the graph's
  retained edges (the graph keeps the nearest peak per residue), or whose peak has no complementary ion. The stopped
  walk is a prefix of the greedy one; ppm MS2 are never touched (the rule is gated by the MS2's tolerance unit).
  The same rule at ppm is a separate opt-in since the 2026-12-16 branch, `-extension_ppm_stop`, with its own
  preregistration (PREREG-extension-ppm-stop.md); it does not act on Da MS2 (checked by ctest and test 25 of
  `fastag_test`), so it does not touch this test.
- **Claim under test (keep/remove).** On public ion-trap CID data that FASTag's development never saw, at the
  default tolerance and `-extension 6`, the flag raises the share of author-identified spectra whose best tag agrees
  with the authors' peptide by a large margin (G1, G3), keeps chance agreement low (G2), is not worse at the app
  presets' `-extension 2` and `3` (G4), and is a no-op where it claims to be one (I1, I2).
- **Not claimed.** That the flag should be the default; behaviour at a Da tolerance on high-resolution MS2 (reported
  only, §5.4). Species and the shortlist recipe are **default conditions** (§5.3): they decide only whether a later
  default change may be proposed (owner's call). Known risk, now measured on development data (§10): the species
  index needs k = 7 = 3 + 2 × 2, so a stop at `-extension 2` empties the Species report (1.20.0 GUI gate
  `cli.w4.species`: 25 → 0 species rows; dry run: no right call with the flag in 11 runs).

## 2. Development evidence (why these thresholds)

#151 / PR #243 (rule chosen on 12 CPTAC + 8 Pandey dev runs, `output/ext151/`), opt-in by PR #246 (1.20.0), flag in
1.21. Validation with `-extension 6 -max_tags 25` (`output/ext151/RESULT-151.md`, `score151.py`; truth: D. Tabb's
MSFragger 4.4.1 re-search, target q ≤ 0.01):

| set | runs | best tag @1 off → on | any of 5 | chance @1 | best length |
|---|---|---|---|---|---|
| CPTAC PXD001945 (ITMS) | 143 | 5.2 → 52.8 % | 9.6 → 80.9 % | 0.01 → 0.64 % | 8.4 → 3.5 |
| Kuster PXD000865 0247 (ITMS) | 25 | 3.8 → 46.5 % | 7.2 → 75.9 % | 0.01 → 0.84 % | 8.7 → 3.5 |
| Pandey PXD000561 (FTMS, ppm) | 221 | 63.1 % both, byte-identical | | | |

Tagged truth scans rose 84.9 → 87.7 % on CPTAC: the stop can give a scan an E-value-passing tag where greedy
extension gave none, so "the longest tag per spectrum never grows" is not an invariant (reported, §5.4). No
extension scored 55.1 % on the CPTAC dev runs, ~4 pp above the stop (reported). The "Pandey 65.5 → 81.6 %" of #151
is the ppm variant, tested by PREREG-extension-ppm-stop, not here.

**Dev dry run with author truth (2026-12-16, §10; 1.23.2; 11 runs of 3 development studies, two of them with the
authors' own mzIdentML):** G1 +42.6 pp pooled (study-stratified bootstrap 2.5-97.5 %: +41.4 to +43.9 pp), per study
+37.4 to +45.6 pp; chance @1 0.70 %; any of 5 +65.7 pp; G4 at `-extension 2` +33.6 pp and at `-extension 3` +38.1
pp (both in every study). Author truth (IDPicker/MyriMatch mzid for CPTAC, the authors' mzid + MGF for PXD060978)
gives the same picture as the MSFragger re-search.

**Power.** The dev effects (+42.6 to +47.6 pp) are about twice G1's pooled margin and four times its per-study margin;
the per-run values of the dry run spread 36 to 50 pp, and the bootstrap half-width at 11 runs is ~1.2 pp. At 6-8 runs
per study and ≥ 300 truth scans per run, noise cannot decide G1-G3; what can is a real difference between ion-trap
studies (instrument, acquisition, search), which is the question.

## 3. Held-out data (public; selection fixed before the freeze)

**Exclusions** (never eligible; `optins-common/exclusions.py`, run at the freeze, its output `exclusions.tsv`
hashed): a PXD is excluded when (1) it is in `extension-da-stop/fixed-exclusions.txt` (the development and
validation sets of this option, PXD001945, PXD000561, PXD000865; the lowres preregistration's PXDs PXD077995,
PXD067416, PXD060978, PXD041787, PXD078555, PXD001819, PXD003531; PXD010783 and PXD060724; PREREG-extension-ppm-stop's
studies, reserves and dev study PXD066863, so the two pools are disjoint); (2) it occurs in a FASTag
**run record**: any text file under the repository checkout, `output/` or `work/` (all of `work/`, other worktrees
and clones included, as the §8 step 2 command scans it; r3's text left out `work/FASTag` and `work/openms-upstream`;
scanning more can only shrink the pool) that is not a selection record; or (3) the group mirror holds at
least one RAW file of it. Each file counts once, by its real path (r3e): the command's roots overlap when the checkout
is a worktree under `work/`, and r3c-r3d counted such a checkout's files twice (counts only; no PXD changes).
Run records are what a use leaves: run manifests and run lists, run and staging logs, FASTag outputs and result
tables, dry-run outputs, RESULT and LOG files. Selection records name a PXD that was screened, proposed or ranked
(the globs in `exclusions.py`, plus PRIDE metadata by content): preregistration drafts, the opt-ins' run lists,
fixed and allow lists, eligibility and draw records, reserve lists, the drafts' review logs, draw orders, candidate
lists and pools, files named `*prescreen*`, `*candidates*` or under a `listing/` directory, PRIDE metadata in `.json`
files wherever they lie (recognised by content: a PRIDE project record, a PRIDE file record, or a list of either, i.e.
project descriptions, keyword search listings and a project's file listing such as PSM-v2's `fcache/<PXD>.files.json`;
r3d added the file records), exclusion lists (ours and other harnesses'), mirror listings, BACKLOG.md, HANDOFF.md and
their dated copies, and the localization preregistration's author-table sizing; in the preregistration agents' trees
of a work wave only their report, selection, sizing, review, PRIDE-listing, exclusion and mirror files, so a PXD of a
development dry run there counts as used. A file that is neither still counts as a run record (conservative): a
screen's output under another name, such as PSM-v2's A5-L `stage1.tsv` (a metadata-only screen), is a run record for
the tool. Author tables fetched for eligibility (no RAW) do not count for the tool, which reads file contents, not
who read what (under the owner's rule of 2026-12-16 reading them before the freeze spends the PXD: §11 Q1). The only
way past rules (2) and (3) is an owner exception, a `PXD  # reason` line in a file given to `--allow` (r3d; hashed at
the freeze); this draft has none.
**Owner rule of 2026-12-16 (r3f; §11 Q6, decided):** "Reading the fields a frozen selection rule reads (description,
organism part, instrument, file list) keeps a PXD eligible; reading result or search files, or browsing a project by
hand (an agent reading its text to develop a rule counts), spends it." The tool's PRIDE-metadata rule (PRIDE project
and file records, keyword and file listings are selection records; r3c, r3d) agrees with it and stays. The tool
cannot see who read a project by hand or opened its author files; such reads go into `fixed-exclusions.txt`, with the
date and what was read (r3f adds those of 2026-12-08, below).
**Scan of 2026-12-16, 16:18 CET (r3c, the §8 step 2 command):** 3,638 PXDs excluded (19 fixed, 3,577 in run records, 600
with RAWs in the mirror). S1-S4, R1 and R2 are in no run record and have no RAW in the mirror. **What r3c changed:**
r3b's globs missed most selection records of other work, so its scan (14:08) counted 18,498 PXDs as run records (18,504
excluded). Draw orders (`*draw_order*`), pools (`pool.tsv`), PRIDE project records (e.g. the alkylation draw's
`inputs/records/PXD*.json`), other harnesses' exclusion lists (`exclude-psmv2.tsv`, `exclude-qcval.tsv`),
`HANDOFF.before-1216.md` and the localization's own sizing files are selection records now; 14,866 PXDs leave the list,
10,955 of them held (as run records in r3b) only by other harnesses' exclusion lists. No PXD enters it, and none of the
leaving PXDs has a manifest, run list, log or output in the scanned trees (each was held only by the reclassified
files). For this draft:
**R1 PXD059520 is no longer excluded** (its only other record was the PSM-v2 work's PRIDE keyword listing
`work/scratch/wave-1216/psm-v2/a5l-search/kw/longitudinal.json`, metadata only; §11 Q6); S1-S4 and R2 pass as before.
The 14:08 scan excluded R1; the first scan (10:31) predated that listing. (R1 is spent all the same, by the reading of
2026-12-08 below; r3f.)
**Scan of 2026-12-16, 16:48 CET (r3d tool, same trees and a fresh mirror dump with the same 600 PXDs):** the same 3,638
PXDs as the r3c tool on the same trees and as the 16:18 scan. r3d reclassifies 198 PRIDE file listings (83 in PSM-v2's
`a5l-search/fcache/`, 51 in `fcache-sens-performance/`, 63 in `psm-v2/fl/`, 1 in a DirecTag provenance folder) naming
197 PXDs, but every one of them is still in another run record: 69 (among them the ppm draft's first-search candidate
PXD064520) only in the three A5-L `stage1.tsv` screens, the other 128 also in PSM-v2's manifests, plans or score tables
or other run records. S1-S4, R1 and R2 pass.

**Studies** (PRIDE v3, ion-trap CID MS2 stated in the protocol, author PSM tables mapping to RAW scans; found
2026-12-08, none in a run record):

| study | PXD | instrument, organism | truth (author) | RAWs | runs planned | genus taxid |
|---|---|---|---|---|---|---|
| S1 | PXD071827 | LTQ Orbitrap Velos, CID 0.5 Da; human (teratoma) | MaxQuant `msms.txt` | 39 × ~1.25 GB | 8 | 9605 |
| S2 | PXD059094 | Velos CID; *P. falciparum* in human RBC | MaxQuant `msms.txt` | 6 × ~0.27 GB | 6 | 5820 (9605 counted wrong) |
| S3 | PXD068462 | Velos; *Borrelia burgdorferi* | MaxQuant `msms.txt` (4,712 PSMs) | 10 × ~0.3 GB | 8 | 64895, 138 |
| S4 | PXD054592 | Orbitrap Elite, 0.5 Da; mouse lung | Scaffold-exported Mascot mzid + MGF | 24 × ~0.9 GB | 8 | 10088 |
| R1, R2 | PXD059520, then PXD060631 | Velos CID; rat retina / *Fagus* | mzid + MGF / `msms.txt` | | 8 each, reserves in this order | |

**r3f: the six candidates are spent** (owner rule of 2026-12-16, above). The session record of the research
subagent that prepared draft r1 (2026-12-08, 04:45-04:50 CET; the project's Claude session store) shows that it:
- printed, for 19 PRIDE projects, the sentences of the sample and data processing protocols that name CID, ion trap,
  HCD, tolerances or FDR, with title, organism and instrument, and picked S1-S4, R1 and R2 from them. That is reading
  a project's text by hand to select it; it spends all six and the 13 others it printed (PXD056779, PXD056329,
  PXD044648, PXD061858, PXD067392, PXD058617, PXD030623, PXD050875, PXD053326, PXD075406, PXD073136, PXD055838,
  PXD049472);
- downloaded and read author result files: S3 PXD068462 `msms.txt` and S2 PXD059094 `msms.txt` (PSMs per RAW file,
  fragmentation and analyser, reverse hits; the table's "4,712 PSMs") and S4 PXD054592
  `20160429_RL_MR_120min_LC01__FR1_PBS1_LC01_.mzid.gz` (PSM count, the first results). That alone spends S2-S4;
- fetched the PRIDE keyword search pages and the file listings of 13 projects (metadata; eligible under the rule).

No RAW of these projects was fetched and no FASTag run touched them. §2's thresholds come from development data
(#151); the files gave the table's PSM count and format checks for the readers. r3f lists the 19 projects in
`fixed-exclusions.txt` ("read by hand 2026-12-08"), so §8 step 2 reports all six candidates as excluded, step 4 has
no study left and stops (fewer than 3 usable studies). Still valid: the harness, the exclusion, eligibility, draw and freeze tools, the gates, thresholds and
controls, and the development dry run (§10). Not valid: the study table above, the study rows of `planned.tsv` and the
`--candidates` list of §8 step 2. Before a freeze a new pool is drawn by a rule that is written and committed first,
then run unchanged on PRIDE metadata only, with §3's exclusions; nobody reads a candidate's description, protocols or
files by hand (§11 Q8).

**Eligibility, on the author files only, at the freeze** (`optins-common/eligibility.py --analyzer ITMS
--fragmentation CID`, output `eligibility.tsv`, hashed; result tables, `parameters.txt`/`mqpar.xml` and MGFs may be
fetched, no RAW): (a) MaxQuant: ≥ 90 % of the run's PSMs have "Mass analyzer" = ITMS and "Fragmentation" = CID;
mzid studies: not decidable from the files, decided after the fetch by the scorer's analyzer rule (§5); (b) ≥ 300
truth scans after the frozen reader's filters; (c) MaxQuant PSM FDR ≤ 0.01 (`parameters.txt` "PSM FDR" or `mqpar.xml`
`psmFdr`); mzid: rank-1 items with `passThreshold`, the authors' threshold; (d) every passing PSM maps to a RAW scan
through the frozen reader (`msms.txt` "Scan number"; mzid `spectrumID` `scan=`, or `index=` through the run's MGF, or
the title), else the run is ineligible. A study whose files the readers cannot read is replaced by the next reserve.

**Draw** (`optins-common/draw.py` with `planned.tsv` (S1 8, S2 6, S3 8, S4 8; R1, R2 reserves of 8 in that order),
output `drawn.tsv`, hashed; `optins-common/runs_tsv.py` then writes `runs.tsv` from `studies.tsv`, `drawn.tsv` and
`controls.tsv`): per study, the eligible runs sorted by run name as
UTF-8 bytes; `n = min(planned, N)`; `n < 3`: the study is not usable and the next reserve takes its place; positions
round(k·(N−1)/(n−1)), k = 0..n−1, halves rounded up, computed in integers as (2k(N−1) + (n−1)) div (2(n−1)) (n = 1:
position 0), distinct by construction. An unreadable RAW is replaced by the next eligible run after it in name order
that is not drawn (wrapping; `draw.py --replace`), recorded in the RESULT. Fewer than 3 usable studies: not
decidable, reported to the owner before any RAW is fetched.

**Controls (development data, fixed in `extension-da-stop/controls.tsv`).** C1: the first four PXD000865 FTMS
label-free runs by name in `psms-2026-12-08/FTMS-labelfree` outside the 00644 and 0247 series, never run with the flag
(Tabb truth, read from the mirror; the RAWs are copied from the mirror in §8 step 7): 00576_A01_P004283_B0A_A00_R1,
00576_A02_P004283_B0I_A00_R1, 00576_A03_P004284_B00E_A00_R1, 00576_A04_P004285_B0A_A00_R1. Every MS2 of a C1 run must
be FTMS (`-qc_out` of p6off) before its identity check is read; otherwise INVALID.

## 4. Pipeline (`extension-da-stop/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The newest FASTag linux-x64 release at the freeze (1.23.2 on 2026-12-16; the flag's code is that of
  1.21), installed read-only under `/ceph/ibmi/abi/oliver/opt/fastag-<ver>`; every file of the bundle (binary,
  libraries, species index, taxonomy, digest models) in `FROZEN.sha256`. Same binary for every arm.
- **Arms** (each run, its own directory `<arm>/<role>__<run>`; `-threads 16 -no_progress`; nothing else set):

| arm | options |
|---|---|
| e6off / e6on | `-extension 6 -max_tags 25` (+ `-census_out`, `-qc_out`: the join check and the analyzer rule; neither changes the tags) / + `-extension_da_stop` |
| e3off / e3on, e2off / e2on | `-extension 3` / `2` `-max_tags 25` / + flag |
| e0 / e0on | `-max_tags 25` (no extension) / + flag |
| spoff / spon | `-preset species -species_out species.tsv` / + flag |
| sloff / slon | `-preset db_reduction -recon_fasta <proteome> -shortlist_out shortlist.tsv` / + flag |
| C1: p6off / p6on | `-extension 6 -max_tags 25` at the default (ppm) (+ `-census_out`, `-qc_out`) / + flag |
| C1: d6off / d6on | `-uniform_tolerance -fragment_tolerance 0.02 -fragment_tolerance_unit Da -extension 6 -max_tags 25` / + flag (reported only) |

- **Proteomes:** UniProt reference proteomes (human UP000005640, mouse UP000000589, *P. falciparum* 3D7 UP000001450
  + human, *B. burgdorferi* UP000001807), fetched before the freeze, hashed.
- **Execution.** `run.sh <FASTag> runs.tsv <new dir>` from the frozen checkout: absolute paths; `sha256sum -c
  FROZEN.sha256` and `FROZEN-RAW.sha256` before the binary first runs, the manifest and binary paths compared
  literally with FROZEN.sha256's; without FROZEN.sha256 the run is INVALID unless `OPTINS_DRY_RUN=1` marks a
  development dry run; a preflight (every RAW and FASTA present) before any job; any FASTag exit other than 0,
  launcher error or scorer error is STATUS `INVALID` (rerun from scratch, not a gate result); `PREREG_DONE` only
  after `result.json`.

## 5. Measures and gates (`extension-da-stop/score.py`, `optins-common/common.py`)

**Analyzer rule (before any agreement, outcome-blind).** A held-out run with < 90 % ion-trap MS2 by `-qc_out`
(`count_ms2_ITMS` over all `count_ms2_*` of e6off) is dropped and recorded, never replaced. Every study keeps ≥ 3
scored runs and ≥ 3 studies remain, else INVALID.

**Truth.** `msms.txt`: rows whose "Raw file" equals the run, `Reverse` ≠ `+` (the table holds only PSMs at the
search's PSM FDR, checked in §3c; a UTF-8 byte-order mark is dropped); mzid: rank-1 items with
`passThreshold="true"`, no decoy evidence. A scan whose PSMs name two different peptides is dropped. Peptide letters
only, I = L. **Join (INVALID otherwise):** ≥ 300 truth scans per run, ≥ 95 % of them MS2 of the run (e6off census).
**Unit** (as `output/ext151/score151.py`): every truth scan; its first 25 tag rows in file order (E-value order).
Best @1 = the first row's tag occurs in the peptide in either direction; any of 5 likewise; chance @1 = the first
tag against the peptide of the scan half the run's sorted truth list away. A truth scan without rows counts as a
miss. Pooled = summed over runs. Bootstrap: runs resampled within each study, 2,000, seed 20261208.

### 5.1 Keep/remove gates (all must hold)

| gate | measure | threshold | dev value (r2 / dry run) |
|---|---|---|---|
| G1 primary | best @1, e6on − e6off | pooled ≥ +20 pp, bootstrap 2.5 % ≥ +10 pp, every study ≥ +10 pp | +47.6 / +42.7 pp; +42.6 pp (37.4-45.6 per study) |
| G2 chance | chance @1 of e6on | pooled ≤ 2 % ("stays low", not "does not rise") | 0.64 / 0.84 %; 0.70 % |
| G3 any of 5 | any of 5, e6on − e6off | pooled ≥ +20 pp | +71 / +69 pp; +65.7 pp |
| G4 presets | best @1, e2on − e2off and e3on − e3off | pooled ≥ −1 pp and every study ≥ −3 pp, each | +33.6 / +38.1 pp |

### 5.2 Integrity (all must hold; a failure fails the option)

- I1: e0 and e0on `tags.tsv` byte-identical on every run (no extension, no effect); each with tag rows.
- I2: C1 p6off and p6on byte-identical (ppm MS2 untouched); each with tag rows.

### 5.3 Default conditions (no keep/remove verdict)

- D1 Species: a call = the first row of `species.tsv` (FASTag orders the rows by observed tags) with `qvalue` ≤ 0.01;
  right when its `taxid` is in the study's genus-level list. Holds when spon has ≥ as many right calls as spoff, no
  more wrong calls, and right calls in ≥ half the runs.
- D2 Shortlist: author protein groups (the `Proteins` of a PSM) with ≥ 2 PSMs that hold a proteome accession;
  recalled when a member is a kept shortlist row (`kept` = 1). Holds when ≥ 3 runs have such groups and the median
  over runs of slon − sloff ≥ −0.05. Shortlist sizes reported.
- Both hold → a default change may be proposed (a new negative flag; presets cannot set a flag). Either fails → the
  option stays opt-in; a Species/shortlist carve-out is the owner's decision. Dev dry run: both fail (D1: 0 right
  calls with the flag against 4 without; D2: median −0.10, shortlists ~65 % smaller), as the 1.20.0 gate predicted.

### 5.4 Reported without a verdict

e0 vs e6on (dry run: 50.2 vs 47.0 %, §11 Q7); best length; agreement at E ≤ 0.01; per-study tables; C1 d6on − d6off (a Da tolerance on HCD, an explicit
override outside the claim; PXD000865 is development data); per-spectrum longest tag on vs off (scans tagged in both
arms with a longer tag under the stop; scans tagged in one arm only); runs dropped by the analyzer rule.

## 6. Outcome

- **All of 5.1 and 5.2 pass:** the option stays (opt-in); its help and README say "validated by
  PREREG-extension-da-stop (acceptance/1.22/RESULT-extension-da-stop.md)"; §5.3 goes to the owner.
- **Any fails:** reported as failed; `-extension_da_stop` is removed in the next minor release (owner's OK). No
  retuning on these runs.
- **INVALID** (execution, join, analyzer floor) is rerun from scratch after the cause is fixed and recorded as an
  amendment.

## 7. Cost and staging

- **Staging** (`/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd get <PXD> --files ...`, `--dry-run` first, then `pxd stage` to
  dax `/scratch`): author tables, `parameters.txt`/`mqpar.xml`, MGFs and proteomes at the freeze (S1 `msms.txt` 1.65
  GB; S4 8 MGFs ~0.8 GB); RAWs after the freeze: ~11 GB S1, 1.6 GB S2, 2.4 GB S3, ~7 GB S4. **~25 GB** in all.
- **Node time** (dax, 6-8 lanes × 16 threads): the dry run's 148 jobs (11 runs × 12 arms + 4 × 4 controls) took 52 s
  of FASTag and ~3 min of scoring. The held-out run (~30 runs) is well under one node-hour.

## 8. Freeze checklist (in this order; nothing after step 1 without the owner's OK of step 1)

The command lines run as written (tested on a scratch copy with development stand-ins on 2026-12-16, §10). Two
steps are manual and say so: fetching the author files and RAWs (file names differ per study) and writing
`studies.tsv`. `*.tsv` is gitignored, so every TSV is added with `git add -f`. Set these first, on the laptop and in
the dax session alike:

```
L=/path/to/the/laptop/checkout          # absolute; the branch to be frozen is checked out there
G=prereg/optins-freeze-ready-ext        # that branch, pushed
R=/Users/kohlbach/AI/OpenMS/Tools/FASTag
P=/scratch/kohlbach/prereg-extension-da-stop   # must be the directory controls.tsv names (below)
V=1.23.2                                # the release (§4, §11 Q2)
I=/ceph/ibmi/abi/oliver/opt/fastag-$V
```

`P` is not free: `extension-da-stop/controls.tsv` holds absolute paths under
`/scratch/kohlbach/prereg-extension-da-stop` (its `raw` and `proteome` columns), and the commands below put the
control RAWs and the proteomes under `$P`. Keep `P` as set, or rewrite those two columns of `controls.tsv` to the new
`P` before the freeze step (the freeze-checklist test did, §10). With any other `P`, `freeze.py write` stops at the
missing control proteome (rc 2, nothing written). This line, run in `$L/acceptance/1.22`, prints every control row
whose paths are not under `$P`, and nothing when they agree (added in r3c, after the test):
```
awk -F'\t' -v p="$P/" 'NR > 1 && (index($3, p) != 1 || index($7, p) != 1)' extension-da-stop/controls.tsv
```

1. Owner: answers to Q1 (now under the rule of 2026-12-16), Q5, Q7 and Q8 (Q6 decided 2026-12-16). Then the new pool
   of Q8, written into §3's table, `planned.tsv` and the `--candidates` list below (r3f: the six listed there are
   spent, and step 2 reports them as excluded).
2. Exclusions (laptop). A study with `excluded` = 1 in `exclusions-report.tsv` is left out of `studies.tsv` in step
   4; the draw then takes the next reserve.
   ```
   cd "$L/acceptance/1.22"
   ssh dax python3 -I -B - --dump-mirror /ceph/ibmi/abi/data/PXD/catalog.sqlite < optins-common/exclusions.py > extension-da-stop/exclusions-mirror.tsv
   python3 -I -B optins-common/exclusions.py --roots "$L" "$R/output" "$R/work" --fixed extension-da-stop/fixed-exclusions.txt --mirror extension-da-stop/exclusions-mirror.tsv --out extension-da-stop/exclusions.tsv --candidates PXD071827,PXD059094,PXD068462,PXD054592,PXD059520,PXD060631 --report extension-da-stop/exclusions-report.tsv
   git add -f extension-da-stop/exclusions.tsv extension-da-stop/exclusions-mirror.tsv extension-da-stop/exclusions-report.tsv
   git commit -m "PREREG-extension-da-stop: exclusion scan" && git push origin "$G"
   ```
3. Binary, proteomes and checkout (dax; skip the install when `$I` exists):
   ```
   mkdir -p "$I" && curl -fsSL https://github.com/okohlbacher/FASTag/releases/download/v$V/FASTag-$V-linux-x64.tar.gz | tar -xz -C "$I" && chmod -R a-w "$I"
   mkdir -p $P/proteomes && cd $P/proteomes
   U=https://ftp.uniprot.org/pub/databases/uniprot/current_release/knowledgebase/reference_proteomes
   for x in Eukaryota/UP000005640/UP000005640_9606 Eukaryota/UP000000589/UP000000589_10090 Eukaryota/UP000001450/UP000001450_36329 Bacteria/UP000001807/UP000001807_224326; do curl -fsSL $U/$x.fasta.gz | gunzip > ${x##*/}.fasta; done
   cat UP000001450_36329.fasta UP000005640_9606.fasta > UP000001450_36329+UP000005640_9606.fasta
   cd $P && git clone -q --branch "$G" https://github.com/okohlbacher/FASTag.git FASTag
   ```
4. Author files and eligibility (dax). Manual: `pxd get <PXD> --files <author files> --dry-run`, then without
   `--dry-run` (tables, `parameters.txt`/`mqpar.xml`, MGFs; never a RAW); an archive is unpacked to `$P/author/<PXD>/`.
   Manual: write `extension-da-stop/studies.tsv`, one row per study of §3 not excluded in step 2 (S1-S4, R1, R2),
   columns `study truth_kind truth runs raw taxids proteome`: `truth` the absolute path of the author table (mzid:
   `{run}` for the run, an MGF after `|`), `runs` `*` (MaxQuant) or the run names from PRIDE's file list, `raw`
   `$P/raw/<PXD>/{run}.<ext as in PRIDE's file list>`, `taxids` and `proteome` (`$P/proteomes/...`) of §3 and §4.
   ```
   cd $P/FASTag/acceptance/1.22
   python3 -I -B optins-common/eligibility.py extension-da-stop/studies.tsv extension-da-stop/eligibility.tsv --analyzer ITMS --fragmentation CID
   python3 -I -B optins-common/draw.py extension-da-stop/eligibility.tsv extension-da-stop/planned.tsv extension-da-stop/drawn.tsv
   python3 -I -B optins-common/runs_tsv.py extension-da-stop/studies.tsv extension-da-stop/drawn.tsv extension-da-stop/controls.tsv extension-da-stop/runs.tsv
   ```
   Fewer than 3 usable studies (draw.py's log): stop and report to the owner.
5. If any script changed since §10: the development dry run again with the scripts to be frozen (dax, same
   directory; the development manifest of §10):
   ```
   OPTINS_DRY_RUN=1 extension-da-stop/run.sh $I/FASTag/FASTag /scratch/kohlbach/w1216-prereg-extension/runs/a-runs.tsv $P/dry-run 6
   ```
6. Freeze (dax), commit (laptop), tag (owner), check the tagged checkout (dax):
   ```
   python3 -I -B optins-common/freeze.py write extension-da-stop extension-da-stop/runs.tsv $I/FASTag --out extension-da-stop/FROZEN.sha256 --extra extension-da-stop/fixed-exclusions.txt extension-da-stop/exclusions.tsv extension-da-stop/exclusions-mirror.tsv extension-da-stop/studies.tsv extension-da-stop/eligibility.tsv extension-da-stop/planned.tsv extension-da-stop/drawn.tsv extension-da-stop/controls.tsv
   ```
   ```
   cd "$L/acceptance/1.22"
   for f in studies.tsv eligibility.tsv drawn.tsv runs.tsv FROZEN.sha256; do scp -q dax:$P/FASTag/acceptance/1.22/extension-da-stop/$f extension-da-stop/; done
   git add -f extension-da-stop/studies.tsv extension-da-stop/eligibility.tsv extension-da-stop/drawn.tsv extension-da-stop/runs.tsv extension-da-stop/FROZEN.sha256
   git commit -m "PREREG-extension-da-stop: freeze" && git push origin "$G"
   ```
   The owner tags `prereg/extension-da-stop-1` on that commit and pushes the tag. Then on dax (prints `OK`):
   ```
   cd $P/FASTag && git fetch -q --tags origin && git checkout -q -f prereg/extension-da-stop-1 && python3 -I -B acceptance/1.22/optins-common/freeze.py check acceptance/1.22/extension-da-stop/FROZEN.sha256
   ```
7. After the tag. Manual: `pxd get` the drawn RAWs of `runs.tsv` and copy them to the `raw` paths it names. Then
   the controls, the RAW hashes (dax), their commit as a dated amendment (laptop) and the run (dax):
   ```
   mkdir -p $P/raw/PXD000865 && for r in $(tail -n +2 $P/FASTag/acceptance/1.22/extension-da-stop/controls.tsv | cut -f1); do cp /ceph/ibmi/abi/data/PXD/PXD000865/raw/$r.raw $P/raw/PXD000865/; done
   cd $P/FASTag/acceptance/1.22
   python3 -I -B optins-common/freeze.py raws extension-da-stop/runs.tsv --out extension-da-stop/FROZEN-RAW.sha256
   ```
   ```
   cd "$L/acceptance/1.22" && scp -q dax:$P/FASTag/acceptance/1.22/extension-da-stop/FROZEN-RAW.sha256 extension-da-stop/
   git add extension-da-stop/FROZEN-RAW.sha256 && git commit -m "PREREG-extension-da-stop: RAW hashes (amendment)" && git push origin "$G"
   ```
   ```
   cd $P/FASTag/acceptance/1.22 && extension-da-stop/run.sh $I/FASTag/FASTag extension-da-stop/runs.tsv $P/run-1 8
   ```
   `STATUS` ends in `PREREG_DONE`; `result.json` and the RESULT go to the owner.

## 9. Reviews of the draft and changes

**r2 (2026-12-08).** Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-extension-da-stop/`
(codex gpt-6.2-astra, kimi). Both: revise before freezing. Verified and changed:
- **I3 "a stop never lengthens" would fail on genuine improvements** (codex; kimi disagreed): verified, the E-value
  filter runs after extension and the dev tagged share rose 84.9 → 87.7 %. I3 is now reported only.
- **`runs.tsv` was not in the commit** (kimi): `*.tsv` is gitignored; force-added.
- **Bad joins became FAIL** (both): truth bound to its run, a census-based join check, INVALID.
- **mzid reader** (both): `spectrumID` and MGF `index=` mapping, scoped to the run's SpectraData, decoy evidence
  and ambiguous rank-1 items drop the scan, unresolved references are INVALID.
- **D2 read every shortlist row, crashed on `#` comments, used one protein per PSM** (both): kept rows, protein
  groups, ≥ 3 runs, a true median. **D1 compared species taxids with the genus-level report** (both): genus taxids,
  a non-vacuity floor.
- **Vacuous identity checks** (both): non-empty outputs required. **G5 on development data and outside the claim**
  (both): reported only. **G4 "≥ 0" would fail by noise** (both): non-inferiority margins.
- **The blanket exclusion excludes the candidates themselves** (both): run records only.
- **Runner** (both): absolute paths, frozen hashes checked, launcher errors INVALID. **Dry run exercised only the
  `tabb` reader** (kimi): both production readers are now run on real author files.
- **Mechanism wording** (both): "retained edges".

Kept, with reason: G2's 2 % ceiling (the claim is now "stays low"; dev 0.64-0.84 %); author truth instead of a
uniform re-search (independent of FASTag; the gates are paired on/off).

**r3 (2026-12-16): the findings left open after r2, and what the dev dry run found.**
- **Analyzer criterion from MGF decimals** (codex 9): MGF precision cannot show ion-trap MS2. Replaced by the
  outcome-blind `-qc_out` rule after the fetch (§5): a run below 90 % ITMS is dropped and recorded.
- **C1 "checked FTMS" was not implemented** (codex 6): the scorer now reads p6off's `-qc_out`; not all FTMS is
  INVALID.
- **Draw underdetermined** (codex 9): `draw.py` (byte order, integer rounding, reserves, wrap-around replacement,
  ≥ 3 runs per study); the scorer enforces ≥ 3 scored runs per study and ≥ 3 studies.
- **Exclusion rule not implemented, snapshot rule not implementable on a live tree** (kimi 11): `exclusions.py`
  with an explicit selection-record list instead of a date snapshot; a PXD in an unlisted file is excluded
  (conservative).
- **FROZEN.sha256 had no tool; species index not hashed** (codex 10): `freeze.py` hashes the whole bundle, the
  scripts, truth files, MGFs and proteomes; RAWs in `FROZEN-RAW.sha256`, checked by the runner too.
- **Power from aggregate numbers only** (codex 7): the dry run gives per-run values and a bootstrap width (§2, §10).
  Codex 7's other point is **not resolved** and goes to the owner (§11 Q7): G1 and G3 compare the flag with greedy
  extension only, so they pass if the flag merely brings back three-residue seeds (dry run: e0 50.2 % against e6on
  47.0 %, best length at e6on 3.37).
- **The rehearsal could not pass the manifest check** (codex 9: one study, four runs): the dry run uses three
  development studies.
- **Found by the dry run, fixed:** MaxQuant's `msms.txt` starts with a UTF-8 byte-order mark (every MaxQuant study
  would have been INVALID: "no column Raw file"); `python3 -I` wrote `__pycache__` into `optins-common/`, which the
  runner's input hashing would have read as a directory on a second run (INVALID); a missing FASTA failed 22 jobs
  after the rest had run (now a preflight before any job); D2 re-read the shortlist once per protein group (minutes).

**r3b (2026-12-16): fixes after an adversarial verification of r3** (no threshold, gate or study changed):
- **The freeze command did not run as written** (relative paths; `freeze.py` did not make `--extra` absolute, and the
  shell redirect left a partial FROZEN.sha256 on failure): `freeze.py --out` now writes through a temporary file and
  a rename after every hash is computed, refuses an existing file and makes every argument absolute; §8 holds exact
  commands, tested end to end on a scratch copy (§10).
- **`exclusions.tsv`, `eligibility.tsv` and `drawn.tsv` are gitignored** (`*.tsv`): §8 adds them with `git add -f`,
  like `runs.tsv` in r2.
- **A one-file mzid was not bound to its run** (the reader checked SpectraData only when there were several): now
  every mzid must hold a SpectraData whose file stem is the run (Windows paths, as in PXD060978's export, read), or
  the run is INVALID (ineligible at §8 step 4).
- **Dry-run records in the wave's preregistration trees counted as selection records**: only report, selection,
  sizing, review, PRIDE-listing, exclusion and mirror files there are; dry runs count as use.
- **Q5 was stale**: the rescan excludes R1 (§3, §11 Q6). **Codex 7** is an owner question (Q7).
- **Shared runner** (proposals of the census-mirror and localization agents): the binary runs only after the freeze
  check; literal whole-path checks (`grep -qxF`); a run without FROZEN.sha256 is INVALID unless `OPTINS_DRY_RUN=1`
  marks a development dry run; `fold` drops bracketed annotations (`X[Name]`); `same_nonempty` documents that only
  its first (reference) argument must hold rows.
- **§10's eligibility line** covered 2 of the 4 CPTAC runs; the freeze-checklist test covers all 11 runs.

**r3c (2026-12-16): reconciliation with the two sibling drafts** (no threshold, gate or study changed):
- **Selection records counted as use.** r3b's globs missed draw orders, pools, PRIDE project records and other
  harnesses' exclusion lists, so the shared tool marked PXDs as "run record" that were only ranked or listed: the
  localization draft's PXD068672 and PXD068397 (ranks 297 and 579 of the alkylation draw order
  `output/wave-2026-12-02/alkylation-dbfree/heldout/inputs/draw_order.tsv`, never drawn) and PXD068908 (named in the
  PRIDE record `heldout3/inputs/records/PXD069112.json` of a sibling data set). None of the three is in a manifest,
  run list, run log or output of either alkylation held-out test (both trees, `heldout3/heldout_runs.tgz` and the
  dev-check archive searched; every git ref of the repository too: only candidate, pool, draw-order and exclusion
  files name them). `exclusions.py` now classifies such files as selection records (§3, its docstring); the scan of §3
  shows what changed. PRIDE metadata is recognised by content (a PRIDE project record or a list of them), which also
  decides Q6's case by default (§11 Q6).
- **mzid binding cut run names at the first '.'** (`common.sd_stem`): a run named `x_1.5ug` could never bind. Now
  the full file stem minus known spectrum and compression extensions (`.mzML`, `.raw`, `.mgf`, `.gz`, ...; repeated)
  binds; `run.raw.mzML` still gives `run`. Synthetic mzids: a dotted run name binds, one SpectraData of another run is
  still Invalid. The dev dry run on the new `common.py` (§10) is byte-identical.
- **`P` must match `controls.tsv`** (§8): stated, with a check line.

**r3d (2026-12-16): fixes after the round-3 verification** (no threshold, gate or study changed):
- **PRIDE file listings counted as use.** r3c recognised PRIDE project records only, while §3 said "PRIDE project
  records and listings": a project's file listing (`fcache/<PXD>.files.json`, objects with `projectAccessions`,
  `fileName`, `fileCategory`) stayed a run record. `exclusions.py` now recognises PRIDE file records too, and §3 says
  what the tool does. Effect on the list: none (§3, scan of 16:48): every PXD of the 198 reclassified listings is in
  another run record.
- **`sd_stem` missed extensions the old first-dot cut handled** (`.dta`, `.pkl`, `.mz5`, `.mzMLb`, `.mzdb`,
  `.wiff.scan`): `a.wiff.scan` gave `a.wiff.scan`, so such an mzid would not bind. `SPECTRA_EXT` now lists them, with
  `.ms1`, `.apl` and the archive suffixes `.zst`, `.7z`, `.rar`, `.tar`, `.tgz`. New `optins-common/selftest_sd_stem.py`
  (562 checks: every extension in three cases and three path styles, stacked extensions, dotted run names, edge cases,
  and run binding through `truth_mzid` on a synthetic two-SpectraData mzid) passes; on r3c's `common.py` 245 checks
  fail, on r3b's (first-dot cut) 13. `common.py`'s hash changes with the list; the check is a separate file.
- **Owner exceptions** (for the localization draft's L3): `exclusions.py --allow FILE` (`PXD  # reason` lines). Not
  used here.
- §3's line on the 10,955 PXDs said "named only in" another harness's exclusion list; they are also named in selection
  records, so "held only by" (as the PR said).

**r3e (2026-12-16): fixes after the round-4 verification** (no threshold, gate, study or excluded PXD changed):
- **Overlapping roots counted files twice.** §8's roots (`"$L" "$R/output" "$R/work"`) contain the checkout twice when
  it is a worktree under `work/.worktrees`, and `exclusions.py` counted each of its files twice in `run_record_files`
  and `selection_files`. It now reads each file once, by its real path (the first path met is the one reported), and
  the summary line gives the number of paths met again. Scan of 17:27 CET (Mac; §8 roots, the 16:48 mirror dump; r3d
  and r3e tools back to back, `work/scratch/wave-1216/prereg-trio/exclusions-r5/`): the same 3,643 / 3,643 / 3,637
  PXDs, with byte-identical `exclusions.tsv` files (reasons included); 2,434 paths met again (2,424 for the
  localization roots). The 5 PXDs more than at 16:48 and 17:08 (3,638) are synthetic IDs, PXD999991-PXD999995, in a
  SILAC test script another session wrote after 17:08. S1-S4, R1 and R2 pass. The localization draft's L3 count was
  the one quoted figure that changes: 52 distinct files at 15:27 and 16:48 (reported 55), 64 at 17:08 and 17:27
  (reported 67). A synthetic check (nested roots, one root given twice, a symbolic link to a directory as a root)
  gives the counts of the plain scan; the r3d tool doubles them.
- **`sd_stem` still missed vendor and peak-list extensions** the old first-dot cut removed: `SPECTRA_EXT` now also lists
  `.lcd` (Shimadzu), `.baf`, `.yep`, `.fid`, `.tdf` (Bruker), `.t2d` (AB SCIEX TOF/TOF), `.cdf` and `.cms2`. Any other
  extension stays part of the name, so such an mzid does not bind (Invalid, where r3b bound it); `selftest_sd_stem.py`
  and its docstring now say only that. It has 762 checks (also: the tested list must equal `SPECTRA_EXT`, a `.LCD`
  SpectraData binds, a `.xyz` one keeps its extension) and passes; on r3d's `common.py` 194 fail.
- `common.py` and `exclusions.py` changed hash; the dev dry runs were not rerun (§10).

**r3f (2026-12-16, night): the owner's PRIDE rule** (§11 Q6, decided; no tool, threshold or gate changed):
- §3 quotes the rule. The tool's PRIDE-metadata rule stays as it is.
- The session record of 2026-12-08 shows that S1-S4, R1 and R2 were picked by reading their protocols by hand, and
  that S2's and S3's `msms.txt` and one S4 mzid were read (§3 r3f). All six are spent; the study table is void until a
  new pool is drawn (Q8). The status line of r2-r3e ("no held-out file of any kind has been fetched or opened") was
  wrong and is corrected.
- `fixed-exclusions.txt` adds the 19 projects whose protocols the 2026-12-08 research printed, among them the six.
  It is an input of `exclusions.py` only, so no run changes.
- Q1 now reads against the rule (reading author files before the freeze spends a PXD); new Q8 (the new pool).

## 10. Development dry run (2026-12-16, dax, development data only)

Purpose: prove the frozen harness end to end with the production truth readers; its numbers do not move
thresholds. Binary: FASTag 1.23.2 linux-x64 release. Runs drawn by `draw.py` from development candidates
(`output/w1216-prereg-extension/dry-run-a/`): PXD001945 (CPTAC, 4 of the 30 runs with author mzid.gz in the
mirror; truth `mzid`), PXD060978 (yeast, used up by the lowres held-out test; its 3 mirrored runs; truth: the authors'
mzid + MGF, the S4 format), PXD000865 0247 (4 of 25; Tabb `tabb`); C1 as §3. 148 jobs, `PREREG_DONE`, scorer
verdict PASS (development data: no evidential value). Eligibility tool on the same author files (freeze-checklist
test below): all 11 runs eligible (3,999-5,660 truth scans per CPTAC run, 3,509-5,186 per PXD060978 run, 630-1,455
per 0247 run); a first check had covered 2 of the 4 CPTAC runs and the 3 PXD060978 runs. The `msms` reader is proven
end to end by the ppm dry run (PXD066863 MaxQuant `msms.txt`, PREREG-extension-ppm-stop §10). A first attempt ended
INVALID (missing FASTA): the INVALID path works as specified. Rerun after the r3b fixes (`OPTINS_DRY_RUN=1`, 14:05):
`result.json` byte-identical; without `OPTINS_DRY_RUN` the runner stops at once with `INVALID: no FROZEN.sha256`.
Rerun after r3c (`common.py`'s `sd_stem` and `exclusions.py` changed; 15:34-15:39): `PREREG_DONE`, `result.json`
byte-identical to the r3b rerun. Rerun after r3d (`SPECTRA_EXT`, `exclusions.py`, `selftest_sd_stem.py`; 16:55-16:59):
`PREREG_DONE`, `result.json` byte-identical to the r3c rerun; `selftest_sd_stem.py` passes on dax (562 checks).
Not rerun after r3e (no new dax runs: its `/scratch` is 98 % full), although `common.py`'s hash changed. `result.json`
cannot change: `exclusions.py` takes no part in a run, and `SPECTRA_EXT` only matters for mzid truth. The 7 dev mzids
each hold one SpectraData (read on dax, 2026-12-16): `<run>.mzML` (PXD001945, 4 files; not `.raw`) and
`Z:\...\<run>.MGF` (PXD060978, 3 files); r3d and r3e give these the same stem, and no run name ends in an added
extension. The held-out mzid studies (S4 PXD054592, R1 PXD059520) are unread until the freeze (r3f: wrong for S4, one
of whose mzids was read on 2026-12-08, §3 r3f; both are spent now); there r3e differs from
r3d only for a SpectraData whose location ends in an added extension, which r3d left unbound (an mzid with no other
SpectraData of the run was Invalid). `selftest_sd_stem.py` (r3e) passes on the Mac (762 checks).

**Frozen-path rehearsal (same day, same runs):** `freeze.py write` on a copy of the harness (489 hashes: 460
bundle files, the scripts, `runs.tsv`, 15 truth files and MGFs, 2 proteomes) and `freeze.py raws`
(`FROZEN-RAW.sha256`, 15 RAWs); `run.sh` with a copy of the manifest at another path stopped at once with
`INVALID: ... is not the frozen manifest`; with the frozen manifest STATUS `freeze verified`, `PREREG_DONE`,
`result.json` identical to the unfrozen run.

**Freeze-checklist test (r3b, same day):** every command block of §8, extracted from this file and run unchanged on
a scratch clone of the branch (laptop) and a scratch directory on dax, with these stand-ins: `L`, `P` and `I` in
scratch; a scratch bare repository on dax in place of GitHub for the pushes and the clone; a scratch tag in place of
the owner's; the development studies of the dry run in `studies.tsv` and `planned.tsv`, and the scratch `P` in
`controls.tsv`. Results: step 2 (exclusions) as in §3; step 3 installed the 1.23.2 release from GitHub and fetched
the four proteomes; step 4 found all 11 runs eligible, drew all of them, and `runs.tsv`'s held-out rows equal the
dry run's manifest; step 5 (dry run on the installed release) gave a byte-identical `result.json`; step 6 wrote 499
hashes, and after commit, tag and `git checkout -f` on dax `freeze.py check` printed `OK` (`freeze.py` now also
follows symbolic links in the bundle, found by the ppm test: the same command then writes 547 hashes, the release's
48 library links added, and `check` prints `OK`); step 7 copied the C1
RAWs, wrote 15 RAW hashes and the frozen run ended `freeze verified`, `PREREG_DONE`, with a `result.json`
byte-identical to the dry run's (14:19-14:23). **Limits of this test (r3c):** the frozen run of step 7 used the
499-hash `FROZEN.sha256` written before the symbolic-link fix; the final 547-hash freeze was only checked with
`freeze.py check`, never run. `controls.tsv` was rewritten to the scratch `P` (its committed paths name the real
`P`, §8).

## 11. Owner questions (each with a recommendation)

- **Q1. Read the candidates' author files for eligibility at the freeze?** The eligibility step (§3, §8.3) opens
  S1-S4's (and, if needed, R1-R2's) author PSM tables and MGFs before the freeze, never a RAW. The pride skill's
  general rule says not to open result files of a held-out set before its freeze; this protocol's design (reviewed by
  codex and kimi in r2) needs them to decide eligibility, and they carry no FASTag outcome. **Recommended: yes, only
  through `eligibility.py` (counts per run, no peptide look-up), recorded in `eligibility.tsv`.**
  **Since 2026-12-16 (Q6):** the owner's rule says that reading result or search files spends a PXD, so step 4 as
  written would spend the new pool's candidates before the freeze. The question is now: (a) move step 4 (author files,
  `eligibility.py`, `draw.py`, `runs_tsv.py`) after the tag, as part of the frozen protocol, its outputs and the
  author files hashed in an amendment file checked by the runner, like `FROZEN-RAW.sha256`; or (b) an owner exception
  for reads through the committed `eligibility.py` only. **Recommended: (a).** The scripts are deterministic, so
  nothing is chosen after the tag; the cost is a new order of §8 and a new freeze-checklist test.
- **Q2. Which binary?** **Recommended: the newest release at the freeze (1.23.2 now, or the release that ships
  `-extension_ppm_stop`), so this test and PREREG-extension-ppm-stop run on one binary.**
- **Q3. Freeze together with PREREG-extension-ppm-stop?** The two share the harness and the node session; their pools
  are disjoint by construction (ion trap vs Orbitrap; each excludes the other's candidates). **Recommended: freeze
  separately (the binaries may differ, and this draft is ready first); run both in one node session once both are
  frozen.**
- **Q4. D1 and D2 will very likely fail (dev dry run: no right species call with the flag; shortlists ~65 % smaller,
  recall −0.10).** They do not decide keep/remove. **Recommended: keep them as specified; they document why the flag
  must not become the default for Species and the recipe.**
- **Q5. The exclusion scan still counts any file that is neither a run record nor a selection record as a run record
  (3,577 PXDs in run records in the r3c scan of 16:18 CET; 18,498 in r3b's scan of 14:08, before draw orders, pools,
  PRIDE records and other harnesses' exclusion lists became selection records, §3).** Conservative: an unlisted note can
  only shrink the pool. **Recommended: keep it conservative.** In the r3c scan S1-S4, R1 and R2 pass.
- **Q6. Does PRIDE metadata spend a PXD? Decided 2026-12-16 (owner; text and consequences at the end of this item).**
  R1 PXD059520 occurs, besides selection records, only in a PRIDE keyword
  listing written by the PSM-v2 work at 10:35 (`work/scratch/wave-1216/psm-v2/a5l-search/kw/longitudinal.json`:
  titles, instruments, file names; no file of the project was fetched or read). r3b's scan counted it as a run record
  and excluded R1. r3c's `exclusions.py` treats every PRIDE project record or list of them as a selection record (by
  content, as §3 always named "PRIDE listings"), so R1 passes again; r3d adds PRIDE file records (a project's file
  listing), which changes no exclusion today (§3). Outputs of metadata screens under other names (PSM-v2's A5-L
  `stage1.tsv`) still count as run records (69 PXDs are held only by them, none of this draft's). The same rule
  decides the localization draft's pool: PXD068908 (its L1) is named only in a PRIDE record of a sibling data set, and PXD068672 and PXD068397 (L2, NU)
  also in PRIDE records of the alkylation draw. The PSM-v2 item asks the same question (its A5-L Q2). One answer
  should cover all three drafts and PSM-v2. **Recommended: no, PRIDE metadata does not spend a PXD (r3c's default).**
  If yes, the PRIDE-metadata rule is removed from `exclusions.py` before any freeze; then R1 is out (R2 PXD060631 is
  the only reserve) and the localization draft loses L1, L2 and NU.
  **Decided 2026-12-16 (owner):** "Reading the fields a frozen selection rule reads (description, organism part,
  instrument, file list) keeps a PXD eligible; reading result or search files, or browsing a project by hand (an
  agent reading its text to develop a rule counts), spends it." Consequences for this draft (r3f):
  - The tool's PRIDE-metadata rule stays: PRIDE project and file records and listings are selection records, as
    recommended. Outputs of metadata screens under other names (`stage1.tsv`) stay run records for the tool (Q5).
  - R1's case as asked no longer decides anything: the session record of 2026-12-08 shows that S1-S4, R1 and R2 were
    picked by reading their protocols by hand and that S2's and S3's `msms.txt` and one S4 mzid were read (§3 r3f).
    All six are spent; the study table is void.
  - Reading by hand and reading author files leave no trace the scan can see. They are listed in
    `fixed-exclusions.txt`; r3f adds the 19 projects of 2026-12-08.
  - Q1 changes (above); the new pool is Q8.
  - The localization draft (#373): its L1 and L2 are spent by the same kind of reading on 2026-12-08 (their
    `msms.txt` rows and protocols were printed), whatever PRIDE records name them; see its §3. The PSM-v2 item's A5-L
    Q2 has the same answer.
- **Q7. G1 and G3 compare the flag only with greedy extension (codex finding 7, open since r2).** They pass if the
  flag merely brings back three-residue seeds: in the dry run `-extension 0` agreed more often than the stopped walk
  (best tag @1 e0 50.2 % against e6on 47.0 %; best length at e6on 3.37). The option's purpose is an extension that
  does not run into wrong residues, not beating `-extension 0`, and the alternative (no extension) is already an
  option. **Recommended: keep G1 and G3 as they are and keep e0 vs e6on reported (§5.4), as PREREG-extension-ppm-stop
  Q1 does;** a gate against `-extension 0` would test whether extension is worth having on ion-trap data at all,
  which is a question about `-extension`, not about this flag.
- **Q8 (r3f). How is the new pool drawn?** The six candidates are spent (Q6, §3 r3f). **Recommended:** a committed
  `extension-da-stop/pride_search.py` in the form of PREREG-extension-ppm-stop's: PRIDE v3 keyword search on the
  ion-trap instrument terms; every instrument an ion trap or an ion-trap hybrid; CID or ion trap named in the
  metadata; a MaxQuant `msms.txt` or txt archive, or mzid with MGF, in the file list; 6-60 RAWs; newest first; four
  studies with distinct instrument models, then two reserves. It is written and committed before it is run, run once
  unchanged, and its output is the selection record; the rows it prints are the fields a frozen selection rule reads.
  Nobody reads a candidate's description, protocols or files by hand. §3's exclusions apply, with the 19 projects of
  2026-12-08 in `fixed-exclusions.txt`. If the owner counts metadata rows seen in a screening list while a rule was
  being written as reading by hand (PREREG-extension-ppm-stop Q8), the 117 projects of the 2026-12-08 screening table
  (ion-trap projects with result files, newest first) are spent too; the session record lists them.
