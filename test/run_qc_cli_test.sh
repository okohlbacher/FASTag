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
#       with a UTF-8 BOM or whitespace-only lines gives the clean table's
#       report byte for byte; a factor near DBL_MAX: psm_estimate_high n/a,
#       never inf (TSV), and an .mzQC report has no PSM estimate at all
#   (k) -qc_psm_calibration with a v2 table: v1's seven rows then five more
#       (every other row and the tag TSV unchanged); the near-empty count and
#       the three-bin number from the census (n_peaks < 15, best_evalue <=
#       0.01); a tag-yield limit the fixture passes, one it misses (a QC
#       failure), and a table without limits
#   (l) -qc_psm_calibration with a table tools/psm_anchor.py made from the
#       census and a list of "identified" scans: the rates are those of the
#       list, the estimate follows them; refusals (no match, too few spectra)
#       (skipped without python3)
#   (m) qc_version 6, tag_end_kr_share: the row after cycle_time_median_ms1
#       (the qc_version 7 rows, then the PSM estimate rows of (j), follow it); the -digest_out share.kr of the same run to four decimals,
#       with its n (ppm), and the same row with -threads 1, 2 and 4; n/a on a
#       Da run and when most tags are Da-tagged (ion trap)
#   (n) qc_version 7, silac and silac_unconfirmed: Lys8 on a synthetic run
#       with Lys8 pairs, the call of FASTAG_LABEL_FORMAT=5 -label_out on the
#       same run, the same with -threads 1 and 4; none without the heavy
#       forms; n/a with the reason for an MGF, without MS1 and with
#       -subsample; no MS1 pass for an .mzQC report beside -out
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
# The tag_end_kr_share row's value, n and description.
kr_row() { awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 == "tag_end_kr_share" { print $3 "|" $4 "|" $5 }' "$1"; }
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

# Monitor rows are opt-in. Confirm thread independence, old rows and tags.
for threads in 1 4; do
  run "$TMP/monitor.log" -in "$IN" -out "$TMP/monitor.tsv" "${LOOSE[@]}" -threads "$threads" \
    -qc_out "$TMP/monitor$threads.tsv" -qc_monitor -qc_ms1_ref 445.120025 -qc_dips_out "$TMP/dips$threads.tsv"
  cmp "$TMP/monitor.tsv" "$TMP/on/tags.tsv" || fail "monitor changed tag output"
  grep '^monitor' "$TMP/monitor$threads.tsv" > "$TMP/windows$threads" || fail "missing monitor rows"
  grep -v '^monitor' "$TMP/monitor$threads.tsv" > "$TMP/old.tsv"
  cmp "$TMP/old.tsv" "$TMP/on/qc.tsv" || fail "monitor changed QC rows"
done
# QC-only must never create a tag table, even as a temporary destination.
mkdir "$TMP/only"
run "$TMP/only.log" -in "$IN" -qc_out "$TMP/only/run.mzQC" "${LOOSE[@]}" -threads 2
[ "$(ls -A "$TMP/only")" = run.mzQC ] || fail "unexpected QC-only output"
run "$TMP/count.log" -in "$IN" -qc_out "$TMP/count.tsv" "${LOOSE[@]}" -threads 2
[ "$(qcv "$TMP/count.tsv" tag_count)" -gt 0 ] || fail "missing tag count without -out"
grep -q '^monitor' "$TMP/count.tsv" || fail "missing monitor without -out"
if "$BIN" -in "$IN" >"$TMP/nooutput.log" 2>&1; then
  fail "accepted run without any output"
fi
if command -v python3 >/dev/null; then
  python3 - "$TMP/only/run.mzQC" "$TMP/monitor1.tsv" <<'PYQC' || fail "incomplete QC-only report"
import csv, json, sys
metrics = json.load(open(sys.argv[1]))["mzQC"]["runQualities"][0]["qualityMetrics"]
by_id = {m["accession"]: m["value"] for m in metrics}
assert any(k.startswith("MS:") for k in by_id)
table = by_id["FASTAG:0000001"]
values = dict(zip(table["FASTAG:0000003"], table["FASTAG:0000004"]))
assert int(values["tag_count"]) > 0
with open(sys.argv[2]) as stream:
    for row in csv.reader(stream, delimiter="\t"):
        if row[0] in ("qc", "monitor"):
            assert values[row[1]] == row[2], row
PYQC
fi
cmp "$TMP/dips1.tsv" "$TMP/dips4.tsv" || fail "thread-dependent dip events"
grep -q '^start_s' "$TMP/dips1.tsv" || fail "missing dip header"
if "$BIN" -in "$IN" -out "$TMP/alias.tsv" -qc_monitor -qc_out "$TMP/a.tsv" -qc_dips_out "$TMP/a.tsv" >"$TMP/alias.log" 2>&1; then
  fail "accepted colliding dip and QC files"
fi
cmp "$TMP/windows1" "$TMP/windows4" || fail "thread-dependent monitor rows"
if "$BIN" -in "$IN" -out "$TMP/bad.tsv" -qc_monitor -qc_out "$TMP/bad.mzQC" >"$TMP/bad.log" 2>&1; then
  fail "accepted monitor with mzQC"
fi

if "$BIN" -in "$IN" -out "$TMP/invalid.tsv" -qc_monitor -qc_out "$TMP/invalidqc.tsv" -qc_dip_refs "$TMP/on/qc.tsv" >"$TMP/invalid.log" 2>&1; then
  fail "accepted non-event QC TSV as dip reference"
fi
# ---- (g) format -------------------------------------------------------------------
awk -F'\t' 'NF != 5 { bad = 1 } END { exit bad }' "$TMP/on/qc.tsv" || fail "(g) a line without five fields"
first=$(awk -F'\t' 'NR == 2 { print $1 }' "$TMP/on/qc.tsv")
[ "$first" = "run" ] || fail "(g) the first section is '$first', not run"
[ "$(qcv "$TMP/on/qc.tsv" qc_version)" = "7" ] || fail "(g) qc_version"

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
awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; ++i) if ($i == "best_evalue") c = i; next }
  { ++n; if ($c != "" && $c + 0 <= 0.01) ++t } END { print n, t + 0 }' "$TMP/on/c.census.tsv" > "$TMP/side.a"
read -r cen_n cen_t < "$TMP/side.a"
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
# The monitor on the same run as an mzPeak archive: the stream keeps the MS1 peaks the monitor asks for
# (the archive states no TIC, and the reference ion needs the m/z), so the MS1 rows are those of the mzML.
SYNP="$TMP/synthetic.mzpeak"
"$HELPER" --write-mzpeak "$SYNP" > "$TMP/synp.log" 2>&1; rc=$?
if [ "$rc" = 0 ]; then
  run "$TMP/sm" -in "$SYN" -out "$TMP/sm.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/smqc.tsv" \
    -qc_monitor -qc_ms1_ref 445.120025
  for threads in 1 4; do
    run "$TMP/sp$threads" -in "$SYNP" -out "$TMP/sp$threads.tsv" "${TIGHT[@]}" -threads "$threads" \
      -qc_out "$TMP/spqc$threads.tsv" -qc_monitor -qc_ms1_ref 445.120025
  done
  cmp -s "$TMP/spqc1.tsv" "$TMP/spqc4.tsv" || fail "mzPeak monitor differs between 1 and 4 threads"
  ms1_rows() { awk -F'\t' '$1 == "monitor" && $2 ~ /^(ms1_|tic_|dip_)/' "$1"; }
  monv() { awk -F'\t' -v k="$2" '$1 == "monitor" && $2 == k { print $3; f = 1 } END { if (!f) print "MISSING" }' "$1"; }
  ms1_rows "$TMP/smqc.tsv" > "$TMP/sm.ms1"
  ms1_rows "$TMP/spqc1.tsv" > "$TMP/sp.ms1"
  [ -s "$TMP/sm.ms1" ] || fail "no MS1 monitor rows on the synthetic run"
  cmp -s "$TMP/sm.ms1" "$TMP/sp.ms1" || fail "mzPeak MS1 monitor rows differ from the mzML's: $(diff "$TMP/sm.ms1" "$TMP/sp.ms1" | head -5)"
  [ "$(monv "$TMP/spqc1.tsv" ms1_timed)" -gt 0 ] || fail "mzPeak monitor: no timed MS1"
  [ "$(monv "$TMP/spqc1.tsv" ms1_tic_recomputed)" = "$(monv "$TMP/spqc1.tsv" ms1_timed)" ] \
    || fail "mzPeak monitor: not every MS1 TIC came from its peaks"
  # Without the reference ion and without -out the stream still serves the monitor.
  run "$TMP/spo" -in "$SYNP" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/spo.tsv"
  [ "$(monv "$TMP/spo.tsv" ms1_tic_recomputed)" = "$(monv "$TMP/spqc1.tsv" ms1_timed)" ] \
    || fail "mzPeak QC-only: MS1 TIC missing"
  # An MS3 (SPS-MS3): QC-only sums its peaks from the archive as from the mzML.
  RUN_QC_TEST_MS3=1 "$HELPER" --write-mzml "$TMP/ms3.mzML" && RUN_QC_TEST_MS3=1 "$HELPER" --write-mzpeak "$TMP/ms3.mzpeak" \
    || fail "cannot write the synthetic MS3 run"
  for f in mzML mzpeak; do
    run "$TMP/ms3$f" -in "$TMP/ms3.$f" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/ms3$f.tsv"
    awk -F'\t' '$2 == "tic_area" || $2 == "base_peak_intensity_max"' "$TMP/ms3$f.tsv" > "$TMP/ms3$f.ic"
  done
  [ "$(wc -l < "$TMP/ms3mzML.ic")" -eq 2 ] && ! grep -q 'n/a' "$TMP/ms3mzML.ic" || fail "MS3 run: no ion current rows"
  cmp -s "$TMP/ms3mzML.ic" "$TMP/ms3mzpeak.ic" \
    || fail "QC-only: the MS3 ion current differs between mzML and mzPeak: $(diff "$TMP/ms3mzML.ic" "$TMP/ms3mzpeak.ic")"
elif [ "$rc" = 77 ]; then
  echo "mzPeak monitor: skipped (this OpenMS writes no mzPeak)" >&2
else
  fail "cannot write the synthetic mzPeak run: $(cat "$TMP/synp.log")"
fi
Q="$TMP/sqc1.tsv"
in_clusters=
"$HELPER" --expect > "$TMP/expect.txt"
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
done < "$TMP/expect.txt"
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

# ---- (m) qc_version 6: the tag-end K/R share --------------------------------------
# One row after the run-level rows, then the two of qc_version 7; without -qc_psm_calibration they end the report ((j)
# checks the PSM rows follow them).
[ "$(tail -n 4 "$TMP/on/qc.tsv" | tr -d '\r' | cut -f2 | tr '\n' ' ')" = "cycle_time_median_ms1 tag_end_kr_share silac silac_unconfirmed " ] \
  || fail "(m) the report does not end in cycle_time_median_ms1, tag_end_kr_share and the SILAC rows"
# K/R share: n/a on the Da run, with the reason.
[ "$(qcv "$TMP/on/qc.tsv" tag_end_kr_share)" = "n/a" ] && qcd "$TMP/on/qc.tsv" tag_end_kr_share | grep -q "fragment tolerance is in Da" \
  || fail "(m) Da run: tag_end_kr_share $(qcv "$TMP/on/qc.tsv" tag_end_kr_share)"
# ppm with the ion-trap MS2 tagged at 0.5 Da (-tolerance_by_analyzer, the default): most tags Da-tagged, n/a.
run "$TMP/on/kd" -in "$IN" -out "$TMP/on/kd.tsv" -threads 2 -qc_out "$TMP/on/qckd.tsv"
qcd "$TMP/on/qckd.tsv" tag_end_kr_share | grep -q "tagged at a Da tolerance" \
  || fail "(m) ion trap: $(qcv "$TMP/on/qckd.tsv" tag_end_kr_share) $(qcd "$TMP/on/qckd.tsv" tag_end_kr_share)"
# ppm on every MS2 (-uniform_tolerance): the value is -digest_out's share.kr with four decimals (like the other
# shares of the report), and n is its n.
for k in "fix -uniform_tolerance" "syn"; do
  set -- $k
  if [ "$1" = fix ]; then src="$IN"; else src="$SYN"; fi
  run "$TMP/on/k$1" -in "$src" -out "$TMP/on/k$1.tsv" -fragment_tolerance 10 -fragment_tolerance_unit ppm ${2:-} -threads 2 \
    -qc_out "$TMP/on/qck$1.tsv" -digest_out "$TMP/on/dk$1.tsv"
  awk -F'\t' '{ sub(/\r$/, "") } $1 == "share" && $2 == "kr" { print $3, $4 }' "$TMP/on/dk$1.tsv" > "$TMP/side.a"
  read -r dv dn < "$TMP/side.a"
  qv=$(qcv "$TMP/on/qck$1.tsv" tag_end_kr_share)
  qn=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 == "tag_end_kr_share" { print $4 }' "$TMP/on/qck$1.tsv")
  if [ "$dv" = "-" ]; then
    [ "$qv|$qn" = "n/a|0" ] || fail "(m) $1: no tag end matches, but tag_end_kr_share $qv|$qn"
  else
    [ "$qn" = "$dn" ] || fail "(m) $1: tag_end_kr_share n $qn != -digest_out share.kr n $dn"
    [ "$(awk -v d="$dv" 'BEGIN { printf "%.4f", d }')" = "$qv" ] \
      || fail "(m) $1: tag_end_kr_share $qv != -digest_out share.kr $dv to four decimals"
    # Thread independent: the same value, n and description with -threads 1 and 4 as with 2.
    for t in 1 4; do
      run "$TMP/on/k$1t$t" -in "$src" -out "$TMP/on/k$1t$t.tsv" -fragment_tolerance 10 -fragment_tolerance_unit ppm ${2:-} \
        -threads $t -qc_out "$TMP/on/qck$1t$t.tsv" -digest_out "$TMP/on/dk$1t$t.tsv"
      [ "$(kr_row "$TMP/on/qck$1t$t.tsv")" = "$(kr_row "$TMP/on/qck$1.tsv")" ] \
        || fail "(m) $1: tag_end_kr_share $(kr_row "$TMP/on/qck$1t$t.tsv") with -threads $t != $(kr_row "$TMP/on/qck$1.tsv") with -threads 2"
    done
    kr_seen=1
  fi
done
[ "${kr_seen:-0}" = 1 ] || fail "(m) no ppm run gave a K/R share to compare (and across -threads 1, 2 and 4)"

# ---- (f) MGF ------------------------------------------------------------------------
run "$TMP/m" -in "$MGF" -out "$TMP/m.tsv" "${LOOSE[@]}" -threads 2 -qc_out "$TMP/mqc.tsv"
n_mgf=$(grep -c '^BEGIN IONS' "$MGF")
[ "$(qcv "$TMP/mqc.tsv" count_ms2)" = "$n_mgf" ] || fail "(f) MGF count_ms2 $(qcv "$TMP/mqc.tsv" count_ms2) != $n_mgf"
[ "$(qcv "$TMP/mqc.tsv" count_ms2_unknown)" = "$n_mgf" ] || fail "(f) MGF MS2 not of unknown analyser"
for k in instrument_model instrument_serial_number start_timestamp; do
  [ "$(qcv "$TMP/mqc.tsv" $k)" = "n/a" ] || fail "(h) MGF $k is $(qcv "$TMP/mqc.tsv" $k), not n/a"
done

# ---- (n) qc_version 7: the SILAC call ----------------------------------------------
for form in silac silac-light; do
  "$HELPER" --write-$form "$TMP/$form.mzML" || fail "(n) run_qc_test --write-$form"
  for t in 1 4; do
    run "$TMP/$form.$t" -in "$TMP/$form.mzML" -out "$TMP/$form.$t.tsv" "${TIGHT[@]}" -threads $t -qc_out "$TMP/$form.qc$t.tsv"
  done
  cmp -s "$TMP/$form.qc1.tsv" "$TMP/$form.qc4.tsv" || fail "(n) $form: the QC file differs between -threads 1 and 4"
done
[ "$(qcv "$TMP/silac.qc1.tsv" silac) $(qcv "$TMP/silac.qc1.tsv" silac_unconfirmed)" = "Lys8 none" ] \
  && qcd "$TMP/silac.qc1.tsv" silac | grep -Eq "Lys8: (5[5-9]|60) pairs, 0 expected by chance" \
  || fail "(n) Lys8 run: $(qcv "$TMP/silac.qc1.tsv" silac) $(qcv "$TMP/silac.qc1.tsv" silac_unconfirmed) | $(qcd "$TMP/silac.qc1.tsv" silac)"
awk -F'\t' '$1 == "qc" && $2 == "silac" { exit !($4 >= 230 && $4 <= 240) }' "$TMP/silac.qc1.tsv" || fail "(n) n is not the run's 240 precursors"
[ "$(qcv "$TMP/silac-light.qc1.tsv" silac) $(qcv "$TMP/silac-light.qc1.tsv" silac_unconfirmed)" = "none none" ] \
  || fail "(n) light run: $(qcv "$TMP/silac-light.qc1.tsv" silac) $(qcv "$TMP/silac-light.qc1.tsv" silac_unconfirmed)"
# The same call as the development rows of -label_out, which change nothing in the QC report.
FASTAG_LABEL_FORMAT=5 run "$TMP/s5" -in "$TMP/silac.mzML" -out "$TMP/s5.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/qcs5.tsv" \
  -label_out "$TMP/ls5.tsv"
lcall=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "silac5" && $2 == "silac" { print $3 }' "$TMP/ls5.tsv")
[ "$lcall" = Lys8 ] || fail "(n) -label_out says ${lcall:-nothing}, not Lys8"
for k in silac silac_unconfirmed; do
  [ "$(qcv "$TMP/silac.qc1.tsv" $k)" = "$(qcv "$TMP/qcs5.tsv" $k)" ] || fail "(n) $k changes with FASTAG_LABEL_FORMAT=5"
  [ "$(qcv "$TMP/mqc.tsv" $k)" = "n/a" ] && qcd "$TMP/mqc.tsv" $k | grep -q "an MGF has no MS1 spectra" \
    || fail "(n) MGF: $k $(qcv "$TMP/mqc.tsv" $k) $(qcd "$TMP/mqc.tsv" $k)"
done
qcd "$TMP/on/qc.tsv" silac | grep -q "no readable MS1 spectra" || fail "(n) MS2 only: $(qcd "$TMP/on/qc.tsv" silac)"
# No retention times to compare (0 throughout): n/a, and the MS1 spectra are not looked up.
sed -E 's/(accession="MS:1000016"[^>]*value=")[^"]*/\10/' "$TMP/silac.mzML" > "$TMP/rt0.mzML"
run "$TMP/rt0" -in "$TMP/rt0.mzML" -out "$TMP/rt0.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/rt0.qc.tsv"
[ "$(qcv "$TMP/rt0.qc.tsv" silac)" = n/a ] && grep -q "SILAC MS1 pairs: 0 MS1 spectra" "$TMP/rt0" \
  || fail "(n) one retention time throughout: $(qcv "$TMP/rt0.qc.tsv" silac)"
run "$TMP/smz" -in "$TMP/silac.mzML" -out "$TMP/smz.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/smz.mzQC"
grep -q "SILAC MS1 pairs" "$TMP/smz" && fail "(n) the MS1 pass runs for an .mzQC report that cannot hold its call"
run "$TMP/smzo" -in "$TMP/silac.mzML" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/smzo.mzQC"
grep -q "SILAC MS1 pairs" "$TMP/smzo" || fail "(n) no MS1 pass for a QC-only .mzQC"
run "$TMP/on/ssub" -in "$IN" -out "$TMP/on/ssub.tsv" "${LOOSE[@]}" -threads 2 -subsample 50% -qc_out "$TMP/on/qcsub7.tsv"
qcd "$TMP/on/qcsub7.tsv" silac | grep -q "the spectra were subsampled" || fail "(n) -subsample: $(qcd "$TMP/on/qcsub7.tsv" silac)"
grep -q "SILAC MS1 pairs" "$TMP/on/ssub" && fail "(n) the MS1 pass runs with -subsample"
# -qc_no_silac: the rows read n/a ("not looked for") and the MS1 pass does not run; every other qc row is as with the
# call. QC-only (no -out) too. FASTAG_LABEL_FORMAT=5 still runs the pass for -label_out, but the QC report has no call.
qc_rest() { awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 !~ /^silac/ { print }' "$1"; }
no_call() {
  for k in silac silac_unconfirmed; do
    [ "$(qcv "$1" $k)" = n/a ] && qcd "$1" $k | grep -q "it was not looked for" || fail "(n) $2: $k $(qcv "$1" $k) $(qcd "$1" $k)"
  done
}
run "$TMP/sno" -in "$TMP/silac.mzML" -out "$TMP/sno.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/sno.qc.tsv" -qc_no_silac
grep -q "SILAC MS1 pairs" "$TMP/sno" && fail "(n) the MS1 pass runs with -qc_no_silac"
no_call "$TMP/sno.qc.tsv" "-qc_no_silac"
[ "$(qc_rest "$TMP/sno.qc.tsv")" = "$(qc_rest "$TMP/silac.qc1.tsv")" ] || fail "(n) -qc_no_silac changes other qc rows"
run "$TMP/snoq" -in "$TMP/silac.mzML" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/snoq.qc.tsv" -qc_no_silac
grep -q "SILAC MS1 pairs" "$TMP/snoq" && fail "(n) the MS1 pass runs QC-only with -qc_no_silac"
no_call "$TMP/snoq.qc.tsv" "QC-only -qc_no_silac"
FASTAG_LABEL_FORMAT=5 run "$TMP/sno5" -in "$TMP/silac.mzML" -out "$TMP/sno5.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/sno5.qc.tsv" \
  -label_out "$TMP/sno5.label.tsv" -qc_no_silac
lcall=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "silac5" && $2 == "silac" { print $3 }' "$TMP/sno5.label.tsv")
[ "$lcall" = Lys8 ] || fail "(n) -qc_no_silac with FASTAG_LABEL_FORMAT=5: -label_out says ${lcall:-nothing}, not Lys8"
no_call "$TMP/sno5.qc.tsv" "-qc_no_silac with FASTAG_LABEL_FORMAT=5"
# Without a report that holds the call the flag does nothing, and says so.
run "$TMP/snon" -in "$TMP/silac.mzML" -out "$TMP/snon.tsv" "${TIGHT[@]}" -threads 2 -qc_no_silac
grep -q -- "-qc_no_silac is only read for" "$TMP/snon" || fail "(n) -qc_no_silac without -qc_out: no warning"
run "$TMP/snoz" -in "$TMP/silac.mzML" -out "$TMP/snoz.tsv" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/snoz.mzQC" -qc_no_silac
grep -q -- "-qc_no_silac is only read for" "$TMP/snoz" || fail "(n) -qc_no_silac with an .mzQC report beside -out: no warning"
grep -q -- "-qc_no_silac is only read for" "$TMP/sno" && fail "(n) -qc_no_silac warns although the TSV report reads it"
grep -q -- "-qc_no_silac is only read for" "$TMP/snoq" && fail "(n) -qc_no_silac warns QC-only, where the report reads it"
run "$TMP/snos" -in "$TMP/silac.mzML" -out "$TMP/snos.tsv" "${TIGHT[@]}" -threads 2 -subsample 50% -qc_out "$TMP/snos.qc.tsv" -qc_no_silac
grep -q -- "-qc_no_silac is only read for" "$TMP/snos" || fail "(n) -qc_no_silac with -subsample: no warning"
run "$TMP/snoqz" -in "$TMP/silac.mzML" "${TIGHT[@]}" -threads 2 -qc_out "$TMP/snoqz.mzQC" -qc_no_silac
grep -q -- "-qc_no_silac is only read for" "$TMP/snoqz" && fail "(n) -qc_no_silac warns for a QC-only .mzQC, which holds the call"
grep -q "SILAC MS1 pairs" "$TMP/snoqz" && fail "(n) the MS1 pass runs for a QC-only .mzQC with -qc_no_silac"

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
# The optional rows come last, after the qc_version 7 rows.
[ "$(tail -n 9 "$TMP/on/qcpsm.tsv" | tr -d '\r' | cut -f2 | tr '\n' ' ')" = "silac silac_unconfirmed $keys" ] \
  || fail "(j) the PSM estimate rows do not follow the SILAC rows at the end of the report"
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
# A table saved with a UTF-8 BOM, or with lines of only spaces or tabs, is read as the same table without them
# (owner decision 2026-12-08, #322; before: refused, n/a). The whole report is the clean table's, byte for byte
# (the same calibration path, which the report names, written four ways), and no warning is given.
cal() { printf "$1" > "$TMP/cal.tsv"
  "$BIN" -in "$IN" -out "$TMP/cal.out" "${LOOSE[@]}" -qc_out "$TMP/$2.qc" -qc_psm_calibration "$TMP/cal.tsv" > "$TMP/$2.log" 2>&1 \
    || { cat "$TMP/$2.log" >&2; fail "(j) the $2 table made the run fail"; }; }
cal '# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' clean
cal '\357\273\277# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' bom
cal '  \n# version: test-v1\n\t\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\n \t \nITMS\t0.5\t0.1\t2\t0\n\t\t\t\t\n' ws
cal '\357\273\277 \r\n# version: test-v1\r\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\r\n\t\r\nITMS\t0.5\t0.1\t2\t0\r\n' bomwscrlf
[ "$(qcv "$TMP/clean.qc" psm_estimate_calibration)" = test-v1 ] && [ "$(qcv "$TMP/clean.qc" psm_estimate_class)" = ITMS ] \
  && qcv "$TMP/clean.qc" psm_estimate | grep -q '^[0-9]' || fail "(j) the clean table gave no estimate"
for k in bom ws bomwscrlf; do
  cmp -s "$TMP/clean.qc" "$TMP/$k.qc" || { diff "$TMP/clean.qc" "$TMP/$k.qc" >&2; fail "(j) the $k table's report differs from the clean table's"; }
  grep -q 'qc_psm_calibration' "$TMP/$k.log" && { cat "$TMP/$k.log" >&2; fail "(j) a warning for the $k table"; }
done
# A factor near DBL_MAX: the interval's upper end overflows and is n/a, never inf (owner decision 2026-12-08, #322),
# with the MS2 count and the reason; the estimate, the lower end and the fraction keep their numbers. Before:
# psm_estimate_high was "inf".
printf '# version: test-v1\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t1.7e308\t0\n' > "$TMP/huge.tsv"
run "$TMP/huge.log" -in "$IN" -out "$TMP/huge.out" "${LOOSE[@]}" -qc_out "$TMP/hugeqc.tsv" -qc_psm_calibration "$TMP/huge.tsv"
row=$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 == "psm_estimate_high" { print $3 "|" $4 "|" $5 }' "$TMP/hugeqc.tsv")
want="n/a|$(awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $2 == "psm_estimate" { print $4 }' "$TMP/hugeqc.tsv")|The upper end of the estimate's 90 % interval (estimate x the class's factor). The value is not given: it is not a finite number (the class's factor in the calibration table, 1.7e+308, is too large)."
[ "$row" = "$want" ] || fail "(j) factor 1.7e308: high row '$row'"
[ "$(qcv "$TMP/hugeqc.tsv" psm_estimate)" = "$(qcv "$TMP/on/qcpsm.tsv" psm_estimate)" ] || fail "(j) factor 1.7e308 changed the estimate"
[ "$(qcv "$TMP/hugeqc.tsv" psm_estimate_fraction)" = "$(qcv "$TMP/on/qcpsm.tsv" psm_estimate_fraction)" ] || fail "(j) factor 1.7e308 changed the fraction"
awk -v g="$(qcv "$TMP/hugeqc.tsv" psm_estimate_low)" 'BEGIN { exit !(g ~ /^[0-9][0-9.]*(e[-+][0-9]+)?$/ && g + 0 >= 0) }' \
  || fail "(j) factor 1.7e308: low $(qcv "$TMP/hugeqc.tsv" psm_estimate_low)"
awk -F'\t' '{ sub(/\r$/, "") } $1 == "qc" && $3 ~ /^-?(inf|nan)$/' "$TMP/hugeqc.tsv" | grep -q . && fail "(j) an inf or nan value in the report"
# An .mzQC report has no PSM estimate (the option is ignored with a warning, G6): the same bytes with and without
# the table (the mzPeak member run.mzQC is this document; mzpeak_roundtrip compares them).
sde_was=${SOURCE_DATE_EPOCH-unset}
export SOURCE_DATE_EPOCH=1764547200  # a fixed creationDate
run "$TMP/m0.log" -in "$IN" -out "$TMP/m0.out" "${LOOSE[@]}" -qc_out "$TMP/m0.mzQC"
run "$TMP/m1.log" -in "$IN" -out "$TMP/m1.out" "${LOOSE[@]}" -qc_out "$TMP/m1.mzQC" -qc_psm_calibration "$TMP/huge.tsv"
sed 's/m1\./m0./g' "$TMP/m1.mzQC" | cmp -s "$TMP/m0.mzQC" - || { diff "$TMP/m0.mzQC" "$TMP/m1.mzQC" | head >&2; fail "(j) the mzQC changes with -qc_psm_calibration"; }
if [ "$sde_was" = unset ]; then unset SOURCE_DATE_EPOCH; else SOURCE_DATE_EPOCH=$sde_was; fi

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
awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; ++i) { if ($i == "n_peaks") p = i; if ($i == "best_evalue") b = i }; next }
  { ++n; t = ($b != "" && $b + 0 <= 0.01); tg += t; if ($p + 0 < 15) { ++s; st += t } } END { print n, tg + 0, s + 0, st + 0 }' "$TMP/on/c.census.tsv" > "$TMP/side.a"
read -r c_n c_t c_s c_st < "$TMP/side.a"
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
# A QC failure keeps qc_failure for every number even when the factor overflows the upper end (#322).
printf '# version: test-ty\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\tmin_tag_yield\nITMS\t0.5\t0.1\t0\t15\t1.7e308\t0\t0.999\n' > "$TMP/v2tyh.tsv"
run "$TMP/v2th" -in "$IN" -out "$TMP/v2th.tsv" "${LOOSE[@]}" -qc_out "$TMP/v2thqc.tsv" -qc_psm_calibration "$TMP/v2tyh.tsv"
for k in psm_estimate psm_estimate_low psm_estimate_high psm_estimate_fraction; do
  [ "$(qcv "$TMP/v2thqc.tsv" $k)" = qc_failure ] || fail "(k) huge factor: $k = $(qcv "$TMP/v2thqc.tsv" $k) on a QC failure"
done
# A v2 table without limits: the run passes and the numbers are given.
printf '# version: test-v2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\nITMS\t0.5\t0.1\t0\t15\t2\t0\n' > "$TMP/v2nolim.tsv"
run "$TMP/v2n" -in "$IN" -out "$TMP/v2n.tsv" "${LOOSE[@]}" -qc_out "$TMP/v2nqc.tsv" -qc_psm_calibration "$TMP/v2nolim.tsv"
[ "$(qcv "$TMP/v2nqc.tsv" psm_estimate_qc)" = pass ] || fail "(k) no limits: $(qcv "$TMP/v2nqc.tsv" psm_estimate_qc)"
[ "$(qcv "$TMP/v2nqc.tsv" psm_estimate_qc_reasons)" = none ] || fail "(k) no limits: reasons"
# v2, passing, factor near DBL_MAX: psm_estimate_high n/a (#322), the unflagged number given.
printf '# version: test-v2\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\nITMS\t0.5\t0.1\t0\t15\t1.7e308\t0\n' > "$TMP/v2h.tsv"
run "$TMP/v2h" -in "$IN" -out "$TMP/v2h.out" "${LOOSE[@]}" -qc_out "$TMP/v2hqc.tsv" -qc_psm_calibration "$TMP/v2h.tsv"
[ "$(qcv "$TMP/v2hqc.tsv" psm_estimate_high)" = n/a ] && [ "$(qcv "$TMP/v2hqc.tsv" psm_estimate_qc)" = pass ] \
  && [ "$(qcv "$TMP/v2hqc.tsv" psm_estimate)" = "$(qcv "$TMP/v2nqc.tsv" psm_estimate)" ] \
  || fail "(k) huge factor: high $(qcv "$TMP/v2hqc.tsv" psm_estimate_high), qc $(qcv "$TMP/v2hqc.tsv" psm_estimate_qc)"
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
  awk -F'\t' 'NR == FNR { if (FNR > 1) id[$1] = 1; next }
    FNR == 1 { for (i = 1; i <= NF; ++i) { if ($i == "spectrum") sp = i; if ($i == "best_evalue") b = i; if ($i == "n_peaks") p = i }; next }
    { match($sp, /scan=[0-9]+/); k = substr($sp, RSTART + 5, RLENGTH - 5) + 0; t = ($b != "" && $b + 0 <= 0.01)
      if ($p + 0 < 15) next; if (t) { ++nt; yt += (k in id) } else { ++nu; yu += (k in id) } }
    END { print nt, yt + 0, nu, yu + 0 }' "$TMP/anchor.ids.tsv" "$TMP/on/c.census.tsv" > "$TMP/side.a"
  read -r a_t a_yt a_u a_yu < "$TMP/side.a"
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
