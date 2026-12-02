# RESULT-alkdbfree2: held-out test of the alias budget (A), resolved alias (B) and immonium gate (G)

Preregistration: PREREG-alkdbfree2.md, frozen 2026-12-02 (branch `prereg/alkdbfree2`, commit 518dd1fb). Scored once
with the frozen scorer (`score.py`, sha256 a78b2984...) on 2026-12-02/03; no re-run, no re-scoring.

## Verdicts

| arm | verdict | why |
|---|---|---|
| **A** alias budget 0.5 | **FAIL** | the margin criterion fails: Wilson lower end 0.722 < 0.75 (20 of 22 calls right, 0.909). Every other criterion met: right CAM + Propionamide calls 0 -> 10 (needed +10), no CAM/Propionamide call on another truth, no CAM/Propionamide confusion, accuracy 0.909 >= 0.85 |
| **B** resolved alias | **FAIL** | right NEM calls 0 -> 2 (needed +4; the NEM stratum shrank to 7 runs); no wrong NEM call; accuracy 12/14 = 0.857 |
| **G** immonium gate 0.15 (ABG vs AB) | **PASS** (safety) | no more wrong calls (2 = 2); 1 right call lost (MMTS PXD017196: Methylthio immonium ion in 0.043 of 258 seeable readings), at most 2 allowed. It removed no wrong call |

No arm passes as a default candidate on benefit: A and B fail by the frozen rule, G is harmless but did nothing useful
here. The options stay opt-in and experimental.

## Endpoints (69 runs, no missing report in any arm)

| arm | called | right | accuracy | Wilson low | right CAM | right Prop | right NEM | wrong CAM/Prop on other | CAM<->Prop | wrong NEM on other | wrong |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 (1.17.0) | 12 | 10 | 0.833 | 0.552 | 0 | 0 | 0 | 0 | 0 | 0 | 2 |
| A | 22 | 20 | 0.909 | 0.722 | 8 | 2 | 0 | 0 | 0 | 0 | 2 |
| B | 14 | 12 | 0.857 | 0.601 | 0 | 0 | 2 | 0 | 0 | 0 | 2 |
| AB | 24 | 22 | 0.917 | 0.742 | 8 | 2 | 2 | 0 | 0 | 0 | 2 |
| ABG | 23 | 21 | 0.913 | 0.732 | 8 | 2 | 2 | 0 | 0 | 0 | 2 |

Truth x call, arm AB: CAM 17 (8 CAM, 1 none, 8 no call: 6 ambiguous, 2 few C spectra); Propionamide 13 (2
Propionamide, 11 ambiguous); NEM 7 (2 NEM, 5 ambiguous); MMTS 12 (7 Methylthio, 1 none, 4 no call); none 20 (3 none,
17 no call). The two wrong calls are the same in every arm, including arm 0: they are calls of none, which no arm
changes (PXD078771, truth CAM: 800 unmodified-C votes, 0 CAM votes, CAM immonium in 0.14 of 73 readings;
PXD028636, truth MMTS: 905 unmodified-C votes, 0 Methylthio votes). Their spectra read unmodified cysteines; the
record's reagent may not have reacted, or the record is wrong. Secondary, not part of the verdict.

## What the held-out data say (secondary)

- **The alias budget is safe and helps:** no CAM or Propionamide call fell on a run of another truth (MMTS 12,
  NEM 7, none 20), and CAM and Propionamide were never confused, as on development data. It turned 0 into 8 CAM and
  2 Propionamide calls. It fails the frozen margin only because 22 calls give a wide interval (20/22 needs a
  Wilson lower end of 0.75, which at that accuracy takes about 33 calls (30 of 33 right: 0.764)).
- **Recall is the weak side:** 8 of 17 CAM and 2 of 13 Propionamide runs called (development: 40 of 74, 5 of 16);
  most of the rest are `ambiguous`.
- **The resolved-alias rule works where NEM runs exist** (2 of 7 called, no false NEM call), but 10 of the 17
  drawn NEM projects had only ion-trap MS2 files (TMT SPS-MS3) and the class had no spare projects.
- **The gate** judged 18 reagent calls (17 pass, 1 veto, 1 not assessable) and vetoed one right MMTS call: for
  Methylthio the immonium ion (122.009) is rarely seen even when the reagent is there (0.043 here; 0.43 to 0.81 on
  development runs), so 0.15 is too strict for that form.

## Deviations from the preregistration

1. **Storage** (before any run was chosen or tagged): the Ceph quota realm /ceph/ibmi/abi was full (43-51 GB free
   against pxd's 50 GB margin), so the first prefetch was refused for ~80 projects and the first staging attempt
   was stopped before it recorded anything (kept in /ceph/ibmi/abi/oliver/alkdbfree-20261202/heldout/attempt1/).
   Staging used the same pxd tool with `PXD_ROOT=/scratch/kohlbach/alkdbfree/pxdroot` on dax: same PRIDE MD5 check
   (pxd verify ok for all 90 first files), same pinned converter recipe. Only the storage location differs.
2. **Prefetch** (not in the frozen protocol, no effect on the choice): the first candidate file of every project
   was fetched and converted in 4 parallel lanes before stage.py ran; stage.py then made every choice by the frozen
   rule.
3. **Gateway outage** (~17:40-20:30): staging kept running on dax; no step was repeated or changed.
4. **Set size:** 69 runs, not 95 (CAM 17, Propionamide 13, NEM 7, MMTS 12, none 20). Projects without a qualifying
   run were replaced by rule while spares lasted (CAM 3, MMTS 3, none 4); Propionamide and NEM had none left. Most
   non-qualifying files were ion-trap MS2 (staging_log.tsv).

## Files

manifest.tsv (69 runs, mzML sha256), staging_log.tsv (169 files tried), run.log, results.json (calls and endpoints),
runs/<arm>/<pxd>/alkt.tsv and run.log (345 runs, all rc 0). Frozen binary
/ceph/ibmi/abi/oliver/fastag-bench/fastag/alkdbfree2-00696ec3/ (FASTag.bin sha256 92718ab7...).
