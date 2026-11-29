#!/usr/bin/env bash
# -gaps_da: off (the default since gaps-da) tags MS2 at a Da fragment tolerance
# without gap edges and leaves ppm MS2 alone; on keeps gaps there (1.16.5 and earlier).
#   gaps_da_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
BIN=$1; IN=$2
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-gaps-da.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census -threads 2 -no_progress "$@" \
    > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
# ppm for every MS2: -gaps_da has no effect.
run ppm_def -tolerance_by_analyzer off
run ppm_off -tolerance_by_analyzer off -gaps_da off
same ppm_def ppm_off "ppm"
# Da for every MS2: off = the default = -gaps 0 with -gaps_da on; on has gapped rows.
run da_def -tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da
run da_on  -tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da -gaps_da on
run da_off -tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da -gaps_da off
run da_g0  -tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da -gaps 0 -gaps_da on
same da_def da_off "Da, default vs off"
same da_off da_g0 "Da, off vs -gaps 0"
awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit !g }' "$TMP/da_on/t.tsv" || fail "-gaps_da on has no gapped row"
awk -F'\t' 'NR > 1 && $8 == "1" { g = 1 } END { exit g }' "$TMP/da_off/t.tsv" || fail "-gaps_da off left a gapped row"
# Ion-trap MS2 by analyzer (the fixture's MS2 are ITMS): off = -gaps 0 there too.
run an_off -gaps_da off
run an_g0 -gaps 0 -gaps_da on
run an_def
same an_off an_g0 "by analyzer, off vs -gaps 0"
same an_off an_def "by analyzer, off vs the default"
# ppm with gaps on at Da: -gaps_da on changes nothing at ppm either.
run ppm_on -tolerance_by_analyzer off -gaps_da on
same ppm_def ppm_on "ppm, on"
echo "gaps_da_cli_test: ppm unchanged by -gaps_da; at Da the default = off = -gaps 0 (fixed and by analyzer); on keeps gapped rows"
