#!/usr/bin/env bash
# tools/baseline_interface_report.sh on stub identity reports (no FASTag run): interface rows that differ are
# reported as INFO and do not fail; any other failing row, or nothing to excuse, still fails.
set -u
CHECK="$1"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-iface-report.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
nfail=0
t() { printf '%s\t%s\t%s\t%s\t%s\n' "$@"; }
want() { # rc file what
  bash "$CHECK" "$TMP/$2" > "$TMP/$2.out" 2>&1; got=$?
  if [ $got = "$1" ]; then echo "ok   $3"; else echo "FAIL $3: exit $got, want $1" >&2; cat "$TMP/$2.out" >&2; nfail=$((nfail + 1)); fi
}
{ t label case threads item status; t fx plain 1 tags.tsv SAME; t fx interface - helphelp.txt "DIFF (baseline line 79 changed)"
  t fx interface - FASTag.ctd "DIFF (baseline line 78 changed)"; t fx interface - tool.ini SAME; } > "$TMP/a.tsv"
want 0 a.tsv "only interface rows differ: reported, passes"
grep -q $'\tINFO (interface reported, not compared: DIFF (baseline line 79 changed))$' "$TMP/a.tsv" \
  && echo "ok   the row is rewritten to INFO" || { echo "FAIL the row is not rewritten" >&2; nfail=$((nfail + 1)); }
[ "$(grep -c 'interface reported' "$TMP/a.tsv.out")" = 2 ] && echo "ok   both rows printed" || { echo "FAIL rows not printed" >&2; nfail=$((nfail + 1)); }
{ t label case threads item status; t fx plain 1 tags.tsv "DIFF (line 3)"; t fx interface - tool.ini "DIFF (baseline line 71 changed)"; } > "$TMP/b.tsv"
want 1 b.tsv "an output row differs as well: fails"
{ t label case threads item status; t fx plain 1 tags.tsv SAME; t fx interface - tool.ini "ADDED (+1 lines: x)"; } > "$TMP/c.tsv"
want 1 c.tsv "nothing to excuse (a failure elsewhere is not masked)"
{ t label case threads item status; t fx interface - FASTag.ctd "ERROR (candidate -write_ctd exit 1)"; t fx format 1 x.mzid MISSING; } > "$TMP/d.tsv"
want 1 d.tsv "a missing output row: fails"
: > "$TMP/e.tsv"
want 1 e.tsv "an empty report: fails"
[ $nfail = 0 ] || { echo "baseline_interface_report_test: $nfail failures" >&2; exit 1; }
echo "baseline_interface_report_test: passed"
