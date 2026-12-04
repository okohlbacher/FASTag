# RESULT-alkdbfree3: second held-out test of the alias budget (A), resolved alias (B) and immonium gate (G)

Preregistration: PREREG-alkdbfree3.md, frozen 2026-12-04 20:16 CET (branch and tag `prereg/alkdbfree3`, commit
add48097, `acceptance/1.19/alkdbfree3/`). Frozen binary: FASTag.bin sha256 7b901ef5... (CI run 47394483133 of #214
at d1d6590d). Staged 2026-12-04 20:17 to 2026-12-05 00:01, run 00:02 to 00:08 (520 runs, all rc 0), scored once
with the frozen scorer (`score.py`, sha256 1a9484bb...); no re-run, no re-scoring. Times CET.

## Verdicts

| arm | verdict | numbers |
|---|---|---|
| **A** alias budget 0.5 | **PASS** | right CAM + Propionamide calls 0 -> 30 (25 CAM, 5 Propionamide; needed +10); 49 calls, 47 right, accuracy 0.959 (>= 0.85), **Wilson lower end 0.863 (>= 0.75)**; CAM/Propionamide call on another truth 1 (<= 1); CAM/Propionamide confusion 1 (<= 1) |
| **B** resolved alias | **INCONCLUSIVE** (fewer than 8 NEM runs) | only 5 NEM runs qualified (8 eligible public projects, 3 without high-resolution DDA MS2, no spares). On them: right NEM calls 0 -> 3 of 5, no NEM call on another truth, accuracy among B's calls 20/20 |
| **G** immonium gate 0.15 (ABG vs AB) | **PASS** (safety) | wrong calls 2 -> 1 (no more than AB); right calls lost 0 (<= 2). It removed one wrong call (MMTS PXD064872 called CAM by the budget; CAM immonium ion in 0 of 36 seeable readings) |
| **G_MMTS** gate on the MMTS runs | **PASS** | AB made 13 right Methylthio calls on the 20 MMTS runs; ABG lost none (<= 1) |

Arm A passes its frozen default criterion. Per the preregistration a PASS makes the alias budget a **candidate** for
a default change (e.g. in Characterize), which the owner decides; this round changes no default. B stays
untested for want of public NEM data; G is harmless here and removed the one wrong call it could judge.

## Endpoints (104 runs, no missing report in any arm)

| arm | called | right | accuracy | Wilson low | right CAM | right Prop | right NEM | wrong CAM/Prop on other | CAM<->Prop | wrong NEM on other | wrong |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 (default) | 17 | 17 | 1.000 | 0.816 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |
| A | 49 | 47 | 0.959 | 0.863 | 25 | 5 | 0 | 1 | 1 | 0 | 2 |
| B | 20 | 20 | 1.000 | 0.839 | 0 | 0 | 3 | 0 | 0 | 0 | 0 |
| AB | 52 | 50 | 0.962 | 0.870 | 25 | 5 | 3 | 1 | 1 | 0 | 2 |
| ABG | 51 | 50 | 0.980 | 0.897 | 25 | 5 | 3 | 0 | 1 | 0 | 1 |

Calls per stratum, arm AB (ABG the same except where noted): CAM 40 (25 CAM, 14 ambiguous, 1 few C spectra);
Propionamide 19 (5 Propionamide, 1 CAM, 12 ambiguous, 1 few C spectra); NEM 5 (3 NEM, 2 ambiguous); MMTS 20 (13
Methylthio, 1 CAM -> ABG `immonium_absent`, 4 ambiguous, 2 few C spectra); none 20 (4 none, 11 ambiguous, 5 few C
spectra). The default arm's 17 calls are the 13 Methylthio and 4 none calls, all right. Full tables:
analysis/secondary.md.

## The two wrong calls of the budget

- **PXD064872** (truth MMTS; a single purified protein, Wzc): the budget calls CAM; the CAM immonium ion is in 0 of
  36 seeable CAM readings (F/Y reference 1.0 of 43), so the gate vetoes it (`no_call immonium_absent`). The default
  call is `few_cys_spectra`.
- **PXD018520** (truth Propionamide by its record; Jurkat caspase-3 N-terminomics): the budget calls CAM, and the
  spectra agree with the call, not the record: 351 CAM votes against 0 Propionamide (4 readings), CAM immonium ion
  in 0.746 of 252 seeable readings, Propionamide immonium 0 of 2. As in earlier rounds (PXD022290, PXD024031,
  PXD062749, PXD078771), a record that the spectra contradict; the verdict uses the record.

## Secondary (no verdict)

- **Budget recall:** CAM 25 of 40 (0.63; development 40 of 74, alkdbfree2 8 of 17), Propionamide 5 of 19 (0.26;
  development 5 of 16, alkdbfree2 2 of 13). Most no calls are `ambiguous`.
- **Accuracy among CAM / Propionamide calls only:** A 30 of 32 (0.94); ABG 30 of 31.
- **Gate verdicts (ABG):** 48 reagent calls of AB judged: 44 pass, 3 not assessable (all CAM: PXD066488 and
  PXD069826 with 0 seeable readings, PXD067550 with 13), 1 veto (PXD064872, a wrong call). The called form's
  immonium rate on passing calls: CAM 0.456 to 0.968 (23 runs), Propionamide 0.631 to 0.927 (5), NEM 0.572 to 0.898
  (3), Methylthio 0.325 to 0.893 (13); all 13 Methylthio calls passed (in alkdbfree2 one MMTS call was vetoed at
  0.043, with the old seeable test).
- **Pooled view of A (descriptive, two code states of the gate only; A unchanged):** alkdbfree2 20 of 22 + alkdbfree3
  47 of 49 = 67 of 71 right (0.944).
- **Instrument mix:** the draw put Q Exactive / Exploris / Astral projects first; the staged runs are all
  FTMS / ASTMS data-dependent MS2 by the qualify rule.

## Deviations from the preregistration

1. **Staging procedure (no change of the selection rule).** After the planned 8-lane prefetch (20:17-22:45),
   `stage.py` fetched second and third candidates and spares one at a time (~10 min each). At 23:05 `stage_all.sh`
   and the four running `stage.py` (CAM, Propionamide, NEM, MMTS; none was complete) were stopped (no manifest was
   merged; `pxd recover` after), the remaining candidates were fetched, converted and qualified in 12 parallel lanes
   (`scripts/prefetch2.sh`, the same pxd get / convert / `qualify.py` steps, in candidate order per project), and
   `stage.py` was restarted per class (`scripts/stage_resume.sh`); it resumed from its manifests and made every
   choice by the frozen rule. The set does not depend on staging order (qualifying held-out projects plus the first
   qualifying spares in draw order). `staging_log.tsv` holds the rows of both `stage.py` passes (142 distinct).
   Both scripts are in output/ only (written after the freeze).
2. **One transfer failure:** PXD047499's first candidate failed 8 HTTPS attempts in the prefetch; it was fetched
   on the next attempt and qualified.
3. **Set size:** 104 runs, not 113: CAM 40 (4 replaced by spares, one spare, PXD076029, without a qualifying run either), Propionamide 19 (7 projects without a
   qualifying run, 1 spare), NEM 5 (3 without, no spares), MMTS 20 (3 replaced), none 20. Projects without a
   qualifying run: CAM PXD045223, PXD009659, PXD045362, PXD005013; Propionamide PXD054049, PXD033711, PXD023516,
   PXD042398, PXD043403, PXD002409, PXD047158; NEM PXD029879, PXD029624, PXD066561; MMTS PXD054535, PXD017092,
   PXD045880 (mostly ion-trap or non-DDA MS2).
4. **Before the freeze, for the record:** the first freeze commit (9b8043af, 20:16:33) missed the git-ignored
   `.tsv` inputs; it was amended (add48097, 20:16:51, SHA256SUMS unchanged) before the push and before staging began
   (20:17:12).

## Data used (public PRIDE projects, one run each; manifest.tsv has file names and mzML sha256)

- CAM (40): PXD055637 PXD065751 PXD083351 PXD077298 PXD054760 PXD022865 PXD071840 PXD079700 PXD052070 PXD023252
  PXD042365 PXD063535 PXD066488 PXD044379 PXD046084 PXD065621 PXD072931 PXD068694 PXD068574 PXD062452 PXD083450
  PXD070730 PXD065411 PXD047499 PXD055740 PXD066477 PXD050599 PXD044729 PXD050893 PXD071366 PXD069398 PXD062859
  PXD069826 PXD055902 PXD067550 PXD067574 PXD056167 PXD068142 PXD072296 PXD076181
- Propionamide (19): PXD023920 PXD028575 PXD031216 PXD043864 PXD047785 PXD018520 PXD045135 PXD047013 PXD025982
  PXD023732 PXD058525 PXD047751 PXD021084 PXD037190 PXD022356 PXD037502 PXD070711 PXD026623 PXD007994
- NEM (5): PXD009592 PXD010970 PXD063019 PXD043619 PXD021661
- MMTS (20): PXD071225 PXD033717 PXD074741 PXD007916 PXD001008 PXD005184 PXD013640 PXD058325 PXD020956 PXD064511
  PXD046331 PXD018918 PXD001304 PXD064872 PXD067028 PXD039922 PXD042662 PXD068077 PXD044230 PXD024912
- none (20): PXD028985 PXD041227 PXD037837 PXD042241 PXD024212 PXD041804 PXD008500 PXD038663 PXD045000 PXD071022
  PXD017154 PXD027182 PXD022629 PXD007860 PXD041578 PXD046853 PXD017918 PXD063219 PXD026068 PXD004233

Truth: the PRIDE record (sample and data processing protocols), read before any run (inputs/truth.tsv with the
reason for every exclusion). Files fetched with pxd (PRIDE MD5 checked) into data:/scratch/kohlbach/alkdbfree3/pxdroot
and converted with the mirror's pinned OpenMS FileConverter recipe (openms-fileconverter-3.7.0-pre-HEAD-2026-11-02-
70cebcd-352217e7).

## Open

- **Default change of the alias budget:** a candidate now (owner's decision; e.g. on in Characterize). Its recall is
  modest (CAM 0.63, Propionamide 0.26) and its two wrong calls were a purified single protein and a record the
  spectra contradict; with the gate on top, one.
- **NEM (B):** no decision possible from public data (5 runs; 3 of 5 called right, no false NEM call in 104 runs).
- **Gate:** harmless in both rounds after the seeable fix; it does its job on wrong budget calls (PXD064872).

## Files

PREREG-alkdbfree3.md, SHA256SUMS, inputs/ (pool, prescreen, draw, reading sheet, reader decisions, truth, candidate
files), scripts/, dev_check/, heldout/ (manifest.tsv, staging_log.tsv, results.json, run.log, runs/<arm>/<pxd>/
alkt.tsv, run.log, status.json; prefetch logs), heldout_runs.tgz (the same as fetched), analysis/secondary.py and
secondary.md, review/ (Kimi and Vibe r1), LOG.md. Staged data: data:/scratch/kohlbach/alkdbfree3/ (pxdroot ~135 GB).
