# PREREG-silac-v4: truth record (before any held-out FASTag run)

Committed after the search files were fetched and the truth table was made, and before any FASTag run on a held-out
file. Nothing here changes the frozen selection, command, scorer or thresholds.

## Fetch

130/130 files (86 runs, 44 search files; 115 GB) on spock scratch `/scratch/kohlbach/silac-heldout-v4/data`, every
size equal to the frozen manifest. PRIDE lists no checksum for any of them, so the check is by size (the frozen fetch
rule); the sha256 of every file is in `fetch-log.tsv`. The frozen PRIDE listings on spock equal `prereg/listing-sha256.txt`.

## Truth

- `truth_silac_v4.py` sha256 62284edd2fcee2e2ed914fb1eb71595166d343ac43c11176b9c2fe4693f8cba0
- `truth-silac-v4.tsv` sha256 297bb565e1cc7faf2b84a6c9f95d65a55e9292039132cf208305df257f6176fb

`truth_silac_v4.py` = v3's truth script plus, written after reading the search files and before any run: a MaxQuant
msms.txt reader (label from "Labeling state" with the mqpar/summary label set, else from the label named on the
C-terminal residue; read line by line, a line without the header's field count skipped: one in PXD071779's 3.5 GB
msms.txt); FragPipe psm.tsv without fragger.params takes the labels it could see from its observed label
modifications. No reader for Spectronaut (PXD070854: a DIA multi-channel report naming no label per channel).

Runs without per-run truth (`no_search`, listed, not scored): PXD073558 (evidence names the runs, but no label set is
deposited and the state-mass derivation finds none: 265 state-1 rows); PXD073555 (deposited run names differ from the
search's: Experiment01_fraction1 vs 1RKO12d20160802); PXD073468 4 of 6 (its Proteome Discoverer exports name files by
an internal file ID; two runs are in the FragPipe psm.tsv); PXD071779 (its msms.txt holds other runs, the
2025_11_26_ETD_Yuchen_BNS set); PXD070854 (Spectronaut).

Per class: Orbitrap runs light-only 27, mixed 13, single-label 1, unresolved 27; pairs present **27**, absent 139,
ambiguous 106. timsTOF light-only 18; pairs absent 72. The Orbitrap class lists 10 SILAC PXDs and has 27 light-only
runs and 27 truth-present pairs: conclusive by the rule (≥ 15 each). timsTOF: no SILAC PXD, inconclusive by rule.

## Deviations so far

None beyond what the prereg covers. (The frozen binary sits on spock scratch, not Ceph: written into the freeze record
before the freeze.)
