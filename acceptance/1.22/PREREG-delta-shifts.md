# PREREG: -delta_out compositions, isotope variants and families (#314-#316), second held-out test

Status: **revised after review** (2026-12-08; codex and kimi, `output/backlog-2026-12-07/delta-shifts/review-prereg/`;
§7). Frozen when the tag `prereg/delta-shifts-2` names the commit that holds this file, `delta-shifts/` and the
candidate code; `delta-shifts/SHA256SUMS` lists the frozen files. No run of `runs.tsv` has been run with the candidate
or its delta-shift predecessors, and no output of one has been opened. Scored once. Later changes are dated amendments,
and an amendment after any held-out output has been opened says so.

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

## 3. Runs (`delta-shifts/runs.tsv`)

"Unused" means: never run in the delta-shift work (#314-#316) or its first held-out test, and no `-delta_out` of them
was opened. It does not mean never touched by FASTag. Every PXD000865 RAW was tagged in the Kuster benchmark of
2026-12-04 (FASTag 1.19.0, tag yield and run QC; output/tabb-pepxml/), and the 0267 runs were in its subsampled
`-qc_out` sweep. None of that looked at mass shifts. Truly untouched runs with phospho author PSMs are not available
locally. This reading of the owner's "never used so far" is an assumption, stated here and put to the owner with the
result.

All runs are from PXD000865 (Kuster, Thermo .raw, public).

| role | runs | why |
|---|---|---|
| enriched | 0267 C02, C03, C04, C06, C07, C08, C09, C10, C12, C13, C15, C16, C17 | All 0267 (phosphostudy A204, TMT, phospho-enriched) runs not yet used. C01 is left out: it is a different acquisition (MS2 at 17,500, a third of the TMT reporters; KUSTER-0267.md). The authors' PSMs include phospho (64–93 % of a run's PSMs). |
| unenriched | 0268 E01, E10, E20 | The same study, unenriched, TMT. The authors searched 0268 without phospho, so a credit there cannot be checked; the gate caps it. |
| labelfree | 00644 A10 B0A, B0C, B0E | Label-free FTMS. A label must not switch on, and Phospho credit is capped. |

0299 (MCF-7 "phospho-proteome profiling") is not used: there are no author PSMs for it, and B05 was not a phospho
fraction. 0247 B01 (ion trap MS2), in the draft, is dropped: the frozen command does not set a Da fragment tolerance,
so it would not test the low-resolution case it was meant for (review). No label-free phospho-enriched run with author
PSMs is available locally, so the claim is narrowed to **TMT-labelled phospho-enriched runs of one study (A204)**, with
unenriched and label-free runs as negative controls only.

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
- **The candidate's chance control** is recorded by the proof-only hook `FASTAG_DELTA_ISO_DUMP` (every isotope
  grouping it ran: ladder rungs tried, 13C, the rule's fake steps, and the gate's fake steps given in
  `FASTAG_DELTA_ISO_STEPS`, which are recorded only and change nothing; unit test). G5 reads the candidate's own
  groupings, so no Python port of the rule decides a gate.
- **Execution:** `run.sh` needs a new work directory, stops on any FASTag exit other than 0 or invalid scoring input
  (STATUS `INVALID`: an invalid execution, rerun from scratch, not a gate result) and writes `PREREG_DONE` only after
  `result.json`.
- **Provenance:** `inputs.sha256` records both binaries, the FASTA, `score.py`, `runs.tsv`, `run.sh`, the authors'
  zip, the candidate's digest data and every RAW.

## 5. Measures and gates (all must hold; computed by `score.py`)

"Credited Phospho" for a sampled spectrum means its row (or, for an isotope variant, its parent row) has a single
composition containing Phospho. "Before" is 1.21.3's `-massgap_out`: the spectra in the rows of peaks explained with
Phospho, each spectrum once, with the peaks rebuilt from `Digest::detectGaps`.

| gate | what | threshold |
|---|---|---|
| G1 detection | Phospho-family spectra vs before's Phospho spectra, enriched runs | every run ≥ max(10, before) with `labels` = TMT6plex; pooled ≥ max(100, 1.5 × before) |
| G2 agreement | credited Phospho scans with an authors' PSM that the authors call phospho, enriched runs | ≥ 100 scans, pooled ≥ 0.95 with Wilson 95 % lower bound ≥ 0.90; every run with ≥ 20 such scans ≥ 0.90 (scans of adjacent fractions are not independent: the pooled bound is descriptive, the per-run floor carries the claim) |
| G3 coverage | of the authors' phospho scans FASTag sampled (a scan in no row counts as not credited), the share credited | pooled ≥ 0.20 and ≥ 1.5 × before |
| G4 phosphate count of isotope variants | credited isotope-variant scans whose PSMs agree on the phosphate count: that count equals the parent composition's | ≥ 30 scans, pooled ≥ 0.95. This checks that a variant inherits its parent's chemistry, not that it is a 13C pick (the authors' precursor mass errors, corrected by their pipeline, cannot tell) |
| G5 chance | the candidate's groupings (iso_control): grouping on (≥ 20 spectra grouped at 13C) in ≥ 12 of the 16 TMT runs and ≥ 10 of the 13 enriched; in every run with grouping on, the most any gate fake step (0.85, 0.875, 1.125, 1.15 Da; disjoint from the rule's) groups at the chosen parent minimum | ≤ 0.15 × the 13C grouping. A run with grouping off is reported (its rungs and counts). The claim is "low chance pairing where the rule groups, and it groups in most TMT runs"; the ratio is a stress test, not a calibrated false-pair rate |
| G6 negative controls | unenriched and label-free runs (each ≥ 200 samples) | `credit_Phospho_spectra` (rebuilt from the table) ≤ max(3, 1 % of the shifted samples); `labels` = `-` in each label-free run. 0268 was searched without phospho by its authors, so a credit there cannot be checked; the cap bounds it |
| G7 integrity | every run | the 16 1.21 header names and every line's first 16 fields byte-identical to 1.21.3, 21 fields per line; exactly the eleven `check_*` rows, all ok; family and credit counts rebuilt from the table equal the keys; the candidate's chance control consistent with its cells (13C grouping = the variants' spectra, `isotope_chance_spectra` = the most of the rule's fake steps); `-massgap_out`'s peaks rebuilt one by one (delta, spectra) from 1.21.3's histogram, with before's scans from 1.21.3's own `-delta_spectra_out`; each enriched run's author join real (≥ 100 phospho scans of the authors, ≥ 50 of them sampled); unique scans |

**Design values.** On six of the runs already used (C05, C11, C14 enriched; E05, E12 unenriched; 00644 B0G
label-free; 0299 B05 left out: no author PSMs), run through `run.sh` and `score.py` of this commit: see §7. Every
gate that six runs can test passes; G5's run counts cannot be met with five TMT runs.

**Not compared.** Run-level counts are not compared with the authors' 80 %. That figure is a fraction of identified
PSMs; FASTag counts the spectra whose placed gap holds the modification (README).

## 6. Outcome

- **All gates pass:** the change is merged after the owner confirms.
- **Any gate fails:** it is reported as failed. The rule is not tuned on these runs; a further attempt needs a new
  preregistration on runs not used here.
- **Results:** `acceptance/1.22/RESULT-delta-shifts.md`.

## 7. Review of the draft and changes (2026-12-08)

Reviews of commit c5b648c2: `review-prereg/codex.md` (gpt-6.2-astra; the dispatcher's exit 3 is its known false
"rejected a flag" from a quoted line; the review is complete) and `review-prereg/kimi.md`. Both said: revise before
freezing. Verified and changed:
- **The isotope port omitted the C++ name veto** (both, blocker; the first test's B0G had one port-only variant):
  G5 and G7 now read the candidate's own groupings (proof hook), not a port.
- **`-massgap_out` rebuild checked only the number of peaks** (both): each peak's delta and spectra now match the
  report, and before's scan membership comes from 1.21.3's `-delta_spectra_out`.
- **Vacuous passes** (both): G1 had no floor (0 vs 0 passed) and no label check; G2 divided by zero; G7 passed with no
  check rows, missing keys read as 0, values compared by name not bytes. Fixed as in the table.
- **Join failures removed runs silently** (codex): join floor per enriched run; a sampled author scan in no row counts
  as not credited; duplicate scans are invalid input.
- **Non-finite q values passed the filter; phosphate-count ties depended on CSV order** (both): rejected; count
  discordance leaves a scan out of G4.
- **run.sh** continued after failures, reused work directories and hashed too little (both): fixed.
- **0247 ran without a Da tolerance** (both): dropped; claims narrowed (§3).
- **Prior exposure of the runs** (both): stated in §3.
- **G5 is conditional on the runs where grouping is on** (both): availability floors per stratum and per run
  (≥ 20 grouped spectra), the claim worded as such, every rung reported.
- **G4 shows phosphate-count inheritance, not 13C identity** (both): claim narrowed.
- **The design dry run listed seven runs but scored six** (both): corrected.

Design dry run of the revised `run.sh` + `score.py` (dax, 2026-12-08 02:35-02:46 CET, the candidate built from this
tree; `review-prereg/design-dryrun-revised.json`): every run exits 0, G7 holds on all six (1.21 columns byte-identical,
eleven checks ok, counts rebuilt, chance control consistent, `-massgap_out` peaks rebuilt one by one, joins real).
Pooled over C05, C11, C14: G1 511 vs 228 Phospho spectra; G2 454/454 (Wilson lower bound 0.99); G3 coverage 0.44 vs
0.21; G4 166/166. G5 run counts not met (five TMT runs); gate fake steps grouped 0 to 4 spectra where grouping is on;
00644 B0G grouping off (all four rungs tried). G6: E05 1, E12 18 (cap 21.9), B0G 1 Phospho credits, B0G no label.

Kept, with reason:
- **No label-free phospho-enriched positive and no second study** (both): none with author PSMs is at hand; the claim
  is narrowed instead. A broader test needs new data, the owner's call.
- **The fake-step ratio is a heuristic, not a calibrated false-pair rate** (both): stated in G5.
