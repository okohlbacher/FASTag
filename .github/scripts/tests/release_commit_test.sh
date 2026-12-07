#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# release-commit.sh against written API responses (stub-gh): a release/* pull
# request skips its checks only when its head is a version-bump commit (one
# parent on main, only the version-bump files, only versions and dates). And
# the workflows: every release skip path asks it, and every merge gate on
# that path asks the base's copy again in check mode.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/../release-commit.sh"
ROOT=$(cd "$HERE/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"; cp "$HERE/stub-gh" "$W/bin/gh"; chmod +x "$W/bin/gh"
export PATH="$W/bin:$PATH"
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && [ -e "$2" ] && cat "$2"; }
H=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
P=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
P2=cccccccccccccccccccccccccccccccccccccccc
n=0
fx() { echo "$F/$(echo "$1" | tr '/?=&:' '_____').json"; }
# A file entry: name status patch (JSON string).
fe() { jq -n --arg f "$1" --arg s "$2" --arg p "$3" '{filename: $f, status: $s, patch: $p}'; }
CM=$'@@ -1 +1 @@\n-project(FASTag VERSION 1.21.2 LANGUAGES CXX)\n+project(FASTag VERSION 1.21.3 LANGUAGES CXX)'
CFF=$'@@ -5,2 +5,2 @@\n-version: 1.21.2\n-date-released: 2026-12-06\n+version: 1.21.3\n+date-released: 2026-12-07'
LOCK=$'@@ -10,3 +10,3 @@\n name = "fastag-gui"\n-version = "1.21.2"\n+version = "1.21.3"'
CL=$'@@ -1,2 +1,9 @@\n+## 1.21.3 (2026-12-07)\n+\n+- anything at all'
# world [files-json-array] [parents]: commit H, one parent P on main.
world() {
  F="$W/f$((++n))"; mkdir -p "$F"; export GH_FIXTURES="$F"
  local files=${1:-} parents=${2:-"[{\"sha\": \"$P\"}]"}
  [ -n "$files" ] || files=$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe CITATION.cff modified "$CFF") \
    <(fe gui/src-tauri/Cargo.lock modified "$LOCK") <(fe CHANGELOG.md modified "$CL"))
  jq -n --argjson f "$files" --argjson p "$parents" '{sha: "x", parents: $p, files: $f}' > "$(fx "repos/o/r/commits/$H")"
  echo '{"status": "ahead"}' > "$(fx "repos/o/r/compare/$P...main")"
  cmake 1.21.3
}
cmake() { printf '{"content": "%s"}' "$(printf 'cmake_minimum_required(VERSION 3.24)\nproject(FASTag VERSION %s LANGUAGES CXX)\n' "$1" | base64 | tr -d '\n')" > "$(fx "repos/o/r/contents/CMakeLists.txt?ref=$H")"; }
rc() {  # expect(true|false) case [mode]
  local want=$1 name=$2 mode=${3:-}
  local got; got=$(GITHUB_REPOSITORY=o/r RETRY_S=0 bash "$S" "$H" ${mode:+"$mode"} 2> "$F/err" | sed -n 's/^release=//p')
  [ "$got" = "$want" ] && ok "$name" || bad "$name (got '$got')" "$F/err"
}
world; rc true "a version bump (CMake, CITATION, Cargo.lock, CHANGELOG) on main: a release commit"
world; echo '{"status": "identical"}' > "$(fx "repos/o/r/compare/$P...main")"; rc true "parent is main's tip: a release commit"
world; echo '{"status": "diverged"}' > "$(fx "repos/o/r/compare/$P...main")"; rc false "parent not on main (diverged)"
world; echo '{"status": "behind"}' > "$(fx "repos/o/r/compare/$P...main")"; rc false "parent not on main (behind)"
world "" "[{\"sha\": \"$P\"}, {\"sha\": \"$P2\"}]"; rc false "a merge commit (two parents)"
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe src/main.cpp modified $'@@\n-a\n+b'))"; rc false "a code file beside the bump"
grep -q "src/main.cpp is not a version-bump file" "$F/err" && ok "says which file" || bad "reason" "$F/err"
world "$(jq -s . <(fe .github/workflows/ci.yml modified $'@@\n-a\n+b'))"; rc false "a workflow change"
world "$(jq -s . <(fe CMakeLists.txt modified $'@@ -1 +1,2 @@\n project(FASTag VERSION 1.21.3)\n+add_compile_options(-O0)'))"; rc false "CMakeLists.txt: a build option, not a version"
world "$(jq -s . <(fe gui/package.json modified $'@@\n-    "vite": "^7.1.0",\n+    "vite": "^7.2.0",\n-  "version": "1.21.2",\n+  "version": "1.21.3",'))"
rc false "a dependency bump beside the version bump (two versions on removed lines)"
world "$(jq -s . <(fe gui/src-tauri/Cargo.lock modified $'@@\n name = "serde"\n-version = "1.0.210"\n+version = "1.0.211"') <(fe CMakeLists.txt modified "$CM"))"
rc false "Cargo.lock: another crate's version (removed 1.0.210 and 1.21.2)"
world "$(jq -s . <(fe gui/src-tauri/Cargo.lock modified $'@@\n-version = "1.0.210"\n+version = "1.0.211"'))"
rc false "a single other version change without the project version"
grep -q "no single change of project(FASTag VERSION" "$F/err" && ok "says so" || bad "reason cmake" "$F/err"
world; cmake 1.21.4; rc false "the bump's version differs from CMakeLists.txt at the head"
world; rm "$(fx "repos/o/r/contents/CMakeLists.txt?ref=$H")"; rc false "CMakeLists.txt unreadable: not a release commit"
world "$(jq -s . <(fe CITATION.cff modified $'@@\n-date-released: 2026-12-06\n+date-released: 2026-12-07'))"; rc false "a date alone (no version change in CMakeLists.txt)"
world "$(jq -s . <(fe CMakeLists.txt modified $'@@\n-project(FASTag VERSION 1.21.3)\n+project(FASTag VERSION 1.21.3) ')) "; rc false "whitespace changed"
world "$(jq -s . <(fe gui/package.json modified $'@@\n-    "vite": "^7.1.0",\n+    "evil": "^7.2.0",'))"; rc false "gui/package.json: a dependency swapped"
world "$(jq -s . <(fe gui/package-lock.json modified $'@@\n-  "version": "1.21.2",\n+  "version": "1.21.3",\n+  "x": 1,'))"; rc false "an added line with no removed twin"
world "$(jq -s . <(fe CMakeLists.txt modified ""))"; rc false "no patch to check"
world "$(jq -s . <(fe CITATION.cff added "$CFF"))"; rc false "a bump file added, not modified"
world "$(jq -s . <(fe CHANGELOG.md modified "$CL"))"; rc false "CHANGELOG.md alone (no version change)"
# Fields, not values (both reviews of round 2):
PJ=$'@@ -2300,6 +2300,6 @@\n     {\n       "name": "alkylation_alias_budget",\n-      "removedIn": "1.21.2",\n+      "removedIn": "1.21.3",'
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe gui/src/params.generated.json modified "$PJ"))"
rc false "params.generated.json: removedIn moved with the version (a behaviour change)"
PV=$'@@ -1346,7 +1346,7 @@\n     {\n       "name": "version",\n       "type": "string",\n-      "default": "1.21.2",\n+      "default": "1.21.3",'
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe gui/src/params.generated.json modified "$PV"))"
rc true "params.generated.json: the version parameter's default"
MV=$'@@ -76,6 +76,6 @@\n if(MSVC)\n-  add_compile_options(/W4)\n endif()\n+  add_compile_options(/W4)'
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe gui/src-tauri/Cargo.toml modified "$MV"))"
rc false "a line moved (same multiset, other place)"
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe gui/src-tauri/Cargo.lock modified $'@@\n name = "serde"\n-version = "1.21.2"\n+version = "1.21.3"'))"
rc false "Cargo.lock: another crate that happens to have the release's version"
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe gui/package-lock.json modified $'@@\n     "node_modules/x": {\n-      "version": "1.21.2",\n+      "version": "1.21.3",'))"
rc false "package-lock.json: a dependency with the release's version"
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe gui/package-lock.json modified $'@@\n {\n   "name": "fastag-gui",\n-  "version": "1.21.2",\n+  "version": "1.21.3",\n   "lockfileVersion": 3,'))"
rc true "package-lock.json: the package's own version"
world "$(jq -s . <(fe CMakeLists.txt modified "$CM") <(fe codemeta.json modified $'@@\n-  "downloadUrl": "https://github.com/o/FASTag/releases/tag/v1.21.2",\n+  "downloadUrl": "https://evil.example/v1.21.3",'))"
rc false "codemeta.json: a URL changed beyond the version"
world "$(jq -s . <(fe CMakeLists.txt modified $'@@\n-project(FASTag VERSION 1.21.3 LANGUAGES CXX)\n+project(FASTag VERSION 1.21.3 LANGUAGES C CXX)'))"
rc false "CMakeLists.txt: the project line changed, not its version"
world '[]'; rc false "no changed file"
world; rm "$(fx "repos/o/r/commits/$H")"; rc false "commit unreadable (404)"
world; touch "$(fx "repos/o/r/compare/$P...main" | sed 's/\.json$/.fail/')"; rc false "compare API error: not a release commit (fail toward every check)"
world; F2=$F; GITHUB_REPOSITORY=o/r RETRY_S=0 bash "$S" "$H" check > /dev/null 2>&1 && ok "check mode: exit 0 for a release commit" || bad "check mode on a release commit"
world "$(jq -s . <(fe src/x.cpp modified $'@@\n-a\n+b'))"
if GITHUB_REPOSITORY=o/r RETRY_S=0 bash "$S" "$H" check > "$F/out" 2>&1; then bad "check mode must fail on a code commit" "$F/out"
else grep -q '::error::' "$F/out" && ok "check mode: exit 1 with an error on a code commit" || bad "check error" "$F/out"; fi
GITHUB_REPOSITORY=o/r bash "$S" "not-a-sha" 2>/dev/null | grep -qx release=false && ok "odd sha: false" || bad "odd sha"
: "$F2"

# ------------------------------------------------------------- workflows
if python3 -c 'import yaml' 2>/dev/null; then
  python3 - "$ROOT" > "$W/wf" <<'PY' || bad "the workflow checker crashed (see above)"
import json, os, sys, yaml
root = sys.argv[1]
def wf(n): return yaml.safe_load(open(os.path.join(root, ".github/workflows", n)))
for name, job, step_id in (("ci.yml", "version", "changes"), ("windows.yml", "version", "changes"), ("gui-matrix.yml", "plan", "p")):
    w = wf(name); j = w["jobs"][job]
    ids = [s.get("id") for s in j["steps"]]
    rel = [s for s in j["steps"] if s.get("id") == "relpr"]
    st = [s for s in j["steps"] if s.get("id") == step_id][0]
    run = st["run"]
    i = run.find('[[ "$HEAD_REF" == release/* ]]')
    good = (len(rel) == 1 and ids.index("relpr") < ids.index(step_id)
            and 'git show "$BASE:.github/scripts/release-commit.sh"' in rel[0]["run"] and "bash .github/scripts" not in rel[0]["run"]
            and "github.event.pull_request.base.ref == 'main'" in rel[0]["if"]
            and rel[0]["env"].get("BASE") == "${{ github.event.pull_request.base.sha }}"
            and rel[0]["env"].get("HEAD_SHA") == "${{ github.event.pull_request.head.sha }}")
    print(("ok" if good else "FAIL") + " %s: step relpr runs the base's release-commit.sh, before %s" % (name, step_id))
    good = (i >= 0 and '[ "$BASE_REF" = main ]' in run[max(0, i - 200):i + 200] and '"$RELEASE_COMMIT" = true' in run
            and st["env"].get("RELEASE_COMMIT") == "${{ steps.relpr.outputs.release }}"
            and "GH_TOKEN" not in st.get("env", {}) and "release-commit.sh" not in run)
    print(("ok" if good else "FAIL") + " %s: the release skip needs base main and relpr's answer; no token beside the PR's scripts" % name)
    print(("ok" if "release_pr" in j.get("outputs", {}) else "FAIL") + " %s: job %s outputs release_pr" % (name, job))
    g = w["jobs"]["merge-gate"]; steps = g["steps"]
    co = [s for s in steps if str(s.get("uses", "")).startswith("actions/checkout@")]
    chk = [s for s in steps if "release-commit.sh" in (s.get("run") or "")]
    cond = "needs.%s.outputs.release_pr == 'true'" % job
    good = (len(co) == 1 and co[0].get("if") == cond and co[0]["with"].get("ref") == "${{ github.event.pull_request.base.sha }}"
            and co[0]["with"].get("persist-credentials") is False
            and len(chk) == 1 and chk[0].get("if") == cond and chk[0]["run"].strip().endswith('"$HEAD_SHA" check')
            and steps.index(co[0]) < steps.index(chk[0]) < len(steps) - 1)
    print(("ok" if good else "FAIL") + " %s: merge gate re-checks a release skip with the base's release-commit.sh (check mode) first" % name)
PY
  while read -r st rest; do [ "$st" = ok ] && ok "$rest" || bad "$rest"; done < "$W/wf"
  [ "$(grep -c . "$W/wf")" -eq 12 ] && ok "the workflow checker reported all 12 checks" || bad "the workflow checker reported $(grep -c . "$W/wf") of 12 checks"
else
  bad "no PyYAML: cannot check the workflows (studio_runner_test installs it)"
fi

echo "release_commit_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
