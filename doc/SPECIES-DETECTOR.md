# Species / taxonomic detection

FASTag can infer the taxa present in a run directly from its tags — no database
search — by matching tag k-mers against a prebuilt tag→taxon index and ranking
taxa by lowest-common-ancestor evidence. Kraken-2-for-peptide-tags, over a
**reduced** reference set so the resolution is honestly genus/family.

## Use

```bash
# 1. Build the index once, from a directory of <taxid>.fasta files
buildtaxdb proteomes/ ref.taxdb 7        # k=7

# 2. Detect, alongside normal tagging (subsample for speed on big runs)
FASTag -in run.mzML -out tags.tsv -tag_length 7 \
       -taxdb ref.taxdb -taxonomy_nodes nodes.dmp -taxonomy_names names.dmp \
       -species_out taxa.tsv -species_rank genus -subsample 20%
```

`-species_out` (a path, or `auto`; `-species` until 1.20) with no `-taxdb`/`-taxonomy_*` uses the bundled taxonomy.

`species_out` columns: rank, taxid, name, observed (spectra supporting the
taxon), **adjusted** (observed once sequence shared with other taxa has been
subtracted -- equal to observed unless `-species_deconvolve` is given), expected
(from the taxon's index breadth), log_pvalue, qvalue. Rows are ordered by
adjusted. Only taxa supported by at least 5 spectra are tested and listed, and
at most 50 rows are written. Tags shorter than the index `k` are ignored (`-species_min_length`).

`adjusted` replaced `enrichment`, which was never usable for ranking: a small
proteome gives a tiny expectation and therefore a huge ratio, and this document
already told readers to ignore it.

## How

- **Only ungapped tags count.** A gap spells two residues from one summed mass,
  which is an inference, and an exact k-mer lookup cannot tell an inferred
  residue from an observed one. `-species_use_gapped` restores the old
  behaviour. This matters from v1.4.0 on, where `-gaps 1` became the tagging
  default -- v1.4.0 shipped with the defect and v1.4.1 repairs it.

  Rank of the expected genus, four samples, admitting gapped tags against
  excluding them:

  | sample | expected | gapped admitted (v1.4.0) | excluded (v1.4.1) |
  |---|---|---|---|
  | PXD000001, LTQ Velos | Pectobacterium | **20** | **1** |
  | CPTAC, Fusion Lumos | Homo | 1 | 1 |
  | PXD076528, Astral | Homo | 1 | 1 |
  | Eclipse, ion-trap MS2 | Homo | **6** | **2** |

  Decisive on two, neutral on two, harmful on none. The two it rescues are the
  hard cases: a bacterial sample, and low-resolution ion-trap MS2.
- The index maps each I/L-folded k-mer to the SET of taxa whose proteins carry
  it (breadth, not abundance). A **reduced** reference — one representative
  proteome per genus/family — is deliberate: short peptide k-mers cannot resolve
  species, and a curated set keeps the LCA honest and the index small.
- A tag supports a taxon only if EVERY one of its k-mers is in that taxon
  (intersection), so a longer tag is more specific.
- **Which tags count** (`-species_evidence`). With `best` (the default), a
  spectrum counts once for the taxa of its lowest-E-value tag that maps into the
  index, and ties are united. With `all`, it counts once for the union over every
  reported tag, which was the only rule up to 1.9.0. A spectrum is one peptide,
  but up to `-max_tags` tags are reported for it, and under the union each wrong
  tag added the taxa its k-mers hit by chance. See the README section "A spectrum
  counts for the taxa of its best tag".
- Each spectrum counts once for every node on the lineages of its taxa, so a
  genus with two supported species still counts that spectrum once. The index
  breadth is summed up the NCBI tree as the background, and each node is tested
  against its subtree breadth (binomial + Benjamini-Hochberg in `TaxStats`).
  With `-species_deconvolve`, the adjusted leaf estimates are summed up the tree
  for the `adjusted` column. Reported per `-species_rank`.

## Validated end-to-end

All counts and ranks in this document were measured before 1.10.0 with the
union rule, which is now `-species_evidence all`. The default `best` gives
different counts.

Two real runs, a reduced 17-taxon reference (target + Enterobacterales
near-neighbours + background bacteria + the spike/contaminant animals):

- **PXD000001** (*Erwinia/Pectobacterium carotovora*, the ECA=*P. atrosepticum*
  SCRI1043 proteome in the index): **Pectobacterium ranks #1** by evidence
  (1807 spectra), and the spikes/contaminants surface — **Bos** (BSA +
  cytochrome C), **Oryctolagus** (rabbit PYGM), **Sus** (trypsin).
- **Human CPTAC (Thermo Lumos)**: **Homo ranks #1** (3326), no bacterial genus
  near the top — the detector identifies the sample organism and does not
  spuriously call the bacterial target. A clean discrimination control.

## Correcting for shared sequence (`-species_deconvolve`, opt-in)

Counting cannot separate near neighbours: the counts really are there, they are
just not independent evidence. The index knows how much any two taxa share, so
the shared part can be subtracted. With `P[i][j] = |kmers(i) & kmers(j)| /
|kmers(j)|` the observed counts are `E = P N`, and the wanted quantity is
`N = P^-1 E` under `N >= 0` -- solved by non-negative least squares in
`TaxDeconv`. The approach is MARLOWE's (Sci Rep 2026), which introduced it for
de novo tags, the same input class FASTag has.

**Measured on PXD000001** (Pectobacterium, ungapped tags):

| | #1 | #2 | #3 |
|---|---|---|---|
| off | Pectobacterium 1768 | Oryza 1351 | Zea 1300 |
| on | **Pectobacterium 1131** | **Dickeya 481** | **Yersinia 475** |

Rice and maize are replaced by Pectobacterium's actual relatives, which is the
correction working exactly as intended.

**It is opt-in, and four samples say why.** Rank of the expected genus, and
what sits behind it:

| sample | expected | off | on |
|---|---|---|---|
| PXD000001 | Pectobacterium | 1, tail Oryza/Zea | 1, tail **Dickeya/Yersinia** |
| CPTAC | Homo | 1, tail Macaca/Equus | 1, tail Chlamydomonas/Drosophila |
| PXD076528 Astral | Homo | 1, tail Macaca/Bos | 1, tail Xenopus/Oryctolagus |
| Eclipse ion-trap | Homo | **2** | **38** |

One decisive win, two where the tail merely changes which implausible genus it
names, and one where the answer is destroyed: on noisy ion-trap MS2 the
correction amplifies noise and Homo falls from rank 2 to 38. A matrix inverse
cannot distinguish shared sequence from bad tags.

It also suppresses genuine low-abundance taxa: the PXD000001 spike-ins fall
from Sus 1176 -> 0.0 and Bos 1199 -> 8.2, when trypsin and BSA really are in
that sample -- the failure MARLOWE reports against MiCId on low-abundance
secondary contributors.

Use it on high-resolution MS2 when the sample's likely relatives are in the
reference and the question is "which of these related taxa". Leave it off for
ion-trap data, and when low-abundance components matter. Both counts are always
in the report, so nothing is hidden either way.

## MiCId's 1/r weighting: tried, measured, NOT adopted

MiCId weights a peptide by `w = 1/r`, r being how many database proteins it maps
to, and combines them as `tau = prod_k [prod_j p_kj]^(w_k)` (Alves & Yu,
*Bioinformatics* 2015). It is the one genuine IDF-style scheme in this
literature, and it outperforms MARLOWE on exactly the low-abundance
contributors that deconvolution suppresses -- so it looked like the better
answer.

It was implemented here and it is worse. Rank of the expected genus:

| sample | no correction | deconvolution | 1/r (max) | 1/r (summed) |
|---|---|---|---|---|
| PXD000001 | 1 | 1 | 1 | 1 |
| CPTAC Lumos | 1 | 1 | 1 | 1 |
| PXD076528 Astral | 1 | 1 | 1 | 1 |
| Eclipse ion-trap | **2** | 38 | **20** | **19** |

Both aggregations were tried -- max per spectrum, which preserves the
one-spectrum-one-vote invariant, and the sum MiCId actually uses. They agree.
Neither improves the near-neighbour tail either: PXD000001 keeps
Chlamydomonas and Oryza behind Pectobacterium, where deconvolution replaces
them with Dickeya and Yersinia.

**The reason is structural, and it is the useful part of this result.** `1/r` is
SYMMETRIC: when Homo and Macaca share a tag, r = 2 and both get 0.5, so their
relative order is untouched. A weight that treats two taxa identically cannot
separate them, and separating near neighbours is the whole problem.
Deconvolution works precisely because its matrix is ASYMMETRIC --
`P[i][j] = shared(i,j)/|kmers(j)|` differs from `P[j][i]` whenever the two taxa
have different proteome sizes, which is what lets one explain the other away.

Two further reasons it transfers badly: FASTag already requires a taxon to carry
EVERY k-mer of a tag, which is itself a strong specificity filter, so r has
little dynamic range left to exploit; and MiCId weights confidently identified
peptides of 8-25 residues against a large protein database, a completely
different r distribution from 7-mer tags against 50 genera.

Do not re-explore this without changing one of those three things.

## Two filters that are implemented but did nothing here

`-species_max_kmer_share` ignores k-mers carried by more than a given fraction
of the reference (they cannot discriminate). `-species_min_margin` drops tags
whose best taxa carry no more of the tag than the runner-up -- MARLOWE's
contrastive rule, adapted, since one proteome per genus leaves no within-genus
fraction to compare with.

Both default to their identity settings, and honestly so: at
`-species_max_kmer_share 0.5` only **212 k-mers** were skipped on PXD000001 and
**no tag** failed the margin test at 0.2, leaving the ranking unchanged. The
whole-tag intersection rule is evidently already doing most of this work. They
are kept because they cost nothing when off and the numbers above are one data
set, not a proof.

## Presence or abstention (`-species_call decoy`, opt-in; exclusive spectra from 1.29)

`-species_call decoy` adds a call to every row of the report: `present`,
`no_call` or `not_detected`. The report never says "absent". The default,
`none`, writes the report as before, byte for byte.

**What is tested.** A spectrum counts for the taxa of its best tag, and
related taxa share most of those spectra: a human run gives Macaca 92 % of
Homo's count. So a taxon is tested on the spectra it explains alone. The taxa
are taken in descending order of observed spectra. For taxon g, the exclusive
count e_g is the number of its spectra that count for no taxon already called
present; `spill_g = o_g - e_g` is what it shares with them. The shared part is
counted in the run, not predicted from the index.

**The null.** Every evaluated target tag is also looked up as 5 deterministic
decoy tags (D) through the same filters. A decoy tag keeps the composition and
length of its tag (I/L folded) and is never the forward or reversed sequence.
With d_g decoy spectra for taxon g, summed over the D replicates, and N trials
(spectra with at least one evaluated target tag), random tags are expected to
give g

    lambda_g = (d_g + 0.5) / D * (N - spectra explained so far) / N

spectra of its own: a spectrum that a present taxon explains is no trial for
the taxa below it. The p-value is the Poisson tail P(X >= e_g | lambda_g),
multiplied by the number of taxa with at least 5 spectra (Bonferroni) and
reported as `decoy_qvalue`. After this one pass, every present taxon is
rechecked against all the other present taxa (taxa called later may explain
its spectra) and becomes a `near_neighbour` if its own spectra no longer
suffice.

**The decision**, in this order:

| call | call_reason | when |
|---|---|---|
| no_call | low_resolution | `-fragment_tolerance_unit Da` (every row) |
| no_call | few_spectra | fewer than 200 spectra with taxon evidence (every row) |
| present | pass | adjusted p <= alpha, e_g / units >= tau, e_g >= n_min |
| no_call | near_neighbour | it shares spectra with a present taxon and its whole count is significant against the random part, but its exclusive spectra do not make it present (not significant, below tau or below n_min): it cannot be told from a present relative |
| not_detected | not_significant, low_share, few_genus_spectra | otherwise, with a detection limit `lod` |

**Up to 1.28** the shared part was predicted from the k-mer overlap of the
index (C[g][h] * N_h), q-values were Benjamini-Hochberg, and the present set
was iterated to a self-consistent set (`no_call unstable` where it could not
be). The prediction was too low, because the abundant proteins of a sample are
the conserved ones: a human run (PXD003531) had ten genera present. On the 37
Orbitrap runs of the species benchmark (development data, not held out), 1.28
called 384 genera that are not in the truth and found 53 of the 56 truth
genera the index holds; the exclusive-spectra call with tau 0.01 calls 30 and
finds 52. Several of the 30 are plausible contaminants the truth does not list
(Homo in bacterial cultures, Bos in cell culture). The four genera missed:
Escherichia at 5 % in one of five yeast-human-E. coli mixtures, Mus in a run
with too few spectra, Plasmodium (7 spectra) in red blood cells, and
Bifidobacterium in a gut community (`near_neighbour`). Ion-trap runs stay `low_resolution`.

**Columns** (appended after `qvalue`, only with `decoy`): `call`,
`call_reason`, `decoy_spectra` (d_g), `decoy_expected` (spill_g + lambda_g, the
count expected without g; named so because `expected` already holds the 1.10
binomial expectation), `decoy_qvalue`,
`share` (the exclusive count e_g over the run's units; before 1.29 the whole
count) and `lod` (the smallest share that would have been called present in this run;
-1 where it does not apply). Downstream readers (the GUI, fastag-bench species
scoring) must read `decoy_expected`, not `expected`, for the call's null.

**Parameters.** alpha, tau and n_min are read from `species_call.tsv` in the
taxonomy directory (installed beside the index, and restored there by the
release workflows after the index tarball is unpacked), or from
`-species_call_params`. The shipped values (alpha 0.01, tau 0.01, n_min 10,
D = 5) are provisional: tau was set on the benchmark runs above, nothing is
tested on held-out data, and `-species_call` stays opt-in. A parameter file
that states another D than 5 gives a warning.
`-species_call` refuses `-stream`.

## Explain-away call (`-species_call explain`, 1.13; removed in 1.14)

`-species_call explain` (1.13) counted a taxon by its distinct tags instead of
spectra and called the taxa one at a time, strongest first: once a taxon was
called, every spectrum with a contributing tag of it counted for no other
taxon, so a relative that only shared tags with the organism in the sample was
left with nothing. Each step tested the taxa against the same count on the
decoy tags (negative binomial, step-down Bonferroni).

Held-out result (1.13, branch `acc113r/species`: `PREREG-species-explain.md`,
`species/results/summary.tsv`; 62 public runs, scored once): **FAIL**. The
primary endpoint passes, the recovery guard fails.

| | explain | decoy call | rule |
|---|---|---|---|
| False genus calls per run (primary) | 0.50 [0.29, 0.73] (31 calls in 19 runs) | 5.98 [4.68, 7.48] (371 calls) | upper bound <= 0.75: PASS |
| Recovery of the genera in the truth (guard) | 38/105 = 0.362 | 77/105 = 0.733 | explain >= decoy - 0.05: FAIL |
| of these: Sus or Bos | 3/68 | 41/68 | |

"False" is the label under the frozen genus rule, not established absence.

The mode was removed in 1.14, together with `-species_reagents` (after
1.13.1, not held-out tested), which tested the tags in listed reagent
proteins (porcine trypsin, bovine serum and milk proteins) of the taxa
`explain` did not call and was read only under `-species_call explain`.
`-species_call explain` is accepted with a warning and read as `none`;
`-species_reagents` is accepted with a warning, has no effect and its file is
not read; the optional `reagent_n_min` key of `species_call.tsv` files is
accepted and ignored. The default (`none`) and the decoy call are unchanged.

## Both tag orientations (`-species_orientation both`, opt-in, 1.12)

Tags are written N->C under a y-ion assumption, so a tag read from b ions is
written reversed. The species lookup reads only the written orientation;
`-db_orientation` (default both) applies to `-fasta` and reconciliation only and
is deliberately not coupled to it, because its default would change the
species report. `-species_orientation both` looks every tag up as written and
reversed (I/L folded after reversal, as `-db_orientation both` folds), each
reading through the same per-tag rule (share cap, whole-tag rule, margin),
and combines them (`combineOrientations`, SpeciesEvidence.h):

| Readings informative | Result |
|---|---|
| one | that reading's taxa |
| both, common taxa | the common taxa (never the union: it would let a tag count for the chance hits of both readings) |
| both, no common taxon | orientation-ambiguous: skipped and counted, so counts can fall as well as rise |
| palindrome (folded) | looked up once |

The tag's E-value is kept, so `-species_evidence best|all` is unchanged.
Under `-species_call decoy` every decoy tag goes through the same rule, so the
random-hit part of the null follows, and the shared spectra are counted from
the same readings. `decoy_qvalue` and `call` are the only values that follow
the orientation rule (experimental, not calibrated).
The analytic `log_pvalue` and `qvalue` columns come from the forward index
background, which the orientation rule does not follow, so under `both` they
are NA, with or without `-species_call decoy`, and a warning says so. The run log gets one stderr line with the
orientation counts (forward only, reverse only, shared, palindromes,
ambiguous skips). The forward k-mer counters of the `Species:` line are those
of a forward run. Default forward is byte-identical to 1.11. Expect up to 2x
the species-phase lookups (times the decoy replicates under decoy). It stays
opt-in until #1's held-out evaluation scores it as its second
pre-registered configuration.

## Honest limitations

- **Conserved proteins inflate near-neighbours.** Bacterial genera (Escherichia,
  Salmonella, Yersinia) appear on the Erwinia run because conserved bacterial
  proteins share k-mers; the true genus still wins on evidence, but the tail is
  not clean. `-species_deconvolve` addresses this directly -- see above for what
  it costs.
- **Any specificity measured here is an upper bound.** A k-mer looks unique
  because there are only ~50 proteomes available to contradict it. The
  deconvolution inherits that: it is a correction, not a calibrated abundance.
- **The q-value is a ranking aid, not a calibrated FDR.** The per-k-mer
  background is a stand-in for the true chance rate, and no simple null model
  reproduces tags from mixed (chimeric) spectra. Trust the top-ranked evidence,
  not the absolute q.
- **Reduced reference = genus/family only.** Species calls are out of scope by
  construction, and a taxon absent from the reference cannot be called (it will
  present as its nearest represented relative).
- Contaminants (trypsin=Sus, serum=Bos, keratin=Homo) are real signal, not
  noise — they show up because they are in the sample.
