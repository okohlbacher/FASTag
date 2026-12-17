#!/usr/bin/env bash
# An mzML whose userParam names hold a non-ASCII character, against the real
# binary (test/fixtures/nonascii_userparam.mzML: 6 MS2 of Ecoli_MS2_small.mzML,
# each with `Column temperature (°C)`; make_nonascii_fixture.py). Since
# OpenMS/OpenMS#11046 OpenMS refuses such a file, and under -out_spectra FASTag
# reads its input through OpenMS:
#   - without -out_spectra the file is tagged (exit 0), with the tags of the
#     same file with the names in ASCII, tagged with -out_spectra
#   - with -out_spectra the run exits 3 with OpenMS's message on TOPPBase's
#     "Error: Unable to read file (" line, as before, and then a line that says
#     to run again without -out_spectra; no output is left
#   - another ParseError under -out_spectra (a truncated ASCII file) is
#     reported as before, without that line; so is the non-ASCII refusal of a
#     truncated file, unless FASTag's own reader takes it (then the advice is
#     right and the line is there)
# Exits 77 (ctest SKIP) when the binary cannot start, and, after the checks
# that do not need it, when the OpenMS it uses accepts such names (before
# OpenMS#11046).
set -u
export LC_ALL=C LANG=C
BIN="$1"
FIX="$2"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-nonascii.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
ARGS=(-threads 2)
HINT="Run FASTag again without -out_spectra"
OPENMS_MSG="Meta value names must not contain non-ASCII characters"

# The fixture with the degree sign (UTF-8 C2 B0) as "dg": same length, so the
# index still holds.
deg=$(printf '\302\260')
sed "s/($deg"C")/(dgC)/" "$FIX" > "$TMP/ascii.mzML"
[ "$(wc -c < "$FIX")" = "$(wc -c < "$TMP/ascii.mzML")" ] || fail "the ASCII copy changed length"
grep -q "$deg" "$TMP/ascii.mzML" && fail "the ASCII copy still holds the degree sign"
grep -q "$deg" "$FIX" || fail "the fixture holds no degree sign"

# Without -out_spectra: tagged, no hint.
"$BIN" -in "$FIX" -out "$TMP/plain.tsv" "${ARGS[@]}" >"$TMP/plain.log" 2>&1 \
  || { cat "$TMP/plain.log" >&2; fail "without -out_spectra the run did not exit 0"; }
[ "$(wc -l < "$TMP/plain.tsv")" -gt 1 ] || fail "without -out_spectra no tags were written"
grep -q "$HINT" "$TMP/plain.log" && fail "the hint appeared in a run without -out_spectra"

# The ASCII copy with -out_spectra: the same tags.
"$BIN" -in "$TMP/ascii.mzML" -out "$TMP/ascii.tsv" -out_spectra "$TMP/ascii.spectra.mzML" "${ARGS[@]}" \
  >"$TMP/ascii.log" 2>&1 || { cat "$TMP/ascii.log" >&2; fail "the ASCII copy with -out_spectra did not exit 0"; }
cmp -s "$TMP/plain.tsv" "$TMP/ascii.tsv" || fail "the tags differ between the fixture and its ASCII copy"
[ -s "$TMP/ascii.spectra.mzML" ] || fail "the ASCII copy's -out_spectra file is missing"

# Another ParseError under -out_spectra: TOPPBase's message alone.
head -c 30000 "$TMP/ascii.mzML" > "$TMP/cut_ascii.mzML"
"$BIN" -in "$TMP/cut_ascii.mzML" -out "$TMP/c.tsv" -out_spectra "$TMP/c.mzML" "${ARGS[@]}" >"$TMP/c.log" 2>&1
rc=$?
[ "$rc" = 3 ] || { cat "$TMP/c.log" >&2; fail "a truncated ASCII file with -out_spectra exited $rc, not 3"; }
grep -q "^Error: Unable to read file (" "$TMP/c.log" || fail "a truncated file lost TOPPBase's message"
grep -q "$HINT" "$TMP/c.log" && fail "the hint appeared for another ParseError"

# The fixture with -out_spectra.
"$BIN" -in "$FIX" -out "$TMP/o.tsv" -out_spectra "$TMP/o.mzML" "${ARGS[@]}" >"$TMP/o.log" 2>&1
rc=$?
if [ "$rc" = 0 ]; then
  echo "SKIP: this OpenMS accepts non-ASCII userParam names (before OpenMS/OpenMS#11046); the checks without it passed" >&2
  exit 77
fi
[ "$rc" = 3 ] || { cat "$TMP/o.log" >&2; fail "with -out_spectra the run exited $rc, not 3"; }
err_at=$(grep -n "^Error: Unable to read file (.*$OPENMS_MSG" "$TMP/o.log" | head -1 | cut -d: -f1)
hint_at=$(grep -n -- "^-out_spectra reads the input through OpenMS.*$HINT" "$TMP/o.log" | head -1 | cut -d: -f1)
[ -n "$err_at" ] || { cat "$TMP/o.log" >&2; fail "OpenMS's message is not on TOPPBase's Error line"; }
[ -n "$hint_at" ] || { cat "$TMP/o.log" >&2; fail "no hint to run again without -out_spectra"; }
[ "$hint_at" -gt "$err_at" ] || fail "the hint comes before the error"
[ "$(grep -c "$HINT" "$TMP/o.log")" = 1 ] || fail "the hint appeared more than once"
for f in o.tsv o.mzML; do [ -e "$TMP/$f" ] && fail "the refused run left $f"; done
ls -A "$TMP" | grep -q "fastag-tmp" && fail "the refused run left a temporary file"

# The non-ASCII refusal of a truncated file: the hint only where a run
# without -out_spectra gets past it.
head -c 30000 "$FIX" > "$TMP/cut.mzML"
"$BIN" -in "$TMP/cut.mzML" -out "$TMP/cn.tsv" "${ARGS[@]}" >"$TMP/cn.log" 2>&1
plain_rc=$?
"$BIN" -in "$TMP/cut.mzML" -out "$TMP/co.tsv" -out_spectra "$TMP/co.mzML" "${ARGS[@]}" >"$TMP/co.log" 2>&1
rc=$?
[ "$rc" = 3 ] || { cat "$TMP/co.log" >&2; fail "a truncated fixture with -out_spectra exited $rc, not 3"; }
grep -q "$OPENMS_MSG" "$TMP/co.log" || fail "a truncated fixture: no OpenMS refusal"
if [ "$plain_rc" = 0 ]; then
  grep -q "$HINT" "$TMP/co.log" || fail "a truncated fixture FASTag's reader takes: no hint"
else
  grep -q "$HINT" "$TMP/co.log" && fail "a truncated fixture FASTag's reader turns down got the hint (exit $plain_rc without -out_spectra)"
fi

echo "PASS: nonascii_userparam_cli_test"
