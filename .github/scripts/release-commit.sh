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
#   - CMakeLists.txt's project(FASTag VERSION OLD ...) becomes NEW, and every
#     other changed line (CHANGELOG.md aside, free text) is one of the known
#     release fields of its file, paired in order with its replacement: the
#     same line with OLD -> NEW and a date (YYYY-MM-DD) -> another date, and
#     nothing else. The fields: CITATION.cff version/date-released; codemeta.json
#     version, softwareVersion, dateModified, datePublished, downloadUrl
#     (.../releases/tag/vX), releaseNotes (.../blob/vX/CHANGELOG.md); the
#     top-level "version" of gui/package.json and tauri.conf.json; "version"
#     after "name": "fastag-gui" in gui/package-lock.json; version after
#     name = "fastag..." in Cargo.lock; version = in Cargo.toml; "default"
#     of the parameter "version" in gui/src/params.generated.json. So a
#     moved line, a dependency, a build option or another field is a code
#     commit, whatever its value.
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
python3 -I - "$T/c.json" <<'PY' >&2 || no "$(tail -1 "$T/why" 2>/dev/null || echo "changes more than the release fields")"
import json, os, re, sys
c = json.load(open(sys.argv[1]))
why = os.path.join(os.path.dirname(sys.argv[1]), "why")
def bad(msg):
    open(why, "w").write(msg + "\n"); print(msg); sys.exit(1)
V = r"[0-9]+\.[0-9]+\.[0-9]+"; D = r"[0-9]{4}-[0-9]{2}-[0-9]{2}"
# file -> [(field regex on the removed line with {V} = OLD, context regex that
# one of the 3 lines before it in the hunk must match, or None)]
F = {
    "CMakeLists.txt": [(r"project\(FASTag VERSION {V} LANGUAGES CXX\)", None)],
    "CITATION.cff": [(r"version: \"?{V}\"?", None), (r"date-released: \"?{D}\"?", None)],
    "codemeta.json": [(r'  "(version|softwareVersion)": "{V}",?', None), (r'  "(dateModified|datePublished)": "{D}",?', None),
                      (r'  "downloadUrl": "https://github\.com/[A-Za-z0-9-]+/FASTag/releases/tag/v{V}",?', None),
                      (r'  "releaseNotes": "https://github\.com/[A-Za-z0-9-]+/FASTag/blob/v{V}/CHANGELOG\.md",?', None)],
    "gui/package.json": [(r'  "version": "{V}",?', None)],
    "gui/src-tauri/tauri.conf.json": [(r'  "version": "{V}",?', None)],
    "gui/package-lock.json": [(r'( {2}| {6})"version": "{V}",?', r'\s*"name": "fastag-gui",')],
    "gui/src-tauri/Cargo.toml": [(r'version = "{V}"', None)],
    "gui/src-tauri/Cargo.lock": [(r'version = "{V}"', r'name = "fastag[a-z_-]*"')],
    "gui/src/params.generated.json": [(r'\s*"default": "{V}",?', r'\s*"name": "version",')],
}
files = c.get("files")
if not isinstance(files, list) or not files:
    bad("no changed file listed")
if len(files) >= 300:
    bad("%d files (the API lists at most 300)" % len(files))
def hunks(patch):  # [(context-before, removed, added)] per change block
    out, ctx, rem, add = [], [], [], []
    for l in patch.split("\n"):
        if l.startswith("@@"):
            if rem or add: out.append((ctx[-3:], rem, add))
            ctx, rem, add = [], [], []
        elif l.startswith("-"):
            if add: out.append((ctx[-3:], rem, add)); ctx, rem, add = [], [], []
            rem.append(l[1:])
        elif l.startswith("+"):
            add.append(l[1:])
        elif l.startswith("\\"):
            continue
        else:
            if rem or add: out.append((ctx[-3:], rem, add)); ctx, rem, add = [], [], []
            ctx.append(l[1:])
    if rem or add: out.append((ctx[-3:], rem, add))
    return out
byname = {}
for f in files:
    name = f.get("filename")
    if name not in F and name != "CHANGELOG.md":
        bad("%s is not a version-bump file" % name)
    if f.get("status") != "modified":
        bad("%s: %s, not modified" % (name, f.get("status")))
    if name != "CHANGELOG.md":
        if not isinstance(f.get("patch"), str) or not f["patch"]:
            bad("%s: no patch to check" % name)
        byname[name] = f["patch"]
cm = hunks(byname.get("CMakeLists.txt", ""))
pv = re.compile(r"project\(FASTag VERSION (" + V + r") LANGUAGES CXX\)")
if len(cm) != 1 or len(cm[0][1]) != 1 or len(cm[0][2]) != 1 or not pv.fullmatch(cm[0][1][0]) or not pv.fullmatch(cm[0][2][0]):
    bad("CMakeLists.txt: no single change of project(FASTag VERSION ...)")
OLD, NEW = pv.fullmatch(cm[0][1][0])[1], pv.fullmatch(cm[0][2][0])[1]
if OLD == NEW:
    bad("CMakeLists.txt: the version does not change")
for name, patch in byname.items():
    for ctx, rem, add in hunks(patch):
        if len(rem) != len(add):
            bad("%s: %d removed, %d added lines in one block" % (name, len(rem), len(add)))
        for i, (r, a) in enumerate(zip(rem, add)):
            ok = False
            for field, cre in F[name]:
                fre = re.compile(field.replace("{V}", re.escape(OLD)).replace("{D}", D))
                if not fre.fullmatch(r):
                    continue
                before = ctx + rem[:i]
                if cre and not any(re.fullmatch(cre, x) for x in before[-3:]):
                    continue
                if "{V}" in field:
                    good = OLD in r and re.sub(D, "<d>", r.replace(OLD, NEW)) == re.sub(D, "<d>", a)
                else:  # a date field
                    good = re.sub(D, "<d>", r) == re.sub(D, "<d>", a)
                if good:
                    ok = True; break
            if not ok:
                bad("%s: '%s' -> '%s' is not a release field change %s -> %s" % (name, r.strip(), a.strip(), OLD, NEW))
open(os.path.join(os.path.dirname(sys.argv[1]), "new"), "w").write(NEW)
print("%d file(s): only the release fields, %s -> %s" % (len(files), OLD, NEW))
PY
new=$(cat "$T/new" 2>/dev/null)
if [ -n "$new" ]; then
  cm=$(api "repos/$R/contents/CMakeLists.txt?ref=$HEAD" --jq .content) || no "cannot read CMakeLists.txt at the head"
  hv=$(printf '%s' "$cm" | base64 -d 2>/dev/null | sed -n 's/^project(FASTag VERSION \([0-9.]*\).*/\1/p' | head -1)
  [ "$hv" = "$new" ] || no "the version added ($new) is not the head's CMakeLists.txt version (${hv:-none})"
fi
echo "release=true"
echo "release-commit: ${HEAD:0:12}: one parent ${P:0:12} on $BASE_BRANCH; only version-bump files" >&2
