# PREREG: `-recon_loc_detail` on fresh phospho data (held-out test of a 1.21 opt-in)

Status: **DRAFT r2, not frozen** (2026-12-08; revised after review, §9). No held-out RAW has been fetched and no
FASTag run of a held-out project exists. Frozen together with PREREG-recon-loc-neutral-loss (one run set, one
scorer) when the tag `prereg/recon-loc-1` names a commit that holds both files, `recon-loc/` with `runs.tsv` and
`FROZEN.sha256`, and `optins-common/`. Scored once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test before 2027-03-01, or removal in
1.22.0. Nothing was preregistered for this option before (F5 changed no default).

## 1. The option and the claim

- **Option (shipped, unchanged).** `-recon_loc_detail` (#211, 1.18; `src/FASTagOptions.cpp:295`, writer
  `src/FASTag.cpp:4714-4735`). With `-recon_localize` it appends three `-recon_out` columns after `loc_ties`:
  `loc_evidence` (best site score less the best rival's; 0 on a tie or a one-residue region), `loc_sites` (every
  tied site, residue + 1-based protein position, `loc_site` first) and `pep_start` (#226; the peptide's first
  residue, 1-based in the protein). It changes no score and no other column or output.
- **Claim under test (keep/remove).** On public phospho data FASTag never saw: (a) the columns are exactly additive
  and internally consistent (D0, D0b); (b) `loc_evidence` is a usable confidence: unique calls with evidence ≥ 2
  agree with the authors' site ≥ 95 % of the time, and more often than evidence-1 calls (D1); (c) `loc_sites` of a
  tied call holds the authors' site more often than its share of the region's S/T/Y predicts (D2).
- **Truth, stated narrowly.** "Agreement with the authors' MaxQuant site (argmax, localization probability ≥ 0.75,
  PEP ≤ 0.01)", and, where available, with the synthesis site of synthetic peptides. Not biological ground truth.
- **Not claimed.** Agreement of `loc_site` itself (that is `-recon_localize`); discrimination by AUROC (development
  AUROC over all unique multi-residue calls is 0.588, so D3 of r1 is reported only); any default change.

## 2. Development evidence

`output/wave-2026-12-02/f5-localization/RESULT.md`, `f5-followups/` (`eval_fu.py`, `eval/phos.txt`, `phos2.txt`);
PXD003531 T_NO_02/03/04 (QE HCD), Phospho not given to FASTag, truth Sage 0.14.7 best isoform (rank 1, target,
q ≤ 0.01) and OpenMS AScore. Without neutral loss: evidence 1 right 0.895 (968) vs Sage / 0.956 vs consensus;
evidence 2 0.980 (249 of 254) / 1.000; evidence ≥ 3 5/5. Tied-set coverage 0.904 (454/502; 2.42 tied sites on
average), including ties that span the whole region. `pep_start` = FASTA mapping 4555/4555. Columns 1-14 and the
tag TSV identical with and without the option; no measurable run time (1.73 vs 1.73 s). Yield: 254 evidence-≥ 2
calls from 12,988 Sage phospho PSMs (≈ 2 %).

## 3. Data (shared with PREREG-recon-loc-neutral-loss)

**Excluded:** PXD003531 (dev), PXD045734 (F5 Ox/CAM arms), every phospho run of PXD000865 (delta-shifts dev and
held-out), PXD083668 (ion-trap MS2), and every PXD in a FASTag run record of localization work (the run-record rule
of PREREG-extension-da-stop §3). PXD068672/PXD068397 appear only in an alkylation **candidate pool** (never fetched
or run): eligible under the owner's rule, to be confirmed (§8). PXD007058 was used in the 1.13 hybrid-ion **tag**
test (its EThcD U2OS runs), never in localization work: its HCD library runs are option-held-out.

| study | PXD | content | truth | runs | role |
|---|---|---|---|---|---|
| L1 | PXD068908 | mouse 3T3-L1/imBA phospho, label-free, Q Exactive HF, HCD | MaxQuant 1.6.7 `msms.txt` with `Phospho (STY) Probabilities` | sized (§3.1) of 20 `_PP` RAWs (~2.2 GB) | enriched |
| L2 | PXD068672 | human heart phospho, TMTpro 18plex, Q Exactive HF-X, HCD | MaxQuant 2.0.3 `msms.txt`; authors' FASTA | sized of 12 fractions (~1.6 GB) | enriched |
| L3 | PXD007058 | synthetic phosphopeptide library, Fusion, `pPeptideLibrary_pool1-5_HCDOT_rep1/2` | synthesis sites (JPR 2017 supplement) joined to the authors' PD identifications | 10 (~0.2 GB) | library, **conditional** |
| NY | PXD009449 | ProteomeTools pY pool, `..._Ymod_Phospho_200fmol_3xHCD_R1` | the authors' MaxQuant search (`SEARCH_Ymod_Phospho.zip`) per scan; site = the single Y | 1 (0.6 GB) | library_pY |
| NU | PXD068397 | unenriched sibling of L2, same lab and HF-X, TMTpro | `msms.txt` | 3 (~1.4 GB) | unenriched |

### 3.1 Sizing and draw (author files only, before the freeze)

- L1 and L2 runs are drawn in the evenly spread order (PREREG-extension-da-stop §3) until the drawn runs together
  hold **≥ 15,000 confident phospho PSMs** (one phospho, max probability ≥ 0.75, PEP ≤ 0.01): at the dev yield of
  ≈ 2 % that projects ≥ 300 evidence-≥ 2 calls; D1's accuracy and Wilson rule pass with probability 0.995 at 250
  calls and 0.999 at 300 if the true accuracy is the dev 0.98 (0.68 at 100 calls: review). Each study gets at least 4 runs. If all runs of both studies hold fewer, the
  shortfall is reported to the owner before the freeze.
- Eligibility: `mqpar.xml` `psmFdr` ≤ 0.01; the probability string's letters equal `Sequence` for every row; scans
  map. L3 is included only if (i) the synthesis list is obtained, (ii) the authors' identifications (exported from
  the deposited `.msf` before the freeze as `run, scan, peptide`) join it, (iii) no pool holds two positional
  isomers of one sequence (such peptides are dropped from the list); otherwise L3 is left out of the manifest
  before the freeze. NY: peptides with exactly one Y, from the authors' search per scan.
- **Library truth** is therefore `(run, scan, peptide, site)` from the authors' identification and the synthesis
  record, independent of FASTag's placement (review: a FASTag placement must not choose its own truth).
- **FASTA:** L1 UniProt mouse UP000000589; L2/NU the authors' deposited FASTA; L3/NY the library sequences.
  Duplicate identifiers with different sequences are invalid input.

## 4. Pipeline (`recon-loc/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The newest 1.21.x linux-x64 release at the freeze, read-only under `/ceph/ibmi/abi/oliver/opt`.
- **Common options** (dev F5 recipe): `-fragment_tolerance 20 -fragment_tolerance_unit ppm -extension 3
  -recon_fasta <FASTA> -recon_out recon.tsv -recon_localize -variable_modifications "Oxidation (M)"
  -fixed_modifications "Carbamidomethyl (C)"` (+ `"TMTpro (K)" "TMTpro (N-term)"` for L2/NU) `-delta_out delta.tsv
  -threads 16`. Phospho is not given: a phosphorylation shows as a +79.966 gap (+384.173 when the N-terminal label
  sits in an N-side gap).
- **Arms:** OFF (common + `-census_out`, the MS2 list for the join), DET (+ `-recon_loc_detail`), NL (+
  `-recon_loc_detail -recon_loc_neutral_loss`), NLX (+ `-recon_loc_neutral_loss`). This prereg reads OFF and DET.
- **Execution:** `run.sh <FASTag> runs.tsv <new dir>`; frozen hashes checked; INVALID on any failure; `PREREG_DONE`.

## 5. Measures and gates (`recon-loc/score.py`, block `recon_loc_detail`)

**Unit** (as `eval_fu.py`): a DET row whose gap is a phosphorylation (|Δ − 79.96633| ≤ 0.01 Da, or |Δ − label −
79.96633| ≤ 0.01 with the run's N-terminal label) and that has a site; one per (spectrum, peptide, region), the
spectrum's first in file order. Site index = `loc_site` position − `pep_start` (0-based); `region` is inclusive and
0-based (`src/TagRecon.cpp:120-131`). **Truth** (`msms.txt`): rows of the run, not reverse, PEP ≤ 0.01, exactly one
phospho, the site = the highest `Phospho (STY) Probabilities` entry, confident at ≥ 0.75, no other modification
inside the region; a scan whose PSMs disagree is dropped. **Join (INVALID otherwise):** ≥ 200 truth scans per
enriched run (30 per library run), ≥ 95 % of them MS2 of the run. **Evaluable:** truth peptide = placement peptide
(I = L), truth site inside the region. Unique call = `loc_ties` 1. NY and NU do not enter D1-D2.

| gate | measure | threshold | dev |
|---|---|---|---|
| D0 | DET vs OFF | exact 14 / 17-column headers; same rows in the same order; columns 1-14 identical; `tags.tsv` and `-delta_out` byte-identical and non-empty | identical |
| D0b | every DET placement row | the FASTA protein at `pep_start` spells the peptide (I = L); with a site: `loc_sites` distinct, their number = `loc_ties`, the first = `loc_site`, every site inside the region on its residue; a tie has evidence 0; evidence ≥ 0 | 4555/4555 |
| D1 | unique calls in regions of > 1 residue | evidence ≥ 2: ≥ 250 calls, accuracy ≥ 0.95, Wilson lower bound ≥ 0.92, and ≥ 0.90 in each study with ≥ 30 such calls; evidence 1: ≥ 50 calls; accuracy(≥ 2) − accuracy(1) ≥ +0.03 | 0.980 vs 0.895 |
| D2 | tied calls whose tied S/T/Y are a strict subset of the region's S/T/Y | ≥ 100; the authors' site in `loc_sites` ≥ 0.80, and ≥ 0.15 above the mean expectation (tied S/T/Y ÷ region S/T/Y) | 0.904 (all ties); restricted value from the dry run |

Reported without a verdict: AUROC of `loc_evidence` on unique calls with ≥ 2 S/T/Y (and its class counts), the 0.99
tier, evidence ≥ 3, overall unique-call accuracy, per-study tables, exclusions by reason.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-recon-loc-detail".
- **Any fails:** `-recon_loc_detail` is removed in 1.22.0. Removal also removes `pep_start` (added to this option by
  #226): before the freeze the owner decides whether `pep_start` would then move to `-recon_localize`'s columns.
- INVALID executions are rerun from scratch.

## 7. Cost and staging

- **Staging** (`pxd get <PXD> --files ... [--dry-run]`): author tables first (L1 `msms.txt` 440 MB + mqpar; L2
  `msms.txt` 335 MB + FASTA; NU `msms.txt`; NY `SEARCH_Ymod_Phospho.zip` 3.7 GB + `sequences.fasta`; L3 `.msf` files
  + supplement). RAWs after the freeze: L1 4-20 × 2.2 GB, L2 4-12 × 1.6 GB, NU 3 × 1.4 GB, NY 0.6 GB, L3 2.2 GB:
  **~20-70 GB** depending on the sizing.
- **Node time** (dax, 8 lanes × 16 threads): ≤ 40 runs × 4 arms; dev 2.0-2.2 s wall per run (32 threads, 27-29k
  MS2); an HF RAW of ~3× the spectra < 10 s per arm plus RAW reading. **≈ 0.5-1 node-hour.**

## 8. Freeze checklist and owner questions

1. Sizing and eligibility record (§3.1); the L3 and NY identification exports; `runs.tsv`; `FROZEN.sha256`.
2. **Dry run** with the frozen scripts on PXD003531 T_NO_02/03/04 (truth: the dev Sage PSMs converted to the
   `library` truth format, run/scan/peptide/site), plus the `msms` reader on the real L1, L2, NU and NY author
   tables (truth only). Gives D2's restricted development value and the dev AUROC; thresholds do not move.
3. Owner: accept PXD068672/PXD068397 as held-out; L3 depends on a supplement not on PRIDE (without it the claim
   rests on L1 + L2); `pep_start` on removal (§6).

## 9. Review of the draft and changes (2026-12-08)

Reviews of commit faaf1484: `output/backlog-2026-12-08/prereg-optins/review-recon-loc-detail/` (codex
gpt-6.2-astra, kimi). Both: revise before freezing. Verified and changed:
- **D2's chance expectation could exceed 1, and whole-region ties cover by construction** (codex): expectation over
  tied S/T/Y only; ties spanning every S/T/Y excluded.
- **Broken joins could pass or fail the option** (both): manifest with both enriched studies required, truth bound
  to the run, census join check → INVALID.
- **TMTpro N-terminal label + phospho gaps (+384.17) were excluded and would fail N7** (codex; C++ test
  `test/tagrecon_test.cpp:586-611`): label-aware phospho gaps.
- **Library truth was chosen by FASTag's own placement** (codex): per-scan authors' identifications.
- **MaxQuant parsing** (both): PEP filter, probability letters checked against `Sequence`, finite probabilities,
  `(ph)` syntax, conflicting PSMs of a scan dropped; truth claim narrowed to agreement with the authors' argmax.
- **D1 under-powered at 100 calls (pass probability 0.68 at a true 0.98)** (both): ≥ 250 calls, sizing from the
  author tables, per-study floor.
- **D3 AUROC: dev value 0.588 on all unique multi-residue calls; undefined without wrong calls** (both): reported.
- **D0/D0b weaker than the CLI test** (both): exact schemas, tag and `-delta_out` identity (every arm writes
  `-delta_out`), all tied sites checked, `pep_start` on every placement, duplicate FASTA identifiers invalid.
- **Promised reported measures missing; runner** (both): added; frozen hashes, INVALID on launcher errors.

Disagreement noted: kimi called PXD007058 "used in localization validation"; `doc/HYBRID-IONS.md:84-100` shows a tag
test only (codex agrees), so its HCD library runs stay option-held-out.
