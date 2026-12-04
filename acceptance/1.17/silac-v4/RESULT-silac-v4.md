# RESULT-silac-v4: held-out test of `-label_format 4` — **Orbitrap: E1 PASS, E2 PASS, E3 FAIL; timsTOF inconclusive; no default change**

Run once and scored once on 2026-12-02 under `PREREG-silac-v4.md` (freeze commit 46bb01ac; truth record ad045572
committed before the first held-out run). Frozen binary `silac-v4-2a29d9c9` (CI run 46948063949, tarball sha256
8827b33f…3f16, `FASTag.bin` sha256 16c4d1dc…41e1), frozen command (`-label_format 4`), 86 runs of 16 PXDs on spock
(`run_heldout_v4.sh`, 6 runs × 16 threads, niced). Scorer `score_silac_v4.py` sha256 e9850023…a9a7, truth table sha256
297bb565…76fb. Outputs: `results/` (endpoints.tsv, per_label.tsv, per_run.tsv, verdict.txt).

**Tasks: 73/86 exit 0; 13 failed**, all on runs the endpoints do not score: 7 raw-DIA refusals (exit 11; PXD070854 ×6,
PXD073468 HF D01; all `no_search`) and the 6 PXD084305 runs (exit 3: "holds no .d directory with analysis.tdf", a
deposit FASTag cannot open; timsTOF label-free, inconclusive class).

## Verdict

| Scope | Conclusive | E1 recall | E2 false-present | E3 vs 1.16 | Verdict |
|---|---|---|---|---|---|
| Orbitrap (10 SILAC PXDs listed, 27 present pairs, 27 light-only runs) | yes | PASS | PASS | **FAIL** | FAIL (E3) |
| Orbitrap at the pooled thresholds | yes | PASS | PASS | **FAIL** | FAIL (E3) |
| timsTOF (no eligible SILAC PXD) | no | – | – | – | INCONCLUSIVE |
| Pooled | no | – | – | – | INCONCLUSIVE |

Decision rule (section 5): E3 fails with E2 passing → **format 4 stays opt-in (a reporting aid); no default change.**

## Endpoints (Orbitrap; Wilson 95% intervals)

| Endpoint | Value | Threshold |
|---|---|---|
| E1 recall | 27/27 = **1.000** (0.875–1.000) | ≥ 0.80, low ≥ 0.70 |
| E2 false-present | 4/139 = **0.029** (0.011–0.072) | ≤ 0.05, high ≤ 0.10 |
| E3 labelled runs correct, v4 vs v1 | 12/14 = 0.857 (0.601–0.960) vs 1/14 = 0.071: **+0.786** | ≥ +0.20 |
| E3 light-only false SILAC, v4 vs v1 | 2/27 = 0.074 (0.021–0.234) vs 0/27: **+0.074** | ≤ +0.02 → **FAIL** |

E3 paired runs: 11 correct by v4 only, 0 by v1 only (exact sign test p = 0.001; descriptive).

## The false calls (descriptive)

Orbitrap, 4 false-present pairs on 4 runs, all Lys8; Arg6, Arg10 and Lys4: 0 false.

- **PXD076071 FL0032195, FL2001670** (light-only by truth; the two false SILAC calls of E3): Lys8 `present` by **tag ends**
  (basis `tag_ends`: format-2 Lys8 share 0.98 on 483 K ends and 0.86 on 136; Wilson low 0.96 and 0.79), not by MS1
  pairs (pair/decoy 1.09 and 1.13). The truth search for these runs (MaxQuant `msms_cell_size_system.txt`) has no
  label in its modifications, so by the frozen rule every label is absent; the tag ends say almost every K-terminal
  tag ends in K+8. Whether these cells were Lys8-labelled (a search configured without the label) or the tag-end path
  is wrong cannot be decided from the deposit; it is not re-scored.
- **PXD073468 20204_01_LH, 20205_01_LHM** (Orbitrap pSILAC-TMT; the two labelled runs v4 got "wrong"): Lys8 `present`
  by MS1 pairs (2,550/311 and 1,899/243 pairs/decoys; median measured shift **8.0142 Da**, exactly Lys8); the truth
  (FragPipe psm.tsv without its params) saw only Arg10 (and Arg6): K-terminal labels appear as a combined TMTpro+K8
  modification (312.22 Da) that the truth reader does not recognise as Lys8, so Lys8 is absent by the frozen rule. In
  v3 the same pattern was found in the Proteome Discoverer export of another pSILAC-TMT deposit and fixed before the
  run; here it was not seen before the run. Not re-scored.
- timsTOF (inconclusive): Arg6 `present` on 3 of 18 label-free PXD084776 runs (803/361, 796/334.5, 728/324; median
  shifts 6.0170–6.0174 Da, just on the Arg6 side of the guard's midpoint 6.01697 Da). Pair/decoy ratios of 2.1–2.4 on
  label-free timsTOF runs: above the development maximum (1.68).

## Secondary (descriptive)

- Per label (Orbitrap): Lys4 none present (0/42 false), Arg6 1/1 (0/41 false), Lys8 12/12 (4/29 false), Arg10
  14/14 (0/27 false). Charge inference: 13 runs carried inferred-charge features.
- Runtime: 1,045 s wall over 86 runs (max 103 s, max RSS 6.2 GB).
- Unscored runs (`no_search`): PXD073558, PXD073555, PXD071779, PXD070854 and 4 of PXD073468 (TRUTH-RECORD.md).

## Deviations from the preregistration

None. (Task failures on raw DIA and on an unreadable `.d.zip` are counted as the prereg says; none is a scored run.)

## What this means

On fresh Orbitrap data format 4 found every truth-present label (27/27) and kept the false-label rate at 0.029,
both inside the preregistered limits, and it called labelled runs correctly far more often than the 1.16 call (0.86
vs 0.07). It failed E3 on its light-only half: two label-free-by-truth runs were called Lys8 through the heavy-only
tag-end path, not through MS1 pairs. Format 4 stays opt-in. Two leads for any next version, both new development:
the tag-end heavy-only path fires on runs whose truth search saw no label (it needs an MS1 check of its own, e.g. heavy
precursors without light partners), and the label-free timsTOF Arg6 pair/decoy ratios on PXD084776 (2.1–2.4) exceed
the development range. This held-out set is now spent for format 4.
