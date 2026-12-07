#!/usr/bin/env bash
# release-commit.sh <head sha> [check]
#
# Is <head sha> a version-bump commit, the only kind of head for which a
# release/* pull request skips its build and test jobs (doc/CI.md, "Release
# pull requests")? Check runs attach to the commit, not to the branch: a
# release/* branch pushed at a code commit once made that commit's merge
# gates green without a build (2026-12-07, rehearsal of #295). So the skip
# needs all of:
#   - exactly one parent, and that parent is on main (an ancestor of main's
#     tip, or the tip: compare API status "ahead" or "identical");
#   - the commit changes (status modified) only the version-bump files:
#     CMakeLists.txt, gui/package.json, gui/package-lock.json,
#     gui/src-tauri/{Cargo.toml,Cargo.lock,tauri.conf.json},
#     gui/src/params.generated.json, CITATION.cff, codemeta.json, CHANGELOG.md;
#   - in every one of them but CHANGELOG.md, only the release version and
#     dates change: with versions (N.N.N) and dates (YYYY-MM-DD) replaced by
#     placeholders, the removed and the added lines are the same lines, and
#     every version on a removed line is one version (the previous release),
#     every version on an added line another one: this release, the
#     version CMakeLists.txt names at the head. So a dependency bump, a build
#     option or any other edit is a code commit.
# Prints release=true or release=false (the reason on stderr). An API error
# or anything unexpected is release=false: the pull request then runs every
# check. With "check", exit 1 unless release=true (the merge gates on the
# skip path).
#
# Needs gh (GH_TOKEN, contents: read), python3; GITHUB_REPOSITORY.
set -uo pipefail
HEAD=${1:-}; MODE=${2:-}
R=${GITHUB_REPOSITORY:?}
BASE_BRANCH=${BASE_BRANCH:-main}
RETRY_S=${RETRY_S:-5}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
no() {
  echo "release=false"; echo "release-commit: ${HEAD:0:12}: $1" >&2
  [ "$MODE" = check ] && { echo "::error::${HEAD:0:12} is not a version-bump commit ($1): a release/* pull request may skip its checks only for one"; exit 1; }
  exit 0
}
api() {  # three tries; prints the answer, 1 when it failed
  local i
  for i in 1 2 3; do
    gh api "$@" > "$T/out" 2> "$T/err" && { cat "$T/out"; return 0; }
    [ "$i" = 3 ] || sleep $((RETRY_S * i))
  done
  echo "release-commit: gh api $*: $(tail -1 "$T/err")" >&2; return 1
}
[[ "$HEAD" =~ ^[0-9a-f]{40}$ ]] || no "not a commit sha"
api "repos/$R/commits/$HEAD" > "$T/c.json" || no "cannot read the commit"
parents=$(jq -r '[.parents[].sha] | join(" ")' "$T/c.json") || no "unreadable commit"
read -r -a ps <<< "$parents"
[ "${#ps[@]}" = 1 ] || no "${#ps[@]} parents, not one"
P=${ps[0]}
[[ "$P" =~ ^[0-9a-f]{40}$ ]] || no "odd parent '$P'"
st=$(api "repos/$R/compare/$P...$BASE_BRANCH" --jq .status) || no "cannot compare the parent with $BASE_BRANCH"
case "$st" in ahead|identical) ;; *) no "parent ${P:0:12} is not on $BASE_BRANCH (compare: $st)" ;; esac
python3 -I - "$T/c.json" <<'PY' >&2 || no "$(tail -1 "$T/why" 2>/dev/null || echo "changes more than versions and dates")"
import collections, json, re, sys, os
c = json.load(open(sys.argv[1]))
why = os.path.join(os.path.dirname(sys.argv[1]), "why")
def bad(msg):
    open(why, "w").write(msg + "\n"); print(msg); sys.exit(1)
BUMP = {"CMakeLists.txt", "gui/package.json", "gui/package-lock.json", "gui/src-tauri/Cargo.toml",
        "gui/src-tauri/Cargo.lock", "gui/src-tauri/tauri.conf.json", "gui/src/params.generated.json",
        "CITATION.cff", "codemeta.json", "CHANGELOG.md"}
files = c.get("files")
if not isinstance(files, list) or not files:
    bad("no changed file listed")
if len(files) >= 300:
    bad("%d files (the API lists at most 300)" % len(files))
VER = r"\d+\.\d+\.\d+"
olds, news = set(), set()
def norm(line):
    line = re.sub(r"\d{4}-\d{2}-\d{2}", "<date>", line)
    return re.sub(r"\d+\.\d+\.\d+", "<version>", line)
for f in files:
    name = f.get("filename")
    if name not in BUMP:
        bad("%s is not a version-bump file" % name)
    if f.get("status") != "modified":
        bad("%s: %s, not modified" % (name, f.get("status")))
    if name == "CHANGELOG.md":
        continue
    patch = f.get("patch")
    if not isinstance(patch, str) or not patch:
        bad("%s: no patch to check" % name)
    old, new = collections.Counter(), collections.Counter()
    for l in patch.split("\n"):
        if l.startswith("-"):
            old[norm(l[1:])] += 1; olds.update(re.findall(VER, re.sub(r"\d{4}-\d{2}-\d{2}", "", l)))
        elif l.startswith("+"):
            new[norm(l[1:])] += 1; news.update(re.findall(VER, re.sub(r"\d{4}-\d{2}-\d{2}", "", l)))
    if old != new or not old:
        bad("%s: changes more than versions and dates" % name)
if len(olds) > 1 or len(news) > 1 or (olds and olds == news):
    bad("more than the release version changes (removed %s, added %s)" % (sorted(olds), sorted(news)))
open(os.path.join(os.path.dirname(sys.argv[1]), "new"), "w").write("".join(news))
print("%d version-bump file(s), only the version (%s -> %s) and dates (CHANGELOG.md free)" % (len(files), "".join(olds) or "-", "".join(news) or "-"))
PY
new=$(cat "$T/new" 2>/dev/null)
if [ -n "$new" ]; then
  cm=$(api "repos/$R/contents/CMakeLists.txt?ref=$HEAD" --jq .content) || no "cannot read CMakeLists.txt at the head"
  hv=$(printf '%s' "$cm" | base64 -d 2>/dev/null | sed -n 's/^project(FASTag VERSION \([0-9.]*\).*/\1/p' | head -1)
  [ "$hv" = "$new" ] || no "the version added ($new) is not the head's CMakeLists.txt version (${hv:-none})"
fi
echo "release=true"
echo "release-commit: ${HEAD:0:12}: one parent ${P:0:12} on $BASE_BRANCH; only version-bump files" >&2
