#!/usr/bin/env bash
# How often an mzPeak run reads its archive, and what a corrupt archive does.
#
#   mzpeak_passes_test.sh <FASTag> <fixture.mzML> <outdir>
#
# MzPeakFile reads an archive front to back, and every pass opens it anew (its index and spectrum metadata) and,
# unless it reads metadata only, decodes every peak. A run counts its passes and, under FASTAG_TIMING, prints
# "FASTAG_MZPEAK opens=<n> peak_passes=<m>". The counts a default run must keep:
#
#   the tagging stream                          1 open, a peak pass
#   the acquisition check + the ion-trap probe  1 open, metadata only: one pass collects the acquisition probe and
#                                                screens the probe's candidate draw by their metadata
#   the probe's candidates                       1 open, a peak pass, only when the screen kept a candidate (an
#                                                ion-trap MS2); none on a run without ion-trap MS2
#
# so an Orbitrap run opens the archive twice and decodes its peaks once (1.22.0: 3 opens, 2 peak passes), an
# ion-trap run three times and twice. -acquisition_check off leaves the screen a pass of its own (same counts);
# -uniform_tolerance has no probe, so no screen: the stream and the acquisition check's own probe (2 and 1);
# both together read the archive once. -out_spectra adds one peak pass (the export), and as .mzML one open before
# the stream, metadata only (the parameter names in file order, below). A peak pass is counted when a
# pass hands out a spectrum with peaks, not by what its caller asked for. When the metadata pass fails (test hook
# FASTAG_TEST_FAIL_MZPEAK_SCREEN, with FASTAG_TEST_HOOKS=1) the acquisition check reads its own probe and the
# probe's peak pass reads every drawn candidate: 3 opens, 2 peak passes. The tags, the QC report and the digest
# report are the same on every path, and the Orbitrap run's tags equal the mzML's (the ion-trap archive's:
# mzpeak_tolerance_by_analyzer). -complement_window auto is refused for mzPeak input (exit 6), so the counts hold
# for every window an mzPeak run accepts. With FASTAG_BASELINE_BIN, the -out_spectra export (.mzpeak members, and
# the .mzML with the run's time stamps, checksum and FASTag's version masked) equals the baseline's; with
# FASTAG_BASELINE_REQUIRED=1 (tools/gate_job.sh) a missing baseline or python3 fails the test. Both archives hold
# MS2 only and no spectrum parameter but the filter string (OpenMS's writer stores no other), so the comparison does
# not reach the parameter order of an archive whose MS2 carry a parameter the MS1 lack ahead of a shared one: that
# order changed in 1.23.0 (CHANGELOG), and only an archive from another converter (mzpeak-convert) shows it.
#
# The archives: the fixture (139 MS2, ion-trap filter strings) written whole by -out_spectra, and a copy without
# filter strings, which the run instrument (an Orbitrap) classes as no ion trap.
#
# A corrupt archive: a truncated one fails at the open; one whose peak member is damaged in the middle fails in
# the first pass that decodes peaks. On the ion-trap archive that is the probe's candidate pass, before any output
# is opened; on the Orbitrap archive the tagging stream, after the outputs were staged (the screen keeps no
# candidate, so no peak pass runs before; 1.22.0 found it in the probe's pass). Either way the run exits 3
# (INPUT_FILE_CORRUPT), names the archive, and leaves no output and no temporary file. With FASTAG_BASELINE_BIN
# (the pinned release, 1.28.0, or one before the screen such as 1.22.0) the baseline must exit the same. So must a
# copy of the Orbitrap archive with a chromatogram member that cannot be read (python3): the stream reads the
# chromatograms before any spectrum, and by index the open reads them (1.23.2), so it exits 3 on every path, the
# default at -threads 16 included.
#
# The counts above are the stream's (FASTAG_MZPEAK_PATH=stream, the default at up to 8 threads). Read by index
# (FASTAG_MZPEAK_PATH=random, and the default above 8 threads, with an OpenMS that has OnDiscMzPeakExperiment), every
# run opens its archive once and every read before the loop reads only the spectra it needs: 1 open and 1 peak pass
# on every path above, -out_spectra included (its export reads by index too); the tags, the QC and digest reports,
# the acquisition call and the probe lines equal the stream's on every path, and the corrupt archives fail as they
# do there. A build without it says so and the random checks are skipped. Without FASTAG_MZPEAK_PATH a run reads by
# index when it runs more than 8 threads (its FASTAG_THREADS line: a build without OpenMP runs one) and streams
# otherwise: -threads 8, 9 and 16, each with the stream's tags. -subsample streams at any thread count: streamed,
# every spectrum's peaks are decoded, by index only the sampled ones, so an archive whose peaks are damaged only
# outside the mask exits 3 streamed and 0 by index. Checked on a copy of the Orbitrap archive with one Parquet row
# group per spectrum and its last spectrum's m/z damaged (with pyarrow): -subsample 10 at -threads 16 exits 3 with
# the stream's wording without FASTAG_MZPEAK_PATH, 0 by index. FASTAG_MZPEAK_PATH=stream at -threads 16 (the
# stream's read-ahead, no longer the default there) gives the tags of -threads 4, and so does -subsample 50% at
# -threads 16 those of -threads 4; both also the same "<n> MS2 spectra, <m> tags" line, and the stream at -threads 16
# the QC and digest reports of -threads 4. The line and the reports sum what each tagging thread counted. With
# MSVC's OpenMP, where omp_set_num_threads() sets the count for the whole process, the stream's reader thread (which
# sets its decoding threads) left counters for 4 of the 16 threads (1.26.0 and before): the line and the reports
# missed the other threads' spectra, and a run whose MS2 none of the 4 tagged exited 13 (windows-x64, 2026-12-19).
#
# The parameter order: -out_spectra .mzML writes a spectrum's parameters in the order in which the process first met
# their names, so with -out_spectra .mzML every spectrum's metadata is read once in file order, on one thread, before
# any other read (by index in the reader's open, streamed in a read of its own before the stream: one more open).
# With python3 and pyarrow, two copies of the Orbitrap archive: one whose first 40 spectra are MS1 carrying
# "[Thermo Trailer Extra]Ion Injection Time (ms):" and whose MS2 carry "...Charge State:" and "...Monoisotopic M/Z:"
# ahead of it (the CHANGELOG 1.23.0 example), and one whose names are first met after the first 64 spectra (100 MS1
# without parameters; the MS2 at 100 carries "...Early:" behind 3,000 other parameters, which make it slow to
# convert, and every later MS2 "...Later:" ahead of "...Early:"). Without the read in file order (1.25.0) the stream
# met an MS2's names first on the first copy, and on the second both paths wrote "Later:" first in every run of these
# checks. By index at 16 threads and streamed at 4 and 16 threads, the export must write them in file order: Ion
# Injection Time first, and "Early:" before "Later:". Every such run starts in an empty directory (a failed run keeps
# the files an earlier one left, so its order would be read from them), counts every MS2 of its archive (99 and 39),
# and prints its output to stderr when it fails. Skipped without python3 or pyarrow; any other failure to make the
# copies fails the test.
#
# Both pyarrow helpers end with os._exit(0) once the archive is closed and "written" is out: the interpreter's
# teardown after pyarrow once aborted ("terminate called without an active exception", linux-arm64, 2026-12-16), and
# its message beside "written" failed a finished copy.
#
# Exits 77 (ctest SKIP) when the build has no mzPeak support or OpenMS's shared data is unreachable.
set -u
export LC_ALL=C
BIN="$1"; MZ="$2"; OUT="$3"

[ -r "$MZ" ] || { echo "SKIP: fixture not readable: $MZ" >&2; exit 77; }
if ! HELP=$("$BIN" --help 2>&1); then
  if printf '%s' "$HELP" | grep -qiE 'OPENMS_DATA_PATH|share/OpenMS|shared data'; then
    echo "SKIP: OpenMS shared data unreachable; set OPENMS_DATA_PATH" >&2; exit 77
  fi
  echo "FAIL: $BIN --help failed:"; printf '%s\n' "$HELP" | tail -5; exit 1
fi

rm -rf "$OUT"; mkdir -p "$OUT"
fail=0
ck() { if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1: got '$2' want '$3'"; fail=1; fi; }
identical() { if cmp -s "$2" "$3"; then echo "  ok   $1"; else echo "  FAIL $1: $2 and $3 differ"; fail=1; fi; }
run() {
  local name="$1" rc=0
  shift
  FASTAG_TIMING=1 "$BIN" "$@" >"$OUT/$name.log" 2>&1 || rc=$?
  if [ "$rc" -ne 0 ]; then
    printf '\nFASTag run %s exited %s. Arguments:' "$name" "$rc" >&2
    printf ' %q' "$@" >&2
    printf '\n' >&2
    cat "$OUT/$name.log" >&2
  fi
  return "$rc"
}
passes() { grep -E '^FASTAG_MZPEAK ' "$OUT/$1.log" | sed 's/^FASTAG_MZPEAK //'; }
probe_lines() { grep -c '^Tolerance by analyzer: mzPeak probe pass' "$OUT/$1.log"; }
counts() { tr -d '\r' < "$OUT/$1.log" | grep -E '^[0-9]+ MS2 spectra, [0-9]+ tags'; }
ALL=(-tag_length 2 -fragment_tolerance 1 -fragment_tolerance_unit Da -max_evalue 0 -uniform_tolerance -threads 4)

# The archives.
grep -v '<userParam name="filter string"' "$MZ" > "$OUT/orbi.mzML"
run wi -in "$MZ" -out "$OUT/wi.tsv" -out_spectra "$OUT/itms.mzpeak" "${ALL[@]}"
rc=$?
if grep -q "This build has no mzPeak support" "$OUT/wi.log"; then
  echo "SKIP: this build has no mzPeak support" >&2; exit 77
fi
ck "ion-trap archive written" "$rc" "0"
run wo -in "$OUT/orbi.mzML" -out "$OUT/wo.tsv" -out_spectra "$OUT/orbi.mzpeak" "${ALL[@]}"
ck "Orbitrap archive written" "$?" "0"

# The counts: the stream's.
export FASTAG_MZPEAK_PATH=stream
run o -in "$OUT/orbi.mzpeak" -out "$OUT/o.tsv" -qc_out "$OUT/o.qc.tsv" -digest_out "$OUT/o.dg.tsv" -threads 4
ck "Orbitrap run exits 0" "$?" "0"
ck "Orbitrap run: stream + one metadata pass, no candidate peak pass" "$(passes o)" "opens=2 peak_passes=1"
ck "Orbitrap run: the probe pass line, once" "$(probe_lines o)" "1"
run i -in "$OUT/itms.mzpeak" -out "$OUT/i.tsv" -threads 4
ck "ion-trap run exits 0" "$?" "0"
ck "ion-trap run: stream + one metadata pass + the candidates' peak pass" "$(passes i)" "opens=3 peak_passes=2"
ck "ion-trap run: the probe pass line, once" "$(probe_lines i)" "1"
run o_off -in "$OUT/orbi.mzpeak" -out "$OUT/o_off.tsv" -qc_out "$OUT/o_off.qc.tsv" -digest_out "$OUT/o_off.dg.tsv" \
    -threads 4 -acquisition_check off
ck "-acquisition_check off: the screen in a pass of its own" "$(passes o_off)" "opens=2 peak_passes=1"
run i_off -in "$OUT/itms.mzpeak" -out "$OUT/i_off.tsv" -threads 4 -acquisition_check off
ck "-acquisition_check off, ion trap: screen + candidates" "$(passes i_off)" "opens=3 peak_passes=2"
run o_uni -in "$OUT/orbi.mzpeak" -out "$OUT/o_uni.tsv" -qc_out "$OUT/o_uni.qc.tsv" -digest_out "$OUT/o_uni.dg.tsv" \
    -threads 4 -uniform_tolerance
ck "-uniform_tolerance: no screen, the acquisition check's own probe" "$(passes o_uni)" "opens=2 peak_passes=1"
ck "-uniform_tolerance: no probe pass line" "$(probe_lines o_uni)" "0"
run o_min -in "$OUT/orbi.mzpeak" -out "$OUT/o_min.tsv" -threads 4 -uniform_tolerance -acquisition_check off
ck "-uniform_tolerance -acquisition_check off: the stream alone" "$(passes o_min)" "opens=1 peak_passes=1"
run o_exp -in "$OUT/orbi.mzpeak" -out "$OUT/o_exp.tsv" -out_spectra "$OUT/o_exp.mzpeak" -threads 4
ck "-out_spectra: one more peak pass (the export)" "$(passes o_exp)" "opens=3 peak_passes=2"
FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_MZPEAK_SCREEN=1 run o_fb -in "$OUT/orbi.mzpeak" -out "$OUT/o_fb.tsv" -threads 4
ck "failed metadata pass: exit 0" "$?" "0"
ck "failed metadata pass: the acquisition check's own probe + every candidate's peak pass" "$(passes o_fb)" \
   "opens=3 peak_passes=2"
ck "failed metadata pass: the same acquisition call" "$(grep '^Acquisition check: ' "$OUT/o_fb.log")" \
   "$(grep '^Acquisition check: ' "$OUT/o.log")"
# On the ion-trap archive the peak pass must read every drawn candidate: the probe then measures the same window.
FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_MZPEAK_SCREEN=1 run i_fb -in "$OUT/itms.mzpeak" -out "$OUT/i_fb.tsv" -threads 4
ck "failed metadata pass, ion trap: exit 0" "$?" "0"
ck "failed metadata pass, ion trap: 3 opens, 2 peak passes" "$(passes i_fb)" "opens=3 peak_passes=2"
ck "failed metadata pass, ion trap: the same probe (window, draw)" \
   "$(grep '^Tolerance by analyzer: ion-trap MS2 at ' "$OUT/i_fb.log")" \
   "$(grep '^Tolerance by analyzer: ion-trap MS2 at ' "$OUT/i.log")"
ck "failed metadata pass, ion trap: the probe draw found 139 ion-trap MS2" \
   "$(grep -c 'The probe draw found 139 ion-trap MS2' "$OUT/i_fb.log")" "1"
run o_auto -in "$OUT/orbi.mzpeak" -out "$OUT/o_auto.tsv" -threads 4 -complement_window auto
ck "-complement_window auto: refused for mzPeak (exit 6)" "$?" "6"
ck "-complement_window auto: the refusal names the inputs" \
   "$(grep -c 'complement_window auto needs mzML or MGF input' "$OUT/o_auto.log")" "1"

# The same tags on every path; the Orbitrap archive's equal the mzML's.
for r in o_off o_uni o_min o_exp o_fb; do identical "Orbitrap: $r == default" "$OUT/o.tsv" "$OUT/$r.tsv"; done
for r in o_off o_uni; do
  identical "Orbitrap: $r QC report == default" "$OUT/o.qc.tsv" "$OUT/$r.qc.tsv"
  identical "Orbitrap: $r digest report == default" "$OUT/o.dg.tsv" "$OUT/$r.dg.tsv"
done
identical "ion trap: -acquisition_check off == default" "$OUT/i.tsv" "$OUT/i_off.tsv"
identical "ion trap: failed metadata pass == default" "$OUT/i.tsv" "$OUT/i_fb.tsv"
run om -in "$OUT/orbi.mzML" -out "$OUT/om.tsv" -threads 4
ck "Orbitrap mzML run exits 0" "$?" "0"
identical "Orbitrap: tags from the archive == tags from the mzML" "$OUT/om.tsv" "$OUT/o.tsv"
ck "Orbitrap run: no ion-trap MS2" "$(grep -c '^Tolerance by analyzer: 0 ion-trap MS2 tagged at' "$OUT/o.log")" "1"
unset FASTAG_MZPEAK_PATH
run d_probe -in "$OUT/orbi.mzpeak" -out "$OUT/d_probe.tsv" -threads 4 -uniform_tolerance -acquisition_check off
ck "without FASTAG_MZPEAK_PATH, -threads 4: the stream" "$(grep '^FASTAG_MZPEAK_PATH ' "$OUT/d_probe.log")" \
   "FASTAG_MZPEAK_PATH stream"
# The stream above 8 threads (its read-ahead on), which the default no longer takes there: the same tags.
FASTAG_MZPEAK_PATH=stream run s16 -in "$OUT/orbi.mzpeak" -out "$OUT/s16.tsv" -qc_out "$OUT/s16.qc.tsv" \
  -digest_out "$OUT/s16.dg.tsv" -threads 16
ck "FASTAG_MZPEAK_PATH=stream, -threads 16: exits 0" "$?" "0"
ck "FASTAG_MZPEAK_PATH=stream, -threads 16: the stream" "$(grep '^FASTAG_MZPEAK_PATH ' "$OUT/s16.log")" \
   "FASTAG_MZPEAK_PATH stream"
identical "FASTAG_MZPEAK_PATH=stream, -threads 16: tags == -threads 4" "$OUT/o.tsv" "$OUT/s16.tsv"
ck "FASTAG_MZPEAK_PATH=stream, -threads 16: the MS2 and tag counts == -threads 4" "$(counts s16)" "$(counts o)"
identical "FASTAG_MZPEAK_PATH=stream, -threads 16: QC report == -threads 4" "$OUT/o.qc.tsv" "$OUT/s16.qc.tsv"
identical "FASTAG_MZPEAK_PATH=stream, -threads 16: digest report == -threads 4" "$OUT/o.dg.tsv" "$OUT/s16.dg.tsv"
# -subsample streams at any thread count (1.23.2): the default at -threads 16 reads as the stream does.
FASTAG_MZPEAK_PATH=stream run sub4 -in "$OUT/orbi.mzpeak" -out "$OUT/sub4.tsv" -threads 4 -subsample 50%
ck "-subsample 50%, stream, -threads 4: exits 0" "$?" "0"
run dsub16 -in "$OUT/orbi.mzpeak" -out "$OUT/dsub16.tsv" -threads 16 -subsample 50%
ck "without FASTAG_MZPEAK_PATH, -subsample 50%, -threads 16: exits 0" "$?" "0"
ck "without FASTAG_MZPEAK_PATH, -subsample 50%, -threads 16: the stream" "$(grep '^FASTAG_MZPEAK_PATH ' "$OUT/dsub16.log")" \
   "FASTAG_MZPEAK_PATH stream"
identical "without FASTAG_MZPEAK_PATH, -subsample 50%, -threads 16: tags == the stream's" "$OUT/sub4.tsv" "$OUT/dsub16.tsv"
ck "without FASTAG_MZPEAK_PATH, -subsample 50%, -threads 16: the MS2 and tag counts == -threads 4" \
   "$(counts dsub16)" "$(counts sub4)"

# Read by index: the same runs, one open and one peak pass each, the same outputs and lines.
FASTAG_MZPEAK_PATH=random run r_probe -in "$OUT/orbi.mzpeak" -out "$OUT/r_probe.tsv" -threads 4 -uniform_tolerance \
    -acquisition_check off
RANDOM_OK=0
if [ "$(grep '^FASTAG_MZPEAK_PATH ' "$OUT/r_probe.log")" != "FASTAG_MZPEAK_PATH random" ]; then
  echo "  note: this build cannot read mzPeak by index (no OnDiscMzPeakExperiment); the random-access checks are skipped"
else
  RANDOM_OK=1
  export FASTAG_MZPEAK_PATH=random
  run r_o -in "$OUT/orbi.mzpeak" -out "$OUT/r_o.tsv" -qc_out "$OUT/r_o.qc.tsv" -digest_out "$OUT/r_o.dg.tsv" -threads 4
  ck "random: Orbitrap run exits 0" "$?" "0"
  run r_i -in "$OUT/itms.mzpeak" -out "$OUT/r_i.tsv" -threads 4
  ck "random: ion-trap run exits 0" "$?" "0"
  run r_o_off -in "$OUT/orbi.mzpeak" -out "$OUT/r_o_off.tsv" -qc_out "$OUT/r_o_off.qc.tsv" -digest_out "$OUT/r_o_off.dg.tsv" \
      -threads 4 -acquisition_check off
  run r_i_off -in "$OUT/itms.mzpeak" -out "$OUT/r_i_off.tsv" -threads 4 -acquisition_check off
  run r_o_uni -in "$OUT/orbi.mzpeak" -out "$OUT/r_o_uni.tsv" -qc_out "$OUT/r_o_uni.qc.tsv" -digest_out "$OUT/r_o_uni.dg.tsv" \
      -threads 4 -uniform_tolerance
  run r_o_min -in "$OUT/orbi.mzpeak" -out "$OUT/r_o_min.tsv" -threads 4 -uniform_tolerance -acquisition_check off
  run r_o_exp -in "$OUT/orbi.mzpeak" -out "$OUT/r_o_exp.tsv" -out_spectra "$OUT/r_o_exp.mzpeak" -threads 4
  run r_o_1 -in "$OUT/orbi.mzpeak" -out "$OUT/r_o_1.tsv" -threads 1
  FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_MZPEAK_SCREEN=1 run r_o_fb -in "$OUT/orbi.mzpeak" -out "$OUT/r_o_fb.tsv" -threads 4
  ck "random: failed metadata pass: exit 0" "$?" "0"
  FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_MZPEAK_SCREEN=1 run r_i_fb -in "$OUT/itms.mzpeak" -out "$OUT/r_i_fb.tsv" -threads 4
  ck "random: failed metadata pass, ion trap: exit 0" "$?" "0"
  for r in o i o_off i_off o_uni o_min o_exp o_fb i_fb; do
    ck "random: $r reads by index" "$(grep '^FASTAG_MZPEAK_PATH ' "$OUT/r_$r.log")" "FASTAG_MZPEAK_PATH random"
    ck "random: $r opens the archive once, one peak pass" "$(passes r_$r)" "opens=1 peak_passes=1"
    identical "random: $r tags == the stream's" "$OUT/$r.tsv" "$OUT/r_$r.tsv"
    ck "random: $r the acquisition call == the stream's" "$(grep '^Acquisition check: ' "$OUT/r_$r.log")" \
       "$(grep '^Acquisition check: ' "$OUT/$r.log")"
    ck "random: $r the probe pass line == the stream's (count)" "$(probe_lines r_$r)" "$(probe_lines $r)"
    ck "random: $r the per-analyser line == the stream's" "$(grep '^Tolerance by analyzer: [0-9a-z]' "$OUT/r_$r.log" | grep -v 'probe pass')" \
       "$(grep '^Tolerance by analyzer: [0-9a-z]' "$OUT/$r.log" | grep -v 'probe pass')"
  done
  identical "random: -threads 1 tags == the stream's" "$OUT/o.tsv" "$OUT/r_o_1.tsv"
  for r in o o_off o_uni; do
    identical "random: $r QC report == the stream's" "$OUT/$r.qc.tsv" "$OUT/r_$r.qc.tsv"
    identical "random: $r digest report == the stream's" "$OUT/$r.dg.tsv" "$OUT/r_$r.dg.tsv"
  done
  ck "random: -out_spectra .mzpeak members == the stream's" "$("${FASTAG_PYTHON:-python3}" -I - "$OUT/o_exp.mzpeak" "$OUT/r_o_exp.mzpeak" <<'PYEOF'
import sys, zipfile
a, b = (zipfile.ZipFile(p) for p in sys.argv[1:3])
na, nb = [i.filename for i in a.infolist()], [i.filename for i in b.infolist()]
print("same" if na == nb and all(a.read(n) == b.read(n) for n in na) else "differ")
PYEOF
)" "same"
  unset FASTAG_MZPEAK_PATH
  # Without FASTAG_MZPEAK_PATH: by index above 8 threads, streamed at 8 and fewer, the stream's tags either way. The
  # threads the run itself counted decide (FASTAG_THREADS threads=<n>; one in a build without OpenMP).
  for t in 8 9 16; do
    run d$t -in "$OUT/orbi.mzpeak" -out "$OUT/d$t.tsv" -threads $t
    ck "without FASTAG_MZPEAK_PATH, -threads $t: exits 0" "$?" "0"
    n=$(sed -n 's/^FASTAG_THREADS threads=\([0-9]*\) .*/\1/p' "$OUT/d$t.log")
    want=stream; [ "${n:-0}" -gt 8 ] && want=random
    ck "without FASTAG_MZPEAK_PATH, -threads $t ($n threads): $want" "$(grep '^FASTAG_MZPEAK_PATH ' "$OUT/d$t.log")" \
       "FASTAG_MZPEAK_PATH $want"
    identical "without FASTAG_MZPEAK_PATH, -threads $t: tags == the stream's" "$OUT/o.tsv" "$OUT/d$t.tsv"
  done
  # (a build without OpenMP runs one thread at any -threads: then only the path above is checked)
  if [ "$(sed -n 's/^FASTAG_THREADS threads=\([0-9]*\) .*/\1/p' "$OUT/d16.log")" -gt 1 ] 2>/dev/null; then
    ck "without FASTAG_MZPEAK_PATH, -threads 9: 9 threads counted" \
       "$(sed -n 's/^FASTAG_THREADS threads=\([0-9]*\) .*/\1/p' "$OUT/d9.log")" "9"
  else
    echo "  note: this build runs one thread (no OpenMP); the -threads 9 count is not checked"
  fi

  # The parameter order of -out_spectra .mzML on both paths (see the header).
  PYO=${FASTAG_PYTHON:-python3}
  made=$("$PYO" -I - "$OUT/orbi.mzpeak" "$OUT/params.mzpeak" "$OUT/late.mzpeak" <<'PYEOF' 2>&1
import hashlib, io, json, os, sys, zipfile
try:
    import pyarrow as pa, pyarrow.parquet as pq
except ImportError:
    print("no pyarrow"); sys.exit(0)
src, dst_params, dst_late = sys.argv[1:4]
zi = zipfile.ZipFile(src)
index = json.loads(zi.read("mzpeak_index.json"))
t0 = pq.read_table(io.BytesIO(zi.read("spectra_metadata.parquet")))
v = pa.struct([("integer", pa.int64()), ("float", pa.float64()), ("string", pa.large_string()), ("boolean", pa.bool_())])
ptype = pa.large_list(pa.struct([("value", v), ("accession", pa.string()), ("name", pa.large_string()), ("unit", pa.string())]))
def up(name, s):
    return {"value": {"string": s}, "name": "[Thermo Trailer Extra]" + name}
def write(dst, ms1_below, params):
    t = t0
    lvl = [1 if i < ms1_below else l for i, l in zip(t.column("index").to_pylist(), t.column("ms_level").to_pylist())]
    par = [params(i, l) for i, l in zip(t.column("index").to_pylist(), lvl)]
    t = t.set_column(t.schema.get_field_index("ms_level"), t.schema.field("ms_level"),
                     pa.array(lvl, type=t.schema.field("ms_level").type))
    if "parameters" in t.schema.names:
        t = t.remove_column(t.schema.get_field_index("parameters"))
    t = t.append_column(pa.field("parameters", ptype), pa.array(par, type=ptype))
    buf = io.BytesIO()
    pq.write_table(t, buf)
    data = buf.getvalue()
    ix = json.loads(json.dumps(index))
    for f in ix["files"]:  # (the checksum of the member in the index: SHA-512)
        if f["name"] == "spectra_metadata.parquet" and f.get("checksum"):
            f["checksum"] = hashlib.sha512(data).hexdigest()
    with zipfile.ZipFile(dst, "w", zipfile.ZIP_STORED) as zo:
        for i in zi.infolist():
            body = data if i.filename == "spectra_metadata.parquet" else (
                json.dumps(ix).encode() if i.filename == "mzpeak_index.json" else zi.read(i.filename))
            zo.writestr(zipfile.ZipInfo(i.filename, i.date_time), body)
# The CHANGELOG 1.23.0 example: 40 MS1 with Ion Injection Time, then MS2 with Charge State and Monoisotopic M/Z ahead of it.
write(dst_params, 40, lambda i, l: [up("Ion Injection Time (ms):", "12.5")] if l == 1
      else [up("Charge State:", "2"), up("Monoisotopic M/Z:", "500.25"), up("Ion Injection Time (ms):", "50")])
# Names first met after the first 64 spectra: 100 MS1 without parameters; the MS2 at 100 carries Early: (behind 3,000
# others, which make it slow to convert), every later MS2 Later: and then Early:. In file order Early: comes first.
write(dst_late, 100, lambda i, l: [] if l == 1
      else ([up("Filler %04d:" % k, "1") for k in range(3000)] + [up("Early:", "1")] if i == 100
            else [up("Later:", "2"), up("Early:", "3")]))
print("written", flush=True)
os._exit(0)  # no interpreter teardown (see the header)
PYEOF
)
  # Skipped only without python3 or pyarrow; any other failure to make the archives fails the test, so a renamed
  # column or a pyarrow change cannot drop these checks unnoticed.
  if ! command -v "$PYO" >/dev/null 2>&1; then
    echo "  note: no $PYO; the parameter-order checks are skipped"
  elif [ "$made" = "no pyarrow" ]; then
    echo "  note: $PYO has no pyarrow; the parameter-order checks are skipped"
  elif [ "$made" != written ]; then
    echo "  FAIL parameter-order archives not made ($PYO):"; printf '%s\n' "$made" | tail -5 | sed 's/^/    /'; fail=1
  else
    # The first exported spectrum's trailer parameters, in the order written ('' without an export).
    trailer() { [ -f "$1" ] || return 0
                tr -d '\r' < "$1" | awk '/<spectrum /{n++} n==1' | grep -o 'userParam name="\[Thermo Trailer Extra\][^"]*"' \
                  | sed 's/.*\]//; s/"$//' | tr '\n' '|'; }
    # The same of the first exported spectrum with Later:, Early: and Later: only.
    later() { [ -f "$1" ] || return 0
      tr -d '\r' < "$1" | awk '/<spectrum /{ if (b ~ /Later:/) exit; b = "" }
      /userParam name="\[Thermo Trailer Extra\](Early|Later):"/ { match($0, /\](Early|Later):/); b = b substr($0, RSTART + 1, RLENGTH - 1) "|" }
      END { if (b ~ /Later:/) print b }'; }
    # order <archive> <path> <threads> <run name> [FASTag args...]: runs it and prints its exit code. Each run starts in
    # an empty directory: a failed run keeps the files an earlier run left at its paths (1.16.6), so its order would
    # be read from an earlier run's export. A run that fails prints its output to stderr (in ctest's log) and keeps it
    # as <run name>.failed-<k>.log.
    order() {
      local arc="$1" p="$2" t="$3" d="$OUT/$4" rc k; shift 4
      rm -rf "$d"; mkdir -p "$d"
      ( cd "$d" && FASTAG_TIMING=1 FASTAG_MZPEAK_PATH=$p "$BIN" -in "$arc" -out t.tsv -out_spectra s.mzML -threads "$t" \
          "$@" > log 2>&1 )
      rc=$?
      if [ "$rc" != 0 ]; then
        k=1; while [ -e "$d.failed-$k.log" ]; do k=$((k + 1)); done
        cp "$d/log" "$d.failed-$k.log"
        { echo "    FASTAG_MZPEAK_PATH=$p FASTag -in $arc -out t.tsv -out_spectra s.mzML -threads $t $*: exit $rc ($d.failed-$k.log):"
          tr -d '\r' < "$d/log" | sed 's/^/      /'; } >&2
      fi
      echo "$rc"
    }
    ms2() { [ -f "$1" ] || return 0; tr -d '\r' < "$1" | sed -n 's/^\([0-9]*\) MS2 spectra, .*/\1/p'; }
    for a in "" "-acquisition_check off" "-acquisition_check off -uniform_tolerance"; do
      for pt in "random 16" "stream 4" "stream 16"; do
        set -- $pt
        for rep in 1 2; do
          # shellcheck disable=SC2086
          ck "parameter order, $1 -threads $2 [${a:-defaults}] run $rep: exits 0" "$(order "$OUT/params.mzpeak" $1 $2 po $a)" "0"
          ck "parameter order, $1 -threads $2 [${a:-defaults}] run $rep: file order" "$(trailer "$OUT/po/s.mzML")" \
             "Ion Injection Time (ms):|Charge State:|Monoisotopic M/Z:|"
          ck "parameter order, $1 -threads $2 [${a:-defaults}] run $rep: MS2 counted" "$(ms2 "$OUT/po/log")" "99"
        done
      done
    done
    for a in "" "-acquisition_check off -uniform_tolerance"; do
      for pt in "random 16" "stream 4" "stream 16"; do
        set -- $pt
        for rep in 1 2; do
          # shellcheck disable=SC2086
          ck "names met after 64 spectra, $1 -threads $2 [${a:-defaults}] run $rep: exits 0" \
             "$(order "$OUT/late.mzpeak" $1 $2 pl $a)" "0"
          ck "names met after 64 spectra, $1 -threads $2 [${a:-defaults}] run $rep: file order" "$(later "$OUT/pl/s.mzML")" \
             "Early:|Later:|"
          ck "names met after 64 spectra, $1 -threads $2 [${a:-defaults}] run $rep: MS2 counted" "$(ms2 "$OUT/pl/log")" "39"
        done
      done
    done
    # The read that meets the names: by index the open's (one open, as without -out_spectra .mzML); streamed, one more
    # open before the stream (the stream, its metadata pass and the export are the other three).
    for pt in "random 16 opens=1 peak_passes=1" "stream 4 opens=4 peak_passes=2"; do
      set -- $pt
      ck "parameter order, $1: exits 0" "$(order "$OUT/late.mzpeak" $1 $2 pc)" "0"
      ck "parameter order, $1: the archive's reads" "$(grep '^FASTAG_MZPEAK ' "$OUT/pc/log" | sed 's/^FASTAG_MZPEAK //')" "$3 $4"
    done
  fi
fi

# The export against the baseline (the pinned release, or one before the screen such as 1.22.0): the archive's
# members and the mzML. The mzML carries the run's completion time (minute resolution: two runs straddling a minute
# differ), the checksum over it, and FASTag's version (in the data processing's software), so those are masked,
# with the index offsets a version of another length moves (tools/baseline_canon.py masks the same). The archive's
# index names the writer (OpenMS) with a version that carries its build date, so that is masked too. The order of
# an exported spectrum's parameters follows the order in which the process first met their names (see the header).
PY=${FASTAG_PYTHON:-python3}
mzml_masked() { tr -d '\r' < "$1" | sed -E 's/completionTime="[^"]*"//; s/(name="completion time" value=")[^"]*"/\1"/; s/<fileChecksum>[^<]*</<fileChecksum></; s/(<software id="so_dp_[^"]*" version=")[^"]*"/\1"/; s/(<offset [^>]*>)[0-9]+</\1</; s/(<indexListOffset>)[0-9]+</\1</'; }
masked_same() {
  mzml_masked "$2" > "$OUT/side.a"; mzml_masked "$3" > "$OUT/side.b"
  if cmp -s "$OUT/side.a" "$OUT/side.b"; then echo "  ok   $1"
  else echo "  FAIL $1: $2 and $3 differ"; diff "$OUT/side.a" "$OUT/side.b" | head -10; fail=1; fi
}
if [ -z "${FASTAG_BASELINE_BIN:-}" ] || [ ! -x "${FASTAG_BASELINE_BIN:-}" ] || ! command -v "$PY" >/dev/null 2>&1; then
  if [ "${FASTAG_BASELINE_REQUIRED:-0}" = 1 ]; then
    echo "  FAIL FASTAG_BASELINE_REQUIRED=1 but no executable FASTAG_BASELINE_BIN or no $PY: the export is not compared"
    fail=1
  fi
else
  for a in orbi itms; do
    for side in new base; do
      b="$BIN"; [ $side = base ] && b="$FASTAG_BASELINE_BIN"
      mkdir -p "$OUT/x_$a.$side"
      ( cd "$OUT/x_$a.$side" && "$b" -in "$OUT/$a.mzpeak" -out t.tsv -out_spectra s.mzpeak -threads 4 > log 2>&1 \
          && "$b" -in "$OUT/$a.mzpeak" -out t1.tsv -out_spectra s.mzML -threads 1 > log1 2>&1 ) \
        || { echo "  FAIL $a: the $side export run failed"; fail=1; }
    done
    masked_same "$a: -out_spectra .mzML (-threads 1) == baseline (time, checksum, version masked)" \
      "$OUT/x_$a.new/s.mzML" "$OUT/x_$a.base/s.mzML"
    ck "$a: -out_spectra .mzpeak members == baseline (writer version masked)" "$("$PY" -I - "$OUT/x_$a.new/s.mzpeak" "$OUT/x_$a.base/s.mzpeak" <<'PYEOF'
import json, sys, zipfile
def members(p):  # name -> bytes; the index's software versions (OpenMS's, with its build date) masked
    z = zipfile.ZipFile(p)
    out = []
    for i in z.infolist():
        d = z.read(i.filename)
        if i.filename == "mzpeak_index.json":
            j = json.loads(d)
            for s in j.get("metadata", {}).get("software_list", []):
                s["version"] = ""
            d = json.dumps(j, sort_keys=True).encode()
        out.append((i.filename, d))
    return out
print("same" if members(sys.argv[1]) == members(sys.argv[2]) else "differ")
PYEOF
)" "same"
  done
fi

# Corrupt archives: exit 3, the archive named, nothing left behind.
corrupt() {  # corrupt <name> <archive> [stream|random|""] [threads, 4]: exit 3, no output, no temporary
  local name="$1" arc="$2" rc d="$OUT/$1"
  mkdir -p "$d"
  ( cd "$d" && FASTAG_MZPEAK_PATH="${3:-}" "$BIN" -in "$arc" -out t.tsv -qc_out q.tsv -out_spectra s.mzML \
      -threads "${4:-4}" > log 2>&1 ); rc=$?
  ck "$name: exit 3 (INPUT_FILE_CORRUPT)" "$rc" "3"
  ck "$name: the archive named" "$(grep -c "$(basename "$arc")" "$d/log" | sed 's/^[1-9][0-9]*$/yes/')" "yes"
  ck "$name: nothing left behind" "$(cd "$d" && ls -A | grep -v '^log$' | tr '\n' ' ')" ""
  if [ -n "${FASTAG_BASELINE_BIN:-}" ] && [ -x "$FASTAG_BASELINE_BIN" ]; then
    mkdir -p "$d.base"
    ( cd "$d.base" && "$FASTAG_BASELINE_BIN" -in "$arc" -out t.tsv -qc_out q.tsv -out_spectra s.mzML -threads 4 \
        > log 2>&1 ); local brc=$?
    ck "$name: the baseline exits the same" "$rc" "$brc"
    ck "$name: the baseline leaves nothing either" "$(cd "$d.base" && ls -A | grep -v '^log$' | tr '\n' ' ')" ""
  fi
}
SIZE=$(wc -c < "$OUT/orbi.mzpeak" | tr -d ' ')
head -c $((SIZE / 2)) "$OUT/orbi.mzpeak" > "$OUT/truncated.mzpeak"
corrupt truncated "$OUT/truncated.mzpeak" stream
corrupt r_truncated "$OUT/truncated.mzpeak" random
damage() {  # damage <archive> <copy>: the peak member is stored, not compressed: overwrite 4 KiB in its middle
  cp "$1" "$2"
  "$PY" -I - "$2" <<'PYEOF'
import sys, zipfile
path = sys.argv[1]
with zipfile.ZipFile(path) as z:
    info = z.getinfo("spectra_peaks.parquet")
assert info.compress_type == zipfile.ZIP_STORED, "spectra_peaks.parquet is compressed"
with open(path, "r+b") as f:
    f.seek(info.header_offset + 26)
    name_len = int.from_bytes(f.read(2), "little")
    extra_len = int.from_bytes(f.read(2), "little")
    start = info.header_offset + 30 + name_len + extra_len
    n = min(4096, info.file_size // 4)
    f.seek(start + info.file_size // 2 - n // 2)
    f.write(b"\xa5" * n)
PYEOF
  [ $? = 0 ] || { echo "  FAIL could not damage the peak member of $1"; fail=1; }
}
if command -v "$PY" >/dev/null 2>&1; then
  # Orbitrap: the probe passes (its screen keeps no candidate, so no peak pass), the tagging stream finds it.
  damage "$OUT/orbi.mzpeak" "$OUT/orbi_damaged.mzpeak"
  # Ion trap: the probe's candidate peak pass finds it, before any output is opened.
  damage "$OUT/itms.mzpeak" "$OUT/itms_damaged.mzpeak"
  # Both paths: by index, the probe reads the drawn candidates' peaks (ion trap) and the loop the rest.
  for pp in stream random; do
    pre=; [ $pp = random ] && pre=r_
    corrupt ${pre}orbi_damaged "$OUT/orbi_damaged.mzpeak" $pp
    ck "${pre}orbi_damaged: found by the tagging stream, after the probe" \
       "$(grep -c '^Tolerance by analyzer: .*The probe draw found 0 ion-trap MS2' "$OUT/${pre}orbi_damaged/log")" "1"
    corrupt ${pre}itms_damaged "$OUT/itms_damaged.mzpeak" $pp
    ck "${pre}itms_damaged: found by the probe's peak pass" \
       "$(grep -c '^Tolerance by analyzer: .*The probe draw found' "$OUT/${pre}itms_damaged/log")" "0"
  done
  # A chromatogram member that cannot be read (4 KiB that are not Parquet, listed in the index; OpenMS's writer stores
  # no chromatograms): the stream reads the chromatograms before any spectrum, and by index the open reads them
  # (1.23.2), so every path exits 3, the default at -threads 16 (by index) too.
  "$PY" -I - "$OUT/orbi.mzpeak" "$OUT/chrom_bad.mzpeak" <<'PYEOF'
import json, sys, zipfile
src, dst = sys.argv[1:3]
zi = zipfile.ZipFile(src)
index = json.loads(zi.read("mzpeak_index.json"))
index["files"].append({"name": "chromatograms_data.parquet", "entity_type": "chromatogram",
                       "data_kind": "data_arrays", "column_mapping": [], "parameters": []})
with zipfile.ZipFile(dst, "w", zipfile.ZIP_STORED) as zo:
    for i in zi.infolist():
        if i.filename != "mzpeak_index.json":
            zo.writestr(zipfile.ZipInfo(i.filename, i.date_time), zi.read(i.filename))
    zo.writestr(zipfile.ZipInfo("chromatograms_data.parquet"), b"\xa5" * 4096)
    zo.writestr(zipfile.ZipInfo("mzpeak_index.json"), json.dumps(index).encode())
PYEOF
  if [ $? != 0 ]; then
    echo "  FAIL could not add a chromatogram member to the Orbitrap archive"; fail=1
  else
    corrupt chrom_bad "$OUT/chrom_bad.mzpeak" stream
    corrupt d16_chrom_bad "$OUT/chrom_bad.mzpeak" "" 16
    [ "$RANDOM_OK" = 1 ] && corrupt r_chrom_bad "$OUT/chrom_bad.mzpeak" random
    cs="chrom_bad d16_chrom_bad"; [ "$RANDOM_OK" = 1 ] && cs="$cs r_chrom_bad"
    for c in $cs; do
      ck "$c: error reading mzPeak chromatograms" "$(grep -c 'error reading mzPeak chromatograms:' "$OUT/$c/log")" "1"
    done
  fi
  # Damage outside a -subsample mask. A copy of the Orbitrap archive with one Parquet row group per spectrum, the m/z
  # of its last spectrum damaged (with pyarrow; skipped without it). Streamed, every spectrum's peaks are decoded, so
  # the run exits 3 under -subsample too; by index only the sampled spectra's are, and the damage goes unnoticed. So
  # without FASTAG_MZPEAK_PATH a -subsample run streams at -threads 16 (1.23.2): exit 3, the stream's wording.
  rg=$("$PY" -I - "$OUT/orbi.mzpeak" "$OUT/rg_damaged.mzpeak" <<'PYEOF' 2>&1
import hashlib, io, json, os, sys, zipfile
try:
    import pyarrow.compute as pc, pyarrow.parquet as pq
except ImportError:
    print("no pyarrow"); sys.exit(0)
src, dst = sys.argv[1:3]
zi = zipfile.ZipFile(src)
index = json.loads(zi.read("mzpeak_index.json"))
pf = pq.ParquetFile(io.BytesIO(zi.read("spectra_peaks.parquet")))
kv = {k: v for k, v in (pf.metadata.metadata or {}).items() if k != b"ARROW:schema"}  # (OpenMS's array index)
t = pf.read().replace_schema_metadata(kv)
si = pc.struct_field(t.column("point"), [0])
ids = sorted(set(si.to_pylist()))
buf = io.BytesIO()
w = pq.ParquetWriter(buf, t.schema, compression="zstd")
for s in ids:
    w.write_table(t.filter(pc.equal(si, s)))
w.close()
data = bytearray(buf.getvalue())
col = pq.ParquetFile(io.BytesIO(bytes(data))).metadata.row_group(len(ids) - 1).column(1)  # the last spectrum's m/z
off, n = col.data_page_offset, col.total_compressed_size
data[off + min(40, n // 2):off + n] = b"\xa5" * (n - min(40, n // 2))
data = bytes(data)
for f in index["files"]:
    if f["name"] == "spectra_peaks.parquet" and f.get("checksum"):
        f["checksum"] = hashlib.sha512(data).hexdigest()
with zipfile.ZipFile(dst, "w", zipfile.ZIP_STORED) as zo:
    for i in zi.infolist():
        body = data if i.filename == "spectra_peaks.parquet" else (
            json.dumps(index).encode() if i.filename == "mzpeak_index.json" else zi.read(i.filename))
        zo.writestr(zipfile.ZipInfo(i.filename, i.date_time), body)
print("written", flush=True)
os._exit(0)  # no interpreter teardown (see the header)
PYEOF
)
  if [ "$rg" = "no pyarrow" ]; then
    echo "  note: $PY has no pyarrow; the -subsample damage checks are skipped"
  elif [ "$rg" != written ]; then
    echo "  FAIL damaged row-group archive not made ($PY):"; printf '%s\n' "$rg" | tail -5 | sed 's/^/    /'; fail=1
  else
    sub_damaged() {  # sub_damaged <name> [stream|random]: -subsample 10 at -threads 16; prints the exit code
      local d="$OUT/$1"; mkdir -p "$d"
      ( cd "$d" && FASTAG_MZPEAK_PATH="${2:-}" "$BIN" -in "$OUT/rg_damaged.mzpeak" -out t.tsv -threads 16 \
          -subsample 10 > log 2>&1 ); echo $?
    }
    ck "-subsample, damage outside the mask, stream: exit 3" "$(sub_damaged sub_dmg_s stream)" "3"
    ck "-subsample, damage outside the mask, default at -threads 16: exit 3" "$(sub_damaged sub_dmg_d)" "3"
    ck "-subsample, damage outside the mask, default at -threads 16: the stream's wording" \
       "$(grep -c 'error reading mzPeak spectra:' "$OUT/sub_dmg_d/log")" "1"
    ck "-subsample, damage outside the mask, default at -threads 16: nothing left behind" \
       "$(cd "$OUT/sub_dmg_d" && ls -A | grep -v '^log$' | tr '\n' ' ')" ""
    if [ "$RANDOM_OK" = 1 ]; then
      # By index the damaged spectrum need not be read (what the default would do without the -subsample rule): exit 0
      # on macOS, 3 on Linux CI (2026-12-15). Either is accepted; only the stream's exit 3 is promised.
      rc_r=$(sub_damaged sub_dmg_r random)
      case "$rc_r" in
        0|3) echo "  ok   -subsample, damage outside the mask, by index: exit $rc_r (0: not read, 3: read)" ;;
        *) echo "  FAIL -subsample, damage outside the mask, by index: exit $rc_r, want 0 or 3"; fail=1 ;;
      esac
    fi
  fi
else
  echo "  note: no $PY; the damaged peak member cases are skipped"
fi

[ "$fail" -eq 0 ] || { echo "mzpeak_passes_test: FAILED (logs in $OUT)"; exit 1; }
echo "mzpeak_passes_test: all checks passed"
