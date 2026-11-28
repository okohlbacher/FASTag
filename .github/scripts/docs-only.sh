#!/usr/bin/env bash
# docs-only.sh <base sha> <head sha>
#
# Does the change from <base> to <head> touch only documentation? Prints
# code=false only when every path the change adds, deletes or modifies (both
# sides of a rename: --no-renames lists them as a delete and an add) matches
# a glob of .github/docs-only.txt AS IT IS IN <base> -- a change cannot
# allow-list itself. Anything else prints code=true: a change to the
# allowlist or to anything under .github/, an unlisted path, a missing
# revision, a git error. Both revisions are fetched (shallow) by sha.
#
# The events: a pull request compares its base sha with the merge commit CI
# tests; a main push compares event.before with the pushed commit.
set -uo pipefail
BASE="${1:-}"; HEAD="${2:-}"
full() { echo "code=true"; echo "docs-only: $1" >&2; exit 0; }
[[ "$BASE" =~ ^[0-9a-f]{40}$ && "$HEAD" =~ ^[0-9a-f]{40}$ ]] || full "no base/head revision"
[ "$BASE" != 0000000000000000000000000000000000000000 ] || full "a new branch"
for r in "$BASE" "$HEAD"; do
  git cat-file -e "$r^{commit}" 2>/dev/null || git fetch -q --no-tags --depth=1 origin "$r" 2>/dev/null || full "cannot fetch $r"
done
allow=$(git show "$BASE:.github/docs-only.txt" 2>/dev/null) || full "no .github/docs-only.txt in $BASE"
mapfile -t pats < <(grep -v '^#' <<< "$allow" | grep .)
[ ${#pats[@]} -gt 0 ] || full "empty allowlist"
d=$(mktemp); trap 'rm -f "$d"' EXIT
git diff --no-renames --name-status -z "$BASE" "$HEAD" > "$d" || full "git diff failed"
n=0
while IFS= read -r -d '' st && IFS= read -r -d '' f; do
  n=$((n + 1))
  case "$f" in .github/*) full "$st $f: under .github/" ;; esac
  hit=0
  for p in "${pats[@]}"; do
    # shellcheck disable=SC2053  # the patterns are globs
    if [[ "$f" == $p ]]; then hit=1; break; fi
  done
  [ "$hit" = 1 ] || full "$st $f: not documentation"
done < "$d"
[ "$n" -gt 0 ] || full "no changed path"
echo "code=false"
echo "docs-only: $n documentation path(s), nothing else" >&2
