# Pro+16: why the Mass-shift survey localized none of Sage's P+16 spectra (development data)

Date: 2026-12-16/17. Item "science" A of the 1.24.0 scope (D. Tabb's notes on 1.23.2; critique point 9 of
`output/dave-usability-2026-12-16/critique.md`). Development data only: D. Tabb's run and the six PXD045734
development runs of the 1.16 work (57-year-old donor). PXD045734 is development data and is excluded from every
preregistration. No default, option or output of FASTag changes here.

## Answer

The blind spot is mostly in the reference, not in FASTag.

1. **Most of Sage's P+16 PSMs are not proline oxidation.** The closed Sage search allowed +15.995 only on M, W and
   P. In a P-containing peptide, oxidation of Tyr, Phe or His then lands on P. When Sage may also put +15.995 on
   Y, F and H, 126 of the 261 P+16 PSMs of D. Tabb's run move off P (68 to Y). On the development runs, 912 of
   1,653 move off P (588 to Y). MSFragger's open search (any residue) puts +15.995 uniquely on P in 19 of the 1,010
   PSMs of P-containing peptides (1.9 %; 91 distinct peptides), on Y in 103 and on M in 432.
2. **FASTag's own tags say the same.** For 63 of the 93 single-site P+16 PSMs of D. Tabb's run (68 %), a tag of the
   spectrum reads Sage's proline unmodified, and both of its flanks fit the peptide only with the +16 outside the
   tag. For M+16 the rate is 14 %, and 0 of 10 where M is the only oxidizable residue. In 36 of the 63 the tags put
   the shift on a stretch with a Tyr. Of the 39 single-site PSMs that move to Y in the wider search, the tags
   contradict P in 33.
3. **In D. Tabb's run, FASTag mostly excludes P before it localizes.** Of the 16 single-site P+16 spectra sampled
   on Sage's peptide and shift, 10 have the P outside the gap region: the selected tag covers the P. In the
   development runs it is 35 of 92 (38 %); the other 57 have P inside the region (point 4).
4. **Where P is inside the gap region, the spectra do not single it out.** P is among the best-scoring sites in all
   6 (development: 49 of 57), but never with a lead of 2 peaks. The ions that separate P from its N-terminal
   neighbour never favour P (development: 0 of 25). They are seen in both the shifted and the unshifted form (68 %)
   or favour the neighbour (28 %). The preceding residue is Y in 42 of 57 (`YQY[P]GYR` 38 times). Spectra of
   isobaric oxidation isomers (a Tyr or a Pro oxidized) mix, and the survey reports that as a tie. Missing ions,
   such as weak cleavage C-terminal to proline, explain 5 %.
5. **No rule of the survey works against proline specifically.** The strict model gives the same counts as
   `unique` for M, P and W gaps. Clamped flanks: 0 of 93. The placement funnel treats P+16 like M+16 in D. Tabb's
   run (17 % of each reach a sample on Sage's peptide and shift). In the development runs, the lower P+16 rate
   comes from two long α-crystallin peptides whose precursors carry no charge in the mzML (3+ and 4+ tagged as 2+).

**A preregistration of a change for proline is not worth it.** There is nothing proline-specific to change, and the
few spectra where an independent search localizes +16 on P (19 MSFragger PSMs) never reached a survey sample on
that peptide and shift. So the present data cannot show whether the survey localizes real hydroxyproline. That
needs a collagen-rich development run (below).

## Data and methods

| item | value |
|---|---|
| D. Tabb's run | PXD045734 `pQE4_pp_6215_20230123_S4_93_USF_IN_0pt6uL_4` (93 y, urea-soluble, inner nucleus), the mirror's OpenMS FileConverter mzML, 37,312 MS2 |
| Development runs | PXD045734 `ah_4068_ZW_032115_{UIF,USF,WSF}_{IC,N}_57yo`, the mirror's FileConverter mzMLs (the six 1.16 development runs) |
| FASTag | 1.23.2 Linux release (`FASTag 1.23.2 (OpenMS 3.7.0-pre-HEAD-2026-12-14)`), the Mass-shift survey command of the GUI: `-recon_fasta` UP000005640 2026_04 (20,414 entries), `-recon_out -delta_out -delta_spectra_out -delta_counts_out -extension 3`. D. Tabb's run: the 2026-12-16 analyst's outputs (`dax:/scratch/kohlbach/w1216-dave/science/runs/ms_target`). Development runs: the same command, run here |
| Sage | 0.14.6. **Closed**: the analyst's search (Trypsin, 2 missed cleavages, 10/20 ppm, CAM fixed; variable +15.995 on M, W, P; +31.990, +3.995 on W; −18.011 on S/T; −91.009 on C; deamidation N/Q; pyro-Glu; acetyl N-term; at most 2). **Wide**: the same plus +15.995 on Y, F, H. Rank-1 target PSMs at `spectrum_q` ≤ 0.01 |
| MSFragger | the 1.16 development open search (`/ceph/ibmi/abi/oliver/fastag-deepexam/item1-opensearch/`, −150 to +500 Da, `localize_delta_mass = 1`), per-run target-decoy competition on `expectscore`, q ≤ 0.01; sites = lowercase residues of `best_locs` |

Steps (scripts in `pro16-dev/`):

- **Join** (`site_classes.py`, `funnel.py`): each Sage PSM with one variable modification, by native ID, to the
  survey's sample in `-delta_spectra_out`. *Matched*: the same peptide (I/L folded), and a gap within 0.02 Da of the
  modification. Then region, gap side, flank, `loc_class` and evidence.
- **Site scores** (`locscore.py`): FASTag's `-delta_out` localization (`TagRecon.cpp` `placeUnique`, models strict
  and unique) re-implemented on the spectrum's peaks. It gives every site's score, not only the best. It agrees
  with FASTag's `loc_score`, `loc_ties`, `loc_evidence`, site and `loc_excluded` on 2,922 of 2,924 gapped samples of
  D. Tabb's run and on 99.86-99.98 % of the samples of each development run. Where they differ, a
  site's score differs by one peak.
- **Tag test** (`site_classes.py`): every written tag of the spectrum, in both orientations, at every occurrence in
  Sage's peptide. A tag *contradicts* Sage's site when it covers the site, which means it read that residue
  unmodified, and both flanks fit the peptide with the whole shift on one side of the tag. The tolerance is 20
  ppm: of the peptide's mass for the precursor-derived flank, of the flank's own mass for the other. A tag
  *supports* the site when it does not cover it and both flanks fit Sage's reading. A step through P+16
  (113.048 Da) cannot read as P (97.053). It reads as L/I (113.084) only at m/z above about 1,800, and then the
  tag does not occur in the peptide as P.
- **Separating ions** (`neighbour_ions.py`): for site k against neighbour k+1 the ions are b(k+1) and y(L−k−1); against
  k−1 they are b(k) and y(L−k). Each ion is counted for Sage's site, against it, or seen in both states.

## Findings

### 1. The reference: Sage's site list moves oxidation onto proline

| | D. Tabb's run | six development runs |
|---|---|---|
| closed search: PSMs, P+16 PSMs (single-site) | 6,097; 261 (93) | 44,911; 1,653 (748) |
| closed P+16 PSMs whose +16 leaves P in the wide search | 126 (Y 68, F 27, H 12, rest combinations) | 912 (Y 588, F 165, H 59, F+Y 43, ...) |
| single-site PSMs that leave P | 50 of 93 (Y 39, F 10, H 1) | 600 of 748 (Y 473, F 109, H 12, W 3, M 3) |
| still P+16 in the wide search (any; single-site) | 123; 39 | 650; 130 |
| no longer at 1 % FDR | 12 | 90 |
| +15.995 sites, closed → wide | P 289 → 156; Y 0 → 310 | P 1,825 → 800; Y 0 → 1,663 |

MSFragger open search, development runs: 1,519 PSMs at +15.995 ± 0.02 Da (of 40,244 at q ≤ 0.01). Unique sites:
M 608, Y 194, W 126, E 73, F 69, S 45, ..., P 19. On the 1,010 PSMs of P-containing peptides (91 distinct
peptides), P is among the best sites in 39 (3.9 %) and the unique site in 19 (1.9 %).

Sage's choice between positional variants is not a localization score. The PSMs that stay on P in the wide search
are not confirmed either: for 24 of the 39 single-site ones in D. Tabb's run, a FASTag tag reads that P unmodified.

### 2. FASTag's tags read Sage's proline unmodified

Single-site PSMs with a contradicting tag (tag test above):

| Sage class | D. Tabb's run | development runs |
|---|---|---|
| P+15.995 | **63 / 93 (68 %)** | **303 / 748 (41 %)** |
| W+15.995 | 38 / 136 (28 %) | 164 / 505 (32 %) |
| W+31.990 | 28 / 185 (15 %) | 168 / 565 (30 %) |
| M+15.995 | 37 / 260 (14 %); 0 / 10 when M is the only oxidizable residue | 135 / 1,683 (8 %) |
| N+0.984 / Q+0.984 | 57 / 682 (8 %) / 49 / 743 (7 %) | 450 / 4,298 (10 %) / 324 / 3,885 (8 %) |

Where the contradicting tags put the shift (the residues outside every such tag, intersected), P+16:
D. Tabb's run: a stretch with Y 36, W 8, H 2, C 2, F or M 2; no M/W/Y/F/H/C 13 (10 of them tags on both sides of P
that disagree, e.g. isomer mixtures). Development runs: Y 138, W 24, H 12, other 13, none 116. In D. Tabb's run the
two lines of evidence meet: of the 39 single-site PSMs that move to Y in the wide search, 33 are tag-contradicted.

### 3. Sampled on Sage's peptide and shift: P often outside the region (D. Tabb 10 of 16, development 35 of 92)

D. Tabb's run, all P+16 PSMs: 53 of 261 sampled, 26 on Sage's peptide and net shift. None was localized on P. One
was localized elsewhere: sequence-constrained on M1 of `MEFTSSCPNVSERSFDNVR`, where the tag `EFTSSCPN` reads P8
unmodified. 11 are ambiguous and 14 unlocalized. Ten of the 26 carry two Sage modifications (W+32 or M+16 plus
P+16). The survey reads a gap as one shift on one site, so it never names two sites.

Single-site P+16 against other classes (matched samples; in region = Sage's site inside the gap region):

| run set | class | matched | site outside region (tag-contradicted) | in region | localized (on Sage's site) |
|---|---|---|---|---|---|
| D. Tabb | P+15.995 | 16 | 10 (10) | 6 | 0 |
| D. Tabb | M+15.995 | 43 | 3 (3) | 40 | 3 (3) |
| D. Tabb | W+15.995 / W+31.990 | 48 / 54 | 17 / 9 | 31 / 45 | 5 / 7 |
| development | P+15.995 | 92 | 35 (34) | 57 | 0 |
| development | M+15.995 | 431 | 2 (2) | 429 | 131 (131) |
| development | W+15.995 / W+31.990 | 179 / 248 | 59 / 78 | 120 / 170 | 5 / 4 |

### 4. P inside the region: both states seen, not missing ions

Re-scored sites of the in-region samples (development runs; D. Tabb's run in brackets):

| class | n | unique, lead ≥ 2 | unique, lead 1 | tied (with next / previous residue) | below the best |
|---|---|---|---|---|---|
| P+15.995 | 57 (6) | 0 (0) | 17 (1) | 32 (25 / 18) (5) | 8 (0) |
| M+15.995 | 429 (40) | 131 (3) | 131 (20) | 143 (51 / 98) (16) | 24 (1) |
| W+15.995 | 120 (31) | 5 (5) | 28 (12) | 60 (38 / 30) (9) | 27 (5) |

The ions that separate Sage's site from each neighbour inside the region (development runs):

| class, neighbour | n | for Sage's site | both states seen | none seen | against |
|---|---|---|---|---|---|
| P, previous residue (X–P bond) | 25 | **0** | 17 (68 %) | 1 | 7 (28 %) |
| P, next residue (P–X bond) | 57 | 28 (49 %) | 23 (40 %) | 3 (5 %) | 3 |
| M, previous / next | 246 / 359 | 51 % / 82 % | 39 % / 8 % | 7 % / 8 % | 3 % / 3 % |
| W+16, previous / next | 96 / 94 | 52 % / 36 % | 24 % / 43 % | 19 % / 4 % | 5 % / 17 % |

- 38 of the 57 in-region samples are `YQY[P]GYR` (γ-crystallins). The preceding residue is Y in 42. In all 38, y4
  (`PGYR`) is matched both unshifted and +15.995. y3 (`GYR`) is matched shifted in 20 and y2 (`YR`) in 16. So the +16
  sits N-terminal of P in some of the precursor molecules and on or after it in others: isomers mix in one MS2.
  The strict model counts a peak once, so both states score, and the sites tie. A single-site call would be wrong
  for part of the spectrum either way.
- The proline effect (weak cleavage C-terminal to P) is small here. In the exact samples of D. Tabb's run, a b or y
  ion is matched at 89.3 % of P–X bonds, 96.1 % of X–P bonds and 93.3 % of other bonds (`bond_obs.py`). Only 5 %
  of the P–neighbour comparisons lack both ions.

### 5. Strict model, flanks, clamps, placement

- **Strict model.** The loss-satellite rule removed peaks in 5 of the 57 in-region P samples. Re-scored under
  `unique`, the counts of every row of the table in section 4 are unchanged (P: 0 / 17 / 32 / 8).
- **Gap side and flank.** The in-region P gaps are on the C side (fragment-derived flank) in 53 of 57 (D. Tabb: 5 of
  6). The out-of-region ones are N-side gaps where the tag runs through the P. Nothing in the flank rules treats P
  differently.
- **Clamps.** D. Tabb's run: 0 of 93 single-site P+16 PSMs were placed and then excluded for a clamped flank (M+16:
  1 of 260). Development: 47 of 748, 46 of them `LFDQFFGEHLLESDLFPTSTSLSPFYLRPPSFLR` (αB-crystallin), a 4+
  precursor without a charge in the mzML, tagged as 2+.
- **Placement funnel** (`funnel.py`; single-site PSMs; shares of n):

| run set, class | n | no tag ≥ 8 | tag ≥ 8, none placed | clamped | other peptide or shift | Sage's peptide and shift |
|---|---|---|---|---|---|---|
| D. Tabb, P+15.995 | 93 | 32 % | 48 % | 0 % | 2 % | 17 % |
| D. Tabb, M+15.995 | 260 | 44 % | 31 % | 0 % | 8 % | 17 % |
| development, P+15.995 | 748 | 23 % | 33 % | 6 % | 26 % | 12 % |
| development, M+15.995 | 1,683 | 44 % | 25 % | 0 % | 5 % | 26 % |

  Of the development runs' 191 "other peptide or shift" P+16 samples, 151 are in the two USF runs. There 143
  have an assumed charge of 2+, and 131 of these are `LFDQFFGEGLFEYDLLPFLSSTISPYYR` (αA-crystallin, 3+): the
  precursor-derived flank is a third of the peptide mass short, so the gap is about −1,109 Da (critique point 7:
  uncharged precursors are tagged as 2+). Windows are tryptic with the proline rule (`ProteomeIndex.cpp:112`, no
  cleavage before P), as in Sage.

## What follows

- **Documentation.** Do not write "Pro oxidation is rarely localized". A better line for the FAQ or Help: "A closed
  search that allows oxidation only on M, W and P puts the oxidation of Tyr, Phe or His in a P-containing peptide on
  P. In aged lens most such P+16 PSMs are Tyr oxidation. The survey's tags often read that proline unmodified.
  Where oxidized isomers mix in one spectrum, the survey reports a tie instead of a site."
- **Preregistration: no.** No proline-specific rule is indicated. Two ideas apply to every residue, and neither is
  proposed now:
  1. A mark for "mixed" site evidence (separating ions seen in both states), so that a tie caused by isomers can be
     told from a tie caused by missing ions. This would be a new column, a minor version, and opt-in first.
  2. Uncharged precursors of long peptides tagged as 2+ (above; existing option `-unknown_charge`). This is the
     known charge-assumed stratum (held-out gap precision 0.205), not a proline issue.
- **Not done: a positive control with real hydroxyproline.** Lens runs have almost none. The 19 MSFragger-unique P
  sites of the development runs gave no survey sample on that peptide and shift (13 not sampled, 6 on another
  peptide or shift). A collagen-rich run is needed: bone, skin or tendon, or a tissue with collagen-rich
  extracellular matrix. The PXD000561 tissue runs in the mirror were checked: their MS2 are profile spectra (`FTMS + p`),
  so they were not used. Such a run would be development data, and it would not be part of any preregistration.

## Limits

- Sage's sites are not a ground truth, and neither are MSFragger's. The conclusion rests on three routes that agree:
  the wide search, the open search, and FASTag's own tag ladders.
- "Isomers mix" is an inference from ions seen in both states. It is not measured by chromatography.
- The development runs are one donor (57 y), and D. Tabb's run one more (93 y), all PXD045734. That is why this
  stays development evidence.

## Files

- Scripts: `acceptance/1.24/pro16-dev/` (copies of `output/w1217-science/pro16/scripts/`). `run_dev.sh` ran FASTag
  and Sage on dax. The JSON files are the Sage configurations.
- Tables (not in the repository): `output/w1217-science/pro16/tables/dave/` (`dave_single.psms.tsv`: every
  single-site PSM with its outcome, tag test and alternative residues), `pro16/tables/dev/<run>/`
  (`closed.psms.tsv`, `closed.classes.txt`, `closed.funnel.txt`), `pro16/tables/dev/msf_ox.tsv` (MSFragger +15.995
  PSMs and sites).
- dax: `/scratch/kohlbach/w1217-science/` (1.1 GB): `dev/<run>/` (survey outputs, peaks, re-scores),
  `sage/{dev_closed,dev_wide,dave_wide}/`, `msf/`. D. Tabb's run: `/scratch/kohlbach/w1216-dave/science/`.
