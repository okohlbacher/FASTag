# PREREG: `-gap_groups` at a wide gap window (held-out test of a 1.21 opt-in)

Status: **WITHDRAWN: option removed** (owner decision 2026-12-08, §7 (a): `-gap_groups` is removed in 1.22.0
without a test; `data/cli/removed-options.tsv`, CHANGELOG "Removed"). Never frozen, never run; kept as the record
of the evidence for the removal (§1: a no-op at every default with the default chemistry). `gap-groups/run.sh` would
now stop with exit code 6 (the option is unknown), so it refuses to start. Earlier status: DRAFT r2, not frozen
(2026-12-08; revised after review, §9), recommending removal without a test (§7 a). No held-out RAW has been fetched and no FASTag run of a held-out project exists. Frozen
together with PREREG-extension-da-stop (shared runs) when the tag `prereg/gap-groups-1` names a commit that holds
this file, `gap-groups/` with `runs.tsv` and `FROZEN.sha256`, and `optins-common/`. Scored once; later changes are
dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0. An earlier draft (`output/wave-2026-12-02/gap-spellings/PREREG-gap-groups.md`) was never frozen or run;
its main set relied on `-gaps_da on`, removed in 1.21, so this one replaces it.

## 1. The option, where it can act, and the claim

- **Option (shipped, unchanged).** `-gap_groups` (flag since 1.21; `src/FASTagOptions.cpp:101`,
  `src/FASTagger.cpp:688-722`). A one-gap edge spells the two residues of a mass gap with at most 8 spellings
  (`MAX_GAP_SPELLINGS`); with the flag the budget never splits an isobaric group (AD/GE): at most 10 spellings. The
  same loop sets the rows, the graph's spelling count (E-values) and `Reach` (seed counts).
- **Where it can act** (enumeration of all 190 residue pairs under the code's rule, verified by both reviewers).
  Gap window half-width = ppm × 10⁻⁶ × (upper peak m/z) × fragment charge. The budget binds from 0.0238 Da and splits
  an isobaric group from **0.4738 Da** (0.4864 with TMT/iTRAQ on K). At 20 ppm that needs m/z × z ≥ 23,691, which
  bottom-up fragments do not reach; at a Da tolerance there are no gap edges (`effectiveGaps`,
  `src/FASTagger.h:160`; `-gaps_da` removed in 1.21). So **with the default chemistry the flag is a no-op at every
  default.** Exception: a fixed modification that makes two residues isobaric (e.g. `Deamidated (N)` fixed: N = D)
  lowers the split threshold to 0.018 Da, reachable at 20 ppm near m/z 910 (codex). The only regime where it acts
  with the default chemistry is a wide ppm window, e.g. ion-trap MS2 at `-uniform_tolerance -fragment_tolerance 600
  -fragment_tolerance_unit ppm` (as `test/gap_groups_cli_test.sh`; splits from m/z × z ≈ 790). The help text's "ppm
  at high m/z and fragment charge 2+" overstates the realistic case; corrected in 1.22 whatever the decision.
- **Claim under test (keep/remove).** In that regime, on public ion-trap data FASTag never saw, the flag
  (a) keeps isobaric respellings that the budget dropped and that agree with the authors' peptide more often than it
  loses such respellings (S1); (b) does not lower tag agreement or raise chance agreement beyond small margins (A1-A3,
  C1); (c) is a no-op at the defaults (I1, I2).
- **What a pass shows.** That the option is correct and harmless where it acts, in an unusual setting. It does not
  show that anyone needs it; development found no agreement gain (§2).

## 2. Development evidence

PR #208 (merged d2997dce, 2026-12-02; 1.18.0), flag in 1.21. `output/wave-2026-12-02/gap-spellings/LOG.md`,
`dev-cptac/paired_summary.tsv`:
- Gate (kim): 0 rows changed on four 20 ppm cases and on the 0.5 Da case at defaults.
- CPTAC dev (300 runs, 0.5 Da with the old `-gaps_da on`): top-1/5/25 unchanged (.57077/.83217/.93612); chance
  unchanged; top-25 tag set changed in 1.6 % of spectra; identified spectra agreeing at N = 25 only with the flag 34,
  only without 35; **iso_gain 76 vs iso_loss 8** (84 events in 300 runs, 0.28 per run; zero in 234 runs).
- Pandey (ppm): 0 rows changed in 3.37 M MS2.
- **The 600 ppm regime has no development numbers.** A pilot on development data (§3.3) sizes the held-out set.

## 3. Data

### 3.1 Held-out runs

The ion-trap runs of PREREG-extension-da-stop §3 (S1-S4; same exclusions, eligibility, draw and author truth), plus
further runs if the pilot asks for them: the next eligible runs of S1-S4 in that prereg's draw order (positions
interleaved between the drawn ones by the same spread rule on the remaining runs), then the gap-groups reserves
**PXD051905** (Velos, 12 RAWs, 1.2 GB, mzid) and **PXD073280** (Elite, 36 RAWs, 9.7 GB, Mascot + Percolator), each
passing the same eligibility checks. Sharing runs with the extension test is acceptable because both are frozen
before any shared RAW is fetched, read different arms, and neither option's development saw the data.

### 3.2 Excluded

PXD001945 and PXD000561 (all runs: dev and the gaps-da held-out H), the gaps-da held-out L and G runs (PXD000865,
PXD060978, PXD067416, PXD077995), PXD060724, the gate inputs (PXD003531, PXD004541, PXD040407, PXD014764,
PXD010783), the repo fixture `Ecoli_MS2_small.mzML`, and the run-record rule of PREREG-extension-da-stop §3.

### 3.3 Pilot and sizing (development data only, before the freeze)

The 12 CPTAC dev runs of `output/ext151/dev-cptac.txt` (ITMS), arms W0/W1, Tabb truth, scored by `score.py` in
pilot mode. `r` = events (gain-only + loss-only spectra) per run. Held-out size `n = max(30, ceil(50 / r))` runs.
50 events give the one-sided sign test at α = 0.05 a power of 0.86 / 0.97 / 0.997 at a true gain share of 0.70 /
0.75 / 0.80 (critical 32 of 50). If `n > 64` (r < 0.78), the test is **infeasible**: the pilot result goes to the
owner before the freeze, with the recommendation §7 (a). The pilot's numbers go to §9 and do not move thresholds.

## 4. Pipeline (`gap-groups/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The 1.21.x release frozen for PREREG-extension-da-stop (same sha256).
- **Arms** (each run; `-threads 16 -no_progress -max_tags 25 -census_out auto -qc_out qc.tsv`):

| arm | options | role |
|---|---|---|
| W0 / W1 | `-uniform_tolerance -fragment_tolerance 600 -fragment_tolerance_unit ppm` / + `-gap_groups` | the test |
| D0 / D1 | defaults / + `-gap_groups` | I1: byte-identical |
| P0 / P1 | defaults / + `-gap_groups`, on the four FTMS control runs of PREREG-extension-da-stop (C1) | I2: byte-identical |

- **Execution.** As PREREG-extension-da-stop §4 (frozen hashes checked, INVALID on any failure, `PREREG_DONE`).
  `/usr/bin/time` records CPU per arm. A manifest holds either pilot rows only or held-out + 4 control rows.

## 5. Measures and gates (`gap-groups/score.py`, `optins-common/common.py`)

Truth, join check (INVALID otherwise) and unit as PREREG-extension-da-stop §5 (author PSMs, first 25 rows per truth
scan, I = L, either direction). top-N = some of the first N rows agrees; chance-N = against the peptide of the scan
half the list away. **Isobaric respelling** (the development definition, `work/bench-harness-gapgroups/evaluators/
gap_groups.py`): the same letters except one adjacent pair replaced by an isobaric partner pair (AD↔GE, AS↔GT, AV↔GL,
AN↔GQ, LS↔TV, NT↔QS, DT↔ES, LN↔QV, DL↔EV, AY↔FS, DQ↔EN, CV↔MQ, HY↔NW; either order; CAM C). **Per identified
spectrum one class:** gain (a W1-only top-25 tag agrees with the peptide and is a respelling of a W0 top-25 tag),
loss (the reverse), both, neither.

| gate | measure (pooled over runs, W1 − W0) | threshold | dev |
|---|---|---|---|
| A1-A3 | top-1, top-5, top-25 | ≥ −0.002, ≥ −0.001, ≥ −0.0005 | 0, 0, 0 |
| C1 | chance-5, chance-25 | ≤ +0.001, ≤ +0.002 | 0, 0 |
| S1 | gain-only vs loss-only spectra | ≥ 25 events (fewer: **not decidable**); gain > loss; one-sided exact sign test p < 0.05; every study with ≥ 5 events has gain ≥ loss | 76 vs 8 |
| I1 | D0 vs D1 `tags.tsv`, census, qc | byte-identical and non-empty on every run | 0 rows changed |
| I2 | P0 vs P1 | byte-identical and non-empty | 0 rows changed |
| I3 | W0 vs W1 | ≥ 1 (spectrum, tag) in W1 not in W0 over the whole files (the regime is real) | CLI test |

The A/C margins are point gates as in the earlier draft: they bound a net loss of 0.05-0.2 % of truth scans, which
the flag (it only adds spellings within one group) cannot exceed without a defect. Reported without a verdict: rows
and spectra changed in the top 25, CPU W1/W0, per-study classes, "both" spectra.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README name the regime and "validated by
  PREREG-gap-groups"; the help text is corrected.
- **Any gate fails, S1 not decidable, or the pilot infeasible:** not validated; `-gap_groups` is removed in 1.22.0.
  Removal changes no output at the defaults with the default chemistry.
- INVALID executions are rerun from scratch.

## 7. Decision for the owner, before the pilot

Both reviewers recommend not spending the test. Options: **(a)** remove the flag in 1.22.0 without a test (no
default output changes); **(b)** hard-wire whole groups on and drop the flag (changes output only at wide ppm
windows and under isobar-making fixed modifications such as fixed `Deamidated (N)`, so not "provably identical"
for every invocation); **(c)** run the pilot, then this test if feasible. Recommendation: **(a)**.

## 8. Cost and staging

- **Staging:** none beyond PREREG-extension-da-stop if `n ≤ 30`; up to ~45 GB more (further S1/S4 runs at ~1 GB,
  PXD051905 1.2 GB, PXD073280 9.7 GB) at `n = 64`.
- **Node time** (dax, 8 lanes × 16 threads): 4 arms per run at 2-7 s (dev: 2.2 s without gaps, 6.7 s with gaps on
  22k ITMS MS2 at 8 threads); 30-64 runs → **< 1 node-hour**. Pilot: ~15 min.

## 9. Review of the draft and changes (2026-12-08)

Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-gap-groups/` (codex gpt-6.2-astra,
kimi). Both: revise before freezing; both recommend removal unless a use case exists. Verified and changed:
- **S1 measured a different event than the dev 76/8** (both): the development respelling definition is ported.
- **One spectrum counted as gain and loss** (both): one class per spectrum; "both" is reported, not tested.
- **Pilot events could enter the held-out S1** (both): pilot and held-out manifests are scored apart.
- **Bad joins became FAIL/NOT_DECIDABLE; vacuous identity checks; missing controls passed** (both): join check →
  INVALID, non-empty identity, exactly 4 controls.
- **The sizing rule was not a power calculation** (both): 50 expected events (power 0.86-0.997), feasibility cap
  64 runs, minimum evidence 25 events, per-study consistency.
- **"No-op at every default" is false under isobar-making fixed modifications** (codex): stated (§1, §7 b).
- **Reported measures missing; I3 read only the top 25; runner paths, hashes** (both): fixed.
- **Exclusion rule excluded the candidates themselves** (kimi): run records only (shared with the extension prereg).

Kept, with reason: point margins for A/C (bounded, not powered; the flag's mechanism cannot move them far).
