#!/usr/bin/env bash
# Gaps at Da: MS2 at a Da fragment tolerance is tagged without gap edges (= -gaps 0);
# ppm MS2 keeps its gaps. (1.21: -gaps_da was removed; its value on, the tagging of
# 1.16.5 and earlier, no longer exists.)
#   gaps_da_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
BIN=$1; IN=$2
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-gaps-da.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census_out auto -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
# ppm for every MS2: gapped rows remain.
run ppm_def -tolerance_by_analyzer off
awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit !g }' "$TMP/ppm_def/t.tsv" || fail "ppm has no gapped row"
# Da for every MS2: the default = -gaps 0, no gapped row.
run da_def -tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da
run da_g0  -tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da -gaps 0
same da_def da_g0 "Da, default vs -gaps 0"
awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit g }' "$TMP/da_def/t.tsv" || fail "Da left a gapped row"
# Ion-trap MS2 by analyzer (the fixture's MS2 are ITMS): the default = -gaps 0 there too.
run an_def
run an_g0 -gaps 0
same an_def an_g0 "by analyzer, default vs -gaps 0"
echo "gaps_da_cli_test: ppm keeps gapped rows; at Da the default = -gaps 0 (fixed and by analyzer)"
