#!/usr/bin/env bash
# -extension_da_stop (#151; a flag since 1.21): opt-in. Without it (the default) the extension is the extension of 1.19.0 and earlier in every run,
# the shortlist recipe (-preset db_reduction since 1.21) and species detection included (species_orientation_test.sh); on stops extension at a Da
# tolerance only. 1.21: -extension_da_stop on|off was removed (removed_options_cli_test; identity with releases is checked by baseline_identity_test and score_identity_test through
# tools/baseline_compat.sh).
#   extension_da_stop_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
abs() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")"); }
BIN=$(abs "$1"); IN=$(abs "$2")
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-ext-da-stop.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census_out auto -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
PPM="-uniform_tolerance"
DA="-uniform_tolerance -fragment_tolerance 0.5 -fragment_tolerance_unit Da"
# Without -extension the switch changes nothing, at Da and by analyzer.
run an_def
run an_on -extension_da_stop
same an_def an_on "by analyzer, no extension: default vs on"
run da0_def $DA
run da0_on $DA -extension_da_stop
same da0_def da0_on "Da, no extension: default vs on"
# At ppm extension is not affected.
run ppm_def $PPM -extension 6
run ppm_on $PPM -extension 6 -extension_da_stop
same ppm_def ppm_on "ppm with -extension 6: default vs on"
# The default is 1.19.0's extension (an6_def).
run an6_def -extension 6
# Ion-trap MS2 (0.5 Da by analyzer) with -extension 6: on stops earlier. Every
# spectrum's tags are no longer than the default's longest, and on is shorter overall.
run an6_on -extension 6 -extension_da_stop
cmp -s "$TMP/an6_on/t.tsv" "$TMP/an6_def/t.tsv" && fail "-extension_da_stop changed nothing at 0.5 Da with -extension 6"
mean() { awk -F'\t' 'FNR == 1 { for (i = 1; i <= NF; i++) if ($i == "length") c = i; next } { s += $c; n++ } END { printf "%.4f", n ? s / n : 0 }' "$1"; }
mon=$(mean "$TMP/an6_on/t.tsv"); moff=$(mean "$TMP/an6_def/t.tsv")
awk -v a="$mon" -v b="$moff" 'BEGIN { exit !(a < b) }' || fail "mean tag length with the stop ($mon) not below without ($moff)"
awk -F'\t' 'FNR == 1 { for (i = 1; i <= NF; i++) if ($i == "length") c = i; next }
  NR == FNR { if ($c > mx[$1]) mx[$1] = $c; next } $c > mx[$1] { bad++ } END { exit bad > 0 }' \
  "$TMP/an6_def/t.tsv" "$TMP/an6_on/t.tsv" || fail "with the stop a tag is longer than any without it in its spectrum"
# The shortlist recipe (-preset db_reduction's -extension 6 since 1.21, implicit until 1.20; and the app's explicit
# one): the flag acts, and the shortlist header stays 1.19.0's (the default is checked against releases by
# shortlist_cli_test and score_identity_test).
DB=$(dirname "$IN")/Ecoli_MS2_small.fasta
[ -s "$DB" ] || fail "no $DB beside the input"
sl() { local d=$TMP/$1; shift; mkdir -p "$d"
  ( cd "$d" && FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -recon_fasta "$DB" -out t.tsv -shortlist_out sl.tsv -preset db_reduction -threads 2 -no_progress "$@" \
      > log 2>&1 ) || { cat "$d/log" >&2; fail "shortlist run $*"; }; }
sl sl_def
sl sl_on -extension_da_stop
sl sl6_def -extension 6
# (Tags only: the shortlist header names the preset values applied, and -extension 6 given is not one.)
cmp -s "$TMP/sl_def/t.tsv" "$TMP/sl6_def/t.tsv" || fail "shortlist recipe: tags differ with the preset's -extension 6 given"
cmp -s "$TMP/sl_def/t.tsv" "$TMP/sl_on/t.tsv" && fail "shortlist recipe: -extension_da_stop changed nothing"
grep -q -- "-extension_da_stop" "$TMP/sl_def/sl.tsv" && fail "shortlist recipe: the header names -extension_da_stop (1.19.0's header must stay)"
# A flag takes no value: a word after it is refused (1.20's on and off name their replacement: removed_options_cli_test).
"$BIN" -in "$IN" -out "$TMP/x.tsv" -extension_da_stop maybe -no_progress > "$TMP/bad.log" 2>&1 && fail "-extension_da_stop maybe accepted"
echo "extension_da_stop_cli_test: default 1.19.0, no change without -extension or at ppm; with the flag at 0.5 Da mean tag length $moff -> $mon"
