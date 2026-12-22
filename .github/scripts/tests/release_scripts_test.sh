#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# The release scripts against written API responses (stub-gh): tested-tree.sh
# (test reuse on a tag), release-candidate.sh and rc-manifest.py (promotion),
# release-draft.sh (one draft per tag, also when jobs race). Each case states
# what the script must decide.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/.."
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"; cp "$HERE/stub-gh" "$W/bin/gh"; cp "$HERE/stub-curl" "$W/bin/curl"; chmod +x "$W/bin/gh" "$W/bin/curl"
export PATH="$W/bin:$PATH"
# Retry pauses off in the tests (the scripts retry API reads; the cases count tries, not seconds).
export RELEASE_API_SLEEP=0 RECHECK_SLEEP=0 PREBUILT_API_SLEEP=0
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
R=o/r; TREE=t1; SHA=c1; RUN=900; WID=7
fixtures() {  # fresh fixture dir in $F
  F="$W/f$((++n))"; mkdir -p "$F"; export GH_FIXTURES="$F"
  echo "{\"tree\": {\"sha\": \"$TREE\"}}" > "$F/repos_o_r_git_commits_$SHA.json"
  echo "{\"workflow_id\": $WID}" > "$F/repos_o_r_actions_runs_$RUN.json"
  # release-candidate.sh asks for the dispatch runs of the tag's commit first (head_sha): none, unless a case says.
  echo '{"workflow_runs": []}' > "$F/repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_head_sha_${SHA}_per_page_100.json"
}
n=0
arts() {  # run-id live artifact names... (any name prefixed with "-" is expired)
  local id=$1; shift; local j='{"artifacts": [' sep="" k=0
  mkdir -p "$F/artids"
  for a in "$@"; do e=false; case $a in -*) e=true; a=${a#-};; esac
    k=$((k + 1)); echo "$id/$a" > "$F/artids/$id$k"
    j="$j$sep{\"id\": $id$k, \"name\": \"$a\", \"expired\": $e}"; sep=,; done
  echo "$j]}" > "$F/repos_o_r_actions_runs_${id}_artifacts_per_page_100.json"
}
run_env() { env GITHUB_REPOSITORY=$R GITHUB_RUN_ID=$RUN GITHUB_SHA=$SHA GH_TOKEN=x "$@"; }

# ------------------------------------------------------------------ tested-tree.sh
tt() {  # expect-reuse case-name; the runs list and jobs are in $F
  local out="$F/out"; : > "$out"
  run_env GITHUB_EVENT_NAME=push GITHUB_REF=refs/tags/v1.2.3 GITHUB_OUTPUT="$out" GITHUB_STEP_SUMMARY=/dev/null OPENMS_IDENTITY="${IDENT-idA}" \
    bash "$S/tested-tree.sh" linux-x64 > "$F/log" 2>&1
  if grep -qx "reuse=$1" "$out"; then ok "tested-tree: $2"; else bad "tested-tree: $2" "$F/log"; fi
}
runs() {  # id:event:tree[:status] ... (status default completed); also each run as read by id (run_attempt 1)
  local j='{"workflow_runs": ['; local sep=""
  for r in "$@"; do IFS=: read -r id ev tr stt <<< "$r"
    [ -f "$F/repos_o_r_actions_runs_$id.json" ] || echo "{\"id\": $id, \"run_attempt\": 1, \"status\": \"${stt:-completed}\", \"head_branch\": \"b\", \"head_sha\": \"s$id\", \"head_commit\": {\"tree_id\": \"$tr\"}}" > "$F/repos_o_r_actions_runs_$id.json"
    j="$j$sep{\"id\": $id, \"event\": \"$ev\", \"head_branch\": \"b\", \"head_sha\": \"s$id\", \"run_attempt\": 1, \"status\": \"${stt:-completed}\", \"head_commit\": {\"tree_id\": \"$tr\"}}"; sep=,; done
  echo "$j]}"
}
ident() {  # run-id identity: the run's openms-identity-linux-x64-test artifact
  mkdir -p "$F/artifacts/$1/openms-identity-linux-x64-test"; printf 'leg=linux-x64\nidentity=%s\n' "$2" > "$F/artifacts/$1/openms-identity-linux-x64-test/linux-x64-test.txt"
  arts "$1" openms-identity-linux-x64-test
}
jobs() {  # job-name step-name conclusion
  echo "{\"jobs\": [{\"name\": \"$1\", \"conclusion\": \"$3\", \"steps\": [{\"name\": \"$2\", \"conclusion\": \"$3\"}]}]}"
}
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
jobs linux-x64 Test success > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt true "a dispatch run of the tree passed Test"
IDENT=idB tt false "R6: a run tested against another OpenMS/compiler does not count"
IDENT="" tt false "R6: without this job's identity nothing is reused"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
jobs linux-x64 Test success > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"
tt false "R6: a run that recorded no identity does not count"
fixtures; runs 801:pull_request:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
jobs linux-x64 Test success > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"
tt false "a pull_request run does not count"
fixtures; runs 801:workflow_dispatch:t2 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
jobs linux-x64 Test success > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"
tt false "another tree does not count"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
jobs linux-x64 Test failure > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"
tt false "a failed Test step does not count"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "other"], "runner_name": "box", "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt false "S1: a job on a self-hosted runner other than the studio does not count"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "impostor", "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt false "S1: the studio label on another runner does not count"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio", "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt true "S1: a job on the studio (mac-studio) counts"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": "mac-studio-test", "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt true "S1: a job on the studio's test runner (mac-studio-test) counts"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": "mac-studio", "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt false "S1: the studio-test label on another runner (even mac-studio) does not count"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio-test", "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt false "S1: the studio label on the test runner does not count"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
echo '{"jobs": [{"name": "linux-x64", "conclusion": "success", "labels": ["ubuntu-24.04"], "steps": [{"name": "Test", "conclusion": "success"}]}]}' \
  > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"; ident 801 idA
tt true "S1: a job on a GitHub-hosted runner (labels given) counts"
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
jobs "linux-x64 build" Test success > "$F/repos_o_r_actions_runs_801_jobs_per_page_100.json"
tt false "the build job (another name) does not count"
fixtures; runs 801:workflow_dispatch:t1 802:push:t1 > "$F/repos_o_r_actions_workflows_7_runs_per_page_100.json"
touch "$F/repos_o_r_actions_runs_801_jobs_per_page_100.fail"
jobs linux-x64 Test success > "$F/repos_o_r_actions_runs_802_jobs_per_page_100.json"; ident 802 idA
tt true "an unreadable run is skipped, the next one counts"
fixtures; touch "$F/repos_o_r_actions_workflows_7_runs_per_page_100.fail"
tt false "an API error runs the tests"

# ------------------------------------------------------------------ rc-manifest.py
PY=$(command -v python3)
M="$W/m"; mkdir -p "$M/a/A1" "$M/a/A2"
echo deb > "$M/a/A1/x.deb"; echo tgz > "$M/a/A1/x.tar.gz"; echo img > "$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg"
"$PY" "$S/rc-manifest.py" part --job gui-linux --artifact A1 --group linux-x64 --runner github-hosted --out "$M/p1.json" \
  fastag-gui_1.2.3_amd64.deb="$M/a/A1/x.deb" FASTag-1.2.3-gui-linux-x64.tar.gz="$M/a/A1/x.tar.gz" > /dev/null \
  && "$PY" "$S/rc-manifest.py" part --job macos-app --artifact A2 --group macos --runner github-hosted --out "$M/p2.json" \
     FASTag-1.2.3-gui-macos-arm64.dmg="$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg" > /dev/null \
  && ok "rc-manifest: parts" || bad "rc-manifest: parts"
"$PY" "$S/rc-manifest.py" merge --out "$M/m.json" --meta tree=t1 --meta version=1.2.3 --meta run_id=801 --meta workflow_id=7 --meta run_attempt=1 \
  --meta macos_signed=true --require fastag-gui_1.2.3_amd64.deb "$M/p1.json" "$M/p2.json" > /dev/null \
  && ok "rc-manifest: merge" || bad "rc-manifest: merge"
"$PY" "$S/rc-manifest.py" merge --out "$M/m2.json" --meta tree=t1 --meta version=1.2.3 --meta run_id=801 --meta workflow_id=7 \
  --require FASTag-1.2.3-linux-x64.tar.gz "$M/p1.json" 2> /dev/null && bad "rc-manifest: a missing required file fails the merge" \
  || ok "rc-manifest: a missing required file fails the merge"
"$PY" "$S/rc-manifest.py" merge --out "$M/m3.json" --meta tree=t1 --meta version=1.2.3 --meta run_id=801 --meta workflow_id=7 \
  --require fastag-gui_1.2.3_amd64.deb --require FASTag-1.2.3-gui-linux-x64.tar.gz --exact "$M/p1.json" "$M/p2.json" 2> /dev/null \
  && bad "R1: rc-manifest: --exact refuses a file outside the set" || ok "R1: rc-manifest: --exact refuses a file outside the release set"
"$PY" "$S/rc-manifest.py" merge --out "$M/m3.json" --meta tree=t1 --meta version=1.2.3 --meta run_id=801 --meta workflow_id=7 \
  --require fastag-gui_1.2.3_amd64.deb --require FASTag-1.2.3-gui-linux-x64.tar.gz --exact "$M/p1.json" > /dev/null \
  && ok "R1: rc-manifest: --exact takes exactly the set" || bad "R1: rc-manifest: --exact takes exactly the set"
X=$("$S/../../tools/release_assets.sh" expected 1.2.3 all)
[ "$(wc -l <<< "$X" | tr -d ' ')" = 16 ] && grep -qx FASTag-1.2.3-gui-linux-x64.AppImage <<< "$X" && grep -qx FASTag-1.2.3-gui-linux-arm64.AppImage <<< "$X" \
  && [ "$("$S/../../tools/release_assets.sh" expected 1.2.3 unix | wc -l | tr -d ' ')" = 14 ] \
  && ok "R1: release_assets.sh expected: 16 files (14 Unix, both AppImages; 2 Windows)" || bad "R1: release_assets.sh expected"
"$S/../../tools/release_assets.sh" expected 1.2.3 all | "$S/../../tools/release_assets.sh" check 1.2.3 > /dev/null \
  && ok "R1: every expected name passes the name check" || bad "R1: expected names fail the name check"
# S1: only builds of GitHub-hosted runners and of the studio (mac-studio) become a candidate.
RUNNER_ENVIRONMENT=github-hosted "$PY" "$S/rc-manifest.py" part --job j --artifact A2 --out "$M/p0.json" \
  FASTag-1.2.3-gui-macos-arm64.dmg="$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg" > /dev/null 2>&1 \
  && bad "S1: rc-manifest: a part without --runner is refused (no env fallback)" || ok "S1: rc-manifest: a part without --runner is refused (no env fallback)"
grep -q '"runner": "github-hosted"' "$M/p2.json" && ok "S1: rc-manifest: part records the runner" \
  || bad "S1: rc-manifest: part records the runner" "$M/p2.json"
"$PY" "$S/rc-manifest.py" part --job macos-app --artifact A2 --group macos --runner self-hosted:other --out "$M/p2s.json" \
  FASTag-1.2.3-gui-macos-arm64.dmg="$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg" > /dev/null \
  && "$PY" "$S/rc-manifest.py" merge --out "$M/ms.json" --meta tree=t1 --meta version=1.2.3 --meta run_id=801 --meta workflow_id=7 \
     --meta runner=github-hosted "$M/p1.json" "$M/p2s.json" > "$M/ms.log" 2>&1 \
  && bad "S1: rc-manifest: merge refuses a build of another self-hosted runner" "$M/ms.log" \
  || { grep -q 'GitHub-hosted' "$M/ms.log" && [ ! -f "$M/ms.json" ] && ok "S1: rc-manifest: merge refuses a build of another self-hosted runner (no manifest written)" \
       || bad "S1: rc-manifest: merge refuses a build of another self-hosted runner" "$M/ms.log"; }
grep -q '"runner": "github-hosted"' "$M/m.json" && ok "S1: rc-manifest: the manifest records the runner" || bad "S1: rc-manifest: the manifest records the runner" "$M/m.json"
vfm() { "$PY" "$S/rc-manifest.py" verify "$1" --tree t1 --version 1.2.3 --run-id 801 --workflow-id 7 > /dev/null 2>&1; }
"$PY" -c 'import json,sys; m=json.load(open(sys.argv[1])); m["files"][0]["runner"]="self-hosted"; json.dump(m, open(sys.argv[2], "w"))' "$M/m.json" "$M/mv1.json"
vfm "$M/mv1.json" && bad "S1: rc-manifest: verify refuses a manifest with a file of another self-hosted runner" || ok "S1: rc-manifest: verify refuses a manifest with a file of another self-hosted runner"
"$PY" -c 'import json,sys; m=json.load(open(sys.argv[1])); m["files"][0]["runner"]="self-hosted:mac-studio"; m["runner"]="github-hosted,self-hosted:mac-studio"; json.dump(m, open(sys.argv[2], "w"))' "$M/m.json" "$M/mv4.json"
vfm "$M/mv4.json" && ok "S1: rc-manifest: verify accepts a manifest with a studio file" || bad "S1: rc-manifest: verify accepts a manifest with a studio file"
"$PY" "$S/rc-manifest.py" part --job macos-app --artifact A2 --group macos --runner self-hosted:mac-studio --out "$M/p2m.json" \
     FASTag-1.2.3-gui-macos-arm64.dmg="$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg" >/dev/null 2>&1 \
  && "$PY" "$S/rc-manifest.py" merge --out "$M/mm.json" --meta tree=t1 --meta version=1.2.3 --meta run_id=900 --meta workflow_id=7 "$M/p1.json" "$M/p2m.json" > "$M/mm.log" 2>&1 \
  && grep -q '"runner": "github-hosted,self-hosted:mac-studio"' "$M/mm.json" \
  && ok "S1: rc-manifest: merge takes a studio build and records both runners" || bad "S1: rc-manifest: merge takes a studio build and records both runners" "$M/mm.log"
"$PY" -c 'import json,sys; m=json.load(open(sys.argv[1])); del m["runner"]; [f.pop("runner") for f in m["files"]]; json.dump(m, open(sys.argv[2], "w"))' "$M/m.json" "$M/mv2.json"
vfm "$M/mv2.json" && bad "S1: rc-manifest: verify refuses a manifest that records no runner" || ok "S1: rc-manifest: verify refuses a manifest that records no runner (older candidates rebuild)"
"$PY" -c 'import json,sys; m=json.load(open(sys.argv[1])); m["runner"]="self-hosted"; json.dump(m, open(sys.argv[2], "w"))' "$M/m.json" "$M/mv3.json"
vfm "$M/mv3.json" && bad "S1: rc-manifest: verify refuses a manifest whose runner is self-hosted" || ok "S1: rc-manifest: verify refuses a manifest whose runner is self-hosted"
vfm "$M/m.json" && ok "S1: rc-manifest: verify takes the GitHub-hosted manifest" || bad "S1: rc-manifest: verify takes the GitHub-hosted manifest"
vf() { "$PY" "$S/rc-manifest.py" verify "$M/m.json" --tree "$1" --version "$2" --run-id "$3" --workflow-id 7 ${4:+--meta "$4"} > /dev/null 2>&1; }
vf t1 1.2.3 801 && ok "rc-manifest: verify" || bad "rc-manifest: verify"
vf t2 1.2.3 801 && bad "rc-manifest: another tree is refused" || ok "rc-manifest: another tree is refused"
vf t1 1.2.4 801 && bad "rc-manifest: another version is refused" || ok "rc-manifest: another version is refused"
vf t1 1.2.3 802 && bad "rc-manifest: another run is refused" || ok "rc-manifest: another run is refused"
vf t1 1.2.3 801 macos_signed=false && bad "rc-manifest: another signing is refused" || ok "rc-manifest: another signing is refused"
"$PY" "$S/rc-manifest.py" check "$M/m.json" --dir "$M/a" --out "$M/out" --group linux-x64 > /dev/null \
  && [ -f "$M/out/fastag-gui_1.2.3_amd64.deb" ] && ok "rc-manifest: check copies the verified files under their names" \
  || bad "rc-manifest: check copies the verified files under their names"
echo tampered > "$M/a/A1/x.deb"
"$PY" "$S/rc-manifest.py" check "$M/m.json" --dir "$M/a" --out "$M/out2" --group linux-x64 > /dev/null 2>&1 \
  && bad "rc-manifest: a changed byte is refused" || ok "rc-manifest: a changed byte is refused"
d=$("$PY" -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' "$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg")
echo "{\"assets\": [{\"name\": \"FASTag-1.2.3-gui-macos-arm64.dmg\", \"size\": 4, \"digest\": \"sha256:$d\"}]}" > "$M/assets.json"
"$PY" "$S/rc-manifest.py" release "$M/m.json" "$M/assets.json" --group macos > /dev/null \
  && ok "rc-manifest: release digests match" || bad "rc-manifest: release digests match"
echo "{\"assets\": [{\"name\": \"FASTag-1.2.3-gui-macos-arm64.dmg\", \"size\": 4, \"digest\": \"sha256:$d\"}]}" > "$M/assets.json"
"$PY" "$S/rc-manifest.py" release "$M/p2.json" "$M/assets.json" > /dev/null \
  && ok "rc-manifest: release digests against a part (not a manifest)" || bad "rc-manifest: release digests against a part"
echo '{"assets": [{"name": "FASTag-1.2.3-gui-macos-arm64.dmg", "size": 4, "digest": "sha256:00"}]}' > "$M/assets.json"
"$PY" "$S/rc-manifest.py" release "$M/m.json" "$M/assets.json" --group macos > /dev/null \
  && bad "rc-manifest: another release digest is refused" || ok "rc-manifest: another release digest is refused"

# ------------------------------------------------------------------ release-candidate.sh
rc() {  # expect case-name [RC_META]; fails closed: no promotion exits 1 (RC_REQUIRE=0: 0)
  local out="$F/out" want=0; : > "$out"
  [ "$1" = false ] && [ "${RC_REQUIRE:-1}" != 0 ] && want=1
  run_env VERSION=1.2.3 GITHUB_OUTPUT="$out" GITHUB_STEP_SUMMARY="$F/summary" RC_META="${3:-}" \
    RC_LOOKUP_WAIT="${RCW:-0}" RC_POLL="${RCP:-0}" RC_API_SLEEP=0 bash "$S/release-candidate.sh" "$F/rc" > "$F/log" 2>&1
  local got=$?
  if grep -qx "promote=$1" "$out" && [ "$got" = "$want" ]; then ok "release-candidate: $2"; else bad "release-candidate: $2 (exit $got)" "$F/log"; fi
}
cand() {  # run-id manifest-run-id
  mkdir -p "$F/artifacts/$1/release-candidate-manifest"
  sed "s/\"run_id\": \"801\"/\"run_id\": \"$2\"/" "$M/m.json" > "$F/artifacts/$1/release-candidate-manifest/manifest.json"
  jobs "release candidate" "Merge" success > "$F/repos_o_r_actions_runs_$1_attempts_1_jobs_per_page_100.json"
  echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["macos-15"]}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
    | alljobs "$1"
  arts "$1" release-candidate-manifest A1 A2
}
# The runs' jobs of every attempt (one page; total_count as the API gives it: the script checks that every page came).
alljobs() { jq -c '. + {total_count: (.jobs | length)}' > "$F/repos_o_r_actions_runs_$1_jobs_filter_all_per_page_100.json"; }
LIST=repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_per_page_100.json
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rc true "a candidate of the tree with a matching manifest"
grep -q '"version": "1.2.3"' "$F/rc/manifest.json" && ok "release-candidate: the manifest is kept" || bad "release-candidate: the manifest is kept"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rc false "a manifest without the required signing" "macos_signed=false"
fixtures; runs 801:workflow_dispatch:t2 > "$F/$LIST"; cand 801 801
rc false "another tree is no candidate"
fixtures; runs 802:workflow_dispatch:t1 > "$F/$LIST"; cand 802 801
rc false "a manifest naming another run is refused"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
jobs "release candidate" "Merge" failure > "$F/repos_o_r_actions_runs_801_attempts_1_jobs_per_page_100.json"
rc false "a failed release candidate job is no candidate"
fixtures; runs 803:workflow_dispatch:t1 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
jobs "release candidate" "Merge" success > "$F/repos_o_r_actions_runs_803_attempts_1_jobs_per_page_100.json"
rc true "a newer run without its manifest is skipped, the older candidate counts"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc true "S1: a run whose macOS jobs ran on the studio is a candidate"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}, {"name": "macos-arm64", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": "mac-studio-test"}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc true "S1: a run whose macOS test ran on the studio's test runner is a candidate"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}, {"name": "macos-arm64", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": "mac-studio-test"}, {"name": "promoted macOS images", "status": "completed", "conclusion": "skipped", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": null, "runner_id": null, "steps": []}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc true "S1: a skipped self-hosted job that never got a runner (the tag-only macOS smoke, v1.21.5) does not disqualify"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}, {"name": "promoted macOS images", "status": "completed", "conclusion": "skipped", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": "other-box", "runner_id": 7, "steps": []}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc false "S1: a 'skipped' self-hosted job that names another runner still disqualifies"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}, {"name": "macos-arm64", "status": "completed", "conclusion": "success", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": null, "runner_id": null, "steps": []}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc false "S1: a self-hosted job that ran without a runner name is never a candidate"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}, {"name": "macos-arm64", "labels": ["self-hosted", "macOS", "ARM64", "studio-test"], "runner_name": "other-box"}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc false "S1: the studio-test label on another runner is never a candidate"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "other-box"}, {"name": "release candidate", "labels": ["ubuntu-24.04"]}]}' \
  | alljobs 801
rc false "S1: a run with a job on another self-hosted runner is never a candidate"
grep -q 'ran jobs on a self-hosted runner' "$F/log" && ok "release-candidate: S1: ... for that reason" || bad "release-candidate: S1: ... for that reason" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rm -f "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.json"
rc false "S1: a run whose runners cannot be read is no candidate"
grep -q 'could not read the runners' "$F/log" && ok "release-candidate: S1: ... for that reason" || bad "release-candidate: S1: ... for that reason" "$F/log"
fixtures; touch "$F/${LIST%.json}.fail"
rc false "an API error fails closed (no silent rebuild)"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rm -f "$F/repos_o_r_git_commits_$SHA.json"
rc false "an unreadable tag commit fails closed"

fixtures; runs 803:workflow_dispatch:t1 801:workflow_dispatch:t1 > "$F/$LIST"; cand 803 803; cand 801 801
arts 803 release-candidate-manifest A1 -A2
rc true "a newer candidate with an expired artifact is skipped, the complete older one counts"
grep -qx 'run_id=801' "$F/out" && ok "release-candidate: ... and it is the older run" || bad "release-candidate: ... and it is the older run" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801; arts 801 release-candidate-manifest A1
rc false "a candidate whose payload artifact is gone builds everything"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
sed -i.bak 's/"run_attempt": "1"/"run_attempt": "2"/' "$F/artifacts/801/release-candidate-manifest/manifest.json"
rc false "a manifest of another attempt is refused"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rc true "the manifest's sha256 is an output" && grep -q '^manifest_sha256=[0-9a-f]\{64\}$' "$F/out" \
  && ok "release-candidate: manifest_sha256 written" || bad "release-candidate: manifest_sha256 written" "$F/out"
# A2: the tag fails closed. A lookup that cannot tell is asked again (RC_LOOKUP_WAIT), then fails naming the reason;
# "no candidate" fails at once; RC_REQUIRE=0 keeps the old answer; force_rebuild never reaches the lookup (below).
fixtures; touch "$F/${LIST%.json}.fail"
s0=$(date +%s); RCW=2 RCP=5 rc false "A2: a lookup that keeps failing is asked again, then fails closed"
[ $(( $(date +%s) - s0 )) -lt 6 ] && ok "release-candidate: A2: ... the last pause is cut to the bound (RC_LOOKUP_WAIT)" || bad "release-candidate: bound" "$F/log"
[ "$(grep -c 'event=workflow_dispatch&per_page=100$' "$F/calls")" -ge 6 ] && grep -q 'title=No release candidate::could not list' "$F/log" && grep -q 'still not known after 2 s' "$F/log" \
  && grep -q 'RELEASE_FORCE_REBUILD' "$F/log" && ok "release-candidate: A2: ... asked in more than one pass, the error names the reason and the override" || bad "release-candidate: A2: retry passes" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801; echo 4 > "$F/${LIST%.json}.failn"
RCW=30 RCP=0 rc true "A2: a lookup error that clears within the wait promotes"
fixtures; runs 801:workflow_dispatch:t2 > "$F/$LIST"
s0=$(date +%s); RCW=600 RCP=60 rc false "A2: no candidate of the tree fails at once (no wait)"
[ $(( $(date +%s) - s0 )) -lt 30 ] && [ "$(grep -c "git/commits/$SHA" "$F/calls")" = 1 ] && grep -q 'no completed dispatch run of tree t1' "$F/log" \
  && ok "release-candidate: A2: ... in one pass, naming the tree" || bad "release-candidate: A2: no candidate is final" "$F/log"
fixtures; runs 802:workflow_dispatch:t1:in_progress > "$F/$LIST"
rc false "A2: a dispatch run of the tree still running is waited for (RC_LOOKUP_WAIT), then fails"
grep -q 'run 802 of tree t1 is still in_progress' "$F/log" && ok "release-candidate: A2: ... naming the running run" || bad "release-candidate: A2: running run" "$F/log"
fixtures; runs 802:workflow_dispatch:t1:in_progress 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rc true "A2: a complete candidate is taken while a newer run of the tree is still running"
fixtures; touch "$F/${LIST%.json}.fail"
RC_REQUIRE=0 rc false "A2: RC_REQUIRE=0 keeps the old answer (promote=false, exit 0, no retry)"
# The recency window is not the only source: the tag commit's own runs (head_sha) and its parents' (a tag on the
# merge commit, the candidates on the release branch's head) are asked by head_sha.
fixtures; echo '{"tree": {"sha": "t1"}, "parents": [{"sha": "p0"}, {"sha": "p9"}]}' > "$F/repos_o_r_git_commits_$SHA.json"
echo '{"workflow_runs": []}' > "$F/$LIST"; echo '{"workflow_runs": []}' > "$F/repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_head_sha_p0_per_page_100.json"
runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_head_sha_p9_per_page_100.json"; cand 801 801
rc true "a candidate of the tag commit's parent is found by head_sha, outside the recency window"
fixtures; runs 803:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_head_sha_${SHA}_per_page_100.json"
runs 803:workflow_dispatch:t1 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
jobs "release candidate" "Merge" failure > "$F/repos_o_r_actions_runs_803_attempts_1_jobs_per_page_100.json"
rc true "a rejected run listed by head_sha and in the window is looked at once, then the next run" \
  && [ "$(grep -c 'runs/803/attempts/1/jobs' "$F/calls")" = 1 ] && grep -qx 'run_id=801' "$F/out" \
  && ok "release-candidate: ... (one jobs query for 803, 801 promoted)" || bad "release-candidate: dedupe" "$F/calls"
# Review (codex, kimi): the head_sha list says attempt 1 completed, a re-run has since started attempt 2. The run's
# own record decides: attempt 1 is superseded, never promoted.
fixtures; runs 801:workflow_dispatch:t1 > "$F/repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_head_sha_${SHA}_per_page_100.json"
echo '{"workflow_runs": []}' > "$F/$LIST"; cand 801 801
echo '{"id": 801, "run_attempt": 2, "status": "in_progress", "head_branch": "b", "head_sha": "s801", "head_commit": {"tree_id": "t1"}}' > "$F/repos_o_r_actions_runs_801.json"
rc false "a re-run started after the list: the superseded attempt is not promoted (waited for, then fails)"
grep -q 'run 801 .*still in_progress' "$F/log" && ! grep -q 'runs/801/attempts/1/jobs' "$F/calls" \
  && ok "release-candidate: ... attempt 2 read from the run, attempt 1 never checked" || bad "release-candidate: re-run race" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo 01 > "$F/repos_o_r_actions_runs_801.failseq"; echo '{"id": 801, "run_attempt": 1, "status": "completed", "head_branch": "b", "head_sha": "s801", "head_commit": {"tree_id": "t1"}}' > "$F/repos_o_r_actions_runs_801.json"
RCW=30 rc true "the run is read again right before promoting (a failed re-read is asked again, then promotes)"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"id": 801, "run_attempt": 2, "status": "in_progress", "head_branch": "b", "head_sha": "s801", "head_commit": {"tree_id": "t1"}}' > "$F/repos_o_r_actions_runs_801.then.json"
rc false "a re-run started between the first and the final read of the run is not promoted"
grep -q "run 801 is now '2 in_progress', not attempt 1 completed" "$F/log" && grep -q 'runs/801/attempts/1/jobs' "$F/calls" \
  && ok "release-candidate: ... (attempt 1 checked, then refused at the final read)" || bad "release-candidate: final re-read" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801; touch "$F/repos_o_r_actions_runs_801_attempts_1_jobs_per_page_100.empty"
rc false "an empty 200 body for the jobs is 'not known', never 'no candidate job'"
grep -q 'not known\|still not known' "$F/log" && grep -q 'could not read the jobs of run 801' "$F/log" && ok "release-candidate: ... (named)" || bad "release-candidate: empty jobs body" "$F/log"
fixtures; touch "$F/${LIST%.json}.empty"
rc false "an empty 200 body for the run list is 'not known'"
grep -q "could not list this workflow's dispatch runs (newest 100)" "$F/log" && ok "release-candidate: ... (named)" || bad "release-candidate: empty list body" "$F/log"
fixtures; touch "$F/${LIST%.json}.fail"
RC_REQUIRE=false rc false "RC_REQUIRE other than 0 or 1 fails closed"

# The version job's step (ci.yml) around the lookup: force_rebuild still rebuilds, logged loudly, without asking
# for a candidate; without it, no candidate fails the step.
"$PY" - "$S/../workflows/ci.yml" > "$W/version-step.sh" <<'PY'
import sys, yaml
d = yaml.safe_load(open(sys.argv[1]))
print(next(s["run"] for s in d["jobs"]["version"]["steps"] if s.get("id") == "rc"))
PY
vstep() {  # extra env...; runs the step in a copy of the repo's .github/scripts
  : > "$F/out"; mkdir -p "$F/ws/.github"; cp -R "$S" "$F/ws/.github/scripts"
  (cd "$F/ws" && env GITHUB_REPOSITORY=$R GH_REPO=$R GITHUB_RUN_ID=$RUN GITHUB_SHA=$SHA GH_TOKEN=x VERSION=1.2.3 RC_META=macos_signed=true \
     GITHUB_OUTPUT="$F/out" GITHUB_STEP_SUMMARY="$F/summary" RUNNER_TEMP="$F" RC_LOOKUP_WAIT=0 RC_API_SLEEP=0 RELEASE_POLL=0 \
     IS_TAG_PUSH=true GITHUB_REF_NAME=v1.2.3 PROMOTE_TO= PAIR= DRY=false FULL=false FORCE_INPUT=false "$@" bash "$W/version-step.sh" > "$F/log" 2>&1)
}
fixtures; echo '{"workflow_runs": []}' > "$F/$LIST"
vstep FORCE=true && grep -qx promote=false "$F/out" && grep -q '^release_id=[0-9]' "$F/out" && grep -q 'title=Forced rebuild' "$F/log" \
  && ! grep -q 'actions/workflows' "$F/calls" && ok "A2: version step: force_rebuild/RELEASE_FORCE_REBUILD still rebuilds (logged, no lookup, a draft)" || bad "A2: forced rebuild" "$F/log"
fixtures; echo '{"workflow_runs": []}' > "$F/$LIST"
vstep FORCE=false && bad "A2: version step: a tag without a candidate fails" "$F/log" \
  || { ! grep -q '^release_id=' "$F/out" && ! grep -q '^release=' "$F/out" && grep -q 'No release candidate' "$F/log" \
       && ok "A2: version step: a tag without a candidate fails before any draft, writing no release= (the release jobs stay skipped)" || bad "A2: tag without candidate" "$F/log"; }
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
vstep FORCE=false && grep -qx promote=true "$F/out" && grep -q '^release_id=[0-9]' "$F/out" && ok "A2: version step: a tag with its candidate promotes" || bad "A2: tag promotes" "$F/log"

# 2026-12-08 (#323 review leftovers): the runner check reads every page whole. A job list split over two pages
# counts both; a lost or odd later page is "not known" (it was fail-open: a good first page stood for all).
JA='{"jobs": [{"name": "release candidate", "labels": ["ubuntu-24.04"]}], "total_count": 2}'
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo "$JA" > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.json"
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "mac-studio"}], "total_count": 2}' > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.page2.json"
rc true "pages: a job list over two pages (studio job on page 2) is read whole"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo "$JA" > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.json"
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["self-hosted", "macOS", "ARM64", "studio"], "runner_name": "other-box"}], "total_count": 2}' > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.page2.json"
rc false "pages: a foreign self-hosted job on page 2 disqualifies"
grep -q 'ran jobs on a self-hosted runner' "$F/log" && ok "release-candidate: pages: ... named" || bad "release-candidate: page 2 foreign" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo "$JA" > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.json"
rc false "pages: a lost or empty later page (fewer jobs than total_count) is not known, never 'no foreign job'"
grep -q 'could not read the runners of run 801' "$F/log" && ok "release-candidate: pages: ... named" || bad "release-candidate: lost page" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo "$JA" > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.json"; echo '{}' > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.page2.json"
rc false "pages: an odd later page ({}) is not known"
grep -q 'could not read the runners of run 801' "$F/log" && ok "release-candidate: pages: ... named" || bad "release-candidate: odd page" "$F/log"
# Odd 200 bodies: a commit answer without a tree, a run read without one, are "not known" (were a tree "null":
# "no candidate", or "another tree": skipped).
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801; echo '{}' > "$F/repos_o_r_git_commits_$SHA.json"
rc false "an odd commit answer ({}) is not known"
grep -q "could not read the tree of $SHA" "$F/log" && ok "release-candidate: ... (named)" || bad "release-candidate: odd commit" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"id": 801, "run_attempt": 1, "status": "completed", "head_branch": "b", "head_sha": "s801"}' > "$F/repos_o_r_actions_runs_801.json"
rc false "a run read without its tree is not known, never another tree"
grep -q 'could not read run 801' "$F/log" && ok "release-candidate: ... (named)" || bad "release-candidate: run without tree" "$F/log"
# RC_CHECK_ONLY (release-finish.sh decide, before the tag): the same lookup, one pass, exit codes 0/1/2/3, the
# workflow named by RC_WORKFLOW (no GITHUB_RUN_ID), no ::error, no summary.
rcc() {  # expect-exit case-name
  local out="$F/out"; : > "$out"; : > "$F/summary"
  env GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA GH_TOKEN=x VERSION=1.2.3 GITHUB_OUTPUT="$out" GITHUB_STEP_SUMMARY="$F/summary" \
    RC_CHECK_ONLY=1 RC_WORKFLOW=ci.yml RC_LOOKUP_WAIT=600 RC_POLL=60 RC_API_SLEEP=0 bash "$S/release-candidate.sh" "$F/rc" > "$F/log" 2>&1
  local got=$?
  if [ "$got" = "$1" ] && ! grep -q '::error\|::notice' "$F/log" && [ ! -s "$F/summary" ]; then ok "release-candidate check: $2"; else bad "release-candidate check: $2 (exit $got)" "$F/log"; fi
}
cfix() { fixtures; echo "{\"id\": $WID}" > "$F/repos_o_r_actions_workflows_ci.yml.json"; rm -f "$F/repos_o_r_actions_runs_$RUN.json"; }
cfix; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
rcc 0 "a promotable candidate: exit 0, promote=true, run_id" && grep -qx 'run_id=801' "$F/out" && grep -q 'would be promoted' "$F/log" \
  && ok "release-candidate check: ... outputs and log" || bad "release-candidate check: outputs" "$F/out"
cfix; runs 803:workflow_dispatch:t1 801:workflow_dispatch:t1 > "$F/$LIST"; cand 803 803; cand 801 801; arts 803 release-candidate-manifest A1 -A2
rcc 0 "a newer unusable candidate does not hide an older promotable one" && grep -qx 'run_id=801' "$F/out" \
  && ok "release-candidate check: ... 801" || bad "release-candidate check: older" "$F/out"
cfix; runs 801:workflow_dispatch:t2 > "$F/$LIST"
s0=$(date +%s); rcc 1 "no candidate of the tree: exit 1 at once"
[ $(( $(date +%s) - s0 )) -lt 30 ] && grep -q '^reason=no completed dispatch run of tree t1' "$F/out" && ok "release-candidate check: ... reason, no wait" || bad "release-candidate check: none" "$F/out"
cfix; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801; touch "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.fail"
rcc 2 "an API error: exit 2 (not known), no wait"
cfix; runs 802:workflow_dispatch:t1:in_progress > "$F/$LIST"
rcc 3 "only a run of the tree still going: exit 3"
cfix; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"workflow_runs": []}' > "$F/repos_o_r_actions_workflows_7_runs_event_workflow_dispatch_head_sha_${SHA}_per_page_100.json"
rm -f "$F/repos_o_r_actions_workflows_ci.yml.json"
rcc 2 "the workflow id unreadable: not known"
cfix; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
run_env VERSION=1.2.3 GITHUB_OUTPUT="$F/out" GITHUB_STEP_SUMMARY=/dev/null RC_WORKFLOW=ci.yml RC_LOOKUP_WAIT=0 bash "$S/release-candidate.sh" "$F/rc" > "$F/log" 2>&1
[ $? != 0 ] && grep -q "RC_WORKFLOW needs RC_CHECK_ONLY=1" "$F/log" && ok "release-candidate: RC_WORKFLOW without check mode is refused (a tag run asks for its own workflow)" || bad "release-candidate: RC_WORKFLOW alone" "$F/log"
fixtures; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
echo '{"jobs": [{"name": "release candidate", "labels": ["ubuntu-24.04"]}], "total_count": 2}' > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.json"
echo '{"jobs": [{"name": "macos-arm64 build", "labels": ["macos-15"]}], "total_count": 999}' > "$F/repos_o_r_actions_runs_801_jobs_filter_all_per_page_100.page2.json"
rc false "pages: pages that disagree on total_count are not known"
grep -q 'could not read the runners of run 801' "$F/log" && ok "release-candidate: pages: ... named" || bad "release-candidate: total_count mismatch" "$F/log"
cfix; runs 801:workflow_dispatch:t1 > "$F/$LIST"; cand 801 801
env GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA GH_TOKEN=x VERSION=1.2.3 GITHUB_OUTPUT="$F/out" RC_CHECK_ONLY=1 RC_WORKFLOW='../x' \
  bash "$S/release-candidate.sh" "$F/rc" > "$F/log" 2>&1
[ $? = 2 ] && grep -q "odd RC_WORKFLOW" "$F/log" && ok "release-candidate check: an odd RC_WORKFLOW is refused" || bad "release-candidate check: odd RC_WORKFLOW" "$F/log"

# ------------------------------------------------------------------ rc-manifest.py inventory
INV="$W/inv"; mkdir -p "$INV"
printf '{"files": [{"name": "a.deb", "size": 3, "sha256": "aa"}, {"name": "b.dmg", "size": 4, "sha256": "bb"}]}' > "$INV/unix.json"
printf '{"files": [{"name": "c.exe", "size": 5, "sha256": "cc"}]}' > "$INV/win.json"
asset() { printf '{"id": %s, "name": "%s", "size": %s, "digest": "sha256:%s"}' "$1" "$2" "$3" "$4"; }
inv() { "$PY" "$S/rc-manifest.py" inventory "$INV/rel.json" "$INV/unix.json" "$INV/win.json" --unexpected-out "$INV/extra" > "$INV/log" 2>&1; }
echo "[$(asset 1 a.deb 3 aa), $(asset 2 b.dmg 4 bb), $(asset 3 c.exe 5 cc)]" > "$INV/rel.json"
inv && ok "inventory: exactly the expected files" || bad "inventory: exactly the expected files" "$INV/log"
echo "[$(asset 1 a.deb 3 aa), $(asset 2 b.dmg 4 bb), $(asset 3 c.exe 5 cc), $(asset 9 old.AppImage 7 ff)]" > "$INV/rel.json"
inv && bad "inventory: a stale asset fails" "$INV/log" || { [ "$(cat "$INV/extra")" = 9 ] && ok "inventory: a stale asset fails and is named for removal" || bad "inventory: a stale asset fails and is named for removal" "$INV/log"; }
echo "[$(asset 1 a.deb 3 aa), $(asset 2 b.dmg 4 bb)]" > "$INV/rel.json"
inv && bad "inventory: a missing Windows file fails" || ok "inventory: a missing Windows file fails"
echo "[$(asset 1 a.deb 3 aa), $(asset 2 b.dmg 4 xx), $(asset 3 c.exe 5 cc)]" > "$INV/rel.json"
inv && bad "inventory: an old file of the same name (other digest) fails" || ok "inventory: an old file of the same name (other digest) fails"

# ------------------------------------------------------------------ release-draft.sh
rd() { env GH_REPO=$R GH_TOKEN=x RELEASE_POLL=0 bash "$S/release-draft.sh" "$@" 2> "$F/log"; }
st() { echo "$1" > "$F/releases.state.json"; }
mut() { grep -cE '^api (-X|--method) (POST|DELETE|PATCH)|uploads' "$F/calls" || true; }
fixtures; id=$(rd create v1.2.3) && [ "$(jq 'length' "$F/releases.state.json")" = 1 ] && [ "$(jq '.[0].draft' "$F/releases.state.json")" = true ] \
  && [ "$id" = "$(jq '.[0].id' "$F/releases.state.json")" ] && ok "release-draft: create makes one draft, prints its id" || bad "release-draft: create makes one draft, prints its id" "$F/log"
id2=$(rd create v1.2.3) && [ "$id2" = "$id" ] && [ "$(jq 'length' "$F/releases.state.json")" = 1 ] \
  && ok "release-draft: a second create finds it" || bad "release-draft: a second create finds it" "$F/log"
fixtures; echo 3 > "$F/post_lag"; id=$(rd create v1.2.3) && [ "$id" = "$(jq .id "$F/appear")" ] && [ "$(grep -c 'POST' "$F/calls")" = 1 ] \
  && ok "release-draft: create takes the POST's id when the list does not show the draft yet, and creates once" || bad "release-draft: create takes the POST id" "$F/log"
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": true, "body": "x", "assets": []}, {"id": 60, "tag_name": "v1.2.3", "draft": true, "body": "y", "assets": []}]'
rd create v1.2.3 > /dev/null && bad "release-draft: two drafts of one tag fail" || { [ "$(mut)" = 0 ] && [ "$(jq length "$F/releases.state.json")" = 2 ] \
  && ok "release-draft: two drafts of one tag fail, and nothing is deleted or created" || bad "release-draft: two drafts fail without mutation" "$F/calls"; }
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": false, "body": "", "assets": [{"id": 1}]}]'
rd create v1.2.3 > /dev/null && bad "release-draft: a published release is refused" || ok "release-draft: a published release is refused (a tag run never writes to it)"
RELEASE_ALLOW_PUBLISHED=1 rd find v1.2.3 > /dev/null && bad "R3: release-draft: no switch reopens a published release" \
  || { [ "$(mut)" = 0 ] && ok "R3: release-draft: no switch reopens a published release (the repair is gone)" || bad "R3: release-draft: mutated" "$F/calls"; }
fixtures; st '[{"id": 50, "tag_name": "ci-promotion-test-x", "draft": false, "body": "", "assets": []}]'
RELEASE_DRAFT_ONLY=1 RELEASE_ALLOW_PUBLISHED=1 rd create ci-promotion-test-x > /dev/null && bad "release-draft: draft-only refuses a published target" \
  || { [ "$(mut)" = 0 ] && ok "release-draft: draft-only refuses a published target before any mutation" || bad "release-draft: draft-only mutated" "$F/calls"; }
fixtures; RELEASE_DRAFT_ONLY=1 rd create ci-promotion-test-x > /dev/null && bad "release-draft: draft-only does not create" \
  || { [ "$(mut)" = 0 ] && ok "release-draft: draft-only with no draft fails without creating one" || bad "release-draft: draft-only created" "$F/calls"; }
fixtures; echo '{"id": 70, "tag_name": "v1.2.3", "draft": true, "body": "", "assets": []}' > "$F/appear"; echo 3 > "$F/appear.after"
id=$(RELEASE_WAIT=30 rd find v1.2.3) && [ "$id" = 70 ] && [ "$(mut)" = 0 ] \
  && ok "release-draft: find waits for the creator's draft and never creates one" || bad "release-draft: find waits" "$F/log"
fixtures; RELEASE_WAIT=0 rd find v1.2.3 > /dev/null && bad "release-draft: find without a draft fails" || { [ "$(mut)" = 0 ] && ok "release-draft: find without a draft fails, creating nothing" || bad "release-draft: find created" "$F/calls"; }
fixtures; st '[{"id": 50, "tag_name": "v1.2.3\" or true", "draft": true, "body": "", "assets": []}, {"id": 51, "tag_name": "v9", "draft": false, "body": "", "assets": []}]'
id=$(rd find 'v1.2.3" or true') && [ "$id" = 50 ] && ok "release-draft: a tag with a quote is compared as data, not jq code" || bad "release-draft: tag quoting" "$F/log"

# The API lists a draft's tag_name as untagged-<hash> (v1.21.0): the draft is found by its name.
fixtures; st '[{"id": 50, "tag_name": "untagged-8efcd5ead5d622c38a0a", "name": "v1.2.3", "draft": true, "body": "", "assets": []}]'
id=$(rd create v1.2.3) && [ "$id" = 50 ] && [ "$(mut)" = 0 ] && ok "release-draft: create reuses a draft named <tag> whose tag_name reads untagged-..., creating nothing" || bad "release-draft: untagged draft (create)" "$F/log"
id=$(rd find v1.2.3) && [ "$id" = 50 ] && ok "release-draft: find (windows.yml) matches the same untagged draft" || bad "release-draft: untagged draft (find)" "$F/log"
# A re-run of ci.yml's tag run alone: attempt 1 creates the draft, the API then lists its tag_name as untagged-...;
# attempt 2 must reuse it (not make a second), so windows.yml's receipt, naming that id, is the one ci.yml waits for.
fixtures; id1=$(rd create v1.2.3) && jq 'map(.tag_name = "untagged-0123456789abcdef0123")' "$F/releases.state.json" > "$F/s" && mv "$F/s" "$F/releases.state.json"
id2=$(rd create v1.2.3) && idw=$(rd find v1.2.3) && [ "$id1" = "$id2" ] && [ "$idw" = "$id1" ] && [ "$(jq length "$F/releases.state.json")" = 1 ] \
  && [ "$(grep -c 'POST' "$F/calls")" = 1 ] && ok "release-draft: a re-run of ci.yml alone reuses its draft (one POST); windows.yml finds the same id" \
  || bad "release-draft: re-run of ci.yml alone" "$F/log"
# The receipt check (wait-release-gates.sh) of the re-run, with its draft id, accepts windows.yml's receipt for the
# first draft id: the same release (defined below with the other wait-release-gates cases).
RERUN_IDS="$id1 $id2"
# Never a second draft: two drafts named <tag> (one untagged), or a published release plus a draft of that name, stop the run.
fixtures; st '[{"id": 50, "tag_name": "untagged-aaa", "name": "v1.2.3", "draft": true, "body": "", "assets": []}, {"id": 60, "tag_name": "v1.2.3", "name": "v1.2.3", "draft": true, "body": "", "assets": []}]'
rd create v1.2.3 > /dev/null && bad "release-draft: two drafts named <tag> fail" || { [ "$(mut)" = 0 ] && grep -q "has 2 releases" "$F/log" \
  && ok "release-draft: two drafts named <tag> (one untagged) fail with a clear message, nothing created or deleted" || bad "release-draft: two named drafts" "$F/log"; }
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "name": "v1.2.3", "draft": false, "body": "", "assets": []}, {"id": 60, "tag_name": "untagged-bbb", "name": "v1.2.3", "draft": true, "body": "", "assets": []}]'
rd create v1.2.3 > /dev/null && bad "release-draft: a published release plus a draft of its name fail" || { [ "$(mut)" = 0 ] \
  && ok "release-draft: a published release plus a draft of its name fail, nothing created" || bad "release-draft: published plus draft" "$F/log"; }
# A draft of another tag named like this one is not taken by its name (only an untagged-... draft is).
fixtures; st '[{"id": 50, "tag_name": "v1.2.2", "name": "v1.2.3", "draft": true, "body": "", "assets": []}]'
id=$(rd create v1.2.3) && [ "$id" != 50 ] && [ "$(grep -c 'POST' "$F/calls")" = 1 ] && ok "release-draft: a draft of another tag named <tag> is not taken" || bad "release-draft: other tag's draft by name" "$F/log"
# A published release's name is not a match on its own: only drafts are matched by name.
fixtures; st '[{"id": 50, "tag_name": "v1.2.2", "name": "v1.2.3", "draft": false, "body": "", "assets": []}]'
id=$(rd create v1.2.3) && [ "$id" != 50 ] && [ "$(grep -c 'POST' "$F/calls")" = 1 ] && ok "release-draft: a published release of another tag named <tag> is not taken" || bad "release-draft: published name" "$F/log"

# ------------------------------------------------------------------ release-upload.sh
ru() { env GH_REPO=$R GH_TOKEN=x RELEASE_UPLOAD_SLEEP=0 bash "$S/release-upload.sh" "$@" 2> "$F/log"; }
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": true, "body": "", "assets": [{"id": 7, "name": "f.deb", "size": 3, "digest": "sha256:old"}]}]'
echo new-bytes > "$F/f.deb"
ru 50 "$F/f.deb" > "$F/up" && [ "$(jq '.[0].assets | length' "$F/releases.state.json")" = 1 ] \
  && [ "$(jq -r '.[0].assets[0].digest' "$F/releases.state.json")" = "sha256:$(cut -d' ' -f1 "$F/up")" ] \
  && ok "release-upload: replaces the old asset of the same name, by release id" || bad "release-upload: replace" "$F/log"
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": true, "body": "", "assets": [{"id": 3, "name": "stale.AppImage", "size": 1, "digest": "sha256:00"}]}]'
touch "$F/split"; echo page-two > "$F/h.deb"
ru 50 "$F/h.deb" > /dev/null && [ "$(grep -c uploads "$F/calls")" = 1 ] \
  && ok "R4-5: release-upload: an asset listed on page two verifies at the first attempt" || bad "R4-5: release-upload across pages" "$F/log"
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": true, "body": "", "assets": []}]'; touch "$F/corrupt"; echo x > "$F/g.deb"
ru 50 "$F/g.deb" > /dev/null && bad "release-upload: a wrong digest after upload fails" \
  || { [ "$(grep -c uploads "$F/calls")" = 3 ] && ok "release-upload: a wrong digest is retried 3 times, then fails" || bad "release-upload: retries" "$F/calls"; }

fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": false, "body": "", "assets": [{"id": 7, "name": "f.deb", "size": 3, "digest": "sha256:old"}]}]'
echo new-bytes > "$F/f.deb"
ru 50 "$F/f.deb" > /dev/null && bad "R3: release-upload: a published release is refused" \
  || { [ "$(mut)" = 0 ] && [ "$(jq -r '.[0].assets[0].digest' "$F/releases.state.json")" = sha256:old ] \
       && ok "R3: release-upload: a published release is refused before any delete or upload" || bad "R3: release-upload: mutated a published release" "$F/calls"; }
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": true, "body": "", "assets": []}]'
env GH_REPO=$R bash "$S/release-draft.sh" is-draft 50 2> /dev/null && ok "R3: release-draft is-draft: a draft" || bad "R3: is-draft on a draft"
st '[{"id": 50, "tag_name": "v1.2.3", "draft": false, "body": "", "assets": []}]'
env GH_REPO=$R bash "$S/release-draft.sh" is-draft 50 2> /dev/null && bad "R3: is-draft on a published release" || ok "R3: release-draft is-draft: a published release is not"

# ------------------------------------------------------------------ fetch-artifact.sh
fa() { env GH_REPO=$R GH_TOKEN=x FETCH_SLEEP=0 bash "$S/fetch-artifact.sh" "$@" > "$F/log" 2>&1; }
fixtures; mkdir -p "$F/artifacts/801/A1"; echo x > "$F/artifacts/801/A1/x.txt"; arts 801 A1 B
fa 801 A1 "$F/d" 1 30 && [ "$(cat "$F/d/x.txt")" = x ] && grep -q 'zip sha256:[0-9a-f]\{64\}$' "$F/log" \
  && ok "S10: fetch-artifact: by id, checked against the artifact's digest, unpacked" || bad "S10: fetch-artifact by id" "$F/log"
fixtures; mkdir -p "$F/artifacts/801/A1"; echo resumed > "$F/artifacts/801/A1/x.txt"; arts 801 A1
echo 11 > "$F/curl.short"
fa 801 A1 "$F/d" 20 30 && [ "$(cat "$F/d/x.txt")" = resumed ] \
  && [ "$(sed -n '1p' "$F/curl-offsets")" = 0 ] && [ "$(sed -n '2p' "$F/curl-offsets")" = 11 ] \
  && [ "$(sed -n '3p' "$F/curl-offsets")" = 22 ] && [ "$(wc -l < "$F/curl-offsets")" -gt 3 ] \
  && ok "S10: fetch-artifact: short transfers resume the partial zip at its next byte" || bad "S10: fetch-artifact resumes" "$F/log"
rm -f "$F/curl.short"
fixtures; mkdir -p "$F/artifacts/801/A1"; echo complete > "$F/artifacts/801/A1/x.txt"; arts 801 A1
: > "$F/curl.finish-with-error"
fa 801 A1 "$F/d" 3 30 && [ "$(cat "$F/d/x.txt")" = complete ] \
  && [ "$(wc -l < "$F/curl-offsets")" -eq 1 ] \
  && ok "S10: fetch-artifact: a complete cached zip is checked without another range request" || bad "S10: fetch-artifact cached zip" "$F/log"
rm -f "$F/curl.finish-with-error"
# Review finding 16: the listing's digest (sha256 of the zip) is kept and checked before anything is unpacked.
echo "{\"artifacts\": [{\"id\": 8011, \"name\": \"A1\", \"expired\": false, \"digest\": \"sha256:$(printf '%064d' 0)\"}]}" \
  > "$F/repos_o_r_actions_runs_801_artifacts_per_page_100.json"
: > "$F/calls"
fa 801 A1 "$F/d" 2 30 && bad "S10: fetch-artifact: a zip that differs from the digest is refused" "$F/log" \
  || { [ ! -e "$F/d" ] && [ "$(grep -c 'artifacts/8011/zip' "$F/calls")" = 2 ] && grep -q "the zip has sha256:[0-9a-f]\{64\}, the artifact's digest is sha256:0\{64\}" "$F/log" \
       && ok "S10: fetch-artifact: a zip that differs from the artifact's digest is refused at each attempt, nothing unpacked" || bad "S10: fetch-artifact: digest mismatch" "$F/log"; }
echo '{"artifacts": [{"id": 8011, "name": "A1", "expired": false, "digest": null}]}' > "$F/repos_o_r_actions_runs_801_artifacts_per_page_100.json"
: > "$F/calls"
fa 801 A1 "$F/d" 2 30 && bad "S10: fetch-artifact: an artifact without a digest is refused" "$F/log" \
  || { ! grep -q 'artifacts/8011/zip' "$F/calls" && grep -q 'has no sha256 digest (null)' "$F/log" \
       && ok "S10: fetch-artifact: an artifact without a digest fails at once (nothing downloaded)" || bad "S10: fetch-artifact: no digest" "$F/log"; }
arts 801 A1 A1
fa 801 A1 "$F/d" 1 30 && bad "S10: fetch-artifact: two artifacts of one name fail" || ok "S10: fetch-artifact: two artifacts of one name fail (none is picked)"
arts 801 -A1
fa 801 A1 "$F/d" 1 30 && bad "S10: fetch-artifact: an expired artifact is not fetched" || ok "S10: fetch-artifact: an expired artifact is not fetched"

# ------------------------------------------------------------------ wait-release-gates.sh
wg() { local rel=$1; shift
  env GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA GH_TOKEN=x GATES_POLL=0 FETCH_SLEEP=0 PAIR="${PAIR-p1}" bash "$S/wait-release-gates.sh" windows.yml "$rel" 42 "$@" > "$F/log" 2>&1; }
gates() {  # run-id release [attempt-in-receipt] [release-id] [latest attempt] [event] [pair]
  local ev=${6:-push}; case $2 in ci-*) ev=${6:-workflow_dispatch};; esac
  mkdir -p "$F/artifacts/$1/release-gates-$2"
  echo "{\"release\": \"$2\", \"release_id\": ${4:-42}, \"commit\": \"$SHA\", \"run\": $1, \"run_attempt\": ${3:-1}, \"event\": \"$ev\", \"ref\": \"refs/tags/$2\", \"pair\": \"${7:-p1}\", \"files\": [{\"name\": \"c.exe\", \"size\": 5, \"sha256\": \"cc\"}]}" > "$F/artifacts/$1/release-gates-$2/gates.json"
  arts "$1" "release-gates-$2"
  jobs release-complete x success > "$F/repos_o_r_actions_runs_$1_attempts_${5:-1}_jobs_per_page_100.json"
}
wruns() {  # the list, and each run as read by id (rrun overrides)
  echo "{\"workflow_runs\": [$1]}" > "$F/repos_o_r_actions_workflows_windows.yml_runs_head_sha_${SHA}_per_page_100.json"
  jq -c '.workflow_runs[]' "$F/repos_o_r_actions_workflows_windows.yml_runs_head_sha_${SHA}_per_page_100.json" \
    | while read -r j; do echo "$j" > "$F/repos_o_r_actions_runs_$(jq .id <<< "$j").json"; done
}
wrun() {  # id attempt event status conclusion branch
  printf '{"id": %s, "run_attempt": %s, "event": "%s", "status": "%s", "conclusion": %s, "head_branch": "%s"}' "$@"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3
wg v1.2.3 "$F/g" 5 && grep -q c.exe "$F/g/gates.json" && ok "wait-release-gates: Windows passed its gates for this release" || bad "wait-release-gates: passed" "$F/log"
fixtures; wruns "$(wrun 950 1 push completed '"failure"' v1.2.3)"; arts 950 x
wg v1.2.3 "$F/g" 60 && bad "wait-release-gates: a failed Windows run fails at once" || { grep -q 'without passing' "$F/log" && ok "wait-release-gates: a failed Windows tag run fails at once" || bad "wait-release-gates: fail fast" "$F/log"; }
fixtures; wruns "$(wrun 950 1 workflow_dispatch in_progress null b)"; arts 950 x
wg ci-promotion-test-x "$F/g" 2 && bad "wait-release-gates: no gates in time fails" || ok "wait-release-gates: no gates within the wait fails (the release stays a draft)"
fixtures; wruns "$(wrun 950 1 workflow_dispatch completed '"success"' b)"; gates 950 ci-promotion-test-y
wg ci-promotion-test-x "$F/g" 2 && bad "wait-release-gates: another release's gates do not count" || ok "wait-release-gates: another release's gates do not count"
fixtures; wruns "$(wrun 950 1 workflow_dispatch completed '"success"' v1.2.3)"; gates 950 v1.2.3 1 42 1 workflow_dispatch
wg v1.2.3 "$F/g" 2 && bad "R4: wait-release-gates: a dispatch's receipt does not count for a tag" || ok "R4: wait-release-gates: for a tag only the push run counts (a dispatch's receipt does not)"
fixtures; wruns "$(wrun 950 2 push in_progress null v1.2.3)"; gates 950 v1.2.3 1 42 2
wg v1.2.3 "$F/g" 2 && bad "R4: wait-release-gates: an earlier attempt's receipt does not count" || ok "R4: wait-release-gates: a receipt of an earlier attempt does not count for the latest one"
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3 1 41
wg v1.2.3 "$F/g" 2 && bad "R4: wait-release-gates: another release id is refused" || ok "R4: wait-release-gates: a receipt for another release id (another draft of the tag) is refused"
fixtures; wruns "$(wrun 951 1 push in_progress null v1.2.3), $(wrun 950 1 push completed '"failure"' v1.2.3)"; gates 951 v1.2.3
wg v1.2.3 "$F/g" 5 && ok "R4: wait-release-gates: an older failed push run does not stop the newer one's receipt" || bad "R4: older failed run short-circuited" "$F/log"
fixtures; wruns "$(wrun 951 1 push in_progress null v1.2.3), $(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3; arts 951 x
wg v1.2.3 "$F/g" 2 && bad "R4: wait-release-gates: an older push run's receipt does not count" || ok "R4: wait-release-gates: only the newest push run of the tag counts (an older one's receipt does not)"
# A1: a completed GREEN newest push run that cannot give this release's receipt fails at once (v1.21.0 waited 349
# minutes for a receipt naming the tag's other draft), naming the run, the attempt and both release ids.
fixtures; wruns "$(wrun 950 2 push completed '"success"' v1.2.3)"; gates 950 v1.2.3 2 41 2
s0=$(date +%s); wg v1.2.3 "$F/g" 600 && bad "A1: wait-release-gates: a green run's receipt for another draft passed" \
  || { [ $(( $(date +%s) - s0 )) -lt 30 ] && grep -q 'run 950 of v1.2.3 (attempt 2) completed green without a receipt for release id 42' "$F/log" && grep -q '"release_id":41' "$F/log" \
       && ok "A1: wait-release-gates: a completed green run whose receipt names another draft fails at once, naming run, attempt and both ids" || bad "A1: mismatched green receipt" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; jobs release-complete x skipped > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"
s0=$(date +%s); wg v1.2.3 "$F/g" 600 && bad "A1: wait-release-gates: a green run without release-complete passed" \
  || { [ $(( $(date +%s) - s0 )) -lt 30 ] && grep -q 'completed green without a receipt for release id 42 at c1: release-complete of windows.yml run 950 attempt 1 ended skipped' "$F/log" \
       && ok "A1: wait-release-gates: a completed green run whose release-complete did not pass fails at once" || bad "A1: green run, no release-complete" "$F/log"; }
# A1: a GitHub API error is "not known": asked again, then a failure naming it after GATES_UNKNOWN_MAX polls (not the
# deadline); one that clears does not count.
fixtures; touch "$F/repos_o_r_actions_workflows_windows.yml_runs_head_sha_${SHA}_per_page_100.fail"
s0=$(date +%s); wg v1.2.3 "$F/g" 600 && bad "A1: wait-release-gates: an unreadable run list passed" \
  || { [ $(( $(date +%s) - s0 )) -lt 30 ] && [ "$(grep -c 'not known this time' "$F/log")" = 5 ] && grep -q 'could not be read 5 times in a row: the windows.yml runs of c1 could not be listed: gh: Server Error (HTTP 500)' "$F/log" \
       && ok "A1: wait-release-gates: an API error is asked again, then fails naming it (not at the deadline)" || bad "A1: API unknown" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3; echo 4 > "$F/repos_o_r_actions_workflows_windows.yml_runs_head_sha_${SHA}_per_page_100.failn"
wg v1.2.3 "$F/g" 600 && grep -q 'not known this time (4 of 5' "$F/log" && ok "A1: wait-release-gates: an API error that clears within the polls passes" || bad "A1: API unknown that clears" "$F/log"
fixtures; wruns "$(wrun 950 1 push in_progress null v1.2.3)"; arts 950 x; echo '{"jobs": []}' > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"
echo 11110111100 > "$F/repos_o_r_actions_workflows_windows.yml_runs_head_sha_${SHA}_per_page_100.failseq"
GATES_UNKNOWN_MAX=5 wg v1.2.3 "$F/g" 3 && bad "A1: counter reset: passed" \
  || { ! grep -q 'could not be read 5 times' "$F/log" && grep -q 'within 3 s' "$F/log" \
       && ok "A1: wait-release-gates: a readable poll resets the count (4 errors, a pending poll, 4 errors: still waiting)" || bad "A1: counter reset" "$F/log"; }
# Review (codex, kimi): the list says attempt 1 completed green, but a re-run has started attempt 2 (the run read by
# id): no verdict from the stale attempt, the wait goes on.
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3 1 41
echo '{"id": 950, "run_attempt": 2, "status": "queued", "conclusion": null}' > "$F/repos_o_r_actions_runs_950.json"
wg v1.2.3 "$F/g" 2 && bad "A1: re-run race passed" || { ! grep -q 'completed green without' "$F/log" && grep -q 'within 2 s' "$F/log" \
  && ok "A1: wait-release-gates: a re-run started since the list keeps the wait going (no verdict from the old attempt)" || bad "A1: re-run race" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"failure"' v1.2.3)"; arts 950 x; echo '{"jobs": []}' > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"
echo '{"id": 950, "run_attempt": 2, "status": "in_progress", "conclusion": null}' > "$F/repos_o_r_actions_runs_950.json"
wg v1.2.3 "$F/g" 2 && bad "A1: re-run of a red run passed" || { ! grep -q 'without passing' "$F/log" && grep -q 'within 2 s' "$F/log" && ! grep -q 'not known' "$F/log" \
  && ok "A1: wait-release-gates: a red run being re-run is waited for (the re-run may pass)" || bad "A1: re-run of red run" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3; touch "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.empty"
wg v1.2.3 "$F/g" 600 && bad "A1: empty jobs body passed" || { ! grep -q 'completed green without' "$F/log" && grep -q 'could not be read 5 times' "$F/log" \
  && ok "A1: wait-release-gates: an empty 200 body for the jobs is 'not known', never 'release-complete did not pass'" || bad "A1: empty jobs body" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; echo '{"jobs": [{"name": "release-complete", "conclusion": null}]}' > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"; arts 950 x
wg v1.2.3 "$F/g" 2 && bad "A1: release-complete null passed" || { ! grep -q 'completed green without' "$F/log" && grep -q 'within 2 s' "$F/log" \
  && ok "A1: wait-release-gates: a release-complete without a conclusion yet is waited for" || bad "A1: release-complete pending" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; jobs release-complete x success > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"; arts 950 other
s0=$(date +%s); wg v1.2.3 "$F/g" 600 && bad "A1: green run without receipt passed" || { [ $(( $(date +%s) - s0 )) -lt 30 ] && grep -q 'has no receipt release-gates-v1.2.3; asking once more' "$F/log" \
  && grep -q 'completed green without a receipt for release id 42 at c1: windows.yml run 950 has no receipt' "$F/log" \
  && ok "A1: wait-release-gates: a completed green run without a receipt artifact fails on the second poll (a listing may lag), not at the deadline" || bad "A1: green run without receipt" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; jobs release-complete x success > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"; arts 950 other
gates 950 v1.2.3; mv "$F/repos_o_r_actions_runs_950_artifacts_per_page_100.json" "$F/repos_o_r_actions_runs_950_artifacts_per_page_100.then.json"
echo '{"artifacts": [{"id": 9599, "name": "other", "expired": false}]}' > "$F/repos_o_r_actions_runs_950_artifacts_per_page_100.json"
wg v1.2.3 "$F/g" 600 && grep -q 'asking once more' "$F/log" && ok "A1: wait-release-gates: a receipt missing from one listing and there on the next passes" || bad "A1: lagging listing" "$F/log"
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; echo '{"jobs": [{"name": "other", "conclusion": "success"}]}' > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"; arts 950 x
s0=$(date +%s); wg v1.2.3 "$F/g" 600 && bad "A1: no release-complete passed" || { [ $(( $(date +%s) - s0 )) -lt 30 ] && grep -q 'has no release-complete job' "$F/log" && grep -q 'completed green without' "$F/log" \
  && ok "A1: wait-release-gates: a completed green run without a release-complete job fails on the second poll" || bad "A1: absent release-complete" "$F/log"; }
# A receipt of attempt 1 while the run is at attempt 2 (re-run since the list): not taken (the publish's recheck would
# refuse it); the new attempt's is awaited.
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3
echo '{"id": 950, "run_attempt": 2, "status": "queued", "conclusion": null}' > "$F/repos_o_r_actions_runs_950.json"
wg v1.2.3 "$F/g" 2 && bad "A1: superseded receipt taken" || { grep -q 'at attempt 2 now: waiting for that one' "$F/log" && grep -q 'within 2 s' "$F/log" \
  && ok "A1: wait-release-gates: a receipt of a superseded attempt is not taken" || bad "A1: superseded receipt" "$F/log"; }
fixtures; touch "$F/repos_o_r_actions_workflows_windows.yml_runs_head_sha_${SHA}_per_page_100.empty"
wg v1.2.3 "$F/g" 600 && bad "A1: empty list body passed" || { grep -q 'could not be read 5 times' "$F/log" && ok "A1: wait-release-gates: an empty 200 body for the run list is 'not known'" || bad "A1: empty list" "$F/log"; }
# Draft mode (review, codex): an earlier dispatch of the commit for another draft has no receipt of this name; it is
# not "not known" on every poll (which ended the wait after five polls while this pair was still building).
fixtures; wruns "$(wrun 960 1 workflow_dispatch in_progress null b), $(wrun 950 1 workflow_dispatch completed '"success"' b)"
jobs release-complete x success > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"; arts 950 release-gates-ci-promotion-test-a; arts 960 x; echo '{"jobs": []}' > "$F/repos_o_r_actions_runs_960_attempts_1_jobs_per_page_100.json"
wg ci-promotion-test-x "$F/g" 3 && bad "A1: draft mode passed" || { ! grep -q 'could not be read 5 times' "$F/log" && grep -q 'within 3 s' "$F/log" \
  && ok "A1: wait-release-gates: another draft's earlier dispatch does not count as 'not known' (the pair keeps waiting)" || bad "A1: draft other pair" "$F/log"; }
fixtures; wruns "$(wrun 960 1 workflow_dispatch in_progress null b), $(wrun 950 1 workflow_dispatch completed '"success"' b)"
touch "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.fail"; arts 960 x; echo '{"jobs": []}' > "$F/repos_o_r_actions_runs_960_attempts_1_jobs_per_page_100.json"
wg ci-promotion-test-x "$F/g" 3 && bad "A1: draft other pair unreadable passed" || { ! grep -q 'could not be read 5 times' "$F/log" && grep -q 'still running: waiting for it' "$F/log" && grep -q 'within 3 s' "$F/log" \
  && ok "A1: wait-release-gates: another dispatch that cannot be read does not cut off a pair still running (the deadline does)" || bad "A1: draft other pair unreadable" "$F/log"; }
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3; touch "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.fail"
wg v1.2.3 "$F/g" 600 && bad "A1: wait-release-gates: unreadable jobs passed" \
  || { grep -q 'the jobs of windows.yml run 950 attempt 1 could not be read' "$F/log" && ! grep -q 'completed green without' "$F/log" \
       && ok "A1: wait-release-gates: a green run whose jobs cannot be read is 'not known' (asked again), never a mismatch" || bad "A1: jobs unknown" "$F/log"; }
# The re-run of ci.yml alone (release-draft cases above): its draft id, the one create returned on the re-run, takes
# windows.yml's receipt naming the id create returned the first time.
read -r rid1 rid2 <<< "$RERUN_IDS"
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3 1 "$rid1"
env GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA GH_TOKEN=x GATES_POLL=0 FETCH_SLEEP=0 bash "$S/wait-release-gates.sh" windows.yml v1.2.3 "$rid2" "$F/g" 5 > "$F/log" 2>&1 \
  && ok "wait-release-gates: a re-run of ci.yml alone accepts windows.yml's receipt (one draft id across the re-run)" || bad "wait-release-gates: receipt after a re-run" "$F/log"
# Round 4, item 3: dispatch pairs.
fixtures; wruns "$(wrun 960 1 workflow_dispatch in_progress null b), $(wrun 950 1 workflow_dispatch completed '"success"' b)"; gates 950 ci-promotion-test-x 1 42 1 workflow_dispatch p0
wg ci-promotion-test-x "$F/g" 2 && bad "R4-3: the receipt of another dispatch pair does not count" \
  || ok "R4-3: wait-release-gates: the receipt of another dispatch pair (the previous promotion) does not count"
fixtures; wruns "$(wrun 960 1 workflow_dispatch completed '"success"' b), $(wrun 950 1 workflow_dispatch completed '"success"' b)"
gates 950 ci-promotion-test-x 1 42 1 workflow_dispatch p0; gates 960 ci-promotion-test-x 1 42 1 workflow_dispatch p1
wg ci-promotion-test-x "$F/g" 5 && grep -q '"run": 960' "$F/g/gates.json" && ok "R4-3: wait-release-gates: the run of this pair is taken" || bad "R4-3: pair run not taken" "$F/log"
fixtures; PAIR="" wg ci-promotion-test-x "$F/g" 2; [ $? = 2 ] && ok "R4-3: wait-release-gates: a draft without a pair id is refused" || bad "R4-3: no pair accepted" "$F/log"
fixtures; wruns "$(wrun 950 1 push completed '"success"' v1.2.3)"; gates 950 v1.2.3
sed -i.bak 's#refs/tags/v1.2.3#refs/heads/main#' "$F/artifacts/950/release-gates-v1.2.3/gates.json"
wg v1.2.3 "$F/g" 2 && bad "R4-3: a tag receipt with another ref is refused" || ok "R4-3: wait-release-gates: a tag receipt naming another ref is refused"
# Round 4, item 4: recheck before the publish.
rcx() { env GITHUB_REPOSITORY=$R GH_TOKEN=x bash "$S/wait-release-gates.sh" recheck windows.yml 950 1 > "$F/log" 2>&1; }
rrun() { echo "{\"run_attempt\": $1, \"status\": \"$2\", \"conclusion\": $3}" > "$F/repos_o_r_actions_runs_950.json"; }
fixtures; rrun 1 completed '"success"'; jobs release-complete x success > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"
rcx && ok "R4-4: recheck: the gated attempt still stands" || bad "R4-4: recheck stands" "$F/log"
rrun 2 in_progress null; rcx && bad "R4-4: recheck: a re-run attempt" || ok "R4-4: recheck: a newer attempt (a re-run) stops the publish"
rrun 1 completed '"failure"'; rcx && bad "R4-4: recheck: failed run" || ok "R4-4: recheck: the gated run failing after its receipt stops the publish"

rcg() { env GITHUB_REPOSITORY=$R GH_TOKEN=x bash "$S/wait-release-gates.sh" recheck gui-matrix.yml 950 1 "gui release gate" > "$F/log" 2>&1; }
fixtures; rrun 1 completed '"success"'; jobs "gui release gate" x success > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"
rcg && ok "GUI gate: recheck names its job (gui release gate)" || bad "GUI gate: recheck with a job name" "$F/log"
jobs release-complete x success > "$F/repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100.json"
rcg && bad "GUI gate: recheck accepted another job" || ok "GUI gate: recheck does not take another job's success"

# ------------------------------------------------------------------ wait-release-gates.sh gui (the GUI release gate)
gg() { local o="$F/gout"; : > "$o"
  env GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA GITHUB_OUTPUT="$o" GH_TOKEN=x GATES_POLL=0 FETCH_SLEEP=0 \
    bash "$S/wait-release-gates.sh" gui v1.2.3 "$F/gg" "${1:-2}" > "$F/log" 2>&1; }
gcommit() { echo "{\"tree\": {\"sha\": \"$2\"}}" > "$F/repos_o_r_git_commits_$1.json"; }
# The tag's commit c1 has tree 1111...; c2 is another commit with the same tree, c3 one with another.
T1=1111111111111111111111111111111111111111; T2=2222222222222222222222222222222222222222
gfix() { fixtures; gcommit "$SHA" $T1; gcommit c2 $T1; gcommit c3 $T2; }
gruns() { echo "{\"workflow_runs\": [$1]}" > "$F/repos_o_r_actions_workflows_gui-matrix.yml_runs_event_workflow_dispatch_per_page_100.json"; }
grun() {  # id attempt status conclusion head
  printf '{"id": %s, "run_attempt": %s, "status": "%s", "conclusion": %s, "head_sha": "%s"}' "$@"; }
ggate() {  # run attempt head conclusion [tree] [cli] [receipt attempt]
  jobs "gui release gate" x "$4" > "$F/repos_o_r_actions_runs_$1_attempts_$2_jobs_per_page_100.json"
  mkdir -p "$F/artifacts/$1/gui-release-gate"
  echo "{\"tree\": \"${5:-$T1}\", \"commit\": \"$3\", \"cli_sha\": \"${6:-$3}\", \"run\": $1, \"run_attempt\": ${7:-$2}}" > "$F/artifacts/$1/gui-release-gate/gates.json"
  arts "$1" gui-release-gate
}
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; ggate 970 1 "$SHA" success
gg && grep -qx run=970 "$F/gout" && grep -qx attempt=1 "$F/gout" && ok "GUI gate: the candidate's matrix passed on the tag's tree" || bad "GUI gate: passed" "$F/log"
gfix; gruns "$(grun 970 1 completed '"success"' c2)"; ggate 970 1 c2 success
gg && ok "GUI gate: another commit with the tag's tree counts (the release branch head)" || bad "GUI gate: same tree, other commit" "$F/log"
gfix; gruns "$(grun 970 1 completed '"success"' c3)"; ggate 970 1 c3 success $T2
gg 60 && bad "GUI gate: a run of another tree counted" || { grep -q "none is running" "$F/log" && ok "GUI gate: a run of another tree does not count, and nothing to wait for fails at once" || bad "GUI gate: other tree" "$F/log"; }
gfix; gruns "$(grun 970 1 completed '"failure"' "$SHA")"; ggate 970 1 "$SHA" failure
gg 60 && bad "GUI gate: a failed matrix counted" || ok "GUI gate: a failed matrix (gate job failed) does not publish"
gfix; gruns "$(grun 970 1 in_progress null "$SHA")"; jobs plan x success > "$F/repos_o_r_actions_runs_970_attempts_1_jobs_per_page_100.json"
gg 2 && bad "GUI gate: a running matrix counted" || { grep -q "passed within" "$F/log" && ok "GUI gate: a matrix still running is waited for, then the wait fails" || bad "GUI gate: running" "$F/log"; }
gfix; gruns "$(grun 971 1 completed '"failure"' "$SHA"), $(grun 970 1 completed '"success"' c2)"; ggate 971 1 "$SHA" failure; ggate 970 1 c2 success
gg && grep -qx run=970 "$F/gout" && ok "GUI gate: an earlier passed run of the tree counts after a failed newer one" || bad "GUI gate: older pass" "$F/log"
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; ggate 970 1 "$SHA" success $T2
gg 60 && bad "GUI gate: a receipt for another tree counted" || ok "GUI gate: a receipt naming another tree is refused"
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; ggate 970 1 "$SHA" success $T1 c3
gg 60 && bad "GUI gate: a receipt of another CLI counted" || ok "GUI gate: a matrix that tested another commit's CLI is refused"
gfix; gruns "$(grun 970 2 completed '"success"' "$SHA")"; ggate 970 2 "$SHA" success $T1 "$SHA" 1
gg 60 && bad "GUI gate: an earlier attempt's receipt counted" || ok "GUI gate: a receipt of an earlier attempt does not count for the latest one"
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; jobs "gui release gate" x success > "$F/repos_o_r_actions_runs_970_attempts_1_jobs_per_page_100.json"
gg 2 && bad "GUI gate: a passed gate without a receipt counted" || ok "GUI gate: a gate job without its receipt does not count"
# Transient API failures are asked again, not taken for "no candidate"; GATES_UNKNOWN_MAX in a row fail with the reason.
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; ggate 970 1 "$SHA" success
touch "$F/repos_o_r_actions_workflows_gui-matrix.yml_runs_event_workflow_dispatch_per_page_100.fail"
gg 600 && bad "GUI gate: an unreadable run list passed" || { [ "$(grep -c "not known this time" "$F/log")" = 5 ] && grep -q "could not be listed (GitHub API: gh: Server Error (HTTP 500) ), 5 polls in a row" "$F/log" \
  && ok "GUI gate: an unreadable run list is asked again, then fails naming the API error (not at the deadline)" || bad "GUI gate: run list failure not retried" "$F/log"; }
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; ggate 970 1 "$SHA" success
echo 3 > "$F/repos_o_r_actions_workflows_gui-matrix.yml_runs_event_workflow_dispatch_per_page_100.failn"
gg 600 && ok "GUI gate: a run list that fails three times and then answers passes" || bad "GUI gate: transient list failure" "$F/log"
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; touch "$F/repos_o_r_actions_runs_970_attempts_1_jobs_per_page_100.fail"
gg 600 && bad "GUI gate: unreadable jobs passed" || { [ "$(grep -c 'not known this time' "$F/log")" = 5 ] && grep -q 'the jobs of gui-matrix.yml run 970 attempt 1 could not be read' "$F/log" \
  && ok "GUI gate: the jobs of a run of the tree that cannot be read count as 'not known' (5 polls, not the deadline)" || bad "GUI gate: per-run unknown" "$F/log"; }
gfix; gruns "$(grun 971 1 in_progress null c2), $(grun 970 1 completed '"success"' "$SHA")"; touch "$F/repos_o_r_actions_runs_970_attempts_1_jobs_per_page_100.fail"
echo '{"jobs": []}' > "$F/repos_o_r_actions_runs_971_attempts_1_jobs_per_page_100.json"
gg 3 && bad "GUI gate: older unreadable run passed" || { ! grep -q '5 polls in a row' "$F/log" && grep -q 'still running: waiting for it' "$F/log" && grep -q 'within 3 s' "$F/log" \
  && ok "GUI gate: an older run of the tree that cannot be read does not cut off one still running (the deadline does)" || bad "GUI gate: older unreadable run" "$F/log"; }
gfix; touch "$F/repos_o_r_actions_workflows_gui-matrix.yml_runs_event_workflow_dispatch_per_page_100.empty"
gg 600 && bad "GUI gate: empty list passed" || { grep -q 'could not be listed' "$F/log" && ! grep -q 'none is running' "$F/log" \
  && ok "GUI gate: an empty 200 body for the run list is 'not known', not 'no candidate'" || bad "GUI gate: empty list" "$F/log"; }
gfix; gruns "$(grun 970 1 in_progress null c4)"
gg 2 && bad "GUI gate: unknown tree passed" || { grep -q "running or unreadable" "$F/log" \
  && ok "GUI gate: a run whose commit cannot be read is waited for, not taken for another tree" || bad "GUI gate: unknown tree" "$F/log"; }

# fetch_test_cli.sh in candidate mode (CLI_SHA_EVENT=workflow_dispatch): only a passed release candidate.
CS=$(printf 'c%.0s' $(seq 40))
fcand() {  # expect(run id or "fail") case-name [extra env]
  local out="$F/fout"; : > "$out"
  env CLI_SHA="$CS" CLI_SHA_EVENT=workflow_dispatch CLI_RUN_BRANCH=release/1.2.3 CLI_FIND_ONLY=1 CLI_NO_WAIT=1 OWNER=o \
    GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$out" ${3:+$3} bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1
  local rc=$?
  if [ "$1" = fail ]; then [ $rc != 0 ] && ok "GUI gate: fetch_test_cli: $2" || bad "GUI gate: fetch_test_cli: $2" "$F/log"
  else grep -qx "run=$1" "$out" && ok "GUI gate: fetch_test_cli: $2" || bad "GUI gate: fetch_test_cli: $2" "$F/log"; fi
}
drun() {  # id: a trusted dispatch run of $CS
  printf '{"id": %s, "head_sha": "%s", "event": "workflow_dispatch", "head_repository": {"full_name": "%s"}, "actor": {"login": "o"}, "triggering_actor": {"login": "o"}, "path": ".github/workflows/ci.yml", "status": "completed", "conclusion": "success"}' "$1" "$CS" "$R"; }
druns() { echo "{\"workflow_runs\": [$1]}" > "$F/repos_o_r_actions_workflows_ci.yml_runs.json"; }
rcj() {  # run conclusion-of-release-candidate (or "none")
  if [ "$2" = none ]; then echo '{"jobs": [{"name": "linux-x64", "conclusion": "success"}]}'
  else echo "{\"jobs\": [{\"name\": \"release candidate\", \"conclusion\": \"$2\"}]}"; fi > "$F/repos_o_r_actions_runs_$1_jobs_per_page_100_filter_latest.json"
  echo '{"status": "completed", "conclusion": "success"}' > "$F/runview_$1.json"
  arts "$1" FASTag-linux-x64-portable
}
fixtures; druns "$(drun 902), $(drun 901)"; rcj 902 skipped; rcj 901 success
fcand 901 "a newer plain dispatch (candidate job skipped) is passed over for the candidate"
fixtures; druns "$(drun 901)"; rcj 901 success
fcand 901 "the candidate dispatch of the commit"
fixtures; druns "$(drun 901)"; rcj 901 failure
fcand fail "a dispatch whose release candidate job failed is refused"
fixtures; druns "$(drun 901)"; rcj 901 none
fcand fail "a dispatch without a release candidate job is refused"
fixtures; druns "$(drun 901)"; rcj 901 success; rcj 905 none
drun 905 > "$F/repos_o_r_actions_runs_905.json"
fcand fail "a pinned run (CLI_RUN_ID) that is no candidate is refused" CLI_RUN_ID=905
# A failed jobs query is "unknown", never "pending" (which took the run and waited on it): asked five times, then an
# error naming it; one that clears is taken. Candidate mode waits 60 minutes by default (not 280).
fixtures; druns "$(drun 901)"; rcj 901 success; touch "$F/repos_o_r_actions_runs_901_jobs_per_page_100_filter_latest.fail"
fcand fail "A1: a jobs query that keeps failing ends the lookup (unknown, not pending)" FETCH_CLI_SLEEP=0
[ "$(grep -c 'the jobs of ci.yml run 901 could not be read' "$F/log")" = 5 ] && grep -q 'job could not be read (GitHub API)' "$F/log" \
  && ok "GUI gate: fetch_test_cli: A1: ... after five tries, naming the run" || bad "GUI gate: rc_job unknown" "$F/log"
fixtures; druns "$(drun 901)"; rcj 901 success; echo 2 > "$F/repos_o_r_actions_runs_901_jobs_per_page_100_filter_latest.failn"
fcand 901 "A1: a jobs query that fails twice and then answers takes the candidate" FETCH_CLI_SLEEP=0
# A failed artifacts query is no "promoted release" (the 1.21.1 GUI gate's cli-ready read an HTTP 502 so and waited
# for a release that was never coming): asked again, and a candidate without the artifact is an error, not a wait.
fixtures; druns "$(drun 901)"; rcj 901 success; touch "$F/repos_o_r_actions_runs_901_artifacts_per_page_100.fail"
fcand fail "an artifacts query that keeps failing ends the job (no wait for a release)" FETCH_CLI_SLEEP=0
grep -q "could not be read (try 5 of 5)" "$F/log" && ! grep -q "promoted release" "$F/log" \
  && ok "GUI gate: fetch_test_cli: a failed artifacts query is asked five times, never read as a promoted release" || bad "GUI gate: artifacts API failure" "$F/log"
fixtures; druns "$(drun 901)"; rcj 901 success; arts 901 other-artifact
fcand fail "a release candidate without the platform's artifact is an error, not a wait for a release" FETCH_CLI_SLEEP=0
grep -q "is a release candidate without" "$F/log" && ok "GUI gate: fetch_test_cli: says the candidate lacks the artifact" || bad "GUI gate: candidate without artifact" "$F/log"
# fetch_test_cli.sh waits for a commit's run at most CLI_RUN_WAIT minutes (once `gh run watch`, unbounded: only the
# job's 330-minute timeout ended the wait), then fails naming the run; a run that ends red fails at once.
fwait() {  # expect(run id or "fail") case-name run-status run-conclusion [extra env]
  local out="$F/fout"; : > "$out"
  printf '{"id": 901, "head_sha": "%s", "event": "push", "head_repository": {"full_name": "%s"}}' "$CS" "$R" \
    | { read -r j; echo "{\"workflow_runs\": [$j]}"; } > "$F/repos_o_r_actions_workflows_ci.yml_runs.json"
  [ "$3" = missing ] || echo "{\"status\": \"$3\", \"conclusion\": $4}" > "$F/runview_901.json"
  arts 901 "${FW_ART:-FASTag-linux-x64-portable}"
  env CLI_SHA="$CS" CLI_FIND_ONLY=1 OWNER=o FETCH_CLI_POLL=0 GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$out" ${5:+$5} \
    bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1
  local rc=$?
  if [ "$1" = fail ]; then [ $rc != 0 ] && ok "GUI gate: fetch_test_cli wait: $2" || bad "GUI gate: fetch_test_cli wait: $2" "$F/log"
  else grep -qx "run=$1" "$out" && ok "GUI gate: fetch_test_cli wait: $2" || bad "GUI gate: fetch_test_cli wait: $2" "$F/log"; fi
}
fixtures; fwait 901 "a green run is taken" completed '"success"'
fixtures; fwait fail "a run still in progress at the limit fails" in_progress null CLI_RUN_WAIT=0
grep -q "did not finish within 0 minutes (CLI_RUN_WAIT; last status: in_progress null)" "$F/log" && ! grep -q "run watch" "$F/calls" \
  && ok "GUI gate: fetch_test_cli wait: the error names the run, the limit and its status (no gh run watch)" || bad "GUI gate: wait message" "$F/log"
fixtures; fwait fail "a run that ended red fails without waiting" completed '"failure"' CLI_RUN_WAIT=600
grep -q "failed (failure)" "$F/log" && [ "$(grep -c '^run view 901' "$F/calls")" = 1 ] \
  && ok "GUI gate: fetch_test_cli wait: a red run is reported after one look" || bad "GUI gate: red run" "$F/log"
fixtures; fwait fail "an unreadable run status ends after 15 failed queries" missing null CLI_RUN_WAIT=600
grep -q "failed 15 times in a row for the status" "$F/log" && ok "GUI gate: fetch_test_cli wait: 15 failed status queries end the wait" || bad "GUI gate: status failures" "$F/log"
fixtures; druns "$(drun 901)"; rcj 901 success
fcand 901 "A1: a release candidate's run is waited for" "CLI_NO_WAIT= FETCH_CLI_POLL=0"
grep -q "at most 60 minutes" "$F/log" && ok "GUI gate: fetch_test_cli wait: A1: a release candidate waits 60 minutes by default (not 280)" || bad "GUI gate: candidate default wait" "$F/log"
fixtures; drun 901 | sed 's#ci.yml#windows.yml#' | { read -r j; echo "{\"workflow_runs\": [$j]}"; } > "$F/repos_o_r_actions_workflows_windows.yml_runs.json"; rcj 901 success; arts 901 FASTag-gui-windows-x64-installer
env CLI_SHA="$CS" CLI_SHA_EVENT=workflow_dispatch CLI_RUN_BRANCH=release/1.2.3 CLI_FIND_ONLY=1 OWNER=o FETCH_CLI_POLL=0 GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$F/fout" \
  bash "$S/../../tools/fetch_test_cli.sh" windows-gui "$F/cli" > "$F/log" 2>&1
grep -q "windows.yml run 901 .*at most 150 minutes" "$F/log" && grep -qx run=901 "$F/fout" \
  && ok "GUI gate: fetch_test_cli wait: a windows.yml candidate waits 150 minutes by default (cold cache)" || bad "GUI gate: windows candidate default wait" "$F/log"
fixtures; fwait fail "a CLI_RUN_WAIT that is not whole minutes is refused" in_progress null CLI_RUN_WAIT=2h
grep -q "CLI_RUN_WAIT must be whole minutes" "$F/log" && ok "GUI gate: fetch_test_cli wait: CLI_RUN_WAIT is checked" || bad "GUI gate: CLI_RUN_WAIT check" "$F/log"
# Review findings (PR #270, kimi): "08" minutes is 8 (base 10, not an octal error); the CLI_WAIT=artifact wait of a
# pull request's GUI checks is bounded by CLI_RUN_WAIT too; other conclusions than failure fail at once.
fixtures; fwait 901 "CLI_RUN_WAIT=08 is 8 minutes" completed '"success"' CLI_RUN_WAIT=08
fixtures; fwait fail "a skipped run fails without waiting" completed '"skipped"' CLI_RUN_WAIT=600
fixtures; FW_ART=other-artifact fwait fail "an artifact wait (CLI_WAIT=artifact) ends at the limit" in_progress null "CLI_WAIT=artifact CLI_RUN_WAIT=0"
grep -q "has no FASTag-linux-x64-portable after 0 minutes (CLI_RUN_WAIT; run status: in_progress)" "$F/log" \
  && ok "GUI gate: fetch_test_cli wait: the artifact wait names the run, the artifact and the limit" || bad "GUI gate: artifact wait message" "$F/log"
fixtures; fwait 901 "an artifact wait takes the artifact at once" in_progress null "CLI_WAIT=artifact CLI_RUN_WAIT=0"
# fetch_test_cli.sh takes a commit's dispatch run only when asked, and nothing but that.
fixtures; env CLI_SHA="$(printf 'a%.0s' $(seq 40))" CLI_SHA_EVENT=schedule GITHUB_REPOSITORY=$R GH_TOKEN=x \
  bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1
[ $? = 2 ] && grep -q CLI_SHA_EVENT "$F/log" && ok "GUI gate: fetch_test_cli.sh refuses an unknown CLI_SHA_EVENT" || bad "GUI gate: CLI_SHA_EVENT check" "$F/log"

# ------------------------------------------------------------------ docs-only.sh (R5)
G="$W/git"; mkdir -p "$G"; (
  cd "$G" && git init -q && git config user.email t@t && git config user.name t
  mkdir -p .github doc/images src && printf 'doc/images/*\ndoc/GUI-REVIEW-*.md\n' > .github/docs-only.txt
  echo a > doc/images/a.png; echo c > src/c.cpp; echo m > doc/MANUAL.md; git add -A; git commit -qm base
) > /dev/null
gc() { (cd "$G" && "$@" > /dev/null && git add -A && git commit -qm x && git rev-parse HEAD); }
dos() {  # expect case-name base head
  local r; r=$(cd "$G" && bash "$S/docs-only.sh" "$3" "$4" 2> "$W/dlog")
  [ "$r" = "code=$1" ] && ok "R5: docs-only: $2" || bad "R5: docs-only: $2 (got $r)" "$W/dlog"; }
B0=$(cd "$G" && git rev-parse HEAD)
B1=$(gc sh -c 'echo b > doc/images/b.png'); dos false "an image only" "$B0" "$B1"
B2=$(gc sh -c 'echo x >> doc/MANUAL.md'); dos true "the manual (a test reads it) is code" "$B1" "$B2"
B3=$(gc git mv src/c.cpp doc/images/c.png); dos true "a rename out of code counts its old side" "$B2" "$B3"
B4=$(gc sh -c 'echo "doc/*" >> .github/docs-only.txt; echo y >> doc/MANUAL.md'); dos true "a change cannot allow-list itself" "$B3" "$B4"
B5=$(gc sh -c 'echo z > ".github/x y.yml"'); dos true "anything under .github/ is code" "$B4" "$B5"
B6=$(gc sh -c 'printf q > "doc/images/new
line.png"'); dos false "an odd file name (newline) is still one path" "$B5" "$B6"
dos true "no base revision" "" "$B6"
dos true "an unknown revision" "0123456789012345678901234567890123456789" "$B6"

# ------------------------------------------------------------------ gui-paths.sh (gui-matrix.yml mode pr / replay)
gps() {  # expected "replay gui" case-name base head
  local r; r=$(cd "$G" && bash "$S/gui-paths.sh" "$3" "$4" 2> "$W/glog" | tr '\n' ' ')
  [ "$r" = "replay=${1% *} gui=${1#* } " ] && ok "gui-paths: $2" || bad "gui-paths: $2 (got $r)" "$W/glog"; }
P1=$(gc sh -c 'mkdir -p data/cli && echo r > data/cli/removed-options.tsv')
gps "true false" "the option table runs the Linux replay only (no studio job)" "$B6" "$P1"
P2=$(gc sh -c 'mkdir -p test/spec && echo s > test/spec/specrun.py')
gps "true false" "the spec runner runs the Linux replay only" "$P1" "$P2"
P3=$(gc sh -c 'mkdir -p gui/src && echo v > gui/src/view.ts')
gps "false true" "a GUI view runs mode pr" "$P2" "$P3"
P4=$(gc sh -c 'echo z >> doc/MANUAL.md')
gps "false false" "anything else runs nothing" "$P3" "$P4"

# ------------------------------------------------------------------ openms-prebuilt.sh fetch (R2)
OM="$W/om"; mkdir -p "$OM/src/openms-install/lib"; echo lib > "$OM/src/openms-install/lib/libOpenMS.so"
"$PY" "$S/det-tar.py" create "$OM/src/openms-install" "$OM/k1.tar.gz" > /dev/null
DG=$("$PY" "$S/det-tar.py" digest "$OM/src/openms-install")
REL8=deps-openms-70cebcd1
SZ=$(wc -c < "$OM/k1.tar.gz" | tr -d ' ')
pstate() {  # asset-state asset-size [prerelease]
  st "[{\"id\": 77, \"tag_name\": \"$REL8\", \"draft\": false, \"prerelease\": ${3:-true}, \"assets\": [{\"id\": 9, \"name\": \"k1.tar.gz\", \"size\": $2, \"state\": \"$1\"}]}]"
  echo "{\"id\": 77, \"prerelease\": ${3:-true}, \"draft\": false, \"tag_name\": \"$REL8\"}" > "$F/repos_o_r_releases_tags_$REL8.json"
}
pbx() {  # mode: run openms-prebuilt.sh in $F/ws
  : > "$F/out"
  (cd "$F/ws" && env GITHUB_REPOSITORY=$R GH_TOKEN=x OPENMS_REF=70cebcd14442cecd6bcd9794fb6786d3342cacc6 KEY=k1 PIN_FILE="$F/pins" \
     PREBUILT_ALLOW_UNPINNED="${PBAU:-0}" GITHUB_OUTPUT="$F/out" GITHUB_SHA=c1 RUNNER_TEMP="$F" bash "$S/openms-prebuilt.sh" "$@" > "$F/log" 2>&1)
}
pf() {  # expect case-name [pin-digest] [asset-state] [asset-size] [prerelease]
  fixtures; mkdir -p "$F/release-assets/$REL8" "$F/ws"; cp "$OM/k1.tar.gz" "$F/release-assets/$REL8/k1.tar.gz"
  pstate "${4:-uploaded}" "${5:-$SZ}" "${6:-true}"
  [ -n "${3-$DG}" ] && echo "${3-$DG}  k1" > "$F/pins"
  pbx fetch
  if grep -qx "got=$1" "$F/out" && if [ "$1" = true ]; then [ -f "$F/ws/openms-install/lib/libOpenMS.so" ]; else [ ! -e "$F/ws/openms-install" ]; fi; then
    ok "R2: openms-prebuilt: $2"; else bad "R2: openms-prebuilt: $2" "$F/log"; fi
}
pf true "the pinned install is unpacked"
pf false "another digest is refused (and nothing is left behind)" 0000000000000000000000000000000000000000000000000000000000000000
pf false "an unpinned key builds from source" ""
pf false "a release that is not a prerelease is refused" "$DG" uploaded "$SZ" false
pf false "R4-6: a starter (incomplete) asset counts as absent" "$DG" starter 0
pc() {  # expect case-name pin: a restored install checked against its pin
  fixtures; mkdir -p "$F/ws"; cp -R "$OM/src/openms-install" "$F/ws/"; [ -n "$3" ] && echo "$3  k1" > "$F/pins"
  pbx check
  if grep -qx "ok=$1" "$F/out" && if [ "$1" = true ]; then [ -d "$F/ws/openms-install" ]; else [ ! -e "$F/ws/openms-install" ]; fi; then
    ok "R4-1: openms-prebuilt check: $2"; else bad "R4-1: openms-prebuilt check: $2" "$F/log"; fi
}
pc true "a restored install with the pinned digest is kept" "$DG"
pc false "a restored install with another digest is discarded" 1111111111111111111111111111111111111111111111111111111111111111
pc false "a restored install without a pin is discarded" ""
fixtures; mkdir -p "$F/ws"; cp -R "$OM/src/openms-install" "$F/ws/"; : > "$F/pins"; pbx stage
grep -qx stage=false "$F/out" && [ ! -e "$F/ws/openms-prebuilt/k1.tar.gz" ] \
  && ok "first pin: ordinary staging refuses unpinned bytes" || bad "first pin: ordinary staging" "$F/log"
fixtures; mkdir -p "$F/ws"; cp -R "$OM/src/openms-install" "$F/ws/"; : > "$F/pins"; PBAU=1 pbx stage
grep -qx stage=true "$F/out" && [ -s "$F/ws/openms-prebuilt/k1.tar.gz" ] \
  && [ "$(cat "$F/ws/openms-prebuilt/digests-k1.sha256")" = "$DG  k1" ] \
  && ok "first pin: the dependency dispatch stages bytes and a digest for review" || bad "first pin: dependency staging" "$F/log"
fixtures; mkdir -p "$F/ws/prebuilt"; cp "$OM/k1.tar.gz" "$F/ws/prebuilt/"; : > "$F/pins"; pbx upload prebuilt
! grep -qE '^release (create|upload)' "$F/calls" && ok "first pin: ordinary upload refuses unpinned bytes" || bad "first pin: ordinary upload" "$F/calls"
fixtures; mkdir -p "$F/ws/prebuilt"; cp "$OM/k1.tar.gz" "$F/ws/prebuilt/"; : > "$F/pins"; PBAU=1 pbx upload prebuilt
[ "$(jq -r '.[0] | "\(.tag_name) \(.prerelease) \(.draft) \(.assets[0].name) \(.assets[0].state)"' "$F/releases.state.json")" = "$REL8 true false k1.tar.gz uploaded" ] \
  && ok "first pin: the dependency dispatch creates the prerelease and uploads the unverified archive" || bad "first pin: dependency upload" "$F/log"
fixtures; mkdir -p "$F/ws"; PBAU=bad pbx check
[ $? != 0 ] && grep -q 'PREBUILT_ALLOW_UNPINNED must be 0 or 1' "$F/log" \
  && ok "first pin: a malformed unverified-publication opt-in is refused" || bad "first pin: malformed opt-in" "$F/log"
fixtures; mkdir -p "$F/ws/prebuilt"; cp "$OM/k1.tar.gz" "$F/ws/prebuilt/"; echo "$DG  k1" > "$F/pins"; pstate starter 0
pbx upload prebuilt
[ "$(jq -r '.[0].assets | map(select(.name == "k1.tar.gz")) | "\(length) \(.[0].state) \(.[0].size)"' "$F/releases.state.json")" = "1 uploaded $SZ" ] \
  && ok "R4-6: openms-prebuilt upload: a starter asset is deleted and the file uploaded again" || bad "R4-6: upload self-heal" "$F/log"
pbx upload prebuilt; [ "$(grep -c '^release upload' "$F/calls")" = 1 ] && ok "R4-6: openms-prebuilt upload: a complete asset is never replaced" || bad "R4-6: upload replaced a complete asset" "$F/calls"
mkdir -p "$OM/evil/openms-install"; ln -s /etc "$OM/evil/openms-install/etc"; "$PY" "$S/det-tar.py" create "$OM/evil/openms-install" "$OM/evil.tar.gz" > /dev/null
mkdir -p "$OM/x"; "$PY" "$S/det-tar.py" extract "$OM/evil.tar.gz" "$OM/x" openms-install > /dev/null 2>&1 \
  && bad "R2: det-tar: a link out of the tree is refused" || { [ ! -e "$OM/x/openms-install" ] && ok "R2: det-tar: a link out of the tree is refused, nothing unpacked" || bad "R2: det-tar left files"; }
# Review finding 24: links that pass the lexical check (x/s1 -> .. and x/s2 -> s1/../.. both name openms-install)
# but make x/s2 resolve to the extraction folder, then a folder member or a file member below x/s2. Every folder is
# resolved before it is created: nothing appears outside the staging folder, not even an empty folder.
"$PY" - "$OM" <<'PY'
import io, os, sys, tarfile
def make(path, members):
    with tarfile.open(path, "w:gz") as t:
        for name, kind, link in members:
            ti = tarfile.TarInfo(name); ti.type, ti.linkname, ti.mode = kind, link, 0o755
            data = None
            if kind == tarfile.REGTYPE:
                ti.size, data = 1, io.BytesIO(b"x")
            t.addfile(ti, data)
D, L = tarfile.DIRTYPE, tarfile.SYMTYPE
head = [("openms-install", D, ""), ("openms-install/x", D, ""),
        ("openms-install/x/s1", L, ".."), ("openms-install/x/s2", L, "s1/../..")]
make(os.path.join(sys.argv[1], "esc-folder.tar.gz"), head + [("openms-install/x/s2/escaped", D, "")])
make(os.path.join(sys.argv[1], "esc-file.tar.gz"), head + [("openms-install/x/s2/escaped/f", tarfile.REGTYPE, "")])
PY
for k in folder file; do
  mkdir -p "$OM/y-$k"
  "$PY" "$S/det-tar.py" extract "$OM/esc-$k.tar.gz" "$OM/y-$k" openms-install > "$W/dtlog" 2>&1 \
    && bad "R2: det-tar: a $k member through a link out of the staging folder is refused" "$W/dtlog" \
    || { grep -q 'resolves outside the staging folder' "$W/dtlog" && [ -z "$(find "$OM/y-$k" -mindepth 1)" ] \
         && ok "R2: det-tar: a $k member through a link out of the staging folder is refused before its folder is created" \
         || bad "R2: det-tar: $k member: created outside the staging folder: $(find "$OM/y-$k" -mindepth 1 | tr '\n' ' ')" "$W/dtlog"; }
done

# ------------------------------------------------------------------ API errors are "unknown" (2026-12-07)
# A GitHub API error (or an empty or odd 200 body) is retried, then reported as unknown: never "absent", "no run",
# "no longer passed" or "failed" (the 1.21.4 publish failed as "gui release gate no longer passed" on an HTTP 502).
# Each case below fails against the scripts before this change, except those marked (control): unchanged answers
# that must stay as they were.
J950="repos_o_r_actions_runs_950_attempts_1_jobs_per_page_100"
rcfix() { fixtures; rrun 1 completed '"success"'; jobs release-complete x success > "$F/$J950.json"; }
rcx3() { rcx; echo $? > "$F/rc"; }
rcfix; echo 2 > "$F/$J950.failn"; rcx3
[ "$(cat "$F/rc")" = 0 ] && ok "U: recheck: a jobs read that fails twice, then answers, still stands" || bad "U: recheck jobs failn" "$F/log"
rcfix; touch "$F/$J950.fail"; rcx3
[ "$(cat "$F/rc")" = 3 ] && grep -q 'unknown (the jobs of the attempt could not be read after 5 tries' "$F/log" && ! grep -q 'no longer passed' "$F/log" \
  && ok "U: recheck: jobs that cannot be read are 'unknown' (exit 3), never 'no longer passed'" || bad "U: recheck jobs unknown" "$F/log"
rcfix; touch "$F/$J950.empty"; rcx3
[ "$(cat "$F/rc")" = 3 ] && ! grep -q 'no longer passed' "$F/log" && ok "U: recheck: an empty 200 jobs body is 'unknown'" || bad "U: recheck empty jobs" "$F/log"
rcfix; echo 2 > "$F/repos_o_r_actions_runs_950.failn"; rcx3
[ "$(cat "$F/rc")" = 0 ] && ok "U: recheck: a run read that fails twice, then answers, still stands" || bad "U: recheck run failn" "$F/log"
rcfix; touch "$F/repos_o_r_actions_runs_950.fail"; rcx3
[ "$(cat "$F/rc")" = 3 ] && grep -q 'unknown (the run could not be read' "$F/log" && ok "U: recheck: a run that cannot be read is 'unknown' (exit 3)" || bad "U: recheck run unknown" "$F/log"
rcfix; jobs release-complete x failure > "$F/$J950.json"; rcx3
[ "$(cat "$F/rc")" = 1 ] && grep -q 'no longer passed (failure)' "$F/log" && ok "U: recheck (control): a failed job is still 'no longer passed' (exit 1)" || bad "U: recheck failed job" "$F/log"
# A re-run starting between the run read and the jobs read: the second run read sees it.
rcfix; echo '{"run_attempt": 2, "status": "queued", "conclusion": null}' > "$F/repos_o_r_actions_runs_950.then.json"; rcx3
[ "$(cat "$F/rc")" = 1 ] && grep -q "at attempt 2, not the gated attempt 1" "$F/log" && grep -q "Re-run the job 'windows.yml release gates'" "$F/log" && grep -q 'not --failed' "$F/log" \
  && ok "U: recheck: a re-run starting during the check stops the publish, naming the gate job to re-run (not --failed)" || bad "U: recheck race" "$F/log"
# A lagging read (attempt below the gated one) is asked again, not "a newer attempt".
rcfix; echo '{"run_attempt": 0, "status": "completed", "conclusion": "success"}' > "$F/repos_o_r_actions_runs_950.json"
echo '{"run_attempt": 1, "status": "completed", "conclusion": "success"}' > "$F/repos_o_r_actions_runs_950.then.json"; rcx3
[ "$(cat "$F/rc")" = 0 ] && grep -q 'inconsistent answer' "$F/log" && ok "U: recheck: a lagging run read (attempt 0) is asked again" || bad "U: recheck lagging" "$F/log"
rcfix; echo '{"jobs": [{"name": "release-complete", "conclusion": "success"}, {"name": "release-complete", "conclusion": "failure"}]}' > "$F/$J950.json"; rcx3
[ "$(cat "$F/rc")" = 1 ] && ok "U: recheck: two jobs of the name, one failed, do not stand" || bad "U: recheck duplicate names" "$F/log"
rcfix; rrun 1 in_progress '"failure"'; rcx3
[ "$(cat "$F/rc")" = 3 ] && ok "U: recheck: an inconsistent run state (in_progress with a conclusion) is 'unknown', not 'stands'" || bad "U: recheck odd state" "$F/log"
rcfix; echo '{"jobs": [{"name": "release-complete", "conclusion": null}]}' > "$F/$J950.json"; rcx3
[ "$(cat "$F/rc")" = 3 ] && grep -q 'no consistent answer' "$F/log" && ok "U: recheck: a gated job without a conclusion is inconsistent: asked again, then 'unknown'" || bad "U: recheck null job" "$F/log"

# release-draft.sh: a failed or empty release list never makes a second draft; is-draft reads true or false.
D50='[{"id": 50, "tag_name": "v1.2.3", "name": "v1.2.3", "draft": true, "body": "", "assets": []}]'
fixtures; st "$D50"; echo 2 > "$F/repos_o_r_releases_per_page_100.failn"
id=$(rd create v1.2.3) && [ "$id" = 50 ] && [ "$(mut)" = 0 ] && ok "U: release-draft: a release list that fails twice is asked again; the draft is found, none created" || bad "U: release-draft list failn" "$F/log"
fixtures; st "$D50"; touch "$F/repos_o_r_releases_per_page_100.empty"
rd create v1.2.3 > /dev/null && bad "U: release-draft: an empty list body passed" \
  || { [ "$(mut)" = 0 ] && grep -q 'could not be listed' "$F/log" && ok "U: release-draft: an empty 200 list body is not 'no release': nothing created, the run fails" || bad "U: release-draft empty list" "$F/log"; }
fixtures; st "$D50"; echo 2 > "$F/repos_o_r_releases_50.failn"
env GH_REPO=$R bash "$S/release-draft.sh" is-draft 50 2> "$F/log" && ok "U: release-draft is-draft: a read that fails twice, then answers, is a draft" || bad "U: is-draft failn" "$F/log"
fixtures; st "$D50"; touch "$F/repos_o_r_releases_50.empty"
env GH_REPO=$R bash "$S/release-draft.sh" is-draft 50 2> "$F/log" && bad "U: is-draft empty passed" \
  || { grep -q 'not readable' "$F/log" && ! grep -q 'published' "$F/log" && ok "U: release-draft is-draft: an empty body is 'not readable', never 'published'" || bad "U: is-draft empty" "$F/log"; }

# release-upload.sh: a failed asset listing does not skip the delete of the old asset.
fixtures; st '[{"id": 50, "tag_name": "v1.2.3", "draft": true, "body": "", "assets": [{"id": 7, "name": "f.deb", "size": 3, "digest": "sha256:old"}]}]'
echo 1 > "$F/repos_o_r_releases_50_assets_per_page_100.failn"; echo new-bytes > "$F/f.deb"
ru 50 "$F/f.deb" > /dev/null && [ "$(grep -c uploads "$F/calls")" = 1 ] && [ "$(jq '.[0].assets | length' "$F/releases.state.json")" = 1 ] \
  && ok "U: release-upload: an asset list that fails once is asked again: old asset deleted, one upload" || bad "U: release-upload list failn" "$F/calls"

# fetch-artifact.sh: a failed listing is "unreadable" (asked again), never "0 artifacts".
fixtures; mkdir -p "$F/artifacts/801/A1"; echo x > "$F/artifacts/801/A1/x.txt"; arts 801 A1
echo 1 > "$F/repos_o_r_actions_runs_801_artifacts_per_page_100.failn"
fa 801 A1 "$F/d" 2 30 && [ "$(cat "$F/d/x.txt")" = x ] && ok "U: fetch-artifact: a listing that fails once is asked again (not '0 artifacts')" || bad "U: fetch-artifact list failn" "$F/log"
fixtures; mkdir -p "$F/artifacts/801/A1"; echo x > "$F/artifacts/801/A1/x.txt"; arts 801 A1
touch "$F/repos_o_r_actions_runs_801_artifacts_per_page_100.empty"
fa 801 A1 "$F/d" 2 30 && bad "U: fetch-artifact: empty listing passed" || { ! grep -q 'unexpired artifacts named' "$F/log" \
  && ok "U: fetch-artifact: an empty listing is unreadable, not '0 artifacts named'" || bad "U: fetch-artifact empty list" "$F/log"; }

# fetch_test_cli.sh: no CLI_SHA (the newest green run of a branch): an API error never selects an older run or the release.
ftc() {  # extra env...: find-only on the branch path
  : > "$F/fout"
  env CLI_FIND_ONLY=1 OWNER=o FETCH_CLI_SLEEP=0 GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$F/fout" "$@" \
    bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1; echo $? > "$F/rc"; }
prun() { printf '{"id": %s, "head_sha": "s%s", "event": "push", "head_repository": {"full_name": "%s"}, "actor": {"login": "o"}, "triggering_actor": {"login": "o"}}' "$1" "$1" "$R"; }
bfix() { fixtures; echo "{\"workflow_runs\": [$(prun 902), $(prun 901)]}" > "$F/repos_o_r_actions_workflows_ci.yml_runs.json"
  arts 902 FASTag-linux-x64-portable; mkdir -p "$F/a2"; cp "$F/repos_o_r_actions_runs_902_artifacts_per_page_100.json" "$F/a2/"; arts 901 FASTag-linux-x64-portable; }
bfix; touch "$F/repos_o_r_actions_runs_902_artifacts_per_page_100.fail"; ftc
[ "$(cat "$F/rc")" != 0 ] && ! grep -q '^run=' "$F/fout" && grep -q 'could not be read (GitHub API): unknown' "$F/log" \
  && ok "U: fetch_test_cli: the newest run's artifacts unreadable: an error, not the older run 901 or the release" || bad "U: fetch_test_cli older run" "$F/log"
bfix; echo 2 > "$F/repos_o_r_actions_runs_902_artifacts_per_page_100.failn"; ftc
grep -qx run=902 "$F/fout" && ok "U: fetch_test_cli: an artifacts query that fails twice, then answers, takes the newest run" || bad "U: fetch_test_cli failn" "$F/log"
bfix; touch "$F/repos_o_r_actions_workflows_ci.yml_runs.fail"; ftc
[ "$(cat "$F/rc")" != 0 ] && ! grep -q 'run=release' "$F/fout" && ok "U: fetch_test_cli: an unreadable run list is an error, not 'test the release'" || bad "U: fetch_test_cli list fail" "$F/log"
bfix; touch "$F/repos_o_r_actions_workflows_ci.yml_runs.empty"; ftc
[ "$(cat "$F/rc")" != 0 ] && ! grep -q 'run=release' "$F/fout" && ok "U: fetch_test_cli: an empty 200 run list is an error, not 'test the release'" || bad "U: fetch_test_cli list empty" "$F/log"
# With CLI_SHA: a run list that keeps failing ends as unknown after five in a row, not 60 polls of "no run yet".
fixtures; touch "$F/repos_o_r_actions_workflows_ci.yml_runs.fail"
ftc CLI_SHA="$CS" FETCH_CLI_LIST_POLL=0
[ "$(cat "$F/rc")" != 0 ] && [ "$(grep -c 'in a row): gh' "$F/log")" = 5 ] && grep -q 'unknown, not "no run"' "$F/log" \
  && ok "U: fetch_test_cli: a commit's run list failing five times in a row is 'unknown'" || bad "U: fetch_test_cli sha list" "$F/log"
fixtures; drun 905 > "$F/repos_o_r_actions_runs_905.json"; touch "$F/repos_o_r_actions_runs_905.fail"
ftc CLI_RUN_ID=905 CLI_SHA="$CS" CLI_SHA_EVENT=workflow_dispatch
[ "$(cat "$F/rc")" != 0 ] && grep -q 'ci.yml run 905: unknown (GitHub API' "$F/log" && ok "U: fetch_test_cli: an unreadable pinned run (CLI_RUN_ID) is 'unknown', not 'not a green run'" || bad "U: fetch_test_cli pinned" "$F/log"
# #323 review leftovers (2026-12-08). c1: with CLI_SHA a pinned run (CLI_RUN_ID) must be a run of that commit: a
# trusted producer's green run of another commit was accepted ($TRUSTED or $SHA_OK).
fixtures; printf '{"id": 906, "head_sha": "%s", "event": "push", "head_repository": {"full_name": "%s"}, "actor": {"login": "o"}, "triggering_actor": {"login": "o"}, "path": ".github/workflows/ci.yml", "status": "completed", "conclusion": "success"}' \
  "dddddddddddddddddddddddddddddddddddddddd" "$R" > "$F/repos_o_r_actions_runs_906.json"; arts 906 FASTag-linux-x64-portable
ftc CLI_RUN_ID=906 CLI_SHA="$CS"
[ "$(cat "$F/rc")" != 0 ] && grep -q "ci.yml run 906 is not a finished green run of a trusted producer of $CS" "$F/log" \
  && ok "U: fetch_test_cli: a pinned run of another commit is refused when CLI_SHA is set" || bad "U: fetch_test_cli pinned other commit" "$F/log"
fixtures; printf '{"id": 906, "head_sha": "%s", "event": "push", "head_repository": {"full_name": "%s"}, "actor": {"login": "o"}, "triggering_actor": {"login": "o"}, "path": ".github/workflows/ci.yml", "status": "completed", "conclusion": "success"}' \
  "$CS" "$R" > "$F/repos_o_r_actions_runs_906.json"; arts 906 FASTag-linux-x64-portable
ftc CLI_RUN_ID=906 CLI_SHA="$CS"
[ "$(cat "$F/rc")" = 0 ] && grep -qx 'run=906' "$F/fout" && ok "U: fetch_test_cli: a pinned run of CLI_SHA is taken" || bad "U: fetch_test_cli pinned same commit" "$F/log"
fixtures; printf '{"id": 906, "head_sha": "%s", "event": "push", "head_repository": {"full_name": "%s"}, "actor": {"login": "o"}, "triggering_actor": {"login": "o"}, "path": ".github/workflows/ci.yml", "status": "completed", "conclusion": "success"}' \
  "dddddddddddddddddddddddddddddddddddddddd" "$R" > "$F/repos_o_r_actions_runs_906.json"; arts 906 FASTag-linux-x64-portable
ftc CLI_RUN_ID=906
[ "$(cat "$F/rc")" = 0 ] && grep -qx 'run=906' "$F/fout" && ok "U: fetch_test_cli: without CLI_SHA a trusted producer's pinned run is taken (unchanged)" || bad "U: fetch_test_cli pinned no sha" "$F/log"
# c2: a run of the commit without the artifact is a promoted release only when it is a tag's push run; a pull
# request's run (or a branch push) is an error at once, never a wait for a "release" named after the branch.
ftc2() {  # event head_branch CLI_RUN_BRANCH
  fixtures; printf '{"workflow_runs": [{"id": 901, "head_sha": "%s", "event": "%s", "head_repository": {"full_name": "%s"}}]}' "$CS" "$1" "$R" > "$F/repos_o_r_actions_workflows_ci.yml_runs.json"
  echo '{"status": "completed", "conclusion": "success"}' > "$F/runview_901.json"; arts 901 other-artifact
  printf '{"id": 901, "event": "%s", "head_branch": "%s"}' "$1" "$2" > "$F/repos_o_r_actions_runs_901.json"
  echo '{"isDraft": false}' > "$F/releaseview_$(tr / _ <<< "$3").json"
  : > "$F/fout"; env CLI_SHA="$CS" CLI_RUN_BRANCH="$3" RELEASE_WAIT=1 FETCH_CLI_RELEASE_POLL=0 FETCH_CLI_POLL=0 FETCH_CLI_SLEEP=0 OWNER=o CLI_FIND_ONLY=1 \
    GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$F/fout" bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1; echo $? > "$F/rc"
}
ftc2 pull_request feature/x feature/x
[ "$(cat "$F/rc")" != 0 ] && grep -q 'is not a tag.s push run' "$F/log" && ! grep -q 'release view' "$F/calls" \
  && ok "U: fetch_test_cli: a pull request's run without the artifact is an error, never a promoted-release wait" || bad "U: fetch_test_cli PR no artifact" "$F/log"
ftc2 push main main
[ "$(cat "$F/rc")" != 0 ] && grep -q 'is not a tag.s push run' "$F/log" && ok "U: fetch_test_cli: a branch push run without the artifact is an error" || bad "U: fetch_test_cli branch push" "$F/log"
ftc2 push v1.2.3 v1.2.3
[ "$(cat "$F/rc")" = 0 ] && grep -qx 'run=release v1.2.3' "$F/fout" && ok "U: fetch_test_cli: a tag's push run without the artifact still waits for (here: finds) the published release" || bad "U: fetch_test_cli tag promoted" "$F/log"
ftc2 push v1.2.4 v1.2.3
[ "$(cat "$F/rc")" != 0 ] && grep -q 'is not a tag.s push run' "$F/log" && ok "U: fetch_test_cli: a push run of another tag is refused" || bad "U: fetch_test_cli other tag" "$F/log"
ftc2 push v1.2.3 v1.2.3; touch "$F/repos_o_r_actions_runs_901.fail"
env CLI_SHA="$CS" CLI_RUN_BRANCH=v1.2.3 FETCH_CLI_SLEEP=0 OWNER=o CLI_FIND_ONLY=1 GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$F/fout" \
  bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1
[ $? != 0 ] && grep -q 'not known whether it is a tag.s run' "$F/log" && ok "U: fetch_test_cli: the run's event unreadable: unknown, an error" || bad "U: fetch_test_cli event unknown" "$F/log"
ftc2 push v1.2.3 v1.2.3; touch "$F/repos_o_r_actions_runs_901.empty"
env CLI_SHA="$CS" CLI_RUN_BRANCH=v1.2.3 FETCH_CLI_SLEEP=0 OWNER=o CLI_FIND_ONLY=1 GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$F/fout" \
  bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1
[ $? != 0 ] && grep -q 'not known whether it is a tag.s run' "$F/log" && ok "U: fetch_test_cli: an empty 200 run answer is unknown, not 'not a tag run'" || bad "U: fetch_test_cli event empty" "$F/log"
fixtures; touch "$F/repos_o_r_actions_runs_906.empty"; arts 906 FASTag-linux-x64-portable
ftc CLI_RUN_ID=906 CLI_SHA="$CS"
[ "$(cat "$F/rc")" != 0 ] && grep -q 'ci.yml run 906: unknown' "$F/log" && ok "U: fetch_test_cli: an empty 200 pinned-run answer is unknown, not 'not a green run'" || bad "U: fetch_test_cli pinned empty" "$F/log"
# A promoted release still a draft when RELEASE_WAIT runs out: an error naming it, no download of the tag.
fixtures; printf '{"workflow_runs": [{"id": 901, "head_sha": "%s", "event": "push", "head_repository": {"full_name": "%s"}}]}' "$CS" "$R" > "$F/repos_o_r_actions_workflows_ci.yml_runs.json"
echo '{"status": "completed", "conclusion": "success"}' > "$F/runview_901.json"; arts 901 other-artifact
echo '{"id": 901, "event": "push", "head_branch": "v1.2.3"}' > "$F/repos_o_r_actions_runs_901.json"
echo '{"isDraft": true}' > "$F/releaseview_v1.2.3.json"
: > "$F/fout"; env CLI_SHA="$CS" CLI_RUN_BRANCH=v1.2.3 RELEASE_WAIT=1 FETCH_CLI_RELEASE_POLL=0 FETCH_CLI_POLL=0 FETCH_CLI_SLEEP=0 OWNER=o \
  GITHUB_REPOSITORY=$R GH_TOKEN=x GITHUB_OUTPUT="$F/fout" bash "$S/../../tools/fetch_test_cli.sh" linux-x64 "$F/cli" > "$F/log" 2>&1
[ $? != 0 ] && grep -q 'is not published after 1 minutes (RELEASE_WAIT; last answer: a draft' "$F/log" && ! grep -q '^release download' "$F/calls" \
  && ok "U: fetch_test_cli: a promoted release still a draft at the end of the wait fails naming it (no download)" || bad "U: fetch_test_cli release wait" "$F/log"
# A completed run without a conclusion yet is not "failed (null)".
fixtures; fwait fail "a completed run without a conclusion is polled, not 'failed'" completed null CLI_RUN_WAIT=0
grep -q 'did not finish within 0 minutes' "$F/log" && ! grep -q 'failed (null)' "$F/log" && ok "U: fetch_test_cli wait: 'completed null' is no verdict" || bad "U: completed null" "$F/log"
# A stalled download is killed and retried, then an error (the job's own timeout never has to end it).
fixtures; echo 3 > "$F/download.sleep"
fwait fail "a stalled download" completed '"success"' "FETCH_CLI_DL_TIMEOUT=1 FETCH_CLI_SLEEP=0 CLI_FIND_ONLY="
[ "$(grep -c 'stalled, killed after 1 s' "$F/log")" = 3 ] && grep -q 'failed three times' "$F/log" \
  && ok "U: fetch_test_cli: a stalled download is killed after FETCH_CLI_DL_TIMEOUT, three tries, then an error" || bad "U: download stall" "$F/log"

# openms-prebuilt.sh: an API error is never "no prebuilt" (an hour's source build, and a candidate's identity check failing).
pfx() {  # set up the fetch world (pinned, listed, downloadable)
  fixtures; mkdir -p "$F/release-assets/$REL8" "$F/ws"; cp "$OM/k1.tar.gz" "$F/release-assets/$REL8/k1.tar.gz"
  pstate uploaded "$SZ"; echo "$DG  k1" > "$F/pins"; }
pfx; touch "$F/repos_o_r_releases_tags_$REL8.fail"; pbx fetch
! grep -q got= "$F/out" && grep -q 'unknown (GitHub API' "$F/log" && ok "U: openms-prebuilt fetch: an unreadable release is 'unknown' (the job fails), not a source build" || bad "U: prebuilt release unknown" "$F/log"
pfx; echo '{}' > "$F/repos_o_r_releases_tags_$REL8.json"; pbx fetch
! grep -q got= "$F/out" && grep -q 'odd answer' "$F/log" && ok "U: openms-prebuilt fetch: an odd 200 release body is 'unknown', not 'not a prerelease'" || bad "U: prebuilt odd body" "$F/log"
pfx; echo 2 > "$F/repos_o_r_releases_tags_$REL8.failn"; pbx fetch
grep -qx got=true "$F/out" && ok "U: openms-prebuilt fetch: a release read that fails twice, then answers, fetches the install" || bad "U: prebuilt release failn" "$F/log"
pfx; touch "$F/repos_o_r_releases_77_assets_per_page_100.fail"; pbx fetch
! grep -q got= "$F/out" && grep -q 'assets of .* could not be listed: unknown' "$F/log" && ok "U: openms-prebuilt fetch: an unreadable asset list is 'unknown'" || bad "U: prebuilt assets unknown" "$F/log"
pfx; rm -f "$F/release-assets/$REL8/k1.tar.gz"; pbx fetch
! grep -q got= "$F/out" && grep -q 'listed in .* but could not be downloaded' "$F/log" && ok "U: openms-prebuilt fetch: a listed asset that cannot be downloaded fails the job, not a source build" || bad "U: prebuilt download" "$F/log"
pfx; rm -f "$F/repos_o_r_releases_tags_$REL8.json"; pbx fetch
grep -qx got=false "$F/out" && ok "U: openms-prebuilt fetch (control): no release (404) still builds from source" || bad "U: prebuilt 404" "$F/log"
fixtures; mkdir -p "$F/ws/prebuilt"; cp "$OM/k1.tar.gz" "$F/ws/prebuilt/"; echo "$DG  k1" > "$F/pins"; pstate starter 0
touch "$F/repos_o_r_releases_tags_$REL8.fail"; pbx upload prebuilt
! grep -q '^release create' "$F/calls" && grep -q 'could not be read (not creating it)' "$F/log" && ok "U: openms-prebuilt upload: an unreadable release is not created anew" || bad "U: prebuilt upload create" "$F/log"

# wait-release-gates.sh gui: the tag's own tree read is asked again (one 502 must not fail the gate).
gfix; gruns "$(grun 970 1 completed '"success"' "$SHA")"; ggate 970 1 "$SHA" success; echo 1 > "$F/repos_o_r_git_commits_$SHA.failn"
gg && ok "U: GUI gate: the tag's tree read that fails once is asked again" || bad "U: GUI gate tree failn" "$F/log"

echo "release_scripts_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
