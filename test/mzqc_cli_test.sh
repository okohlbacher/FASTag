#!/usr/bin/env bash
# -qc_out <name>.mzQC (the run QC as mzQC 1.0.0, src/MzQC.h) against the real binary:
#   (a) every spectrum fixture (test/fixtures: mzML, MGF, the Bruker .d; with
#       CI's ci-data also the Thermo .raw and the mzPeak archive): a run with
#       -qc_out x.mzQC and one with -qc_out x.qc.tsv write the same tag table,
#       and only the QC file differs between their folders (no temporary file)
#   (b) the mzQC file is JSON with the version, a creationDate (SOURCE_DATE_EPOCH
#       honoured) and one runQuality
#   (c) the same bytes with -threads 1 and -threads 4 (SOURCE_DATE_EPOCH fixed)
#   (d) the name is matched in any case (.MZQC); .mzqc.tsv stays a TSV
#   (e) atomic: a run whose commit fails (FASTAG_TEST_FAIL_RENAME on -out)
#       keeps no mzQC file and leaves an earlier one untouched
#   (f) a subsampled run: no spectrum counts, the description says why
#   (g) pymzqc (pinned, test/mzqc-validator-requirements.txt, through uv):
#       every file passes the v1.0.0 schema and the semantic check, and every
#       value read back equals the TSV's (test/mzqc_check.py); a tampered
#       copy (term name, count, fraction, representation) fails it
# Exits 77 (ctest SKIP) when the binary cannot start, or after (a)-(f) passed
# when uv is not there (FASTAG_UV names it) or cannot install the validator.
set -u
export LC_ALL=C LANG=C
BIN="$1"
FIX="$2"      # test/fixtures
CHECK="$3"    # test/mzqc_check.py
REQS="$4"     # test/mzqc-validator-requirements.txt
HELPER="$5"   # run_qc_test (writes the synthetic run with MS1 and MS2)
EXTRA="${6:-}"  # ci-data (CI only): thermo-smoke.raw, small.mzpeak

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-mzqc.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
# A path as the native Python reading the manifest sees it: Git Bash on Windows
# spells /tmp/x for C:/Users/.../Temp/x, which only MSYS programs resolve.
wp() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
leftovers() { ls -A "$1" | grep -E '^\..*\.fastag-(tmp|bak)-|^\.fastag-tmp-' ; }
export SOURCE_DATE_EPOCH=1764547200  # 2025-12-01T00:00:00Z
DATE=2025-12-01T00:00:00Z
# -acquisition_check warn: the DIA fixtures are tagged too (refused at the default).
TOL=(-fragment_tolerance 0.3 -fragment_tolerance_unit Da -threads 2 -acquisition_check warn)

INPUTS=()
for f in "$FIX"/*.mzML "$FIX"/*.mgf "$FIX"/bruker/*.d; do [ -e "$f" ] && INPUTS+=("$f"); done
if [ -n "$EXTRA" ]; then
  for f in "$EXTRA"/thermo-smoke.raw "$EXTRA"/small.mzpeak; do [ -e "$f" ] && INPUTS+=("$f"); done
fi
[ "${#INPUTS[@]}" -ge 20 ] || fail "only ${#INPUTS[@]} spectrum fixtures found in $FIX"

: > "$TMP/manifest.tsv"
n_runs=0 n_refused=0
for in in "${INPUTS[@]}"; do
  b=$(basename "$in"); d="$TMP/runs/$b"
  mkdir -p "$d/tsv" "$d/mzqc"
  ( cd "$d/tsv" && "$BIN" -in "$in" -out t.tsv "${TOL[@]}" -qc_out run.qc.tsv > ../tsv.log 2>&1 ); rt=$?
  ( cd "$d/mzqc" && "$BIN" -in "$in" -out t.tsv "${TOL[@]}" -qc_out run.mzQC > ../mzqc.log 2>&1 ); rm=$?
  # ---- (a) the same run either way ----
  [ "$rt" = "$rm" ] || { cat "$d/tsv.log" "$d/mzqc.log" >&2; fail "(a) $b: exit $rt with a TSV name, $rm with .mzQC"; }
  if [ "$rt" != 0 ]; then
    # A fixture this build cannot read (a vendor format without its reader) fails both ways alike.
    [ -z "$(ls -A "$d/mzqc")" ] || fail "(a) $b: a failed run left $(ls -A "$d/mzqc" | tr '\n' ' ')"
    echo "  $b: refused by this build (exit $rt) with either name, nothing written"
    n_refused=$((n_refused + 1))
    continue
  fi
  cmp -s "$d/tsv/t.tsv" "$d/mzqc/t.tsv" || fail "(a) $b: the tag table differs with -qc_out .mzQC"
  [ "$(ls -A "$d/tsv")" = "run.qc.tsv
t.tsv" ] || fail "(a) $b: the TSV run wrote $(ls -A "$d/tsv" | tr '\n' ' ')"
  [ "$(ls -A "$d/mzqc")" = "run.mzQC
t.tsv" ] || fail "(a) $b: the mzQC run wrote $(ls -A "$d/mzqc" | tr '\n' ' ')"
  [ -z "$(leftovers "$d/mzqc")" ] || fail "(a) $b: temporary files left"
  # ---- (b) shape ----
  head -c 1 "$d/mzqc/run.mzQC" | grep -q '{' || fail "(b) $b: run.mzQC is not JSON"
  grep -q '"version": "1.0.0"' "$d/mzqc/run.mzQC" || fail "(b) $b: no version 1.0.0"
  grep -q "\"creationDate\": \"$DATE\"" "$d/mzqc/run.mzQC" || fail "(b) $b: creationDate is not SOURCE_DATE_EPOCH's"
  [ "$(grep -c '"metadata": {' "$d/mzqc/run.mzQC")" = 1 ] || fail "(b) $b: not one runQuality"
  grep -Eq '"accession": "(QC|FASTAG):' "$d/mzqc/run.mzQC" && fail "(b) $b: a QC: or custom accession"
  # The Thermo trailer states every scan's injection time (CI's .raw, 32 MS1 and no MS2): the table and the
  # MS1 distribution must be there.
  if [ "$b" = thermo-smoke.raw ]; then
    for acc in MS:4000105 MS:4000131; do
      grep -q "\"$acc\"" "$d/mzqc/run.mzQC" || fail "(b) $b: no $acc (injection time from the Thermo trailer)"
    done
  fi
  printf '%s\t%s\t%s\n' "$(wp "$d/mzqc/run.mzQC")" "$(wp "$d/tsv/run.qc.tsv")" "$(wp "$in")" >> "$TMP/manifest.tsv"
  n_runs=$((n_runs + 1))
done
[ "$n_runs" -ge 20 ] || fail "(a) only $n_runs fixtures written"
echo "mzqc_cli_test: $n_runs inputs written as mzQC and TSV ($n_refused refused by this build)"

ECOLI="$FIX/Ecoli_MS2_small.mzML"
# ---- (c) threads ----
for t in 1 4; do
  mkdir -p "$TMP/t$t"
  ( cd "$TMP/t$t" && "$BIN" -in "$ECOLI" -out t.tsv -fragment_tolerance 0.3 -fragment_tolerance_unit Da \
      -threads $t -qc_out run.mzQC > log 2>&1 ) || fail "(c) -threads $t"
done
cmp -s "$TMP/t1/run.mzQC" "$TMP/t4/run.mzQC" || fail "(c) the mzQC file differs between 1 and 4 threads"
cmp -s "$TMP/t1/run.mzQC" "$TMP/runs/Ecoli_MS2_small.mzML/mzqc/run.mzQC" || fail "(c) the mzQC file differs between 1 and 2 threads"

# ---- (d) the name ----
mkdir -p "$TMP/case"
( cd "$TMP/case" && "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" -qc_out RUN.MZQC > log 2>&1 ) || fail "(d) .MZQC refused"
cmp -s "$TMP/case/RUN.MZQC" "$TMP/t1/run.mzQC" || fail "(d) .MZQC is not the mzQC file"
( cd "$TMP/case" && "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" -qc_out run.mzqc.tsv > log2 2>&1 ) || fail "(d) .mzqc.tsv refused"
cmp -s "$TMP/case/run.mzqc.tsv" "$TMP/runs/Ecoli_MS2_small.mzML/tsv/run.qc.tsv" || fail "(d) .mzqc.tsv is not the TSV"

# ---- (e) atomic ----
R="$TMP/atomic"; mkdir -p "$R"
printf 'earlier\n' > "$R/run.mzQC"
( cd "$R" && FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_RENAME=t.tsv "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" \
    -qc_out run.mzQC > log 2>&1 ); rc=$?
[ "$rc" = 5 ] || { cat "$R/log" >&2; fail "(e) a failed commit exited $rc, not 5"; }
[ "$(cat "$R/run.mzQC")" = earlier ] || fail "(e) a failed run changed the earlier mzQC file"
[ -z "$(leftovers "$R")" ] || fail "(e) temporary files left: $(leftovers "$R")"
rm "$R/run.mzQC"
( cd "$R" && FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_RENAME=t.tsv "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" \
    -qc_out run.mzQC > log 2>&1 ); rc=$?
[ "$rc" = 5 ] && [ ! -e "$R/run.mzQC" ] || fail "(e) a failed commit kept a new mzQC file (exit $rc)"

# ---- (f) subsampled ----
S="$TMP/sub"; mkdir -p "$S"
( cd "$S" && "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" -subsample_fraction 0.5 -subsample_seed 7 -qc_out run.mzQC > log 2>&1 \
  && "$BIN" -in "$ECOLI" -out t2.tsv "${TOL[@]}" -subsample_fraction 0.5 -subsample_seed 7 -qc_out run.qc.tsv > log2 2>&1 ) \
  || fail "(f) subsampled run"
grep -Eq '"MS:40000(59|60)"' "$S/run.mzQC" && fail "(f) spectrum counts written for a subsampled run"
grep -q 'was subsampled' "$S/run.mzQC" || fail "(f) the description does not say the run was subsampled"
printf '%s\t%s\t%s\n' "$(wp "$S/run.mzQC")" "$(wp "$S/run.qc.tsv")" "$(wp "$ECOLI")" >> "$TMP/manifest.tsv"
echo "mzqc_cli_test: (a)-(f) passed"

# ---- (g) pymzqc ----
UV="${FASTAG_UV:-uv}"
if ! command -v "$UV" >/dev/null 2>&1; then
  echo "SKIP: (g) needs uv (FASTAG_UV) for the pinned pymzqc; (a)-(f) passed" >&2
  exit 77
fi
if ! "$UV" run -q --no-project --with-requirements "$REQS" python -I -c 'import mzqc' > "$TMP/uv.log" 2>&1; then
  cat "$TMP/uv.log" >&2
  echo "SKIP: (g) uv could not install the pinned pymzqc (offline?); (a)-(f) passed" >&2
  exit 77
fi
# Injection times and precursor intensities, which no fixture states: the
# fixture (MS2 only) and the synthetic run (MS1 and MS2) with MS:1000927 in
# every scan (some in seconds) and MS:1000042 in every selected ion. The same
# run either way (a); the metrics are checked by the independent reading.
"$HELPER" --write-mzml "$TMP/synthetic.mzML" > /dev/null 2>&1 || fail "(g) cannot write the synthetic run"
for src in "$ECOLI" "$TMP/synthetic.mzML"; do
  b=inj_$(basename "$src"); d="$TMP/runs/$b"; mkdir -p "$d/tsv" "$d/mzqc"
  "$UV" run -q --no-project --with-requirements "$REQS" python -I "$CHECK" --add-injection "$src" "$TMP/$b" \
    || fail "(g) cannot write $b"
  ( cd "$d/tsv" && "$BIN" -in "$TMP/$b" -out t.tsv "${TOL[@]}" -qc_out run.qc.tsv > ../tsv.log 2>&1 ) \
    || { cat "$d/tsv.log" >&2; fail "(g) $b with a TSV name"; }
  ( cd "$d/mzqc" && "$BIN" -in "$TMP/$b" -out t.tsv "${TOL[@]}" -qc_out run.mzQC > ../mzqc.log 2>&1 ) \
    || { cat "$d/mzqc.log" >&2; fail "(g) $b with an mzQC name"; }
  cmp -s "$d/tsv/t.tsv" "$d/mzqc/t.tsv" || fail "(g) $b: the tag table differs with -qc_out .mzQC"
  for acc in MS:4000105 MS:4000136 MS:4000116; do
    grep -q "\"$acc\"" "$d/mzqc/run.mzQC" || fail "(g) $b: no $acc"
  done
  printf '%s\t%s\t%s\n' "$(wp "$d/mzqc/run.mzQC")" "$(wp "$d/tsv/run.qc.tsv")" "$(wp "$TMP/$b")" >> "$TMP/manifest.tsv"
done
grep -q '"MS:4000131"' "$TMP/runs/inj_synthetic.mzML/mzqc/run.mzQC" || fail "(g) the synthetic run has no MS1 injection time"
grep -q '"MS:4000192"' "$TMP/runs/inj_synthetic.mzML/mzqc/run.mzQC" || fail "(g) the synthetic run has no MS1 cycle time"
"$UV" run -q --no-project --with-requirements "$REQS" python -I "$CHECK" "$TMP/manifest.tsv" \
  || fail "(g) pymzqc validation or the read-back against the TSV and the input"
# ...and the check is not vacuous: a wrong term name, a wrong count, a
# wrong charge fraction, a wrong representation and a phase-2 value off by
# 0.001 each fail it.
E="$TMP/runs/Ecoli_MS2_small.mzML"
sed 's/"number of MS2 spectra"/"number of MS2 spectrum"/' "$E/mzqc/run.mzQC" > "$TMP/bad1.mzQC"
awk '/"MS:4000060"/ { f = 1 } f && /"value":/ { sub(/"value": [0-9]+/, "\"value\": 1"); f = 0 } { print }' \
  "$E/mzqc/run.mzQC" > "$TMP/bad2.mzQC"
sed 's/"UO:0000191": \[0, /"UO:0000191": [0.5, /' "$E/mzqc/run.mzQC" > "$TMP/bad3.mzQC"
# The fixture's spectra are centroid: a file claiming profile (term and definition swapped) must fail.
"$UV" run -q --no-project python -I - "$E/mzqc/run.mzQC" "$TMP/bad4.mzQC" <<'PY' || fail "(g) cannot write tampered copy 4"
import json, sys
d = json.load(open(sys.argv[1]))
for p in d["mzQC"]["runQualities"][0]["metadata"]["inputFiles"][0]["fileProperties"]:
    if p["accession"] == "MS:1000127":
        p.update(accession="MS:1000128", name="profile spectrum", description="A spectrum representation in which "
                 "ion signal for each peak is recorded as a distribution of intensity values across the coordinate "
                 "range (e.g. m/z; wavelength; drift time).")
json.dump(d, open(sys.argv[2], "w"), indent=2)
PY
# A phase-2 value off by a little (MS2 peak density mean + 0.001) must fail the independent reading.
"$UV" run -q --no-project python -I - "$E/mzqc/run.mzQC" "$TMP/bad5.mzQC" <<'PY' || fail "(g) cannot write tampered copy 5"
import json, sys
d = json.load(open(sys.argv[1]))
for m in d["mzQC"]["runQualities"][0]["qualityMetrics"]:
    if m["accession"] == "MS:4000112":
        m["value"] += 0.001
json.dump(d, open(sys.argv[2], "w"), indent=2)
PY
for k in 1 2 3 4 5; do
  cmp -s "$TMP/bad$k.mzQC" "$E/mzqc/run.mzQC" && fail "(g) tampered copy $k equals the original"
  printf '%s\t%s\t%s\n' "$(wp "$TMP/bad$k.mzQC")" "$(wp "$E/tsv/run.qc.tsv")" "$(wp "$ECOLI")" > "$TMP/bad$k.tsv"
  "$UV" run -q --no-project --with-requirements "$REQS" python -I "$CHECK" "$TMP/bad$k.tsv" > "$TMP/bad$k.log" 2>&1 \
    && { cat "$TMP/bad$k.log" >&2; fail "(g) the check passed a tampered file ($k)"; }
done
echo "mzqc_cli_test: all checks passed"
