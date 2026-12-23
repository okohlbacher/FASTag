#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# tools/release-goal.sh against written API responses (stub-gh): a release
# needs a milestone with a goal, a finished item and nothing open.
set -u
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin" "$W/f"; cp "$HERE/stub-gh" "$W/bin/gh"; chmod +x "$W/bin/gh"
pass=0; fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }
L="$W/f/repos_o_r_milestones_state_all_per_page_100.json"
ms() { printf '[{"number": 3, "title": "1.2.3", "description": %s, "open_issues": %s, "closed_issues": %s}]' "$1" "$2" "$3" > "$L"; rm -f "${L%.json}.fail"; }
echo '[{"number": 7, "state": "closed", "title": "A fix"}]' > "$W/f/repos_o_r_issues_milestone_3_state_all_per_page_100.json"
goal() { PATH="$W/bin:$PATH" GH_FIXTURES="$W/f" GITHUB_REPOSITORY=o/r bash "$ROOT/tools/release-goal.sh" "$@" > "$W/log" 2>&1; }
ms '"Faster mzPeak export"' 0 1; goal 1.2.3 && grep -q 'Goal: Faster mzPeak export' "$W/log" && grep -q '#7 \[closed\] A fix' "$W/log" \
  && ok "goal, one finished item, nothing open: passes and prints both" || bad "complete milestone"
goal v1.2.3 && ok "vX.Y.Z is the same release" || bad "v prefix"
goal 1.2.4; [ $? = 1 ] && grep -q 'no milestone 1.2.4' "$W/log" && ok "no milestone: fails" || bad "missing milestone"
ms '""' 0 1; goal 1.2.3; [ $? = 1 ] && grep -q 'goal is missing' "$W/log" && ok "no description: fails" || bad "empty goal"
ms 'null' 0 1; goal 1.2.3; [ $? = 1 ] && ok "null description: fails" || bad "null goal"
ms '"g"' 2 1; goal 1.2.3; [ $? = 1 ] && grep -q '2 open item' "$W/log" && ok "open items: fails" || bad "open items"
ms '"g"' 0 0; goal 1.2.3; [ $? = 1 ] && grep -q 'nothing to release' "$W/log" && ok "empty milestone: fails" || bad "empty milestone"
ms '"g"' 0 1; touch "${L%.json}.fail"; goal 1.2.3; [ $? = 1 ] && grep -q 'API error' "$W/log" && ok "an API error fails, never 'no milestone'" || bad "API error"
echo "release_goal_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
