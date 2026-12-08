# PREREG: `-recon_loc_neutral_loss` on fresh phospho data (held-out test of a 1.21 opt-in)

Status: **DRAFT, not frozen** (2026-12-08). Frozen and run together with PREREG-recon-loc-detail (tag
`prereg/recon-loc-1`; same runs, arms and scorer, `recon-loc/`). Scored once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0.

## 1. The option and the claim

- **Option (shipped, unchanged).** `-recon_loc_neutral_loss` (#226, 1.19.0; `src/FASTagOptions.cpp:303`,
  `src/TagRecon.cpp:152-156, 249-283`). With `-recon_localize`, for a phosphorylation gap (+79.966 Da within the
  flank's tolerance) and a candidate site on S or T, each shifted b/y ion is also counted at its mass less H3PO4
  (97.977 Da). Only the `loc_*` columns of those gaps change; `-delta_out` and the tag table do not.
- **Claim under test (keep/remove).** On public phospho data FASTag never saw, compared with the same run without
  the flag (both with `-recon_loc_detail`): more unique site calls where the call is hard (≥ 2 S/T/Y in the region)
  and more correct calls overall (N1, N4), at no material loss of accuracy (N2, N3), without moving true pY sites
  to S/T (N5), and only on phospho gaps (N7, N8).
- **Known confounds, tested not assumed.** A shifted ion less H3PO4 sits where the unshifted ion's water loss sits
  (+79.966 − 97.977 = −18.011), so part of the gain may be "S/T is S/T"; and sulfation passes the gate above
  9.5 mDa tolerance. N5 (true pY) and N6 (synthetic sites) test the first.

## 2. Development evidence

`output/wave-2026-12-02/f5-followups/` (`eval_fu.py`, `eval/phos2.txt`), PXD003531 T_NO_02/03/04, 1771 spectra
evaluable against Sage:

| reference | without NL | with NL (shipped) |
|---|---|---|
| Sage, all unique calls | 0.916 (1269 calls) | 0.932 (1657) |
| Sage, ≥ 2 S/T/Y | 0.870 (661) | 0.864 (832) |
| consensus (Sage = AScore ≥ 20) | 0.968 (962) | 0.990 (1251) |

Correct unique calls 1162 → 1544 (×1.33); unique share of evaluable 0.717 → 0.936. Loss counted on any residue
(not shipped) was worse (0.892). Rows changed 1.4-2.1 % of rows, none more than 1 Da from +79.966; columns 1-11
and the tag TSV identical. True-pY behaviour (N5) was not measured in development.

## 3. Data

As PREREG-recon-loc-detail §3: L1 PXD068908 (label-free), L2 PXD068672 (TMTpro), L3 PXD007058 synthetic library
(conditional), NY PXD009449 pY pool (the N5 control), NU PXD068397 (unenriched, N8). Same exclusions, draw,
eligibility and owner question on PXD068672/PXD068397.

## 4. Pipeline

`recon-loc/run.sh` (PREREG-recon-loc-detail §4). This prereg compares **NL vs DET** (both with
`-recon_loc_detail`, as in development), and uses NLX (the flag without detail) for integrity only.

## 5. Measures and gates (`recon-loc/score.py`, block `recon_loc_neutral_loss`)

Unit, truth and evaluability as PREREG-recon-loc-detail §5. The evaluable spectra are the same in both arms
(columns 1-11, which define the unit, are identical: N7). Studies = L1, L2 (and L3 when included).

| gate | measure (NL vs DET) | threshold | dev |
|---|---|---|---|
| N1 | unique calls in regions with ≥ 2 S/T/Y, NL / DET | pooled ≥ 1.10; each study ≥ 1.05 | 1.26 |
| N2 | unique-call accuracy, ≥ 2 S/T/Y, NL − DET | pooled ≥ −0.02; each study ≥ −0.04 | −0.006 |
| N3 | unique-call accuracy, all, NL − DET | pooled ≥ −0.01 | +0.016 |
| N4 | correct unique calls, NL / DET | pooled ≥ 1.15 | 1.33 |
| N5 | true-pY spectra (NY + confident author pY) right as a unique call under DET and called on S or T under NL | ≥ 30 true-pY spectra; moved ≤ 5 % | not measured |
| N6 | L3 library (if included): unique-call accuracy NL − DET; correct calls NL vs DET | ≥ −0.02; NL ≥ DET | none |
| N7 | integrity | NL vs DET: same header and rows, columns 1-11 identical, every changed row a gap within 0.05 Da of +79.966, `-delta_out` byte-identical; NLX vs OFF: columns 1-11 identical | identical |
| N8 | unenriched NU: changed rows / rows | ≤ 0.2 % and ≤ 1/5 of the enriched runs' share | enriched 1.4-2.1 % |

Reported without a verdict: accuracy at the 0.99 tier, evidence calibration under NL (the scale shifts: dev
evidence ≥ 3 at 0.977), the residue prior, per-study tables.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-recon-loc-neutral-loss".
  A default change is not proposed here (it would shift the `loc_evidence` scale).
- **Any fails:** `-recon_loc_neutral_loss` is removed in 1.22.0. No retuning (e.g. residues, gate width) on these
  runs.
- INVALID executions are rerun from scratch.

## 7. Cost

Shared with PREREG-recon-loc-detail §7 (~36 GB staging, ≈ 0.5 node-hour). The dry run on PXD003531 measures N5 on
development pY first; if development already moves > 5 % of true pY, that goes to the owner before the freeze.

## 8. Review and changes

(to be filled after the adversarial review of this draft)
