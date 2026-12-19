#!/usr/bin/env bash
# The census (FASTag 1.12 #11 phase A; -census_out auto, the flag -census until 1.20) against the real binary:
#   (a) the tag TSV, and with -fasta/-recon_fasta -recon_out the recon table,
#       are identical with and without the census; no census file without it
#   (b) one census row per MS2 spectrum of the input; the n_reported column
#       sums to the tag TSV rows
#   (c) the spectra with status tagged or placed are the spectra of the tag TSV
#   (d) the placed spectra are a non-empty set equal to the spectra of
#       recon.tsv, and at least one reported spectrum is not placed
#   (e) ms2_processed = the log's "N MS2 spectra" = the statuses other than
#       empty and no_precursor
#   (f) the summary has five fields per line, starts with the run rows, has
#       every status, and ms2_total is empty iff subsampled = 1
#   (g) the MGF twin of the fixture gives the same census but for the index
#       and spectrum columns
#   (h) subsampling on census_edge.mzML (it has an MS1): the rows are exactly
#       the sampled MS2 spectra, computed independently (census_test
#       --sampled-ms2: FASTag's sampleByCount over OpenMS's MS levels)
#   (i) diatracer_like.mzML (precursor only as the isolation target) runs and
#       gets no acquisition-related status
#   (j) census 2: max_len is the longest tag TSV row of the spectrum,
#       best_len <= max_len <= res_cover, both empty iff best_evalue is, and
#       the summary's run row max_tags is the run's -max_tags
#   (k) census 3: res_cover_exact is empty iff best_evalue is, 0 on every
#       row without a -fasta filter (folded lower bound), 0 or 1 with one
#       and 1 on some row (a tag matching one orientation only)
#   -out_spectra lists -census_out only when it is set (the 1.11 parameter list
#   of the compatibility shim holds at defaults)
#   1.21: -census_out <path> or -census_summary_out alone switches the census on
# and the expected status of every census_edge spectrum.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
BIN="$1"
HELPER="$2"   # census_test
IN="$3"       # Ecoli_MS2_small.mzML
MGF="$4"      # Ecoli_MS2_small.mgf
DB="$5"       # Ecoli_MS2_small.fasta
FIX="$6"      # test/fixtures

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-census-cli.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
# 0.3 Da for every spectrum: the Ecoli MS2 are ion trap (filter strings), which
# the per-analyser tolerance would tag at 0.5 Da, and its MGF twin has no analyzer.
ARGS=(-fragment_tolerance 0.3 -fragment_tolerance_unit Da -uniform_tolerance -threads 2)
STATUSES="empty no_precursor no_signal bad_precursor too_few_peaks no_tags filtered placed tagged"
run() { local log="$1"; shift; "$BIN" "$@" >"$log" 2>&1 || { cat "$log" >&2; fail "run failed: $*"; }; }
ms2_in() { grep -c 'name="ms level" value="2"' "$1"; }
rows() { tail -n +2 "$1" | wc -l | tr -d ' '; }
col() { awk -F'\t' -v c="$2" 'NR > 1 { print $c }' "$1"; }   # census column c, data rows
log_ms2() { grep -m1 -E '^[0-9]+ MS2 spectra, [0-9]+ tags' "$1" | awk '{ print $1 }'; }
summary() { awk -F'\t' -v k="$2" '$1 == "census" && $2 == k { print $3; f = 1 } END { if (!f) print "MISSING" }' "$1"; }

# ---- (a) identity, default paths, no file without the census -----------------
mkdir -p "$TMP/off" "$TMP/on"
run "$TMP/off/log" -in "$IN" -out "$TMP/off/tags.tsv" ${ARGS[@]+"${ARGS[@]}"}
run "$TMP/on/log" -in "$IN" -out "$TMP/on/tags.tsv" -census_out auto ${ARGS[@]+"${ARGS[@]}"}
cmp -s "$TMP/off/tags.tsv" "$TMP/on/tags.tsv" || fail "(a) the tag TSV differs with -census_out"
[ "$(ls "$TMP/off")" = "log
tags.tsv" ] || fail "(a) a run without -census wrote $(ls "$TMP/off" | tr '\n' ' ')"
C="$TMP/on/tags.census.tsv"; S="$TMP/on/tags.census_summary.tsv"
[ -s "$C" ] && [ -s "$S" ] || fail "(a) -census did not write tags.census.tsv and tags.census_summary.tsv"
ls -A "$TMP/on" | grep -q '\.part$\|fastag-tmp\|fastag-bak' && fail "(a) a temporary file was left behind"

for mode in fasta recon_fasta; do
  d="$TMP/r_$mode"; mkdir -p "$d/off" "$d/on"
  for w in off on; do
    extra=(); [ $w = on ] && extra=(-census_out "$d/$w/census.tsv" -census_summary_out "$d/$w/summary.tsv")
    run "$d/$w/log" -in "$IN" -out "$d/$w/tags.tsv" -"$mode" "$DB" -recon_out "$d/$w/recon.tsv" -tag_length 4 \
      ${ARGS[@]+"${ARGS[@]}"} ${extra[@]+"${extra[@]}"}
  done
  cmp -s "$d/off/tags.tsv" "$d/on/tags.tsv" || fail "(a) -$mode: the tag TSV differs with -census_out"
  cmp -s "$d/off/recon.tsv" "$d/on/recon.tsv" || fail "(a) -$mode: recon.tsv differs with -census_out"
  [ "$(rows "$d/on/recon.tsv")" -gt 0 ] || fail "(a) -$mode: no placements; (d) would prove nothing"
done

# ---- (b) rows, (c) tagged set, (e) n_ms2, (f) summary -------------------------
check_run() {  # census summary tags log mzML_for_count subsampled [max_tags [res_cover_exact]]
  local c="$1" s="$2" t="$3" l="$4" src="$5" sub="$6" mt="${7:-50}" ex="${8:-0}"
  [ "$(head -1 "$c" | awk -F'\t' '{ print NF }')" = 25 ] || fail "$c: header has not 25 fields"
  awk -F'\t' 'NF != 25 { exit 1 }' "$c" || fail "$c: a row has not 25 fields"
  [ "$(head -1 "$c" | cut -f20-25)" = "$(printf 'tag_cover\tmax_len\tres_cover\tres_cover_exact\ttic\txrea')" ] \
    || fail "(j) $c: census 2/3/4 columns"
  # (l) census 4: tic > 0 and 0 <= xrea < 1 wherever a peak has a positive intensity (n_peaks > 0)
  awk -F'\t' 'NR > 1 && (($7 > 0) != ($24 > 0) || ($7 > 0) != ($25 != "") || ($25 != "" && ($25 < 0 || $25 >= 1))) { exit 1 }' "$c" \
    || fail "(l) $c: tic/xrea inconsistent with n_peaks"
  # (k) census 3
  awk -F'\t' -v ex="$ex" 'NR > 1 && (($15 == "") != ($23 == "") \
               || ($23 != "" && (ex == "0" ? $23 != "0" : ($23 != "0" && $23 != "1")))) { exit 1 }' "$c" \
    || fail "(k) $c: res_cover_exact is not $ex on a row with a best tag (or is set without one)"
  if [ "$ex" = any ]; then
    [ "$(col "$c" 23 | grep -cx 1)" -gt 0 ] || fail "(k) $c: -fasta resolved no orientation"
  fi
  if [ -n "$src" ]; then
    [ "$(rows "$c")" = "$(ms2_in "$src")" ] || fail "(b) $c: $(rows "$c") rows for $(ms2_in "$src") MS2 spectra"
  fi
  local rep; rep=$(col "$c" 14 | awk '{ s += $1 } END { print s + 0 }')
  [ "$rep" = "$(rows "$t")" ] || fail "(b) $c: n_reported sums to $rep, the tag TSV has $(rows "$t") rows"
  awk -F'\t' 'NR > 1 && ($12 == "tagged" || $12 == "placed") { print $2 }' "$c" | sort -u > "$TMP/side.a"
  tail -n +2 "$t" | cut -f1 | sort -u > "$TMP/side.b"
  cmp -s "$TMP/side.a" "$TMP/side.b" || fail "(c) $c: tagged/placed spectra are not the tag TSV's"
  for st in $(col "$c" 12 | sort -u); do
    case " $STATUSES " in *" $st "*) ;; *) fail "$c: unknown status '$st'";; esac
  done
  local proc; proc=$(col "$c" 12 | grep -vcE '^(empty|no_precursor)$')
  [ "$proc" = "$(log_ms2 "$l")" ] || fail "(e) $c: $proc processed rows, the log says $(log_ms2 "$l") MS2 spectra"
  [ "$(summary "$s" ms2_processed)" = "$proc" ] || fail "(e) $s: ms2_processed $(summary "$s" ms2_processed), rows $proc"
  [ "$(summary "$s" ms2_seen)" = "$(rows "$c")" ] || fail "(f) $s: ms2_seen is not the row count"
  awk -F'\t' 'NF != 5 { exit 1 }' "$s" || fail "(f) $s: a line has not five fields"
  [ "$(head -1 "$s")" = "$(printf 'section\tkey\tvalue\tn\tdescription')" ] || fail "(f) $s: header"
  [ "$(sed -n 2p "$s" | cut -f1,2)" = "$(printf 'run\tversion')" ] || fail "(f) $s: does not start with the run rows"
  [ "$(summary "$s" census_version)" = 4 ] || fail "(f) $s: census_version"
  # (j) census 2
  awk -F'\t' 'NR > 1 && $3 > m[$1] { m[$1] = $3 } END { for (k in m) print k "\t" m[k] }' "$t" | sort > "$TMP/side.a"
  awk -F'\t' 'NR > 1 && $21 != "" { print $2 "\t" $21 }' "$c" | sort > "$TMP/side.b"
  cmp -s "$TMP/side.a" "$TMP/side.b" \
    || fail "(j) $c: max_len is not the longest tag TSV row of the spectrum"
  awk -F'\t' 'NR > 1 && (($15 == "") != ($21 == "") || ($15 == "") != ($22 == "") \
               || ($21 != "" && ($21 + 0 < $16 + 0 || $22 + 0 < $21 + 0))) { exit 1 }' "$c" \
    || fail "(j) $c: best_len <= max_len <= res_cover, or the empty fields, do not hold"
  [ "$(awk -F'\t' '$1 == "run" && $2 == "max_tags" { print $3 }' "$s")" = "$mt" ] \
    || fail "(j) $s: run row max_tags is not $mt"
  local sum=0
  for st in $STATUSES; do
    local n; n=$(summary "$s" "count_$st")
    [ "$n" != MISSING ] && [ "$(summary "$s" "share_$st")" != MISSING ] || fail "(f) $s: status $st missing"
    [ "$n" = "$(col "$c" 12 | grep -cx "$st")" ] || fail "(f) $s: count_$st $n does not match the rows"
    sum=$((sum + n))
  done
  [ "$sum" = "$(rows "$c")" ] || fail "(f) $s: the status counts sum to $sum"
  [ "$(summary "$s" subsampled)" = "$sub" ] || fail "(f) $s: subsampled $(summary "$s" subsampled), expected $sub"
  local total; total=$(summary "$s" ms2_total)
  if [ "$sub" = 1 ]; then [ -z "$total" ] || fail "(f) $s: ms2_total '$total' while subsampled"
  else [ "$total" = "$(rows "$c")" ] || fail "(f) $s: ms2_total '$total' without subsampling"; fi
}
check_run "$C" "$S" "$TMP/on/tags.tsv" "$TMP/on/log" "$IN" 0
[ "$(col "$C" 12 | grep -cx tagged)" -gt 0 ] || fail "no tagged spectrum in the fixture; the checks prove nothing"
for mode in fasta recon_fasta; do
  d="$TMP/r_$mode/on"
  ex=0; [ $mode = fasta ] && ex=any
  check_run "$d/census.tsv" "$d/summary.tsv" "$d/tags.tsv" "$d/log" "$IN" 0 50 $ex
done
# (j) with several lengths and extension, max_len and best_len part ways.
mkdir -p "$TMP/ml"
run "$TMP/ml/log" -in "$IN" -out "$TMP/ml/tags.tsv" -census_out auto -tag_length 3 4 -extension 2 -max_tags 7 \
  ${ARGS[@]+"${ARGS[@]}"}
check_run "$TMP/ml/tags.census.tsv" "$TMP/ml/tags.census_summary.tsv" "$TMP/ml/tags.tsv" "$TMP/ml/log" "$IN" 0 7
[ "$(awk -F'\t' 'NR > 1 && $21 != "" && $21 + 0 > $16 + 0' "$TMP/ml/tags.census.tsv" | wc -l)" -gt 0 ] \
  || fail "(j) no spectrum whose longest tag is longer than its best; the max_len check proves nothing"
grep -q $'^run\tmax_tags\t7\t-\t.*at most 14\\.' "$TMP/ml/tags.census_summary.tsv" \
  || fail "(j) the max_tags row does not give the cap over two lengths"

# ---- (d) placed = the spectra of recon.tsv; some reported spectrum unplaced ---
d="$TMP/r_recon_fasta/on"
awk -F'\t' 'NR > 1 && $12 == "placed" { print $2 }' "$d/census.tsv" | sort -u > "$TMP/placed"
tail -n +2 "$d/recon.tsv" | cut -f1 | sort -u > "$TMP/recon_ids"
[ -s "$TMP/placed" ] || fail "(d) no placed spectrum"
cmp -s "$TMP/placed" "$TMP/recon_ids" || fail "(d) the placed spectra are not the spectra of recon.tsv"
[ "$(col "$d/census.tsv" 12 | grep -cx tagged)" -gt 0 ] || fail "(d) every reported spectrum was placed; the precedence is untested"
# Without -recon_out there is no placed status.
col "$C" 12 | grep -qx placed && fail "(d) placed without -recon_out"

# ---- (g) the MGF twin -----------------------------------------------------------
mkdir -p "$TMP/mgf"
run "$TMP/mgf/log" -in "$MGF" -out "$TMP/mgf/tags.tsv" -census_out auto ${ARGS[@]+"${ARGS[@]}"}
cut -f3- "$C" > "$TMP/side.a"
cut -f3- "$TMP/mgf/tags.census.tsv" > "$TMP/side.b"
cmp -s "$TMP/side.a" "$TMP/side.b" || fail "(g) the MGF census differs from the mzML's"
[ "$(rows "$TMP/mgf/tags.census.tsv")" = 139 ] || fail "(g) the MGF census has $(rows "$TMP/mgf/tags.census.tsv") rows"

# ---- census_edge: every status where it belongs --------------------------------
E="$FIX/census_edge.mzML"
mkdir -p "$TMP/edge"
run "$TMP/edge/log" -in "$E" -out "$TMP/edge/tags.tsv" -census_out auto ${ARGS[@]+"${ARGS[@]}"}
EC="$TMP/edge/tags.census.tsv"
check_run "$EC" "$TMP/edge/tags.census_summary.tsv" "$TMP/edge/tags.tsv" "$TMP/edge/log" "$E" 0
got=$(awk -F'\t' 'NR > 1 { print $1 ":" $12 }' "$EC" | tr '\n' ' ')
for want in 1:empty 2:no_precursor 3:bad_precursor 4:too_few_peaks 5:no_signal 6:no_signal; do
  case " $got" in *" $want "*) ;; *) fail "census_edge: expected $want, got $got";; esac
done
awk -F'\t' 'NR > 1 && $1 == 0 { exit 1 }' "$EC" || fail "census_edge: the MS1 has a census row"
for i in 7 8 9 10 11; do
  case " $got" in *" $i:tagged "*|*" $i:no_tags "*) ;; *) fail "census_edge: index $i is not tagged/no_tags ($got)";; esac
done
[ "$(awk -F'\t' '$1 == 9 { print $5 ":" $6 }' "$EC")" = "0:2" ] || fail "census_edge: the charge-less MS2 is not charge_given 0, charge_used 2"
[ "$(summary "$TMP/edge/tags.census_summary.tsv" input_spectra)" = 12 ] || fail "census_edge: input_spectra"
[ "$(summary "$TMP/edge/tags.census_summary.tsv" no_charge)" = 1 ] || fail "census_edge: no_charge"

# ---- (h) subsampling ------------------------------------------------------------
for seed in 1 7; do
  d="$TMP/sub$seed"; mkdir -p "$d"
  run "$d/log" -in "$E" -out "$d/tags.tsv" -census_out auto -subsample 6 -subsample_seed $seed ${ARGS[@]+"${ARGS[@]}"}
  grep -q "Subsampling: tagging 6 of 12 input spectra" "$d/log" || fail "(h) seed $seed: no subsampling line"
  "$HELPER" --sampled-ms2 "$E" 6 $seed > "$d/want" || fail "(h) the census_test helper failed"
  [ -s "$d/want" ] || fail "(h) seed $seed selects no MS2; pick another seed"
  tr -d '\r' < "$d/want" > "$TMP/side.a"
  col "$d/tags.census.tsv" 1 | tr -d '\r' > "$TMP/side.b"
  cmp -s "$TMP/side.a" "$TMP/side.b" || fail "(h) seed $seed: rows $(col "$d/tags.census.tsv" 1 | tr '\n' ' ') are not the sampled MS2 $(tr '\n' ' ' < "$d/want")"
  check_run "$d/tags.census.tsv" "$d/tags.census_summary.tsv" "$d/tags.tsv" "$d/log" "" 1
  [ "$(summary "$d/tags.census_summary.tsv" input_spectra)" = 12 ] || fail "(h) input_spectra"
done
cmp -s "$TMP/sub1/want" "$TMP/sub7/want" && fail "(h) both seeds select the same spectra; the check is weak"

# ---- (i) diatracer_like ---------------------------------------------------------
mkdir -p "$TMP/dia"
run "$TMP/dia/log" -in "$FIX/diatracer_like.mzML" -out "$TMP/dia/tags.tsv" -census_out auto ${ARGS[@]+"${ARGS[@]}"}
check_run "$TMP/dia/tags.census.tsv" "$TMP/dia/tags.census_summary.tsv" "$TMP/dia/tags.tsv" "$TMP/dia/log" \
  "$FIX/diatracer_like.mzML" 0
[ "$(col "$TMP/dia/tags.census.tsv" 12 | grep -cx tagged)" -gt 0 ] || fail "(i) diatracer_like gave no tagged spectrum"

# ---- -out_spectra provenance, as the 1.20 spelling wrote it: the census is the flag -census (true when
# on, unlisted when off); auto is its derived path (unlisted), a path given is listed ----------------------
mkdir -p "$TMP/os"
run "$TMP/os/log0" -in "$IN" -out "$TMP/os/t0.tsv" -out_spectra "$TMP/os/s0.mzML" ${ARGS[@]+"${ARGS[@]}"}
grep -q 'name="parameter: census' "$TMP/os/s0.mzML" && fail "-out_spectra lists a census option at its default"
run "$TMP/os/log1" -in "$IN" -out "$TMP/os/t1.tsv" -out_spectra "$TMP/os/s1.mzML" -census_out auto ${ARGS[@]+"${ARGS[@]}"}
grep -q 'name="parameter: census" type="xsd:string" value="true"' "$TMP/os/s1.mzML" \
  || fail "-out_spectra does not list the census as -census true (its 1.20 spelling)"
grep -q 'name="parameter: census_out"' "$TMP/os/s1.mzML" && fail "-out_spectra lists -census_out auto (1.20: -census, no path)"
grep -q 'name="parameter: census_summary_out"' "$TMP/os/s1.mzML" && fail "-out_spectra lists the unset -census_summary_out"
run "$TMP/os/log2" -in "$IN" -out "$TMP/os/t2.tsv" -out_spectra "$TMP/os/s2.mzML" -census_out "$TMP/os/c.tsv" ${ARGS[@]+"${ARGS[@]}"}
grep -q 'name="parameter: census_out"' "$TMP/os/s2.mzML" || fail "-out_spectra does not list a -census_out path given"
cmp -s "$TMP/os/t0.tsv" "$TMP/os/t1.tsv" || fail "the census changed the tags of an -out_spectra run"

# ---- 1.21 (C1): a census path alone switches the census on; the other path is derived
# from -out (the census tables equal those of -census_out auto) --------------------
mkdir -p "$TMP/orph"
run "$TMP/orph/log" -in "$IN" -out "$TMP/orph/tags.tsv" -census_out "$TMP/orph/c.tsv" ${ARGS[@]+"${ARGS[@]}"}
grep -q -- "is only read for" "$TMP/orph/log" && fail "-census_out alone drew an ignored-option warning"
[ -s "$TMP/orph/c.tsv" ] && [ -s "$TMP/orph/tags.census_summary.tsv" ] \
  || fail "-census_out alone did not write it and tags.census_summary.tsv"
[ ! -e "$TMP/orph/tags.census.tsv" ] || fail "-census_out alone also wrote the derived census path"
cmp -s "$TMP/on/tags.census.tsv" "$TMP/orph/c.tsv" || fail "-census_out <path> wrote another census than -census_out auto"
cmp -s "$TMP/off/tags.tsv" "$TMP/orph/tags.tsv" || fail "-census_out <path> changed the tags"
mkdir -p "$TMP/orphs"
run "$TMP/orphs/log" -in "$IN" -out "$TMP/orphs/tags.tsv" -census_summary_out "$TMP/orphs/s.tsv" ${ARGS[@]+"${ARGS[@]}"}
[ -s "$TMP/orphs/s.tsv" ] && [ -s "$TMP/orphs/tags.census.tsv" ] \
  || fail "-census_summary_out alone did not write it and tags.census.tsv"
cmp -s "$TMP/on/tags.census.tsv" "$TMP/orphs/tags.census.tsv" || fail "-census_summary_out alone wrote another census"
mkdir -p "$TMP/orpha"
run "$TMP/orpha/log" -in "$IN" -out "$TMP/orpha/tags.tsv" -census_summary_out auto ${ARGS[@]+"${ARGS[@]}"}
[ -s "$TMP/orpha/tags.census.tsv" ] && [ -s "$TMP/orpha/tags.census_summary.tsv" ] \
  || fail "-census_summary_out auto did not write both derived census files"

# ---- -census_mirror_check (opt-in): only res_cover, res_cover_exact and the
# summary row mirror_folded may change; a folded row has res_cover_exact 0 and
# a res_cover no larger than before -------------------------------------------
d="$TMP/mirror"; mkdir -p "$d"
run "$d/log" -in "$IN" -out "$d/tags.tsv" -fasta "$DB" -recon_out "$d/recon.tsv" -tag_length 4 \
  -census_out "$d/census.tsv" -census_summary_out "$d/summary.tsv" -census_mirror_check ${ARGS[@]+"${ARGS[@]}"}
r="$TMP/r_fasta/on"
cmp -s "$r/tags.tsv" "$d/tags.tsv" || fail "-census_mirror_check changed the tag TSV"
cmp -s "$r/recon.tsv" "$d/recon.tsv" || fail "-census_mirror_check changed recon.tsv"
cut -f1-21,24- "$r/census.tsv" > "$d/a"; cut -f1-21,24- "$d/census.tsv" > "$d/b"
cmp -s "$d/a" "$d/b" || fail "-census_mirror_check changed a census column other than res_cover and res_cover_exact"
paste "$r/census.tsv" "$d/census.tsv" | awk -F'\t' 'NR > 1 && ($22 != $47 || $23 != $48) && ($48 != "0" || $47 + 0 > $22 + 0) { exit 1 }' \
  || fail "-census_mirror_check: a changed row is not a folded lower bound"
mf=$(summary "$d/summary.tsv" mirror_folded)
case $mf in ''|*[!0-9]*) fail "-census_mirror_check: summary mirror_folded is '$mf'" ;; esac
[ "$(summary "$r/summary.tsv" mirror_folded)" = MISSING ] || fail "the summary has mirror_folded without the switch"
# The fixture has spectra the check folds (11 at these settings, 1d0ee3f0) and
# at least one census row it changes: the switch is exercised, not a no-op.
[ "$mf" -gt 0 ] || fail "-census_mirror_check folded no spectrum of the fixture; the block proves nothing"
cmp -s "$r/census.tsv" "$d/census.tsv" && fail "-census_mirror_check changed no census row of the fixture"
# Without -fasta the switch is not read: a warning, and the census as without it.
run "$d/log2" -in "$IN" -out "$d/nofasta.tsv" -census_out auto -census_mirror_check ${ARGS[@]+"${ARGS[@]}"}
grep -q -- "-census_mirror_check is only read for -census_out with -fasta" "$d/log2" \
  || fail "no warning for -census_mirror_check without -fasta"
cmp -s "$TMP/on/tags.census.tsv" "$d/nofasta.census.tsv" || fail "-census_mirror_check without -fasta changed the census"
cmp -s "$TMP/on/tags.census_summary.tsv" "$d/nofasta.census_summary.tsv" \
  || fail "-census_mirror_check without -fasta changed the census summary"
awk -F'\t' '!($1 == "census" && $2 == "mirror_folded")' "$d/summary.tsv" | cmp -s - "$r/summary.tsv" \
  || fail "-census_mirror_check changed a summary row other than mirror_folded"

echo "census_cli_test: all checks passed"
