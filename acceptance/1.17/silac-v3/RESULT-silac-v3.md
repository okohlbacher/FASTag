# RESULT-silac-v3: held-out test of `-label_format 3` — **Orbitrap: E1 FAIL, E2 PASS, E3 PASS; timsTOF inconclusive; no default change**

Run once and scored once on 2026-12-02 under `PREREG-silac-v3.md` (freeze commit c45b7da3; truth record e4eed8b4
committed before the first held-out run). Frozen binary `silac-v3-5cd7a524` (CI run 46864687603, tarball sha256
af8d6ade…699c, `FASTag.bin` sha256 2f0dd1a3…59b0), frozen command, 109 runs of 19 PXDs on spock (`run_heldout_v3.sh`,
6 runs × 16 threads, niced): **109/109 tasks exit 0**. Scorer `score_silac_v3.py` sha256 4e8e76a5…6af3, truth table
sha256 7578869c…fe73. Outputs: `results/` (endpoints.tsv, per_label.tsv, per_run.tsv, verdict.txt).

## Verdict

| Scope | Conclusive | E1 recall | E2 false-present | E3 vs 1.16 | Verdict |
|---|---|---|---|---|---|
| Orbitrap (10 SILAC PXDs, 66 present pairs, 22 light-only runs) | yes | **FAIL** | PASS | PASS | FAIL (E1) |
| Orbitrap at the pooled thresholds | yes | **FAIL** | PASS | PASS | FAIL (E1) |
| timsTOF (3 SILAC PXDs; owner's rule: < 10) | no | – | – | – | INCONCLUSIVE |
| Pooled | no (timsTOF) | – | – | – | INCONCLUSIVE |

Decision rule (section 5): E1 fails with E2 passing → **format 3 stays opt-in (a reporting aid); no default change.**

## Endpoints (Orbitrap; Wilson 95% intervals)

| Endpoint | Value | Threshold |
|---|---|---|
| E1 recall | 45/66 = **0.682** (0.562–0.782) | class ≥ 0.70; pooled thresholds ≥ 0.80, low ≥ 0.70 |
| E2 false-present | 0/114 = **0.000** (0.000–0.033) | class ≤ 0.08; pooled thresholds ≤ 0.05, high ≤ 0.10 |
| E3 labelled runs correct, v3 vs v1 (1.16 `label_call`) | 18/24 = 0.750 (0.551–0.880) vs 8/24 = 0.333 (0.180–0.533): **+0.417** | ≥ +0.20 |
| E3 light-only false SILAC, v3 vs v1 | 0/22 vs 0/22: **+0.00** | ≤ +0.02 |

E3 paired runs: 10 correct by v3 only, 0 by v1 only (exact two-sided sign test p = 0.002; descriptive).

## Where recall was lost (descriptive)

Per label (Orbitrap; present called / truth present; absent called present / truth absent):

| Label | Recall | False-present | Not assessable among present |
|---|---|---|---|
| Lys4 | 9/9 | 0/35 | – |
| Arg6 | 0/9 | 0/35 | 9 `pro_conversion` |
| Lys8 | 18/24 | 0/22 | 6 `few_features` |
| Arg10 | 18/24 | 0/22 | 6 `few_features` |

- **All 21 misses are not-assessable calls; no truth-present label was called `not_detected`.** Among assessable
  present pairs recall is 45/45.
- **Arg6 (9):** the triplex runs (PXD078938 ×6, PXD079777 ×3) have Arg10 too; the preregistered rule makes Arg6
  `not_assessable pro_conversion` next to a present Arg10 (a known limit, PREREG section 7). Their Arg6 pairs were
  there (pair/decoy ratios 3.2–8.3).
- **Lys8 and Arg10 of PXD087571 (12):** a pSILAC-TMTpro SPS-MS3 Orbitrap Ascend set; FASTag read every MS2 precursor
  of these `.raw` files without a charge (68,336 of 68,336 `no_charge`), so format 3 had no precursor to look up
  (0 features, `few_features`). Format 3 skips precursors without a stated charge by design; this deposit shows
  that rule costs whole runs. (The 1.16 call made no call on them either.)
- Light-only Orbitrap runs: PXD087980 6/6 `none`; PXD088101 and PXD088142 (small runs, 78–1,283 features): 8
  `none`, 4 `no_call few_features`; PXD086824 1 `none`, 3 `few_features` (0 charged precursors; its plexDIA runs have
  no truth). No false label on any light-only run.

## Secondary (descriptive, decide nothing)

- timsTOF (inconclusive): 24 light-only runs (PXD037501 JUN IP, three label-free projects); E2 0/96 false-present;
  four PRM/charge-less runs of PXD086659 gave no call; no timsTOF truth-present pair (PXD057266 is Lys6, not scored:
  format 3 has no Lys6 label; the K+6.0201 shift equals Arg6's).
- Present calls: pair/decoy ratios Lys4 2.9–7.6, Lys8 3.2–12.4, Arg10 3.4–9.9; every present call had basis
  `ms1_pairs` (no `tag_ends` call).
- Runtime: 2,147 s of wall time over 109 runs (max 98 s, max RSS 5.8 GB); MS1 pass mean 1.5 s on `.raw`, 37 s on
  `.d.zip` (second read of the MS1 frames).

## Deviations from the preregistration (with reasons)

- D1 Node and storage: the fetch started on kim, which went down at 11:56; fetch and runs moved to spock. The shared
  Ceph area filled up; the 98 GB fetched there before the warning were moved to spock's local scratch and the fetch
  continued there. Frozen binary, listings and frozen files stayed on Ceph.
- D2 Fetch checksums: PRIDE's checksum field is SHA-1, not MD5; the frozen `fetch_v3.py` compared MD5 and marked
  good files bad. A corrected copy (`fetch_v3_d2.py`) compares by length and re-checked them; all 69 search files and
  109 runs then passed (SHA-1 where PRIDE lists one, size otherwise; sha256 of every file in `fetch-log.tsv`).
- Truth implementation details fixed after reading the search files and before any run (TRUTH-RECORD.md): Proteome
  Discoverer readers, "TMTproK8" counted as Lys8, label derivation for evidence without a label set (no result on
  the four CAR deposits: 24 runs `no_search`, not scored), PXD057266 `other_label`.

## What this means

On fresh public Orbitrap SILAC and label-free runs format 3 made **no false label call** (0/114 absent pairs, 0/22
light-only runs) and called labelled runs correctly far more often than the 1.16 call (0.75 vs 0.33). It failed the
recall endpoint for two reasons, both preregistered behaviour rather than a wrong call: Arg6 next to Arg10 is
deliberately not assessed (proline conversion), and precursors without a stated charge are not looked up (one
TMT-SPS deposit lost all its runs). Format 3 stays opt-in. A next version would need to infer the charge from the
MS1 envelope and tell Arg6 from heavy proline (measured shift, or the y1 of the Arg6 form) — new development and a
new preregistered test on new data; this set is now spent for format 3. timsTOF remains untested (3 eligible SILAC
PXDs, none with a usable truth-present label).
