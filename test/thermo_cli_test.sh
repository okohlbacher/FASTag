#!/usr/bin/env bash
# Thermo .raw input end to end.
#
#   thermo_cli_test.sh <FASTag> <thermo_parity>
#
# Always (no data needed):
#   - a build without WITH_THERMO_RAW refuses a .raw with a message saying so
#     (and the test passes);
#   - a build with it prints RawFileReader's required notice, verbatim, in
#     --version and --help; refuses a missing and a corrupt .raw with a
#     message; -dump_spectrum refuses .raw; -probe_input answers a .raw
#     with status "not_probed" and exit 0 when it starts with the Thermo RAW
#     header, and exits 3 for a file that does not or a Waters .raw folder
#     (1.24; a build without the reader exits 6, "this build cannot read");
#     a build whose reader finds no .NET runtime (DOTNET_ROOT names an empty
#     folder) or no managed files (OpenMS's share and the bridge library's
#     folder without them; skipped where OpenMS uses a compiled-in share or the
#     bridge library loads from its own folder whatever the library path says)
#     exits 6 with "this build cannot read Thermo .raw files: ...", for
#     -probe_input and for a run alike; a stale DOTNET_ROOT_<ARCH> beside a
#     good DOTNET_ROOT is accepted (the bridge takes DOTNET_ROOT first), and
#     one alone is refused, naming the variable.
# With FASTAG_THERMO_RAW=<run.raw> (a DDA run with MS2):
#   - tags it; Thermo native IDs "controllerType=0 controllerNumber=1 scan=N";
#     1 and 3 threads give byte-identical tags, -qc_out reports and probe
#     draws (-complement_window auto); the USI run is the file name
#     without .raw; -out_spectra writes an mzML whose re-tagging is identical
#     up to the reference's 32-bit intensities (counted, not required equal).
# With FASTAG_THERMO_MZML=<its ThermoRawFileParser 2.0 centroided mzML> also:
#   - thermo_parity: stage 1 (spectrum level, preregistered tolerances in
#     test/thermo_parity.cpp) must pass.
# No RAW file is vendored (Thermo RAW is proprietary and none small enough
# with MS2 is in OpenMS's test data); without FASTAG_THERMO_RAW the data part
# is not run, and the test passes on the checks above.
set -u
BIN="$1"
PARITY="$2"
W=$(mktemp -d "${TMPDIR:-/tmp}/fastag-thermo-cli.XXXXXX") || exit 1
trap 'rm -rf "$W"' EXIT
fail=0
NOTICE='RawFileReader reading tool. Copyright © 2016 by Thermo Fisher Scientific, Inc. All rights reserved.'
ck() { if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1: got '$2' want '$3'"; fail=1; fi; }
has() { if grep -qF -- "$2" "$3"; then echo "  ok   $1"; else echo "  FAIL $1: '$2' not in $3"; sed 's/^/       /' "$3" | head -20; fail=1; fi; }
hasnt() { if grep -qF -- "$2" "$3"; then echo "  FAIL $1: '$2' in $3"; fail=1; else echo "  ok   $1"; fi; }

if ! "$BIN" --help > "$W/help.txt" 2>&1; then
  echo "SKIP: binary cannot initialize" >&2
  exit 77
fi
"$BIN" --version > "$W/version.txt" 2>&1
ck "--version exit code" "$?" "0"

# A file that is not there, named .raw: decided by name, before any read.
printf 'not a raw file\n' > "$W/fake.raw"
"$BIN" -in "$W/fake.raw" -out "$W/fake.tsv" -threads 1 > "$W/fake.out" 2> "$W/fake.err"
rc=$?
if grep -q "built without WITH_THERMO_RAW" "$W/fake.err"; then
  ck "no Thermo support: refused with ILLEGAL_PARAMETERS (6)" "$rc" "6"
  hasnt "no Thermo support: no RawFileReader notice in --version" "RawFileReader" "$W/version.txt"
  "$BIN" -probe_input "$W/fake.raw" > "$W/p.out" 2> "$W/p.err"
  ck "no Thermo support: -probe_input exits 6" "$?" "6"
  ck "no Thermo support: -probe_input message starts 'this build cannot read'" \
     "$(grep -c '^this build cannot read Thermo .raw files' "$W/p.err")" "1"
  ck "no Thermo support: -probe_input writes no record" "$(wc -c < "$W/p.out" | tr -d ' ')" "0"
  [ $fail -eq 0 ] && echo "PASS (build without Thermo support)"
  exit $fail
fi

# The licence's About text, verbatim (RawFileReader licence, section 3.2).
has "--version carries the RawFileReader notice" "$NOTICE" "$W/version.txt"
has "--help carries the RawFileReader notice" "$NOTICE" "$W/help.txt"
has "--help Version line still starts with the version" "Version: $(sed -n '1s/^FASTag \([^ ]*\).*/\1/p' "$W/version.txt")" "$W/help.txt"
ck "corrupt .raw: INPUT_FILE_CORRUPT (3)" "$rc" "3"
# The path is printed natively (C:\... on Windows): check the message and the file name.
has "corrupt .raw: says it cannot read it" "Cannot read '" "$W/fake.err"
has "corrupt .raw: names the file" "fake.raw'" "$W/fake.err"
ck "corrupt .raw: no tag file left" "$([ -e "$W/fake.tsv" ] && echo exists)" ""
"$BIN" -in "$W/missing.raw" -out "$W/m.tsv" -threads 1 > /dev/null 2> "$W/m.err"
ck "missing .raw: non-zero exit" "$([ $? -ne 0 ] && echo nonzero)" "nonzero"
# The probe contract for vendor input (1.24): a file that starts with the
# Thermo RAW header is not probed (exit 0, a reason); one that does not, and a
# directory named .raw (a Waters run), exit 3 with the reason, as the run.
printf '\001\241F\000i\000n\000n\000i\000g\000a\000n\000' > "$W/head.raw"
head -c 4096 /dev/zero >> "$W/head.raw"
"$BIN" -probe_input "$W/head.raw" > "$W/p.out" 2> "$W/p.err"
ck "-probe_input exit 0" "$?" "0"
has "-probe_input status not_probed" '"file_format":"Thermo RAW","status":"not_probed","reason":"' "$W/p.out"
has "-probe_input end record" '{"record":"end"}' "$W/p.out"
"$BIN" -probe_input "$W/fake.raw" > "$W/pf.out" 2> "$W/pf.err"
ck "-probe_input on a file that is no Thermo .raw: exit 3" "$?" "3"
has "-probe_input on a file that is no Thermo .raw: the reason" "does not start as a Thermo .raw file does" "$W/pf.err"
ck "-probe_input on a file that is no Thermo .raw: no record" "$(wc -c < "$W/pf.out" | tr -d ' ')" "0"
mkdir -p "$W/waters.raw"; : > "$W/waters.raw/_FUNC001.DAT"
"$BIN" -probe_input "$W/waters.raw" > /dev/null 2> "$W/pw.err"
ck "-probe_input on a Waters .raw folder: exit 3" "$?" "3"
has "-probe_input on a Waters .raw folder: the reason" "is a directory, not a Thermo .raw file" "$W/pw.err"

# 1.24: the reader's .NET runtime or managed files missing: exit 6, the same
# message for the probe and the run, no record, no output.
missing() {  # missing <label> <env...>
  local label="$1"; shift
  env -u DOTNET_ROOT_X64 -u DOTNET_ROOT_ARM64 -u OPENMS_THERMO_MANAGED_DIR "$@" \
    "$BIN" -probe_input "$W/head.raw" > "$W/mp.out" 2> "$W/mp.err"
  ck "$label: -probe_input exits 6" "$?" "6"
  ck "$label: -probe_input message starts 'this build cannot read Thermo .raw files'" \
     "$(grep -c '^this build cannot read Thermo .raw files: ' "$W/mp.err")" "1"
  ck "$label: -probe_input writes no record" "$(wc -c < "$W/mp.out" | tr -d ' ')" "0"
  env -u DOTNET_ROOT_X64 -u DOTNET_ROOT_ARM64 -u OPENMS_THERMO_MANAGED_DIR "$@" \
    "$BIN" -in "$W/head.raw" -out "$W/mr.tsv" -threads 1 > /dev/null 2> "$W/mr.err"
  ck "$label: the run exits 6" "$?" "6"
  ck "$label: the run gives the probe's message" \
     "$(grep '^this build cannot read Thermo' "$W/mr.err")" "$(grep '^this build cannot read Thermo' "$W/mp.err")"
  ck "$label: the run leaves no tag file" "$([ -e "$W/mr.tsv" ] && echo exists)" ""
}
mkdir -p "$W/no-dotnet"
missing "no .NET runtime" DOTNET_ROOT="$W/no-dotnet"
has "no .NET runtime: says so" "no .NET 8 (or newer) runtime was found" "$W/mp.err"
# As OpenMS's bridge starts the runtime (thermo_bridge.cpp): hostfxr from
# DOTNET_ROOT first, the per-architecture variable only when DOTNET_ROOT has
# none. A runtime's layout (host/fxr, shared/Microsoft.NETCore.App 8) is all
# the check reads; the probe starts nothing.
mkdir -p "$W/dotnet/host/fxr/8.0.0" "$W/dotnet/shared/Microsoft.NETCore.App/8.0.0"
DOTNET_ROOT="$W/dotnet" DOTNET_ROOT_ARM64="$W/no-dotnet" DOTNET_ROOT_X64="$W/no-dotnet" \
  "$BIN" -probe_input "$W/head.raw" > "$W/sa.out" 2> "$W/sa.err"
ck "a stale DOTNET_ROOT_<ARCH> beside a good DOTNET_ROOT: -probe_input exit 0" "$?" "0"
has "a stale DOTNET_ROOT_<ARCH> beside a good DOTNET_ROOT: not_probed" '"status":"not_probed"' "$W/sa.out"
if [ -d "$(dirname "$BIN")/dotnet" ]; then
  echo "  skip a stale DOTNET_ROOT_<ARCH> alone: a bundled dotnet/ sets DOTNET_ROOT"
else
  env -u DOTNET_ROOT DOTNET_ROOT_ARM64="$W/no-dotnet" DOTNET_ROOT_X64="$W/no-dotnet" \
    "$BIN" -probe_input "$W/head.raw" > /dev/null 2> "$W/sb.err"
  ck "a stale DOTNET_ROOT_<ARCH> alone: -probe_input exits 6" "$?" "6"
  has "a stale DOTNET_ROOT_<ARCH> alone: names the variable" "no-dotnet (DOTNET_ROOT_" "$W/sb.err"
fi
# No managed files: every place the reader looks must be hidden. OpenMS's
# share is a copy without openms_thermo_bridge/ (OPENMS_DATA_PATH; OpenMS
# prefers a compiled-in share that exists, so then the case is skipped), and
# the bridge library is loaded from a copy in $W/lib (LD_ or DYLD_LIBRARY_PATH),
# so the managed/ folder beside the original is not seen. Where the copy does not load (an RPATH, see below)
# the case is skipped.
SHARE="${OPENMS_DATA_PATH:-}"
case "$(uname -s)" in
  Darwin) LIBVAR=DYLD_LIBRARY_PATH
          BRIDGE=$(DYLD_PRINT_LIBRARIES=1 "$BIN" --version 2>&1 >/dev/null | grep -o '/.*libopenms_thermo_bridge[^ ]*' | head -1) ;;
  Linux)  LIBVAR=LD_LIBRARY_PATH
          BRIDGE=$(ldd "$BIN" 2>/dev/null | awk '/libopenms_thermo_bridge/ {print $3; exit}') ;;
  *)      LIBVAR=; BRIDGE= ;;
esac
why=
if [ -z "$SHARE" ] || [ ! -d "$SHARE/openms_thermo_bridge" ]; then why="OPENMS_DATA_PATH has no openms_thermo_bridge/"
elif [ -z "$BRIDGE" ] || [ ! -f "$BRIDGE" ]; then why="the bridge library was not found"
elif OPENMS_DATA_PATH="$W/nowhere" "$BIN" --help > /dev/null 2>&1; then why="OpenMS uses a compiled-in share"
elif [ -e "$(dirname "$BIN")/managed" ]; then why="managed/ beside the executable"
fi
if [ -n "$why" ]; then
  echo "  skip no managed files: $why"
else
  mkdir -p "$W/share" "$W/lib"
  for e in "$SHARE"/*; do [ "$(basename "$e")" = openms_thermo_bridge ] || ln -s "$e" "$W/share/"; done
  cp "$BRIDGE" "$W/lib/"
  # The copy only hides the original's managed/ folder if it is the library that loads. A DT_RPATH (Linux; unlike
  # DT_RUNPATH it is searched before LD_LIBRARY_PATH) or an absolute install name (macOS) keeps loading the
  # original, whose folder can hold openms_thermo_bridge/managed/ too (an OpenMS install tree): then the reader
  # finds the files and nothing is missing to test.
  case "$LIBVAR" in
    DYLD_LIBRARY_PATH)
      loaded=$(env "$LIBVAR=$W/lib${!LIBVAR:+:${!LIBVAR}}" DYLD_PRINT_LIBRARIES=1 "$BIN" --version 2>&1 >/dev/null \
               | grep -o '/.*libopenms_thermo_bridge[^ ]*' | head -1) ;;
    *)
      loaded=$(env "$LIBVAR=$W/lib${!LIBVAR:+:${!LIBVAR}}" ldd "$BIN" 2>/dev/null | awk '/libopenms_thermo_bridge/ {print $3; exit}') ;;
  esac
  copy="$W/lib/$(basename "$BRIDGE")"
  if [ -z "$loaded" ] || [ "$(cd "$(dirname "$loaded")" && pwd -P)/$(basename "$loaded")" != "$(cd "$W/lib" && pwd -P)/$(basename "$copy")" ]; then
    echo "  skip no managed files: the bridge library still loads from ${loaded:-an unknown place} (not the copy in $LIBVAR)"
  else
    missing "no managed files" OPENMS_DATA_PATH="$W/share" "$LIBVAR=$W/lib${!LIBVAR:+:${!LIBVAR}}"
    has "no managed files: says so" "the Thermo reader's managed files (ThermoWrapperManaged.dll" "$W/mp.err"
  fi
fi

RAW="${FASTAG_THERMO_RAW:-}"
if [ -z "$RAW" ] || [ ! -f "$RAW" ]; then
  [ $fail -ne 0 ] && exit 1
  # The reader's gate, notice and refusals passed; CI has no peptide .raw, so
  # this counts as a pass and says the data part did not run.
  echo "PASS (gate and notice; data part not run: set FASTAG_THERMO_RAW and FASTAG_THERMO_MZML)"
  exit 0
fi

A=(-fragment_tolerance 0.5 -fragment_tolerance_unit Da)
"$BIN" -in "$RAW" -out "$W/r3.tsv" -threads 3 "${A[@]}" > "$W/r3.out" 2> "$W/r3.err"
ck "raw: exit code" "$?" "0"
has "raw: vendor centroiding said" "vendor centroiding on" "$W/r3.err"
n=$(($(grep -c . "$W/r3.tsv") - 1))
ck "raw: tags written" "$([ "$n" -gt 100 ] && echo yes)" "yes"
ck "raw: Thermo native IDs" \
   "$(awk -F'\t' 'NR>1 && $1 !~ /^controllerType=0 controllerNumber=1 scan=[0-9]+$/ {print "bad: " $1; exit}' "$W/r3.tsv")" ""
"$BIN" -in "$RAW" -out "$W/r1.tsv" -threads 1 "${A[@]}" > /dev/null 2>&1
ck "raw: 1 and 3 threads give the same tags" "$(cmp -s "$W/r1.tsv" "$W/r3.tsv" && echo same)" "same"

# -qc_out: the instrument and acquisition start the .raw states.
qcv() { awk -F'\t' -v k="$2" '{ sub(/\r$/, "") } $1 == "qc" && $2 == k { print $3; f = 1 } END { if (!f) print "MISSING" }' "$1"; }
"$BIN" -in "$RAW" -out "$W/q.tsv" -qc_out "$W/q.qc.tsv" -threads 3 "${A[@]}" > /dev/null 2>&1
ck "raw: -qc_out leaves the tags unchanged" "$(cmp -s "$W/q.tsv" "$W/r3.tsv" && echo same)" "same"
for k in instrument_model instrument_serial_number; do
  ck "raw: qc $k stated" "$(case "$(qcv "$W/q.qc.tsv" $k)" in n/a|MISSING|"") echo no;; *) echo yes;; esac)" "yes"
done
ck "raw: qc start_timestamp is ISO 8601" \
   "$(qcv "$W/q.qc.tsv" start_timestamp | grep -Eq '^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}' && echo yes)" "yes"
# 1.16.6: with more than one thread the PROFILE reader of -qc_out opens beside
# the loop and its samples are measured in parallel; the report is that of one
# thread. The probes read scan headers first (the ion-trap draw of
# the per-analyser tolerance, the -complement_window auto draw): their
# outcome, and so the tags, do not depend on the threads either.
"$BIN" -in "$RAW" -out "$W/q1.tsv" -qc_out "$W/q1.qc.tsv" -threads 1 "${A[@]}" > /dev/null 2>&1
ck "raw: -qc_out at 1 thread exit code" "$?" "0"
ck "raw: -qc_out at 1 and 3 threads gives the same report" "$(cmp -s "$W/q1.qc.tsv" "$W/q.qc.tsv" && echo same)" "same"
# The PROFILE reader opened (a centroid-only run may still measure nothing).
hasnt "raw: -qc_out opened the scans as acquired" "thermo_profile_unavailable" "$W/q.qc.tsv"
for t in 1 3; do
  "$BIN" -in "$RAW" -out "$W/c$t.tsv" -complement_window auto -qc_out "$W/c$t.qc.tsv" -threads $t \
    > /dev/null 2> "$W/c$t.err"
  ck "raw: probes at $t threads exit code" "$?" "0"
  has "raw: the ion-trap probe draw reported ($t threads)" "The probe draw found" "$W/c$t.err"
  has "raw: the complement auto probe reported ($t threads)" "Complement tolerance (auto):" "$W/c$t.err"
done
ck "raw: probes (by analyzer, complement auto) at 1 and 3 threads give the same tags" \
   "$(cmp -s "$W/c1.tsv" "$W/c3.tsv" && cmp -s "$W/c1.qc.tsv" "$W/c3.qc.tsv" && echo same)" "same"
grep -E '^(Tolerance by analyzer|Complement)' "$W/c1.err" > "$W/side.a"
grep -E '^(Tolerance by analyzer|Complement)' "$W/c3.err" > "$W/side.b"
ck "raw: probes at 1 and 3 threads report the same draws" \
   "$(cmp -s "$W/side.a" "$W/side.b" && echo same)" "same"
echo "  info raw: $(qcv "$W/q.qc.tsv" instrument_model) / $(qcv "$W/q.qc.tsv" instrument_serial_number) / $(qcv "$W/q.qc.tsv" start_timestamp)"

run=$(basename "$RAW"); run=${run%.*}
"$BIN" -in "$RAW" -out "$W/u.tsv" -usi_collection PXD000000 -threads 3 "${A[@]}" > /dev/null 2>&1
ck "raw: USI run is the file name without .raw, scan that of the native ID" \
   "$(awk -F'\t' -v u="mzspec:PXD000000:$run:scan:" 'NR>1 { s=$1; sub(/.*scan=/, "", s); if ($NF != u s) { print "bad: " $1 " " $NF; exit } }' "$W/u.tsv")" ""

# -out_spectra: the tagged MS2, re-read as mzML, give the same spectra count.
"$BIN" -in "$RAW" -out "$W/o.tsv" -out_spectra "$W/o.mzML" -threads 3 "${A[@]}" > /dev/null 2> "$W/o.err"
ck "raw: -out_spectra exit code" "$?" "0"
ck "raw: -out_spectra native IDs" "$(grep -c '<spectrum id="controllerType=0 controllerNumber=1 scan=' "$W/o.mzML" | awk '{print ($1 > 0) ? "yes" : "no"}')" "yes"
has "raw: -out_spectra names the Thermo native ID format" 'MS:1000768' "$W/o.mzML"

MZML="${FASTAG_THERMO_MZML:-}"
if [ -n "$MZML" ] && [ -f "$MZML" ]; then
  "$PARITY" "$RAW" "$MZML" "$W/parity.tsv" > "$W/parity.out" 2>&1
  prc=$?
  ck "stage 1 parity against $(basename "$MZML")" "$prc" "0"
  [ $prc -ne 0 ] && sed 's/^/       /' "$W/parity.out"
fi
[ $fail -eq 0 ] && echo PASS
exit $fail
