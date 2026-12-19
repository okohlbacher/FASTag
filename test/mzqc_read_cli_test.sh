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
PY3=""; for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY3="$c"; break; }; done  # JSON edits in (d)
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
n_read=0 n_refused=0 n_counted=0
for in in "${INPUTS[@]}"; do
  b=$(basename "$in"); d="$TMP/runs/$b"; mkdir -p "$d"
  ( cd "$d" && "$BIN" -in "$in" -out t.tsv "${TOL[@]}" -qc_out run.qc.tsv > tsv.log 2>&1 ); rt=$?
  ( cd "$d" && "$BIN" -in "$in" -out t2.tsv "${TOL[@]}" -qc_out run.mzQC > mzqc.log 2>&1 ); rm=$?
  [ "$rt" = "$rm" ] || { cat "$d/tsv.log" "$d/mzqc.log" >&2; fail "(a) $b: exit $rt with a TSV name, $rm with .mzQC"; }
  # A fixture this build refuses (e.g. a vendor format it was built without) is refused either way; it is counted.
  if [ "$rt" != 0 ]; then n_refused=$((n_refused + 1)); echo "  note (a) $b: refused by this build (exit $rt)"; continue; fi
  "$BIN" -qc_read "$d/run.mzQC" > "$d/read.tsv" 2> "$d/read.err" \
    || { cat "$d/read.err" >&2; fail "(a) $b: -qc_read exited non-zero"; }
  [ "$(head -1 "$d/read.tsv" | tr -d '\r')" = "$(printf 'section\tkey\tvalue\tn\tdescription')" ] \
    || fail "(a) $b: -qc_read's first line is not the -qc_out header"
  awk -F'\t' 'NF != 5 { exit 1 }' "$d/read.tsv" || fail "(a) $b: a line of -qc_read's output has not five fields"
  grep -q $'^run\tqc_source\tmzQC\t' "$d/read.tsv" || fail "(a) $b: no qc_source row"
  rows "$d/run.qc.tsv" | sort > "$d/tsv.rows"
  rows "$d/read.tsv" > "$d/read.rows"
  # precursor_charge_6plus (FASTag's mzQC row of 6 holds 6 and higher): the sum of the TSV's charges >= 6.
  sum6=$(awk -F'\t' '$2 ~ /^precursor_charge_[0-9]+$/ { z = substr($2, 18) + 0; if (z >= 6) n += $3 } END { print n + 0 }' "$d/tsv.rows")
  while IFS=$'\t' read -r sec key val; do
    if [ "$key" = precursor_charge_6plus ]; then [ "$val" = "$sum6" ] || fail "(a) $b: precursor_charge_6plus $val, the TSV's charges >= 6 add up to $sum6"; continue; fi
    if [ "$key" = precursor_charge_6plus_share ]; then continue; fi  # the share of that sum, rounded as the TSV rounds
    grep -qxF "$sec"$'\t'"$key"$'\t'"$val" "$d/tsv.rows" \
      || fail "(a) $b: -qc_read gives $sec $key = $val; the TSV report has '$(awk -F'\t' -v s="$sec" -v k="$key" '$1 == s && $2 == k { print $3 }' "$d/tsv.rows")'"
  done < "$d/read.rows"
  # What the report holds must come back: count_ms2 whenever the writer puts the counts in the mzQC file (MzQC.cpp:
  # not subsampled, and both count_ms1 and count_ms2 known; a vendor run can lack the MS1 count), and the charge-0
  # share whenever the TSV gives one (the file's charge tables need MS2).
  tv() { awk -F'\t' -v k="$1" '$1 == "qc" && $2 == k { print $3; exit }' "$d/run.qc.tsv" | tr -d '\r'; }
  rv() { awk -F'\t' -v k="$1" '$1 == "qc" && $2 == k { print $3; exit }' "$d/read.tsv" | tr -d '\r'; }
  want_ms2=""; [ "$(tv subsampled)" = 0 ] && [[ "$(tv count_ms1)" =~ ^[0-9]+$ ]] && [[ "$(tv count_ms2)" =~ ^[0-9]+$ ]] && want_ms2=$(tv count_ms2)
  want_z0=$(tv precursor_charge_0_share)
  if { [ -n "$want_ms2" ] && [ "$(rv count_ms2)" != "$want_ms2" ]; } || { [ -n "$want_z0" ] && [ "$(rv precursor_charge_0_share)" != "$want_z0" ]; }; then
    echo "--- $b: the TSV report's count and charge rows:" >&2
    grep -E $'^qc\t(subsampled|spectra_input|spectra_read|count_ms[0-9]|precursor_charge_)' "$d/run.qc.tsv" | cut -f2-4 >&2
    echo "--- what -qc_read gave:" >&2; cut -f1-4 "$d/read.tsv" >&2
    fail "(a) $b: count_ms2 '$(rv count_ms2)' (TSV '$want_ms2') or precursor_charge_0_share '$(rv precursor_charge_0_share)' (TSV '$want_z0') not given back"
  fi
  [ -n "$want_ms2" ] && n_counted=$((n_counted + 1))
  MZQCS+=("$d/run.mzQC")
  n_read=$((n_read + 1))
done
[ "$n_read" -ge 20 ] && [ $((n_read + n_refused)) = "${#INPUTS[@]}" ] || fail "(a) only $n_read of ${#INPUTS[@]} fixtures read back"
[ "$n_counted" -ge 20 ] || fail "(a) only $n_counted runs gave their MS2 count back"
echo "  ok   (a) $n_read runs: every row -qc_read gives back equals the TSV report's"
# Each recovery is exercised: MS2 rate (E. coli, times stated) and, on a copy of wwa_dda_like.mzML whose scans
# state an ion injection time (MS1 and MS2), both injection medians; each equal to the TSV's (the loop above).
grep -q $'^qc\tms2_rate\t' "$TMP/runs/Ecoli_MS2_small.mzML/read.tsv" || fail "(a) no ms2_rate given back for the E. coli run"
if [ -n "$PY3" ]; then
  I="$TMP/inj"; mkdir -p "$I"
  "$PY3" -c 'import re, sys
t = open(sys.argv[1], encoding="utf-8").read(); k = [0]
def scan(m):
    k[0] += 1
    v = 5 + (k[0] % 17) * 1.25 + (7.5 if k[0] % 3 == 0 else 0.0) + 0.1  # not a float exactly (as real injection times)
    p = "<cvParam cvRef=\"MS\" accession=\"MS:1000927\" name=\"ion injection time\" value=\"%r\" unitCvRef=\"UO\" unitAccession=\"UO:0000028\" unitName=\"millisecond\"/>" % v
    return "<scan%s>%s</scan>" % (m.group(1) or "", p) if m.group(2) else "<scan%s>%s" % (m.group(1) or "", p)
b = t[t.find("<mzML"):t.rfind("</mzML>") + 7]
open(sys.argv[2], "w", encoding="utf-8").write("<?xml version=\"1.0\" encoding=\"utf-8\"?>\n" + re.sub(r"<scan((?:\s[^>]*?)?)(/?)>", scan, b) + "\n")' \
    "$(wp "$FIX/wwa_dda_like.mzML")" "$(wp "$I/inj.mzML")" || fail "(a) cannot write the injection-time copy"
  ( cd "$I" && "$BIN" -in inj.mzML -out t.tsv "${TOL[@]}" -qc_out run.qc.tsv > tsv.log 2>&1 \
    && "$BIN" -in inj.mzML -out t2.tsv "${TOL[@]}" -qc_out run.mzQC > mzqc.log 2>&1 ) || { cat "$I"/*.log >&2; fail "(a) injection-time runs"; }
  "$BIN" -qc_read "$I/run.mzQC" > "$I/read.tsv" 2> /dev/null || fail "(a) -qc_read of the injection-time run"
  for k in injection_time_median_ms1 injection_time_median_ms2 ms2_rate cycle_time_median_ms1; do
    v=$(awk -F'\t' -v k="$k" '$2 == k { print $3 }' "$I/read.tsv"); t=$(awk -F'\t' -v k="$k" '$2 == k { print $3 }' "$I/run.qc.tsv")
    [ -n "$v" ] && [ "$v" != n/a ] && [ "$v" = "$t" ] || fail "(a) $k: -qc_read '$v', the TSV '$t'"
  done
  echo "  ok   (a) injection medians, MS2 rate and MS1 cycle given back and equal to the TSV's"
fi
# A subsampled run: shares, no counts.
S="$TMP/sub"; mkdir -p "$S"
ECOLI="$FIX/Ecoli_MS2_small.mzML"
( cd "$S" && "$BIN" -in "$ECOLI" -out t.tsv "${TOL[@]}" -subsample 50% -subsample_seed 7 -qc_out run.mzQC > log 2>&1 \
  && "$BIN" -in "$ECOLI" -out t2.tsv "${TOL[@]}" -subsample 50% -subsample_seed 7 -qc_out run.qc.tsv > log2 2>&1 ) \
  || fail "(a) subsampled run"
"$BIN" -qc_read "$S/run.mzQC" > "$S/read.tsv" 2> /dev/null || fail "(a) -qc_read of the subsampled run"
! grep -qE $'^qc\t(count_ms2|precursor_charge_[0-9]+)\t' "$S/read.tsv" || fail "(a) subsampled: counts given back"
[ "$(awk -F'\t' '$2 ~ /_share$/' "$S/read.tsv" | grep -c .)" -ge 2 ] || fail "(a) subsampled: no charge shares given back"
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
# The merged file as an input with two more run.mzML in x/a and x/b: their folder names "a/run.mzML" and
# "b/run.mzML" are taken by the merged file's runs, so they get " [k]"; every inputFile name still stands for
# one location (pymzqc in (f)).
for x in a b; do
  mkdir -p "$C/x/$x"; cp "$FIX/wwa_dda_like.mzML" "$C/x/$x/run.mzML"
  ( cd "$C/x/$x" && "$BIN" -in run.mzML -out t.tsv "${TOL[@]}" -qc_out run.mzQC > log 2>&1 ) || fail "(c) run x/$x"
done
"$BIN" -qc_merge "$C/set.mzQC" "$C/x/a/run.mzQC" "$C/x/b/run.mzQC" -qc_merge_out "$C/set3.mzQC" -qc_merge_tsv "$C/cmp3.tsv" > "$C/log3" 2>&1 \
  || { cat "$C/log3" >&2; fail "(c) -qc_merge of a merged file and two clashing runs exited non-zero"; }
grep -q "not carried over" "$C/log3" || fail "(c) no warning that the input's setQuality is dropped"
grep -q 'is named a/run.mzML \[2\]' "$C/log3" || { cat "$C/log3" >&2; fail "(c) a taken folder name was not made unique"; }
echo "  ok   (c) a merged file as input with two more clashing runs: taken names get [k]"

# ---- (d) refusals ----
R="$TMP/refuse"; mkdir -p "$R"
printf 'not json\n' > "$R/notjson.mzQC"
printf '{"mzQC": {"version": "1.0.0", "creationDate": "2026-01-01T00:00:00Z"}}\n' > "$R/invalid.mzQC"
# A set-only file: the merged file of (c) without its runQualities (python3, as the other JSON edits here).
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
[ ! -s "$R/out" ] || fail "(d) a refused -qc_read printed on stdout"
refuse "-qc_read with -qc_merge" 6 "mode of its own" -qc_read "$A" -qc_merge "$A" "$B" -qc_merge_out "$R/o.mzQC"
refuse "-qc_read with -qc_merge_tsv" 6 "need -qc_merge" -qc_read "$A" -qc_merge_tsv "$R/o.tsv"
if [ -n "$PY3" ]; then
  # Two releases of PSI-MS: a run copied as read keeps its release's definitions, a file names one release.
  "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8")); d["mzQC"]["controlledVocabularies"][0]["version"] = "4.2.99"
d["mzQC"]["runQualities"][0]["metadata"]["inputFiles"][0]["location"] = "file:///elsewhere/other.mzML"
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"))' "$(wp "$B")" "$(wp "$R/cv2.mzQC")" || fail "(d) cannot write the CV file"
  refuse "two CV releases" 11 "list two releases of" -qc_merge "$A" "$R/cv2.mzQC" -qc_merge_out "$R/o.mzQC"
  # The same run under another spelling of its file URI (percent-encoded letters).
  "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8")); f = d["mzQC"]["runQualities"][0]["metadata"]["inputFiles"][0]
f["location"] = f["location"][:-1] + "%%%02X" % ord(f["location"][-1])
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"))' "$(wp "$A")" "$(wp "$R/same.mzQC")" || fail "(d) cannot write the URI file"
  refuse "the same run, another URI spelling" 11 "hold the same run" -qc_merge "$A" "$R/same.mzQC" -qc_merge_out "$R/o.mzQC"
  # Values -qc_read cannot give back exactly are left out: charge counts when fraction x count_ms2 is not whole
  # (count_ms2 = 7), ms2_rate when MS:4000107 is not four quarters, a NaN count.
  "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8")); ms = d["mzQC"]["runQualities"][0]["qualityMetrics"]
for m in ms:
    if m["accession"] == "MS:4000060": m["value"] = 7
    if m["accession"] == "MS:4000107": m["value"] = m["value"][:3]
    if m["accession"] == "MS:4000059": m["value"] = 1.5
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"))' "$(wp "$A")" "$(wp "$R/odd.mzQC")" || fail "(d) cannot write the odd file"
  "$BIN" -qc_read "$R/odd.mzQC" > "$R/odd.tsv" 2> "$R/odd.err" || { cat "$R/odd.err" >&2; fail "(d) -qc_read of the odd file"; }
  ! grep -qE $'^qc\t(precursor_charge_[1-9][0-9]*|ms2_rate|count_ms1)\t' "$R/odd.tsv" \
    && grep -q $'^qc\tprecursor_charge_2_share\t' "$R/odd.tsv" && grep -q $'^qc\tcount_ms2\t7\t' "$R/odd.tsv" \
    || { cat "$R/odd.tsv" >&2; fail "(d) -qc_read printed a value it cannot give back exactly"; }
  echo "  ok   (d) values not exactly recoverable are left out"
  # Negative charge states (FASTag writes them as they are): given back with their counts; a fraction one part in
  # 10^7 off a whole count gives the share alone.
  "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8")); ms = d["mzQC"]["runQualities"][0]["qualityMetrics"]
for m in ms:
    if m["accession"] == "MS:4000060": m["value"] = 4
    if m["accession"] == "MS:4000063": m["value"] = {"MS:1000041": [-2, -1, 2, 6], "UO:0000191": [0.5, 0.25, 0.25000002, 0.25]}
    if m["accession"] == "MS:4000064": m["value"] = {"MS:1000041": [0], "UO:0000191": [0.0]}
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"))' "$(wp "$A")" "$(wp "$R/neg.mzQC")" || fail "(d) cannot write the negative-charge file"
  "$BIN" -qc_read "$R/neg.mzQC" > "$R/neg.tsv" 2> "$R/neg.err" || { cat "$R/neg.err" >&2; fail "(d) -qc_read of negative charges"; }
  grep -q $'^qc\tprecursor_charge_-2\t2\t4\t' "$R/neg.tsv" && grep -q $'^qc\tprecursor_charge_-2_share\t0.5000\t' "$R/neg.tsv" \
    && grep -q $'^qc\tprecursor_charge_-1\t1\t4\t' "$R/neg.tsv" && ! grep -q $'^qc\tprecursor_charge_2\t' "$R/neg.tsv" \
    && grep -q $'^qc\tprecursor_charge_2_share\t0.2500\t' "$R/neg.tsv" \
    && grep -q $'^qc\tprecursor_charge_6plus\t1\t4\t' "$R/neg.tsv" && ! grep -q $'^qc\tprecursor_charge_6\t' "$R/neg.tsv" \
    || { cat "$R/neg.tsv" >&2; fail "(d) negative, near-whole or folded charges"; }
  echo "  ok   (d) negative charges given back; a near-whole count is not; the row of 6 is precursor_charge_6plus"
  # Another writer's file (OpenMS reads it since #11039's review): a ragged table (MS:4000063 with columns of
  # different lengths, held as OTHER) and no analysisSoftware uri. -qc_read leaves the charge rows of that table
  # out and gives the rest; -qc_merge copies the run as read (the OTHER value back as JSON) and summarises the
  # rest. Against an OpenMS that still refuses these (24a64afafc and before) both are refused as invalid mzQC.
  "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8")); q = d["mzQC"]["runQualities"][0]
for m in q["qualityMetrics"]:
    if m["accession"] == "MS:4000063": m["value"]["UO:0000191"] = m["value"]["UO:0000191"][:-1]
for s in q["metadata"]["analysisSoftware"]: s.pop("uri", None)
q["metadata"]["inputFiles"][0]["location"] = "file:///elsewhere/ragged.mzML"; q["metadata"]["inputFiles"][0]["name"] = "ragged.mzML"
q["metadata"]["label"] = "ragged"
json.dump(d, open(sys.argv[2], "w", encoding="utf-8"))' "$(wp "$A")" "$(wp "$R/ragged.mzQC")" || fail "(d) cannot write the ragged file"
  "$BIN" -qc_read "$R/ragged.mzQC" > "$R/rg.tsv" 2> "$R/rg.err"; rc=$?
  if [ "$rc" = 3 ] && grep -q "not a valid mzQC 1.0 file" "$R/rg.err"; then
    echo "  ok   (d) a ragged table / no uri: refused by this OpenMS (before #11039's review)"
  else
    [ "$rc" = 0 ] || { cat "$R/rg.err" >&2; fail "(d) -qc_read of a ragged table exited $rc"; }
    ! grep -qE $'^qc\tprecursor_charge_[1-9][0-9]*(_share)?\t' "$R/rg.tsv" && grep -q $'^qc\tcount_ms2\t' "$R/rg.tsv" \
      && grep -q $'^qc\tprecursor_charge_0\t' "$R/rg.tsv" || { cat "$R/rg.tsv" >&2; fail "(d) -qc_read of a ragged table"; }
    rm -f "$R/rg.mzQC"
    "$BIN" -qc_merge "$A" "$R/ragged.mzQC" -qc_merge_out "$R/rg.mzQC" > "$R/rgm.log" 2>&1 \
      || { cat "$R/rgm.log" >&2; fail "(d) -qc_merge with a ragged table"; }
    "$PY3" -c 'import json, sys
d = json.load(open(sys.argv[1], encoding="utf-8"))["mzQC"]
r = [q for q in d["runQualities"] if q["metadata"]["label"] == "ragged"][0]
m = [m for m in r["qualityMetrics"] if m["accession"] == "MS:4000063"][0]["value"]
assert len(m["UO:0000191"]) + 1 == len(m["MS:1000041"]), m
assert "uri" not in r["metadata"]["analysisSoftware"][0]
assert all(isinstance(x["value"], list) and len(x["value"]) == 5 for x in d["setQualities"][0]["qualityMetrics"])' "$(wp "$R/rg.mzQC")" \
      || fail "(d) -qc_merge did not copy the ragged run as read"
    echo "  ok   (d) a ragged table (OTHER) and no uri: read and merged, the ragged value copied as read"
  fi
fi
# -qc_read's stdout holds the TSV alone, also with options that log before a run (-preset; the implicit shortlist recipe until 1.20).
"$BIN" -qc_read "$A" -shortlist_out "$R/never.tsv" -preset db_reduction > "$R/qr.out" 2> "$R/qr.err" || { cat "$R/qr.err" >&2; fail "(d) -qc_read with -shortlist_out"; }
[ "$(head -1 "$R/qr.out" | tr -d '\r')" = "$(printf 'section\tkey\tvalue\tn\tdescription')" ] && awk -F'\t' 'NF != 5 { exit 1 }' "$R/qr.out" \
  && [ ! -e "$R/never.tsv" ] || fail "(d) -qc_read printed more than the TSV on stdout: $(head -2 "$R/qr.out")"
echo "  ok   (d) -qc_read: stdout is the TSV alone"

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
"$PY" "$(wp "$CHECK")" "$(wp "$C/set3.mzQC")" "$(wp "$C/cmp3.tsv")" "$(wp "$C/set.mzQC")" "$(wp "$C/x/a/run.mzQC")" "$(wp "$C/x/b/run.mzQC")" \
  || fail "(f) the merge of a merged file and two clashing runs fails the check"
echo "  ok   (f) pymzqc: schema and semantic check, set metrics and TSV recomputed"
echo "mzqc_read_cli_test: all checks passed"
