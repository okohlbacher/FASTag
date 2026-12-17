# -probe_input of the 1.24 command line (#386 streaming head)

What `FASTag -probe_input <file>` prints with the command line of PR #386
(feat/gz-input 1e18236e, the Mac build; its version string is still 1.23.2),
for the GUI's input check (probe.ts parseProbe, checks.ts preStartChecks,
inspect.rs failure_reason). Captured on 2026-12-17 in a temporary folder, so
the inputs are named without a path.

| file | input | command |
|---|---|---|
| raw.probe.jsonl | `run01.raw`: the Thermo RAW header (`01 A1` and "Finnigan" in UTF-16) and 4096 zero bytes, as `test/thermo_cli_test.sh` makes it | `-probe_input run01.raw` (exit 0, `"status":"not_probed"`) |
| raw_no_dotnet.stderr, .rc | the same file | `DOTNET_ROOT=/tmp/no-dotnet` (an empty folder): exit 6, "this build cannot read Thermo .raw files: ..." |
| mzml_gz.probe.jsonl | `test/fixtures/Ecoli_MS2_small.mzML`, `gzip -c` | `-probe_input ecoli_ms2_small.mzML.gz` (read to the end) |
| mgf_gz_cut.probe.jsonl | `test/fixtures/Ecoli_MS2_small.mgf`, `gzip -c` | `-probe_input ecoli_ms2_small.mgf.gz -acquisition_probe_spectra 1` (stopped early: `ms1`/`ms2` null, `whole_file` false, `spectra_read` 10) |
