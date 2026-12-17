# PREREG: −18.011 localized on Ser/Thr reads as Dehydrated (residue), not as a water loss

Status: **DRAFT r3, not frozen; freeze-ready once G5 is done** (2026-12-17). r3 records the owner's answers of
2026-12-17 (§10 Q2-Q6): the Dehydrated composition row is survey-only, the switch is the flag `-delta_st_dehydrated`
(off by default), a small lens pool ends INCONCLUSIVE rather than being widened, and `run.sh` may remove staged mzMLs
from dax `/scratch` after use. One step comes before the draft is freeze-ready: the pending G5 hand-check of
`RESULT-dha.md` (§9 step 1). Then the freeze steps of §9 (2-6) follow, the adversarial review of the freeze checklist
among them. r2 fixed the findings of a first review of r1. No candidate data have been selected, fetched or opened. No
PRIDE description or file listing of a candidate project has been read. The pool is built only by the frozen
`order.py` (§3); by the owner's rule of 2026-12-16 (§10 Q1) a hand reading spends a PXD, and by its extension of
2026-12-17 so does a script's read of a deposited result or search file before the freeze tag (§3). No candidate code
exists yet. Frozen when the tag `prereg/dehydrated-st-1` names a commit that holds this file, `dehydrated-st/`
(run.sh, score.py, count.py, order.py, `fixed-exclusions.txt`, `exclusions.tsv`, `runs.tsv`, `FROZEN.sha256`) and the
shared tools (§3). Scored once; later changes are dated amendments, and an amendment written after any held-out output
was opened says so.

Origin: D. Tabb's notes on the 1.23.2 GUI, "no beta-elimination in the survey"
(`output/dave-usability-2026-12-16/science.md` §3, measure 3b; `critique.md`, "Output changes and
preregistration": the G6 data of `RESULT-dha.md` cannot serve, because PXD045734 is spent). Owner decisions
2026-12-16 (scientific default changes need a preregistered held-out test; PXD045734 is development data and never
part of a preregistration).

## 1. The change and the claim

**Today (1.23.2).** The survey's observation class tries the losses (H2O −18.010565, NH3, CH4SO, H3PO4) before
`residue` (`src/ShiftSurvey.cpp:482-499`). A −18.011 gap is therefore class `loss` (H2O) even when the fragments
localize it on S or T. The composition list (`data/digest/massgap_mods.tsv`) has Glu->pyro-Glu (−18.0106, N-term E,
prior 1.0) and no Dehydrated, and composition is matched by mass only. So every −18.011 row reads `Glu->pyro-Glu` in
`composition` and `family`, whatever its sites. Example on a development run of PXD045734 (1.23.2): the row
−18.0105 holds 7 spectra, 1 localized on S, class `loss:7`, family `Glu->pyro-Glu`.

**Candidate (not written yet).**
- C1. An observation within the name tolerance of −18.010565, fragment-localized (loc_class `fragment`) on S or T
  (including terminal-ambiguous S/T, as in `PREREG-dha.md`), with a given precursor charge, gets class `residue`
  with detail `Dehydrated`. All other −18.011 observations keep class `loss`: unlocalized, sequence-constrained,
  charge-assumed, or localized elsewhere (D, E, the N-terminus). The `unimod` column already names
  `Dehydrated@S` for such a row today; only the class, composition and family change.
- C2. A `Dehydrated` row (site `Dehydrated (S)`, prior 0.5) is added to the composition list, marked survey-only
  (a fourth column), so that it serves `-delta_out` only and `-massgap_out` stays byte-identical (owner 2026-12-17,
  §10 Q2). The `_sited` counts use Unimod's sites, as for every family: for Dehydrated these are D, S, T, Y,
  plus N and Q at the protein C-terminus and C at an N-terminus.
- C3. Composition tie rule: when two one-modification readings have the same mass (Glu->pyro-Glu and Dehydrated),
  a row whose localized sites are all S/T reads `Dehydrated`, and a row with no localized site keeps the prior's
  choice. Composite rows that Dehydrated now completes (−2.016 = Dehydrated + Oxidation; +13.979 = Dehydrated +
  Dioxidation) are allowed only under the existing "seen" rule.
- C4. C1-C3 are behind the flag `-delta_st_dehydrated` (owner 2026-12-17, §10 Q5), which is **off by default**
  until this test passes. With the flag off, the survey, its composition list and `-massgap_out` behave as in 1.23.
  So the release that carries the code changes no default, and the test sets the flag explicitly (§4).

**Claim under test.** On held-out lens runs, an independent open search puts the −18.011 on the same S or T for at
least half of the gaps that C1 relabels.

**Not claimed.** Recall. The strict localization model drops H2O and NH3 loss satellites of unshifted ions
(`src/TagRecon.cpp:296-356`), which are the peaks that would localize most −18.011 gaps. On the 171 held-out runs of
`RESULT-dha.md`, 85 −18.011 calls were fragment-localized, 42 of them on S/T. This draft does not change
localization. Nor that −18.011 is mostly Ser/Thr dehydration: in the 1.16 development runs it was mostly
N-terminal pyro-Glu (E) and Asp succinimide (`PREREG-dha.md`, "Reported, not gating").

## 2. Development evidence (spent; not used below)

- `RESULT-dha.md` (171 runs of PXD045734, scored 2026-11):
  - G6: 42 of 85 fragment-localized −18.011 calls on S/T, against a random-region-residue null mean of 16.9
    (p = 0.0001);
  - shift precision of −18.011 against MSFragger: 0.917 [0.897, 0.934];
  - G5 (hand-check of the 42 S/T calls): still PENDING; its sealed key is not used here.
- D. Tabb's run (one of those 171): 0 S/T-localized −18.011 calls. Sage closed search: 98 S/T −18.011 PSMs, of
  which only 23 have a net −18.011 (`science.md` §3).
- Both come from PXD045734 and are spent: they set the expected rate (0.25 S/T calls per lens run), nothing else.

## 3. Held-out data (selection by rule; nothing selected yet)

**Pool rule.** PRIDE Archive projects with:
- sample organism part eye lens (UBERON:0000965, or the free-text "lens" in the SDRF or the PRIDE tissue field);
- an organism with a UniProt reference proteome;
- Thermo Orbitrap HCD DDA, with Thermo `.raw` files;
- a publication date before the freeze;
- not excluded (below).

Every RAW run of an eligible project is in the pool, except runs that the SDRF or the file name marks as DIA,
blank, standard or QC. At most 40 runs per project are drawn, so that no single study dominates.

**PRIDE metadata (owner decision 2026-12-16).** Reading the PRIDE fields a frozen selection rule reads (the owner
names description, organism part, instrument and file list) keeps a PXD eligible. Reading a deposited result or
search file, or browsing a project by hand, spends it; an agent that reads a project's text to develop or check a
rule counts as browsing by hand. So the pool is built only by the frozen script (`dehydrated-st/order.py`), run once
at the freeze step: nobody, person or agent, reads a candidate project's PRIDE page, description or file listing
before or beside it, and a PXD read by hand is spent and goes on the fixed exclusion list. This rule reads organism,
organism part (and the SDRF's tissue field), instrument, file list and publication date; it opens no result or search
file.

**Script reads of deposited files (owner decision 2026-12-17).** The rule extends to committed scripts: a script
that reads a candidate project's deposited result or search file before the freeze tag spends that PXD, as a hand
reading does. Such reads (for eligibility, the draw or sizing) therefore move after the freeze tag, into the frozen
pipeline; their outputs are hashed, and the runner checks the hashes. Here no step before the tag reads such a file:
`order.py` reads PRIDE metadata and the SDRF's organism-part and run-type fields (sample metadata, not a result or
search file), and `count.py` and `score.py` read only this test's own outputs (FASTag's and MSFragger's), after the
tag.

**Order.** At the freeze, `dehydrated-st/order.py` (to be written; frozen) fixes the processing order:
1. Per project, the eligible runs are sorted by file name as UTF-8 bytes. A project with more than 40 keeps 40, at
   evenly spaced positions round(k (N − 1) / 39), k = 0 … 39, rounding halves up (the `positions` rule of the
   optins-common `draw.py`, PR #376). A project with fewer runs keeps all of them, even one.
2. The kept runs of all projects are ordered by the sha256 of the text `20261217/<PXD>/<file name>` (lower-case hex,
   ascending). This is a seeded order without a random-number generator, so it does not depend on the Python
   version.

Runs are fetched and processed in that order in batches of 20. The optins-common `draw.py` itself is not used: it
has no seed and no random order (it takes evenly spaced runs within each study), and it rejects a study that yields
fewer than 3 runs, while a lens project with one or two runs is eligible here.

**Stop rule (count only).** `count.py` reads only arm on's `-delta_spectra_out` and the MSFragger PSM table.
It counts the joined C1 calls (§5) without comparing sites. Processing stops after the batch in which the count
reaches 30, after 300 runs, or when the pool is exhausted, whichever comes first. With the development rate (0.25
S/T calls per run, about half joined), 30 joined calls need about 240 runs, so the 300-run cap may stop the test
first. Then the outcome follows §6 (INCONCLUSIVE below 20).

**Exclusions (never eligible).** PXD045734 and every run examined in this or any earlier FASTag development are
excluded. Implemented with the shared exclusion tool of the 1.21 opt-in preregistrations,
`acceptance/1.22/optins-common/exclusions.py` (PR #376, branch `prereg/optins-freeze-ready-ext`, r5, commit
80b5c175; copied and hashed at the freeze, or taken from main once #376 is merged):
1. fixed: `dehydrated-st/fixed-exclusions.txt`: PXD045734 (all 180 runs: the six 1.16 development runs, the 171
   spent held-out runs, D. Tabb's run, the GUI fixture `gui/src/fixtures/cli-1.16/pxd045734-lens/`), PXD040281
   (the lens set named for a second DHA test in `PREREG-dha.md`; mirrored), and every PXD of a FASTag development,
   test or benchmark record that the owner names before the freeze;
2. run record: any PXD in a FASTag run record under the repository, `output/` and `work/` (the tool's rule 2);
3. mirror: any PXD with a RAW file in the group mirror.

At the freeze, the tool's selection globs gain the `acceptance/1.24` drafts and lists (a dated change of the copy,
reviewed with this draft). `exclusions.tsv` and the tool are hashed into `FROZEN.sha256`. Note on the mirror rule:
lens projects already mirrored for the 1.16 work are excluded by rule 3, so the pool may be small. The owner decided
on 2026-12-17 (§10 Q3) that it is not widened to other tissues: a small pool ends INCONCLUSIVE (§6).

## 4. Pipeline (`dehydrated-st/run.sh`, to be written; frozen)

Per drawn run, on dax `/scratch` (inputs, outputs and binaries on local NVMe):
- **Conversion.** OpenMS FileConverter (the mirror's converter version at the freeze), centroided MS2.
- **FASTag arms.** One binary: A, the first FASTag release with C1-C4 (flag off by default), hashed. Arm **on**
  sets `-delta_st_dehydrated`; arm **off** leaves it at its default, off (1.23 behaviour). Every comparison is
  within A, so text that the release changes for other reasons (for example option descriptions in `params.ini`)
  cannot fail I1-I3. Both arms run the GUI's Mass-shift survey command (`-in <mzML> -out tags.tsv -recon_fasta
  <reference proteome of the organism> -recon_out recon.tsv -delta_out delta.tsv -delta_spectra_out
  delta_spectra.tsv -delta_counts_out delta_counts.tsv -extension 3 -params_out params.ini`), arm on with
  `-delta_st_dehydrated` added, defaults otherwise, no variable modifications. Each arm runs in its own directory
  with these relative output names and the same absolute input path.
- **Independent search.** MSFragger 4.4.1 open search with the 1.16 parameters (`acceptance/1.16/dha/freeze1/
  open.params`: precursor window −150 to +500 Da, `localize_delta_mass = 1`), on the same proteome plus reversed
  decoys, at 1 % PSM FDR by the 1.16 route (`opensearch.sh`, `compare_open.py`).
- **Secondary search.** Sage 0.14.7 closed search: CAM fixed; variable Oxidation (M), Dehydrated (S, T),
  Deamidated (N, Q), Gln->pyro-Glu, Glu->pyro-Glu, Acetyl (N-term); 1 % PSM FDR.

## 5. Endpoints (`dehydrated-st/score.py`, to be written)

**C1 call.** A line of arm on's `-delta_spectra_out` with |delta + 18.010565| ≤ 0.01 Da, class `residue` with detail
`Dehydrated`, loc_class `fragment`, charge given (not assumed).

**Joined.** The same spectrum (run, native scan) has an MSFragger PSM at 1 % FDR with the same peptide sequence as
arm on's placement (I = L) and a mass difference within 0.02 Da of −18.0106 (or of −18.0106 + k × 1.00336 for an
isotope error k ∈ {1, 2}).

**Agreement (G3 rule of `RESULT-dha.md`).** MSFragger's `best_locs` (its lower-case residues) contains arm on's
site position.

### 5.1 Primary

| # | endpoint | criterion |
|---|---|---|
| D1 | site agreement of joined C1 calls | Clopper-Pearson 95 % lower bound ≥ 0.50, with ≥ 20 joined calls |

0.50 is the bar of the rare-shift gate G5 of `RESULT-dha.md`. The relabel is a default naming change, and it is
worth shipping only if the relabelled gap is a dehydrated S/T more often than not, by an independent search.

### 5.2 Integrity (all must hold for a PASS)

- I1. Relabel only: the set of (run, scan, site) of arm on's C1 calls equals arm off's −18.011 `loss` lines
  localized on S/T (fragment, charge given). Every line of on outside that set is byte-identical to off's.
- I2. `tags.tsv` and `recon.tsv` are byte-identical between on and off; they hold no path, version or time
  (checked on 1.23.2 outputs), so nothing is removed from them. `params.ini` is byte-identical except for the
  flag's line (`delta_st_dehydrated`). The log is compared after removing timing lines and reported, not gating.
- I3. Between on and off, `-delta_out` rows differ only at deltas within the name tolerance of −18.0106 or of a
  composite that holds Dehydrated. `-delta_counts_out` differs only in the class, family and credit keys of those
  rows.

### 5.3 Secondary (reported, no verdict)

- S1. S/T enrichment of fragment-localized −18.011 calls (G6 method of `RESULT-dha.md`: random-region-residue null,
  10,000 draws, seed 20261217).
- S2. D1 on the Sage closed search: Sage puts Dehydrated on the same S/T.
- S3. Null agreement: the same join and test with arm on's site replaced by a random residue of the gap region
  (G3 null).
- S4. D1 per project and with a project-level bootstrap (2,000 resamples, seed 20261217), against clustering.
- S5. −18.011 calls localized on D or E (kept `loss`): MSFragger agreement, for comparison.
- S6. Rows whose composition or family changes (−18.011, −2.016, +13.979 and the others C3 allows), with their
  spectra.

## 6. Outcome

- **PASS**: D1 holds with ≥ 20 joined calls, and I1-I3 hold. `-delta_st_dehydrated` may then be turned on by
  default in a later minor release. README "Mass-shift survey" and the GUI Help then describe the class and the
  family.
- **FAIL**: D1's lower bound is below 0.50 with ≥ 20 joined calls, or any of I1-I3 fails. Nothing ships.
- **INCONCLUSIVE**: fewer than 20 joined calls when the stop rule ends processing, a small pool included (it is not
  widened; owner 2026-12-17, §10 Q3). Nothing ships; the data are spent.
- **INVALID**: a frozen hash differs, or a binary is not the frozen one.

## 7. Analysis plan

- `count.py` (stop rule) and `score.py` (endpoints) are frozen before any run is fetched. `score.py` is run once,
  after the stop rule ends processing. It writes `verdict.json` and `calls.tsv` (every C1 call: run, scan, peptide,
  site, joined, MSFragger best_locs, agree).
- No threshold is tuned on held-out output. A technical failure of a run (conversion, search) is logged and the run
  is skipped; skipped runs are reported, never replaced by choice.

## 8. Cost

At 0.35 GB a run (the 1.16 average) and 300 runs at most: about 100 GB of RAW. The RAW files are fetched into the
group mirror on `/ceph` (pxd tool, PRIDE checksums) and converted there; they stay there. dax `/scratch` holds only
staged copies of the mzMLs (about 1.3 × the RAW, 0.47 GB a run), five at a time, plus the database, MSFragger's
index and the batch's outputs: about 5 GB at most. After a run is processed, its outputs (a few MB) are copied to
`/ceph`, and its staged mzML is removed from `/scratch`.

Moving the staged files to a `.to-delete-<date>` folder would free nothing, because that folder is on the same
`/scratch` file system: 300 runs would leave about 140 GB there. Removing a staged copy deletes no data (the RAW and
the mzML stay in the mirror, checksummed). It is a deletion on `/scratch`, which the owner allowed on 2026-12-17
(§10 Q6): `run.sh` removes a staged mzML once its outputs are copied to `/ceph`, and nothing else. MSFragger and
FASTag: about 10 min per run on 32 threads.

## 9. Freeze checklist

1. Owner answers §10 Q2-Q6 (Q1 answered 2026-12-16) and approves this draft. **Done 2026-12-17:** Q2-Q6
   answered, the draft accepted as proposed. Before the freeze (owner, 2026-12-17, §10 Q4), the pending G5
   hand-check of `RESULT-dha.md` is finished (82 items, among them the 42 −18.011 calls on S/T) and its result
   recorded there. It is reported in the freeze notes; it does not replace this test, because its runs are spent.
2. Candidate code merged with `-delta_st_dehydrated` off by default (C4). With the flag off, the CLI outputs on the
   test fixtures, `-massgap_out` included, are byte-identical to the 1.23.2 base build; ctest and the GUI tests green.
   Positive control on spent development data: `run.sh` and `count.py` on the PXD045734 development runs
   `ah_4068_ZW_032115_UIF_IC_57yo` and `..._UIF_N_57yo` (1.23.2: one −18.011 `loss` gap each, fragment-localized on S,
   charge given) give one C1 call per run in arm on and none in arm off. Its numbers are reported in the freeze notes,
   not used.
3. The exclusion tool with the `acceptance/1.24` globs; `exclusions.tsv` from the repository, `output/`, `work/`
   and the mirror dump.
4. Pool and processing order by rule (`order.py`); `runs.tsv` written. No RAW fetched.
5. Adversarial review; `FROZEN.sha256`; tag `prereg/dehydrated-st-1`; push.
6. Fetch, run and count in batches; score once.

## 10. Owner questions (each with a recommendation)

- Q1. Does reading PRIDE metadata (organism part, instrument, file list) spend a PXD? Selection needs it.
  **Answered by the owner, 2026-12-16:** reading the fields a frozen selection rule reads (description, organism
  part, instrument, file list) keeps a PXD eligible; reading result or search files, or browsing a project by hand
  (an agent reading its text to develop a rule counts), spends it. So the pool is built only by the frozen
  `order.py` (§3). **Extended by the owner, 2026-12-17:** a committed script's read of a deposited result or search
  file before the freeze tag spends the PXD too; such reads move after the tag, with hashed outputs that the runner
  checks. No pre-freeze step of this draft reads such a file (§3).
- Q2. `massgap_mods.tsv` also drives `-massgap_out`, so adding Dehydrated there changes `-massgap_out` on every
  input. Recommendation: mark the row survey-only (a fourth column), so that `-massgap_out` stays byte-identical.
  **Answered by the owner, 2026-12-17:** as recommended; the row is survey-only (C2).
- Q3. If the lens pool holds fewer than about 150 runs after exclusions, the test is likely to end INCONCLUSIVE.
  Should the pool then widen, by a rule fixed now, to other long-lived tissues (cartilage, tooth dentin, brain white
  matter)? Recommendation: fix the widening rule now, before any pool is built, or accept INCONCLUSIVE. **Answered
  by the owner, 2026-12-17:** accept INCONCLUSIVE; the pool is not widened (§3, §6).
- Q4. Is the G5 hand-check of `RESULT-dha.md` (pending) to be finished first? Its 42 S/T items would show whether
  these calls are right by eye. Recommendation: yes; it costs no data. It does not replace this test, because its
  runs are spent. **Answered by the owner, 2026-12-17:** yes; the G5 hand-check is finished before the freeze
  (§9 step 1). Until then the draft is not freeze-ready.
- Q5. Switch name and form. Recommendation: a flag `-delta_st_dehydrated`, off by default until this test passes.
  **Answered by the owner, 2026-12-17:** as recommended (C4).
- Q6. May `run.sh` remove a staged mzML from dax `/scratch` once its outputs are copied to `/ceph` (the RAW and the
  mzML stay in the mirror)? Recommendation: yes. Otherwise the `.to-delete` folder must be emptied after every
  batch, which is the same deletion with a delay. **Answered by the owner, 2026-12-17:** yes, staged mzML copies on
  dax `/scratch` may be deleted after use; the RAW and the mzML stay in the mirror (§8).
