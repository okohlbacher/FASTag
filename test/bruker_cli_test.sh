#!/usr/bin/env bash
# Bruker timsTOF input (.d, .d.zip) end to end on a trimmed real run.
#
#   bruker_cli_test.sh <FASTag> <fixtures dir>
#
# The fixture test/fixtures/bruker/PXD040281_SA_02_trim.d is 44 frames of a
# DDA-PASEF run of PXD040281 (make_bruker_fixture.py; README there): 164
# precursors, 3 of them without a charge, MS1 frame data dropped.
#
# A FASTag built against an OpenMS without WITH_OPENTIMS must refuse the run
# with a message saying so; that is checked instead, and the test passes. The
# zip, dia-PASEF and run-name checks need python3 (standard library); without
# it they are skipped (exit 77 when nothing else ran).
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
BIN="$1"
FIX="$2/bruker/PXD040281_SA_02_trim.d"
[ -d "$FIX" ] || { echo "SKIP: no fixture $FIX" >&2; exit 77; }

W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export OPENMS_TMPDIR="$W/tmp"; mkdir -p "$OPENMS_TMPDIR"
A=(-fragment_tolerance 20 -fragment_tolerance_unit ppm -threads 2)
fail=0
ck() { if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1: got '$2' want '$3'"; fail=1; fi; }
has() { if grep -q -- "$2" "$3"; then echo "  ok   $1"; else echo "  FAIL $1: '$2' not in $3"; sed 's/^/       /' "$3" | head -20; fail=1; fi; }

"$BIN" -in "$FIX" -out "$W/d.tsv" "${A[@]}" > "$W/d.out" 2> "$W/d.err"
rc=$?
if grep -q "built without WITH_OPENTIMS" "$W/d.err"; then
  ck "no timsTOF support: refused with ILLEGAL_PARAMETERS (6)" "$rc" "6"
  "$BIN" -probe_input "$FIX" > "$W/p.out" 2> "$W/p.err"
  ck "no timsTOF support: -probe_input exits 6" "$?" "6"
  ck "no timsTOF support: -probe_input message starts 'this build cannot read'" \
     "$(grep -c '^this build cannot read Bruker timsTOF runs' "$W/p.err")" "1"
  [ $fail -eq 0 ] && echo "PASS (build without timsTOF support)"
  exit $fail
fi

# .d: every precursor gives one MS2; tags; the facts of analysis.tdf on stderr.
ck ".d exit code" "$rc" "0"
has ".d MS2 count" "^164 MS2 spectra, " "$W/d.out"
has ".d analysis.tdf facts" "44 frames, 4 MS1, 40 DDA-PASEF MS/MS, 0 dia-PASEF MS/MS; 164 precursors, 3 without a charge" "$W/d.err"
has ".d charge-unknown spectra counted" "3 of 164 MS2 spectra have no precursor charge" "$W/d.err"
has ".d acquisition check DDA" "Acquisition check: DDA" "$W/d.err"
n=$(($(grep -c . "$W/d.tsv") - 1))
ck ".d tags written" "$([ "$n" -gt 1000 ] && echo yes)" "yes"
ck ".d native IDs: OpenMS's frame/scan/precursor" \
   "$(awk -F'\t' 'NR>1 && $1 !~ /^frame=[0-9]+ scan=[0-9]+ precursor=[0-9]+$/ {print "bad: " $1; exit}' "$W/d.tsv")" ""
ck ".d spectra tagged" "$(awk -F'\t' 'NR>1 {print $1}' "$W/d.tsv" | sort -u | wc -l | tr -d ' ')" "164"

# The PSM estimate classes a .d as timsTOF although its MS2 state no analyser (v2 held-out study, 2026-12-03:
# every timsTOF run was n/a, unknown_analyser). v1 and v2 rows (-qc_psm_calibration tables with a timsTOF class;
# 1.21 removed the shipped ones); nothing else in the QC report changes.
printf '# version: test\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\ntimsTOF\t0.5\t0.1\t2\t0\n' > "$W/cal1.tsv"
printf '# version: test\nclass\tp_tagged\tp_untagged\tp_sparse\tsparse_peaks\tfactor\tvalidated\ntimsTOF\t0.5\t0.1\t0\t15\t2\t0\n' > "$W/cal2.tsv"
"$BIN" -in "$FIX" -out "$W/q.tsv" "${A[@]}" -qc_out "$W/qc0.tsv" > /dev/null 2>&1
"$BIN" -in "$FIX" -out "$W/q1.tsv" "${A[@]}" -qc_out "$W/qc1.tsv" -qc_psm_calibration "$W/cal1.tsv" > /dev/null 2>&1
"$BIN" -in "$FIX" -out "$W/q2.tsv" "${A[@]}" -qc_out "$W/qc2.tsv" -qc_psm_calibration "$W/cal2.tsv" > /dev/null 2>&1
qv() { awk -F'\t' -v k="$2" '$1 == "qc" && $2 == k { print $3 }' "$1"; }
ck ".d PSM class (v1)" "$(qv "$W/qc1.tsv" psm_estimate_class)" "timsTOF"
ck ".d PSM class (v2)" "$(qv "$W/qc2.tsv" psm_estimate_class)" "timsTOF"
ck ".d PSM estimate is a number (v2)" "$(qv "$W/qc2.tsv" psm_estimate_unflagged | grep -cE '^[0-9.]+$')" "1"
ck ".d other QC rows unchanged" "$(grep -v 'psm_estimate' "$W/qc2.tsv" | cmp -s - "$W/qc0.tsv" && echo same)" "same"

# A trailing separator names the same run.
"$BIN" -in "$FIX/" -out "$W/s.tsv" "${A[@]}" > /dev/null 2>&1
ck "trailing / exit code" "$?" "0"
ck "trailing / same tags" "$(cmp -s "$W/d.tsv" "$W/s.tsv" && echo same)" "same"

# Thread count does not change the tags.
"$BIN" -in "$FIX" -out "$W/t1.tsv" -fragment_tolerance 20 -fragment_tolerance_unit ppm -threads 1 > /dev/null 2>&1
ck "1 thread same tags" "$(cmp -s "$W/d.tsv" "$W/t1.tsv" && echo same)" "same"

# The probe contract for vendor input (1.24): not probed, exit 0, a reason.
"$BIN" -probe_input "$FIX" > "$W/p.out" 2> "$W/p.err"
ck "-probe_input exit 0" "$?" "0"
has "-probe_input status not_probed" '"file_format":"Bruker TDF","status":"not_probed","reason":"' "$W/p.out"
has "-probe_input end record" '{"record":"end"}' "$W/p.out"

# A plain compressed file is still refused as compressed.
printf 'x' > "$W/run.mzML.zip"
"$BIN" -in "$W/run.mzML.zip" -out "$W/z.tsv" > /dev/null 2> "$W/z.err"
ck "x.mzML.zip refused" "$?" "6"
has "x.mzML.zip message" "zip-compressed" "$W/z.err"

if ! command -v python3 > /dev/null 2>&1; then
  echo "SKIP: python3 missing; .d.zip, dia-PASEF and USI checks not run" >&2
  [ $fail -eq 0 ] && echo "PASS (partial)"
  exit $fail
fi

# .d.zip: unpacked into OPENMS_TMPDIR, the same tags, nothing left behind.
python3 -I - "$FIX" "$W/PXD040281_SA_02_trim.d.zip" <<'EOF'
import os, sys, zipfile
src, out = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(os.listdir(src)):
        z.write(os.path.join(src, f), os.path.basename(src) + "/" + f)
EOF
"$BIN" -in "$W/PXD040281_SA_02_trim.d.zip" -out "$W/z.tsv" "${A[@]}" > "$W/z.out" 2> "$W/z.err"
ck ".d.zip exit code" "$?" "0"
ck ".d.zip same tags as .d" "$(cmp -s "$W/d.tsv" "$W/z.tsv" && echo same)" "same"
# FASTag prints the native path (C:\... on Windows); compare the last component.
has ".d.zip unpacked under OPENMS_TMPDIR" "$(basename "$OPENMS_TMPDIR")" "$W/z.err"
has ".d.zip says where it unpacked" "unpacked under" "$W/z.err"
ck ".d.zip temp space released" "$(find "$OPENMS_TMPDIR" -mindepth 1 | head -1)" ""
# With -qc_out the MS1 frames are read too, from the same unpacked copy.
for v in "$FIX" "$W/PXD040281_SA_02_trim.d.zip"; do
  "$BIN" -in "$v" -out "$W/zq.tsv" -qc_out "$W/$(basename "$v").qc.tsv" "${A[@]}" > "$W/zq.out" 2>&1
  ck "-qc_out $(basename "$v") exit code" "$?" "0"
  has "-qc_out $(basename "$v") reads the MS1 frames" "SILAC MS1 pairs: [1-9][0-9]* MS1 spectra (bruker_ms1_frames)" "$W/zq.out"
done
ck "-qc_out .d.zip same QC rows as .d" "$(diff <(grep '^qc' "$W/$(basename "$FIX").qc.tsv") <(grep '^qc' "$W/PXD040281_SA_02_trim.d.zip.qc.tsv") > /dev/null && echo same)" "same"
ck "-qc_out .d.zip temp space released" "$(find "$OPENMS_TMPDIR" -mindepth 1 | head -1)" ""
# A cancelled run (SIGTERM, as the app sends) leaves no unpacked copy. The peak file is padded, so that the signal
# meets the unpacking. Not on Windows, which deletes no file that is still open.
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) WINDOWS=1 ;; *) WINDOWS=0 ;; esac
if [ "$WINDOWS" = 0 ]; then
  python3 -I - "$BIN" "$FIX" "$W/padded.d.zip" "$OPENMS_TMPDIR" "$W/cancel.tsv" <<'EOF'
import os, signal, subprocess, sys, time, zipfile
binary, src, out, tmp, tags = sys.argv[1:]
d = os.path.basename(src)
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
    for f in sorted(os.listdir(src)):
        if f == "analysis.tdf_bin": continue
        z.write(os.path.join(src, f), d + "/" + f)
    with z.open(d + "/analysis.tdf_bin", "w") as t:
        with open(os.path.join(src, "analysis.tdf_bin"), "rb") as s: t.write(s.read())
        for _ in range(400): t.write(bytes(1 << 20))
p = subprocess.Popen([binary, "-in", out, "-out", tags], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
seen = False
while p.poll() is None and not seen:
    seen = any("analysis.tdf_bin" in f for _, _, f in os.walk(tmp))
    time.sleep(0.002)
p.send_signal(signal.SIGTERM)
rc = p.wait()
left = [os.path.join(r, f) for r, ds, fs in os.walk(tmp) for f in ds + fs]
print("cancelled while unpacking:", seen, rc, left)
sys.exit(0 if seen and rc == -signal.SIGTERM and not left else 1)
EOF
  ck "a cancelled .d.zip run leaves no unpacked copy" "$?" "0"
  rm -f "$W/padded.d.zip"
fi
"$BIN" -probe_input "$W/PXD040281_SA_02_trim.d.zip" > "$W/pz.out" 2> "$W/pz.err"
ck "-probe_input .d.zip exit 0" "$?" "0"
has "-probe_input .d.zip status not_probed" '"file_format":"Bruker TDF","status":"not_probed"' "$W/pz.out"
ck "-probe_input .d.zip unpacks nothing" "$(find "$OPENMS_TMPDIR" -mindepth 1 | head -1)" ""

# A .d.zip is no mzML: the acquisition probe does not scan its bytes for the
# pseudo-DDA provenance of an mzML header (#322, ProbeSource::bruker). In a
# stored (not deflated) archive a member's text is there as written; here a
# note that names diaTracer as an mzML header does.
python3 -I - "$FIX" "$W/stored.d.zip" <<'EOF'
import os, sys, zipfile
src, out = sys.argv[1], sys.argv[2]
d = os.path.basename(src)
with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
    z.writestr(d + "/notes.txt", '<software id="diaTracer" version="2.2.1"/>\n')
    for f in sorted(os.listdir(src)):
        z.write(os.path.join(src, f), d + "/" + f)
EOF
has "stored .d.zip holds the diaTracer text" '<software id="diaTracer"' "$W/stored.d.zip"
"$BIN" -in "$W/stored.d.zip" -out "$W/s.tsv" "${A[@]}" > /dev/null 2> "$W/s.err"
ck "stored .d.zip exit code" "$?" "0"
has "stored .d.zip: acquisition check DDA (its bytes not read as an mzML header)" "Acquisition check: DDA" "$W/s.err"
ck "stored .d.zip same tags as .d" "$(cmp -s "$W/d.tsv" "$W/s.tsv" && echo same)" "same"

# USI: the msRun is the run name without .d / .d.zip; OpenMS's merged
# per-precursor native IDs are no PSI format, so the index is the position.
"$BIN" -in "$W/PXD040281_SA_02_trim.d.zip" -out "$W/u.tsv" -usi_collection PXD040281 "${A[@]}" > /dev/null 2>&1
ck "USI run name" "$(awk -F'\t' 'NR==1 {for (i=1;i<=NF;i++) if ($i=="usi") c=i} NR==2 {print $c}' "$W/u.tsv" | cut -d: -f1-3)" \
   "mzspec:PXD040281:PXD040281_SA_02_trim"

# dia-PASEF (a DiaFrameMsMsWindows table) is refused from analysis.tdf,
# before anything is decoded, with exit 11 and the refusal sentinel.
cp -R "$FIX" "$W/dia.d"
python3 -I - "$W/dia.d/analysis.tdf" <<'EOF'
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
db.execute("INSERT INTO DiaFrameMsMsWindowGroups (Id) VALUES (1)")
db.executemany("INSERT INTO DiaFrameMsMsWindows (WindowGroup, ScanNumBegin, ScanNumEnd, IsolationMz, "
               "IsolationWidth, CollisionEnergy) VALUES (1, ?, ?, ?, ?, 30.0)",
               [(0, 300, 500.0, 25.0), (300, 600, 525.0, 25.0), (600, 900, 550.0, 50.0)])
db.commit()
EOF
"$BIN" -in "$W/dia.d" -out "$W/dia.tsv" "${A[@]}" > /dev/null 2> "$W/dia.err"
ck "dia-PASEF refused (INCOMPATIBLE_INPUT_DATA, 11)" "$?" "11"
has "dia-PASEF message" "is dia-PASEF: analysis.tdf lists 3 isolation windows (median width 25 Th)" "$W/dia.err"
has "dia-PASEF sentinel" "^FASTAG_REFUSED reason=raw_dia windows=3 median_width=25$" "$W/dia.err"
ck "dia-PASEF no output" "$([ -e "$W/dia.tsv" ] && echo written)" ""
# -acquisition_check off hands the run to the reader. (This one is not
# really dia-PASEF -- its frames are DDA-PASEF -- so OpenMS's DIA path stops
# on it, exit 3; the point is that FASTag no longer refuses it.)
"$BIN" -in "$W/dia.d" -out "$W/dia.tsv" -acquisition_check off "${A[@]}" > /dev/null 2> "$W/dia.err"
ck "dia-PASEF with -acquisition_check off not refused" \
   "$([ $? -ne 11 ] && ! grep -q FASTAG_REFUSED "$W/dia.err" && echo yes)" "yes"

# -qc_out: the run metadata of analysis.tdf's GlobalMetadata.
qcv() { awk -F'\t' -v k="$2" '{ sub(/\r$/, "") } $1 == "qc" && $2 == k { print $3; f = 1 } END { if (!f) print "MISSING" }' "$1"; }
"$BIN" -in "$FIX" -out "$W/q.tsv" -qc_out "$W/q.qc.tsv" "${A[@]}" > /dev/null 2> "$W/q.err"
ck ".d -qc_out exit code" "$?" "0"
ck ".d -qc_out: tags unchanged" "$(cmp -s "$W/d.tsv" "$W/q.tsv" && echo same)" "same"
ck ".d qc instrument_serial_number" "$(qcv "$W/q.qc.tsv" instrument_serial_number)" "1838271.00025"
ck ".d qc start_timestamp" "$(qcv "$W/q.qc.tsv" start_timestamp)" "2022-02-25T16:48:55.043+01:00"
# bash 3.2 (macOS) cannot parse a case statement inside $(...).
m=$(qcv "$W/q.qc.tsv" instrument_model); stated=yes
case "$m" in n/a|MISSING|"") stated=no;; esac
ck ".d qc instrument_model stated" "$stated" "yes"

# -digest_out: the run metadata comes from the Bruker reader. Up to 1.18.1 the
# report parsed the .d path as mzML for its header; on Linux that threw
# std::ios_base::failure ("Is a directory") and the run exited 8.
dgv() { awk -F'\t' -v s="$2" -v k="$3" '{ sub(/\r$/, "") } $1 == s && $2 == k { print $3; f = 1 } END { if (!f) print "MISSING" }' "$1"; }
# The protease models: the source tree's data/digest unless FASTAG_DIGEST_DIR is set (a build that stages no data).
FASTAG_DIGEST_DIR=${FASTAG_DIGEST_DIR:-$2/../../data/digest} \
  "$BIN" -in "$FIX" -out "$W/dg.tsv" -digest_out "$W/dg.digest.tsv" "${A[@]}" > /dev/null 2> "$W/dg.err"
ck ".d -digest_out exit code" "$?" "0"
ck ".d -digest_out: tags unchanged" "$(cmp -s "$W/d.tsv" "$W/dg.tsv" && echo same)" "same"
ck ".d -digest_out: no mzML header read" "$(grep -c 'could not read the run header' "$W/dg.err")" "0"
ck ".d digest native_id_format (Bruker TDF)" "$(dgv "$W/dg.digest.tsv" meta native_id_format)" "MS:1002818"
m=$(dgv "$W/dg.digest.tsv" meta instrument_model); stated=yes
case "$m" in -|MISSING|"") stated=no;; esac
ck ".d digest instrument_model stated" "$stated" "yes"
ck ".d digest call reason" "$(dgv "$W/dg.digest.tsv" call reason)" "timstof"

# A .d without analysis.tdf is not a timsTOF run.
mkdir -p "$W/empty.d"
"$BIN" -in "$W/empty.d" -out "$W/e.tsv" "${A[@]}" > /dev/null 2> "$W/e.err"
ck "empty .d exit code (INPUT_FILE_CORRUPT)" "$?" "3"
has "empty .d message" "no analysis.tdf" "$W/e.err"
# The probe checks the layout as the run does (1.24): an Agilent .d (AcqData),
# a zip without a .d holding analysis.tdf, and TSF data exit 3 with the reason.
mkdir -p "$W/agilent.d/AcqData"
"$BIN" -probe_input "$W/agilent.d" > "$W/pa.out" 2> "$W/pa.err"
ck "-probe_input Agilent .d: exit 3" "$?" "3"
has "-probe_input Agilent .d: the run's reason" "has no analysis.tdf: not a timsTOF .d directory" "$W/pa.err"
ck "-probe_input Agilent .d: no record" "$(wc -c < "$W/pa.out" | tr -d ' ')" "0"
mkdir -p "$W/tsf.d"; : > "$W/tsf.d/analysis.tsf"
"$BIN" -probe_input "$W/tsf.d" > /dev/null 2> "$W/pt.err"
ck "-probe_input TSF .d: exit 3" "$?" "3"
has "-probe_input TSF .d: says TSF" "without ion mobility (analysis.tsf)" "$W/pt.err"
printf 'x' > "$W/notzip.d.zip"
"$BIN" -probe_input "$W/notzip.d.zip" > /dev/null 2> "$W/pn.err"
ck "-probe_input a .d.zip that is no zip: exit 3" "$?" "3"
has "-probe_input a .d.zip that is no zip: says so" "cannot be read as a ZIP archive" "$W/pn.err"

[ $fail -eq 0 ] && echo PASS
exit $fail
