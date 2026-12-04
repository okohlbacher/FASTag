# RESULT-silac-v5: held-out test of `-label_format 4` with the MS1 check — **Orbitrap: E1 PASS (class; 0.795, below the pooled 0.80), E2 PASS, E3 FAIL; timsTOF inconclusive; no default change**

Run once and scored once on 2026-12-04 (22:43-22:47 CET run, scored 22:48) under `PREREG-silac-v5.md` (freeze commit
fe46bcea, tag `prereg/silac-v5`; truth record 2c6423c3 committed before the first held-out run). Frozen binary
`silac-v5-0a33b1af` (CI run 47399454695, tarball sha256 d9227802…a857, `FASTag.bin` sha256 a28deb1c…8016), frozen
command (`-label_format 4`), 195 runs of 34 PXDs on dax (`run_heldout_v5.sh`, 6 runs x 16 threads, niced). Scorer
`score_silac_v5.py` sha256 a77b8cbd…c1ae7, truth table sha256 d85f361e…b49b. Outputs: `heldout/results/`
(endpoints.tsv 434642a9…, per_run.tsv d4e6307d…, per_label.tsv, secondary.tsv, verdict.txt f9c94189…).

**Tasks: 177/195 exit 0; 18 failed**, all timsTOF label-free runs (inconclusive class; on a light-only run a failure is
no SILAC call): 12 dia-PASEF refusals (exit 11; PXD081773 x6, PXD082795 x6) and 6 PXD083139 `.d.zip` without
`analysis.tdf` (exit 3). Every Orbitrap task succeeded.

## Verdict

| Scope | Conclusive | E1 recall | E2 false-present | E3 vs 1.16 | Verdict |
|---|---|---|---|---|---|
| Orbitrap (10 SILAC PXDs listed, 44 present pairs, 124 light-only runs) | yes | PASS | PASS | **FAIL** | FAIL (E3) |
| Orbitrap at the pooled thresholds | yes | **FAIL** (0.795 < 0.80) | PASS | **FAIL** | FAIL (E1, E3) |
| timsTOF (1 SILAC PXD) | no | – | – | – | INCONCLUSIVE |
| Pooled | no | – | – | – | INCONCLUSIVE |

Decision rule (section 5): E2 passes, E3 fails (and E1 at the pooled thresholds) → **format 4 stays opt-in (a
reporting aid); no default change.** #218 is merged as the opt-in, experimental `-label_format 4` (owner's order).

## Endpoints (Orbitrap; Wilson 95 % intervals)

| Endpoint | Value | Threshold |
|---|---|---|
| E1 recall | 35/44 = **0.795** (0.655-0.888) | class >= 0.70 PASS; pooled >= 0.80, low >= 0.70: FAIL |
| E2 false-present | 10/527 = **0.019** (0.010-0.035) | <= 0.05, high <= 0.10: PASS |
| E3 labelled runs correct, v4 vs v1 | 17/19 = 0.895 vs 3/19 = 0.158: **+0.737** | >= +0.20 |
| E3 light-only false SILAC, v4 vs v1 | 5/124 = 0.040 (0.017-0.091) vs 0/124: **+0.040** | <= +0.02 → **FAIL** |

timsTOF (inconclusive, secondary): recall 6/6, false-present 0/84, labelled 3/3 vs 0/3, light-only 0/18 vs 0/18.

## What the MS1 check did (secondary; decides nothing)

**The tag-end path made no call on the held-out set**, so the MS1 check changed no call here: the v5 question it
was built for (heavy-only calls without MS1 support) did not arise in this sample. Its values (Orbitrap, per label):
truth-present 44/44 `pass`; truth-absent 8 `pass`, 197 `fail`, 322 `few`; other-label (PXD079779, 15N) 0 `pass`.
The 8 absent `pass` are Lys8/Arg10 on the four PXD066402 runs below (light partners).

## The false and missed calls (descriptive; not re-scored)

All 10 false-present pairs and all 5 false SILAC calls are by MS1 pairs (basis `ms1_pairs`):

- **PXD066402 T9, T10, T13, T14** (light-only by truth; 4 of the 5 false SILAC calls, 8 of the 10 false pairs):
  Lys8 and Arg10 `present` with 4,183-6,444 pairs against 874-1,116 decoys (ratio 4.7-5.8), median measured shifts
  **8.01407-8.01411 and 10.00827-10.00830 Da** (Lys8 8.01420, Arg10 10.00827), the Arg10 y1 check passing on all
  four. The deposited PD searches were configured for Lys4 and Arg6 only, so Lys8 and Arg10 count as absent by the
  frozen rule ("the search could not see L"; v5-b covers only searches that name no label at all). The project's two
  other runs (T11, T16) are Lys4/Arg6 mixes by truth. Whether these runs carry a heavy channel the search did not
  look for cannot be decided from the deposit.
- **PXD084070 Blank-2** (label-free, a blank run): Lys4 `present`, 1,713 pairs against 801.5 decoys (ratio 2.14, at the
  threshold 2), rate 0.0085, median shift 4.0289 Da (Lys4 4.0251; 3.8 mDa off), heavy fraction 0.82. A false call.
- **PXD067415 OT_..._15** (mixed Lys8+Arg10 by truth): Lys4 `present` (514 pairs vs 213 decoys, ratio 2.4), truth
  share 0.0047 (absent just below the 0.005 line). The run's E3 call is wrong for this extra label.

Recall misses (9 of 44): **all 9 are true pairs that the y1 check stopped** (`y1_check fail`): Arg10 in PXD068487
Mix1-4 (822-1,425 pairs, ratio 6-10, shift 10.0083 Da) and PXD067012 R1/R2 (5,144-5,167 pairs), Arg6 in PXD066753
Seq76083 (9,203 pairs) and PXD066402 T11, Lys8 in PXD066763 R01_A (shift median 8.0101 Da). Per label (Orbitrap): Lys4 8/8 (2/136 false), Arg6 9/11
(0/132), Lys8 11/12 (4/130), Arg10 7/13 (4/129).

## Deviations from the preregistration

- **D1 (fetch procedure):** the group mirror's Ceph quota realm had 93 GB free for 260 GB; the same `pxd get`/`stage`
  of the same named files ran with a private pxd root on dax scratch (TRUTH-RECORD.md). Content and checks unchanged
  (246/246 sizes match; PRIDE MD5 checked by pxd; sha256 in `fetch-log.tsv`).
- Truth readers added before any run, as the prereg allows (TRUTH-RECORD.md: PEAKS psm.csv, PD 2.1 .msf,
  msmsScans.txt excluded; PXD079779 other_label).
- None else. Nothing was tuned after unblinding.

## Runtime

1,332 s CPU-wall summed over 195 tasks (max 48 s), max RSS 5.1 GB; 4 min wall for the set at 6 x 16 threads.

## What this means

On fresh data format 4 kept false labels low (0.019) and called labelled runs correctly far more often than the
1.16 call (0.89 vs 0.16), but it fails E3 again (5 false SILAC calls on 124 light-only runs) and misses the pooled
recall threshold by one pair. The MS1 check of the heavy-only path, the reason for this round, had nothing to act on:
the tag-end path did not fire. The failures sit elsewhere: (1) MS1-pair calls of labels a deposit's search did not
look for (PXD066402, 4 runs; the truth may be wrong, as in v4), (2) one MS1-pair call at the decoy-ratio threshold on
a blank run, and (3) a y1 check that stops true Orbitrap pairs (all 9 misses). Format 4 stays opt-in. This
held-out set is now spent. Leads for any next version (new development data only): the y1 check on Orbitrap HCD
(true pairs failing it), a margin above the decoy ratio 2 or a shift-median test against the label's exact mass
(the blank run's Lys4 median is 3.8 mDa off), and a truth rule for searches that see only some labels of a design.
