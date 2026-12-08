# PREREG: -delta_out compositions, isotope variants and families (#314-#316), second held-out test

Status: **draft for review** (2026-12-08). It is frozen when the tag `prereg/delta-shifts-2` names the commit that holds
this file, `delta-shifts/` and the candidate code. Nothing in `runs.tsv` has been run with this candidate or opened.
Scored once. Later changes are dated amendments, and an amendment after any held-out output has been opened says so.

## Why a second test

The first held-out test (PR #324, results in its description and in
`output/backlog-2026-12-07/delta-shifts/validation/`) passed detection, agreement and the negative controls. It failed
two gates:
- **(e) chance pairing.** The isotope grouping, run with fake steps in place of 13C, paired 19 % (0268 E12) and 26 %
  (00644 A10 B0G) of what 13C pairs.
- **(f) phospho detection on 0299 B05.** The run shows no phospho at all, and 1.21.3's `-massgap_out` finds none either.
  It is probably not a phospho-enriched fraction, and it has no author PSMs to check.

Owner decision 2026-12-08: "Hold all, re-test". Tighten the isotope rule, choose held-out runs with author PSMs that
include phospho, preregister, review, run.

## 1. The candidate (frozen)

- **Code.** Branch `feat/delta-shifts` at the tagged commit. The rules are those of README "Combined shifts, isotope
  variants and families" and `src/ShiftCompose.h`.
- **What changed since the first test.** Only the isotope variants (§2).
- **Fixed constants.** The other rules and constants are unchanged: name tolerance 10 ppm, label share 0.02, seen
  minimum max(20, 0.5 % of the samples), cap 9.67 mDa, shift minimum 0.5 Da.

## 2. The tightened isotope rule

Each run checks its own chance pairing:
1. The grouping is run with the 13C step (1.00336 Da) replaced by each of the fake steps 0.90, 0.95, 1.05 and 1.10 Da.
   The deamidation alternative scales with the step.
2. The parent minimum is the first of 3, 5, 10 and 20 spectra at which no fake step groups more than 0.10 × what 13C
   groups, with 13C grouping more than 0 spectra.
3. When no value qualifies, the run groups no isotope variants.

`-delta_counts_out` reports the choice as `isotope_parent_min` (0 when grouping is off) and `isotope_chance_spectra`.

The rule was set on the seven runs already used (C05, C11, C14, E05, E12, 00644 B0G, 0299 B05). Their parent minimums
are 3, 3, 3, 3, 10, off and 3. The gate below checks the rule with other fake steps (0.85, 0.875, 1.125, 1.15 Da), so it
does not reuse the rule's own control.

## 3. Runs (`delta-shifts/runs.tsv`; none run with any FASTag in this work)

All runs are from PXD000865 (Kuster, Thermo .raw, public).

| role | runs | why |
|---|---|---|
| enriched | 0267 C02, C03, C04, C06, C07, C08, C09, C10, C12, C13, C15, C16, C17 | All 0267 (phosphostudy A204, TMT, phospho-enriched) runs not yet used. C01 is left out: it is a different acquisition (MS2 at 17,500, a third of the TMT reporters; KUSTER-0267.md). The authors' PSMs include phospho (64–93 % of a run's PSMs). |
| unenriched | 0268 E01, E10, E20 | The same study, unenriched, TMT. The authors searched 0268 without phospho, so a credit there cannot be checked; the gate caps it. |
| labelfree | 00644 A10 B0A, B0C, B0E; 0247 B01 | Label-free FTMS (00644) and label-free ion trap MS2 at a Da tolerance (0247). A label must not switch on, and Phospho credit is capped. |

0299 (MCF-7 "phospho-proteome profiling") is not used: there are no author PSMs for it, and B05 was not a phospho
fraction.

## 4. Pipeline (frozen: `delta-shifts/run.sh`)

- **Before:** FASTag 1.21.3 release (`/ceph/ibmi/abi/oliver/opt/fastag-1.21.3`).
- **After:** the candidate built on dax against OpenMS develop 685e0290 (as the 1.21.x releases).
- **Command, both sides:** the issue's command plus `-delta_spectra_out`:
  ```
  -fasta uniprot-UP000005640-sp.fasta -recon_out -delta_out -massgap_out -delta_counts_out -delta_spectra_out
  -tag_length 4 -extension 6 -threads 48
  ```
- **Authors' PSMs:** `Cellzome_adopted.zip` → `phosphostudy_A204_(P75412)_PSMs.csv`, q_value ≤ 0.01.
  - One PSM per scan: the lowest q.
  - A scan whose PSMs disagree on phospho is dropped.
  - A scan "is phospho" when `Phospho@` appears in its variable modifications.
- **Scoring:** `delta-shifts/score.py` (standard library). Its isotope and `-massgap_out` ports must reproduce the C++
  cells (G7).
- **Provenance:** `inputs.sha256` records the binaries, the FASTA, the scripts and every RAW.

## 5. Measures and gates (all must hold; computed by `score.py`)

"Credited Phospho" for a sampled spectrum means its row (or, for an isotope variant, its parent row) has a single
composition containing Phospho. "Before" is 1.21.3's `-massgap_out`: the spectra in the rows of peaks explained with
Phospho, each spectrum once, with the peaks rebuilt from `Digest::detectGaps`.

| gate | what | threshold |
|---|---|---|
| G1 detection | Phospho-family spectra vs before's Phospho spectra, enriched runs | ≥ before in every run, and ≥ 1.5 × before pooled |
| G2 agreement | credited Phospho scans with an authors' PSM that the authors call phospho, enriched runs | pooled ≥ 0.95 with Wilson 95 % lower bound ≥ 0.90 on ≥ 100 scans; every run with ≥ 20 such scans ≥ 0.90 |
| G3 coverage | of the authors' phospho scans that FASTag sampled, the share credited | pooled after ≥ 1.5 × pooled before |
| G4 isotope chemistry | credited isotope-variant scans with an authors' PSM whose phospho count equals the parent composition's | pooled ≥ 0.95 on ≥ 30 scans |
| G5 chance | where grouping is on: the most any gate fake step (0.85, 0.875, 1.125, 1.15 Da) groups, vs the 13C grouping | ≤ 0.15 × in every such run; grouping on in ≥ 12 of the 16 TMT runs |
| G6 negative controls | `credit_Phospho_spectra` in the unenriched and label-free runs; the label in the label-free runs | ≤ max(3, 1 % of the shifted samples) in each; `labels` = `-` in each label-free run |
| G7 integrity | in every run | `-delta_out` columns 1–16 byte-identical to 1.21.3; every `check_*` ok; the isotope and `-massgap_out` ports reproduce the C++ cells |

**Design values.** On the runs already used, with the C++ and score.py at this commit, every gate passes except G5's
count of runs with grouping on, which cannot be met with five TMT runs.
- G1: 511 vs 228 pooled.
- G2: 454/454, lower bound 0.99.
- G3: coverage 0.44 vs 0.21.
- G4: 166/166.

**Not compared.** Run-level counts are not compared with the authors' 80 %. That figure is a fraction of identified
PSMs; FASTag counts the spectra whose placed gap holds the modification (README).

## 6. Outcome

- **All gates pass:** the change is merged after the owner confirms.
- **Any gate fails:** it is reported as failed. The rule is not tuned on these runs; a further attempt needs a new
  preregistration on runs not used here.
- **Results:** `acceptance/1.22/RESULT-delta-shifts.md`.
