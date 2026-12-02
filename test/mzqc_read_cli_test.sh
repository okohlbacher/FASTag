#!/usr/bin/env bash
# -qc_read and -qc_merge (src/MzQCRead.h, OpenMS's MzQCFile::load) against the real binary:
#   (a) round trip: every spectrum fixture (test/fixtures: mzML, MGF, the Bruker .d; with CI's ci-data also the
#       Thermo .raw and the mzPeak archive) run with -qc_out run.mzQC and with -qc_out run.qc.tsv; -qc_read of the
#       mzQC file prints a TSV (the -qc_out header, nothing else on stdout) whose every row but qc_source is a row
#       of the TSV report with the same value (precursor_charge_6: only when the run has no charge above 6, as
#       FASTag's mzQC table folds 6+), and which gives back at least count_ms2 and the charge shares; a subsampled
#       run gives the shares without counts
#   (b) -qc_merge of all of them: -qc_merge_out and -qc_merge_tsv written, the same bytes twice
#       (SOURCE_DATE_EPOCH), the TSV with one column per run
#   (c) runs whose inputFile names clash (the same file name in two folders): both kept, named apart by their
#       folders, labels unique, a warning per renamed run
#   (d) refusals, each with its message and no output: a single run, the same run twice, a file that is not JSON,
#       a file that is not valid mzQC, a file without runQuality, a missing file, no -qc_merge output, -qc_merge
#       with -in, -qc_merge_out without -qc_merge, an output that is an input, -qc_read of a file with two runs,
#       -qc_read with -qc_merge
#   (e) atomic: a merge whose commit fails (FASTAG_TEST_FAIL_RENAME) keeps neither output and leaves an earlier
#       file untouched
#   (f) pymzqc (pinned, test/mzqc-validator-requirements.txt, through uv): the merged files of (b) and (c) pass
#       the v1.0.0 schema and the semantic check, and their set metrics and TSV equal an independent computation
#       (test/mzqc_set_check.py)
# Exits 77 (ctest SKIP) when the binary cannot start or reads no mzQC (an OpenMS without MzQCFile::load), or
# after (a)-(e) passed when uv is not there (FASTAG_UV names it) or cannot install the validator.
set -u
export LC_ALL=C LANG=C
BIN="$1"
FIX="$2"      # test/fixtures
CHECK="$3"    # test/mzqc_set_check.py (imports test/mzqc_check.py)
REQS="$4"     # test/mzqc-validator-requirements.txt
EXTRA="${5:-}"  # ci-data (CI only): thermo-smoke.raw, small.mzpeak

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-mzqc-read.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
wp() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
leftovers() { ls -A "$1" | grep -E '^\..*\.fastag-(tmp|bak)-|^\.fastag-tmp-' ; }
export SOURCE_DATE_EPOCH=1764547200
TOL=(-fragment_tolerance 0.3 -fragment_tolerance_unit Da -threads 2 -acquisition_check warn)

# A build without the reader refuses -qc_read with the reason: nothing to test here.
printf '{}' > "$TMP/probe.mzQC"
"$BIN" -qc_read "$TMP/probe.mzQC" > /dev/null 2> "$TMP/probe.err"
if grep -q "without the mzQC reader" "$TMP/probe.err"; then
  echo "SKIP: this FASTag reads no mzQC (its OpenMS has no MzQCFile::load)" >&2
  exit 77
fi

INPUTS=()
for f in "$FIX"/*.mzML "$FIX"/*.mgf "$FIX"/bruker/*.d; do [ -e "$f" ] && INPUTS+=("$f"); done
if [ -n "$EXTRA" ]; then
  for f in "$EXTRA"/thermo-smoke.raw "$EXTRA"/small.mzpeak; do [ -e "$f" ] && INPUTS+=("$f"); done
fi
[ "${#INPUTS[@]}" -ge 20 ] || fail "only ${#INPUTS[@]} spectrum fixtures found in $FIX"

# ---- (a) round trip ----
# rows FILE: "section<TAB>key<TAB>value" of a five-column report, header and qc_source left out
rows() { tr -d '\r' < "$1" | awk -F'\t' 'NR > 1 && $2 != "qc_source" { print $1 "\t" $2 "\t" $3 }'; }
MZQCS=()
n_read=0
for in in "${INPUTS[@]}"; do
  b=$(basename "$in"); d="$TMP/runs/$b"; mkdir -p "$d"
  ( cd "$d" && "$BIN" -in "$in" -out t.tsv "${TOL[@]}" -qc_out run.qc.tsv > tsv.log 2>&1 ) || continue
  ( cd "$d" && "$BIN" -in "$in" -out t2.tsv "${TOL[@]}" -qc_out run.mzQC > mzqc.log 2>&1 ) \
    || { cat "$d/mzqc.log" >&2; fail "(a) $b: a TSV run passed, the mzQC run did not"; }
  "$BIN" -qc_read "$d/run.mzQC" > "$d/read.tsv" 2> "$d/read.err" \
    || { cat "$d/read.err" >&2; fail "(a) $b: -qc_read exited non-zero"; }
  [ "$(head -1 "$d/read.tsv" | tr -d '\r')" = "$(printf 'section\tkey\tvalue\tn\tdescription')" ] \
    || fail "(a) $b: -qc_read's first line is not the -qc_out header"
  awk -F'\t' 'NF != 5 { exit 1 }' "$d/read.tsv" || fail "(a) $b: a line of -qc_read's output has not five fields"
  grep -q $'^run\tqc_source\tmzQC\t' "$d/read.tsv" || fail "(a) $b: no qc_source row"
  rows "$d/run.qc.tsv" | sort > "$d/tsv.rows"
  over6=$(awk -F'\t' '$2 ~ /^precursor_charge_[0-9]+$/ { z = substr($2, 18) + 0; if (z > 6 && $3 > 0) n++ } END { print n + 0 }' "$d/tsv.rows")
  while IFS=$'\t' read -r sec key val; do
    if [ "$over6" -gt 0 ] && [[ "$key" == precursor_charge_6* ]]; then continue; fi
    grep -qxF "$sec"$'\t'"$key"$'\t'"$val" "$d/tsv.rows" \
      || fail "(a) $b: -qc_read gives $sec $key = $val; the TSV report has '$(awk -F'\t' -v s="$sec" -v k="$key" '$1 == s && $2 == k { print $3 }' "$d/tsv.rows")'"
  done < <(rows "$d/read.tsv")
  grep -q $'^qc\tcount_ms2\t' "$d/read.tsv" && grep -q $'^qc\tprecursor_charge_0_share\t' "$d/read.tsv" \
    || fail "(a) $b: no count_ms2 or charge share given back"
  MZQCS+=("$d/run.mzQC")
  n_read=$((n_read + 1))
done
[ "$n_read" -ge 20 ] || fail "(a) only $n_read fixtures read back"
echo "  ok   (a) $n_read runs: every row -qc_read gives back equals the TSV report's"
# A subsampled run: shares, no counts.
S="$TMP/sub"; mkdir -p "$S"
ECOLI="$FIX/Ecoli_MS2_small.mzML"
( cd "$S" && "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" -subsample_fraction 0.5 -subsample_seed 7 -qc_out run.mzQC > log 2>&1 \
  && "$BIN" -in "$ECOLI" -out t2.tsv "${TOL[@]}" -subsample_fraction 0.5 -subsample_seed 7 -qc_out run.qc.tsv > log2 2>&1 ) \
  || fail "(a) subsampled run"
"$BIN" -qc_read "$S/run.mzQC" > "$S/read.tsv" 2> /dev/null || fail "(a) -qc_read of the subsampled run"
! grep -qE $'^qc\t(count_ms2|precursor_charge_[0-9]+)\t' "$S/read.tsv" || fail "(a) subsampled: counts given back"
for k in $(awk -F'\t' '$2 ~ /_share$/ { print $2 }' "$S/read.tsv"); do
  [ "$(awk -F'\t' -v k="$k" '$2 == k { print $3 }' "$S/read.tsv")" = "$(awk -F'\t' -v k="$k" '$2 == k { print $3 }' "$S/run.qc.tsv")" ] \
    || fail "(a) subsampled: $k differs from the TSV"
done
echo "  ok   (a) subsampled: the shares equal the TSV's, no counts"

# ---- (b) merge all ----
M="$TMP/merge"; mkdir -p "$M"
"$BIN" -qc_merge "${MZQCS[@]}" -qc_merge_out "$M/set.mzQC" -qc_merge_tsv "$M/cmp.tsv" > "$M/log" 2>&1 \
  || { cat "$M/log" >&2; fail "(b) -qc_merge exited non-zero"; }
cp "$M/set.mzQC" "$M/set1.mzQC"; cp "$M/cmp.tsv" "$M/cmp1.tsv"
rm "$M/set.mzQC" "$M/cmp.tsv"
"$BIN" -qc_merge "${MZQCS[@]}" -qc_merge_out "$M/set.mzQC" -qc_merge_tsv "$M/cmp.tsv" > "$M/log2" 2>&1 || fail "(b) second merge"
cmp -s "$M/set.mzQC" "$M/set1.mzQC" && cmp -s "$M/cmp.tsv" "$M/cmp1.tsv" || fail "(b) two merges differ"
ncol=$(head -1 "$M/cmp.tsv" | awk -F'\t' '{ print NF }')
[ "$ncol" = $((3 + n_read + 6)) ] || fail "(b) the comparison TSV has $ncol columns, not 3 + $n_read runs + 6"
[ "$(grep -c . "$M/cmp.tsv")" -gt 5 ] || fail "(b) the comparison TSV has almost no metric"
[ -z "$(leftovers "$M")" ] || fail "(b) temporary files left"
echo "  ok   (b) $n_read runs merged; the same bytes twice"

# ---- (c) clashing inputFile names ----
C="$TMP/clash"; mkdir -p "$C/a" "$C/b"
cp "$ECOLI" "$C/a/run.mzML"; cp "$FIX/wwa_dda_like.mzML" "$C/b/run.mzML"
for x in a b; do ( cd "$C/$x" && "$BIN" -in run.mzML -out t.tsv "${TOL[@]}" -qc_out run.mzQC > log 2>&1 ) || fail "(c) run $x"; done
"$BIN" -qc_merge "$C/a/run.mzQC" "$C/b/run.mzQC" -qc_merge_out "$C/set.mzQC" -qc_merge_tsv "$C/cmp.tsv" > "$C/log" 2>&1 \
  || { cat "$C/log" >&2; fail "(c) -qc_merge of clashing names exited non-zero"; }
[ "$(grep -c 'is named' "$C/log")" = 2 ] && [ "$(grep -c 'is labelled' "$C/log")" = 2 ] \
  || { cat "$C/log" >&2; fail "(c) not one name and one label warning per run"; }
head -1 "$C/cmp.tsv" | grep -q $'\ta/run\tb/run\t' || fail "(c) runs not labelled by their folders: $(head -1 "$C/cmp.tsv")"
echo "  ok   (c) clashing names: a/run.mzML and b/run.mzML, labels a/run, b/run"

# ---- (d) refusals ----
R="$TMP/refuse"; mkdir -p "$R"
printf 'not json\n' > "$R/notjson.mzQC"
printf '{"mzQC": {"version": "1.0.0", "creationDate": "2026-01-01T00:00:00Z"}}\n' > "$R/invalid.mzQC"
# A set-only file: the merged file of (c) without its runQualities (python3, as the other JSON edits here).
PY3=""; for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY3="$c"; break; }; done
if [ -n "$PY3" ]; then
  "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8")); del d["mzQC"]["runQualities"]
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"))' "$(wp "$C/set.mzQC")" "$(wp "$R/setonly.mzQC")" || fail "(d) cannot write the set-only file"
fi
A="${MZQCS[0]}"; B="${MZQCS[1]}"
refuse() {  # refuse NAME RC PATTERN ARGS...: exit RC, the message on stderr, no output file written
  local name=$1 want=$2 pat=$3; shift 3
  rm -f "$R/o.mzQC" "$R/o.tsv"
  "$BIN" "$@" > "$R/out" 2> "$R/err"; local rc=$?
  [ "$rc" = "$want" ] || { cat "$R/err" >&2; fail "(d) $name: exit $rc, not $want"; }
  grep -qE -- "$pat" "$R/err" || { cat "$R/err" >&2; fail "(d) $name: no message matching '$pat'"; }
  [ ! -e "$R/o.mzQC" ] && [ ! -e "$R/o.tsv" ] || fail "(d) $name: an output was written"
  [ -z "$(leftovers "$R")" ] || fail "(d) $name: temporary files left"
  echo "  ok   (d) $name"
}
refuse "one run" 11 "needs at least two runs" -qc_merge "$A" -qc_merge_out "$R/o.mzQC"
refuse "the same run twice" 11 "hold the same run" -qc_merge "$A" "$A" -qc_merge_out "$R/o.mzQC"
refuse "not JSON" 3 "notjson.mzQC: not a valid mzQC 1.0 file" -qc_merge "$A" "$R/notjson.mzQC" -qc_merge_out "$R/o.mzQC"
refuse "not valid mzQC" 3 "invalid.mzQC: not a valid mzQC 1.0 file" -qc_merge "$A" "$R/invalid.mzQC" -qc_merge_tsv "$R/o.tsv"
[ -z "$PY3" ] || refuse "no runQuality" 11 "setonly.mzQC: holds no runQuality" -qc_merge "$A" "$R/setonly.mzQC" -qc_merge_out "$R/o.mzQC"
refuse "missing file" 1 "nothere.mzQC" -qc_merge "$A" "$R/nothere.mzQC" -qc_merge_out "$R/o.mzQC"
refuse "no output" 6 "needs -qc_merge_out .* or -qc_merge_tsv" -qc_merge "$A" "$B"
refuse "-qc_merge with -in" 6 "give no -in or -out" -qc_merge "$A" "$B" -qc_merge_out "$R/o.mzQC" -in "$ECOLI"
refuse "-qc_merge_out alone" 6 "need -qc_merge" -in "$ECOLI" -out "$R/t.tsv" -qc_merge_out "$R/o.mzQC"
refuse "output is an input" 6 "qc_merge" -qc_merge "$A" "$B" -qc_merge_out "$B"
refuse "-qc_read of two runs" 11 "holds 2 runQualities" -qc_read "$C/set.mzQC"
refuse "-qc_read with -qc_merge" 6 "mode of its own" -qc_read "$A" -qc_merge "$A" "$B" -qc_merge_out "$R/o.mzQC"
[ ! -s "$R/out" ] || fail "(d) a refused -qc_read printed on stdout"

# ---- (e) atomic ----
E="$TMP/atomic"; mkdir -p "$E"
printf 'earlier\n' > "$E/set.mzQC"
FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_RENAME=cmp.tsv "$BIN" -qc_merge "$A" "$B" -qc_merge_out "$E/set.mzQC" \
  -qc_merge_tsv "$E/cmp.tsv" > "$E/log" 2>&1; rc=$?
[ "$rc" = 5 ] || { cat "$E/log" >&2; fail "(e) a failed commit exited $rc, not 5"; }
[ "$(cat "$E/set.mzQC")" = earlier ] && [ ! -e "$E/cmp.tsv" ] || fail "(e) a failed merge changed or left an output"
[ -z "$(leftovers "$E")" ] || fail "(e) temporary files left: $(leftovers "$E")"
echo "  ok   (e) a failed commit keeps the earlier file and writes nothing"

# ---- (f) pymzqc ----
UV="${FASTAG_UV:-uv}"
if ! command -v "$UV" >/dev/null 2>&1; then
  echo "SKIP: (f) no uv (FASTAG_UV) for the pinned pymzqc; (a)-(e) passed" >&2
  exit 77
fi
VENV="$TMP/venv"
if ! "$UV" venv -q "$VENV" > "$TMP/uv.log" 2>&1 \
   || ! VIRTUAL_ENV="$VENV" "$UV" pip install -q -r "$(wp "$REQS")" >> "$TMP/uv.log" 2>&1; then
  cat "$TMP/uv.log" >&2
  echo "SKIP: (f) uv could not install the pinned pymzqc (offline?); (a)-(e) passed" >&2
  exit 77
fi
PY="$VENV/bin/python"; [ -x "$PY" ] || PY="$VENV/Scripts/python.exe"
ARGS=()
for f in "${MZQCS[@]}"; do ARGS+=("$(wp "$f")"); done
"$PY" "$(wp "$CHECK")" "$(wp "$M/set.mzQC")" "$(wp "$M/cmp.tsv")" "${ARGS[@]}" || fail "(f) the merge of all runs fails the check"
"$PY" "$(wp "$CHECK")" "$(wp "$C/set.mzQC")" "$(wp "$C/cmp.tsv")" "$(wp "$C/a/run.mzQC")" "$(wp "$C/b/run.mzQC")" \
  || fail "(f) the merge of clashing names fails the check"
echo "  ok   (f) pymzqc: schema and semantic check, set metrics and TSV recomputed"
echo "mzqc_read_cli_test: all checks passed"
