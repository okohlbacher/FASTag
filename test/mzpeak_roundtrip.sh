#!/usr/bin/env bash
# mzPeak in and out, on the vendored fixture, with no external data.
#
#   mzpeak_roundtrip.sh <FASTag> <fixture.mzML> <outdir>
#
# The tool writes an mzPeak archive from the mzML (-out_spectra), then tags
# that archive, and the tag TSV must be BYTE-IDENTICAL to the one from the
# mzML: same spectra, same rows, same order. The archive holds exactly the
# spectra that carried a reported tag -- a subset -- so the equality is
# checked alongside the counts: the writer's "Wrote N spectra" and the
# reader's "N MS2 spectra" must both equal the number of distinct spectra in
# the mzML tag list, and that number must be strictly between 0 and the
# fixture's 139 MS2. A reader returning zero peaks or zero precursors with
# exit 0 -- the silent failure this project has met three times -- shows up
# here as 0 MS2 and an empty TSV, not as a green run.
#
# What this cannot see: a halved intensity, a dropped second precursor, a
# zeroed retention time. Tagging ranks intensities and reads one precursor's
# m/z and charge, so those leave every tag untouched. mzpeak_stream_test
# compares the fields themselves; this script proves the TOOL end to end.
#
# The archives are left in <outdir> for mzpeak_validate.sh (a ctest fixture).
# Exits 77 (ctest SKIP) when the binary was built without mzPeak support, or
# when OpenMS's shared data is unreachable; anything else that goes wrong is
# a failure, not a skip.
set -u
export LC_ALL=C
BIN="$1"; MZ="$2"; OUT="$3"

[ -r "$MZ" ] || { echo "SKIP: fixture not readable: $MZ" >&2; exit 77; }
# The only initialisation failure that is not this test's business: OpenMS
# cannot find its shared data (CV terms, residues). A loader error or a crash
# is not a skip.
if ! HELP=$("$BIN" --help 2>&1); then
  if printf '%s' "$HELP" | grep -qiE 'OPENMS_DATA_PATH|share/OpenMS|shared data'; then
    echo "SKIP: OpenMS shared data unreachable; set OPENMS_DATA_PATH" >&2; exit 77
  fi
  echo "FAIL: $BIN --help failed:"; printf '%s\n' "$HELP" | tail -5; exit 1
fi

rm -rf "$OUT"; mkdir -p "$OUT"
# Explicit, not the defaults: the subset property below (some but not all
# spectra tagged) holds at 20 ppm on this ion-trap fixture, and a future
# change of defaults must not turn a test into a tolerance question.
A=(-fragment_tolerance 20 -fragment_tolerance_unit ppm)
fail=0
ck() { if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1: got '$2' want '$3'"; fail=1; fi; }
# -tolerance_by_analyzer off: the writing runs read the mzML's ITMS filter strings and so tag at 0.5 Da,
# while an archive written by OpenMS without OpenMS/OpenMS#10955 has no filter strings and tags at
# -fragment_tolerance. FASTag's pin has #10955 from 24a64afafc; the option stays off so this test holds
# against an older OpenMS too, and mzpeak_tolerance_by_analyzer tests the option on mzPeak input (it
# passes against the pin, and SKIPs against an OpenMS without #10955).
run() { local name="$1"; shift; "$BIN" "$@" -tolerance_by_analyzer off >"$OUT/$name.log" 2>&1; }
ms2()   { grep -oE '[0-9]+ MS2 spectra' "$1" | head -1 | cut -d' ' -f1; }
wrote() { grep -oE 'Wrote [0-9]+ spectra' "$1" | head -1 | cut -d' ' -f2; }
rows()  { [ -s "$1" ] || { echo MISSING; return; }; echo $(( $(grep -c . "$1") - 1 )); }
# cmp is in diffutils everywhere this runs, Git for Windows included; diff -q
# is the fallback should a runner lack it.
same()  { if command -v cmp >/dev/null 2>&1; then cmp -s "$1" "$2"; else diff -q "$1" "$2" >/dev/null 2>&1; fi; }
identical() { if same "$2" "$3"; then echo "  ok   $1"; else echo "  FAIL $1: $2 and $3 differ"; diff "$2" "$3" | head -5; fail=1; fi; }

# A. The reference: mzML on the production path (no -out_spectra, so the
#    fast indexed reader). 139 is a property of the fixture.
run a -in "$MZ" -out "$OUT/a.tsv" -threads 4 "${A[@]}"
ck "mzML run exits 0" "$?" "0"
ck "mzML run reports 139 MS2 spectra" "$(ms2 "$OUT/a.log")" "139"
ROWS=$(rows "$OUT/a.tsv")
ck "mzML run produced tags" "$([ "$ROWS" != MISSING ] && [ "$ROWS" -gt 0 ] && echo yes)" "yes"
TAGGED=$(tail -n +2 "$OUT/a.tsv" | cut -f1 | sort -u | wc -l | tr -d ' ')
ck "some but not all spectra carry a tag (0 < $TAGGED < 139)" \
   "$([ "$TAGGED" -gt 0 ] && [ "$TAGGED" -lt 139 ] && echo yes)" "yes"

# B. Write the archive. This is where a build without mzPeak says so.
run b -in "$MZ" -out "$OUT/b.tsv" -out_spectra "$OUT/rt.mzpeak" -threads 4 "${A[@]}"
rc=$?
if grep -q "This build has no mzPeak support" "$OUT/b.log"; then
  echo "SKIP: this build has no mzPeak support" >&2; exit 77
fi
ck "mzML -> mzpeak write exits 0" "$rc" "0"
ck "archive written" "$([ -s "$OUT/rt.mzpeak" ] && echo yes)" "yes"
# The writing run reads through OnDiscMSExperiment, not the fast reader: the
# two mzML paths are pinned to each other here, for free.
identical "tags with -out_spectra == tags without (both mzML readers agree)" "$OUT/a.tsv" "$OUT/b.tsv"
ck "wrote exactly the tagged spectra ($TAGGED)" "$(wrote "$OUT/b.log")" "$TAGGED"

# C. Tag the archive: byte-identical to the mzML run.
run c -in "$OUT/rt.mzpeak" -out "$OUT/c.tsv" -threads 4 "${A[@]}"
ck "mzpeak run exits 0" "$?" "0"
ck "mzpeak run sees exactly the tagged spectra ($TAGGED MS2)" "$(ms2 "$OUT/c.log")" "$TAGGED"
identical "tags from mzpeak == tags from mzML (4 threads)" "$OUT/a.tsv" "$OUT/c.tsv"

# D. Thread-count determinism smoke (1 vs 4).
run d -in "$OUT/rt.mzpeak" -out "$OUT/d.tsv" -threads 1 "${A[@]}"
ck "mzpeak run at 1 thread exits 0" "$?" "0"
identical "mzpeak 1 thread == 4 threads" "$OUT/c.tsv" "$OUT/d.tsv"

# E. Archive -> archive: precursors from an mzPeak-sourced spectrum, read in
#    a second pass over the input. Then tag THAT.
run e -in "$OUT/rt.mzpeak" -out "$OUT/e.tsv" -out_spectra "$OUT/rt2.mzpeak" -threads 4 "${A[@]}"
ck "mzpeak -> mzpeak write exits 0" "$?" "0"
ck "second archive written" "$([ -s "$OUT/rt2.mzpeak" ] && echo yes)" "yes"
ck "second write kept all $TAGGED spectra" "$(wrote "$OUT/e.log")" "$TAGGED"
identical "tags while re-writing == tags from mzML" "$OUT/a.tsv" "$OUT/e.tsv"
run e2 -in "$OUT/rt2.mzpeak" -out "$OUT/e2.tsv" -threads 4 "${A[@]}"
ck "re-written archive tags (exit)" "$?" "0"
ck "re-written archive sees $TAGGED MS2" "$(ms2 "$OUT/e2.log")" "$TAGGED"
identical "tags from re-written archive == tags from mzML" "$OUT/a.tsv" "$OUT/e2.tsv"

# F. Archive -> mzML, and tag that: the second pass feeding the mzML writer.
run f -in "$OUT/rt.mzpeak" -out "$OUT/f.tsv" -out_spectra "$OUT/rt3.mzML" -threads 4 "${A[@]}"
ck "mzpeak -> mzML write exits 0" "$?" "0"
ck "mzML from the archive kept all $TAGGED spectra" "$(wrote "$OUT/f.log")" "$TAGGED"
run g -in "$OUT/rt3.mzML" -out "$OUT/g.tsv" -threads 4 "${A[@]}"
ck "mzML from the archive tags (exit)" "$?" "0"
identical "tags from the archive's mzML == tags from mzML" "$OUT/a.tsv" "$OUT/g.tsv"

# H. Subsampling on an archive: the reader drops the skipped spectra as it
#    streams; the selection and the rows are those of every thread count,
#    and a subset of the full run's rows.
run h1 -in "$OUT/rt.mzpeak" -out "$OUT/h1.tsv" -threads 1 -subsample_fraction 0.5 "${A[@]}"
ck "subsampled archive run at 1 thread exits 0" "$?" "0"
run h4 -in "$OUT/rt.mzpeak" -out "$OUT/h4.tsv" -threads 4 -subsample_fraction 0.5 "${A[@]}"
ck "subsampled archive run at 4 threads exits 0" "$?" "0"
identical "subsampled archive: 1 thread == 4 threads" "$OUT/h1.tsv" "$OUT/h4.tsv"
HROWS=$(rows "$OUT/h1.tsv")
ck "subsampling kept some but not all rows (0 < $HROWS < $ROWS)" \
   "$([ "$HROWS" != MISSING ] && [ "$HROWS" -gt 0 ] && [ "$HROWS" -lt "$ROWS" ] && echo yes)" "yes"
EXTRA=$(tail -n +2 "$OUT/h1.tsv" | sort | comm -23 - <(tail -n +2 "$OUT/c.tsv" | sort) | wc -l | tr -d ' ')
ck "subsampled rows are rows of the full run" "$EXTRA" "0"

# I. 1.18: -qc_out <name>.mzQC in the same run embeds the mzQC as the member
#    run.mzQC (src/MzPeakEmbed.h): stored, at the root, listed in the index
#    (entity_type/data_kind "other", MS:1003160, SHA-512), the index still
#    last; byte-identical to the -qc_out file; the tags of the archive
#    unchanged; mzpeak_validate.sh reads rt-qc.mzpeak too. A TSV -qc_out
#    embeds nothing, and a failed commit keeps no archive.
run i -in "$MZ" -out "$OUT/i.tsv" -out_spectra "$OUT/rt-qc.mzpeak" -qc_out "$OUT/i.mzQC" -threads 4 "${A[@]}"
ck "write with -qc_out .mzQC exits 0" "$?" "0"
identical "tags with the embedded mzQC == tags from mzML" "$OUT/a.tsv" "$OUT/i.tsv"
if grep -qi "cannot embed the mzQC" "$OUT/i.log"; then
  # OpenMS's mzPeak writer needs libzip, so a build with mzPeak support has it: not finding it is a build bug.
  echo "  FAIL the build found no libzip (CMake: find_package(libzip)), so it refuses to embed the mzQC"; fail=1
else
  ck "the log names the embedded member" "$(grep -c 'Embedded the mzQC as run.mzQC' "$OUT/i.log")" "1"
  PY=$(command -v python3 2>/dev/null || command -v python 2>/dev/null || true)
  if [ -z "$PY" ]; then echo "  FAIL no python to read the archive"; fail=1; else
  ck "the archive holds run.mzQC as specified" "$("$PY" -I - "$OUT/rt-qc.mzpeak" "$OUT/i.mzQC" "$OUT/rt.mzpeak" <<'PYEOF'
import hashlib, json, sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); plain = zipfile.ZipFile(sys.argv[3])
names = [i.filename for i in z.infolist()]
assert names[-1] == "mzpeak_index.json", names
assert all(i.compress_type == zipfile.ZIP_STORED for i in z.infolist()), "a member is compressed"
data = z.read("run.mzQC")
assert data == open(sys.argv[2], "rb").read(), "run.mzQC differs from the -qc_out file"
files = json.loads(z.read("mzpeak_index.json"))["files"]
e = [f for f in files if f["name"] == "run.mzQC"]
assert len(e) == 1, e
e = e[0]
assert e["entity_type"] == "other" and e["data_kind"] == "other" and e["column_mapping"] == [], e
assert e["parameters"] == [{"accession": "MS:1003160", "name": "mzQC format"}], e
assert e["checksum"] == hashlib.sha512(data).hexdigest(), "checksum"
# Everything else as in an archive written without -qc_out.
pf = json.loads(plain.read("mzpeak_index.json"))["files"]
assert [f for f in files if f["name"] != "run.mzQC"] == pf, "the other index entries changed"
assert sorted(n for n in names if n != "run.mzQC") == sorted(i.filename for i in plain.infolist())
for n in names:
    if n not in ("run.mzQC", "mzpeak_index.json"):
        assert z.read(n) == plain.read(n), n
print("yes")
PYEOF
)" "yes"
  fi
fi
run j -in "$OUT/rt-qc.mzpeak" -out "$OUT/j.tsv" -threads 4 "${A[@]}"
ck "the archive with run.mzQC tags (exit)" "$?" "0"
identical "tags from the archive with run.mzQC == tags from mzML" "$OUT/a.tsv" "$OUT/j.tsv"
run k -in "$MZ" -out "$OUT/k.tsv" -out_spectra "$OUT/k.mzpeak" -qc_out "$OUT/k.qc.tsv" -threads 4 "${A[@]}"
ck "write with a TSV -qc_out exits 0" "$?" "0"
ck "a TSV -qc_out embeds nothing" "$(grep -c 'Embedded the mzQC' "$OUT/k.log")" "0"
mkdir -p "$OUT/fail"
FASTAG_TEST_HOOKS=1 FASTAG_TEST_FAIL_RENAME=l.tsv run l -in "$MZ" -out "$OUT/fail/l.tsv" \
  -out_spectra "$OUT/fail/l.mzpeak" -qc_out "$OUT/fail/l.mzQC" -threads 4 "${A[@]}"
ck "a failed commit exits 5" "$?" "5"
ck "a failed commit keeps nothing" "$(ls -A "$OUT/fail" | tr '\n' ' ')" ""
rm -rf "$OUT/fail" "$OUT/k.mzpeak"

[ "$fail" -eq 0 ] || { echo "mzpeak_roundtrip: FAILED (logs in $OUT)"; exit 1; }
echo "mzpeak_roundtrip: all checks passed (139 MS2, $TAGGED tagged, $ROWS rows, $HROWS subsampled)"
