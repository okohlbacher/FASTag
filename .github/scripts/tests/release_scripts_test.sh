#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# The release scripts against written API responses (stub-gh): rc-manifest.py
# (the file lists and the inventory), release-draft.sh (one draft per release,
# also when jobs race), the artifact fetchers. Each case states what the
# script must decide.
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

# ------------------------------------------------------------------ rc-manifest.py
PY=$(command -v python3)
M="$W/m"; mkdir -p "$M/a/A1" "$M/a/A2"
echo deb > "$M/a/A1/x.deb"; echo tgz > "$M/a/A1/x.tar.gz"; echo img > "$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg"
"$PY" "$S/rc-manifest.py" part --job gui-linux --artifact A1 --group linux-x64 --runner github-hosted --out "$M/p1.json" \
  fastag-gui_1.2.3_amd64.deb="$M/a/A1/x.deb" FASTag-1.2.3-gui-linux-x64.tar.gz="$M/a/A1/x.tar.gz" > /dev/null \
  && "$PY" "$S/rc-manifest.py" part --job macos-app --artifact A2 --group macos --runner github-hosted --out "$M/p2.json" \
     FASTag-1.2.3-gui-macos-arm64.dmg="$M/a/A2/FASTag-1.2.3-gui-macos-arm64.dmg" > /dev/null \
  && ok "rc-manifest: parts" || bad "rc-manifest: parts"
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

echo "release_scripts_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
