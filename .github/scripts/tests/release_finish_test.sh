#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# release-finish.sh (decide, apply) against written API responses (stub-gh):
# the server-side check of the three candidates, the owner's label and the
# idempotent merge/tag decision. Each case states what must be decided.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/.."
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"; cp "$HERE/stub-gh" "$W/bin/stub-gh"; cp "$HERE/stub-curl" "$W/bin/curl"; chmod +x "$W/bin/stub-gh" "$W/bin/curl"
# gh: pr merge, comments and the token's user are recorded here; the rest is stub-gh. A merge is refused as gh
# refuses it with the owner's (admin) token: when the PR's merge state is blocked (gh's own check; on unknown it
# sends the merge, and main's rules do not bind admins), and for the next N tries in $F/merge.refuse (a check
# that restarted). Each merge records the merge state it was sent at. Any other API call with the PAT: $F/patapi.
cat > "$W/bin/gh" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
case "$1 $2" in
  "pr merge") p="$F/repos_o_r_pulls_5.json"; ms=$(jq -r .mergeable_state "$p")
    echo "$* token=$GH_TOKEN state=$ms" >> "$F/merges"; [ -f "$F/merge.fail" ] && { echo "merge conflict" >&2; exit 1; }
    r=$(cat "$F/merge.refuse" 2>/dev/null || echo 0)
    if [ "$r" -gt 0 ] || [ "$ms" = blocked ]; then
      [ "$r" -gt 0 ] && echo $((r - 1)) > "$F/merge.refuse"
      printf 'X Pull request o/r#5 is not mergeable: the base branch policy prohibits the merge.\nTo have the pull request merged after all the requirements have been met, add the `--auto` flag.\nTo use administrator privileges to immediately merge the pull request, add the `--admin` flag.\n' >&2; exit 1
    fi
    # The PR is merged (with the head in $F/merged.head, if any: gh reports success for an already merged PR).
    h=$(cat "$F/merged.head" 2>/dev/null || jq -r .head.sha "$p")
    jq --arg h "$h" '.state = "closed" | .merged_at = "2026-12-07T01:00:00Z" | .head.sha = $h' "$p" > "$p.t" && mv "$p.t" "$p"; exit 0;;
esac
case " $* " in
  *" -X POST repos/"*"/comments "*) shift 3; echo "$* token=$GH_TOKEN" >> "$F/comments"; echo https://c; exit 0;;
  *" user "*) echo "{\"login\":\"owner\",\"id\":7,\"name\":\"Owner\"} token=$GH_TOKEN" >> "$F/users"; echo "owner 7 Owner"; exit 0;;
esac
[ "$1" = api ] && [ "${GH_TOKEN:-}" = pat ] && echo "$*" >> "$F/patapi"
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
     echo '{"object": {"type": "tag", "sha": "ffffffffffffffffffffffffffffffffffffffff"}}' > "$F/repos_o_r_git_ref_tags_$t.json"
     echo "{\"object\": {\"type\": \"commit\", \"sha\": \"$(cat "$F/fetched")\"}}" > "$F/repos_o_r_git_tags_ffffffffffffffffffffffffffffffffffffffff.json";;
esac
exit 0
SH
# The tag run's lookups (release-candidate.sh in check mode, wait-release-gates.sh gui): answered from
# $F/rc.<workflow> ("<exit> [run]") and $F/gui.check ("0 <run>" | none | going); without that file the real script
# runs (the integration cases below). Every call is recorded in $F/lookups.
cat > "$W/bin/fake-rc" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
m=${RC_META:-}; echo "$RC_WORKFLOW sha=$GITHUB_SHA v=$VERSION meta=${m//$'\n'/,} check=${RC_CHECK_ONLY:-}" >> "$F/lookups"
[ -f "$F/rc.$RC_WORKFLOW" ] || exec bash "$REAL_RC" "$@"
read -r code run < "$F/rc.$RC_WORKFLOW"
if [ "$code" = 0 ]; then printf 'promote=true\nrun_id=%s\n' "$run" >> "$GITHUB_OUTPUT"; else echo "reason=fake $code" >> "$GITHUB_OUTPUT"; fi
echo "fake lookup of $RC_WORKFLOW: exit $code"; exit "$code"
SH
cat > "$W/bin/fake-gui" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
echo "gui $* sha=$GITHUB_SHA" >> "$F/lookups"
[ -f "$F/gui.check" ] || exec bash "$REAL_GUI" "$@"
read -r a b < "$F/gui.check"
case "$a" in
  0) echo "run=$b" >> "$GITHUB_OUTPUT"; echo "fake gui gate: run $b"; exit 0 ;;
  none) echo "::error::no gui-matrix.yml candidate run (...) passed on tree x of v, and none is running: not publishing"; exit 1 ;;
  unknown) echo "::error::gui gate: the gui-matrix.yml runs could not be listed (GitHub API: 502), 1 polls in a row; not known whether the GUI matrix passed on tree x: not publishing"; exit 1 ;;
  *) echo "::error::no gui-matrix.yml run of tree x passed within 0 s; the release stays a draft"; exit 1 ;;
esac
SH
# sleep: sleeps; a sleep of 1 s or more is counted in $F/sleeps, and after the K-th one $F/at.K runs (later, below):
# the world changes between the finisher's looks, however many reads a look or a decision makes.
REAL_SLEEP=$(command -v sleep); export REAL_SLEEP
cat > "$W/bin/sleep" <<'SH'
#!/usr/bin/env bash
"$REAL_SLEEP" "$@" || exit
F=${GH_FIXTURES:-}; [ -n "$F" ] && [ "${1:-0}" != 0 ] || exit 0
k=$(( $(cat "$F/sleeps" 2>/dev/null || echo 0) + 1 )); echo "$k" > "$F/sleeps"
[ ! -f "$F/at.$k" ] || bash "$F/at.$k"
SH
chmod +x "$W/bin/gh" "$W/bin/fakegit" "$W/bin/fake-rc" "$W/bin/fake-gui" "$W/bin/sleep"
export RC_SCRIPT="$W/bin/fake-rc" GUI_SCRIPT="$W/bin/fake-gui" REAL_RC="$S/release-candidate.sh" REAL_GUI="$S/wait-release-gates.sh"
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
# release-approved added by owner, no tag; main requires merge gate
# (linux-x64) and (gui) by branch protection and (windows-x64) by a ruleset,
# each passed on SHA (newest: a candidate's skipped one), GitHub's merge state
# clean.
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
  echo "0 11" > "$F/rc.ci.yml"; echo "0 12" > "$F/rc.windows.yml"; echo "0 13" > "$F/gui.check"
  echo '{"name": "main", "protection": {"enabled": true, "required_status_checks": {"enforcement_level": "non_admins",
    "contexts": ["merge gate (linux-x64)", "merge gate (gui)"],
    "checks": [{"context": "merge gate (linux-x64)", "app_id": 15368}, {"context": "merge gate (gui)", "app_id": 15368}]}}}' > "$(fx repos/o/r/branches/main)"
  echo '[{"type": "required_status_checks", "parameters": {"required_status_checks": [{"context": "merge gate (windows-x64)"}]}}]' > "$(fx repos/o/r/rules/branches/main)"
  for c in "merge gate (linux-x64)" "merge gate (windows-x64)" "merge gate (gui)"; do cr 1:completed:success 2:completed:skipped > "$(crfx "$c")"; done
}
# The check runs of NAME on SHA (the finisher asks for each required check by name).
crfx() { fx "repos/o/r/commits/$SHA/check-runs?check_name=$(jq -rn --arg n "$1" '$n | @uri')&filter=latest&per_page=100"; }
cr() {  # id:status[:conclusion[:check suite]] ... -> a check-runs answer
  local j='{"check_runs": [' sep="" c id st co su
  for c in "$@"; do IFS=: read -r id st co su <<< "$c"
    j="$j$sep{\"id\": $id, \"status\": \"$st\", \"conclusion\": $([ -n "$co" ] && echo "\"$co\"" || echo null), \"html_url\": \"https://g/job/$id\"$([ -n "$su" ] && echo ", \"check_suite\": {\"id\": $su}")}"; sep=,; done
  echo "$j], \"total_count\": $#}"
}
nxt() { echo "${1%.json}.then.json"; }   # the next answer of a fixture (stub-gh: one answer per call)
# later K FILE: FILE becomes stdin's answer after the K-th sleep (between two looks; reads do not move it).
later() { local c; c=$(mktemp "$F/later.XXXXXX"); cat > "$c"; printf 'cp %q %q\n' "$c" "$2" >> "$F/at.$1"; }
pr() {  # state merged_at labels [head-repo head-ref]
  local j
  j="{\"number\": 5, \"state\": \"$1\", \"merged_at\": $([ -n "$2" ] && echo "\"$2\"" || echo null), \"labels\": $3, \"mergeable_state\": \"clean\",
     \"head\": {\"repo\": {\"full_name\": \"${4:-o/r}\"}, \"ref\": \"${5:-$BR}\", \"sha\": \"$SHA\"}, \"base\": {\"ref\": \"main\"}}"
  echo "$j" > "$(fx repos/o/r/pulls/5)"
  echo "[$j]" > "$(fx "repos/o/r/pulls?head=o:$BR&base=main&state=all&per_page=10")"
}
runs() {  # wf id:status:conclusion:tree ... (the release branch's dispatch runs)
  local wf=$1 j='{"workflow_runs": [' sep=""; shift
  for r in "$@"; do IFS=: read -r id st co tr <<< "$r"
    j="$j$sep{\"id\": $id, \"status\": \"$st\", \"conclusion\": \"$co\", \"head_commit\": {\"tree_id\": \"$tr\"}}"; sep=,; done
  echo "$j]}" > "$(fx "repos/o/r/actions/workflows/$wf/runs?event=workflow_dispatch&branch=$BR&per_page=100")"
}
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
  echo '{"object": {"type": "tag", "sha": "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee"}}' > "$(fx "repos/o/r/git/ref/tags/$1")"
  echo "{\"object\": {\"type\": \"commit\", \"sha\": \"$2\"}}" > "$(fx repos/o/r/git/tags/eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee)"
}
decide() {  # expect-exit expect-result case-name [env...]
  local want_rc=$1 want=$2 name=$3; shift 3
  : > "$F/out"; : > "$F/lookups"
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
fixtures; echo 1 > "$F/rc.ci.yml"; decide 1 "" "ci.yml: the tag run's lookup takes no candidate (manifest expired, ...): unpromotable, fail"
grep -q unpromotable "$F/msg" && grep -q "fake lookup of ci.yml: exit 1" "$F/log" && ok "decide: says why (unpromotable; the lookup's last line in the log)" || bad "decide: unpromotable msg" "$F/log"
fixtures; echo 1 > "$F/rc.windows.yml"; decide 1 "" "windows.yml: the tag run's lookup takes no candidate: fail"
# 2026-12-08: the tag run's own lookups decide promotability (the newest-50 copy could say "unpromotable" for a
# candidate the tag run takes by head_sha).
fixtures; decide 0 apply "the lookups are asked with the head commit, the version, ci.yml's RC_META, check mode"
grep -qx "ci.yml sha=$SHA v=$V meta=macos_signed=true check=1" "$F/lookups" && grep -qx "windows.yml sha=$SHA v=$V meta=windows_signing_policy=none,windows_signer=none check=1" "$F/lookups" \
  && grep -q "^gui gui v$V .*/gui 0 sha=$SHA\$" "$F/lookups" && ok "decide: lookup arguments" || bad "decide: lookup arguments" "$F/lookups"
grep -q '^          RC_META: macos_signed=true$' "$S/../workflows/ci.yml" \
  && ok "decide: ci.yml's tag run still asks with RC_META macos_signed=true (the finisher's copy)" || bad "decide: ci.yml RC_META drifted"
fixtures; echo "0 9" > "$F/rc.ci.yml"; decide 0 apply "the lookup takes an older run of the tree than the branch's newest green one"
grep -q 'ci.yml "release candidate" of tree .*: passed in run 9$' "$F/log" && ok "decide: names the run the tag will promote" || bad "decide: promoted run named" "$F/log"
fixtures; echo 2 > "$F/rc.windows.yml"; decide 1 "" "the lookup cannot tell (API error): unknown, fail (rerun)"
grep -q "unknown, not absent" "$F/msg" && ok "decide: ... named unknown" || bad "decide: lookup unknown msg" "$F/msg"
fixtures; echo 3 > "$F/rc.ci.yml"; decide 0 not-ready "dispatch: the lookup waits on a run of the tree still going: not ready" TRIGGER=dispatch
fixtures; echo 3 > "$F/rc.ci.yml"; decide 1 "" "gate: a run of the tree still going past WAIT_S: fail"
fixtures; echo 3 > "$F/rc.ci.yml"; ( sleep 1; echo "0 11" > "$F/rc.ci.yml" ) &
decide 0 apply "gate: the lookup turns promotable during the wait: apply" WAIT_S=10
wait
# windows.yml's tag run asks its lookup with signing policy none and signer none (kimi diff review: the finisher
# left the policy out). The finisher asks the same; this fails if windows.yml grows a signing path again (then the
# finisher must derive it as windows.yml does). Holds with SignPath's empty slug (until #336) and without SignPath.
WY="$S/../workflows/windows.yml"
grep -qF "RC_META=\$(printf 'windows_signing_policy=%s\nwindows_signer=%s' \"\$policy\" \"\$signer\")" "$WY" \
  && grep -Eq '^ +policy=none$' "$WY" && grep -Eq '^ +signer=none' "$WY" \
  && { ! grep -Eq '^  SIGNPATH_PROJECT_SLUG:' "$WY" || grep -Eq "^  SIGNPATH_PROJECT_SLUG: ''$" "$WY"; } \
  && ok "decide: windows.yml's tag run still asks with policy none, signer none (no signing path)" \
  || bad "decide: windows.yml's signing policy changed: release-finish.sh's WIN_META must follow it"
fixtures; echo unknown > "$F/gui.check"; decide 1 "" "GUI receipt lookup: an API error is unknown (fail, rerun), not pending" TRIGGER=dispatch
grep -q "unknown, not absent" "$F/msg" && ok "decide: ... named unknown" || bad "decide: gui unknown" "$F/log"
fixtures; echo none > "$F/gui.check"; decide 1 "" "GUI gate green but the publisher's receipt lookup takes no run: unpromotable, fail"
grep -q unpromotable "$F/msg" && ok "decide: ... (unpromotable)" || bad "decide: gui unpromotable" "$F/msg"
fixtures; echo going > "$F/gui.check"; decide 0 not-ready "GUI receipt lookup cannot tell yet: not ready (dispatch)" TRIGGER=dispatch
fixtures; echo "0 77" > "$F/gui.check"; decide 0 apply "the GUI run the publisher takes is named"
grep -q 'gui-matrix.yml "gui release gate" of tree .*: passed in run 77$' "$F/log" && ok "decide: ... run 77" || bad "decide: gui run named" "$F/log"
# Empty or odd 200 bodies are unknown, never absent/red (#323 review leftovers).
fixtures; touch "$F/$(key "repos/o/r/actions/workflows/ci.yml/runs?event=workflow_dispatch&branch=$BR&per_page=100").empty"
decide 1 "" "an empty 200 run list is unknown, not absent" TRIGGER=dispatch
grep -q "unknown, not absent" "$F/msg" && ok "decide: ... named" || bad "decide: empty run list" "$F/msg"
fixtures; touch "$F/$(key "repos/o/r/actions/runs/11/jobs?per_page=100&filter=latest").empty"
decide 1 "" "an empty 200 jobs body is unknown, not red" TRIGGER=dispatch
grep -q "unknown, not absent" "$F/msg" && ok "decide: ... named" || bad "decide: empty jobs" "$F/msg"
fixtures; echo '{"jobs": [{"name": "release candidate", "conclusion": "success"}, {"name": "release candidate", "conclusion": "failure"}]}' > "$(fx "repos/o/r/actions/runs/11/jobs?per_page=100&filter=latest")"
decide 1 "" "two jobs of the name, one failed: not passed"
fixtures; touch "$F/$(key repos/o/r/git/ref/tags/v$V).empty"; decide 1 "" "an empty 200 tag ref is unknown, never 'no tag'"
grep -q "cannot read tag v$V" "$F/msg" && ok "decide: ... named" || bad "decide: empty tag ref" "$F/msg"
fixtures; echo '{"object": {"type": "tag", "sha": "nothex"}}' > "$(fx repos/o/r/git/ref/tags/v$V)"; decide 1 "" "an odd tag ref answer is unknown"
fixtures; echo '{"object": {"type": "tag", "sha": "9999999999999999999999999999999999999999"}}' > "$(fx repos/o/r/git/ref/tags/v$V)"
decide 1 "" "a 404 while peeling an existing tag is unknown, never absent"
# Integration: the real release-candidate.sh (check mode) and the real GUI gate lookup behind the finisher.
PYB=$(command -v python3)
realrc() {  # a promotable ci.yml candidate run 11 of TREE at SHA, for the real release-candidate.sh (A1 expired: $1=true)
  rm -f "$F/rc.ci.yml"
  local M="$F/m"; mkdir -p "$M/A1" "$F/artids"
  echo deb > "$M/A1/x.deb"
  "$PYB" "$S/rc-manifest.py" part --job gui-linux --artifact A1 --group linux-x64 --runner github-hosted --out "$M/p1.json" "fastag-gui_${V}_amd64.deb=$M/A1/x.deb" > /dev/null
  "$PYB" "$S/rc-manifest.py" merge --out "$M/m.json" --meta tree=$TREE --meta version=$V --meta run_id=11 --meta workflow_id=71 --meta run_attempt=1 \
    --meta macos_signed=true "$M/p1.json" > /dev/null
  mkdir -p "$F/artifacts/11/release-candidate-manifest"; cp "$M/m.json" "$F/artifacts/11/release-candidate-manifest/manifest.json"
  echo '{"id": 71}' > "$(fx repos/o/r/actions/workflows/ci.yml)"
  echo "{\"workflow_runs\": [{\"id\": 11, \"head_commit\": {\"tree_id\": \"$TREE\"}}]}" > "$(fx "repos/o/r/actions/workflows/71/runs?event=workflow_dispatch&head_sha=$SHA&per_page=100")"
  echo '{"workflow_runs": []}' > "$(fx "repos/o/r/actions/workflows/71/runs?event=workflow_dispatch&per_page=100")"
  echo "{\"id\": 11, \"run_attempt\": 1, \"status\": \"completed\", \"head_branch\": \"$BR\", \"head_sha\": \"$SHA\", \"head_commit\": {\"tree_id\": \"$TREE\"}}" > "$(fx repos/o/r/actions/runs/11)"
  echo '{"jobs": [{"name": "release candidate", "conclusion": "success"}]}' > "$(fx "repos/o/r/actions/runs/11/attempts/1/jobs?per_page=100")"
  echo '{"jobs": [{"name": "release candidate", "labels": ["ubuntu-24.04"]}], "total_count": 1}' > "$(fx "repos/o/r/actions/runs/11/jobs?filter=all&per_page=100")"
  echo "{\"artifacts\": [{\"id\": 111, \"name\": \"release-candidate-manifest\", \"expired\": false}, {\"id\": 112, \"name\": \"A1\", \"expired\": ${1:-false}}]}" > "$(fx "repos/o/r/actions/runs/11/artifacts?per_page=100")"
  echo "11/release-candidate-manifest" > "$F/artids/111"
}
fixtures; realrc; decide 0 apply "integration: the real release-candidate.sh promotes ci.yml's candidate (check mode)" RC_LOOKUP_WAIT=0
grep -q "ci.yml: the tag run's lookup: Promotion check: tree .*candidate run 11 " "$F/log" && ok "decide: ... its own log line" || bad "decide: real rc log" "$F/log"
fixtures; realrc true; decide 1 "" "integration: the real release-candidate.sh: a payload expired: unpromotable" RC_LOOKUP_WAIT=0
grep -q unpromotable "$F/msg" && ok "decide: ... named" || bad "decide: real rc expired" "$F/log"
realgui() {  # gui-matrix.yml run 13 of TREE at SHA with its receipt (the receipt names attempt ${1:-1})
  rm -f "$F/gui.check"; mkdir -p "$F/artids" "$F/artifacts/13/gui-release-gate"
  echo "{\"workflow_runs\": [{\"id\": 13, \"run_attempt\": 1, \"status\": \"completed\", \"conclusion\": \"success\", \"head_sha\": \"$SHA\"}]}" > "$(fx "repos/o/r/actions/workflows/gui-matrix.yml/runs?event=workflow_dispatch&per_page=100")"
  echo '{"jobs": [{"name": "gui release gate", "conclusion": "success"}]}' > "$(fx "repos/o/r/actions/runs/13/attempts/1/jobs?per_page=100")"
  echo '{"artifacts": [{"id": 131, "name": "gui-release-gate", "expired": false}]}' > "$(fx "repos/o/r/actions/runs/13/artifacts?per_page=100")"
  echo "13/gui-release-gate" > "$F/artids/131"
  echo "{\"tree\": \"$TREE\", \"commit\": \"$SHA\", \"cli_sha\": \"$SHA\", \"run\": 13, \"run_attempt\": ${1:-1}}" > "$F/artifacts/13/gui-release-gate/gates.json"
}
fixtures; realgui; decide 0 apply "integration: the real GUI gate lookup takes run 13's receipt"
fixtures; realgui; touch "$F/$(key "repos/o/r/actions/workflows/gui-matrix.yml/runs?event=workflow_dispatch&per_page=100").fail"
decide 1 "" "integration: the real GUI lookup's API error is unknown, fail" TRIGGER=dispatch
grep -q "unknown, not absent" "$F/msg" && ok "decide: ... named unknown" || bad "decide: real gui unknown" "$F/log"
fixtures; realgui 2; decide 1 "" "integration: a GUI receipt naming another attempt is not taken: unpromotable, fail"
grep -q unpromotable "$F/msg" && ok "decide: ... named" || bad "decide: real gui other attempt" "$F/log"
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
    MERGE_POLL_S=1 MERGE_WAIT_S=4 PR=5 SHA=$SHA TAG=v$V VERSION=$V "$@" bash "$S/release-finish.sh" apply > "$F/log" 2>&1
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
grep -q "required checks of main: merge gate (gui), merge gate (linux-x64), merge gate (windows-x64)$" "$F/log" && ! grep -q "waiting to merge" "$F/log" \
  && [ "$(grep -c . "$F/merges")" = 1 ] && ok "apply: required checks from branch protection and rulesets, all passed: merges at once" || bad "apply: required checks" "$F/log"
[ ! -e "$F/patapi" ] && ok "apply: every read with the workflow's token (RELEASE_TOKEN: merge, tag, its user)" || bad "apply: PAT used for reads" "$F/patapi"
fixtures; touch "$F/merge.fail"; apply 1 "merge refused (head moved, conflict): fail, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/git" ] && [ "$(grep -c . "$F/merges")" = 1 ] && ok "apply: no tag after a failed merge, no retry of a conflict" || bad "apply: tagged after failed merge" "$F/git"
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

# The wait before the merge. 1.25.0 (run 50250458834): adding the label started a gui-matrix pull_request run on
# the head, GitHub held the merge until its required "merge gate (gui)" passed, and apply failed at once. The world
# changes between looks (later), and gh's merge meets the merge state of that moment: a script that merges early
# is refused (blocked) or merges on the wrong state (unknown), and the case fails on what was merged, not on text.
G="merge gate (gui)"; RUNS="repos/o/r/actions/runs?head_sha=$SHA&per_page=100"; MERGED='.state = "closed" | .merged_at = "2026-12-07T01:00:00Z"'
pfx() { fx repos/o/r/pulls/5; }
pset() { jq "$1" "$(pfx)"; }                            # the PR's answer changed by a jq program (stdout)
pnow() { pset "$1" > "$F/p" && mv "$F/p" "$(pfx)"; }    # ... from now on
# The runs on the head: id:status:event:workflow id:check suite:name ...
hruns() {
  local j='{"workflow_runs": [' sep="" r id st ev wf su nm
  for r in "$@"; do IFS=: read -r id st ev wf su nm <<< "$r"
    j="$j$sep{\"id\": $id, \"name\": \"$nm\", \"event\": \"$ev\", \"status\": \"$st\", \"workflow_id\": $wf, \"check_suite_id\": $su}"; sep=,; done
  echo "$j]}"
}
# The label's gui-matrix run 77 (workflow 3, suite 770), the PR's first gui-matrix run 70 (suite 700) and
# build run 76 (ci.yml, workflow 1, suite 760).
runs77() { hruns "77:$1:pull_request:3:770:gui-matrix" "76:completed:pull_request:1:760:build" "70:completed:pull_request:3:700:gui-matrix"; }
nmerges() { if [ -f "$F/merges" ]; then grep -c . < "$F/merges"; else echo 0; fi; }
fixtures; cr 1:completed:success 3:in_progress > "$(crfx "$G")"; cr 1:completed:success 3:completed:success | later 1 "$(crfx "$G")"
apply 0 "a required check pending, then green: waits, decides again, merges once" RELEASE_TOKEN=pat
[ "$(nmerges)" = 1 ] && grep -q "pending: merge gate (gui) (in_progress)" "$F/log" && grep -Eq "decided again after [0-9]+s: merge true, tag true" "$F/log" \
  && [ "$(grep -c '^ci.yml ' "$F/lookups")" = 2 ] && grep -q "push -q" "$F/git" && ok "apply: ... (one merge, two decisions, tagged)" || bad "apply: pending then green" "$F/log"
[ ! -e "$F/patapi" ] && ok "apply: the wait reads with the workflow's token, never RELEASE_TOKEN" || bad "apply: PAT in the wait" "$F/patapi"
# 1.25.0 itself: GitHub holds the merge (blocked) for four looks while the label's gui-matrix run goes and its gate
# job does not exist yet (the newest gate on the head is a candidate's skipped one).
fixtures; pnow '.mergeable_state = "blocked"'; runs77 in_progress > "$(fx "$RUNS")"
pset '.mergeable_state = "clean"' | later 4 "$(pfx)"; runs77 completed | later 4 "$(fx "$RUNS")"
apply 0 "1.25.0: the label's gui-matrix run holds the merge before its gate job exists (merge state blocked): waits, merges" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(grep -c 'waiting to merge' "$F/log")" = 4 ] && [ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && grep -q "push -q" "$F/git" \
  && grep -q "GitHub's merge state of PR #5: blocked; runs going on the head: gui-matrix (pull_request, run 77)$" "$F/log" \
  && ok "apply: ... held four looks, one merge sent on clean, the run it waits for named" || bad "apply: blocked then clean" "$F/log"
[ "$(grep -c "actions/runs?head_sha=" "$F/calls")" = 1 ] && ok "apply: the runs going on the head are asked for the first message, not on every look" || bad "apply: runs asked per look" "$F/calls"
fixtures; pnow '.mergeable_state = "unknown"'; pset '.mergeable_state = "clean"' | later 2 "$(pfx)"
apply 0 "GitHub's merge state unknown (still computing) for two looks: waits, never sends the merge on it" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && [ "$(grep -c "waiting to merge.*merge state of PR #5: unknown" "$F/log")" = 2 ] \
  && ok "apply: ... (gh would send it, and GitHub does not hold an admin's merge)" || bad "apply: unknown then clean" "$F/log"
fixtures; pnow '.mergeable_state = "blocked"'; echo 0111 > "$F/$(key repos/o/r/pulls/5).failseq"; pset '.mergeable_state = "clean"' | later 1 "$(pfx)"
apply 0 "the PR unreadable on a look (API error): waits, merges only once it reads clean" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && grep -q "merge state of PR #5: unknown; not known: PR #5" "$F/log" \
  && ok "apply: ... (never read as clean)" || bad "apply: PR unreadable" "$F/log"
# The newest gate on the head failed, and the label was added again (a flaky job): the new gui-matrix run's gate
# job appears only after the jobs it needs, so the old failure is the newest for minutes.
fixtures; cr 1:completed:failure:700 > "$(crfx "$G")"; pnow '.mergeable_state = "blocked"'; runs77 in_progress > "$(fx "$RUNS")"
cr 1:completed:failure:700 5:completed:success:770 | later 2 "$(crfx "$G")"; pset '.mergeable_state = "clean"' | later 2 "$(pfx)"; runs77 completed | later 2 "$(fx "$RUNS")"
apply 0 "the newest gate failed, but GitHub holds the merge and a run is going on the head: waits for its gate, merges" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && grep -q "pending: merge gate (gui) (ended failure, https://g/job/1; may be replaced by: gui-matrix (pull_request, run 77))" "$F/log" \
  && grep -q "push -q" "$F/git" && ok "apply: ... (not final while a run that may replace it goes)" || bad "apply: failed, a run going" "$F/log"
fixtures; cr 1:completed:failure:700 > "$(crfx "$G")"; pnow '.mergeable_state = "blocked"'; runs77 completed > "$(fx "$RUNS")"
apply 1 "the newest gate failed and no run is going on the head: stops at once, no merge, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q "waiting to merge" "$F/log" && grep -q "the required check \"merge gate (gui)\" of ${SHA:0:12} ended failure (https://g/job/1)" "$F/msg" \
  && ok "apply: ... (no wait)" || bad "apply: failed, nothing going" "$F/log"
# A merge gate skips in every run that is no pull_request run (if: always() && github.event_name ==
# 'pull_request'), and the candidates' dispatch runs end after the PR runs: on #401's head the newest gate of each
# of the three names was a skipped one. The PR run's gate under it decides (passed under it: merges at once, the
# all-green case above).
L="merge gate (linux-x64)"
fixtures; cr 1:completed:failure:600 2:completed:skipped:610 > "$(crfx "$L")"; pnow '.mergeable_state = "blocked"'; runs77 completed > "$(fx "$RUNS")"
apply 1 "the PR run's gate failed under a newer skipped one (a candidate's), no run going: stops at once, naming it" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q "waiting to merge" "$F/log" && grep -q "the required check \"$L\" of ${SHA:0:12} ended failure (https://g/job/1)" "$F/msg" \
  && ok "apply: ... (a skipped gate is never read as passed)" || bad "apply: failure under a skip" "$F/log"
# A failed gate waits only for a pull_request run of its own workflow: a candidate's gate skips, and gui-matrix or
# ui.yml makes no linux-x64 gate.
fixtures; cr 1:completed:failure:600 2:completed:skipped:610 > "$(crfx "$L")"; pnow '.mergeable_state = "blocked"'
hruns "60:completed:pull_request:1:600:build" "61:in_progress:workflow_dispatch:1:610:build" "77:in_progress:pull_request:3:770:gui-matrix" \
  "80:in_progress:pull_request:5:800:ui" > "$(fx "$RUNS")"
apply 1 "a failed linux-x64 gate, other runs going on the head (its candidate, gui-matrix, ui): stops at once" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && ! grep -q "waiting to merge" "$F/log" && grep -q "the required check \"$L\" of ${SHA:0:12} ended failure" "$F/msg" \
  && ok "apply: ... (none of them can replace it)" || bad "apply: failed, other runs going" "$F/log"
fixtures; cr 1:completed:failure:600 2:completed:skipped:610 > "$(crfx "$L")"; pnow '.mergeable_state = "blocked"'
hruns "60:in_progress:pull_request:1:600:build" "61:completed:workflow_dispatch:1:610:build" > "$(fx "$RUNS")"
cr 1:completed:failure:600 2:completed:skipped:610 5:completed:success:600 | later 2 "$(crfx "$L")"; pset '.mergeable_state = "clean"' | later 2 "$(pfx)"
apply 0 "a failed linux-x64 gate whose pull_request run is re-run: waits for it, merges" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && grep -q "pending: $L (ended failure, https://g/job/1; may be replaced by: build (pull_request, run 60))" "$F/log" \
  && ok "apply: ... (its own workflow's pull_request run)" || bad "apply: failed, its run re-run" "$F/log"
# GitHub's merge state decides whether a failed gate may wait: clean (GitHub would take the merge; main does not
# bind the owner's token) stops at once, unknown (still computing) holds like blocked.
fixtures; cr 1:completed:failure:700 > "$(crfx "$G")"; runs77 in_progress > "$(fx "$RUNS")"
apply 1 "the newest gate failed, merge state clean, its workflow's run going: stops at once" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q "waiting to merge" "$F/log" && grep -q "the required check \"$G\" of ${SHA:0:12} ended failure (https://g/job/1)" "$F/msg" \
  && ok "apply: ... (a clean merge state holds nothing)" || bad "apply: failed, clean, run going" "$F/log"
fixtures; cr 1:completed:failure:700 > "$(crfx "$G")"; pnow '.mergeable_state = "unknown"'; runs77 in_progress > "$(fx "$RUNS")"
cr 1:completed:failure:700 5:completed:success:770 | later 2 "$(crfx "$G")"; pset '.mergeable_state = "clean"' | later 2 "$(pfx)"; runs77 completed | later 2 "$(fx "$RUNS")"
apply 0 "the newest gate failed, merge state unknown, its workflow's run going: waits as on blocked, merges on clean" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && [ "$(grep -c "waiting to merge.*merge state of PR #5: unknown; pending: $G (ended failure" "$F/log")" = 2 ] \
  && ok "apply: ... (held two looks)" || bad "apply: failed, unknown, run going" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; cr 3:completed:failure | later 1 "$(crfx "$G")"
apply 1 "a required check pending, then failed: stops, no merge, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -q "the required check \"merge gate (gui)\" of ${SHA:0:12} ended failure (https://g/job/3)" "$F/msg" \
  && grep -q "when it passes: gh workflow run release-finish.yml --ref main -f version=$V -f dry_run=false -f pr=5" "$F/msg" && ok "apply: ... the message names the check and the dispatch" || bad "apply: pending then failed" "$F/msg"
fixtures; cr 3:queued > "$(crfx "$G")"
apply 1 "a required check still pending at the bound: stops, no merge" RELEASE_TOKEN=pat MERGE_WAIT_S=2
[ ! -e "$F/merges" ] && grep -Eq "still held after [0-9]+s" "$F/msg" && grep -q "pending: merge gate (gui) (queued)" "$F/msg" && ok "apply: ... says what is pending" || bad "apply: bound" "$F/msg"
# The bound is the clock: one look whose read is retried (RETRY_S 1: 3 s) already passes a 2 s bound; counting the
# sleeps alone, it would look three times.
fixtures; pnow '.mergeable_state = "blocked"'; c=$(crfx "$G"); touch "${c%.json}.fail"; echo '[]' > "$(fx repos/o/r/rules/branches/main)"
echo '{"name": "main", "protection": {"enabled": true, "required_status_checks": {"enforcement_level": "non_admins", "contexts": ["merge gate (gui)"]}}}' > "$(fx repos/o/r/branches/main)"
apply 1 "the bound is the clock: slow looks (API retries) count, not only the sleeps" RELEASE_TOKEN=pat MERGE_WAIT_S=2 RETRY_S=1
[ ! -e "$F/merges" ] && ! grep -q "waiting to merge" "$F/log" && grep -Eq "still held after [0-9]+s .*not known: merge gate \(gui\)" "$F/msg" && ok "apply: ... (no merge)" || bad "apply: clock" "$F/log"
fixtures; echo 1 > "$F/merge.refuse"; apply 0 "merge refused once by the base branch policy (a check restarted): decides again, merged on the next try" RELEASE_TOKEN=pat
[ "$(nmerges)" = 2 ] && grep -q "merge refused (try 1): X Pull request o/r#5 is not mergeable: the base branch policy prohibits the merge.; again in 1s" "$F/log" \
  && grep -Eq "decided again after [0-9]+s: merge true" "$F/log" && grep -q "push -q" "$F/git" && grep -q "merged #5, tag v$V" "$F/comments" && ok "apply: ... and tagged" || bad "apply: refused once" "$F/log"
fixtures; echo 1 > "$F/merge.refuse"; pset '.labels = []' | later 1 "$(pfx)"
apply 0 "merge refused once, the label withdrawn before the retry: the decision before the retry stops it" RELEASE_TOKEN=pat
[ "$(nmerges)" = 1 ] && [ ! -e "$F/git" ] && grep -q "stopped before merging" "$F/comments" && ok "apply: ... (no retry, no tag)" || bad "apply: refused, then withdrawn" "$F/log"
fixtures; echo 99 > "$F/merge.refuse"; apply 1 "merge refused until the bound: fails, no tag" RELEASE_TOKEN=pat MERGE_WAIT_S=8
[ "$(nmerges)" -ge 2 ] && [ ! -e "$F/git" ] && grep -Eq "still refused by the base branch policy after [0-9]+s \([0-9]+ tries; X Pull request o/r#5 is not mergeable" "$F/msg" \
  && grep -q "When the checks pass: gh workflow run release-finish.yml" "$F/msg" && grep -q "again in 2s" "$F/log" && ok "apply: ... (each retry waits longer)" || bad "apply: refused always" "$F/log"
# One bound for the whole merge, from the first look: the wait after a refused merge shares it (a fresh 40 min
# per wait would run into the job's 60 min timeout, killed with no message).
fixtures; cr 3:in_progress > "$(crfx "$G")"; cr 3:completed:success | later 3 "$(crfx "$G")"; echo 1 > "$F/merge.refuse"
cr 3:completed:success 4:in_progress | later 4 "$(crfx "$G")"
apply 1 "pending, green, the merge refused, pending again: the wait after the retry shares the first one's bound" RELEASE_TOKEN=pat MERGE_WAIT_S=8
[ "$(nmerges)" = 1 ] && [ ! -e "$F/git" ] && grep -Eq "still held after [0-9]+s .*pending: merge gate \(gui\) \(in_progress\)" "$F/msg" && [ "$(cat "$F/sleeps")" -le 8 ] \
  && ok "apply: ... ($(cat "$F/sleeps") sleeps of 1 s within the 8 s)" || bad "apply: one bound ($(cat "$F/sleeps" 2>/dev/null) sleeps)" "$F/log"
# GitHub's state read before a decision is old after it: GitHub holding the merge again during the decision (a
# check restarted) is seen by one more look, not left to gh at the merge.
fixtures; pnow '.mergeable_state = "blocked"'
pset '.mergeable_state = "clean"' | later 1 "$(pfx)"; pset '.mergeable_state = "blocked"' | later 1 "$(nxt "$(pfx)")"
pset '.mergeable_state = "clean"' | later 2 "$(pfx)"
apply 0 "GitHub holds the merge again while it decides after a wait: looks once more, merges on clean only" RELEASE_TOKEN=pat MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && [ "$(grep -c 'decided again' "$F/log")" = 2 ] && grep -q "push -q" "$F/git" \
  && ok "apply: ... (a look after each decision; no merge sent while held)" || bad "apply: held again during the decision" "$F/log"
# The decision ages by the clock too, not only by the looks' sleeps: a look whose read is retried (RETRY_S 1: a
# 1 s sleep in api) makes it MERGE_FRESH_S (1 s here) old, so a label withdrawn during that retry stops it.
fixtures; echo 01 > "$F/$(key repos/o/r/pulls/5).failseq"; pset '.labels = []' | later 1 "$(pfx)"
apply 0 "the label withdrawn during a retried read of the look before the merge: decides again, stops" RELEASE_TOKEN=pat RETRY_S=1 MERGE_FRESH_S=1
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q "waiting to merge" "$F/log" && grep -q "stopped before merging" "$F/comments" \
  && ok "apply: ... (no merge, no tag)" || bad "apply: withdrawn during a retried read" "$F/log"
# Looks that are slow every time (a read that answers only on its second try, RETRY_S 1: 1 s a look) leave every
# decision old: it stops at the second, not deciding again for 40 min (dozens of requests each). (A read with no
# answer at all holds the merge instead: below.)
fixtures; c=$(crfx "$G"); echo 1010101010 > "${c%.json}.failseq"; echo '[]' > "$(fx repos/o/r/rules/branches/main)"
echo '{"name": "main", "protection": {"enabled": true, "required_status_checks": {"enforcement_level": "non_admins", "contexts": ["merge gate (gui)"]}}}' > "$(fx repos/o/r/branches/main)"
apply 1 "every look slow (a read answered only on a retry each time): stops at the second old decision, no merge" RELEASE_TOKEN=pat RETRY_S=1 MERGE_FRESH_S=1 MERGE_WAIT_S=60
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && [ "$(grep -c 'decided again' "$F/log")" = 1 ] && grep -q "twice in a row the look before the merge took 1s or more" "$F/msg" \
  && ok "apply: ... (one decision again, then the stop)" || bad "apply: slow looks" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; pset ".head.sha = \"$SHA2\"" | later 1 "$(pfx)"
apply 1 "the head moves during the wait: stops, no merge, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -q "waiting to merge (up to 4s" "$F/log" && grep -q "moved to ${SHA2:0:12} while release-finish waited" "$F/msg" \
  && ok "apply: ... seen on a later look" || bad "apply: head moved" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; pset '.base.ref = "other"' | later 1 "$(pfx)"
apply 1 "the PR retargeted during the wait: stops, no merge" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && grep -q "waiting to merge" "$F/log" && grep -q "PR #5 now goes into 'other', not main" "$F/msg" && ok "apply: ... seen on a later look" || bad "apply: base moved" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; pset '.state = "closed"' | later 1 "$(pfx)"
apply 1 "the PR closed during the wait: stops, no merge, no tag" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -q "waiting to merge" "$F/log" && grep -q "was closed while release-finish waited" "$F/msg" && ok "apply: ... seen on a later look" || bad "apply: closed" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; cr 3:completed:success | later 1 "$(crfx "$G")"; pset '.labels = []' | later 1 "$(pfx)"
apply 0 "the label withdrawn during the wait: the decision after the wait stops it" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -q "stopped before merging" "$F/comments" && ok "apply: ... no merge, says so" || bad "apply: withdrawn in the wait" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; cr 3:completed:success | later 1 "$(crfx "$G")"
E=$(fx "repos/o/r/issues/5/events?per_page=100"); cp "$E" "$F/e0"; events owner mallory@2026-12-06T12:30:00Z; mv "$E" "$(nxt "$E")"; mv "$F/e0" "$E"
apply 0 "the label re-added by someone else during the wait: the decision after the wait stops it" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && grep -q "stopped before merging" "$F/comments" && ok "apply: ... no merge, says so" || bad "apply: label after wait" "$F/log"
# Merged by hand meanwhile: the tag also needs a fresh decision (the owner may have withdrawn the OK).
fixtures; cr 3:in_progress > "$(crfx "$G")"; pset "$MERGED" | later 1 "$(pfx)"
apply 0 "merged by hand during the wait, the label kept: decides again, no merge, tags" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && grep -q "push -q" "$F/git" && grep -q "PR #5 was merged meanwhile" "$F/log" && grep -Eq "decided again after [0-9]+s: merge false, tag true" "$F/log" \
  && grep -q "release-finish: tag v$V on" "$F/comments" && ok "apply: ... (the comment claims no merge)" || bad "apply: merged in the wait" "$F/log"
fixtures; cr 3:in_progress > "$(crfx "$G")"; pset "$MERGED"' | .labels = []' | later 1 "$(pfx)"
apply 0 "merged by hand during the wait after the owner withdrew the label: no tag" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -q "PR #5 was merged meanwhile" "$F/log" && grep -q "stopped before tagging" "$F/comments" \
  && ok "apply: ... (the decision after the wait stops it)" || bad "apply: merged in the wait, no label" "$F/log"
fixtures; echo 1 > "$F/merge.refuse"; pset "$MERGED"' | .labels = []' | later 1 "$(pfx)"
apply 0 "merge refused once, then merged by hand without the label before the retry: no tag" RELEASE_TOKEN=pat
[ "$(nmerges)" = 1 ] && [ ! -e "$F/git" ] && grep -q "stopped before tagging" "$F/comments" && ok "apply: ... (the decision before the retry stops it)" || bad "apply: refused, merged, no label" "$F/log"
fixtures; pset "$MERGED" > "$(nxt "$(pfx)")"
apply 0 "merged by hand right after the decision (no wait): no second merge, tags" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && grep -q "push -q" "$F/git" && grep -q "PR #5 was merged meanwhile" "$F/log" && ! grep -q "decided again" "$F/log" && ok "apply: ... (merge verified, then the tag)" || bad "apply: merged meanwhile" "$F/log"
# A required check, or the list of them, that cannot be read holds the merge like a pending one; at the bound it
# stops, naming the API error. GitHub's merge state is no fallback: it counts a newer skipped gate (a candidate's) as
# passed, so it can be clean over a failed PR run's gate (#405 review: such a gate, its read failing, merge state
# clean, was merged with a warning).
U500="(gh: Server Error (HTTP 500))"; U502="(gh: Bad Gateway (HTTP 502))"
fixtures; for c in "$L" "merge gate (windows-x64)" "$G"; do c=$(crfx "$c"); touch "${c%.json}.fail"; done
apply 1 "the check runs cannot be read on any look (API error; checks: read not in effect): held, stops at the bound, no merge" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q '::warning' "$F/log" && grep -q "waiting to merge" "$F/log" && grep -Eq "still held after [0-9]+s" "$F/msg" \
  && grep -qF "GitHub's merge state of PR #5: clean; not known: $G $U500, $L $U500, merge gate (windows-x64) $U500" "$F/msg" \
  && grep -qF "HTTP 403: job apply's token lacks a permission (checks: read for the check runs)" "$F/msg" \
  && ok "apply: ... (the message names each check and its API error)" || bad "apply: check runs unknown" "$F/log"
fixtures; cr 1:completed:failure:600 2:completed:skipped:610 > "$(crfx "$L")"; c=$(crfx "$L"); echo 3 > "${c%.json}.failn"
apply 1 "a failed linux-x64 gate under a skip, unreadable on the first look (merge state clean): held, then read: stops, no merge" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && grep -qF "merge state of PR #5: clean; not known: $L $U502" "$F/log" \
  && grep -qF "the required check \"$L\" of ${SHA:0:12} ended failure (https://g/job/1)" "$F/msg" && ok "apply: ... (never merged on clean)" || bad "apply: unknown, then failed" "$F/log"
fixtures; touch "$F/$(key repos/o/r/branches/main).fail"
apply 1 "the required checks cannot be read on any look (API error): held, stops at the bound naming it, no merge" RELEASE_TOKEN=pat
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q '::warning' "$F/log" && grep -qF "not known: the required checks of main $U500" "$F/msg" \
  && ok "apply: ... (no merge on GitHub's merge state alone)" || bad "apply: required unknown" "$F/log"
fixtures; echo 3 > "$F/$(key repos/o/r/branches/main).failn"
apply 0 "the required checks unreadable on the first look, then read and passed: held one look, merges" RELEASE_TOKEN=pat
[ "$(nmerges)" = 1 ] && grep -qF "not known: the required checks of main $U502" "$F/log" \
  && grep -q "required checks of main: merge gate (gui), merge gate (linux-x64), merge gate (windows-x64)$" "$F/log" && ok "apply: ... (one merge)" || bad "apply: required unknown once" "$F/log"
# The production ratio of RETRY_S to MERGE_FRESH_S (5 s : 30 s; here 1 s : 6 s). A read with no answer costs a look
# three tries (3 s here, 15 s in production): such a look is held and sleeps, it is never "slow" (before, it merged
# on GitHub's merge state with a decision already old, and two such looks in a row met the slow rule's stop).
fixtures; c=$(crfx "$L"); echo 3 > "${c%.json}.failn"
apply 0 "production timing: a check unreadable on one look: held, read on the next, decides again, merges once" RELEASE_TOKEN=pat RETRY_S=1 MERGE_FRESH_S=6 MERGE_WAIT_S=60
[ "$(nmerges)" = 1 ] && grep -q ' state=clean$' "$F/merges" && [ "$(grep -c 'decided again' "$F/log")" = 1 ] && grep -qF "not known: $L $U502" "$F/log" \
  && ! grep -q '::warning' "$F/log" && ! grep -q 'twice in a row' "$F/log" && grep -q "push -q" "$F/git" && ok "apply: ... (and tagged)" || bad "apply: production timing, unknown once" "$F/log"
# #405 review, case B: the PR run's linux-x64 gate failed under a candidate's newer skipped one, its read fails on
# every look, GitHub's merge state is clean.
fixtures; cr 1:completed:failure:600 2:completed:skipped:610 > "$(crfx "$L")"; c=$(crfx "$L"); touch "${c%.json}.fail"
apply 1 "production timing: a failed gate under a skip, its read failing on every look, merge state clean: held, stops at the bound" RELEASE_TOKEN=pat RETRY_S=1 MERGE_FRESH_S=6 MERGE_WAIT_S=5
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && ! grep -q '::warning' "$F/log" && ! grep -q 'twice in a row' "$F/msg" && grep -Eq "still held after [0-9]+s" "$F/msg" \
  && grep -qF "not known: $L $U500" "$F/msg" && grep -qF "checks: read" "$F/msg" && ok "apply: ... (names the API error, no merge, no tag)" || bad "apply: production timing, case B" "$F/log"
# A merge state going between held and ready on every other look decides again each time (dozens of requests
# each): more than MERGE_DECISIONS_MAX (2 here) after the first stop it.
fixtures; pnow '.mergeable_state = "blocked"'
for k in 1 2 3 4; do pset '.mergeable_state = "clean"' | later $k "$(pfx)"; pset '.mergeable_state = "blocked"' | later $k "$(nxt "$(pfx)")"; done
apply 1 "GitHub's merge state going between held and ready: stops after MERGE_DECISIONS_MAX decisions again, no merge" RELEASE_TOKEN=pat MERGE_WAIT_S=60 MERGE_DECISIONS_MAX=2
[ ! -e "$F/merges" ] && [ ! -e "$F/git" ] && [ "$(grep -c 'decided again' "$F/log")" = 2 ] && grep -q "after each of 2 decisions since the first" "$F/msg" \
  && ok "apply: ... (two decisions again, then the stop)" || bad "apply: decision cap" "$F/log"
fixtures; echo '{"name": "main", "protection": {"enabled": false, "required_status_checks": {"enforcement_level": "off", "contexts": [], "checks": []}}}' > "$(fx repos/o/r/branches/main)"
echo '[]' > "$(fx repos/o/r/rules/branches/main)"; cr 3:in_progress > "$(crfx "$G")"
apply 0 "no required check on main (protection off, no ruleset): nothing to wait for" RELEASE_TOKEN=pat
[ "$(nmerges)" = 1 ] && ! grep -q "waiting to merge" "$F/log" && ok "apply: ... merges at once" || bad "apply: no required checks" "$F/log"

echo "release_finish_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
