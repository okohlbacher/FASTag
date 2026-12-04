#!/usr/bin/env bash
# baseline_interface_report.sh <report.tsv>: report, do not fail on, the interface rows of an identity report.
#
# The interface case of tools/baseline_identity.sh compares --help, --helphelp, the -write_ctd CTD and the
# -write_ini INI against the baseline: option metadata, which the GUI oracle (gui/src/params.generated.json) and
# the gui-cli-consistency job already pin to the built CLI. An intended change to an existing option's text (a new
# choice and its description) is a DIFF there until the baseline pin moves. score_identity_test (#156) is about the
# outputs, so it reports those rows and does not fail on them (FASTAG_IDENTITY_INTERFACE=report).
#
# Rewrites, in place, every interface row (column 2 "interface") whose status (column 5) is not SAME, INFO*,
# ADDED* or PREFIX* to "INFO (interface reported, not compared: <status>)", printing each to stdout. Exits 0 when
# at least one interface row was rewritten and every other row passes (SAME, INFO*, ADDED*, PREFIX*, or the header
# "status"); 1 otherwise (nothing to excuse, or another row fails), so a failure that is not the interface's
# alone is never masked. Columns: label, case, threads, item, status (tab-separated).
set -u
R=${1:?usage: baseline_interface_report.sh <report.tsv>}
[ -s "$R" ] || { echo "baseline_interface_report: empty or missing report $R" >&2; exit 1; }
pass='^(SAME|INFO|ADDED|PREFIX|status)'
n_if=$(awk -F'\t' -v p="$pass" '$2 == "interface" && $5 !~ p' "$R" | wc -l | tr -d ' ')
n_other=$(awk -F'\t' -v p="$pass" '$2 != "interface" && $5 !~ p' "$R" | wc -l | tr -d ' ')
[ "$n_if" -gt 0 ] || exit 1
awk -F'\t' -v p="$pass" '$2 == "interface" && $5 !~ p { print "  interface reported, not compared: " $0 }' "$R"
awk -F'\t' -v OFS='\t' -v p="$pass" '$2 == "interface" && $5 !~ p { $5 = "INFO (interface reported, not compared: " $5 ")" } { print }' \
  "$R" > "$R.tmp" && mv "$R.tmp" "$R"
[ "$n_other" = 0 ]
