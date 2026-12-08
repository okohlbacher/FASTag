# PREREG: `-recon_loc_neutral_loss` on fresh phospho data (held-out test of a 1.21 opt-in)

Status: **DRAFT r2, not frozen** (2026-12-08; revised after review, §9). Frozen and run together with
PREREG-recon-loc-detail (tag `prereg/recon-loc-1`; same runs, arms, scorer, `recon-loc/`, `optins-common/`). Scored
once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0.

## 1. The option and the claim

- **Option (shipped, unchanged).** `-recon_loc_neutral_loss` (#226, 1.19.0; `src/FASTagOptions.cpp:303`,
  `src/TagRecon.cpp:152-156, 249-283`, `src/FASTag.cpp:1675`). With `-recon_localize`, for a phosphorylation gap
  (+79.966 Da, less any terminal label, within the flank's tolerance) and a candidate site on S or T, each shifted
  b/y ion also counts at its mass less H3PO4 (97.977 Da). Only `loc_*` of those gaps change; `-delta_out`, the tag
  table and `pep_start` do not.
- **Claim under test (keep/remove).** On public phospho data FASTag never saw, paired per spectrum against the same
  run without the flag (both with `-recon_loc_detail`): more correct unique site calls where the call is hard
  (≥ 2 S/T/Y in the region; N1) and overall (N4); spectra it newly resolves are mostly right (N2); it rarely loses a
  correct call (N3); it does not move true pY sites to S/T (N5); it changes only phospho gaps (N7).
- **Mechanism, not claimed.** A shifted ion less H3PO4 sits where the unshifted ion's water loss sits (+79.966 −
  97.977 = −18.011), so part of any gain may come from ordinary water-loss satellites credited to S/T. No gate here
  separates the two; the claim is about the option's effect on calls, whatever its mix. N5 bounds the harm the
  confound could do to pY.

## 2. Development evidence

`output/wave-2026-12-02/f5-followups/` (`eval_fu.py`, `eval/phos2.txt`), PXD003531 T_NO_02/03/04, 1771 spectra
evaluable against Sage (values reproduced by kimi):

| reference | without NL | with NL (shipped) |
|---|---|---|
| Sage, all unique calls | 0.916 (1269 calls) | 0.932 (1657) |
| Sage, ≥ 2 S/T/Y | 0.870 (661) | 0.864 (832) |
| consensus (Sage = AScore ≥ 20) | 0.968 (962) | 0.990 (1251) |

Correct unique calls 1162 → 1544 (×1.33); in hard regions 575 → 719 (+144) while wrong hard calls rose 86 → 113.
Loss counted on any residue (not shipped) was worse (0.892). Rows changed 1.41-2.11 % of rows, none more than 1 Da
from +79.966; columns 1-11 and the tag TSV identical. True-pY behaviour was not measured in development.

## 3. Data

As PREREG-recon-loc-detail §3: L1 PXD068908 (label-free), L2 PXD068672 (TMTpro), L3 PXD007058 synthetic library
(conditional), NY PXD009449 pY pool (the N5 control), NU PXD068397 (unenriched, reported). Same exclusions, sizing,
eligibility, independent per-scan truth and owner questions.

## 4. Pipeline

`recon-loc/run.sh` (PREREG-recon-loc-detail §4). This prereg compares **NL vs DET** (both with
`-recon_loc_detail`, as in development) and uses NLX (the flag without detail) for integrity only.

## 5. Measures and gates (`recon-loc/score.py`, block `recon_loc_neutral_loss`)

Unit, truth, join (INVALID otherwise) and evaluability as PREREG-recon-loc-detail §5, defined on DET; the NL call is
the NL row at the same index (N7 asserts the same rows and placements). **Per evaluable spectrum and arm one class:**
CU (correct unique), WU (wrong unique), T (tied), N (no call). Studies = L1, L2 (and L3 when in the manifest).

| gate | measure (paired NL vs DET) | threshold | dev |
|---|---|---|---|
| N1 | hard regions (≥ 2 S/T/Y): CU share under NL − under DET | ≥ 300 hard evaluable; pooled ≥ +0.05; each study with ≥ 50 hard evaluable ≥ +0.02 | +144 CU on the hard set (dry run gives the share) |
| N2 | hard spectra tied under DET and unique under NL: share CU | ≥ 30 such spectra; ≥ 0.80 | dry run |
| N3 | CU under DET that are not CU under NL | ≤ 3 % of DET's CU | dry run |
| N4 | CU count NL / DET, all regions | pooled ≥ 1.15 | 1.33 |
| N5 | true pY (NY + the authors' pY) that are CU under DET with an S/T in the region: NL makes a unique S/T call | ≥ 60 such spectra; moved ≤ 8 % | not measured |
| N6 | L3 library, when in the manifest | NL CU ≥ DET CU (a broken L3 join is INVALID; an L3 left out before the freeze is N/A) | none |
| N7 | integrity | NL vs DET: same rows, columns 1-11 and `pep_start` identical, every changed row a phospho gap (label-aware, ±0.1 Da), `tags.tsv` and `-delta_out` byte-identical and non-empty; NLX vs OFF: columns 1-11 identical | identical |

N5's margin: at 60 spectra an 8 % ceiling allows 4 moves; at a true 3 % the chance of more than 4 moves is 0.034,
at a true 15 % the chance of at most 4 is 0.042 (binomial, spectra independent). Reported without a verdict: the full transition tables (all and hard), the
0.99 tier, evidence calibration under NL (the scale shifts: dev evidence ≥ 3 at 0.977), N5 ties that keep Y, the
changed-row share of the NU runs (prevalence, not a gate: N7 already bounds what can change).

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-recon-loc-neutral-loss".
  A default change is not proposed here (it would shift the `loc_evidence` scale).
- **Any fails:** `-recon_loc_neutral_loss` is removed in 1.22.0. No retuning (residues, gate width) on these runs.
- INVALID executions are rerun from scratch.

## 7. Cost

Shared with PREREG-recon-loc-detail §7 (~20-70 GB staging, ≈ 0.5-1 node-hour). The dry run on PXD003531 gives
N1-N3's development values (and N5's, if the dev set holds enough pY); if development already moves > 8 % of true
pY, that goes to the owner before the freeze.

## 8. Review of the draft and changes (2026-12-08)

Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-recon-loc-neutral-loss/` (codex
gpt-6.2-astra, kimi). Both: revise before freezing. Verified and changed:
- **N7 rejected correct TMTpro behaviour** (both; the option subtracts the terminal label, `src/TagRecon.cpp:152-157`):
  label-aware phospho gaps for units and N7.
- **Broken joins dropped a study and could PASS** (both; codex reproduced it): both enriched studies required,
  joins INVALID.
- **N5's denominator included wrong DET calls; scans keyed without the run; ties counted as moves** (both): key by
  run and scan, denominator = DET CU with an S/T rival, moves = unique S/T calls; ≥ 60 spectra.
- **N6 passed vacuously** (both): inclusion from the manifest.
- **N1-N4 compared different subsets; N1 rewarded wrong tie breaks** (both; kimi showed dev wrong hard calls 86 →
  113): paired classes per spectrum; N1 counts correct unique calls; N2 newly resolved accuracy; N3 lost correct
  calls.
- **The water-loss confound was "tested, not assumed" but no gate tested it** (both): the claim is now about the
  effect on calls; the mechanism is not claimed.
- **N8 measured prevalence** (both): reported only.
- **Library truth chosen by FASTag's placement** (codex): authors' per-scan identifications (shared with the detail
  prereg).
