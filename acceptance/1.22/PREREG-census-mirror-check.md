# PREREG: `-census_mirror_check` on held-out labelled, chymotryptic and fresh data (1.21 opt-in)

Status: **DRAFT r2, not frozen** (2026-12-08; revised after review, §9). No FASTag run with `-fasta` and the census
exists for any run below, and none of their census outputs has been opened. Frozen when the tag
`prereg/census-mirror-1` names a commit that holds this file, `census-mirror/` with `runs.tsv` and `FROZEN.sha256`,
and `optins-common/`. Scored once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0. An earlier draft (`output/wave-2026-12-02/census-palindromes/PREREG-census-mirror.md`, a default-change
test) was never frozen or run; this one replaces it and tests the opt-in as shipped.

## 1. The option and the claim

- **Option (shipped, unchanged).** `-census_mirror_check` (#207, 1.18; gate `src/FASTag.cpp:2973`, rule
  `src/Census.h:558-702`, summary `src/Census.h:979-985`). With `-census_out` and `-fasta`, each tag's orientation
  comes from the database (forward-only: y read; reverse-only: b read, mirrored about the precursor). On a
  near-palindromic stretch two tags can place the same residues as mirror images, and `res_cover` counts them twice
  (PXD000001 scan 5647: 16 for a 15-residue peptide). The check folds such a spectrum: `res_cover` = min(placed,
  folded) (never higher), `res_cover_exact` 0; the summary gains one row `census mirror_folded <n> <processed>
  <description>`. Without `-fasta` it is inert. `res_cover` feeds the app's coverage display
  (`gui/src/results/triageOverview.ts:415-417`); no scoring model reads it.
- **Claim under test (keep/remove).** On held-out runs with `-fasta`: the check removes a substantial share of census
  over-counts (`res_cover` > peptide length on identified spectra; E1, ratio ≤ 0.75), changes only what it says it
  changes (E2, NC1), does not make `res_cover` materially worse against the residues the right tags cover (E3), and
  most of what it visibly changes holds a truly mis-oriented tag (E4).
- **Known limit, stated not tested.** A peptide that is itself a mass mirror can make two correct reads conflict
  (LTDMMDVP; `test/census_test.cpp` §9): an under-count by design. E3 and E4 bound its cost.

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
changed 14.3 % of rows (254 folds, 215 visibly changed rows), TMT10 (PXD004541) 4.2 %. **Power:** at the minimum join
(300 identified scans per run, 44 runs) the Pandey/CPTAC rates (0.33 / 0.17 %) project 44/23 OFF over-counts, the
PXD000001 rate (6.9 %) 333 from the 16 T runs alone; E1's floor of 100 therefore rests on the labelled stratum, as
intended.

## 3. Data

**Excluded:** PXD000001; the five gate runs (PXD003531, PXD004541, PXD040407, PXD014764, PXD010783); all of
PXD000561 and PXD001945; the census triage preregs' PXDs (PXD003903, PXD016143, PXD017427, PXD034582, PXD037976,
PXD069084, PXD003400, PXD028322, PXD032145, PXD042242, PXD044743, PXD067571, PXD068740, PXD073999); the PXD000865
runs of the delta-shifts prereg (0267, 0268, 00644 A10 B0x, 0299 B05), 1818 (mixed CID/HCD) and the nine
unlabelled 0277 R1 files.

| stratum | source | why | runs | truth |
|---|---|---|---|---|
| T | PXD000865 FTMS-TMT (sub-projects 0223, 0243, 0270, 0277, 0351: 2 runs each) and FTMS-iTRAQ (2520: 6 runs) | labels on N-term and K make b/y ladders near-symmetric; PXD000001 was the strongest dev case | 16 | D. Tabb MSFragger 4.4.1 (`psms-2026-12-08/FTMS-TMT`, `FTMS-iTRAQ`), target, per-RAW q ≤ 0.01 |
| C | PXD000865 FTMS-Chymo (00782, 00783, 00794, 00818: 3 runs each) | highest dev change rate | 12 | Tabb `psms-2026-12-08/FTMS-Chymo` (searched as chymotrypsin; the 2026-12-04 set searched it as trypsin and is not used) |
| F | **PXD037803** DT_M2105 (Detroit 562, human, QE HF-X HCD) | fresh for this option, several proteases | 8 chymotrypsin + 8 trypsin | the authors' Ursgal 5-engine + Percolator `*_accepted.csv` (peptide-level FDR ≤ 1 %; per-PSM `Modifications`) |
| NC | 2 runs of each stratum, without `-fasta` | the switch must be inert | 6 | |

**Exposure, stated.** PXD000865: every RAW was tagged in the Kuster benchmark (FASTag 1.19.0, from 2026-12-04;
labelled RAWs later) with `-census` but **without `-fasta`**, where the check cannot act; no database-oriented
`res_cover` of these runs exists. PXD037803 was used in label-discovery work (`output/label-discovery/eval2/`),
never with the census and `-fasta`. Both are held-out **for this option** under the owner's rule; under the
stricter alkdbfree3 blanket rule they would not be. Owner to confirm (§8).
**Draw:** per sub-project / stratum, runs sorted by name, evenly spread positions; runs with < 300 truth PSMs are
skipped (truth tables may be read before the freeze; census outputs may not). The NC runs are the stratum's first
two drawn runs, scored in their own `nofasta__<run>` directories.
**FASTA:** `uniprot-UP000005640-sp.fasta` (as PREREG-delta-shifts), hashed.

## 4. Pipeline (`census-mirror/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The newest 1.21.x linux-x64 release at the freeze, read-only under `/ceph/ibmi/abi/oliver/opt`.
- **Command** (the tutorial's placement recipe in 1.21 syntax; `-census` was removed in 1.21):
  `-fasta <FASTA> -extension 3 -recon_out recon.tsv -shortlist_out shortlist.tsv -census_out census.tsv
  -census_summary_out census_summary.tsv -census_score -threads 16`, + `-fixed_modifications "Carbamidomethyl (C)"
  "TMT6plex (K)" "TMT6plex (N-term)"` (TMT) or `"iTRAQ4plex (K)" "iTRAQ4plex (N-term)"` (iTRAQ). Arm ON adds
  `-census_mirror_check`. NC arms drop `-fasta`, `-recon_out`, `-shortlist_out`. (The default shortlist uses tryptic
  windows; on chymotrypsin runs its identity between arms is a regression check only.)
- **Execution:** `run.sh <FASTag> runs.tsv <new dir>`; frozen hashes checked; INVALID on any failure; `PREREG_DONE`.

## 5. Measures and gates (`census-mirror/score.py`, `optins-common/common.py`)

**Manifest:** exactly 16 T, 12 C, 16 F held-out and 2 NC per stratum (else INVALID). **Identified:** the run's truth
PSM for the census row's scan (Tabb: target, q ≤ 0.01, the table of that RAW; Ursgal: accepted, the run's title
prefix). **Join (INVALID otherwise):** ≥ 300 truth scans, ≥ 95 % of them census rows; ≥ 200 identified rows with a
`res_cover`, ≥ 50 % of them with a right tag by the flank test (the modification model works); ≤ 5 % of identified
rows unscorable (unknown residue such as U, unknown modification). L = peptide letters. **Over-count:**
`res_cover` > L. **Truth cover:** peptide residues under tags placed right by the flank test of
`tools/pxd000001_truth.py` (0.05 Da; forward: prefix mass = `nterm_mass`; reversed: prefix mass = `cterm_mass` +
H2O). Prefix masses: Ursgal rows by their own `Modifications`; Tabb rows (no modifications in the table) by every
state the search allowed (N-term label or none; protein N-term acetyl; M oxidation; TMT on S for TMT), identically
for both arms. **Mis-oriented tag:** a `fwd` tag right only as a b read, or a `rev` tag right only as a y read.

| gate | measure | threshold | dev |
|---|---|---|---|
| E1 benefit | over-counts ON / OFF, pooled over T, C, F | ≥ 100 OFF over-counts (else **not decidable**); ratio ≤ 0.75; bootstrap (runs within strata, 2,000, seed 20261208) 97.5 % upper bound < 1 | 0.39 / 0.63 / 0.17 |
| E2 invariants | every held-out run | `tags.tsv`, `recon.tsv`, `shortlist.tsv` byte-identical and non-empty; same census header and rows; only `res_cover`/`res_cover_exact` differ; every changed row has `res_cover` in both arms, ON exact 0, ON ≤ OFF; summaries differ only by exactly one 5-field `census mirror_folded` row whose count ≥ the changed rows; no new over-count | all 106 dev runs |
| E3 harm | mean \|res_cover − truth cover\| over identified rows with a `res_cover`, ON − OFF | pooled ≤ +0.05; each stratum ≤ +0.10 | +0.018 |
| E4 precision | visibly changed identified rows with a right tag: share holding a mis-oriented tag | ≥ 50 such rows (else **not decidable**); ≥ 0.50 | dry run |
| NC1 inert | runs without `-fasta` | tags, census and summary byte-identical and non-empty; no `mirror_folded` row | 0 / 45,453 |

E4 reads visible changes only (a fold can leave both values unchanged: 254 folds vs 215 changed rows in the dev
chymotrypsin run); the summary's fold count is reported. Reported without a verdict: rows changed and
`mirror_folded` per stratum, recall (mis-oriented spectra that changed), per-stratum tables, the near-palindrome
covariate (share of identified peptides with a ≥ 7-residue stretch within Hamming distance 2 of its reverse).

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-census-mirror-check".
- **Any fails, or E1/E4 not decidable:** `-census_mirror_check` is removed in 1.22.0 (owner rule).
- INVALID executions are rerun from scratch.

## 7. Cost and staging

- **Staging:** T and C are on /ceph (PXD000865 RAWs and Tabb tables, 0 GB). F: `pxd get PXD037803 --files <16
  RAWs> <accepted CSVs> <SDRF>`, ~1.5 GB per RAW, **~25 GB**. The accepted CSVs first (eligibility, title prefixes,
  scan mapping, `Modifications` names).
- **Node time:** 50 runs × 2 arms; with `-fasta` (human index, extension, recon, shortlist) estimated 1-2 min per
  run at 16 threads (no dev timing survives); **≈ 1 node-hour on dax at 8 lanes, ≤ 2 worst case.**

## 8. Freeze checklist and owner questions

1. `runs.tsv` by the draw; `FROZEN.sha256`; one pilot timing on a dev gate run.
2. **Dry run** with the frozen scripts on the dev gate runs PXD004541 (TMT10) and PXD040407 (chymo) with their
   truth, plus the Ursgal reader on the real PXD037803 accepted CSVs (truth only). Gives E4's development value; if
   development is already below 0.50, that goes to the owner before the freeze.
3. Owner: accept PXD000865 and PXD037803 as held-out for this option; is "fewer over-counts at a bounded
   under-count" (dev E3 slightly worse, +0.018) worth keeping an option for, now that the app shows `res_cover`?

## 9. Review of the draft and changes (2026-12-08)

Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-census-mirror-check/` (codex
gpt-6.2-astra, kimi). Both: revise before freezing. Verified and changed:
- **An incomplete experiment could pass; controls and held-out runs shared directories** (codex reproduced a
  one-run PASS): exact manifest counts; `<role>__<run>` directories.
- **Bad joins became FAIL or a measuring-nothing PASS; Tabb tables not bound to the run** (both): bound, joined,
  minimum share of rows with a right tag, INVALID.
- **E3's modification states contradicted the searches** (codex: TMT on S, acetyl): the search's own states;
  Ursgal rows by their `Modifications`; U and unknown modifications unscorable (≤ 5 %).
- **E2 accepted (8, 0) → (7, 1), ON-only columns, a malformed summary row** (codex): checked.
- **Precision only reported; low-precision folds could pass** (both): E4 gate on visible changes.
- **Promised reported measures missing** (both): added. **Runner** (codex): frozen hashes, INVALID on launcher errors.
- **Facts** (kimi, codex): PXD037803's earlier label-discovery use, the GUI reads `res_cover`, the Kuster exposure
  chronology, the unlabelled 0277 files: corrected. "Most over-counts" became "a substantial share (≤ 0.75)".

Disagreement noted: on E3 leniency kimi calls a common truth-cover inflation conservative, codex shows it can move
the paired difference either way. The search-consistent states above reduce it; the residual is accepted and
stated.
