#!/usr/bin/env bash
# -gap_groups: off is the default (identity with earlier releases is checked by
# baseline_identity_test and score_identity_test); on keeps isobaric gap spellings
# whole at the 8-spelling budget, which only binds on wide gap windows.
#   gap_groups_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
BIN=$1; IN=$2
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-gap-groups.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
DA="-tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da"
# The default is off: identical at ppm, by analyzer and at Da with gaps.
run ppm_def -tolerance_by_analyzer off
run ppm_off -tolerance_by_analyzer off -gap_groups off
same ppm_def ppm_off "ppm, default vs off"
run an_def
run an_off -gap_groups off
same an_def an_off "by analyzer, default vs off"
run da_def $DA -gaps_da on
run da_off $DA -gaps_da on -gap_groups off
same da_def da_off "Da with gaps, default vs off"
# Without gap edges (Da, -gaps_da off) on has nothing to change.
run nog_def $DA
run nog_on $DA -gap_groups on
same nog_def nog_on "Da without gaps, on"
# At 0.5 Da with gaps the budget binds: on changes the output and still runs clean.
run da_on $DA -gaps_da on -gap_groups on
cmp -s "$TMP/da_off/t.tsv" "$TMP/da_on/t.tsv" && fail "-gap_groups on changed nothing at 0.5 Da with gaps"
# Not only E-values: on spells tags off does not (spectrum, tag) -- the kept isobaric partners.
awk -F'\t' 'FNR == 1 { next } NR == FNR { k[$1 "\t" $2] = 1; next } !(($1 "\t" $2) in k) { n++ } END { exit !(n > 0) }' \
  "$TMP/da_off/t.tsv" "$TMP/da_on/t.tsv" || fail "-gap_groups on added no new tag at 0.5 Da with gaps"
echo "gap_groups_cli_test: off = default (ppm, by analyzer, Da); on is a no-op without gaps and changes 0.5 Da gapped runs"
