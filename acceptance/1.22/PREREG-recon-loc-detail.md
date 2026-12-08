# PREREG: `-recon_loc_detail` on fresh phospho data (held-out test of a 1.21 opt-in)

Status: **DRAFT, not frozen** (2026-12-08). No held-out RAW has been fetched and no FASTag run of a held-out project
exists. Frozen together with PREREG-recon-loc-neutral-loss (one run set, one scorer) when the tag
`prereg/recon-loc-1` names a commit that holds both files, `recon-loc/` with `runs.tsv` (§3) and `SHA256SUMS`.
Scored once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0. Nothing was preregistered for this option before (F5 changed no default).

## 1. The option and the claim

- **Option (shipped, unchanged).** `-recon_loc_detail` (#211, 1.18; `src/FASTagOptions.cpp:295`, writer
  `src/FASTag.cpp:4714-4735`). With `-recon_localize` it appends three `-recon_out` columns after `loc_ties`:
  `loc_evidence` (best site score less the best rival's; 0 on a tie or a one-residue region), `loc_sites` (every
  tied site, residue + 1-based protein position, `loc_site` first) and `pep_start` (#226; the peptide's first
  residue, 1-based in the protein). It changes no score and no other column.
- **Claim under test (keep/remove).** On public phospho data FASTag never saw: (a) the columns are exactly additive
  and internally consistent (D0, D0b); (b) `loc_evidence` is a usable confidence: calls with evidence ≥ 2 are right
  ≥ 95 % of the time and more often than evidence-1 calls (D1), and evidence separates right from wrong unique
  calls (D3); (c) `loc_sites` holds the true site for most tied calls, well above chance (D2).
- **Not claimed.** Agreement of `loc_site` itself (that is `-recon_localize`, not under test); any default change.

## 2. Development evidence

`output/wave-2026-12-02/f5-localization/RESULT.md`, `f5-followups/` (`eval_fu.py`, `eval/phos2.txt`); PXD003531
T_NO_02/03/04 (QE HCD), Phospho not given to FASTag, truth Sage 0.14.7 best isoform (rank 1, target, q ≤ 0.01) and
OpenMS AScore. Without neutral loss: evidence 1 right 0.895 (968) vs Sage / 0.956 vs consensus; evidence 2 0.980
(249) / 1.000; evidence ≥ 3 5/5. Tied-set coverage 0.904. `pep_start` = FASTA mapping 4555/4555. Columns 1-14
and the tag TSV identical with and without the option; no measurable run time (1.73 vs 1.73 s).
**AUROC (D3) was never computed on development data**: computed in the dry run (§7) before the freeze.

## 3. Data (shared with PREREG-recon-loc-neutral-loss)

**Excluded:** PXD003531 (dev), PXD045734 (F5 Ox/CAM arms), every phospho run of PXD000865 (delta-shifts dev and
held-out), PXD083668 (ion-trap MS2), PXD007058's EThcD runs (1.13 hybrid test), and every PXD a FASTag run of
localization work touched. This is the owner's rule ("never used in that option's development"), narrower than
the alkdbfree3 blanket rule: PXD068672 is named in an alkylation **candidate pool** in `output/` but was never
fetched or run. Owner to confirm (§8).

| study | PXD | content | truth | runs | role |
|---|---|---|---|---|---|
| L1 | PXD068908 | mouse 3T3-L1/imBA phospho, label-free, Q Exactive HF, HCD | MaxQuant 1.6.7 `msms.txt` with `Phospho (STY) Probabilities` | 8 of 20 `_PP` RAWs (~2.2 GB) | enriched |
| L2 | PXD068672 | human heart phospho, TMTpro 18plex, Q Exactive HF-X, HCD | MaxQuant 2.0.3 `msms.txt` with probabilities; authors' FASTA | 6 of 12 fractions (~1.6 GB) | enriched |
| L3 | PXD007058 | synthetic phosphopeptide library, Fusion, `pPeptideLibrary_pool1-5_HCDOT_rep1/2` | known sites (library list, JPR 2017 supplement) | 10 (~0.2 GB) | library, **conditional** |
| NY | PXD009449 | ProteomeTools pY pool, `..._Ymod_Phospho_200fmol_3xHCD_R1` | known site: the peptide's single Y (`sequences.fasta`) | 1 (0.6 GB) | library_pY |
| NU | PXD068397 | unenriched sibling of L2, same lab and HF-X, TMTpro | `msms.txt` | 3 (~1.4 GB) | unenriched |

- **Draw.** L1, L2, NU: runs sorted by name, evenly spread positions (as PREREG-extension-da-stop §3).
- **Eligibility, on author files only, before the freeze:** ≥ 200 confident phospho PSMs (one phospho, max
  probability ≥ 0.75) per enriched run; scans map (`Scan number`). L3 is included only if the library list is
  obtained, gives one site per peptide, and no pool holds two positional isomers of one sequence (else those
  peptides are dropped from the list before the freeze). NY: only peptides with exactly one Y; the list is written
  from `sequences.fasta` before the freeze.
- **FASTA:** L1 UniProt mouse UP000000589; L2/NU the authors' deposited FASTA; L3/NY the library sequences.
  Hashed at the freeze.

## 4. Pipeline (`recon-loc/run.sh`, frozen)

- **Binary.** The newest 1.21.x linux-x64 release at the freeze, read-only under `/ceph/ibmi/abi/oliver/opt`.
- **Common options** (dev F5 recipe): `-fragment_tolerance 20 -fragment_tolerance_unit ppm -extension 3
  -recon_fasta <FASTA> -recon_out recon.tsv -recon_localize -variable_modifications "Oxidation (M)"
  -fixed_modifications "Carbamidomethyl (C)"` (+ `"TMTpro (K)" "TMTpro (N-term)"` for L2/NU), `-threads 16`.
  Phospho is not given: a phosphorylation shows as a +79.966 gap.
- **Arms:** OFF (common), DET (+ `-recon_loc_detail -delta_out`), NL (+ `-recon_loc_detail
  -recon_loc_neutral_loss -delta_out`), NLX (+ `-recon_loc_neutral_loss`). This prereg reads OFF and DET.
- **Execution:** `run.sh <FASTag> runs.tsv <new dir>`; INVALID on any failure; `inputs.sha256`; `PREREG_DONE`.

## 5. Measures and gates (`recon-loc/score.py`, block `recon_loc_detail`)

**Unit** (as `eval_fu.py`): a DET row with |delta_mass − 79.96633| ≤ 0.01 and a site, one per (spectrum, peptide,
region), the spectrum's first in file order. **Truth** (`msms.txt`): rows of the run, not reverse, one sequence per
scan, exactly one phospho, the site = the highest `Phospho (STY) Probabilities` entry, confident at ≥ 0.75, no other
modification inside the region. Library: the listed site. **Evaluable:** truth peptide = placement peptide (I = L),
truth site inside the region. Unique call = `loc_ties` 1. NY spectra are excluded from D1-D3.

| gate | measure | threshold | dev |
|---|---|---|---|
| D0 | DET vs OFF | same rows in the same order; columns 1-14 identical; exactly `loc_evidence loc_sites pep_start` appended | identical |
| D0b | every DET row with a site | `loc_sites` first = `loc_site`; number of sites = `loc_ties`; a tie has evidence 0; evidence ≥ 0; the peptide's residue at `loc_site − pep_start` is `loc_site`'s; the FASTA protein at `pep_start` spells the peptide (I = L) | 4555/4555 |
| D1 | unique calls in regions of > 1 residue | evidence ≥ 2: ≥ 100 calls, accuracy ≥ 0.95, Wilson lower bound ≥ 0.92; evidence 1: ≥ 50 calls; accuracy(≥ 2) − accuracy(1) ≥ +0.03 | 0.980 vs 0.895 |
| D2 | tied calls (`loc_ties` > 1) | ≥ 100; truth in `loc_sites` ≥ 0.85 and ≥ 1.5 × the random expectation Σ ties / S-T-Y in region | 0.904 |
| D3 | unique calls in regions with ≥ 2 S/T/Y | ≥ 200; AUROC of `loc_evidence` (right vs wrong) ≥ 0.60 | dry run |

Reported without a verdict: per-study tables, the 0.99 tier, evidence ≥ 3, unique-call accuracy.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-recon-loc-detail".
- **Any fails:** `-recon_loc_detail` is removed in 1.22.0. Removal also removes `pep_start` (added to this option by
  #226): before the freeze the owner decides whether `pep_start` would then move to `-recon_localize`'s columns.
- INVALID executions are rerun from scratch.

## 7. Cost, staging, before the freeze

- **Staging** (`pxd get <PXD> --files ... [--dry-run]`): L1 8 RAW ~18 GB + `msms.txt` 440 MB + mqpar; L2 6 RAW
  ~10 GB + `msms.txt` 335 MB + FASTA; NU 3 RAW ~4 GB + `msms.txt`; NY 0.6 GB + `sequences.fasta`; L3 2.2 GB +
  the supplement. ~36 GB. Author tables first (eligibility), RAWs after the freeze.
- **Node time** (dax, 8 lanes × 16 threads): 28 runs × 4 arms; dev 2.0-2.2 s wall per run (32 threads, 27-29k MS2);
  a 2.2 GB HF RAW ~3× the spectra → < 10 s per arm plus RAW reading. ≈ 0.5 node-hour.
- **Dry run on development data** (PXD003531 T_NO_02/03/04 with a Sage-to-msms adapter, or the Sage truth through
  the same `evaluate()`): proves the scorer and gives D3's development value; it does not move thresholds unless
  D3's dev value is below 0.60, which goes to the owner before the freeze.

## 8. Open questions for the owner

1. Accept PXD068672/PXD068397 (named in an alkylation candidate pool, never run) as held-out?
2. L3 depends on a supplement table not on PRIDE; without it the claim rests on L1 + L2.
3. `pep_start` on removal (§6).

## 9. Review and changes

(to be filled after the adversarial review of this draft)
