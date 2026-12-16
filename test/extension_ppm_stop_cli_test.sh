#!/usr/bin/env bash
# -extension_ppm_stop (#151 follow-up): opt-in. The stop of -extension_da_stop for MS2 tagged at a ppm tolerance.
# Without it (the default) every run is the run of 1.23 and earlier (score_identity_test, baseline_identity_test);
# with it only -extension runs at a ppm tolerance change. The fixture's MS2 are ion trap: by analyzer they are
# tagged at 0.5 Da (the flag must change nothing), with -uniform_tolerance at 20 ppm (the flag acts).
#   extension_ppm_stop_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
abs() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")"); }
BIN=$(abs "$1"); IN=$(abs "$2")
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-ext-ppm-stop.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census_out auto -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
PPM="-uniform_tolerance"
# Without -extension the flag changes nothing, by analyzer and at ppm.
run an_def
run an_on -extension_ppm_stop
same an_def an_on "by analyzer, no extension: default vs on"
run ppm0_def $PPM
run ppm0_on $PPM -extension_ppm_stop
same ppm0_def ppm0_on "ppm, no extension: default vs on"
# MS2 tagged at a Da tolerance (ion trap by analyzer) are not affected, with or without -extension_da_stop.
run an6_def -extension 6
run an6_on -extension 6 -extension_ppm_stop
same an6_def an6_on "Da (by analyzer) with -extension 6: default vs on"
run an6_da -extension 6 -extension_da_stop
run an6_both -extension 6 -extension_da_stop -extension_ppm_stop
same an6_da an6_both "Da (by analyzer) with -extension 6 -extension_da_stop: without vs with -extension_ppm_stop"
# At ppm with -extension 6 the stop acts: the output changes and the tags are shorter on average.
run ppm6_def $PPM -extension 6
run ppm6_on $PPM -extension 6 -extension_ppm_stop
cmp -s "$TMP/ppm6_on/t.tsv" "$TMP/ppm6_def/t.tsv" && fail "-extension_ppm_stop changed nothing at ppm with -extension 6"
# -extension_da_stop leaves ppm alone: both flags at ppm = -extension_ppm_stop alone.
run ppm6_both $PPM -extension 6 -extension_ppm_stop -extension_da_stop
same ppm6_on ppm6_both "ppm with -extension 6 -extension_ppm_stop: without vs with -extension_da_stop"
mean() { awk -F'\t' 'FNR == 1 { for (i = 1; i <= NF; i++) if ($i == "length") c = i; next } { s += $c; n++ } END { printf "%.4f", n ? s / n : 0 }' "$1"; }
mon=$(mean "$TMP/ppm6_on/t.tsv"); moff=$(mean "$TMP/ppm6_def/t.tsv")
awk -v a="$mon" -v b="$moff" 'BEGIN { exit !(a < b) }' || fail "mean tag length with the ppm stop ($mon) not below without ($moff)"
# The shortlist recipe (-preset db_reduction, -extension 6): by analyzer (ion trap, Da) the flag changes nothing; at
# ppm it acts; the shortlist header never names it.
DB=$(dirname "$IN")/Ecoli_MS2_small.fasta
[ -s "$DB" ] || fail "no $DB beside the input"
sl() { local d=$TMP/$1; shift; mkdir -p "$d"
  ( cd "$d" && FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -recon_fasta "$DB" -out t.tsv -shortlist_out sl.tsv -preset db_reduction -threads 2 -no_progress "$@" \
      > log 2>&1 ) || { cat "$d/log" >&2; fail "shortlist run $*"; }; }
sl sl_def
sl sl_on -extension_ppm_stop
cmp -s "$TMP/sl_def/t.tsv" "$TMP/sl_on/t.tsv" || fail "shortlist recipe by analyzer (ion trap): -extension_ppm_stop changed the tags"
sl slp_def $PPM
sl slp_on $PPM -extension_ppm_stop
cmp -s "$TMP/slp_def/t.tsv" "$TMP/slp_on/t.tsv" && fail "shortlist recipe at ppm: -extension_ppm_stop changed nothing"
grep -q -- "extension_ppm_stop" "$TMP/sl_def/sl.tsv" "$TMP/slp_def/sl.tsv" && fail "shortlist recipe: the default header names -extension_ppm_stop"
# A flag takes no value.
"$BIN" -in "$IN" -out "$TMP/x.tsv" -extension_ppm_stop maybe -no_progress > "$TMP/bad.log" 2>&1 && fail "-extension_ppm_stop maybe accepted"
echo "extension_ppm_stop_cli_test: no change without -extension or at Da; with the flag at 20 ppm mean tag length $moff -> $mon"
