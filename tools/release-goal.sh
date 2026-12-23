#!/usr/bin/env bash
# shellcheck disable=SC2016  # jq programs in single quotes
# release-goal.sh VERSION [--close]: is the release X.Y.Z defined and complete?
# (doc/RELEASING.md). A release is the GitHub milestone named X.Y.Z:
#   its description is the goal (the owner's words),
#   its issues and pull requests are the content.
# Passes when the milestone exists, has a description, at least one item and no
# open item; prints the goal and the items. --close closes the milestone (after
# publishing). An API error fails: never "no milestone".
# Needs gh, jq; GITHUB_REPOSITORY (default okohlbacher/FASTag).
set -uo pipefail
V=${1:?usage: release-goal.sh X.Y.Z [--close]}; V=${V#v}
R=${GITHUB_REPOSITORY:-okohlbacher/FASTag}
ms=$(gh api "repos/$R/milestones?state=all&per_page=100" --jq "[.[] | select(.title == \"$V\")][0] // empty") \
  || { echo "FAIL  cannot read the milestones of $R (API error)"; exit 1; }
[ -n "$ms" ] || { echo "FAIL  no milestone $V: a release needs a goal and a content list first (doc/RELEASING.md)"; exit 1; }
n=$(jq -r .number <<< "$ms"); goal=$(jq -r '.description // ""' <<< "$ms")
open=$(jq -r .open_issues <<< "$ms"); closed=$(jq -r .closed_issues <<< "$ms")
if [ "${2:-}" = --close ]; then
  gh api -X PATCH "repos/$R/milestones/$n" -f state=closed > /dev/null || { echo "FAIL  cannot close milestone $V"; exit 1; }
  echo "ok    milestone $V closed"; exit 0
fi
rc=0
[ -n "${goal//[[:space:]]/}" ] || { echo "FAIL  milestone $V has no description: the goal is missing"; rc=1; }
[ "$closed" -gt 0 ] || { echo "FAIL  milestone $V has no finished item: nothing to release"; rc=1; }
[ "$open" = 0 ] || { echo "FAIL  milestone $V has $open open item(s): finish them or move them out"; rc=1; }
echo "Release $V"; echo "Goal: $goal"; echo "Content:"
gh api "repos/$R/issues?milestone=$n&state=all&per_page=100" --jq '.[] | "  #\(.number) [\(.state)] \(.title)"' \
  || { echo "FAIL  cannot list the items of milestone $V (API error)"; rc=1; }
[ $rc = 0 ] && echo "ok    release $V has a goal, $closed finished item(s) and nothing open"
exit $rc
