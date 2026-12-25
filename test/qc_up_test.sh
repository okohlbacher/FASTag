#!/usr/bin/env bash
# The identity gate's -qc_out upgrade rule (tools/baseline_identity.sh: qc_up) on reports the binary writes:
# a qc_version 6 report (the 7 report without the SILAC rows, its version lowered) passes against the 7 one
# with and without the optional PSM estimate rows (-qc_psm_calibration, v1 and v2 tables), and so do 5 and 4 reports;
# a changed or missing row, a changed PSM estimate row, PSM rows on one side only (except a base before them) and
# the same version do not.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
IDENT="$1"   # tools/baseline_identity.sh
BIN="$2"
IN="$3"      # Ecoli_MS2_small.mzML

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
# qc_up and its key lists, from the gate script itself (it runs its comparison when sourced).
eval "$(sed -n '/^QC4_KEYS=/,/^}$/p' "$IDENT")"
type qc_up >/dev/null 2>&1 || { echo "FAIL: no qc_up in $IDENT" >&2; exit 1; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-qc-up.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
nfail=0
ok() { echo "ok   $1"; }
bad() { echo "FAIL $1" >&2; nfail=$((nfail + 1)); }
run() { "$BIN" "$@" > "$TMP/run.log" 2>&1 || { cat "$TMP/run.log" >&2; echo "FAIL run: $*" >&2; exit 1; }; }

# The gate compares canonical files (LF line ends).
printf '# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' > "$TMP/v1.tsv"
printf '# version: test-v2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\tmin_tag_yield\nITMS\t0.5\t0.1\t0\t15\t2\t0\t0.001\n' > "$TMP/v2.tsv"
for k in plain v1 v2; do
  if [ $k = plain ]; then extra=(); else extra=(-qc_psm_calibration "$TMP/$k.tsv"); fi
  run -in "$IN" -out "$TMP/$k.tags.tsv" -fragment_tolerance 0.3 -fragment_tolerance_unit Da -threads 2 \
    -qc_out "$TMP/$k.qc7" ${extra[@]+"${extra[@]}"}
  tr -d '\r' < "$TMP/$k.qc7" > "$TMP/$k.c7" && mv "$TMP/$k.c7" "$TMP/$k.qc7"
done
[ "$(awk -F'\t' '$1 == "qc" && $2 == "qc_version" { print $3 }' "$TMP/plain.qc7")" = 7 ] || { echo "FAIL: not qc_version 7" >&2; exit 1; }
grep -q '^qc.psm_estimate_class' "$TMP/v1.qc7" && grep -q '^qc.psm_estimate_unflagged' "$TMP/v2.qc7" \
  || { echo "FAIL: no PSM estimate rows" >&2; exit 1; }

# down FROM TO DROP: FROM with the rows of the keys DROP removed and qc_version 7 lowered to TO.
down() {
  awk -F'\t' -v to="$2" -v drop="$3" 'BEGIN { OFS = "\t"; n = split(drop, d, " "); for (i = 1; i <= n; ++i) x[d[i]] = 1 }
    $1 == "qc" && ($2 in x) { next }
    $1 == "qc" && $2 == "qc_version" { $3 = to; sub("format 7\\.", "format " to ".", $5) }
    { print }' "$1"
}
# expect NAME BASE CAND WANT: qc_up prints WANT (rc 0), or fails when WANT is "fail".
expect() {
  local got rc
  got=$(qc_up "$2" "$3"); rc=$?
  if [ "$4" = fail ]; then
    [ $rc -ne 0 ] && ok "$1: refused" || bad "$1: accepted ($got)"
  else
    [ $rc -eq 0 ] && [ "$got" = "$4" ] && ok "$1: $got" || bad "$1: rc $rc '$got', want '$4'"
  fi
}

for k in plain v1 v2; do down "$TMP/$k.qc7" 6 "$QC7_KEYS" > "$TMP/$k.qc6"; done
expect "6 -> 7" "$TMP/plain.qc6" "$TMP/plain.qc7" "2 6 7"
expect "6 -> 7, v1 PSM rows on both sides" "$TMP/v1.qc6" "$TMP/v1.qc7" "2 6 7"
expect "6 -> 7, v2 PSM rows on both sides" "$TMP/v2.qc6" "$TMP/v2.qc7" "2 6 7"
expect "6 without PSM rows -> 7 with them" "$TMP/plain.qc6" "$TMP/v1.qc7" "9 6 7"
expect "6 with PSM rows -> 7 without them" "$TMP/v1.qc6" "$TMP/plain.qc7" fail
expect "6 with v1 PSM rows -> 7 with v2 rows" "$TMP/v1.qc6" "$TMP/v2.qc7" fail
expect "7 -> 7" "$TMP/plain.qc7" "$TMP/plain.qc7" fail
# 5: no tag_end_kr_share yet; 4: no run-level rows yet, and no PSM estimate (1.18 added both).
down "$TMP/plain.qc7" 5 "$QC6_KEYS $QC7_KEYS" > "$TMP/plain.qc5"
expect "5 -> 7" "$TMP/plain.qc5" "$TMP/plain.qc7" "3 5 7"
down "$TMP/plain.qc7" 4 "$QC5_KEYS $QC6_KEYS $QC7_KEYS" > "$TMP/plain.qc4"
expect "4 -> 7" "$TMP/plain.qc4" "$TMP/plain.qc7" "10 4 7"
# The candidate without one of its new rows.
awk -F'\t' '!($1 == "qc" && $2 == "silac_unconfirmed")' "$TMP/v1.qc7" > "$TMP/v1.norow"
expect "7 without a new row" "$TMP/v1.qc6" "$TMP/v1.norow" fail
# A changed PSM estimate row or an earlier row: not an upgrade.
awk -F'\t' 'BEGIN { OFS = "\t" } $1 == "qc" && $2 == "psm_estimate_calibration" { $3 = "other" } { print }' "$TMP/v1.qc7" > "$TMP/v1.psmchg"
expect "a changed PSM estimate row" "$TMP/v1.qc6" "$TMP/v1.psmchg" fail
awk -F'\t' 'BEGIN { OFS = "\t" } $1 == "qc" && $2 == "tag_yield" { $3 = "0.0001" } { print }' "$TMP/v1.qc7" > "$TMP/v1.yield"
expect "a changed earlier row" "$TMP/v1.qc6" "$TMP/v1.yield" fail
# A new row after the PSM rows instead of before them.
awk -F'\t' '$1 == "qc" && $2 == "silac_unconfirmed" { held = $0; next } { print } END { print held }' "$TMP/v1.qc7" > "$TMP/v1.moved"
expect "a SILAC row after the PSM rows" "$TMP/v1.qc6" "$TMP/v1.moved" fail

[ $nfail -eq 0 ] || { echo "$nfail check(s) failed" >&2; exit 1; }
echo "qc_up_test: all checks passed"
