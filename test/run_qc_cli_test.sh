#!/usr/bin/env bash
# -qc_out (FASTag 1.16, item 2) against the real binary:
#   (a) the tag TSV is identical with and without -qc_out; no QC file without it
#   (b) the synthetic run run_qc_test writes: every fact `run_qc_test --expect`
#       names (counts per MS level and analyser, analyser source, charges,
#       stated MS2 resolution, reporter assessability and compatible kits,
#       redundancy) and the MS1 resolution measured within 3% of R = 50000
#   (c) the same QC file with -threads 1 and -threads 4 (synthetic, fixture)
#   (d) tag yield is the census's: MS2 rows with best_evalue <= 0.01 over the
#       census rows, on the vendored fixture
#   (e) the fixture's MS level counts equal its "ms level" cvParams
#   (f) MGF input: written; every MS2 counted, analyser class unknown
#   (g) five fields per line; the run rows first, then section qc
#   (i) the kit call reads the label mass of the tag ends: with a Da
#       tolerance no label call (low_resolution), at 10 ppm too few tags;
#       either way reporters_only, never "no tag ends were counted"
#   (j) -qc_psm_calibration with a v1 table (no p_sparse): its seven rows only
#       with the option (every other row and the tag TSV unchanged), the
#       two-bin value and interval from ms2_tagged_e001 and the table's ITMS
#       class, n/a for MGF and for a table without a needed column; a table
#       with a UTF-8 BOM or a whitespace-only line: n/a as before, the
#       warning names the cause, the report does not
#   (k) -qc_psm_calibration with a v2 table: v1's seven rows then five more
#       (every other row and the tag TSV unchanged); the near-empty count and
#       the three-bin number from the census (n_peaks < 15, best_evalue <=
#       0.01); a tag-yield limit the fixture passes, one it misses (a QC
#       failure), and a table without limits
#   (l) -qc_psm_calibration with a table tools/psm_anchor.py made from the
#       census and a list of "identified" scans: the rates are those of the
#       list, the estimate follows them; refusals (no match, too few spectra)
#       (skipped without python3)
#   (h) run metadata: the fixture's instrument model, serial number
#       (MS:1000529) and run startTimeStamp; MGF: all three n/a
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
BIN="$1"
HELPER="$2"   # run_qc_test
IN="$3"       # Ecoli_MS2_small.mzML
MGF="$4"      # Ecoli_MS2_small.mgf

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-qc-cli.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { local log="$1"; shift; "$BIN" "$@" >"$log" 2>&1 || { cat "$log" >&2; fail "run failed: $*"; }; }
# \r stripped: on Windows the QC file and the Python-written expectations end lines in CRLF.
qcv() { awk -F'\t' -v k="$2" '{ sub(/\r$/, "") } $1 == "qc" && $2 == k { print $3; f = 1 } END { if (!f) print "MISSING" }' "$1"; }
qcd() { awk -F'\t' -v k="$2" '{ sub(/\r$/, "") } $1 == "qc" && $2 == k { print $5 }' "$1"; }
LOOSE=(-fragment_tolerance 0.3 -fragment_tolerance_unit Da)
TIGHT=(-fragment_tolerance 0.02 -fragment_tolerance_unit Da)

# ---- (a) identity ---------------------------------------------------------------
mkdir -p "$TMP/off" "$TMP/on"
run "$TMP/off/log" -in "$IN" -out "$TMP/off/tags.tsv" "${LOOSE[@]}" -threads 2
run "$TMP/on/log" -in "$IN" -out "$TMP/on/tags.tsv" "${LOOSE[@]}" -threads 2 -qc_out "$TMP/on/qc.tsv"
cmp -s "$TMP/off/tags.tsv" "$TMP/on/tags.tsv" || fail "(a) the tag TSV differs with -qc_out"
[ "$(ls "$TMP/off")" = "log
tags.tsv" ] || fail "(a) a run without -qc_out wrote $(ls "$TMP/off" | tr '\n' ' ')"
[ -s "$TMP/on/qc.tsv" ] || fail "(a) no QC file"

# ---- (g) format -------------------------------------------------------------------
awk -F'\t' 'NF != 5 { bad = 1 } END { exit bad }' "$TMP/on/qc.tsv" || fail "(g) a line without five fields"
first=$(awk -F'\t' 'NR == 2 { print $1 }' "$TMP/on/qc.tsv")
[ "$first" = "run" ] || fail "(g) the first section is '$first', not run"
[ "$(qcv "$TMP/on/qc.tsv" qc_version)" = "5" ] || fail "(g) qc_version"

# ---- (h) run metadata ---------------------------------------------------------------
serial=$(grep -m1 -o 'accession="MS:1000529" name="instrument serial number" value="[^"]*"' "$IN" | sed 's/.*value="//; s/"$//')
stamp=$(grep -m1 -o '<run [^>]*startTimeStamp="[^"]*"' "$IN" | sed 's/.*startTimeStamp="//; s/"$//')
[ -n "$serial" ] && [ -n "$stamp" ] || fail "(h) the fixture has no serial number or startTimeStamp"
[ "$(qcv "$TMP/on/qc.tsv" instrument_model)" = "LTQ Orbitrap XL" ] || fail "(h) instrument_model $(qcv "$TMP/on/qc.tsv" instrument_model)"
[ "$(qcv "$TMP/on/qc.tsv" instrument_serial_number)" = "$serial" ] || fail "(h) instrument_serial_number $(qcv "$TMP/on/qc.tsv" instrument_serial_number) != $serial"
[ "$(qcv "$TMP/on/qc.tsv" start_timestamp)" = "$stamp" ] || fail "(h) start_timestamp $(qcv "$TMP/on/qc.tsv" start_timestamp) != $stamp"

# ---- (e) fixture counts against its own cvParams ----------------------------------
ms1=$(grep -c 'name="ms level" value="1"' "$IN")
ms2=$(grep -c 'name="ms level" value="2"' "$IN")
[ "$(qcv "$TMP/on/qc.tsv" count_ms1)" = "$ms1" ] || fail "(e) count_ms1 $(qcv "$TMP/on/qc.tsv" count_ms1) != $ms1"
[ "$(qcv "$TMP/on/qc.tsv" count_ms2)" = "$ms2" ] || fail "(e) count_ms2 $(qcv "$TMP/on/qc.tsv" count_ms2) != $ms2"

# ---- (d) tag yield is the census's ------------------------------------------------
run "$TMP/on/clog" -in "$IN" -out "$TMP/on/c.tsv" "${LOOSE[@]}" -threads 2 -census_out auto -qc_out "$TMP/on/qc2.tsv"
cmp -s "$TMP/on/qc.tsv" "$TMP/on/qc2.tsv" || fail "(d) -census_out changes the QC file"
read -r cen_n cen_t < <(awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; ++i) if ($i == "best_evalue") c = i; next }
  { ++n; if ($c != "" && $c + 0 <= 0.01) ++t } END { print n, t + 0 }' "$TMP/on/c.census.tsv")
[ "$(qcv "$TMP/on/qc.tsv" ms2_tagged_e001)" = "$cen_t" ] || fail "(d) ms2_tagged_e001 $(qcv "$TMP/on/qc.tsv" ms2_tagged_e001) != census $cen_t"
[ "$cen_t" -gt 0 ] || fail "(d) the fixture has no tag at E <= 0.01"
[ "$cen_n" = "$ms2" ] || fail "(d) census rows $cen_n != MS2 $ms2"

# ---- (c) threads (fixture) ---------------------------------------------------------
run "$TMP/on/t1" -in "$IN" -out "$TMP/on/t1.tsv" "${LOOSE[@]}" -threads 1 -qc_out "$TMP/on/qc_t1.tsv"
run "$TMP/on/t4" -in "$IN" -out "$TMP/on/t4.tsv" "${LOOSE[@]}" -threads 4 -qc_out "$TMP/on/qc_t4.tsv"
cmp -s "$TMP/on/qc_t1.tsv" "$TMP/on/qc_t4.tsv" || fail "(c) fixture: QC differs between 1 and 4 threads"
cmp -s "$TMP/on/qc.tsv" "$TMP/on/qc_t1.tsv" || fail "(c) fixture: QC differs between 2 and 1 threads"

# ---- (b) the synthetic run ----------------------------------------------------------
SYN="$TMP/synthetic.mzML"
"$HELPER" --write-mzml "$SYN" || fail "(b) cannot write the synthetic run"
run "$TMP/s1" -in "$SYN" -out "$TMP/s1.tsv" "${TIGHT[@]}" -threads 1 -qc_out "$TMP/sqc1.tsv"
run "$TMP/s4" -in "$SYN" -out "$TMP/s4.tsv" "${TIGHT[@]}" -threads 4 -qc_out "$TMP/sqc4.tsv"
cmp -s "$TMP/sqc1.tsv" "$TMP/sqc4.tsv" || fail "(c) synthetic: QC differs between 1 and 4 threads"
Q="$TMP/sqc1.tsv"
in_clusters=
while read -r key want; do
  want=${want%$'\r'}
  case "$key" in
    resolution_FTMS_ms1)
      got=$(qcv "$Q" resolution_FTMS_ms1)
      awk -v g="$got" -v w="$want" 'BEGIN { exit !(g + 0 > 0 && (g - w) / w < 0.03 && (w - g) / w < 0.03) }' \
        || fail "(b) resolution_FTMS_ms1 $got, not within 3% of $want"
      [ "$(qcv "$Q" resolution_source_FTMS_ms1)" = "measured" ] || fail "(b) MS1 resolution not measured";;
    redundancy_in_clusters) in_clusters=$want;;
    *) got=$(qcv "$Q" "$key"); [ "$got" = "$want" ] || fail "(b) $key = $got, expected $want";;
  esac
done < <("$HELPER" --expect)
red_n=$(qcv "$Q" redundancy_ms2)
want_share=$(awk -v a="$in_clusters" -v b="$red_n" 'BEGIN { printf "%.4f", a / b }')
[ "$(qcv "$Q" redundancy_share)" = "$want_share" ] || fail "(b) redundancy_share $(qcv "$Q" redundancy_share) != $want_share"
[ "$(qcv "$Q" reporter_tmt10plex)" = "present" ] || fail "(b) TMT10 not present"
[ "$(qcv "$Q" reporter_tmt6plex)" = "absent" ] || fail "(b) TMT6 not absent"
[ "$(qcv "$Q" reporter_itraq4plex)" = "absent" ] || fail "(b) iTRAQ4 not absent"
[ "$(qcv "$Q" resolution_measured_FTMS_ms2)" = "n/a" ] || fail "(b) centroided MS2 resolution is not n/a"

# ---- (i) the label evidence reaches the kit call ----------------------------------
qcd "$Q" reporter_family_evidence | grep -q "fragment tolerance is in Da" \
  || fail "(i) Da run: $(qcd "$Q" reporter_family_evidence)"
run "$TMP/sp" -in "$SYN" -out "$TMP/sp.tsv" -fragment_tolerance 10 -fragment_tolerance_unit ppm -threads 2 -qc_out "$TMP/sqcp.tsv"
[ "$(qcv "$TMP/sqcp.tsv" reporter_family_evidence)" = "reporters_only" ] || fail "(i) ppm run evidence"
qcd "$TMP/sqcp.tsv" reporter_family_evidence | grep -q "too few tag ends" \
  || fail "(i) ppm run: $(qcd "$TMP/sqcp.tsv" reporter_family_evidence)"

# ---- (f) MGF ------------------------------------------------------------------------
run "$TMP/m" -in "$MGF" -out "$TMP/m.tsv" "${LOOSE[@]}" -threads 2 -qc_out "$TMP/mqc.tsv"
n_mgf=$(grep -c '^BEGIN IONS' "$MGF")
[ "$(qcv "$TMP/mqc.tsv" count_ms2)" = "$n_mgf" ] || fail "(f) MGF count_ms2 $(qcv "$TMP/mqc.tsv" count_ms2) != $n_mgf"
[ "$(qcv "$TMP/mqc.tsv" count_ms2_unknown)" = "$n_mgf" ] || fail "(f) MGF MS2 not of unknown analyser"
for k in instrument_model instrument_serial_number start_timestamp; do
  [ "$(qcv "$TMP/mqc.tsv" $k)" = "n/a" ] || fail "(h) MGF $k is $(qcv "$TMP/mqc.tsv" $k), not n/a"
done

# ---- (j) -qc_psm_calibration, a v1 table: the rows only with the option, the two-bin value from ms2_tagged_e001 ----
# (1.21: -qc_psm_estimate and -qc_psm_estimate_v2, the shipped calibrations, were removed; removed_options_cli_test
# checks the refusal. The tables below are given with -qc_psm_calibration.)
grep -q '^qc.psm_estimate' "$TMP/on/qc.tsv" && fail "(j) psm_estimate rows without -qc_psm_calibration"
printf '# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' > "$TMP/v1.tsv"
run "$TMP/on/psm" -in "$IN" -out "$TMP/on/psm.tsv" "${LOOSE[@]}" -threads 2 -qc_out "$TMP/on/qcpsm.tsv" -qc_psm_calibration "$TMP/v1.tsv"
awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 !~ /^psm_estimate/ { print }' "$TMP/on/qcpsm.tsv" > "$TMP/on/qcpsm.rest"
awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" { print }' "$TMP/on/qc.tsv" > "$TMP/on/qc.rest"
cmp -s "$TMP/on/qc.rest" "$TMP/on/qcpsm.rest" || fail "(j) the other rows change with -qc_psm_calibration"
cmp -s "$TMP/on/tags.tsv" "$TMP/on/psm.tsv" || fail "(j) the tag TSV changes with -qc_psm_calibration"
keys=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 ~ /^psm_estimate/ { printf "%s ", $2 }' "$TMP/on/qcpsm.tsv")
[ "$keys" = "psm_estimate_class psm_estimate psm_estimate_low psm_estimate_high psm_estimate_fraction psm_estimate_calibration psm_estimate_validated " ] \
  || fail "(j) rows: $keys"
[ "$(qcv "$TMP/on/qcpsm.tsv" psm_estimate_class)" = ITMS ] || fail "(j) class $(qcv "$TMP/on/qcpsm.tsv" psm_estimate_class)"
[ "$(qcv "$TMP/on/qcpsm.tsv" psm_estimate_validated)" = 0 ] || fail "(j) validated"
[ "$(qcv "$TMP/on/qcpsm.tsv" psm_estimate_calibration)" = test-v1 ] || fail "(j) calibration version"
t=$(qcv "$TMP/on/qcpsm.tsv" ms2_tagged_e001)
n=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 == "tag_yield" { print $4 }' "$TMP/on/qcpsm.tsv")
for k in psm_estimate psm_estimate_low psm_estimate_high psm_estimate_fraction; do
  got=$(qcv "$TMP/on/qcpsm.tsv" $k)
  awk -v k=$k -v g="$got" -v t="$t" -v n="$n" 'BEGIN { e = t * 0.5 + (n - t) * 0.1
    w = k == "psm_estimate" ? e : k == "psm_estimate_low" ? e / 2 : k == "psm_estimate_high" ? e * 2 : e / n
    exit !(g + 0 > 0 && (g - w) / w < 1e-9 && (w - g) / w < 1e-9) }' || fail "(j) $k = $got (tagged $t of $n)"
done
# MGF: the analyser class is unknown, so no estimate; a table without a needed column is reported, not fatal.
run "$TMP/m2" -in "$MGF" -out "$TMP/m2.tsv" "${LOOSE[@]}" -threads 2 -qc_out "$TMP/mqcpsm.tsv" -qc_psm_calibration "$TMP/v1.tsv"
[ "$(qcv "$TMP/mqcpsm.tsv" psm_estimate)" = n/a ] || fail "(j) MGF estimate $(qcv "$TMP/mqcpsm.tsv" psm_estimate)"
printf 'class\tp_tagged\tfactor\tvalidated\nITMS\t0.5\t2\t0\n' > "$TMP/nocol.tsv"
"$BIN" -in "$IN" -out "$TMP/nd.tsv" "${LOOSE[@]}" -qc_out "$TMP/ndqc.tsv" -qc_psm_calibration "$TMP/nocol.tsv" > "$TMP/nd.log" 2>&1 \
  || { cat "$TMP/nd.log" >&2; fail "(j) an unreadable calibration table made the run fail"; }
qcd "$TMP/ndqc.tsv" psm_estimate | grep -q "calibration table could not be read (.*no column p_untagged)" \
  || fail "(j) table without p_untagged: $(qcd "$TMP/ndqc.tsv" psm_estimate)"
# A table saved with a UTF-8 BOM, or with a line of only spaces, fails as before (the report is the one of a table
# failing with the same error); only the warning on stderr names the cause (#210 review).
printf '\357\273\277# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' > "$TMP/cal.tsv"
"$BIN" -in "$IN" -out "$TMP/bom.tsv" "${LOOSE[@]}" -qc_out "$TMP/bomqc.tsv" -qc_psm_calibration "$TMP/cal.tsv" > "$TMP/bom.log" 2>&1 \
  || { cat "$TMP/bom.log" >&2; fail "(j) a BOM table made the run fail"; }
# (the BOM hides the version line too: the BOM'd line is read as the header, so no version is read)
printf 'klass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' > "$TMP/cal.tsv"
"$BIN" -in "$IN" -out "$TMP/kl.tsv" "${LOOSE[@]}" -qc_out "$TMP/klqc.tsv" -qc_psm_calibration "$TMP/cal.tsv" > "$TMP/kl.log" 2>&1 \
  || { cat "$TMP/kl.log" >&2; fail "(j) a table without class made the run fail"; }
awk -F'\t' '$1 == "qc"' "$TMP/bomqc.tsv" > "$TMP/bomqc.rest"
awk -F'\t' '$1 == "qc"' "$TMP/klqc.tsv" > "$TMP/klqc.rest"
grep -q 'no column class' "$TMP/bomqc.rest" && cmp -s "$TMP/bomqc.rest" "$TMP/klqc.rest" \
  || fail "(j) the BOM table's report differs from a table failing the same way"
grep -q 'Likely cause: .*byte-order mark' "$TMP/bom.log" || fail "(j) the warning does not name the BOM"
grep -q 'Likely cause' "$TMP/kl.log" && fail "(j) a hint without a BOM"
grep -q 'byte-order' "$TMP/bomqc.tsv" && fail "(j) the hint reached the report"
printf '# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\n  \nITMS\t0.5\t0.1\t2\t0\n' > "$TMP/ws.tsv"
"$BIN" -in "$IN" -out "$TMP/ws.out" "${LOOSE[@]}" -qc_out "$TMP/wsqc.tsv" -qc_psm_calibration "$TMP/ws.tsv" > "$TMP/ws.log" 2>&1 \
  || { cat "$TMP/ws.log" >&2; fail "(j) a whitespace line made the run fail"; }
[ "$(qcv "$TMP/wsqc.tsv" psm_estimate)" = n/a ] || fail "(j) whitespace line: estimate $(qcv "$TMP/wsqc.tsv" psm_estimate)"
grep -q 'Likely cause: .*line 3 holds only spaces or tabs' "$TMP/ws.log" || fail "(j) the warning does not name line 3"
grep -q 'spaces or tabs' "$TMP/wsqc.tsv" && fail "(j) the whitespace hint reached the report"

# ---- (k) -qc_psm_calibration, a v2 table: three bins and the QC check --------------------
# A tag-yield limit the fixture passes: the number is given.
printf '# version: test-v2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\tmin_tag_yield\nITMS\t0.5\t0.1\t0\t15\t2\t0\t0.001\n' > "$TMP/v2pass.tsv"
run "$TMP/on/psm2" -in "$IN" -out "$TMP/on/psm2.tsv" "${LOOSE[@]}" -threads 2 -qc_out "$TMP/on/qcpsm2.tsv" -qc_psm_calibration "$TMP/v2pass.tsv"
awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 !~ /^psm_estimate/ { print }' "$TMP/on/qcpsm2.tsv" > "$TMP/on/qcpsm2.rest"
cmp -s "$TMP/on/qc.rest" "$TMP/on/qcpsm2.rest" || fail "(k) the other rows change with a v2 -qc_psm_calibration"
cmp -s "$TMP/on/tags.tsv" "$TMP/on/psm2.tsv" || fail "(k) the tag TSV changes with a v2 -qc_psm_calibration"
keys=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 ~ /^psm_estimate/ { printf "%s ", $2 }' "$TMP/on/qcpsm2.tsv")
[ "$keys" = "psm_estimate_class psm_estimate psm_estimate_low psm_estimate_high psm_estimate_fraction psm_estimate_calibration psm_estimate_validated psm_estimate_model psm_estimate_sparse_ms2 psm_estimate_qc psm_estimate_qc_reasons psm_estimate_unflagged " ] \
  || fail "(k) rows: $keys"
[ "$(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_model)" = v2 ] || fail "(k) model"
[ "$(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_calibration)" = test-v2 ] || fail "(k) calibration version"
# The census of the same run: near-empty = n_peaks < 15; tagged = best_evalue <= 0.01.
read -r c_n c_t c_s c_st < <(awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; ++i) { if ($i == "n_peaks") p = i; if ($i == "best_evalue") b = i }; next }
  { ++n; t = ($b != "" && $b + 0 <= 0.01); tg += t; if ($p + 0 < 15) { ++s; st += t } } END { print n, tg + 0, s + 0, st + 0 }' "$TMP/on/c.census.tsv")
[ "$(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_sparse_ms2)" = "$c_s" ] || fail "(k) sparse $(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_sparse_ms2) != census $c_s"
got=$(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_unflagged)
awk -v g="$got" -v n="$c_n" -v t="$c_t" -v s="$c_s" -v st="$c_st" 'BEGIN { w = s * 0 + (t - st) * 0.5 + (n - t - s + st) * 0.1
  exit !(g + 0 > 0 && (g - w) / w < 1e-9 && (w - g) / w < 1e-9) }' || fail "(k) unflagged $got (n $c_n tagged $c_t sparse $c_s/$c_st)"
[ "$(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_qc)" = pass ] || fail "(k) qc $(qcv "$TMP/on/qcpsm2.tsv" psm_estimate_qc): $(qcd "$TMP/on/qcpsm2.tsv" psm_estimate_qc)"
[ "$(qcv "$TMP/on/qcpsm2.tsv" psm_estimate)" = "$got" ] || fail "(k) pass: estimate != unflagged"
qcd "$TMP/on/qcpsm2.tsv" psm_estimate_qc | grep -q "checked: low_tag_yield)" || fail "(k) pass text: $(qcd "$TMP/on/qcpsm2.tsv" psm_estimate_qc)"
# A table whose tag-yield limit the fixture misses: qc_failure, the number kept apart.
printf '# version: test-ty\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\tmin_tag_yield\nITMS\t0.5\t0.1\t0\t15\t2\t0\t0.999\n' > "$TMP/v2ty.tsv"
run "$TMP/v2t" -in "$IN" -out "$TMP/v2t.tsv" "${LOOSE[@]}" -qc_out "$TMP/v2tqc.tsv" -qc_psm_calibration "$TMP/v2ty.tsv"
[ "$(qcv "$TMP/v2tqc.tsv" psm_estimate_qc)" = qc_failure ] || fail "(k) qc $(qcv "$TMP/v2tqc.tsv" psm_estimate_qc)"
for k in psm_estimate psm_estimate_low psm_estimate_high psm_estimate_fraction; do
  [ "$(qcv "$TMP/v2tqc.tsv" $k)" = qc_failure ] || fail "(k) $k = $(qcv "$TMP/v2tqc.tsv" $k) on a QC failure"
done
[ "$(qcv "$TMP/v2tqc.tsv" psm_estimate_qc_reasons)" = low_tag_yield ] || fail "(k) reasons $(qcv "$TMP/v2tqc.tsv" psm_estimate_qc_reasons)"
qcv "$TMP/v2tqc.tsv" psm_estimate_unflagged | grep -q '^[0-9]' || fail "(k) unflagged on a QC failure"
# A v2 table without limits: the run passes and the numbers are given.
printf '# version: test-v2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\nITMS\t0.5\t0.1\t0\t15\t2\t0\n' > "$TMP/v2nolim.tsv"
run "$TMP/v2n" -in "$IN" -out "$TMP/v2n.tsv" "${LOOSE[@]}" -qc_out "$TMP/v2nqc.tsv" -qc_psm_calibration "$TMP/v2nolim.tsv"
[ "$(qcv "$TMP/v2nqc.tsv" psm_estimate_qc)" = pass ] || fail "(k) no limits: $(qcv "$TMP/v2nqc.tsv" psm_estimate_qc)"
[ "$(qcv "$TMP/v2nqc.tsv" psm_estimate_qc_reasons)" = none ] || fail "(k) no limits: reasons"
[ "$(qcv "$TMP/v2nqc.tsv" psm_estimate)" = "$(qcv "$TMP/v2nqc.tsv" psm_estimate_unflagged)" ] || fail "(k) pass: estimate != unflagged"
awk -v g="$(qcv "$TMP/v2nqc.tsv" psm_estimate)" -v n="$c_n" -v t="$c_t" -v s="$c_s" -v st="$c_st" 'BEGIN { w = (t - st) * 0.5 + (n - t - s + st) * 0.1
  exit !(g + 0 > 0 && (g - w) / w < 1e-9 && (w - g) / w < 1e-9) }' || fail "(k) test table estimate $(qcv "$TMP/v2nqc.tsv" psm_estimate)"
# The pass text names the limits checked; a table without limits says none was.
qcd "$TMP/v2nqc.tsv" psm_estimate_qc | grep -q "No QC limit was checked" || fail "(k) pass text: $(qcd "$TMP/v2nqc.tsv" psm_estimate_qc)"
# (1.21: the v1/v2 table-name checks went with the two flags: the table's columns decide.)

# ---- (l) an anchored table (tools/psm_anchor.py) through -qc_psm_calibration ------------------
PY=${FASTAG_PYTHON:-python3}
if command -v "$PY" >/dev/null 2>&1; then
  SRC="$(cd "$(dirname "$0")/.." && pwd)"
  # "Identified": every tagged MS2 with an even scan number, and the untagged ones with a scan number divisible by 5.
  awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; ++i) { if ($i == "spectrum") sp = i; if ($i == "best_evalue") b = i }; print "scan"; next }
    { match($sp, /scan=[0-9]+/); k = substr($sp, RSTART + 5, RLENGTH - 5) + 0; t = ($b != "" && $b + 0 <= 0.01)
      if ((t && k % 2 == 0) || (!t && k % 5 == 0)) print k }' "$TMP/on/c.census.tsv" > "$TMP/anchor.ids.tsv"
  "$PY" "$SRC/tools/psm_anchor.py" --class ITMS --base "$SRC/data/digest/psm_calibration_v2.tsv" --min-spectra 5 \
    --run "$TMP/on/c.census.tsv" "$TMP/anchor.ids.tsv" -o "$TMP/anchor.tsv" > "$TMP/anchor.log" 2>&1 \
    || { cat "$TMP/anchor.log" >&2; fail "(l) psm_anchor.py failed"; }
  # The table's rates are the list's, by bin (n_peaks < 15 apart).
  read -r a_t a_yt a_u a_yu < <(awk -F'\t' 'NR == FNR { if (FNR > 1) id[$1] = 1; next }
    FNR == 1 { for (i = 1; i <= NF; ++i) { if ($i == "spectrum") sp = i; if ($i == "best_evalue") b = i; if ($i == "n_peaks") p = i }; next }
    { match($sp, /scan=[0-9]+/); k = substr($sp, RSTART + 5, RLENGTH - 5) + 0; t = ($b != "" && $b + 0 <= 0.01)
      if ($p + 0 < 15) next; if (t) { ++nt; yt += (k in id) } else { ++nu; yu += (k in id) } }
    END { print nt, yt + 0, nu, yu + 0 }' "$TMP/anchor.ids.tsv" "$TMP/on/c.census.tsv")
  awk -F'\t' -v w="$(awk "BEGIN { printf \"%.6f\", $a_yt / $a_t }")" -v u="$(awk "BEGIN { printf \"%.6f\", $a_yu / $a_u }")" \
    '/^#/ { next } $1 == "ITMS" { ok = ($2 == w && $3 == u && $6 == "2.8" && $7 == "0") } END { exit !ok }' "$TMP/anchor.tsv" \
    || fail "(l) anchored rates: $(grep '^ITMS' "$TMP/anchor.tsv") (expected $a_yt/$a_t, $a_yu/$a_u)"
  run "$TMP/anc" -in "$IN" -out "$TMP/anc.tsv" "${LOOSE[@]}" -qc_out "$TMP/ancqc.tsv" -qc_psm_calibration "$TMP/anchor.tsv"
  [ "$(qcv "$TMP/ancqc.tsv" psm_estimate_model)" = v2 ] || fail "(l) an anchored v2 table gives v2 rows"
  qcv "$TMP/ancqc.tsv" psm_estimate_calibration | grep -q '^anchor-ITMS-1runs-' || fail "(l) version $(qcv "$TMP/ancqc.tsv" psm_estimate_calibration)"
  qcd "$TMP/ancqc.tsv" psm_estimate_calibration | grep -q -- "-qc_psm_calibration" || fail "(l) calibration row names the option"
  got=$(qcv "$TMP/ancqc.tsv" psm_estimate_unflagged)
  pt=$(awk -F'\t' '/^#/ { next } $1 == "ITMS" { print $2 }' "$TMP/anchor.tsv"); pu=$(awk -F'\t' '/^#/ { next } $1 == "ITMS" { print $3 }' "$TMP/anchor.tsv")
  awk -v g="$got" -v n="$c_n" -v t="$c_t" -v s="$c_s" -v st="$c_st" -v pt="$pt" -v pu="$pu" 'BEGIN { w = (t - st) * pt + (n - t - s + st) * pu
    exit !(g + 0 > 0 && (g - w) / w < 1e-9 && (w - g) / w < 1e-9) }' || fail "(l) anchored estimate $got"
  qcd "$TMP/ancqc.tsv" psm_estimate_unflagged | grep -q "given with -qc_psm_calibration" || fail "(l) user-table caveat"
  # Refusals: a list naming no spectrum of the census; too few spectra.
  printf 'scan\n999999\n' > "$TMP/anchor.none.tsv"
  "$PY" "$SRC/tools/psm_anchor.py" --class ITMS --base "$SRC/data/digest/psm_calibration_v2.tsv" --min-spectra 5 \
    --run "$TMP/on/c.census.tsv" "$TMP/anchor.none.tsv" -o "$TMP/anchor2.tsv" > "$TMP/anchor2.log" 2>&1 \
    && fail "(l) a list that names no spectrum of the run was accepted"
  "$PY" "$SRC/tools/psm_anchor.py" --class ITMS --base "$SRC/data/digest/psm_calibration_v2.tsv" \
    --run "$TMP/on/c.census.tsv" "$TMP/anchor.ids.tsv" -o "$TMP/anchor3.tsv" > "$TMP/anchor3.log" 2>&1 \
    && fail "(l) 139 MS2 passed the default 100+100 spectra floor"
  grep -q "too few spectra" "$TMP/anchor3.log" || fail "(l) floor message: $(cat "$TMP/anchor3.log")"
  # Only decoys identified (vibe #215 r2): no table that would estimate 0 for every run.
  printf 'scannr\trank\tlabel\tspectrum_q\nscan=2\t1\t-1\t0.001\n' > "$TMP/anchor.decoy.tsv"
  "$PY" "$SRC/tools/psm_anchor.py" --class ITMS --base "$SRC/data/digest/psm_calibration_v2.tsv" --min-spectra 5 \
    --run "$TMP/on/c.census.tsv" "$TMP/anchor.decoy.tsv" -o "$TMP/anchor5.tsv" > "$TMP/anchor5.log" 2>&1 \
    && fail "(l) anchors without an identified spectrum were accepted"
  grep -q "no identified spectrum" "$TMP/anchor5.log" || fail "(l) no-id message: $(cat "$TMP/anchor5.log")"
  # A Sage result of two files (kimi #215 r2): scan numbers of another run would match silently.
  printf 'filename\tscannr\trank\tlabel\tspectrum_q\na.mzML\tscan=2\t1\t1\t0.001\nb.mzML\tscan=4\t1\t1\t0.001\n' > "$TMP/anchor.sage2.tsv"
  "$PY" "$SRC/tools/psm_anchor.py" --class ITMS --base "$SRC/data/digest/psm_calibration_v2.tsv" --min-spectra 5 \
    --run "$TMP/on/c.census.tsv" "$TMP/anchor.sage2.tsv" -o "$TMP/anchor4.tsv" > "$TMP/anchor4.log" 2>&1 \
    && fail "(l) a Sage result of two files was accepted"
  grep -q "results of 2 files" "$TMP/anchor4.log" || fail "(l) two-file message: $(cat "$TMP/anchor4.log")"
else
  echo "(l) skipped: no python3" >&2
fi

echo "run_qc_cli_test: all checks passed"
