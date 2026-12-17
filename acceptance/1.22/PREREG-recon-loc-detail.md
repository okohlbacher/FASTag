# PREREG: `-recon_loc_detail` on fresh phospho data (held-out test of a 1.21 opt-in)

Status: **DRAFT r3e, not frozen; not freeze-ready until the new pool exists (§3.2).** r3e (2026-12-17) records the
owner's answers of 2026-12-17 (§8.3): r3's thresholds accepted, with r2's "thresholds do not move" on the record
(§8.2); L3 left out, no exception; `pep_start` moves to `-recon_localize`'s columns on removal (§6); N5 unchanged; the
newest release at the freeze (§4); and the owner's PRIDE rule as extended on 2026-12-17, under which NU and NY are
spent as well as L1 and L2, so every role needs a new pool from a committed metadata-only search (§3 r3e, §3.2). No
PRIDE search for that pool has been run and no candidate has been looked at.
History: r2 2026-12-08 after review (§9); r3 2026-12-16 after the development dry run (§10), corrected the same day
after an independent review (exclusion audit, L1 truth-scan range, r2's "thresholds do not move" (§8.2), N5's unit
bound, residual risks); r3b the same day: every gate threshold in one table, `recon-loc/thresholds.tsv`; the
exclusion audit by the shared tool; r2's history corrected, §8.2; r3c the same day: the r2 values and r3 proposals
pinned in `score.py`, how an owner exception for L3 would be applied, the audit's local branches; r3d: the owner's
PRIDE rule of 2026-12-16, §3. No held-out RAW has been fetched and no FASTag run of a held-out project exists. The
author tables of §3.1 were read before the freeze on 2026-12-16 (counts, as r3 prescribed; since r3e such reads come
after the tag); and on 2026-12-08 the research for draft r1 read the header and first rows of L1's and L2's
`msms.txt` and printed their protocols (§3 r3d). Frozen together with PREREG-recon-loc-neutral-loss (one run set, one
scorer) when the tag `prereg/recon-loc-1` names a commit that holds both files, `recon-loc/` with the pool's selection
record and `FROZEN.sha256`, and `optins-common/`; the post-tag author-file steps and the RAWs are hashed in a dated
amendment file the runner checks (§8.1). Scored once; later changes are dated amendments.

Owner decision 2026-12-05 (Q23) and 2026-12-08: a preregistered held-out test, or removal; owner 2026-12-09: no
removal deadline (the 2027-03-01 date is void; options may be added or removed at any time). Nothing was preregistered for
this option before (F5 changed no default).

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
held-out), PXD083668 (ion-trap MS2), and since r3d-r3e the spent or left-out studies L1, L2, NU, NY and L3 and four
more projects read on 2026-12-08 (`recon-loc/fixed-exclusions.txt`), and every PXD that the shared tool
`optins-common/exclusions.py` (PREREG-extension-da-stop §3, PR #376) excludes: one named in a run record (any text file
that is not a selection record: run manifests and lists, run logs, FASTag and dry-run outputs, results) or with a RAW
in the group mirror. PXD068672/PXD068397 appear only in selection records (alkylation candidate lists, pools and draw
orders; never drawn, fetched or run): eligible under the owner's rule, to be confirmed (§8). (r3d: under the owner's
PRIDE rule of 2026-12-16 L2 is spent by the reading of 2026-12-08; r3e: NU is spent too, end of this section.)
PXD007058 (L3) is in run
records of the 1.13 hybrid-ion **tag** test (its EThcD U2OS runs; no localization work), so the tool excludes it.
**r3e: the owner left L3 out, with no exception (2026-12-17);** `recon-loc/allow-exclusions.txt` stays comments
only, PXD007058 is in `recon-loc/fixed-exclusions.txt`, and N6 of PREREG-recon-loc-neutral-loss is N/A.

**The table below is the r3d selection. Since r3e every study in it is spent or left out; it is kept as the record,
and §3.2 replaces it.**

| study | PXD | content | truth | runs | role |
|---|---|---|---|---|---|
| L1 | PXD068908 | mouse 3T3-L1/imBA phospho, label-free, Q Exactive HF, HCD | MaxQuant 1.6.10.43 `msms.txt` with `Phospho (STY) Probabilities` | 4 of 20 `_PP` RAWs (§3.1; 8.7 GB) | enriched; **spent (r3d)** |
| L2 | PXD068672 | human heart phospho, TMTpro 18plex, Q Exactive HF-X, HCD | MaxQuant 2.0.3 `msms.txt`; authors' FASTA | 4 of 12 fractions (6.5 GB) | enriched; **spent (r3d)** |
| L3 | PXD007058 | synthetic phosphopeptide library, Fusion, `pPeptideLibrary_pool1-5_HCDOT_rep1/2` | synthesis sites (JPR 2017 supplement) joined to the authors' PD identifications | 10 (~0.2 GB) | library; **left out (owner 2026-12-17, no exception)** |
| NY | PXD009449 | ProteomeTools pY pool, `02330a_BA4_4087_1_PTM_TrainKit_Ymod_Phospho_200fmol_3xHCD_R1` | the authors' MaxQuant search (`SEARCH_Ymod_Phospho.zip`) per scan (`ny_truth.py`); site = the single Y | 1 (0.64 GB) | library_pY; **spent (r3e)** |
| NU | PXD068397 | unenriched sibling of L2, same lab and HF-X, TMTpro | none needed (no truth is read) | 3 of 12 (4.2 GB) | unenriched; **spent (r3e)** |

**Exclusion audit (2026-12-16).** The shared tool (#376's `exclusions.py`, r3c; scan of the repository checkouts,
`output/` and `work/` at 15:27 CET, `work/scratch/wave-1216/prereg-trio/exclusions-r3c-*`) finds L1, L2, NU and NY in
0 run records and none with a RAW in the mirror: they pass. PXD007058 (L3) is in 52 run-record files, copies of four
files of the 1.13 hybrid tag test (`doc/HYBRID-IONS.md`, `acceptance/archive/acc113r/hybrid/1.13/PREREG-hybrid.md`,
its `results/verdict.log`, three in each of 17 checkouts, and `output/backlog-1.13/hybrid/RESULT-heldout.md`):
excluded. (The tool reported 55: the scan's roots overlap, this checkout lying under `work/`, and r3c-r3d counted its
three copies twice; #376's r3e tool counts each file once, by real path.) #376's r3d tool (PRIDE file listings also
selection records; `--allow`) gives the same at 16:48 CET (52 files; reported 55), run with this branch's
comments-only `allow-exclusions.txt` (`work/scratch/wave-1216/prereg-trio/exclusions-r4/r4-c-report.tsv`); none of
the five is in a reclassified file listing. A rescan at 17:08 CET gave the same list, with PXD007058 in 64 files
(reported 67): four worktrees created at 17:05-17:06 hold three more copies each of the same hybrid tag-test files.
The r3e tool (17:27 CET, Mac, same roots and mirror dump, `exclusions-r5/`) reports 64 and excludes the same PXDs as
the r3d tool on the same tree. The tool counts PRIDE project records (r3c) and file records (r3d) as selection records;
PREREG-extension-da-stop's Q6 (does PRIDE metadata spend a PXD?) was **decided on 2026-12-16** by the owner's rule
(r3d, at the end of this section): the PRIDE records below do not spend a PXD, but the reading of 2026-12-08 spends L1
and L2. By hand, over every branch
of the repo (the remote ones and the local-only ones): no FASTag run, staged or selected list, or result names L1, L2,
NU or NY. Every place they do appear
(branch in brackets; candidate, pool, draw-order, exclusion and PRIDE-record files only, none drawn, selected or
staged):
- **PXD068908 (L1):** the 1.12 candidate list `acceptance/1.12/inputs/h2r_pride_candidates.tsv` (10 `acc113r/*` branches
  plus `acc114/acqcheck3`, `acc114/compltol3`, `acceptance/1.12` and `acceptance/1.13`; also eight local branches
  that were never pushed, `acc/b113-digqual`, `acc113-chimeric`, `acc113-compltol-local`, `acc113-hdrcharge`,
  `acc113-labelcall`, `acc113/ax`, `acc113/census` and `acc113/shifts`, where it is the only file naming L1, L2 or NU
  and none names NY; selection records only) and its copies in
  `acceptance/1.13/msfragger2/` [`post1131/msfragger-heldout2`], `acceptance/1.14/exactonly/` [`acc114/exactonly`] and
  `acceptance/1.15/msfcalib/` [`acc115/msfcalib`]; the PRIDE record of its sibling data set PXD069112
  (`output/wave-2026-12-02/alkylation-dbfree/heldout3/inputs/records/`).
- **PXD068672 (L2):** the same four candidate lists; status "eligible", not selected, in the label-discovery pools
  `acceptance/1.13/labeldisc3/manifests/pool.tsv` [`acc113r/labeldisc3`] and `acceptance/1.13.1/labeldisc4/manifests/pool.tsv`
  [`post1131/labeldisc-heldout4`, `-heldout5`]; the exclusion lists of compltol3 [`acc114/compltol3`], msfragger2,
  exactonly and msfcalib; alkdbfree3's candidate list, pool, draw order (rank 275, not drawn) and record hashes
  [`prereg/alkdbfree3`; the run used 104 other PXDs, `heldout_runs.tgz`]; the alkylation held-out inputs
  (`output/wave-2026-12-02/alkylation-dbfree/heldout*/inputs/`); the psmv2 harness's exclusion list (reserved, not used).
- **PXD068397 (NU):** the same four candidate lists; "eligible", not selected, in the labeldisc3 pool; "excluded_pxd"
  in the labeldisc4 pool; the exclusion lists of labeldisc4, labeldisc5 [`post1131/labeldisc-heldout4`, `-heldout5`],
  labeldisc-nocall [`archive/acc113r/labeldisc-nocall`], acqcheck2 [`acc113r/acqcheck`, `acc114/acqcheck3`], compltol3,
  hybrid [`acc113r/hybrid`], msfragger [`acc113r/msfragger`], msfragger2, exactonly and msfcalib; alknodb's draw order
  and prescreen (rank 2674, "candidate_not_read") [`acc113r/alknodb`]; alkdbfree3's lists (rank 982, not drawn); the
  alkylation held-out inputs and `alkylation-dbfree/sel/prescreen.tsv` in `output/`; the psmv2 exclusion list.
- **PXD009449 (NY):** the labeldisc4 pool (status "text_does_not_state_family") [`post1131/labeldisc-heldout4`,
  `-heldout5`]; the AspN prereg's trypsin control order `acceptance/1.14/aspn/inputs/control_trypsin_order.tsv`
  (position 657, not drawn) [`acc114/aspn`]; the exclusion lists of compltol3, msfragger2, exactonly and msfcalib.

The 2026-12-08 reviews of the opt-in preregistrations (`output/backlog-2026-12-08/prereg-optins/review-*/`) name all
four. Also on 2026-12-16: the extension-da-stop agent's PRIDE searches, mirror listing and exclusion lists
(`work/scratch/wave-1216/prereg-extension/`) name L1, L2, NU or NY as excluded or as mirror entries (selection records
for the tool). The author tables of §3.1 entered the /ceph mirror on 2026-12-16 (this sizing; no RAW); the tool's mirror
rule counts RAW files only.

**r3d: the owner's PRIDE rule of 2026-12-16** (PREREG-extension-da-stop §11 Q6, decided): "Reading the fields a
frozen selection rule reads (description, organism part, instrument, file list) keeps a PXD eligible; reading result
or search files, or browsing a project by hand (an agent reading its text to develop a rule counts), spends it." The
PRIDE project and file records above are metadata and spend nothing. What else was read, per the project's Claude
session records:
- **2026-12-08, 04:44-04:50 CET, the research subagent of draft r1** (the candidate search behind §3's table):
  - it read the header and first rows of `msms.txt` (a 40 kB range request; columns, modified sequences, phospho
    probabilities) of L1 PXD068908, L2 PXD068672, and of PXD068395, PXD071012, PXD074392 and PXD083668 (fixed already),
    and the header of PXD000138's `msms.txt`;
  - it printed the sample and data processing protocols, title, organism, instrument, quantification and PTMs of L1,
    L2, PXD068395 and PXD083668, and picked L1 and L2 from them;
  - for NU PXD068397 and NY PXD009449 it printed metadata only (title, instrument, organism, PTMs, software, file list;
    the listing of NY's search archive failed). L3 PXD007058: its paper was read (excluded anyway).
- **2026-12-16, this draft's sizing and truth export** (§3.1, through the committed `sizing.py` and `ny_truth.py`):
  L1's and L2's `msms.txt` and `mqpar.xml`, NU's `mqpar.xml` (a search parameter file), and NY's authors' search
  (`SEARCH_Ymod_Phospho.zip`).

Consequences: **L1 and L2 are spent** (result rows read and protocols read by hand on 2026-12-08, before any rule of
this draft existed). **NU and NY are spent if the reads this draft's own protocol makes before the freeze count**; the
rule's text says reading result or search files spends a PXD, and PREREG-extension-da-stop Q1 asks the same for its
eligibility step. They stay eligible only by an owner exception for the committed `sizing.py` and `ny_truth.py` (§8.3).
(Answered 2026-12-17: the reads count and there is no exception; r3e below.)
Either way the enriched role (L1, L2: the studies the gates are scored on) needs a new pool: a committed
metadata-only search run unchanged, with nobody reading a candidate's text or files by hand, and sizing after the
tag. L3 stays excluded. Still valid: the harness, `score.py` and its pinned thresholds, the readers and the development dry run
(§10). r3d adds L1, L2 and the four other projects whose `msms.txt` was read on 2026-12-08 to
`recon-loc/fixed-exclusions.txt`; the §8.1 exclusion check then reports L1 and L2 as excluded.

**r3e: the owner's PRIDE rule as extended on 2026-12-17.** Pre-freeze reads of authors' result files by committed
scripts also spend a PXD; such reads (eligibility, draw, sizing) move after the freeze tag, their outputs hashed and
checked by the runner. Consequences:
- **NU PXD068397 and NY PXD009449 are spent.** On 2026-12-16 the committed `sizing.py` read NU's `mqpar.xml`, and
  `ny_truth.py` read NY's search (`SEARCH_Ymod_Phospho.zip`, its `msms.txt`), whose export `n5_bound.py` then read.
  r3e adds both to `recon-loc/fixed-exclusions.txt` with that reason, and PXD007058 (L3, left out by the owner).
  With #376's `exclusions.py` on an empty root, all five of L1, L2, NU, NY and L3 come out excluded (`fixed`).
- **Every study of the table is spent or left out, so every role needs a whole new pool:** enriched (two studies,
  the D1-D2 and N1-N4 studies), unenriched (one study, 3 runs) and library_pY (one study, 1 run; most of N5's units
  came from NY), the counts `score.py` fixes. §3.2 gives the procedure.
- **The author-file steps move after the tag:** eligibility, sizing and the draw (§3.1), the library truth export
  and N5's bound. Their outputs, the author files and the RAWs are hashed in a dated amendment file that the runner
  checks before any job (§8.1).
- Still valid: the harness, `score.py` with its pinned thresholds (`value` now at the owner's answer, §5), the
  readers and exporters as code, and the development dry run (§10). Void: the 2026-12-16 sizing and draw, the NY
  truth export and N5's bound of 218 units (all on spent studies). `recon-loc/runs.tsv` still lists the spent draw;
  it stays only as the list of runs that `run.sh` keeps out of any development dry run, and the post-tag draw
  replaces it.

### 3.1 Sizing and draw (author files only; since r3e after the freeze tag; `recon-loc/sizing.py`)

r3e: the rules below apply unchanged to the new pool's studies (§3.2), with "L1 and L2" read as the two enriched
studies, "NU" as the unenriched study and "NY" as the library_pY study; they run after the tag. The 2026-12-16
results in this section are void (spent studies) and stay as the record of the method's first use.

- L1 and L2 runs are drawn in the evenly spread order (PREREG-extension-da-stop §3: eligible runs in byte order of
  the name, n of N at positions floor(k·(N−1)/(n−1) + ½)) until the drawn runs together hold **≥ 15,000 confident
  phospho PSMs** (one phospho, max probability ≥ 0.75, PEP ≤ 0.01; counted by `score.py`'s own reader). Each study
  starts at 4 runs; while short, the study with fewer drawn confident PSMs gets one more run. At the dev yield
  (258 evidence-≥ 2 calls from 12,738 Sage phospho PSMs, §10) 15,000 projects ≥ 300 calls; D1 passes with
  probability 0.998 at 258 calls if the true accuracy is the dev 0.981.
- **Result (2026-12-16, `output/w1216-prereg-localization/sizing/`; void since r3e):** both studies eligible in full (20 and 12
  runs); the minimum already holds **30,384** confident PSMs, so 4 runs each:
  L1 positions 0, 6, 13, 19 = `3T3L1_Co1_PP` (3,768), `3T3L1_Vas2_PP` (3,767), `imBA_Co4_PP` (4,440),
  `imBA_Vas5_PP` (3,716); L2 positions 0, 4, 7, 11 = `CCE20230626_…_Phospho_TMTPro_f1_hfx1` (3,396), `…_f5_hfx1`
  (3,738), `CCE20230627_…_Phospho_TMTPro_f11_hfx1` (3,553), `…_f9_hfx1` (4,006). NU (3 of 12, positions 0, 6, 11):
  `CCE20230628_Tommy_Martin_LeslieLeinwandLab_TMTPro_f1_hfx1`, `CCE20230629_…_TMTPro_f10_hfx1`, `…_f9_hfx1`.
- Eligibility: `mqpar.xml` `<peptideFdr>` ≤ 0.01 (MaxQuant's PSM FDR; an mqpar has no `psmFdr`): 0.01 in L1, L2
  and NU; the reader accepts every row of both `msms.txt` (letters of the probability string = `Sequence`, finite
  probabilities, PEP); ≥ 200 truth scans per run (3,440-12,330 in L1, 6,597-8,063 in L2). Scans map: checked at
  run time by the join (INVALID). L3: left out (owner 2026-12-17; r3 had included it only with the synthesis list,
  a `.msf` export of the authors' identifications and no positional isomers in a pool). NY (r3e: the library_pY
  study): peptides with exactly one Y, from the authors' search per scan (`ny_truth.py`'s rules).
- **Library truth** is therefore `(run, scan, peptide, site)` from the authors' identification and the synthesis
  record, independent of FASTag's placement (review: a FASTag placement must not choose its own truth).
- **FASTA:** L1 the frozen binary's own `mouse` proteome (`share-FASTag-alkylation/mouse.fasta.gz`, UniProt
  UP000000589 release 2026_04, 17,279 entries, uncompressed sha256 e4b7e377…9829), staged uncompressed (the authors'
  2020 mouse reference set with isoforms, 55,408 sequences, is not deposited); L2/NU the authors' deposited FASTA
  (`uniprot_Human_UP000005640_79740proteins_20601genes_downloaded_20220826.fasta`, sha256 20d97cb8…e215, the same
  file in both projects); NY the deposited `sequences.fasta` (sha256 153231e6…f697) with each packet's name as its
  identifier (`ny_truth.py`; all six headers start "Packet:", which would make FASTag's `protein` column and the
  scorer's lookup ambiguous; sequences unchanged, sha256 dd70d1ea…c7c3). Duplicate identifiers with different sequences are
  invalid input (none in these files). **Owner 2026-12-17:** L1's FASTA is the bundle's `mouse` proteome. For the
  new pool (§3.2) the same choice is the rule: the authors' deposited FASTA when the file list holds exactly one
  `.fasta`, else the frozen binary's bundled proteome of the study's organism (`share-FASTag-alkylation`: human,
  mouse, yeast, *E. coli*).

### 3.2 The new pool (r3e; owner 2026-12-17; not yet run)

The owner's answer: a whole new pool from a committed metadata-only search, run once unchanged, with nobody reading a
candidate's text or files by hand. The procedure has the form of PREREG-extension-ppm-stop §3 (its committed
`extension-ppm-stop/pride_search.py`) and of PREREG-extension-da-stop §11 Q8. **No search has been run and no
candidate has been looked at; until the steps below are done this draft is not freeze-ready.**

1. **The script.** `recon-loc/pride_search.py` is written and committed before it is run. It reads PRIDE Archive v3
   metadata only: project records (title, description, sample and data processing protocols, keywords, instruments,
   organisms, PTMs, publication date) and file lists (names and sizes). It downloads and opens no file. Its rules
   (step 3) are in the script, its query terms and page counts fixed in it. It is tested offline only, on a fixture
   of made-up records (no real accession, no live query).
2. **One run, unchanged.** It is then run once, on a recorded date, with the exclusion list of §3 (the shared tool's
   `exclusions.tsv`, built with `recon-loc/fixed-exclusions.txt`) so that excluded PXDs are skipped before their file
   lists are fetched. Its output (the raw search, the candidates and one ranked TSV per role) is the selection record,
   committed with `git add -f` and hashed in `FROZEN.sha256`. A run that fails (network, API) is repeated with the
   same script. A changed script is a dated amendment before the freeze, and the earlier output stays on the record.
   The rows it prints are the fields the rule reads; nobody reads a candidate's PRIDE text, protocols, paper or files
   by hand, and the rule is not adjusted after its output has been seen.
3. **Rules.** Common to all roles: every instrument an Orbitrap with HCD MS2 (Q Exactive family, Orbitrap Exploris
   240/480, Orbitrap Fusion, Fusion Lumos, Eclipse); exactly one organism, one of human, mouse, yeast or *E. coli*
   (the proteomes the release bundles, §3.1 FASTA); no DIA, SWATH, single-cell, cross-linking, glyco, ubiquitin,
   acetylome or immunopeptidomics term; label-free or TMTpro (the labels `run.sh` knows): any other label term (TMT
   other than TMTpro, iTRAQ, SILAC, dimethyl) rules a project out; 6-60 RAW files, ≤ 60 GB of RAW; newest first by
   publication date. Per role:
   - **enriched** (two studies): a phosphopeptide enrichment named (phospho, phosphoproteome, TiO2, IMAC, Fe-NTA) or
     phosphorylation among the PTMs; MaxQuant named; a MaxQuant `msms.txt` or txt archive in the file list. The
     first two after exclusions with distinct instrument models; then two reserves, the next by date. (Whether the
     archive holds `mqpar.xml` and the `Phospho (STY) Probabilities` column is known only after the tag, step 5.)
   - **unenriched** (one study, 3 runs): none of the enriched role's phospho terms, no other enrichment or PTM term;
     no result file needed (`score.py` reads no truth for this role). The first after exclusions; one reserve.
   - **library_pY** (one study, 1 run): synthetic peptides named (synthetic peptide, peptide library,
     ProteomeTools) together with phosphotyrosine (phosphotyrosine, pTyr, pY, Phospho (Y)); a MaxQuant `msms.txt`, txt
     or search archive and a `.fasta` in the file list. The first after exclusions; one reserve.
   A project picked for one role is not used for another. A study another preregistration in flight also picks stays
   with the one frozen first; the other replaces it with its next reserve through a line in its fixed list
   (PREREG-extension-ppm-stop §11 Q6).
4. **The exclusion check** (#376's `exclusions.py`, as in §8.1) with the search's picks and reserves as
   `--candidates`; an excluded pick is replaced by the next candidate of its role, by the rule. The picks and
   reserves are written to `recon-loc/pool.tsv` (`git add -f`) and hashed at the freeze.
5. **After the freeze tag only:** `pxd get` of each pick's author files (MaxQuant `msms.txt` or archive, `mqpar.xml`,
   the FASTA; never a RAW); eligibility, sizing and the draw (`sizing.py`, §3.1; an enriched study needs
   `mqpar.xml` with `<peptideFdr>` ≤ 0.01, else none of its runs is eligible); the library_pY truth export
   (`ny_truth.py`'s rules; its FASTA rewrite only when the deposited FASTA repeats an identifier) and its one run,
   the first by byte order of the name among runs with ≥ 30 truth scans (the scorer's library floor; the evenly
   spread order with n = 1); `runs.tsv`; N5's bound (`n5_bound.py`, reported only); then the drawn RAWs. A pick that
   fails eligibility, or whose reader stops, is replaced by its role's next reserve, deterministically. A role left without
   an eligible study is reported to the owner before any RAW is fetched (not decidable without an amendment).
   Everything this step writes or reads (author files, `sizing.tsv`, `draw.tsv`, the truth export, `runs.tsv`, the
   RAWs) is hashed in a dated amendment file, committed, and checked by the runner before any job.

Consequence for N5 (PREREG-recon-loc-neutral-loss §5, §9): the author tables are read only after the tag, so N5's
floor of 60 units can no longer be checked against them before the freeze. Development and the r3d tables put most
reachable units in the pY library (NY 122 of 218); a new library_pY study with fewer single-Y peptides makes a
shortfall, which FAILs N5 (owner's option (a), `floor_met`), more likely.

## 4. Pipeline (`recon-loc/run.sh`, `optins-common/run_lib.sh`; frozen)

- **Binary.** The newest linux-x64 release at the freeze (owner 2026-12-17; 1.24.1 on 2026-12-17; the dry run used
  1.23.2, release asset sha256 af75911b…a2fe), read-only under `/ceph/ibmi/abi/oliver/opt`, hashed in `FROZEN.sha256`.
- **Common options** (dev F5 recipe): `-fragment_tolerance 20 -fragment_tolerance_unit ppm -extension 3
  -recon_fasta <FASTA> -recon_out recon.tsv -recon_localize -variable_modifications "Oxidation (M)"
  -fixed_modifications "Carbamidomethyl (C)"` (+ `"TMTpro (K)" "TMTpro (N-term)"` for TMTpro studies) `-delta_out delta.tsv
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
(I = L), truth site inside the region. Unique call = `loc_ties` 1. The library_pY and unenriched runs (NY and NU in
r3d) do not enter D1-D2.

**Thresholds** (r3b): the scorer reads every number of D1-D2 and N1-N5 (PREREG-recon-loc-neutral-loss §5) from one
table, `recon-loc/thresholds.tsv` (key, `value`, `r2`, `r3_proposal`). A value equal to neither, or a missing,
repeated or unknown key, makes the run INVALID; `result.json` records the values and the table's sha256. **r3e:
`value` holds the owner's answer of 2026-12-17, r3 accepted** (D2 0.75 here; N2 ≥ 100 at 0.70 and N3 5 % in
PREREG-recon-loc-neutral-loss §5; every other key has r2 = r3); `score.py --thresholds` prints `(r3)` for those four
keys. r2 had said thresholds do not move after the dry run; the owner accepted the move knowingly (§8.2).

| gate | measure | threshold | dev |
|---|---|---|---|
| D0 | DET vs OFF | exact 14 / 17-column headers; same rows in the same order; columns 1-14 identical; `tags.tsv` and `-delta_out` byte-identical and non-empty | identical |
| D0b | every DET placement row | the FASTA protein at `pep_start` spells the peptide (I = L; the protein read as FASTag indexes it, ASCII letters only, so a `*` is not counted); with a site: `loc_sites` distinct and ascending, their number = `loc_ties`, the first = `loc_site`, every site inside the region on its residue; 0 ≤ evidence ≤ `loc_score`; evidence 0 on a tie and on a one-residue region; without a site `loc_evidence` and `loc_sites` empty (the CLI test's row invariants) | 1,647,106 rows (dry run) |
| D1 | unique calls in regions of > 1 residue | evidence ≥ 2: ≥ 250 calls, accuracy ≥ 0.95, Wilson lower bound ≥ 0.92, and ≥ 0.90 in each study with ≥ 30 such calls; evidence 1: ≥ 50 calls; accuracy(≥ 2) − accuracy(1) ≥ +0.03 | 0.980 vs 0.895; dry run 0.981 (253/258) vs 0.894 (869/972) |
| D2 | tied calls whose tied S/T/Y are a strict subset of the region's S/T/Y | ≥ 100; the authors' site in `loc_sites` ≥ 0.75 (r3, accepted by the owner 2026-12-17; r2 had 0.80 and "thresholds do not move", §8.2, §10), and ≥ 0.15 above the mean expectation (tied S/T/Y ÷ region S/T/Y) | 0.830 vs expectation 0.455 (212 ties, dry run) |

Reported without a verdict: AUROC of `loc_evidence` on unique calls with ≥ 2 S/T/Y (and its class counts), the 0.99
tier, evidence ≥ 3, overall unique-call accuracy, per-study tables, exclusions by reason.

## 6. Outcome

- **All gates pass:** the option stays opt-in; help and README say "validated by PREREG-recon-loc-detail".
- **Any fails:** `-recon_loc_detail` is removed in the next minor release (a `data/cli/removed-options.tsv` row).
  `pep_start` (added to this option by #226) does not go with it: it moves to `-recon_localize`'s columns (owner
  2026-12-17).
- INVALID executions are rerun from scratch.

## 7. Cost and staging

- **Staging** (`pxd get <PXD> --files ...`): r3e: the new pool's author files and then its drawn RAWs are fetched
  after the tag (§3.2 step 5) and hashed in the amendment file; then staged to dax `/scratch` (the paths of the
  post-tag `runs.tsv`). The RAW volume is known only after the draw; the pool rule caps a study at 60 GB of RAW, and
  the r3d draw needed 20.0 GB for 12 runs. Record (void, spent studies): on 2026-12-16 the author tables of L1, L2, NU
  and NY were fetched into the /ceph mirror (L1 `msms.txt` + mqpar, L2 and NU `msms.txt` + mqpar + FASTA, NY
  `SEARCH_Ymod_Phospho.zip` + `sequences.fasta`); no RAW was fetched.
- **Node time** (dax, 8 lanes × 16 threads): about 12 runs × 4 arms. The dry run (§10: 6 runs × 4 arms, two of them read
  from Thermo RAW) took 11 s wall for all FASTag jobs and 32 s to score. **Minutes, not hours.**

## 8. Freeze checklist and owner questions

1. **Freeze checklist (r3e).** The order follows the owner's rule of 2026-12-17: no author file is read before the
   tag. The exact commands are written, and tested on development stand-ins, once `pride_search.py` exists (as
   PREREG-extension-ppm-stop §8 and §10 did).
   1. **`optins-common/` from #376, with the run_lib fix.** Before any freeze this branch is updated from main after
      #376 has merged (until then its `optins-common/` is main's). Check that `optins-common/run_lib.sh` runs the
      scorer as `python3 -I -B` and hashes only optins-common's `*.py` and `*.sh` (the fix proposed with r3, found in
      the dry run of 2026-12-16: with `optins-common/*` a second run hashed `__pycache__` and stopped, so a rerun after
      an INVALID would itself be INVALID; #376's `run_lib.sh` has it), and that the shared runner checks the post-tag
      amendment file of step 8
      before any job and accepts the manifest listed there (PREREG-extension-da-stop Q1 (a), decided 2026-12-17;
      today's `run_lib.sh` needs the manifest in `FROZEN.sha256`). A missing piece stops the freeze.
   2. DONE r3e: **thresholds** at the owner's answer: `recon-loc/thresholds.tsv` `value` = `r3_proposal` for
      D2_coverage, N2_n, N2_accuracy and N3_lost_share (every other key has r2 = r3), committed with `git add -f`
      (`*.tsv` is gitignored); `python3 -I -B recon-loc/score.py --thresholds` prints `(r3)` for those four keys.
      `score.py` pins both columns (r3c), so only `value` can change, and only to one of the two.
   3. DONE r3e: **exclusion lists**: `recon-loc/fixed-exclusions.txt` adds NU, NY and L3;
      `recon-loc/allow-exclusions.txt` stays comments only (no L3 exception).
   4. **The pool** (§3.2 steps 1-3): `recon-loc/pride_search.py` written, tested offline, committed; run once
      unchanged; its output committed.
   5. **The exclusion check** (§3.2 step 4) with #376's tool: `exclusions.py --roots <checkout> <output> <work>
      --fixed recon-loc/fixed-exclusions.txt --allow recon-loc/allow-exclusions.txt --mirror <catalogue dump> --out
      recon-loc/exclusions.tsv --report recon-loc/exclusions-report.tsv --candidates <picks and reserves>`; an
      excluded pick is replaced by the rule; `recon-loc/pool.tsv`.
   6. **The development dry run again** with the release binary and the scripts to be frozen
      (`RECON_LOC_DRY_RUN=1`, §10).
   7. **Freeze:** `FROZEN.sha256` (the binary bundle of the newest release at the freeze, with its proteomes;
      `recon-loc/*` with `run.sh`, `score.py`, `sizing.py`, `ny_truth.py`, `n5_bound.py`, `pride_search.py` and its
      output, `pool.tsv`, `thresholds.tsv`, `fixed-exclusions.txt`, `allow-exclusions.txt` and `exclusions.tsv`;
      `optins-common/*.py` and `*.sh`); commit; the owner tags `prereg/recon-loc-1`.
   8. **After the tag** (§3.2 step 5): author files, eligibility, sizing and draw, the library_pY truth export,
      `runs.tsv`, N5's bound (reported), the drawn RAWs; all of them hashed in a dated amendment file, committed.
   9. **Run** (`run.sh`; minutes), scored once; `result.json` and the RESULT go to the owner.

   Record (2026-12-16; void since r3e, spent studies): sizing and eligibility (`sizing.py`), the NY truth export
   (`ny_truth.py`: 30,653 scans, sha256 907d98a9…b90e) and `recon-loc/runs.tsv` (the 12 drawn runs at their planned
   dax paths under `/scratch/kohlbach/prereg-recon-loc-1/`; passes the scorer's manifest check).
2. DONE 2026-12-16: **dry run** end to end with these scripts on PXD003531 T_NO_02/03/04 (truth: the dev Sage PSMs
   in the `library` format, `dev_truth_sage.py`, and the same PSMs as an `msms.txt`, `dev_truth_msms.py`) plus three
   PXD045734 runs as the unenriched role, and the `msms` reader on the real L1 and L2 author tables (§3.1) and the NY
   export (§10). Results in §10.
   **r2 committed here: "Gives D2's restricted development value and the dev AUROC; thresholds do not move."** r2
   did not set its thresholds before every development value existed (r3 said so; wrong, corrected in r3b): its gate
   tables already held the F5 values D1 0.980 vs 0.895, D2 0.904 over all ties, N1 +144 CU and N4 1.33; only D2's
   restricted value, the AUROC, N2 and N3 awaited the dry run. The first r3 text dropped the sentence without saying
   so (restored after review). After seeing the dry run, r3 proposes moving D2 (0.80 → 0.75) and N2 and N3 of
   PREREG-recon-loc-neutral-loss (§9). That goes against r2's commitment, so it is an owner
   decision (8.3), not a settled change. If the owner holds r2 to it, the r2 thresholds stand (D2 0.80; N2 ≥ 30 at
   0.80; N3 ≤ 3 %), with pass probabilities 0.88, 0.115 and 0.19 at the development values. From r3b to r3d these
   were the `value` column of `recon-loc/thresholds.tsv`.
   **Answered 2026-12-17 (r3e): the owner accepted r3's thresholds** (D2 0.75; N2 ≥ 100 at 0.70; N3 5 %), knowing
   that r2 had said thresholds do not move after the dry run. The conflict stays on the record: r3 moved thresholds
   r2 had promised to keep, after the dry run had shown their development values, and the owner accepted the move
   knowingly. `thresholds.tsv` now holds the r3 values (step 1.2); the dry run rescored with them gives detail PASS
   and neutral_loss FAIL on N5 only (§10).
3. **Owner answers (2026-12-17, r3e).** The questions of r3d, each with the answer:
   - *Held-out status of L2 and NU, and this draft's own pre-freeze reads* (`sizing.py`: NU's `mqpar.xml`;
     `ny_truth.py`: NY's search). L1 and L2 were spent already (r3d). The owner's rule, extended on 2026-12-17:
     pre-freeze reads of authors' result files by committed scripts spend a PXD, and such reads move after the
     freeze tag with hashed outputs checked by the runner. So NU and NY are spent too; no exception (§3 r3e).
   - *A new pool.* For every role that used the spent studies (enriched, unenriched, library_pY): a whole new pool
     from a committed metadata-only search run once unchanged, with nobody reading a candidate's text or files by
     hand (§3.2).
   - *L3.* Left out, no exception; N6 of PREREG-recon-loc-neutral-loss is N/A.
   - *`pep_start` on removal.* It moves to `-recon_localize`'s columns (§6).
   - *Thresholds.* r3 accepted (D2 0.75; N2 ≥ 100 at 0.70; N3 5 %), with the conflict with r2's "thresholds do not
     move" on the record (8.2).
   - *N5 after the dry run* (3 of 4 dev units moved). Frozen unchanged, counted per (run, peptide, site), floor 60:
     option (a), a shortfall FAILs N5 and `result.json` records it as `floor_met`. The bound of 218 units was
     computed on spent tables; for the new pool it is known only after the tag (§3.2).
   - *Binary and L1's FASTA.* The newest release at the freeze (§4); L1's FASTA the bundle's `mouse` proteome, which
     §3.1 makes the rule for the new pool.
   - *The run_lib fix.* Applied in `optins-common/` before any freeze; it lives in #376's tools (step 1.1).

   Left for the owner: the go for the freeze once the pool exists (§3.2), the tag, and the go for the run. No
   question of r3d is open.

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

## 10. Development dry run (2026-12-16, r3)

`output/w1216-prereg-localization/` (REPORT.md, `dry3/result.json`, `dry5/`, `dry5m/`, `sizing/`, `ny/`, `n5/`). FASTag
1.23.2 linux-x64 (release asset), dax, `run.sh` with `RECON_LOC_DRY_RUN=1` (relaxes the manifest's role counts and the
two-study rule; refused once `FROZEN.sha256` exists; since r3b it also refuses a run named in `recon-loc/runs.tsv`,
checks `thresholds.tsv` and exports `OPTINS_DRY_RUN=1`, which the shared `run_lib.sh` of PR #376 needs to run without
`FROZEN.sha256`). Runs: PXD003531 T_NO_02, T_NO_03 (Thermo RAW) as pseudo-study DEVa, T_NO_04 (mzML) as DEVb; three
PXD045734 57yo runs as unenriched. Truth: Sage 0.14 best isoform, rank 1, target, q ≤ 0.01, one phospho (12,738 PSMs).
All 24 jobs exit 0; the scorer runs to the end.

- D0 and D0b pass (1,647,106 rows); N7 passes (22,841 of 1,209,643 sited enriched rows and 259 of 223,816 unenriched
  rows change, all phospho gaps).
- **D1** 253/258 = 0.981 (Wilson 0.955; DEVa 169/171, DEVb 84/87) vs evidence 1 869/972 = 0.894: pass.
- **D2** restricted to strict-subset ties: 0.830 (212) vs expectation 0.455: pass. At 0.80 the gate would pass with
  probability only 0.88 at the dev rate and n; **r3 proposes 0.75** (pass probability 0.999 at 212, the same rule as
  D1: ≥ 0.95 at the dev value and n; the lift rule stays). r2 had committed that thresholds do not move after the dry
  run (§8.2), so this change needs the owner's consent; without it D2 stays at 0.80. (r3e: consent given on
  2026-12-17, knowingly; D2 is 0.75.)
- Reported: AUROC of `loc_evidence` on hard unique calls 0.585 (580 right, 86 wrong); evidence ≥ 3 6/6; all unique
  multi-residue calls 1,122/1,230; exclusions: no truth 27, other peptide 2, site outside the region 112.
- Sage is a weak reference in multi-S/T/Y regions (f5-followups: Sage = AScore in 0.836 there); the authors'
  MaxQuant probability ≥ 0.75 is stricter, so held-out values may sit above these.
- **The `msms` path, rerun 2026-12-16 after review** (`dry5m/`): no development study deposits an `msms.txt`
  (PXD003531 has only MaxQuant peptides, sites and proteinGroups tables in `O3.zip` and `PRIMARY.zip`; PXD045734 only
  peptides and proteinGroups). `dev_truth_msms.py` writes the same 12,738 Sage PSMs as an `msms.txt` (site probability
  0.97, the rest shared by the other S/T/Y), and the dry run with `truth_kind` `msms` gives every gate value of the
  `library` run; only the reported 0.99 tier differs (0 calls, as built). The rerun with the `library` truth (`dry5/`,
  the final scorer) reproduces `dry3/` except N5's renamed and added fields (`units`, `distinct_peptides`,
  `floor_met`).
- **Not exercised before the freeze (residual risk).** Every development run is label-free, so the TMTpro path (L2
  and NU: label-aware phospho units at +384.17 Da, N7's label-aware check, FASTag with the TMTpro fixed modifications;
  only the option spellings were checked, on dev mzML) runs for the first time on held-out data. The authors' real
  MaxQuant `Scan number` values also meet the census join for the first time there (the `dry5m` scan numbers come
  from Sage). A failed join is INVALID (a dated amendment and a rerun); an error in the label path could instead
  shrink L2's units or fail N7, which would be a gate result.
- **Rerun after r3b** (thresholds table and runner guard; dax, 15:53-15:55 CET; `dry-r3b/` in the output folder):
  once with PR #376's `optins-common/` and once with this branch's, 24 jobs each, `PREREG_DONE`; FASTag
  outputs byte-identical to `dry5/` except the `run.out` logs' own paths and timing line. With the table's default
  (r2) values: detail PASS (D2 0.830 ≥ 0.80), neutral_loss FAIL on N2, N3 and N5; every other value equals `dry5/`.
  Rescored with every `value` set to `r3_proposal`: equal to `dry5/` (neutral_loss FAIL on N5 only). Without
  `RECON_LOC_DRY_RUN=1` the runner refused before any job, with either `run_lib.sh`.
- **r3c: thresholds pinned in `score.py`** (`PINNED`: the r2 value and the r3 proposal of each of the 20 keys, as
  in the gate tables of §5 and PREREG-recon-loc-neutral-loss §5). r3b checked `value` only against the table's own
  `r2` and `r3_proposal` columns, so setting a row's `value` and `r2` both to 0.70 passed (round-3 review). Test in a
  `/tmp` copy (`output/w1216-prereg-localization/dry-r4/pin-test.log`): that table, an `r2` or `r3_proposal` cell edited
  alone, and a value that is neither are refused (exit 2; `run.sh` stops before any job); the default table, every
  `value` at `r3_proposal`, and `0.750` for 0.75 are accepted; missing, repeated or NaN rows and a missing table are
  refused as before. r3b's scorer accepted the review's table (`pin-test-r3b-score.log`). `thresholds.tsv` is
  unchanged. Dev dry run with the r3c scripts and #376's r3d `optins-common/` (dax, 17:02-17:03, `dry-r4/`): 24
  jobs, `PREREG_DONE`, `result.json` byte-identical to the r3b rerun's (default table: detail PASS, neutral_loss FAIL
  on N2, N3 and N5); the 108 FASTag output files other than the `run.out` logs byte-identical to `dry5/`. Rescored
  with every `value` at `r3_proposal`: byte-identical to the r3b rescore. Rescored with the review's table: refused
  (exit 2, no `result.json`). Without `RECON_LOC_DRY_RUN=1` the runner refused before any job.
- **r3e (2026-12-17): the owner's answers.** `thresholds.tsv` now holds the r3 values (D2_coverage 0.75, N2_n 100,
  N2_accuracy 0.70, N3_lost_share 0.05). They equal the all-`r3_proposal` table of the r3b and r3c rescores, so the
  dry run scored with them gives detail PASS and neutral_loss FAIL on N5 only (`dry-r4/loc-r4-r3.json` records the
  same 20 values); no rerun was needed and none was made. `python3 -I -B recon-loc/score.py --thresholds` accepts the
  table and prints `(r3)` for those four keys.
