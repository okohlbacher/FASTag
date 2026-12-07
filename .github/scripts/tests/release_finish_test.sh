#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# release-finish.sh (decide, apply) against written API responses (stub-gh):
# the server-side check of the three candidates, the owner's label and the
# idempotent merge/tag decision. Each case states what must be decided.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/.."
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"; cp "$HERE/stub-gh" "$W/bin/stub-gh"; chmod +x "$W/bin/stub-gh"
# gh: pr merge, comments and the token's user are recorded here; the rest is stub-gh.
cat > "$W/bin/gh" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
case "$1 $2" in
  "pr merge") echo "$* token=$GH_TOKEN" >> "$F/merges"; [ -f "$F/merge.fail" ] && { echo "merge conflict" >&2; exit 1; }
    # The PR is merged (with the head in $F/merged.head, if any: gh reports success for an already merged PR).
    p="$F/repos_o_r_pulls_5.json"; h=$(cat "$F/merged.head" 2>/dev/null || jq -r .head.sha "$p")
    jq --arg h "$h" '.state = "closed" | .merged_at = "2026-12-07T01:00:00Z" | .head.sha = $h' "$p" > "$p.t" && mv "$p.t" "$p"; exit 0;;
esac
case " $* " in
  *" -X POST repos/"*"/comments "*) shift 3; echo "$* token=$GH_TOKEN" >> "$F/comments"; echo https://c; exit 0;;
  *" user "*) echo "{\"login\":\"owner\",\"id\":7,\"name\":\"Owner\"} token=$GH_TOKEN" >> "$F/users"; echo "owner 7 Owner"; exit 0;;
esac
exec "$(dirname "$0")/stub-gh" "$@"
SH
# git: records; a push of refs/tags/T makes the tag exist (annotated, on the fetched commit).
cat > "$W/bin/fakegit" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
echo "$* auth=${GIT_CONFIG_VALUE_0:-}" >> "$F/git"
case " $* " in
  *" fetch "*) echo "${@: -1}" > "$F/fetched";;
  *" push "*) [ -f "$F/push.fail" ] && exit 1
     t=${*: -1}; t=${t#refs/tags/}
     echo '{"object": {"type": "tag", "sha": "tagobj1"}}' > "$F/repos_o_r_git_ref_tags_$t.json"
     echo "{\"object\": {\"type\": \"commit\", \"sha\": \"$(cat "$F/fetched")\"}}" > "$F/repos_o_r_git_tags_tagobj1.json";;
esac
exit 0
SH
chmod +x "$W/bin/gh" "$W/bin/fakegit"
export PATH="$W/bin:$PATH"
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
V=1.2.3; BR=release/$V
SHA=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
SHA2=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
TREE=cccccccccccccccccccccccccccccccccccccccc
n=0
key() { echo "$1" | tr '/?=&:' '_____'; }
fx() { echo "$F/$(key "$1").json"; }
# fixtures [pr-state merged-at labels-json]: a fresh, all-green world: PR #5
# open, head SHA (tree TREE, version 1.2.3), the three candidates passed,
# release-approved added by owner, no tag.
fixtures() {
  F="$W/f$((++n))"; mkdir -p "$F"; export GH_FIXTURES="$F"
  pr open "" '[{"name": "release-approved"}]'
  echo "{\"tree\": {\"sha\": \"$TREE\"}}" > "$(fx "repos/o/r/git/commits/$SHA")"
  printf '{"content": "%s"}' "$(printf 'cmake_minimum_required(VERSION 3.24)\nproject(FASTag VERSION %s LANGUAGES CXX)\n' "${CMV:-$V}" | base64 | tr -d '\n')" \
    > "$(fx "repos/o/r/contents/CMakeLists.txt?ref=$SHA")"
  runs ci.yml "11:completed:success:$TREE"; jobs 11 "release candidate" success
  runs windows.yml "12:completed:success:$TREE"; jobs 12 "release candidate" success
  runs gui-matrix.yml "13:completed:success:$TREE"; jobs 13 "gui release gate" success
  events owner
  pushes "$SHA@2026-12-06T10:00:00Z"
}
pr() {  # state merged_at labels [head-repo head-ref]
  local j
  j="{\"number\": 5, \"state\": \"$1\", \"merged_at\": $([ -n "$2" ] && echo "\"$2\"" || echo null), \"labels\": $3,
     \"head\": {\"repo\": {\"full_name\": \"${4:-o/r}\"}, \"ref\": \"${5:-$BR}\", \"sha\": \"$SHA\"}, \"base\": {\"ref\": \"main\"}}"
  echo "$j" > "$(fx repos/o/r/pulls/5)"
  echo "[$j]" > "$(fx "repos/o/r/pulls?head=o:$BR&base=main&state=all&per_page=10")"
}
runs() {  # wf id:status:conclusion:tree ... (also the promotion window: the newest 50, and live manifests)
  local wf=$1 j='{"workflow_runs": [' w='{"workflow_runs": [' sep=""; shift
  for r in "$@"; do IFS=: read -r id st co tr <<< "$r"
    j="$j$sep{\"id\": $id, \"status\": \"$st\", \"conclusion\": \"$co\", \"head_commit\": {\"tree_id\": \"$tr\"}}"; w="$w$sep{\"id\": $id}"; sep=,
    manifest "$id" false; done
  echo "$j]}" > "$(fx "repos/o/r/actions/workflows/$wf/runs?event=workflow_dispatch&branch=$BR&per_page=100")"
  echo "$w]}" > "$(fx "repos/o/r/actions/workflows/$wf/runs?event=workflow_dispatch&status=completed&per_page=50")"
}
manifest() { echo "{\"artifacts\": [{\"name\": \"release-candidate-manifest\", \"expired\": $2}]}" > "$(fx "repos/o/r/actions/runs/$1/artifacts?per_page=100&name=release-candidate-manifest")"; }
jobs() { echo "{\"jobs\": [{\"name\": \"$2\", \"conclusion\": \"$3\"}]}" > "$(fx "repos/o/r/actions/runs/$1/jobs?per_page=100&filter=latest")"; }
events() {  # labelers of release-approved, oldest first, as login[@time] (default 11:00Z)
  local j='[' sep="" a t
  for a in "$@"; do t=${a#*@}; [ "$t" = "$a" ] && t=2026-12-06T11:00:00Z; a=${a%%@*}
    j="$j$sep{\"event\": \"labeled\", \"label\": {\"name\": \"release-approved\"}, \"actor\": {\"login\": \"$a\"}, \"created_at\": \"$t\"}"; sep=,; done
  echo "$j, {\"event\": \"labeled\", \"label\": {\"name\": \"gui-full-test\"}, \"actor\": {\"login\": \"mallory\"}, \"created_at\": \"2026-12-06T12:00:00Z\"}]" > "$(fx "repos/o/r/issues/5/events?per_page=100")"
}
pushes() {  # sha@time ..., newest first (the activity API's order)
  local j='[' sep="" p
  for p in "$@"; do j="$j$sep{\"activity_type\": \"push\", \"after\": \"${p%%@*}\", \"timestamp\": \"${p#*@}\"}"; sep=,; done
  echo "$j]" > "$(fx "repos/o/r/activity?ref=refs/heads/$BR&per_page=100")"
}
tagon() {  # tag commit (annotated)
  echo '{"object": {"type": "tag", "sha": "tagobj9"}}' > "$(fx "repos/o/r/git/ref/tags/$1")"
  echo "{\"object\": {\"type\": \"commit\", \"sha\": \"$2\"}}" > "$(fx repos/o/r/git/tags/tagobj9)"
}
decide() {  # expect-exit expect-result case-name [env...]
  local want_rc=$1 want=$2 name=$3; shift 3
  : > "$F/out"
  env GITHUB_REPOSITORY=o/r GITHUB_OUTPUT="$F/out" GITHUB_STEP_SUMMARY=/dev/null FINISH_MSG="$F/msg" GH_TOKEN=ro \
    RELEASE_OWNER=owner VERSION=$BR TRIGGER=gate RETRY_S=0 POLL_S=1 WAIT_S=2 "$@" \
    bash "$S/release-finish.sh" decide > "$F/log" 2>&1
  local rc=$?
  if [ "$rc" = "$want_rc" ] && { [ -z "$want" ] || grep -qx "result=$want" "$F/out"; }; then ok "decide: $name"; else bad "decide: $name (rc $rc)" "$F/log"; fi
}
o() { grep -qx "$1" "$F/out"; }

fixtures; decide 0 apply "all green, label by the owner, open PR, no tag: merge and tag"
o merge=true && o tagit=true && o "sha=$SHA" && o tag=v$V && o pr=5 && ok "decide: outputs merge, tag, sha, pr" || bad "decide: outputs" "$F/out"
fixtures; decide 0 apply "the PR number given (PR=5)" PR=5
fixtures; decide 1 "" "a version that is no release" VERSION=release/1.2
fixtures; decide 1 "" "RELEASE_OWNER unset fails (never a default owner in the script)" RELEASE_OWNER=
# 1. the PR
fixtures; pr open "" '[{"name": "release-approved"}]' evil/fork; decide 1 "" "a fork's PR never"
grep -q "comes from .evil/fork." "$F/msg" && ok "decide: the fork is named" || bad "decide: fork msg" "$F/msg"
fixtures; pr open "" '[{"name": "release-approved"}]' o/r release/9.9.9; decide 1 "" "PR #5 with another head branch (PR given)" PR=5
fixtures; pr closed "" '[{"name": "release-approved"}]'; decide 1 "" "closed without a merge"
fixtures; rm "$(fx "repos/o/r/pulls?head=o:$BR&base=main&state=all&per_page=10")"; echo '[]' > "$(fx "repos/o/r/pulls?head=o:$BR&base=main&state=all&per_page=10")"
decide 1 "" "no PR from the release branch"
fixtures; touch "$F/$(key repos/o/r/pulls/5).fail"; decide 1 "" "PR unreadable (API error) fails" PR=5
# 2. version
fixtures; CMV=1.2.2 fixtures; decide 1 "" "the head names another version"
# 3. candidates
fixtures; runs windows.yml "12:completed:success:dddddddddddddddddddddddddddddddddddddddd"
decide 1 "" "gate trigger: windows candidate of another tree only: fail"
fixtures; runs windows.yml "12:completed:success:dddddddddddddddddddddddddddddddddddddddd"
decide 0 not-ready "dispatch (the label's relay): a candidate missing: not ready (the gate finishes it)" TRIGGER=dispatch
fixtures; runs ci.yml "11:completed:failure:$TREE"
decide 1 "" "a red ci.yml candidate, none green or running: fail at once"
fixtures; runs ci.yml "10:completed:failure:$TREE" "11:completed:success:$TREE"
decide 0 apply "an older red run and a green one of the tree: green counts"
fixtures; runs ci.yml "11:completed:success:$TREE"; jobs 11 "release candidate" skipped
decide 1 "" "run green but its release candidate job skipped (not a candidate): no candidate"
fixtures; jobs 13 "gui release gate" skipped
decide 1 "" "gui-matrix run without the gate job (not candidate=true): fail"
fixtures; runs ci.yml "11:in_progress::$TREE"
decide 1 "" "gate trigger: ci.yml still running past WAIT_S: fail naming it"
grep -q 'not all green' "$F/msg" && ok "decide: the reason is written for the PR comment" || bad "decide: reason file" "$F/msg"
fixtures; runs ci.yml "11:in_progress::$TREE"
( sleep 1; runs ci.yml "11:completed:success:$TREE" ) &
decide 0 apply "gate trigger: ci.yml finishes green during the wait: apply" WAIT_S=10
wait
fixtures; runs ci.yml "11:in_progress::$TREE"; decide 0 not-ready "dispatch: a candidate still running: not ready, no wait" TRIGGER=dispatch WAIT_S=100
fixtures; touch "$F/$(key "repos/o/r/actions/workflows/windows.yml/runs?event=workflow_dispatch&branch=$BR&per_page=100").fail"
decide 1 "" "candidates: API error is unknown, never absent: fail" TRIGGER=dispatch
grep -q "did not answer (unknown, not absent)" "$F/msg" && ok "decide: the API error is named as unknown (a label trigger would say not-ready for absent)" || bad "decide: unknown msg" "$F/msg"
fixtures; touch "$F/$(key "repos/o/r/actions/runs/13/jobs?per_page=100&filter=latest").fail"
decide 1 "" "jobs list API error: fail" TRIGGER=dispatch
grep -q "unknown, not absent" "$F/msg" && ok "decide: jobs API error is unknown" || bad "decide: jobs unknown msg" "$F/msg"
# 4. tag state, idempotency
fixtures; tagon v$V "$SHA"; decide 0 apply "tag already on the commit, PR open: merge only"
o merge=true && o tagit=false && ok "decide: merge only" || bad "decide: merge only" "$F/out"
fixtures; pr closed 2026-12-07T00:00:00Z '[{"name": "release-approved"}]'; decide 0 apply "merged by hand, no tag: tag only"
o merge=false && o tagit=true && ok "decide: tag only" || bad "decide: tag only" "$F/out"
fixtures; pr closed 2026-12-07T00:00:00Z '[]'; tagon v$V "$SHA"; decide 0 noop "merged and tagged on the commit: noop, label or not"
fixtures; tagon v$V "$SHA2"; decide 1 "" "tag on another commit: fail, never moved"
grep -q 'never moved' "$F/msg" && ok "decide: says the tag is never moved" || bad "decide: never moved msg" "$F/msg"
fixtures; touch "$F/$(key repos/o/r/git/ref/tags/v$V).fail"; decide 1 "" "tag lookup API error: fail (not absent)"
fixtures; echo "{\"object\": {\"type\": \"commit\", \"sha\": \"$SHA\"}}" > "$(fx repos/o/r/git/ref/tags/v$V)"
pr closed 2026-12-07T00:00:00Z '[]'; decide 1 "" "a lightweight tag on the commit: fail (the citation needs an annotated tag)"
# 5. label
fixtures; pr open "" '[]'; decide 0 not-ready "no release-approved label: waits for the owner"
fixtures; events mallory; decide 0 not-ready "label added by someone else: does not count"
fixtures; events owner@2026-12-06T11:00:00Z mallory@2026-12-06T11:30:00Z; decide 0 not-ready "re-added by someone else last: does not count"
fixtures; events mallory@2026-12-06T11:00:00Z owner@2026-12-06T11:30:00Z; decide 0 apply "re-added by the owner last: counts"
fixtures; touch "$F/$(key "repos/o/r/issues/5/events?per_page=100").fail"; decide 1 "" "events API error: fail"
fixtures; pushes "$SHA@2026-12-06T11:30:00Z" "$SHA2@2026-12-06T10:00:00Z"
decide 0 not-ready "OK given before the head was pushed (tree changed after it): not ready"
grep -q "predates the push of the head" "$F/comments" && grep -q "@owner" "$F/comments" && ok "decide: a stale label is commented, mentioning the owner" || bad "decide: stale comment" "$F/log"
fixtures; pushes "$SHA@2026-12-06T11:30:00Z"; events owner@2026-12-06T09:00:00Z owner@2026-12-06T12:00:00Z
decide 0 apply "label re-applied after the push: counts"
fixtures; pushes "$SHA@2026-12-06T12:00:00Z" "$SHA2@2026-12-06T11:00:00Z" "$SHA@2026-12-06T10:00:00Z"; events owner@2026-12-06T11:30:00Z
decide 0 not-ready "head moved away and back (force push) after the OK: the newest push counts"
fixtures; pushes "$SHA2@2026-12-06T10:00:00Z"; decide 1 "" "no push of the head in the activity: fail (cannot tell)"
fixtures; touch "$F/$(key "repos/o/r/activity?ref=refs/heads/$BR&per_page=100").fail"; decide 1 "" "activity API error: fail"
fixtures; pushes "$SHA@2026-12-06T11:30:00Z"; decide 0 dry-run "dry run: a stale label is reported, no comment" DRY_RUN=true
grep -q "would stop here: label release-approved (2026-12-06T11:00:00Z) predates" "$F/log" && [ ! -e "$F/comments" ] && ok "decide: dry run reports the stale label without commenting" || bad "decide: dry stale" "$F/log"
# dry run
fixtures; decide 0 dry-run "dry run: everything green reports, changes nothing" DRY_RUN=true
fixtures; pr closed 2026-12-07T00:00:00Z '[]'; tagon v$V "$SHA"
decide 0 dry-run "dry run with a tag override on a finished release: would tag" DRY_RUN=true TAG_OVERRIDE=v$V-rehearsal
grep -q "would tag v$V-rehearsal" "$F/log" && grep -q 'would stop here: label' "$F/log" && ok "decide: dry run names the tag and the missing label" || bad "decide: dry-run text" "$F/log"
fixtures; decide 1 "" "tag override outside a dry run: refused" TAG_OVERRIDE=v9
# candidates the tag run could not promote
fixtures; manifest 11 true; decide 1 "" "ci.yml candidate whose manifest expired: unpromotable, fail"
grep -q unpromotable "$F/msg" && ok "decide: says why (unpromotable)" || bad "decide: unpromotable msg" "$F/msg"
fixtures; echo '{"workflow_runs": [{"id": 99}]}' > "$(fx "repos/o/r/actions/workflows/windows.yml/runs?event=workflow_dispatch&status=completed&per_page=50")"
decide 1 "" "windows candidate outside the newest 50 dispatch runs: fail"
fixtures; jq '.labels = [{"name": "hold,release-approved,manual"}]' "$(fx repos/o/r/pulls/5)" > "$F/p" && mv "$F/p" "$(fx repos/o/r/pulls/5)"
decide 0 not-ready "a label merely containing release-approved does not count" PR=5
fixtures; events owner@2026-12-06T11:00:00Z mallory@2026-12-06T12:00:00Z
jq 'reverse' "$(fx "repos/o/r/issues/5/events?per_page=100")" > "$F/e" && mv "$F/e" "$(fx "repos/o/r/issues/5/events?per_page=100")"
decide 0 not-ready "events newest-first: still the newest labeler (by time) decides"
n_dec=$n
w=0; for d in "$W"/f*; do [ -s "$d/merges" ] && w=1; [ -s "$d/git" ] && w=1; done
[ $w = 0 ] && ok "decide never merges or tags (any of $n_dec fixtures)" || bad "decide wrote"

# ------------------------------------------------------------------ apply
apply() {  # expect-exit case-name [env...]
  local want_rc=$1 name=$2; shift 2
  env GITHUB_REPOSITORY=o/r GITHUB_STEP_SUMMARY="$F/sum" FINISH_MSG="$F/msg" GH_TOKEN=ro RELEASE_OWNER=owner GIT=fakegit RETRY_S=0 \
    PR=5 SHA=$SHA TAG=v$V VERSION=$V "$@" bash "$S/release-finish.sh" apply > "$F/log" 2>&1
  local rc=$?
  [ "$rc" = "$want_rc" ] && ok "apply: $name" || bad "apply: $name (rc $rc)" "$F/log"
}
fixtures; apply 0 "no RELEASE_TOKEN: comments the commands, exits 0" RELEASE_TOKEN=
grep -q "set RELEASE_TOKEN or tag by hand" "$F/comments" && grep -q "@owner" "$F/comments" \
  && grep -qF "gh pr merge 5 -R o/r --merge --match-head-commit $SHA && git fetch origin && git tag -a v$V -m \"FASTag $V\" $SHA && git push origin v$V" "$F/comments" \
  && [ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ok "apply: one chained command line, nothing merged or pushed" || bad "apply: no-token comment" "$F/comments"
grep -qF "git push origin v$V" "$F/sum" && ok "apply: the commands are in the job summary too" || bad "apply: summary" "$F/sum"
fixtures; mkdir -p "$W/nocomment"; cat > "$W/nocomment/gh" <<'SH'
#!/usr/bin/env bash
case " $* " in *" -X POST repos/"*"/comments "*) echo "HTTP 403" >&2; exit 1;; esac
exec "$(dirname "$0")/../bin/gh" "$@"
SH
chmod +x "$W/nocomment/gh"
PATH="$W/nocomment:$PATH" apply 1 "no RELEASE_TOKEN and the comment fails: red (the owner would hear nothing)" RELEASE_TOKEN=
fixtures; apply 0 "merge and tag with RELEASE_TOKEN" RELEASE_TOKEN=pat
grep -q "pr merge 5 -R o/r --merge --match-head-commit $SHA token=pat" "$F/merges" && ok "apply: merged with the PAT and --match-head-commit" || bad "apply: merge call" "$F/merges"
grep -q "tag -a v$V -m FASTag $V $SHA" "$F/git" && grep -q "push -q https://github.com/o/r.git refs/tags/v$V" "$F/git" \
  && ok "apply: annotated tag on the commit, pushed" || bad "apply: git calls" "$F/git"
sed 's/ auth=.*$//' "$F/git" > "$F/argv"
! grep -q pat "$F/argv" && ! grep -q "$(printf 'x-access-token:pat' | base64)" "$F/argv" && grep -q "auth=AUTHORIZATION: basic $(printf 'x-access-token:pat' | base64)" "$F/git" \
  && ok "apply: the PAT goes through the environment, never argv or a URL" || bad "apply: token placement" "$F/git"
grep -q "tag v$V on" "$F/comments" && grep -q "token=ro" "$F/comments" && ok "apply: success comment with the workflow's token" || bad "apply: success comment" "$F/comments"
fixtures; touch "$F/merge.fail"; apply 1 "merge refused (head moved, conflict): fail, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/git" ] && ok "apply: no tag after a failed merge" || bad "apply: tagged after failed merge" "$F/git"
fixtures; echo "$SHA2" > "$F/merged.head"; apply 1 "gh merge 'succeeds' but the PR was merged with another head: fail, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/git" ] && grep -q "after the merge" "$F/msg" && ok "apply: verifies what was merged before tagging" || bad "apply: merged-head check" "$F/msg"
fixtures; pr open "" '[]'; apply 0 "label withdrawn after decide: stops before merging" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -q "stopped before merging" "$F/comments" && ok "apply: re-check stops on a withdrawn label, says so" || bad "apply: withdrawn" "$F/log"
fixtures; jq '.base.ref = "other"' "$(fx repos/o/r/pulls/5)" > "$F/p" && mv "$F/p" "$(fx repos/o/r/pulls/5)"; apply 1 "PR retargeted to another base after decide: fail" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && ok "apply: no merge into another base" || bad "apply: merged into other base"
fixtures; pr closed 2026-12-07T00:00:00Z '[{"name": "release-approved"}]'; apply 0 "merged meanwhile: tag only" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && grep -q "push -q" "$F/git" && ok "apply: tag only does not merge" || bad "apply: merged" "$F/log"
fixtures; pr closed 2026-12-07T00:00:00Z '[{"name": "release-approved"}]'; tagon v$V "$SHA"; apply 0 "finished meanwhile by another run: no-op" RELEASE_TOKEN=pat
[ ! -e "$F/git" ] && [ ! -e "$F/comments" ] && ok "apply: no second push, no comment" || bad "apply: pushed again" "$F/log"
fixtures; tagon v$V "$SHA2"; apply 1 "tag appeared meanwhile on another commit: fail before merging" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && ok "apply: no merge when the tag is taken" || bad "apply: merged although tag conflict"
fixtures; pr closed 2026-12-07T00:00:00Z '[{"name": "release-approved"}]'; touch "$F/push.fail"; apply 1 "push refused: fail" RELEASE_TOKEN=pat
fixtures; apply 1 "apply refuses a tag that is not vVERSION" RELEASE_TOKEN=pat TAG=v9.9.9

echo "release_finish_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
