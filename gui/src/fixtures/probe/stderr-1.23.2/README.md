# -probe_input refusals of FASTag 1.23.2

The stderr and exit code of `FASTag -probe_input <file>` as the 1.23.2 code
(main df4d7b47, the Mac build `fastag-build-base-1216`) prints them, for the
GUI's input check (checks.ts, inspect.rs failure_reason): the reason, then
TOPP's timing line, except for TOPP's own "File not found".

| file | input |
|---|---|
| raw | a Thermo `.raw` (refused before it is opened) |
| bruker_d | `test/fixtures/bruker/PXD040281_SA_02_trim.d` |
| mzml_gz, mgf_gz, mzml_bz2 | `test/fixtures/Ecoli_MS2_small.{mzML,mgf}`, compressed |
| corrupt_mzml | the first 3000 bytes of `Ecoli_MS2_small.mzML` |
| missing | a path that does not exist |
