# PREREG-silac-v5: truth record (before any held-out FASTag run)

Committed after the files were fetched and the truth table was made, and before any FASTag run on a held-out file.
Nothing here changes the frozen selection, command, binary, scorer or thresholds.

## Fetch (deviation D1)

246/246 files (195 runs, 51 search files; 260 GB) on dax scratch `/scratch/kohlbach/silac-heldout-v5/data`, every size
equal to the frozen manifest; `pxd` checked PRIDE's MD5 and size on download; the sha256 of every file is in
`fetch-log.tsv`.

**D1 (procedure, not content):** the frozen `fetch_v5.sh` fetches into the group's PRIDE mirror. Its first `pxd get`
calls hit the mirror's Ceph quota realm (93 GB free; pxd refused PXD067091: "need ... + 50 GB margin"); the set needs
260 GB. All gets were stopped and the six submitted Globus tasks cancelled (PXD066763's had completed and was
published to the group mirror). `fetch_v5_d1.sh` then ran the same `pxd get` / `pxd stage` of the same named files
with a private pxd root on dax scratch (`--root /scratch/kohlbach/silac-heldout-v5/pxdroot`, FTP then HTTPS, same
MD5/size checks), six data sets at a time, plus parallel HTTPS pre-fetches into that root and one retry
(`fetch_v5_d1_retry.sh`) for five data sets with EBI connection failures. `pxd stage` writes `<PXD>/raw/<file>`; the
files were moved to `<PXD>/<file>`, the layout the frozen runner reads. No held-out file was opened before this.

## Truth

- `truth_silac_v5.py` sha256 319905a932e9e2a1bf86aaeffd337befa33a10d42b82882ed2d031cfa1e62f76
- `truth-silac-v5.tsv` sha256 d85f361e1505f857192d9ff286c917bb90230fed677b2dcc9f0842148f1db49b

`truth_silac_v5.py` = the frozen script (v5-a, v5-b of the prereg) plus, written after reading the search files and
before any run:

- **v5-r1** PEAKS "DB search psm.csv" reader (PXD029481, timsTOF): run from Source File, the C-terminal label from the
  inline mass ("K(+8.01)", tolerance 0.006 Da), labels seen = label masses on K or R in the table.
- **v5-r2** Proteome Discoverer .msf of the legacy schema (PD 2.1, no TargetPsms; PXD079779): rank-1 PSMs of
  confidence level 3, run via SpectrumHeaders, MassPeaks, WorkflowInputFiles; label by modification mass.
- **v5-r3** MaxQuant `msmsScans.txt` is not read as `msms.txt` (a table of every MS/MS scan; PXD068486).
- **v5-c** PXD079779 is `other_label`: its "heavy" search is 15N metabolic labelling (Label:15N(1..4) on every
  residue), not a tested SILAC label; listed, not scored (as Lys6 in v3).

Per deposit: PXD068487, PXD067415, PXD067012, PXD066763, PXD066753, PXD066402 (MaxQuant and PD 3.x) and PXD029481
(PEAKS) have per-run truth. Not scored: PXD065857 (`no_search`: its MaxQuant search holds the Gel01 runs, the frozen
picks are Gel02); PXD068486 and PXD067091 (`no_label_search`, v5-b: PXD068486's evidence has labeling states but
deposits no label set and its state-1 rows carry the state-0 m/z, so no label can be derived; PXD067091's PD 3.2 PSMs
carry no label modification); PXD079779 (`other_label`).

Per class: **Orbitrap** 171 runs: light-only 124 (120 label-free T2, 4 PXD066402 T1), mixed 15, single-label 4,
unresolved 22, other-label 6; truth-present pairs **44**, absent 527; 10 SILAC PXDs listed. Conclusive by the rule
(>= 10 SILAC PXDs, >= 15 present pairs, >= 15 light-only runs). **timsTOF** 24 runs: 1 SILAC PXD (inconclusive by
rule), mixed 3, light-only 18; present 6, absent 84.

## Deviations so far

D1 (above). None else.
