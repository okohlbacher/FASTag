# PREREG: variable modifications suggested from the survey's sited families

Status: **DRAFT r3, PARKED, not frozen, not freeze-ready** (2026-12-17). The owner deferred this test on 2026-12-17,
after the two `-search_shifts` failures (§0, §10 Q2). No freeze step runs, no `suggest.py` or candidate code is
written, and no data are selected until the owner resumes it; §10 Q3 stays open until then. r3 records that decision,
the owner's `/scratch` answer (§10 Q4) and the 2026-12-17 extension of the PRIDE rule (§3). r2 fixed the findings of a
first review of r1. No candidate data have been selected, fetched or opened. No PRIDE description or file listing of a
candidate project has been read. The pool is built only by the frozen `pool.py` (§3); by the owner's rule of
2026-12-16 (§10 Q1) a hand reading spends a PXD, and by its extension of 2026-12-17 so does a script's read of a
deposited result or search file before the freeze tag (§3). Frozen when the tag `prereg/survey-varmods-1` names a
commit that holds this file, `survey-varmods/` (run.sh, suggest.py, score.py, pool.py, `fixed-exclusions.txt`,
`exclusions.tsv`, `runs.tsv`, `FROZEN.sha256`) and the shared tools (§3). Scored once. Later changes are dated
amendments, and an amendment written after any held-out output was opened says so.

Origin: D. Tabb's notes on the 1.23.2 GUI, "Characterize suggests only Oxidation (M)"
(`output/dave-usability-2026-12-16/science.md` §5, measure 5b; flow M10). The critique (`critique.md`, point 18)
recommends dropping this for now: it "failed twice as `-search_shifts`". This draft is the test that would have to
pass before anything like it ships. Writing it is not a decision to build it (§10 Q2).

## 0. This idea failed twice before

`-search_shifts` (1.12, experimental) wrote the run's mass-gap peaks into `-search_config_out` as variable
modifications or Comet mass offsets. It failed both held-out tests, and 1.14 removed it (README, "Mass shifts as
search configuration"; summary row #17):

- **First test** (`acceptance/archive/acceptance/1.13/1.13/RESULT-item17.md`, four runs). More PSMs at 1 % FDR, but
  an open search's top mass shifts were not recovered, and Sage's entrapment FDP exceeded 1.5 %.
- **Second test** (`acceptance/archive/acc113r/shifts/1.13/RESULT-item17r.md`, four new runs, Comet 2026.03.0 and
  Sage 0.14.7):
  - More PSMs on 4 of 4 runs (Comet +7.7 to +36.8 %, Sage +6.5 to +25.2 %).
  - **P2 failed:** Comet's entrapment FDP rose on the TMT run PXD037999, from 0.88 % to 1.28 %; the limit was
    +0.30 points.
  - **P4 failed** for both engines: the option recovered 5 of 32 (Comet) and 3 of 11 (Sage) admissible peaks of an
    MSFragger open search.
  - Part of the gain came from the isotope-error setting (base 0, option 0..1 on three runs); the gain over a base
    with the same setting was not measured.

What differs now:
- (a) Suggestions come from named, sited families (`credit_<mod>_sited` of `-delta_counts_out`, 1.21.6), not from
  unnamed mass-gap peaks. No mass offsets, no new isotope settings.
- (b) There are at most three suggestions.
- (c) Base and candidate differ only in the added variable modifications.

Nothing here shows that this avoids the FDP failure. So the failed criterion is the primary safety endpoint (P2,
§5.1), unchanged in its limits.

## 1. The candidate and the claim

**Suggestion rule (candidate; `survey-varmods/suggest.py` until there is code).** Input: one run's
`-delta_counts_out` and `-delta_out` from the GUI's Mass-shift survey command, with S = the run's samples.
1. Candidates are modifications `m` with `credit_<m>_sited` ≥ max(20, 0.005 × S). These are the "seen"
   thresholds of the survey's composition rule (README "Combined shifts").
2. Left out:
   - the run's label (`labels` key);
   - fixed modifications of the run (Carbamidomethyl when alkylation is called);
   - Oxidation (M), which the base already has;
   - catalogue sums (Dioxidation, Met-loss+Acetyl) whose single members are already candidates;
   - families whose spectra are all isotope variants.
3. Residues: those of the modification's Unimod sites on which the run's fragment-localized gaps of that family sit
   at least 5 times. If no residue reaches 5, the site of the modification's `massgap_mods.tsv` row.
4. Order: by `credit_<m>_sited`, descending; ties by name. At most three are kept.
5. If no modification remains, the run gets no suggestion (§3: such a run is replaced).

**Claim under test.** On held-out runs, a closed search with the suggested variable modifications added finds more
PSMs at 1 % FDR, without raising the entrapment false discovery proportion beyond the limits that `-search_shifts`
failed, and without losing PSMs of the base search.

**Not claimed.** That the suggestions are the run's modifications in a biological sense, or that they replace an
open search.

## 2. Development evidence (not used below)

- D. Tabb's run (PXD045734, spent): survey families Deamidated 289, Oxidation 166 (all residues), Dioxidation 137
  (`science.md` §1 and §5), against a fixed suggestion of Oxidation (M). The rule has not been run on it.
- Before any freeze, a development dry run of `suggest.py` plus both engines on the spent item17r runs and the DEV
  runs (PXD003531, PXD004541, PXD010744; §9 step 3) checks the pipeline end to end. Its numbers motivate nothing;
  they are reported in the freeze notes.

## 3. Held-out data (selection by rule; nothing selected yet)

**Pool rule.** PRIDE Archive projects with:
- DDA MS2 in Thermo `.raw` files;
- a deposited search result (present in the file listing; selection does not open it, and `run.sh` reads its
  enzyme only after the freeze tag, §3 "Script reads");
- an organism with a UniProt reference proteome;
- 1-200 RAW files, ≤ 100 GB;
- a publication date before the freeze;
- not excluded (below).

Thermo only, as in item17r. Comet does not read Bruker `.d`, and the one mzML route from `.d` available here
(mzpeak-convert 0.18 `--to mzml`) writes a selected-ion m/z of 0 for every precursor that Bruker stored without a
monoisotopic m/z (README, "A selected ion m/z of 0"). FASTag replaces such a 0 by the isolation window's target
m/z, while other readers may keep it (OpenMS's `MzMLFile` does), so FASTag and the engines would not see the same
precursors.

**Strata, one project each.**
- (1), (2) Orbitrap HCD, label-free, human, not enriched;
- (3) Orbitrap HCD, label-free, another organism;
- (4), (5) Orbitrap HCD, TMT or iTRAQ (the label class of PXD037999, where item17r's P2 failed);
- (6) Orbitrap HCD, PTM-enriched (phospho or glyco).

**Draw** (`survey-varmods/pool.py`, to be written; frozen).
- Within a stratum, projects are ordered by the sha256 of the text `20261217/<PXD>` (lower-case hex, ascending): a
  seeded order without a random-number generator. The first project is drawn. Strata with one definition, (1)-(2)
  and (4)-(5), draw the first two projects, one each.
- Reserves: the next three projects of a stratum, in that order; the next six for a pair, used in order by either.
- Within a project, the first RAW file in byte order of the file name.
- The optins-common `draw.py` of PR #376 is not used: it takes evenly spaced runs within each study and rejects a
  study that yields fewer than 3 runs, so one run per project cannot pass through it.

**PRIDE metadata (owner decision 2026-12-16).** Reading the PRIDE fields a frozen selection rule reads (the owner
names description, organism part, instrument and file list) keeps a PXD eligible. Reading a deposited result or
search file, or browsing a project by hand, spends it; an agent that reads a project's text to develop or check a
rule counts as browsing by hand. So the pool is built only by the frozen script (`survey-varmods/pool.py`), run once
at the freeze step: nobody, person or agent, reads a candidate project's PRIDE page, description or file listing
before or beside it, and a PXD read by hand is spent and goes on the fixed exclusion list. This rule reads organism,
instrument, labelling and enrichment, file list and publication date. It checks that a deposited search result is in
the file list and does not open it before the freeze tag.

**Script reads of deposited files (owner decision 2026-12-17).** The rule extends to committed scripts: a script
that reads a candidate project's deposited result or search file before the freeze tag spends that PXD, as a hand
reading does. Such reads (for eligibility, the draw or sizing) therefore move after the freeze tag, into the frozen
pipeline; their outputs are hashed, and the runner checks the hashes. Here this concerns the deposited search result
of a drawn run's project: `run.sh` fetches it and reads its enzyme only after the tag (r2 said "after the draw", which
is before the tag), and writes the file's sha256 and the enzyme read into the run record; `score.py` checks them. The
eligibility of a drawn run (below) reads only FASTag's own output.

**Eligibility of a drawn run.** The survey must suggest at least one modification. This is checked on FASTag's
output alone, before any search. A run without a suggestion is replaced by the stratum's next reserve, and the
number replaced is reported: how often the rule suggests nothing is itself a result.

**Exclusions (never eligible).** PXD045734 and every run examined in this or any earlier FASTag development are
excluded. Implemented with the shared exclusion tool of the 1.21 opt-in preregistrations,
`acceptance/1.22/optins-common/exclusions.py` (PR #376, branch `prereg/optins-freeze-ready-ext`, r5, commit
80b5c175; copied and hashed at the freeze, or taken from main once #376 is merged):
1. Fixed: `survey-varmods/fixed-exclusions.txt`. It lists:
   - PXD045734;
   - the item17 runs (PXD000001, PXD004541, PXD014764, PXD063151);
   - the item17r runs and backups (PXD037999, PXD049248, PXD065251, PXD073763; PXD058584, PXD082747, PXD074990,
     PXD045115, PXD055818);
   - the DEV runs (PXD003531, PXD004541, PXD010744; PXD004541 is also an item17 run);
   - every PXD of a FASTag development, test or benchmark record that the owner names before the freeze.
2. Run record: any PXD in a FASTag run record under the repository, `output/` and `work/` (the tool's rule 2).
3. Mirror: any PXD with a RAW file in the group mirror.

At the freeze, the tool's selection globs gain the `acceptance/1.24` drafts and lists. This is a dated change of the
copy, reviewed with this draft. `exclusions.tsv` and the tool are hashed into `FROZEN.sha256`.

## 4. Pipeline (`survey-varmods/run.sh`, to be written; frozen)

Per run, on dax `/scratch`:
0. **Conversion.** Thermo `.raw` to mzML by the group mirror's converter (OpenMS FileConverter, vendor build; its
   version and deployment sha256 from the mirror's catalogue, fixed at the freeze). FASTag, Sage, Comet and
   MSFragger all read that one mzML. item17r used ThermoRawFileParser 2.0.0, which the mirror no longer registers
   (it writes wrong index offsets).
1. **FASTag** (the release under test, fixed at the freeze): the GUI's Mass-shift survey command with the organism's
   reference proteome, then `suggest.py`. The output is `suggested.tsv` (modification, residues, credit).
2. **Database.** The reference proteome, plus a shuffled entrapment copy (r = 1, prefix `ENTRAP_`, item17r
   `entrap.py`). Each engine adds its own decoys: Sage `rev_`, Comet `DECOY_` (item17r `revdecoy.py`).
3. **Base search.** The same for both engines:
   - enzyme from the deposited search, or Trypsin;
   - CAM fixed when alkylated, the run's label fixed;
   - variable Oxidation (M), at most 3 variable modifications per peptide;
   - the engine settings FASTag's `-search_config_out` writes for the run (item17r: precursor 10 ppm, fragment
     20 ppm, 1 missed cleavage);
   - isotope error 0 in **both** arms (item17r's candidate also changed it, which confounded its gain).
4. **Candidate search.** The base plus the suggested modifications. Nothing else differs; `run.sh` asserts it with a
   diff of the two configurations.
5. **Engines.** Sage 0.14.7 and Comet 2026.03.0 (the item17r versions; binaries hashed).
6. **Reference.** An MSFragger 4.4.1 open search (item17r `mkfragger.py`), for S3 only.

## 5. Endpoints (`survey-varmods/score.py`; definitions of `score_item17r.py`)

- **PSMs:** rank-1 target PSMs at 1 % PSM FDR (Sage `spectrum_q`; Comet target-decoy q over e-values), entrapment
  hits not counted as targets.
- **E:** the number of entrapment PSMs among them.
- **FDP** = 2E / (T + E), where T is the number of target PSMs.

### 5.1 Primary safety endpoint (the criterion `-search_shifts` failed)

| # | endpoint | criterion |
|---|---|---|
| P2 | entrapment FDP, every scored run and both engines | FDP(cand) ≤ FDP(base) + 0.003 **and** FDP(cand) ≤ 0.020 |

### 5.2 Other gating endpoints

| # | endpoint | criterion |
|---|---|---|
| P1 | gain | PSMs(cand) ≥ 1.02 × PSMs(base) on ≥ 75 % of the scored runs (5 of 6; 4 of 5), for each engine |
| P3 | no loss | PSMs(cand) ≥ 0.99 × PSMs(base) on every scored run and both engines |

P2 and P3 have the limits of item17r, unchanged. P1 keeps item17r's 2 % and at least its share of runs: 3 of 4 there
is 75 %, which needs 5 of 6 here (4 of 6 would be 67 %, a relaxation).

### 5.3 Secondary (reported, no verdict)

- S1. Unique peptide sequences at 1 % FDR, base against candidate.
- S2. PSMs carrying a suggested modification, and their share of the gain.
- S3. Recovery: the open search's top 10 mass-shift peaks (≥ 5 PSMs each) that a suggestion explains within
  0.02 Da (item17r P4's definition). Not gating, because the suggestions are by design fewer than the peaks.
  Reported, because P4 failed before.
- S4. The number of drawn runs replaced for lack of a suggestion, and the suggestions per run.
- S5. FDP on the 1 % FDR subsets of PSMs that carry a suggested modification.

## 6. Outcome

- **PASS**: P2, P1 and P3 pass for both engines. A GUI suggestion table built on the rule may ship, marked as
  suggestions; no CLI search configuration changes by default.
- **FAIL**: any of P1-P3 fails for either engine. Nothing ships, and the README records the third failure.
- **INCONCLUSIVE**: fewer than 5 runs scored after restarts and reserves, or fewer than 4 strata with an eligible
  run.
- **INVALID**: a frozen hash differs, or a binary is not the frozen one.

Failures follow item17r ("Technical failure after the freeze" in `PREREG-item17r.md`):
- **Technical**: a step ends with a non-zero exit or a missing output for a reason outside the tested change (node,
  file system, memory, a checksum pre-check, or a crash that also occurs in the base arm or in the reference search).
  The run is restarted once, unchanged, in a fresh directory. If the restart fails too, the run is replaced by its
  stratum's next reserve. With no reserve left it is dropped, and P1-P3 are evaluated over the scored runs.
- **Not technical**: an engine fails on the candidate configuration while the same engine's base search of that run
  works. The run then counts as failed for P1-P3 of that engine and is not replaced.

## 7. Analysis plan

- `suggest.py`, `run.sh` and `score.py` are frozen before any run is fetched. `score.py` runs once and writes
  `verdict.json` and `runs.tsv`: per run and engine, PSMs, E, FDP for both arms, and the suggestions.
- Where a P1 or P3 call depends on a difference below 0.1 % of the base count, the result says so (as item17r).
- No threshold is tuned on held-out output.

## 8. Cost

Six runs plus at most 18 reserves, about 2 GB of RAW each. The RAW files are fetched into the group mirror on
`/ceph` and converted there; they stay there. dax `/scratch` holds one run at a time: its staged mzML (about
1.3 × the RAW, 2.6 GB), the databases with the engines' indexes, and the searches' outputs, about 6 GB at most (to be
measured in the dry run, §9 step 3). After scoring, the outputs are copied to `/ceph` and the staged mzML is removed
from `/scratch`.

Moving the staged files to a `.to-delete-<date>` folder would free nothing, because that folder is on the same
`/scratch` file system: 24 runs would leave about 60 GB there. Removing a staged copy deletes no data (the RAW and the
mzML stay in the mirror). It is a deletion on `/scratch`, which the owner allowed on 2026-12-17 (§10 Q4): `run.sh`
removes a staged mzML once its outputs are copied to `/ceph`, and nothing else. Four searches per run: about 1 h per
run on 32 threads.

## 9. Freeze checklist

1. Owner answers §10 Q2-Q4 (Q1 answered 2026-12-16) and approves this draft. **2026-12-17:** Q2 and Q4 answered;
   the draft is parked (Q2). The owner resumes it, answers Q3 and approves it before any later step.
2. `suggest.py` (or the code that replaces it) written and unit-checked on the survey fixtures.
3. Development dry run on the spent item17r and DEV runs: pipeline end to end, numbers reported, not used.
4. The exclusion tool with the `acceptance/1.24` globs; `exclusions.tsv`; pool and draw order by rule; `runs.tsv`.
5. Adversarial review; `FROZEN.sha256`; tag `prereg/survey-varmods-1`; push.
6. Fetch, run and score once.

## 10. Owner questions (each with a recommendation)

- Q1. Does reading PRIDE metadata (instrument, labels, file list) spend a PXD? Selection needs it. **Answered by
  the owner, 2026-12-16:** reading the fields a frozen selection rule reads (description, organism part, instrument,
  file list) keeps a PXD eligible; reading result or search files, or browsing a project by hand (an agent reading
  its text to develop a rule counts), spends it. So the pool is built only by the frozen `pool.py` (§3).
  **Extended by the owner, 2026-12-17:** a committed script's read of a deposited result or search file before the
  freeze tag spends the PXD too; such reads move after the tag, with hashed outputs that the runner checks. Here: the
  deposited search result's enzyme is read only after the tag (§3).
- Q2. Should this be pursued at all after two failures? The critique recommends deferring it. Recommendation: keep
  it as a draft. The GUI's suggestion row stays "default, not measured" (critique point 5) until this test passes.
  **Answered by the owner, 2026-12-17:** parked. The test is deferred after the two `-search_shifts` failures (§0);
  the draft stays in the repository, and nothing of §9 runs until the owner resumes it. The GUI's suggestion row
  stays "default, not measured".
- Q3. Is P1 at ≥ 75 % of the scored runs (5 of 6) right, or should P1 be per engine and per stratum (TMT
  separately)? Recommendation: 5 of 6 per engine, item17r's share. P2 is per run anyway, so a TMT run cannot hide a
  rise in error. **Open;** not asked while the draft is parked.
- Q4. May `run.sh` remove a staged mzML from dax `/scratch` once its outputs are copied to `/ceph` (the RAW and the
  mzML stay in the mirror)? Recommendation: yes. Otherwise the `.to-delete` folder must be emptied after every run,
  which is the same deletion with a delay. **Answered by the owner, 2026-12-17** (the same answer as
  `PREREG-dehydrated-st.md` §10 Q6): yes, staged mzML copies on dax `/scratch` may be deleted after use (§8).
