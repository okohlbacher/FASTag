#!/usr/bin/env bash
# CTD diff against the previous release (1.21 CI gate): every difference between the baseline's -write_ctd and
# this build's is declared, in data/cli/removed-options.tsv or in the CHANGELOG since the baseline's release
# (tools/ctd_diff.py). The baseline is FASTAG_SCORE_BASELINE_BIN (CI: the release pinned in
# .github/env/score-baseline) or FASTAG_BASELINE_BIN; SKIPs (77) without one. Also checks the checker on the
# fixture CTD of 1.20.0 against itself (no difference) and on a made-up undeclared removal (fails).
#
#   ctd_diff_test.sh <FASTag> <source dir>
set -u
BIN="$1"; SRC="$2"
PY=""
for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY="$c"; break; }; done
[ -n "$PY" ] || { echo "SKIP: no python3" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-ctd-diff.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
D="$SRC/tools/ctd_diff.py" TSV="$SRC/data/cli/removed-options.tsv" CL="$SRC/CHANGELOG.md"
FIX="$SRC/gui/src/fixtures/ini/fastag-1.20.0.ctd"
# the checker itself
"$PY" "$D" "$FIX" "$FIX" "$TSV" "$CL" > "$TMP/self.log" 2>&1 || { cat "$TMP/self.log" >&2; fail "the 1.20.0 CTD differs from itself"; }
grep -q "0 differences" "$TMP/self.log" || fail "the 1.20.0 CTD against itself: differences"
sed 's/<ITEM name="max_tags" [^>]*\/>//' "$FIX" > "$TMP/cut.ctd"
"$PY" "$D" "$FIX" "$TMP/cut.ctd" "$TSV" "$CL" > "$TMP/cut.log" 2>&1 && fail "an undeclared removal (-max_tags) passed"
grep -q "UNDECLARED: -max_tags removed" "$TMP/cut.log" || fail "an undeclared removal is not named"
BASE=${FASTAG_SCORE_BASELINE_BIN:-${FASTAG_BASELINE_BIN:-}}
if [ -z "$BASE" ] || [ ! -x "$BASE" ]; then
  echo "SKIP: no baseline (FASTAG_SCORE_BASELINE_BIN or FASTAG_BASELINE_BIN); the checker passed its own cases" >&2
  exit 77
fi
mkdir -p "$TMP/b" "$TMP/c"
"$BASE" -write_ctd "$TMP/b" > /dev/null 2>&1 && [ -s "$TMP/b/FASTag.ctd" ] || fail "baseline -write_ctd"
"$BIN" -write_ctd "$TMP/c" > /dev/null 2>&1 && [ -s "$TMP/c/FASTag.ctd" ] || fail "-write_ctd"
"$PY" "$D" "$TMP/b/FASTag.ctd" "$TMP/c/FASTag.ctd" "$TSV" "$CL" --report > "$TMP/diff.log" 2>&1
rc=$?
cat "$TMP/diff.log"
[ $rc = 0 ] || fail "CTD differences against $("$BASE" --version 2>/dev/null | head -1) that neither removed-options.tsv nor the CHANGELOG declares"
echo "ctd_diff_test: passed against $BASE"
