# PREREG: `-census_mirror_check` on held-out labelled, chymotryptic and fresh data (1.21 opt-in)

Status: **DRAFT, not frozen** (2026-12-08). No FASTag run with `-fasta` and the census exists for any run below,
and none of their census outputs has been opened. Frozen when the tag `prereg/census-mirror-1` names a commit that
holds this file, `census-mirror/` with `runs.tsv` (§3) and `SHA256SUMS`. Scored once; later changes are dated
amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0. An earlier draft (`output/wave-2026-12-02/census-palindromes/PREREG-census-mirror.md`, a default-change
test) was never frozen or run; this one replaces it and tests the opt-in as shipped.

## 1. The option and the claim

- **Option (shipped, unchanged).** `-census_mirror_check` (#207, 1.18; gate `src/FASTag.cpp:2973`, rule
  `src/Census.h:558-702`). With `-census_out` and `-fasta`, each tag's orientation comes from the database
  (forward-only: y read; reverse-only: b read, mirrored about the precursor). On a near-palindromic stretch two tags
  can place the same residues as mirror images, and `res_cover` counts them twice (PXD000001 scan 5647: 16 for a
  15-residue peptide). The check folds such a spectrum: `res_cover` = min(placed, folded) (never higher),
  `res_cover_exact` 0, summary row `census mirror_folded`. Nothing else changes; nothing downstream reads
  `res_cover`. Without `-fasta` it is inert (a warning).
- **Claim under test (keep/remove).** On held-out runs with `-fasta`: the check removes most census over-counts
  (`res_cover` > peptide length on identified spectra) (E1), changes only what it says it changes (E2, NC1), and
  does not make `res_cover` materially worse against the residues the right tags cover (E3).
- **Known limit, stated not tested.** A peptide that is itself a mass mirror can make two correct reads conflict
  (LTDMMDVP; `test/census_test.cpp` §9): an under-count by design. E3 bounds its cost.

## 2. Development evidence

`output/wave-2026-12-02/census-palindromes/LOG.md`, `dev-eval-w1.tsv` (`-fasta` placement recipe, 16 threads):

| set | rows changed | identified with res_cover > L, off → on | fixed / new |
|---|---|---|---|
| PXD000001 (TMT6, Mascot q ≤ 1 %) | 459 / 3,104 (14.8 %) | 139 → 54 (ratio 0.39) | 85 / 0 |
| Pandey, 22 runs | 2,292 / 70,213 (3.3 %) | 150 → 95 (0.63) | 55 / 0 |
| CPTAC, 20 runs | 823 / 16,603 (5.0 %) | 18 → 3 (0.17) | 15 / 0 |
| no `-fasta`, 6 runs | 0 / 45,453 | | |

Mean |res_cover − residues under the right tags| on PXD000001: 1.606 → 1.624 (+0.018, slightly worse). In all
106 dev runs only `res_cover` / `res_cover_exact` changed and no `res_cover` went up. Chymotrypsin (PXD040407)
changed 14.3 % of rows, TMT10 (PXD004541) 4.2 %.

## 3. Data

**Excluded:** PXD000001; the five gate runs (PXD003531, PXD004541, PXD040407, PXD014764, PXD010783); all of
PXD000561 and PXD001945; the census triage preregs' PXDs (PXD003903, PXD016143, PXD017427, PXD034582, PXD037976,
PXD069084, PXD003400, PXD028322, PXD032145, PXD042242, PXD044743, PXD067571, PXD068740, PXD073999); the PXD000865
runs of the delta-shifts prereg (0267, 0268, 00644 A10 B0x, 0299 B05) and 1818 (mixed CID/HCD).

| stratum | source | why | runs | truth |
|---|---|---|---|---|
| T | PXD000865 FTMS-TMT (sub-projects 0223, 0243, 0270, 0277, 0351: 2 runs each) and FTMS-iTRAQ (2520: 6 runs) | labels on N-term and K make b/y ladders near-symmetric; PXD000001 was the strongest dev case | 16 | D. Tabb MSFragger 4.4.1 (`psms-2026-12-08/FTMS-TMT`, `FTMS-iTRAQ`), target, per-RAW q ≤ 0.01 |
| C | PXD000865 FTMS-Chymo (00782, 00783, 00794, 00818) | highest dev change rate | 12 | Tabb `psms-2026-12-08/FTMS-Chymo` (searched as chymotrypsin; the 2026-12-04 set searched it as trypsin and is not used) |
| F | **PXD037803** (Detroit 562, human, QE HF-X HCD; never used by FASTag) | fresh study, several proteases | 8 chymotrypsin + 8 trypsin of DT_M2105 | authors' Ursgal 5-engine + Percolator `*_accepted.csv` (combined FDR ≤ 1 %) |
| NC | 2 runs of each stratum, without `-fasta` | the switch must be inert | 6 | |

**PXD000865 exposure, stated:** every RAW was tagged in the Kuster benchmark of 2026-12-04 (FASTag 1.19.0) with
`-census` but **without `-fasta`**, where the check cannot act; no `res_cover` of these runs with a database
orientation was ever computed. Under the owner's rule (never used in this option's development) they are
held-out; under the stricter alkdbfree3 blanket rule they would not be. Owner to confirm (§8).
**Draw:** per sub-project / stratum, runs sorted by name, evenly spread positions; runs with < 300 truth PSMs are
skipped (truth tables may be read before the freeze; census outputs may not).
**FASTA:** `uniprot-UP000005640-sp.fasta` (as PREREG-delta-shifts), hashed.

## 4. Pipeline (`census-mirror/run.sh`, frozen)

- **Binary.** The newest 1.21.x linux-x64 release at the freeze, read-only under `/ceph/ibmi/abi/oliver/opt`.
- **Command** (the tutorial's placement recipe in 1.21 syntax; `-census` was removed in 1.21):
  `-fasta <FASTA> -extension 3 -recon_out recon.tsv -shortlist_out shortlist.tsv -census_out census.tsv
  -census_summary_out census_summary.tsv -census_score -threads 16`, + `-fixed_modifications "Carbamidomethyl (C)"
  "TMT6plex (K)" "TMT6plex (N-term)"` (TMT) or `"iTRAQ4plex (K)" "iTRAQ4plex (N-term)"` (iTRAQ). Arm ON adds
  `-census_mirror_check`. NC arms drop `-fasta`, `-recon_out`, `-shortlist_out`.
- **Execution:** `run.sh <FASTag> runs.tsv <new dir>`; INVALID on any failure; `inputs.sha256`; `PREREG_DONE`.

## 5. Measures and gates (`census-mirror/score.py`)

**Identified:** the run's truth PSM for the census row's scan (target, q ≤ 0.01; Ursgal: accepted). L = peptide
letters. **Over-count:** `res_cover` > L. **Truth cover:** peptide residues under tags placed right by the flank test
of `tools/pxd000001_truth.py` (0.05 Da; forward: prefix mass = `nterm_mass`; reversed: prefix mass =
`cterm_mass` + H2O), with the stratum's fixed modifications and, leniently, every admissible variable state (N-term
label or acetyl or none; any number of the M before the site oxidised), the same in both arms.

| gate | measure | threshold | dev |
|---|---|---|---|
| E1 benefit | over-counts ON / OFF, pooled over T, C, F | ≥ 100 OFF over-counts (else not decidable); ratio ≤ 0.75; bootstrap (runs within strata, 2,000, seed 20261208) 97.5 % upper bound < 1 | 0.39 / 0.63 / 0.17 |
| E2 invariants | every run | `tags.tsv`, `recon.tsv`, `shortlist.tsv` byte-identical; same census rows, only `res_cover`/`res_cover_exact` differ; summaries differ only by one `census mirror_folded` row; no `res_cover` goes up; no new over-count | all 106 dev runs |
| E3 harm | mean \|res_cover − truth cover\| over identified rows with a `res_cover`, ON − OFF | pooled ≤ +0.05; each stratum ≤ +0.10 | +0.018 |
| NC1 inert | runs without `-fasta` | census, summary and tags byte-identical between arms; no `mirror_folded` row | 0 / 45,453 |
| I1 join | each run | ≥ 200 identified spectra with a `res_cover` | |

Reported without a verdict: rows changed per stratum, `mirror_folded`, the detector's precision (folded spectra
holding a truly mis-oriented tag) and recall, the near-palindrome covariate (share of peptides with a ≥ 7-residue
stretch within Hamming distance 2 of its reverse).

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-census-mirror-check".
- **Any fails, or E1 not decidable:** `-census_mirror_check` is removed in 1.22.0 (owner rule).
- INVALID executions are rerun from scratch.

## 7. Cost and staging

- **Staging:** T and C are on /ceph (PXD000865 RAWs and Tabb tables, 0 GB). F: `pxd get PXD037803 --files <16
  RAWs> <accepted CSVs> <SDRF>`, ~1.5 GB per RAW, ~25 GB. The accepted CSVs first (eligibility, scan mapping).
- **Node time:** 50 runs × 2 arms; with `-fasta` (human index, extension, recon, shortlist) estimated 1-2 min per
  run at 16 threads (no dev timing survives; kim's logs are gone); ≈ 1 node-hour on dax at 8 lanes, ≤ 2 worst case.
  A pilot on one dev gate run times it before the freeze.
- **Dry run before the freeze** on the dev gate runs (PXD004541 TMT10 with its truth, PXD040407 chymo): proves the
  scorer, including the Ursgal reader on one PXD037803 accepted CSV (truth only).

## 8. Open questions for the owner

1. Accept PXD000865 (tagged before, never census-placed with `-fasta`) as held-out for this option?
2. The claim is narrow: nothing downstream reads `res_cover`, and dev E3 was slightly worse (+0.018). Is "fewer
   over-counts at a bounded under-count" worth keeping an option for?
3. The truth is a re-search (Tabb) for T and C, the authors' own for F.

## 9. Review and changes

(to be filled after the adversarial review of this draft)
