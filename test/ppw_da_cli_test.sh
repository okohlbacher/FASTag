#!/usr/bin/env bash
# -peaks_per_window_da: -peaks_per_window for MS2 tagged at a Da fragment tolerance. The default (-1) follows
# -peaks_per_window, so a run without the option is the run of 1.16.6; a value changes only Da spectra.
#   ppw_da_cli_test.sh <FASTag> <Ecoli_MS2_small.mzML (ion-trap MS2)>
set -u
BIN=$1; IN=$2
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-ppw-da.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { # dir args...
  local d=$TMP/$1; shift; mkdir -p "$d"
  FASTAG_FULL_PRECISION=1 "$BIN" -in "$IN" -out "$d/t.tsv" -qc_out "$d/qc.tsv" -census -threads 2 -no_progress "$@" \
    < /dev/null > "$d/log" 2>&1 || { cat "$d/log" >&2; fail "FASTag $*"; }
}
same() { for f in t.tsv t.census.tsv qc.tsv; do cmp -s "$TMP/$1/$f" "$TMP/$2/$f" || fail "$3: $f differs ($1 vs $2)"; done; }
differ() { cmp -s "$TMP/$1/t.tsv" "$TMP/$2/t.tsv" && fail "$3: tags identical ($1 vs $2)"; return 0; }
"$BIN" --helphelp 2>&1 | grep -qE '^ +-peaks_per_window_da ' || fail "--helphelp does not list -peaks_per_window_da"
"$BIN" -in "$IN" -out "$TMP/x.tsv" -peaks_per_window_da -2 > "$TMP/neg.log" 2>&1
[ $? = 6 ] && grep -q "Invalid integer parameter value '-2' for parameter 'peaks_per_window_da'" "$TMP/neg.log" \
  || { cat "$TMP/neg.log" >&2; fail "-peaks_per_window_da -2 not refused as an illegal parameter"; }
DA=(-tolerance_by_analyzer off -fragment_tolerance 0.5 -fragment_tolerance_unit Da)
# ppm for every MS2: no effect, whatever the value.
run ppm_def -tolerance_by_analyzer off
run ppm_6 -tolerance_by_analyzer off -peaks_per_window_da 6
run ppm_0 -tolerance_by_analyzer off -peaks_per_window_da 0
same ppm_def ppm_6 "ppm, 6"
same ppm_def ppm_0 "ppm, 0"
run ppm_g6 -tolerance_by_analyzer off -peaks_per_window 6
run ppm_g6d10 -tolerance_by_analyzer off -peaks_per_window 6 -peaks_per_window_da 10
same ppm_g6 ppm_g6d10 "ppm keeps -peaks_per_window"
differ ppm_def ppm_g6 "ppm, -peaks_per_window 6"
# Da for every MS2: -1 (the default) = -peaks_per_window; a value = that -peaks_per_window.
run da_def "${DA[@]}"
run da_m1 "${DA[@]}" -peaks_per_window_da -1
run da_10 "${DA[@]}" -peaks_per_window_da 10
same da_def da_m1 "Da, default vs -1"
same da_def da_10 "Da, default vs 10"
run da_6 "${DA[@]}" -peaks_per_window_da 6
run da_g6 "${DA[@]}" -peaks_per_window 6
run da_g6m1 "${DA[@]}" -peaks_per_window 6 -peaks_per_window_da -1
run da_g10d6 "${DA[@]}" -peaks_per_window 10 -peaks_per_window_da 6
same da_6 da_g6 "Da, -peaks_per_window_da 6 vs -peaks_per_window 6"
same da_g6 da_g6m1 "Da, -1 follows -peaks_per_window 6"
same da_6 da_g10d6 "Da, 6 over -peaks_per_window 10"
differ da_def da_6 "Da, 6"
run da_0 "${DA[@]}" -peaks_per_window_da 0
run da_g0 "${DA[@]}" -peaks_per_window 0
same da_0 da_g0 "Da, 0 = -peaks_per_window 0"
# Ion-trap MS2 by analyzer (the fixture's MS2 are ITMS): the same, with the measured complement window.
run an_def
run an_10 -peaks_per_window_da 10
run an_6 -peaks_per_window_da 6
run an_g6 -peaks_per_window 6
same an_def an_10 "by analyzer, default vs 10"
same an_6 an_g6 "by analyzer, 6 vs -peaks_per_window 6"
differ an_def an_6 "by analyzer, 6"
# The complement window a run measures does not depend on it.
w() { grep -E '^(Tolerance by analyzer|Complement tolerance)' "$TMP/$1/log" | grep -vE 'tagged at' ; }
[ -n "$(w an_def)" ] && [ -n "$(w da_def)" ] || fail "no complement window line in the log"
[ "$(w an_def)" = "$(w an_6)" ] || { w an_def >&2; w an_6 >&2; fail "by analyzer: the complement window changed"; }
[ "$(w da_def)" = "$(w da_6)" ] || { w da_def >&2; w da_6 >&2; fail "Da: the complement window changed"; }
# Other readers and paths at a fixed Da tolerance: MGF input, -tag_lengths, c/z.
MGF=${IN%.mzML}.mgf
for mode in mgf lengths cz; do
  case $mode in
    mgf) X=(); I=$MGF ;; lengths) X=(-tag_lengths 3 4); I=$IN ;;
    cz) X=(-ion_series cz); I=$IN ;;
  esac
  [ -f "$I" ] || fail "$mode: input $I missing"
  IN0=$IN; IN=$I
  run ${mode}_def "${DA[@]}" ${X[@]+"${X[@]}"}
  run ${mode}_m1 "${DA[@]}" ${X[@]+"${X[@]}"} -peaks_per_window_da -1
  run ${mode}_6 "${DA[@]}" ${X[@]+"${X[@]}"} -peaks_per_window_da 6
  run ${mode}_g6 "${DA[@]}" ${X[@]+"${X[@]}"} -peaks_per_window 6
  IN=$IN0
  same ${mode}_def ${mode}_m1 "$mode, default vs -1"
  same ${mode}_6 ${mode}_g6 "$mode, 6 vs -peaks_per_window 6"
  differ ${mode}_def ${mode}_6 "$mode, 6"
done
# -out_spectra: -1 named on the command line writes the default run's mzML (no provenance entry); a set value
# is listed. The mzML records -out and -out_spectra, so the runs use names of equal length (same offsets) and
# the comparison masks the names and the file checksum.
run os_aa -out_spectra "$TMP/os_aa.mzML"
run os_bb -out_spectra "$TMP/os_bb.mzML" -peaks_per_window_da -1
run os_cc -out_spectra "$TMP/os_cc.mzML" -peaks_per_window_da 6
mask() { sed -e 's/os_bb/os_aa/g' -e 's|<fileChecksum>[^<]*</fileChecksum>||' "$1"; }
cmp -s <(mask "$TMP/os_aa.mzML") <(mask "$TMP/os_bb.mzML") || fail "-out_spectra: -1 differs from the default"
grep -q 'parameter: peaks_per_window_da' "$TMP/os_aa.mzML" && fail "-out_spectra: the default lists peaks_per_window_da"
grep -q 'parameter: peaks_per_window_da' "$TMP/os_cc.mzML" || fail "-out_spectra: a set value is not listed"
echo "ppw_da_cli_test: ppm unchanged; at Da -1 (default) = -peaks_per_window, a value = that -peaks_per_window (fixed and by analyzer, MGF, -tag_lengths, c/z); window and -out_spectra at -1 unchanged"
