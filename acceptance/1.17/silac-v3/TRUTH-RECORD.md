# PREREG-silac-v3: truth record (before any held-out FASTag run)

Committed after the search files were fetched and the truth table was made, and before any FASTag run on a
held-out file. Nothing here changes the frozen selection, command, scorer or thresholds.

## Frozen binary (section 0)

`/ceph/ibmi/abi/oliver/fastag-bench/fastag/silac-v3-5cd7a524/` (read-only), `VERSION.txt`:
- FASTag 1.17.0 (OpenMS 3.7.0-pre-HEAD-2026-11-02); CI run 46864687603 (build, workflow_dispatch) of
  feat/silac-ms1-pairs 5cd7a52443dc2612b60f377468acb4568d7d5d5d, artifact FASTag-linux-x64-portable
- tarball sha256 af8d6ade57d2d7a367b5498953cce04e8099d307798d602ecf01d35d969c699c
- `FASTag/FASTag.bin` sha256 2f0dd1a346f4b009aef83df6df2ca7aee4ba8d2b51024887fa05c730503959b0
(The run's macOS build leg was cancelled for want of a runner; the linux-x64 legs built and tested green.)

Development check with the frozen binary (section 7; development data, PXD046238 LM05805): `silac3 Lys8+Arg10`,
Arg6 `not_assessable pro_conversion` (truth Arg6 0.05, Lys8 0.29, Arg10 0.48).

## Truth

- `truth_silac_v3.py` sha256 c82293a72d59b9f0fb6075e0cdf932e9bb0f7ac79e664b96dcc3479fff91ed81
- `truth-silac-v3.tsv` sha256 7578869c510000c3ef1e2320f6763458312896c70e3c70b5e659ecf33093fe73

Implementation details fixed after reading the search files (before any run): Proteome Discoverer readers (PSMs.txt
with Confidence High; .msf rank-1 PSMs with q <= 0.01); the combined modification "TMTproK8" (pSILAC-TMTpro,
PXD087571) counts as Lys8; MaxQuant evidence without a label set: labels from state mass differences (no result on
the four CAR deposits PXD079310, PXD079319, PXD077924, PXD077889, whose evidence gives neither label names nor
labelled m/z, and whose protocol names no isotope: their 24 runs are `no_search`, all labels ambiguous, listed);
PXD057266 is Lys6 only (`other_label`, listed, not scored); PXD033811 deposits only PEAKS parameter files
(`no_search`); PXD086824's plexDIA runs have no search (`no_search`).

Per class (runs by design; pairs by truth): Orbitrap light-only 22, mixed 24, unresolved 27; pairs present 66,
absent 114, ambiguous 112. timsTOF light-only 24, other-label 6, unresolved 6; pairs present 0, absent 96.
Orbitrap is conclusive by its counts (10 SILAC PXDs listed, 66 present pairs, 22 light-only runs); timsTOF is
inconclusive (3 SILAC PXDs; no truth-present pair).

## Deviations so far (with reasons)

- D1 Node and storage: the fetch started on kim, which went down at 11:56; fetch and runs moved to spock. The shared
  Ceph area filled up: the fetched files (98 GB written there before the warning) were moved to spock's local
  scratch (`/scratch/kohlbach/silac-heldout-v3/data`, rsync --remove-source-files) and the fetch continued there.
  The frozen binary, listings and frozen files stay on Ceph.
- D2 Fetch checksums: PRIDE's checksum field is SHA-1, not MD5; the frozen fetch_v3.py compared MD5 and marked 7
  good search files (and 1 run) bad. The corrected copy fetch_v3_d2.py (sha256 below) compares by length (MD5/SHA-1) and
  re-checks such files; every search file then passed (69/69; SHA-1 where PRIDE lists one, size otherwise).
  fetch_v3_d2.py (the corrected copy; the frozen fetch_v3.py is unchanged) sha256 7160f394ff97f0355b78067b06167bc96d5e617cea06458eea90d61b13b4f452.
