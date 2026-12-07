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
# The nine version files of a real bump (1.21.2 -> 1.21.3, as 4dc94f65) and a CHANGELOG.
declare -A B
B[CMakeLists.txt]=$'@@ -1,3 +1,3 @@\n cmake_minimum_required(VERSION 3.24)\n-project(FASTag VERSION 1.21.2 LANGUAGES CXX)\n+project(FASTag VERSION 1.21.3 LANGUAGES CXX)'
B[CITATION.cff]=$'@@ -5,4 +5,4 @@\n type: software\n-version: 1.21.2\n-date-released: 2026-12-06\n+version: 1.21.3\n+date-released: 2026-12-07'
B[codemeta.json]=$'@@ -3,12 +3,12 @@\n   "name": "FASTag",\n-  "version": "1.21.2",\n-  "softwareVersion": "1.21.2",\n-  "dateModified": "2026-12-06",\n-  "datePublished": "2026-12-06",\n+  "version": "1.21.3",\n+  "softwareVersion": "1.21.3",\n+  "dateModified": "2026-12-07",\n+  "datePublished": "2026-12-07",\n   "license": "x",\n-  "downloadUrl": "https://github.com/okohlbacher/FASTag/releases/tag/v1.21.2",\n-  "releaseNotes": "https://github.com/okohlbacher/FASTag/blob/v1.21.2/CHANGELOG.md",\n+  "downloadUrl": "https://github.com/okohlbacher/FASTag/releases/tag/v1.21.3",\n+  "releaseNotes": "https://github.com/okohlbacher/FASTag/blob/v1.21.3/CHANGELOG.md",'
B[gui/package.json]=$'@@ -1,4 +1,4 @@\n {\n   "name": "fastag-gui",\n-  "version": "1.21.2",\n+  "version": "1.21.3",\n   "private": true,'
B[gui/package-lock.json]=$'@@ -1,12 +1,12 @@\n {\n   "name": "fastag-gui",\n-  "version": "1.21.2",\n+  "version": "1.21.3",\n   "lockfileVersion": 3,\n   "requires": true,\n   "packages": {\n     "": {\n       "name": "fastag-gui",\n-      "version": "1.21.2",\n+      "version": "1.21.3",\n       "license": "MIT",'
B[gui/src-tauri/Cargo.toml]=$'@@ -1,6 +1,6 @@\n [package]\n name = "fastag"\n-version = "1.21.2"\n+version = "1.21.3"\n description = "FASTag desktop GUI"'
B[gui/src-tauri/Cargo.lock]=$'@@ -987,7 +987,7 @@ dependencies = [\n \n [[package]]\n name = "fastag"\n-version = "1.21.2"\n+version = "1.21.3"\n dependencies = ['
B[gui/src-tauri/tauri.conf.json]=$'@@ -1,5 +1,5 @@\n {\n   "productName": "FASTag",\n-  "version": "1.21.2",\n+  "version": "1.21.3",\n   "identifier": "x",'
B[gui/src/params.generated.json]=$'@@ -1346,7 +1346,7 @@\n     {\n       "name": "version",\n       "type": "string",\n-      "default": "1.21.2",\n+      "default": "1.21.3",\n       "description": "Version",'
B[CHANGELOG.md]=$'@@ -1,2 +1,9 @@\n+## 1.21.3 (2026-12-07)\n+\n+- anything at all'
# bump [NAME PATCH]...: the real bump with these files' patches replaced
# (PATCH "-" drops the file; NAME new: an added file entry).
bump() {
  local -A X; local k
  for k in "${!B[@]}"; do X[$k]=${B[$k]}; done
  while [ $# -gt 0 ]; do if [ "$2" = - ]; then unset "X[$1]"; else X[$1]=$2; fi; shift 2; done
  for k in "${!X[@]}"; do fe "$k" modified "${X[$k]}"; done | jq -s .
}
# world [files-json-array] [parents]: commit H, one parent P on main.
world() {
  F="$W/f$((++n))"; mkdir -p "$F"; export GH_FIXTURES="$F"
  local files=${1:-} parents=${2:-"[{\"sha\": \"$P\"}]"}
  [ -n "$files" ] || files=$(bump)
  jq -n --argjson f "$files" --argjson p "$parents" '{sha: "x", parents: $p, files: $f}' > "$(fx "repos/o/r/commits/$H")"
  echo '{"status": "ahead"}' > "$(fx "repos/o/r/compare/$P...main")"
}
rc() {  # expect(true|false) case [mode]
  local want=$1 name=$2 mode=${3:-}
  local got; got=$(GITHUB_REPOSITORY=o/r RETRY_S=0 bash "$S" "$H" ${mode:+"$mode"} 2> "$F/err" | sed -n 's/^release=//p')
  [ "$got" = "$want" ] && ok "$name${RC_WHY:+ [$(tail -1 "$F/err")]}" || bad "$name (got '$got')" "$F/err"
}
world; rc true "a real version bump (nine files and CHANGELOG) on main: a release commit"
world "$(bump CHANGELOG.md -)"; rc true "the bump without a CHANGELOG entry"
world; echo '{"status": "identical"}' > "$(fx "repos/o/r/compare/$P...main")"; rc true "parent is main's tip: a release commit"
world; echo '{"status": "diverged"}' > "$(fx "repos/o/r/compare/$P...main")"; rc false "parent not on main (diverged)"
world; echo '{"status": "behind"}' > "$(fx "repos/o/r/compare/$P...main")"; rc false "parent not on main (behind)"
world "" "[{\"sha\": \"$P\"}, {\"sha\": \"$P2\"}]"; rc false "a merge commit (two parents)"
world "$(bump src/main.cpp $'@@\n-a\n+b')"; rc false "a code file beside the bump"
grep -q "src/main.cpp is not a version-bump file" "$F/err" && ok "says which file" || bad "reason" "$F/err"
world "$(bump .github/workflows/ci.yml $'@@\n-a\n+b')"; rc false "a workflow change beside the bump"
world "$(bump gui/package.json -)"; rc false "CMake bumped, gui/package.json not (round 3: configure would fail)"
grep -q "unchanged: gui/package.json" "$F/err" && ok "says which file is unchanged" || bad "reason unchanged" "$F/err"
world "$(bump CMakeLists.txt "${B[CMakeLists.txt]}"$'\n+add_compile_options(-O0)')"; rc false "CMakeLists.txt: a build option beside the version"
world "$(bump gui/package.json $'@@\n-  "version": "1.21.2",\n+  "version": "1.21.3",\n-    "vite": "^7.1.0",\n+    "vite": "^7.2.0",')"
rc false "gui/package.json: a dependency bump beside the version"
world "$(bump gui/src-tauri/Cargo.lock "${B[gui/src-tauri/Cargo.lock]}"$'\n@@ -2000,3 +2000,3 @@\n name = "serde"\n-version = "1.0.210"\n+version = "1.0.211"')"
rc false "Cargo.lock: another crate's version beside the bump"
world "$(bump gui/src-tauri/Cargo.lock "${B[gui/src-tauri/Cargo.lock]}"$'\n@@ -2000,3 +2000,3 @@\n name = "serde"\n-version = "1.21.2"\n+version = "1.21.3"')"
rc false "Cargo.lock: another crate that happens to have the release's version"
world "$(bump gui/src-tauri/Cargo.toml "${B[gui/src-tauri/Cargo.toml]}"$'\n@@ -50,3 +50,3 @@\n [target.x.dependencies.windows]\n-version = "1.21.2"\n+version = "1.21.3"')"
rc false "Cargo.toml: a dependency table's version equal to the release's"
world "$(bump gui/package-lock.json "${B[gui/package-lock.json]}"$'\n@@ -900,3 +900,3 @@\n     "node_modules/x": {\n-      "version": "1.21.2",\n+      "version": "1.21.3",')"
rc false "package-lock.json: a dependency with the release's version"
world "$(bump gui/src/params.generated.json "${B[gui/src/params.generated.json]}"$'\n@@ -2300,6 +2300,6 @@\n     {\n       "name": "alkylation_alias_budget",\n-      "removedIn": "1.21.2",\n+      "removedIn": "1.21.3",')"
rc false "params.generated.json: removedIn moved with the version (a behaviour change)"
world "$(bump gui/src-tauri/tauri.conf.json $'@@ -1,5 +1,5 @@\n {\n   "productName": "FASTag",\n-  "version": "1.21.2",\n-  "identifier": "x",\n+  "identifier": "x",\n+  "version": "1.21.3",')"
rc false "tauri.conf.json: a line moved beside the version"
world "$(bump codemeta.json "${B[codemeta.json]/okohlbacher\/FASTag\/releases\/tag\/v1.21.3/evil\/FASTag\/releases\/tag\/v1.21.3}")"
rc false "codemeta.json: the URL's owner changed"
world "$(bump CITATION.cff $'@@\n-version: 1.21.2\n-date-released: 2026-12-06\n+version: 1.21.3\n+date-released: <d>')"
rc false "CITATION.cff: a date replaced by the placeholder text"
world "$(bump CMakeLists.txt $'@@\n-project(FASTag VERSION 1.21.2 LANGUAGES CXX)\n+project(FASTag VERSION 1.21.3 LANGUAGES C CXX)')"
rc false "CMakeLists.txt: the project line changed beyond its version"
world "$(bump CMakeLists.txt $'@@\n-project(FASTag VERSION 1.21.2 LANGUAGES CXX)\n+project(FASTag VERSION 1.21.2 LANGUAGES CXX) ')"
rc false "CMakeLists.txt: whitespace, no version change"
world "$(bump gui/package-lock.json "${B[gui/package-lock.json]}"$'\n+  "x": 1,')"; rc false "an added line with no removed twin"
world "$(bump CMakeLists.txt "")"; rc false "no patch to check"
world "$(jq '(.[] | select(.filename == "CITATION.cff") | .status) = "added"' <<< "$(bump)")"; rc false "a bump file added, not modified"
world "$(jq -s . <(fe CHANGELOG.md modified "${B[CHANGELOG.md]}"))"; rc false "CHANGELOG.md alone (no version change)"
world '[]'; rc false "no changed file"
world; rm "$(fx "repos/o/r/commits/$H")"; rc false "commit unreadable (404)"
world; touch "$(fx "repos/o/r/compare/$P...main" | sed 's/\.json$/.fail/')"; rc false "compare API error: not a release commit (fail toward every check)"
world; GITHUB_REPOSITORY=o/r RETRY_S=0 bash "$S" "$H" check > /dev/null 2>&1 && ok "check mode: exit 0 for a release commit" || bad "check mode on a release commit"
world "$(bump src/x.cpp $'@@\n-a\n+b')"
if GITHUB_REPOSITORY=o/r RETRY_S=0 bash "$S" "$H" check > "$F/out" 2>&1; then bad "check mode must fail on a code commit" "$F/out"
else grep -q '::error::' "$F/out" && ok "check mode: exit 1 with an error on a code commit" || bad "check error" "$F/out"; fi
GITHUB_REPOSITORY=o/r bash "$S" "not-a-sha" 2>/dev/null | grep -qx release=false && ok "odd sha: false" || bad "odd sha"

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
    # Nothing of the repository runs before relpr on a pull request: only
    # the checkout, or steps that run on tags and dispatches only.
    before = j["steps"][:ids.index("relpr")]
    good = all(str(b.get("uses", "")).startswith("actions/checkout@")
               or ("github.event_name == 'pull_request'" not in str(b.get("if", "")) and ("startsWith(github.ref, 'refs/tags/v')" in str(b.get("if", "")) or "inputs." in str(b.get("if", ""))))
               for b in before)
    print(("ok" if good else "FAIL") + " %s: no repository code runs before relpr on a pull request" % name)
    after = [b for b in j["steps"][ids.index("relpr") + 1:] if "GH_TOKEN" in b.get("env", {}) and "github.token" in str(b["env"]["GH_TOKEN"])]
    def pr_excluded(c):  # the step's if cannot be true on a pull_request event
        c = str(c or "")
        return c.strip() == "github.event_name != 'pull_request'" or (
            "pull_request" not in c and "||" not in c and ("github.event_name == 'push'" in c or "github.event_name == 'workflow_dispatch'" in c))
    gate = [b for b in after if not pr_excluded(b.get("if"))]
    print(("ok" if not gate else "FAIL") + " %s: no later step of job %s has the token on a pull request (%s)" % (name, job, ", ".join(b.get("id") or b.get("name", "?") for b in gate) or "none"))
    # The path checks are the base's copies, fetched before repository code runs.
    pc = [b for b in j["steps"] if b.get("name") == "The base's path checks"]
    good = (len(pc) == 1 and j["steps"].index(pc[0]) < ids.index(step_id) and 'git show "$BASE:.github/scripts/$f"' in pc[0]["run"]
            and ".github/scripts/docs-only.sh" not in run and ".github/scripts/gui-paths.sh" not in run
            and 'bash "$RUNNER_TEMP/base-scripts/docs-only.sh" "$BASE" "$GITHUB_SHA"' in run and "GH_TOKEN" not in pc[0].get("env", {})
            and (name != "gui-matrix.yml" or ('gp=$(bash "$RUNNER_TEMP/base-scripts/gui-paths.sh" "$BASE" "$GITHUB_SHA")' in run
                                              and "gp='gui=true'" in run and "gui-paths.sh" in pc[0]["run"].replace("docs-only.sh", ""))))
    print(("ok" if good else "FAIL") + " %s: docs-only.sh (and gui-paths.sh) run from the base's copies" % name)
    if job == "version":
        rcs = [b for b in j["steps"] if b.get("id") == "rc"][0]
        good = (rcs.get("if") == "github.event_name != 'pull_request'"
                and j["outputs"]["publish"] == "${{ steps.rc.outputs.publish || 'false' }}"
                and j["outputs"]["promote"] == "${{ steps.rc.outputs.promote || 'false' }}")
        print(("ok" if good else "FAIL") + " %s: step rc (token, secrets) never runs on a pull request; its outputs default to no release" % name)
    good = (i >= 0 and '[ "$BASE_REF" = main ]' in run[max(0, i - 200):i + 200] and '"$RELEASE_COMMIT" = true' in run
            and st["env"].get("RELEASE_COMMIT") == "${{ steps.relpr.outputs.release }}"
            and "GH_TOKEN" not in st.get("env", {}) and "release-commit.sh" not in run)
    print(("ok" if good else "FAIL") + " %s: the release skip needs base main and relpr's answer; no token in that step's own env (gui-matrix sets a read-only one workflow-wide)" % name)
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
  [ "$(grep -c . "$W/wf")" -eq 23 ] && ok "the workflow checker reported all 23 checks" || bad "the workflow checker reported $(grep -c . "$W/wf") of 23 checks"
else
  bad "no PyYAML: cannot check the workflows (studio_runner_test installs it)"
fi

echo "release_commit_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
