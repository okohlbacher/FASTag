#!/usr/bin/env bash
# 1.26 (src/FileIdentity.h): a run whose input is replaced while it reads it fails with exit 2
# (INPUT_FILE_NOT_READABLE), says so, and writes no output. Against the real binary, with the test hook
# FASTAG_TEST_RENAME_ONTO_INPUT (live only with FASTAG_TEST_HOOKS=1), which renames another file onto the
# input after the run opened it and before each thread's reader opens it again:
#   (a) mzML through FASTag's reader: the threads' reader copies refuse the other file
#   (b) MGF: likewise
#   (c) mzML with -out_spectra, read through OpenMS's OnDiscMSExperiment, whose copies open the path again
#       unchecked: the run's last check (TOPPFASTag::main_) finds the change
# Each time an earlier -out stays as it was; the same run without the hook exits 0.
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
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-input-identity.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
export FASTAG_TEST_HOOKS=1

# replaced NAME INPUT OTHER [OPTIONS...]: a run of a copy of INPUT whose copy of OTHER is renamed onto it.
replaced() {
  local name="$1" input="$2" other="$3"
  shift 3
  local ext="${input##*.}" d="$TMP/$name"
  mkdir -p "$d"
  cp "$input" "$d/in.$ext"
  echo earlier > "$d/out.tsv"
  # The control: the same run, the input left alone. What it wrote (an -out_spectra in $d too) goes again.
  "$BIN" -in "$d/in.$ext" -out "$d/control.tsv" -threads 2 "$@" > "$d/control.log" 2>&1 \
    || { cat "$d/control.log" >&2; fail "$name: the run without the hook did not exit 0"; }
  find "$d" -mindepth 1 ! -name "in.$ext" ! -name out.tsv -exec rm -rf {} +
  cp "$other" "$d/other.$ext"
  FASTAG_TEST_RENAME_ONTO_INPUT="$d/other.$ext" "$BIN" -in "$d/in.$ext" -out "$d/out.tsv" -threads 2 "$@" \
    > "$d/run.log" 2>&1
  local rc=$?
  grep -q "^FASTAG_TEST renamed onto the input$" "$d/run.log" || { cat "$d/run.log" >&2; fail "$name: the hook did not rename"; }
  [ "$rc" = 2 ] || { cat "$d/run.log" >&2; fail "$name: exit $rc, not 2"; }
  grep -qF "Input '$d/in.$ext' changed while FASTag was reading it: another file has taken its name." "$d/run.log" \
    || { cat "$d/run.log" >&2; fail "$name: the message does not say that the input changed"; }
  grep -qF "No output was written." "$d/run.log" || fail "$name: the message does not say that no output was written"
  [ "$(cat "$d/out.tsv")" = earlier ] || fail "$name: the earlier -out was replaced"
  local left
  left=$(ls -A "$d" | grep -v -x -e "in.$ext" -e out.tsv -e run.log)
  [ -z "$left" ] || fail "$name: files left: $left"
  echo "ok: $name"
}

replaced mzml "$MZML" "$OTHER_MZML"
replaced mgf "$MGF" "$OTHER_MGF"
replaced out_spectra "$MZML" "$OTHER_MZML" -out_spectra "$TMP/out_spectra/spectra.mzML"
echo "input_identity_cli_test: all checks passed"
