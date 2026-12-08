# RESULT: PREREG delta-shifts-2 (compositions, isotope variants, families; #314-#316)

**All seven gates pass.**

| What | Value |
|---|---|
| Preregistration | `PREREG-delta-shifts.md`, frozen as tag `prereg/delta-shifts-2` (3b2004e8) on 2026-12-08 at 02:47 CET, after review by codex and kimi |
| Held-out run | dax, 2026-12-08 02:49 to 03:23 CET, `run.sh` on a new work directory |
| Candidate | built from the tagged commit; all nine files in `SHA256SUMS` verified OK before the run |
| Execution | all 38 FASTag runs (19 runs, before and after) exited 0; `score.py` exited 0 |
| Provenance | `inputs.sha256` (sha256 ee3ee8b4...) covers both binaries, the FASTA, the scripts, the authors' zip, the digest data and every RAW |
| Raw outputs | `output/backlog-2026-12-07/delta-shifts/prereg-run/` (STATUS, score.log, result.json, inputs.sha256) |

Scored once, exactly as frozen.

**Owner, 2026-12-08:** the held-out definition of §3 is confirmed ("unused for the mass-shift work"). The earlier tagging
of these runs by FASTag 1.19.0, for tag yield and QC, is accepted.

## Gates

| gate | threshold (frozen) | result | |
|---|---|---|---|
| G1 detection | every enriched run ≥ max(10, before) Phospho-family spectra, with `labels` TMT6plex; pooled ≥ max(100, 1.5 × before) | every run passes, from 60 vs 0 (C02) to 227 vs 105 (C10); all TMT6plex; pooled **1964 vs 766** (2.56 ×) | pass |
| G2 agreement | ≥ 100 scans, pooled ≥ 0.95, Wilson lower bound ≥ 0.90; each run with ≥ 20 scans ≥ 0.90 | **1705/1705** credited Phospho scans are phospho in the authors' PSMs (lower bound 0.998); every run 1.00 (56 to 204 scans) | pass |
| G3 coverage | pooled ≥ 0.20 and ≥ 1.5 × before | **0.461 vs 0.190** (2.43 ×) | pass |
| G4 phosphate count of isotope variants | ≥ 30 scans, pooled ≥ 0.95 | **679/681** (0.997); the two misses are in C12 (77/79) | pass |
| G5 chance | grouping on (≥ 20 spectra) in ≥ 12 of 16 TMT runs and ≥ 10 of 13 enriched; gate fake steps ≤ 0.15 × 13C where on | on in **16/16** TMT runs and 13/13 enriched; the largest gate fake step groups 0 to 3 spectra against 20 to 145 at 13C (worst ratio 0.030, C13: 3/99) | pass |
| G6 negative controls | each ≥ 200 samples; `credit_Phospho_spectra` ≤ max(3, 1 % of shifted); label-free: no label | see table below; all label-free runs `labels` `-` | pass |
| G7 integrity | 1.21 columns byte-identical, eleven checks ok, counts rebuilt, chance control consistent, `-massgap_out` peaks rebuilt one by one, real author joins, unique scans | holds on all 19 runs | pass |

G6 Phospho credits against their caps:

| run | credit | cap |
|---|---|---|
| 0268 E01 | 4 | 5.8 |
| 0268 E10 | 1 | 12.7 |
| 0268 E20 | 0 | 18.5 |
| 00644 B0A | 5 | 8.2 |
| 00644 B0C | 1 | 3 |
| 00644 B0E | 1 | 9.2 |

## Per run

| run | role | samples | Phospho family (before) | parent min | isotope variants: spectra / rows | gate fake max | agreement (tp/fp) | coverage after / before |
|---|---|---|---|---|---|---|---|---|
| 0267 C02 | enriched | 364 | 60 (0) | 3 | 39 / 20 | 0 | 56/0 | 0.46 / 0.00 |
| 0267 C03 | enriched | 737 | 129 (35) | 3 | 89 / 39 | 0 | 94/0 | 0.46 / 0.15 |
| 0267 C04 | enriched | 823 | 123 (59) | 3 | 73 / 34 | 0 | 83/0 | 0.39 / 0.22 |
| 0267 C06 | enriched | 811 | 136 (49) | 3 | 89 / 35 | 1 | 108/0 | 0.39 / 0.17 |
| 0267 C07 | enriched | 755 | 158 (64) | 3 | 101 / 37 | 1 | 131/0 | 0.45 / 0.18 |
| 0267 C08 | enriched | 875 | 190 (71) | 3 | 127 / 41 | 1 | 170/0 | 0.47 / 0.17 |
| 0267 C09 | enriched | 838 | 159 (64) | 3 | 82 / 28 | 2 | 145/0 | 0.43 / 0.18 |
| 0267 C10 | enriched | 970 | 227 (105) | 3 | 145 / 44 | 2 | 203/0 | 0.50 / 0.24 |
| 0267 C12 | enriched | 938 | 227 (93) | 3 | 123 / 41 | 1 | 204/0 | 0.53 / 0.24 |
| 0267 C13 | enriched | 837 | 166 (77) | 3 | 99 / 35 | 3 | 153/0 | 0.44 / 0.21 |
| 0267 C15 | enriched | 667 | 143 (59) | 3 | 93 / 33 | 0 | 134/0 | 0.46 / 0.20 |
| 0267 C16 | enriched | 632 | 147 (59) | 3 | 98 / 44 | 0 | 130/0 | 0.46 / 0.19 |
| 0267 C17 | enriched | 487 | 99 (31) | 3 | 73 / 25 | 0 | 94/0 | 0.55 / 0.17 |
| 0268 E01 | unenriched | 602 | 4 (0) | 3 | 26 / 11 | 0 | – | – |
| 0268 E10 | unenriched | 1291 | 1 (0) | 5 | 20 / 11 | 0 | – | – |
| 0268 E20 | unenriched | 1861 | 0 (0) | 3 | 90 / 37 | 0 | – | – |
| 00644 B0A | label-free | 3844 | 5 (0) | off | 0 | – | – | – |
| 00644 B0C | label-free | 1163 | 1 (0) | off | 0 | – | – | – |
| 00644 B0E | label-free | 3645 | 1 (0) | off | 0 | – | – | – |

Notes:
- "Before" is 1.21.3's `-massgap_out` Phospho credit, each spectrum counted once.
- Agreement and coverage are against the authors' PSMs at q ≤ 0.01. Coverage is the share of the authors' phospho
  scans that FASTag sampled and credited.
- The chance control chose parent minimum 3 in 15 runs, 5 in E10, and switched grouping off in the three label-free
  runs; all four ladder rungs were tried there.

## What this shows, and what it does not

- **Compositions and families (#314, #316).** On the thirteen held-out TMT phospho-enriched runs of one study (A204),
  every spectrum credited with Phospho that the authors identified is a phosphopeptide (1705/1705). The credit reaches
  46 % of the authors' sampled phospho scans, against 19 % from 1.21.3's `-massgap_out`. Unenriched and label-free runs
  stay at 0-5 Phospho credits, and no label switches on in label-free runs.
- **Isotope variants (#315).** Variants carry their parent's phosphate count (679/681), and fake steps pair at most 3
  % of the 13C grouping where grouping is on. This is phosphate-count inheritance and low chance pairing. It is not
  proof that each variant is a 13C pick: the authors' precursor errors cannot tell.
- **Counts are not a share of the sample.** A shift is seen only where the placed tag leaves the modified residues in
  the gap (README).
- **Not tested.** Phospho-enriched label-free data, other studies, and low-resolution MS2. The claim is limited to
  what was tested (PREREG §3).
- **The first held-out test failed** two gates (PR #324). This second test changed only the isotope rule (each run's
  own chance control) and the run choice, both frozen before any of these outputs existed.
