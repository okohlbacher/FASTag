#!/usr/bin/env bash
# -extension_da_stop (#151): on is the default and changes only -extension runs
# on MS2 tagged at a Da tolerance; off is the extension of 1.19.0 and earlier
# (identity with releases is checked by baseline_identity_test and
# score_identity_test through tools/baseline_compat.sh).
#   extension_da_stop_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
abs() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")"); }
BIN=$(abs "$1"); IN=$(abs "$2")
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-ext-da-stop.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
PPM="-tolerance_by_analyzer off"
DA="-tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da"
# Without -extension the switch changes nothing, at Da and by analyzer (the default output).
run an_def
run an_off -extension_da_stop off
same an_def an_off "by analyzer, no extension: default vs off"
run da0_on $DA
run da0_off $DA -extension_da_stop off
same da0_on da0_off "Da, no extension: on vs off"
# At ppm extension is not affected.
run ppm_on $PPM -extension 6
run ppm_off $PPM -extension 6 -extension_da_stop off
same ppm_on ppm_off "ppm with -extension 6: on vs off"
# The default is on.
run an6_def -extension 6
run an6_on -extension 6 -extension_da_stop on
same an6_def an6_on "by analyzer with -extension 6: default vs on"
# Ion-trap MS2 (0.5 Da by analyzer) with -extension 6: on stops earlier. Every
# spectrum's tags are no longer than off's longest, and on is shorter overall.
run an6_off -extension 6 -extension_da_stop off
cmp -s "$TMP/an6_on/t.tsv" "$TMP/an6_off/t.tsv" && fail "-extension_da_stop changed nothing at 0.5 Da with -extension 6"
mean() { awk -F'\t' 'FNR == 1 { for (i = 1; i <= NF; i++) if ($i == "length") c = i; next } { s += $c; n++ } END { printf "%.4f", n ? s / n : 0 }' "$1"; }
mon=$(mean "$TMP/an6_on/t.tsv"); moff=$(mean "$TMP/an6_off/t.tsv")
awk -v a="$mon" -v b="$moff" 'BEGIN { exit !(a < b) }' || fail "mean tag length with the stop ($mon) not below without ($moff)"
awk -F'\t' 'FNR == 1 { for (i = 1; i <= NF; i++) if ($i == "length") c = i; next }
  NR == FNR { if ($c > mx[$1]) mx[$1] = $c; next } $c > mx[$1] { bad++ } END { exit bad > 0 }' \
  "$TMP/an6_off/t.tsv" "$TMP/an6_on/t.tsv" || fail "with the stop a tag is longer than any without it in its spectrum"
# A shortlist run with the recipe defaults keeps the extension of 1.19.0 (off) unless the option is given (-species too:
# species_orientation_test.sh):
# its tags and shortlist equal an explicit off, and an explicit on still acts.
DB=$(dirname "$IN")/Ecoli_MS2_small.fasta
[ -s "$DB" ] || fail "no $DB beside the input"
sl() { local d=$TMP/$1; shift; mkdir -p "$d"
  ( cd "$d" && FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -recon_fasta "$DB" -out t.tsv -shortlist_out sl.tsv -threads 2 -no_progress "$@" \
      > log 2>&1 ) || { cat "$d/log" >&2; fail "shortlist run $*"; }; }
sl sl_def
sl sl_off -extension_da_stop off
sl sl_on -extension_da_stop on
for f in t.tsv sl.tsv; do
  cmp -s "$TMP/sl_def/$f" "$TMP/sl_off/$f" || fail "shortlist recipe: $f differs from an explicit -extension_da_stop off"
done
cmp -s "$TMP/sl_def/t.tsv" "$TMP/sl_on/t.tsv" && fail "shortlist recipe: an explicit -extension_da_stop on changed nothing"
# The same with the recipe's -extension 6 given, as the app's Database reduction sends it.
sl sl6_def -extension 6
sl sl6_off -extension 6 -extension_da_stop off
for f in t.tsv sl.tsv; do
  cmp -s "$TMP/sl6_def/$f" "$TMP/sl6_off/$f" || fail "shortlist recipe with -extension 6: $f differs from an explicit -extension_da_stop off"
done
grep -q -- "-extension_da_stop" "$TMP/sl_def/sl.tsv" && fail "shortlist recipe: the header names -extension_da_stop (1.19.0's header must stay)"
# A value other than on/off is refused.
"$BIN" -in "$IN" -out "$TMP/x.tsv" -extension_da_stop maybe -no_progress > "$TMP/bad.log" 2>&1 && fail "-extension_da_stop maybe accepted"
echo "extension_da_stop_cli_test: no change without -extension, at ppm or in a recipe shortlist run; default on; at 0.5 Da mean tag length $moff -> $mon"
