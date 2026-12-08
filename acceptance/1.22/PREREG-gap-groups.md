# PREREG: `-gap_groups` at a wide gap window (held-out test of a 1.21 opt-in)

Status: **DRAFT, not frozen** (2026-12-08). No held-out RAW has been fetched and no FASTag run of a held-out project
exists. Frozen when the tag `prereg/gap-groups-1` names a commit that holds this file, `gap-groups/` with `runs.tsv`
filled (§3) and `SHA256SUMS`. Scored once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0. An earlier draft (`output/wave-2026-12-02/gap-spellings/PREREG-gap-groups.md`) was never frozen or run;
its main set relied on `-gaps_da on`, removed in 1.21, so it is replaced by this one.

## 1. The option, where it can act, and the claim

- **Option (shipped, unchanged).** `-gap_groups` (flag since 1.21; `src/FASTagOptions.cpp:101`,
  `src/FASTagger.cpp:688-722`). A one-gap edge spells the two residues of a mass gap with at most 8 spellings
  (`MAX_GAP_SPELLINGS`); with the flag, the budget never splits an isobaric group (AD/GE): at most 10 spellings.
  The same loop sets the rows, the graph's spelling count (E-values) and `Reach` (seed counts).
- **Where it can act.** Gap window half-width = ppm × 10⁻⁶ × (upper peak m/z) × fragment charge. Enumerating all
  residue pairs (CAM C; I = L) under the code's rule: the budget binds from 0.024 Da but splits an isobaric group
  only from **0.474 Da** (0.486 with TMT/iTRAQ on K). At 20 ppm that needs m/z × z ≥ 23,690, which genuine
  fragments never reach. At a Da tolerance there are no gap edges (`effectiveGaps`, `src/FASTagger.h:160`; `-gaps_da`
  removed in 1.21). So **at every default the flag is a no-op**; the only regime where it acts is a wide ppm window,
  e.g. ion-trap MS2 at `-uniform_tolerance -fragment_tolerance 600 -fragment_tolerance_unit ppm`
  (as `test/gap_groups_cli_test.sh`). The help text's "ppm at high m/z and fragment charge 2+" overstates the
  realistic case; corrected in 1.22 whatever the verdict.
- **Claim under test (keep/remove).** In that regime, on public ion-trap data FASTag never saw, the flag (a) keeps
  isobaric spellings the budget dropped, and they agree with the authors' peptide more often than the spellings it
  displaces (S1); (b) does not lower tag agreement or raise chance agreement (A1-A3, C1); (c) is a no-op at the
  defaults (I1, I2).
- **What a pass shows.** That the option is correct and harmless where it acts. It does not show that anyone needs
  it; development found no agreement gain (§2). Alternatives the owner may prefer to a test (§7).

## 2. Development evidence

PR #208 (merged d2997dce, 2026-12-02; 1.18.0), flag in 1.21. `output/wave-2026-12-02/gap-spellings/LOG.md`:
- Gate (kim): 0 rows changed on four 20 ppm cases and on the 0.5 Da case at defaults.
- CPTAC dev (300 runs, 0.5 Da with the old `-gaps_da on`): top-1/5/25 unchanged (.57077/.83217/.93612); chance
  unchanged; AUC −0.00002; top-25 tag set changed in 1.6 % of spectra; identified spectra agreeing at N = 25 only
  with the flag 34, only without 35; **iso_gain 76 vs iso_loss 8** (sign test p = 2.5e-15).
- Pandey (ppm): 0 rows changed in 3.37 M MS2.
- **The 600 ppm regime has no development numbers.** A pilot on development data (§3.3) sizes the held-out set.

## 3. Data

### 3.1 Held-out runs

The ion-trap set of PREREG-extension-da-stop §3 (S1-S4, same exclusion rule, same draw, same author truth), plus
more runs if the pilot asks for them (§3.3): the next eligible runs of those studies in the draw order, then the
gap-groups reserves **PXD051905** (Velos, 12 RAWs, 1.2 GB, mzid) and **PXD073280** (Elite, 36 RAWs, 9.7 GB, Mascot +
Percolator), each passing the same eligibility checks (ITMS MS2, ≥ 300 author PSMs per run, scan mapping).
Sharing the runs with the extension test is deliberate (one staging, both options untested there); the two tests
read different arms and neither option's development saw the data.

### 3.2 Excluded

PXD001945 and PXD000561 (all runs: dev and the gaps-da held-out H), the gaps-da held-out L and G runs (PXD000865,
PXD060978, PXD067416, PXD077995), the gate inputs (PXD003531, PXD004541, PXD040407, PXD014764, PXD010783), the repo
fixture `Ecoli_MS2_small.mzML`, and the blanket rule of PREREG-extension-da-stop §3.

### 3.3 Pilot and sizing (development data only, before the freeze)

The 12 CPTAC dev runs of `output/ext151/dev-cptac.txt` (ITMS), arms W0/W1 of §4, Tabb truth. `r` = discordant
spectra (iso_gain + iso_loss) per run. Held-out size `n = max(30, ceil(30 / r))` runs, at most 64. If `r < 30/64`
(fewer than ~0.47 events per run), the test cannot reach S1's floor: the pilot result goes to the owner before the
freeze, and the recommendation is §7 (a) or (b). The pilot's numbers are recorded in §8 and do not move thresholds.

## 4. Pipeline (`gap-groups/run.sh`, frozen)

- **Binary.** The 1.21.x release frozen for PREREG-extension-da-stop (same sha256).
- **Arms** (each run; `-threads 16 -no_progress -max_tags 25`):

| arm | options | role |
|---|---|---|
| W0 / W1 | `-uniform_tolerance -fragment_tolerance 600 -fragment_tolerance_unit ppm` / + `-gap_groups` | the test |
| D0 / D1 | defaults / + `-gap_groups` | I1: byte-identical |
| P0 / P1 | defaults / + `-gap_groups`, on the four FTMS control runs of PREREG-extension-da-stop (C1) | I2: byte-identical |

  `-census_out auto -qc_out qc.tsv` are written in every arm (the CLI test's identity files).
- **Execution.** As PREREG-extension-da-stop §4 (`run.sh <FASTag> <new dir>`, INVALID on any failure,
  `inputs.sha256`, `PREREG_DONE`). `/usr/bin/time` records CPU per arm (reported).

## 5. Measures and gates (`gap-groups/score.py`)

Truth and unit as PREREG-extension-da-stop §5 (author PSMs, first 25 rows per truth scan, I = L, either direction).
top-N = some of the first N rows agrees; chance-N = against the peptide of the scan half the list away.
**Isobaric respelling:** two rows of a spectrum with the same `charge`, `nterm_mass`, `cterm_mass` and `length`,
different `tag`, and residue masses summing to the same value within 0.001 Da. **iso_gain:** an identified spectrum
whose W1 top-25 holds an agreeing tag that W0's top-25 lacks, and that tag is an isobaric respelling of a W0 top-25
row; **iso_loss** the reverse.

| gate | measure (pooled over runs, W1 − W0) | threshold | dev |
|---|---|---|---|
| A1-A3 | top-1, top-5, top-25 | ≥ −0.002, ≥ −0.001, ≥ −0.0005 | 0, 0, 0 |
| C1 | chance-5, chance-25 | ≤ +0.001, ≤ +0.002 | 0, 0 |
| S1 | iso_gain vs iso_loss | iso_gain > iso_loss, one-sided exact sign test p < 0.05; **< 15 discordant spectra = not decidable** | 76 vs 8 |
| I1 | D0 vs D1 `tags.tsv`, census, qc | byte-identical on every run | 0 rows changed |
| I2 | P0 vs P1 | byte-identical | 0 rows changed |
| I3 | W0 vs W1 | ≥ 1 run with a (spectrum, tag) in W1 not in W0 (the regime is real) | CLI test |
| I4 | join | ≥ 300 truth scans per run, ≥ 50 % with a W0 row | |

Reported without a verdict: rows changed, spectra whose top-25 set changed, CPU W1/W0, per-study tables.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README name the regime and "validated by
  PREREG-gap-groups"; the help text is corrected.
- **Any gate fails, or S1 not decidable:** not validated; `-gap_groups` is removed in 1.22.0 (owner rule). Removal
  changes no default output (the flag is off by default and a no-op at the defaults).
- INVALID executions are rerun from scratch.

## 7. Open question for the owner, before the freeze

Is a test worth the node time? The flag is provably a no-op at every default. Options: **(a)** remove it in 1.22.0
without a test (no default output changes); **(b)** hard-wire whole groups on, drop the flag (default output still
byte-identical, provably; output changes only at wide ppm windows); **(c)** run this test. Recommendation: (c) only
if the pilot (§3.3) shows the 600 ppm regime has enough discordant spectra; otherwise (a).

## 8. Cost and staging

- **Staging:** none beyond PREREG-extension-da-stop (shared runs). If the pilot asks for more than ~30 runs: the
  further runs of S1/S4 (~1 GB each) and the reserves (PXD051905 1.2 GB, PXD073280 9.7 GB), up to ~45 GB more.
- **Node time** (dax, 8 lanes × 16 threads): 6 arms per run at 2-7 s each (dev, 8 threads: 2.2 s without gaps, 6.7 s
  with gaps on 22k ITMS MS2); 30-64 runs → < 1 node-hour. Pilot: ~15 min.

## 9. Review and changes

(to be filled after the adversarial review of this draft)
