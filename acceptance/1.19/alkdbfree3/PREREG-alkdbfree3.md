# PREREG-alkdbfree3: second held-out test of the opt-in database-free alkylation rules

**FROZEN 2026-12-04 (see section 0), before any held-out data file was fetched and before any FASTag run on a held-out project.** Freezing = the commit on branch `prereg/alkdbfree3` (tag `prereg/alkdbfree3`) named in
section 0, made before any held-out data file is fetched and before any FASTag run on a held-out project. Nothing
below changes after that; any later change is a listed deviation in the result. Owner's order 2026-12-04: "Run the
held-out test for #214 and roll #214 into main" (counts as the OK to freeze and run).

## 0. Freeze record

| Item | Frozen value |
|---|---|
| Source | `feat/alkylation-dbfree-2` at d1d6590db59057f9999ff6a3b5b86282ecbbf881 (PR #214: origin/main 5b686640 merged at 3c3072fe, review fixes d1d6590d). Later commits to #214 before its merge may change docs, CHANGELOG and merges of main only, not the alkylation code |
| Binary | CI run 47394483133 (build: every job green, incl. linux-x64, gui, gui-cli-consistency), artifact `FASTag-linux-x64-portable` (GitHub digest sha256:9626ba7a...): tarball sha256 b7fa499245e9f98ebb3d4e2ed40930b774097ab6573e47aee14d31c0d03c9edf, `FASTag/FASTag.bin` sha256 7b901ef5569c7a7c0ad81443502029068128dde4c7eed90f3d0ab544ad49837a; installed read-only as `/ceph/ibmi/abi/oliver/fastag-bench/fastag/alkdbfree3-d1d6590d/` (`VERSION.txt`; `--version` "FASTag 1.19.0 (OpenMS 3.7.0-pre-HEAD-2026-12-03)"); smoke test on development run PXD018027: report identical to the node build of d1d6590d |
| Selection | `inputs/pool.tsv`, `candidates.tsv`, `draw_order.tsv`, `reading_sheet.txt`, `READER-RULES.md`, `reader_decisions.tsv` (with `reader/`), `truth.tsv`, `candidate_files.tsv`, `exclude_pxd.txt`, `mirror_20261204.txt`; record JSON per project listed in `inputs/records.sha256` (sha256 in `SHA256SUMS`) |
| Scripts | `scripts/pool.py`, `exclusions.py`, `classify.py`, `draw.py`, `truth.py`, `select_runs.py`, `qualify.py`, `prefetch.sh`, `stage.py`, `stage_all.sh`, `run.py`, `score.py`, `test_score.py` (prints `SYNTHETIC TEST PASS`); development check `run_dev.py`, `dev_check/cmpdev.py`; sha256 in `SHA256SUMS` |
| Repository copy | branch and tag `prereg/alkdbfree3`, directory `acceptance/1.19/alkdbfree3/` (the freeze commit; the record JSON and the dev-check tarball stay in output/, hashed) |
| Commands | node `data`, working copy `/scratch/kohlbach/alkdbfree3/heldout` (scripts/, inputs/): stage `bash scripts/stage_all.sh` (PXD_ROOT=/scratch/kohlbach/alkdbfree3/pxdroot; 8 prefetch lanes, then `stage.py` per class); run `python3 -I scripts/run.py manifest.tsv /ceph/ibmi/abi/oliver/fastag-bench/fastag/alkdbfree3-d1d6590d/FASTag/FASTag 7b901ef5569c7a7c0ad81443502029068128dde4c7eed90f3d0ab544ad49837a runs 12 8`; score `python3 -I scripts/score.py manifest.tsv runs --json results.json` |

## 1. Why a second round

PREREG-alkdbfree2 (frozen 2026-12-02, 69 of 95 planned runs) changed no default:

- **A, alias budget** failed on the confidence margin only: 20 of 22 calls right (0.909), Wilson lower end 0.722
  against 0.75; every other criterion met (+10 right CAM/Propionamide calls, no CAM/Propionamide call on another
  truth, no confusion). 22 calls cannot reach 0.75 at that accuracy; about 33 can (30 of 33: 0.764).
- **B, resolved alias** failed: right NEM calls 0 -> 2, needed +4; the NEM stratum shrank to 7 runs because 10 of
  17 drawn NEM projects had only ion-trap MS2.
- **G, immonium gate 0.15** passed as safety only and vetoed one right MMTS call (Methylthio immonium ion in 0.043
  of 258 seeable readings).

This round tests the same arms on fresh projects, sized so that A's margin is decidable, with NEM projects whose
MS2 is high-resolution, and with the gate judged on the MMTS stratum separately.

## 2. What changed in the code since alkdbfree2 (developed on development data only)

1. origin/main merged into #214 (1.18.0 to 1.19.0 changes, OpenMS develop 685e0290). With none of the three
   options, every output equals origin/main's (identity tests: baseline_identity_test and score_identity_test of
   the branch against a build of origin/main 5b686640 on the same node and toolchain: 83 + 40 comparisons SAME,
   2 ADDED (the two new options in CTD / INI); `--helphelp` differs only by the two new lines and 2 characters of
   column padding).
2. Adversarial review r1 (Kimi, Vibe) of #214 at 3c3072fe, fixes in d1d6590d:
   - **Seeable test of the immonium gate.** A spectrum counted as able to hold an immonium ion (the called form's,
     or the F / Y reference ions) when its lowest peak lay *at or below* the ion; a present ion therefore always
     made its spectrum count and only some misses did, which inflated the rates the gate reads. Now the spectrum
     needs a peak *below the ion's tolerance window*: the ion itself never makes its spectrum count. timsTOF spectra
     without low-mass ions stay not seeable.
   - A share equal to rho passes (floating-point margin); the 20-reference-reading minimum is stated in the option
     help and the report; diagnostic row texts corrected. No effect on the alias budget's or the resolved-alias
     rule's calls.
   - Development check of the change (the 191 development runs of alkdbfree2's development arms, budget 0.5 +
     resolved alias + gate 0.15, build of d1d6590d on node data, all rc 0; dev_check/): every call identical to the
     pre-fix build; gate verdicts 70 pass, 11 not assessable, 110 no reagent call (pre-fix: 71, 10, 110; one CAM
     run, PXD018027, moved from pass at 22 seeable readings to not assessable at 19); no veto before or after. The
     called form's immonium rate fell by 0 (median) to 0.10, the F / Y reference share by 0 (median) to 0.19, as
     expected from removing the bias. No held-out run of alkdbfree2 was used.
3. Not changed: the NEM rule (`-alkylation_resolved_alias`), kappa (0.5), rho (0.15), the MMTS handling of the gate.
   The MMTS veto of alkdbfree2 came from a held-out run; tuning on it is not allowed, so the gate is tested as is
   and judged on MMTS (G_MMTS below).

## 3. Arms and command

As alkdbfree2, one binary (section 0), one command per run and arm, in its own directory:

    FASTag -in <run.mzML> -out tags.tsv -tag_length 4 -extension 6 -fixed_modifications "" \
      -fragment_tolerance 20 -fragment_tolerance_unit ppm -threads 8 -alkylation_tags_out alkt.tsv <arm options>

| arm | options |
|---|---|
| 0 | none (the default call) |
| A | `-alkylation_alias_budget 0.5` |
| B | `-alkylation_resolved_alias on` |
| AB | `-alkylation_alias_budget 0.5 -alkylation_resolved_alias on` |
| ABG | `-alkylation_alias_budget 0.5 -alkylation_resolved_alias on -alkylation_immonium_gate 0.15` |

## 4. Held-out set (selection done before the freeze, from PRIDE records only)

As alkdbfree2 (its section 3), with these differences:

1. **Pool** (`pool.py`): the same PRIDE Archive v3 keyword search; CAM keywords take the first 1,500 hits each
   (alkdbfree2: 600); NEM adds "N-ethyl maleimide", "NEM alkylation", "NEM-alkylated". Thermo high-resolution
   instruments as before. Iodoacetic acid is searched but not a stratum.
2. **Exclusions** (`exclusions.py`): every PXD named in a text file of output/ (now including alkdbfree2's
   heldout/: its truth table, reading sheet, manifest and staging logs, i.e. every project read, staged or run
   there), the repository's acceptance/, bench/, doc/, README and CHANGELOG, the bench harness, plus the earlier
   exclusion lists (alkdbfree2, the development selection, the 1.13 alknodb list) and the PRIDE mirror's data sets
   on 2026-12-04. Projects that were only hits of alkdbfree2's pool and never read stay eligible.
3. **Prescreen** (`classify.py`, unchanged): of 2,990 pool projects on Thermo high-resolution instruments, CAM 1,669,
   MMTS 235, Propionamide 39, none 35, NEM 8 (alkdbfree2 read the other NEM projects), iodoacetic acid 16, mixed
   97, out 891. **NEM rescue (new):** the 34 records the prescreen put out for lack of an alkylation statement
   (`no_statement`) but that mention N-ethylmaleimide / NEM join the NEM candidates (42 in all); the reader makes
   them eligible only when NEM is the cysteine alkylation of the sample preparation (most use NEM as a
   deubiquitinase inhibitor in the lysis buffer).
4. **Draw** (`draw.py`): per class the projects whose PRIDE instrument list names Q Exactive, Exploris or Astral
   (MS2 always in the Orbitrap or Astral analyser) come first, then the others, each part a seeded shuffle
   (`fastag-alkdbfree3:heldout:2026-12-04:<class>`, `...:<class>:other`). In alkdbfree2 most non-qualifying files
   were ion-trap MS2 of Fusion / Lumos / Eclipse projects, which emptied the NEM stratum; excluding those projects
   outright would leave Propionamide 23, none 18 and NEM 2 candidates.
5. **Truth reading** (`truth.py`, decisions in `inputs/reader_decisions.tsv`; one reader, record text only, before
   any FASTag run on these projects), with alkdbfree2's eligibility rule: one reagent stated in the sample
   preparation (none: grades A to C) and no contradicting search setting. Read in draw order up to CAM 60,
   Propionamide all (39), NEM all (42), MMTS 60, none all (35). Targets (first eligible in draw order): **CAM 40, Propionamide 25,
   NEM 25, MMTS 20, none 20**; the other eligible projects are spares. Reading result (`truth.tsv`, reasons per
   project; the lead reader decided the readers' unsure cases by alkdbfree2's precedents, marked "lead reader"):
   **held-out CAM 40, Propionamide 25, NEM 8, MMTS 20, none 20 (113 projects)**; spares CAM 8, MMTS 21,
   Propionamide 1, none 1; excluded CAM 12, Propionamide 13, NEM 34, MMTS 19, none 14. NEM has only 8 eligible
   public projects left (most NEM records are switch assays or use NEM as a lysis-buffer inhibitor), so arm B is
   INCONCLUSIVE unless all 8 give a qualifying run.
6. **Run per project**: as alkdbfree2 (`select_runs.py`, `qualify.py`, `stage.py`): the `.raw` files, name-sorted,
   without blank / wash / qc / std in the name, 200 MB to 3 GB; the first three tried in order (pxd get with PRIDE
   MD5 check, pxd convert to mzML with the pinned OpenMS FileConverter recipe); the first with >= 5,000 MS2 and
   >= 90 % FTMS / ASTMS data-dependent MS2 is the run; a project without one is replaced by the next spare of its
   class.
7. **Storage:** the Ceph quota realm of the mirror has about 90 GB free (below pxd's margin), so pxd runs with
   `PXD_ROOT=/scratch/kohlbach/alkdbfree3/pxdroot` on node `data` (as alkdbfree2's deviation 1, now planned):
   same PRIDE MD5 check and converter recipe; Globus cannot write there, so pxd uses FTP / HTTPS.

**Expected size.** In alkdbfree2, arm A called 9 of 17 CAM, 2 of 13 Propionamide, 8 of 12 MMTS and 3 of 20 none
runs. At those rates the held-out set gives about 21 + 4 + 13 + 3 = 41 calls of arm A (>= 33 needed), if most
projects qualify.

## 5. Primary endpoints (per arm; the call of a run = `alkylation_tags_call reagent` when `status` is `call`)

As alkdbfree2: right_cam, right_prop, right_nem; wrong_camprop_on_other; camprop_confusion; wrong_nem_on_other;
accuracy among calls (right / called, all truths) and its Wilson 95 % lower end; for G: wrong calls of ABG against
AB and right calls of AB that ABG loses. New: on the MMTS-truth runs, right Methylthio calls of AB that ABG loses.

## 6. Decision rules (scorer `score.py`, fixed; synthetic test `test_score.py` prints `SYNTHETIC TEST PASS`)

- **INCONCLUSIVE** for every arm when more than 10 % of the runs give no report in any arm.
- **Arm A PASS** iff right_cam + right_prop >= arm 0's + 10, wrong_camprop_on_other <= 1, camprop_confusion <= 1,
  accuracy among A's calls >= 0.85 and its Wilson lower end >= 0.75; else **FAIL** (alkdbfree2's rule, unchanged).
- **Arm B PASS** iff right_nem >= arm 0's + 4, wrong_nem_on_other <= 1 and accuracy among B's calls >= 0.85; else
  **FAIL** (unchanged); **INCONCLUSIVE** when fewer than 8 runs have NEM truth (new).
- **Arm G PASS** iff ABG makes no more wrong calls than AB and loses at most 2 of AB's right calls; else **FAIL**
  (unchanged; a safety rule).
- **G_MMTS PASS** iff ABG loses at most 1 of AB's right Methylthio calls on the MMTS-truth runs; **FAIL** with 2
  or more; **INCONCLUSIVE** when AB makes fewer than 5 right Methylthio calls (new).

A PASS of A makes the alias budget a candidate for a default change (e.g. in Characterize), which the owner decides;
this round changes no default by itself. A FAIL keeps the option opt-in and experimental. Truth is the record; runs
whose spectra contradict it are listed with the evidence (immonium rates) but the verdict uses the record.

## 7. Secondary (no verdict)

Call rates and no-call reasons per stratum and arm; the confusion matrix per arm; accuracy among CAM / Propionamide
calls only (alkdbfree2's two wrong calls were calls of none that every arm made); `immonium.<form>` and
`immonium_gate.*` rows against the truth; the budget rows; runs per instrument; a pooled descriptive view of
alkdbfree2 + alkdbfree3 for arm A (not a verdict: alkdbfree2 was a different code state of the gate only, A and B
unchanged).

## 8. Known limits, fixed before the run

- One reader, record text only; grade C none is an inference.
- Lab clusters (shared protocols within a lab); one run per project.
- Thermo Q Exactive / Exploris / Astral DDA only; timsTOF and ion-trap MS2 are not tested.
- kappa 0.5 and rho 0.15 are kept; nothing is tuned on held-out data; no re-run with other settings, no re-scoring.
- The accuracy criterion of A counts every call of the arm, including calls of none and Methylthio that the budget
  does not make (kept for comparability with alkdbfree2).
