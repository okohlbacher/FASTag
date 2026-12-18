# refs-dev: the 1.25.0 references of tools/gate_new_cases.sh

Since 2026-12-18 (the node gate followed CI's score pin to 1.25.0, PR #404; 1.22.0 from 2026-12-09, 1.21.3 from
2026-12-07) these are the references of the pinned release, not development references: written by the v1.25.0
linux-x64 release bundle (`/ceph/ibmi/abi/oliver/opt/fastag-1.25.0/FASTag/FASTag`, FASTag-1.25.0-linux-x64.tar.gz,
sha256 `5ab8d250...` = the GitHub asset digest; FASTag.bin sha256 `ef8f05be...`; OpenMS cabcbfec42) on node dax at
32 threads:

    GATE_NEW_REFS=<dir> GATE_IDENT_REFS=/ceph/ibmi/abi/oliver/fastag-gate/refs-1.25.0 \
      tools/gate_new_cases.sh --refs /ceph/ibmi/abi/oliver/opt/fastag-1.25.0/FASTag/FASTag <outdir>

with the inputs staged by `gate_new_cases.sh --stage` in `dax:/scratch/kohlbach/gate-in-1.12`. Every
`same_as` line is "yes" against `refs-1.25.0` (gate.sh's digests of the same bundle). A second run of the
bundle against them (with the appended-columns rule off), and the branch that moved the pin (793716cc, built on dax
against OpenMS cabcbfec42, with the rule on and off), give NEW CASES PASS (7 cases).

Against the 1.22.0 set only census_recon and chem_reports changed, both by #400 (1.25.0: index masses summed per
range). `recon.tsv`: `delta_mass` moves by 0.0001 Da in 20 of 46,157 rows. `delta.tsv`: one gap crosses an edge of
the 0.0005 Da bins, so one of its 1,840 rows moves from 1526.8840 to 1526.8845. chem_reports' `massgap.tsv` moves
that gap's histogram line the same way. Every other line of every digest, info lines included, is unchanged, and the
digests of the other five cases are the same. All seven BINARY.<case>.txt files now name the 1.25.0 bundle.

1.22.0 changed only `delta.tsv` of chem_reports and census_recon against the 1.21.3 set: 1.21.6 appended five
`-delta_out` columns (#324), which the appended-columns rule accepted against the 1.21.3 references.

Before 1.21.3 (2026-12-07) these were development references of the 1.12 items, same_as against refs-1.10.0; the
1.12-era sets (refs-1.12.0) need GATE_IDENT_REFS=/ceph/ibmi/abi/oliver/fastag-gate/refs-1.10.0. `chem_reports` no
longer uses the removed `-digest_models_version v2` (BACKLOG, 1.21 PR2): its digest.tsv comes from the 1.11 models,
as 1.21 and later run it. refs-1.12.0 keeps the 1.12.0 set.
