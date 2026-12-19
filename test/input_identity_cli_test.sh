#!/usr/bin/env bash
# 1.26 (src/FileIdentity.h): a run whose input is replaced while it reads it fails with exit 2
# (INPUT_FILE_NOT_READABLE), says so once, and writes no output file. Against the real binary, with two test
# hooks (live only with FASTAG_TEST_HOOKS=1) that rename another file onto the input:
#   FASTAG_TEST_RENAME_ONTO_INPUT after the run opened the input and before each thread's reader opens it again
#   (a) mzML through FASTag's reader: the threads' reader copies refuse the other file
#   (b) MGF: likewise
#   (c) mzML with -out_spectra, read through OpenMS's OnDiscMSExperiment, whose copies open the path again
#       unchecked: the run's last check (TOPPFASTag::main_) finds the change
#   (d) .mzML.gz, read while its index pass runs and (FASTAG_GZ_OVERLAP=0) after it, and .mgf.gz: after the
#       pass the gzip cursors refuse the other file; the live read does not, only the run's last check finds it
#   (e) -out to /dev/stdout (written directly) with -out_spectra, the other file a byte-identical copy (so
#       OpenMS's copies read on): stdout got the rows; the message says that no output file was written and
#       names /dev/stdout
#   FASTAG_TEST_RENAME_ONTO_INPUT_IN_OPEN inside the reader's first open, between the open and its reads by the
#   path:
#   (f) mzML and MGF: the reader refuses the open; the run says so once
# Each time an earlier -out stays as it was and nothing is left behind; the same run without the hook exits 0.
# The message checked is the run's last check's (TOPPFASTag::main_), whatever came before it; the readers' and
# cursors' own refusals are checked by input_identity_test.
# POSIX only: on Windows FASTag's readers refuse a rename onto the input. Exits 77 (ctest SKIP) there and
# when the binary cannot start.
set -u
export LC_ALL=C LANG=C
BIN="$1"
MZML="$2"   # test/fixtures/Ecoli_MS2_small.mzML
MGF="$3"    # test/fixtures/Ecoli_MS2_small.mgf
OTHER_MZML="$4"
OTHER_MGF="$5"

case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) echo "SKIP: Windows refuses a rename onto an open input" >&2; exit 77 ;; esac
if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
command -v gzip > /dev/null || { echo "SKIP: no gzip" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-input-identity.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
export FASTAG_TEST_HOOKS=1
mkdir -p "$TMP/gz"
for f in "$MZML" "$MGF" "$OTHER_MZML" "$OTHER_MGF"; do gzip -c "$f" > "$TMP/gz/${f##*/}.gz"; done
gz() { echo "$TMP/gz/${1##*/}.gz"; }

# replaced NAME HOOK INPUT OTHER [OPTIONS...]: a run of a copy of INPUT whose copy of OTHER the test hook HOOK
# renames onto it. OPTIONS, and FASTAG_* settings in the environment, apply to the control run as well.
replaced() {
  local name="$1" hook="$2" input="$3" other="$4"
  shift 4
  local base="${input##*/}"
  local ext="${base#*.}" d="$TMP/$name"
  mkdir -p "$d"
  cp "$input" "$d/in.$ext"
  echo earlier > "$d/out.tsv"
  # The control: the same run, the input left alone. What it wrote (an -out_spectra in $d too) goes again.
  "$BIN" -in "$d/in.$ext" -out "$d/control.tsv" -threads 2 "$@" > "$d/control.log" 2>&1 \
    || { cat "$d/control.log" >&2; fail "$name: the run without the hook did not exit 0"; }
  find "$d" -mindepth 1 ! -name "in.$ext" ! -name out.tsv -exec rm -rf {} +
  cp "$other" "$d/other.$ext"
  env "$hook=$d/other.$ext" "$BIN" -in "$d/in.$ext" -out "$d/out.tsv" -threads 2 "$@" > "$d/run.log" 2>&1
  local rc=$?
  grep -q "^FASTAG_TEST renamed onto the input" "$d/run.log" || { cat "$d/run.log" >&2; fail "$name: the hook did not rename"; }
  grep -q "^FASTAG_TEST renamed onto the input.*failed" "$d/run.log" && { cat "$d/run.log" >&2; fail "$name: the rename failed"; }
  [ "$rc" = 2 ] || { cat "$d/run.log" >&2; fail "$name: exit $rc, not 2"; }
  local said
  said=$(grep -cF "Input '$d/in.$ext' changed while FASTag was reading it: another file has taken its name." "$d/run.log")
  [ "$said" = 1 ] || { cat "$d/run.log" >&2; fail "$name: the change is said $said times, not once"; }
  grep -qF "another file has taken its name. Run FASTag again on a file that stays unchanged until the run ends. No output was written." "$d/run.log" \
    || { cat "$d/run.log" >&2; fail "$name: the message does not say that no output was written"; }
  [ "$(cat "$d/out.tsv")" = earlier ] || fail "$name: the earlier -out was replaced"
  local left
  left=$(ls -A "$d" | grep -v -x -e "in.$ext" -e out.tsv -e run.log)
  [ -z "$left" ] || fail "$name: files left: $left"
  echo "ok: $name"
}

H=FASTAG_TEST_RENAME_ONTO_INPUT
replaced mzml "$H" "$MZML" "$OTHER_MZML"
replaced mgf "$H" "$MGF" "$OTHER_MGF"
replaced out_spectra "$H" "$MZML" "$OTHER_MZML" -out_spectra "$TMP/out_spectra/spectra.mzML"
replaced mzml_gz_live "$H" "$(gz "$MZML")" "$(gz "$OTHER_MZML")"
FASTAG_GZ_OVERLAP=0 replaced mzml_gz_after_pass "$H" "$(gz "$MZML")" "$(gz "$OTHER_MZML")"
replaced mgf_gz "$H" "$(gz "$MGF")" "$(gz "$OTHER_MGF")"
replaced mzml_in_open "${H}_IN_OPEN" "$MZML" "$OTHER_MZML"
replaced mgf_in_open "${H}_IN_OPEN" "$MGF" "$OTHER_MGF"

# (e) -out /dev/stdout: rows went to stdout before the change was found; the message says so.
d="$TMP/stdout"
mkdir -p "$d"
cp "$MZML" "$d/in.mzML"
cp "$MZML" "$d/other.mzML"
FASTAG_TEST_RENAME_ONTO_INPUT="$d/other.mzML" "$BIN" -in "$d/in.mzML" -out /dev/stdout \
  -out_spectra "$d/spectra.mzML" -threads 2 > "$d/stdout.tsv" 2> "$d/run.log"
rc=$?
[ "$rc" = 2 ] || { cat "$d/run.log" >&2; fail "stdout: exit $rc, not 2"; }
rows=$(awk -F '\t' 'NF >= 10 && $2 ~ /^[A-Z]/ { n++ } END { print n + 0 }' "$d/stdout.tsv")
[ "$rows" -gt 100 ] || fail "stdout: $rows rows on stdout; the case needs a run that wrote rows there"
left=$(ls -A "$d" | grep -v -x -e in.mzML -e run.log -e stdout.tsv)
[ -z "$left" ] || fail "stdout: files left: $left"
grep -qF "another file has taken its name. Run FASTag again on a file that stays unchanged until the run ends. No output file was written; do not use what was written to '/dev/stdout'." "$d/run.log" \
  || { cat "$d/run.log" >&2; fail "stdout: the message does not name /dev/stdout"; }
grep -qF "No output was written." "$d/run.log" && fail "stdout: the message says no output was written"
echo "ok: stdout"
echo "input_identity_cli_test: all checks passed"
