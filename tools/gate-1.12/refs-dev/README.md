# refs-dev: the 1.21.3 references of tools/gate_new_cases.sh

Since 2026-12-07 (owner: move the node-gate baselines to 1.21.3) these are the references of the pinned
release, not development references: written by the v1.21.3 linux-x64 release bundle
(`/ceph/ibmi/abi/oliver/opt/fastag-1.21.3/FASTag/FASTag`, FASTag-1.21.3-linux-x64.tar.gz, sha256
`2251a1fd...` = the GitHub asset digest; FASTag.bin sha256 `cd5902c6...`) on node dax at 32 threads:

    GATE_NEW_REFS=<dir> GATE_IDENT_REFS=/ceph/ibmi/abi/oliver/fastag-gate/refs-1.21.3 \
      tools/gate_new_cases.sh --refs /ceph/ibmi/abi/oliver/opt/fastag-1.21.3/FASTag/FASTag <outdir>

with the inputs staged by `gate_new_cases.sh --stage` in `dax:/scratch/kohlbach/gate-in-1.12`. Every
`same_as` line is "yes" against `refs-1.21.3` (gate.sh's digests of the same bundle). A second run of the
bundle against them, and FASTag main (f15e0c6d, built on dax against OpenMS 685e0290), give NEW CASES PASS
(7 cases).

Against the previous set (1.12 development builds, same_as against refs-1.10.0), the digests of
dia_refuse, pseudo_pass and etd_auto are unchanged; census_dda (the census and summary files, not the
tags), census_recon, chem_reports and species_call (tags.tsv) changed, because defaults changed since
1.12. All seven BINARY.<case>.txt files now name the 1.21.3 bundle. The 1.12-era sets (refs-1.12.0)
need GATE_IDENT_REFS=/ceph/ibmi/abi/oliver/fastag-gate/refs-1.10.0 since the default moved. `chem_reports` no longer uses the removed
`-digest_models_version v2` (BACKLOG, 1.21 PR2): its digest.tsv now comes from the 1.11 models, as 1.21
runs it. refs-1.12.0 keeps the 1.12.0 set.
