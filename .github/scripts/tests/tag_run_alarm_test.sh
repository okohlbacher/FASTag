#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# tag-run-alarm.sh (release-notify.yml, job tag-run) against written API
# responses (stub-gh): a red tag run is reported on the merged release PR or
# an issue, mentioning the owner, with its failed jobs and steps; a ci.yml
# tag run whose first attempt failed only in artifact downloads is re-run
# once. And the relay release-label-relay.yml's step, run as it is in the workflow
# file: which dispatch of release-finish.yml a label starts.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/.."
ROOT=$(cd "$HERE/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"; cp "$HERE/stub-gh" "$W/bin/stub-gh"; chmod +x "$W/bin/stub-gh"
# gh: POSTs (comments, issues, reruns) and workflow dispatches are recorded; the rest is stub-gh.
cat > "$W/bin/gh" <<'SH'
#!/usr/bin/env bash
F=${GH_FIXTURES:?}
if [ "$1 $2" = "workflow run" ]; then
  echo "$*" >> "$F/dispatches"; [ -f "$F/dispatch.fail" ] && { echo "HTTP 500" >&2; exit 1; }; exit 0
fi
case " $* " in
  *" -X POST repos/"*"/rerun-failed-jobs "*) echo "$*" >> "$F/reruns"; [ -f "$F/rerun.fail" ] && { echo "gh: HTTP 403" >&2; exit 1; }
    [ -f "$F/rerun.fail5" ] && { echo "gh: Bad Gateway (HTTP 502)" >&2; exit 1; }; exit 0;;
  *" -X POST repos/"*"/comments "*) [ -f "$F/comment.fail" ] && { echo "HTTP 403" >&2; exit 1; }
    printf '%s\n---\n' "$*" >> "$F/comments"; echo https://c; exit 0;;
  *" -X POST repos/"*"/issues "*) printf '%s\n---\n' "$*" >> "$F/issues"; echo https://i; exit 0;;
esac
exec "$(dirname "$0")/stub-gh" "$@"
SH
chmod +x "$W/bin/gh"
export PATH="$W/bin:$PATH"
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && [ -e "$2" ] && cat "$2"; }
n=0
key() { echo "$1" | tr '/?=&:' '_____'; }
fx() { echo "$F/$(key "$1").json"; }
DL="Download the candidate's files"
# world: run 77 attempt 1 of tag v1.2.3, completed; PR #5 merged from release/1.2.3.
world() {
  F="$W/f$((++n))"; mkdir -p "$F"; export GH_FIXTURES="$F"
  echo '[{"number": 5, "merged_at": "2026-12-07T08:00:00Z", "head": {"repo": {"full_name": "o/r"}}}]' \
    > "$(fx "repos/o/r/pulls?head=o:release/1.2.3&base=main&state=all&per_page=100")"
  echo '[]' > "$(fx "repos/o/r/issues/5/comments?per_page=100")"
  echo '{"run_attempt": 1, "status": "completed"}' > "$(fx repos/o/r/actions/runs/77)"
}
# jobs ATTEMPT 'name:conclusion:failedstep[:label,label...]' ... (labels default: macos-15; none: [])
jobs() {
  local a=$1 j='{"jobs": [' sep=""; shift
  for x in "$@"; do IFS=: read -r jn jc js jl <<< "$x"
    st='[]'; [ -n "$js" ] && st="[{\"name\": \"Set up job\", \"conclusion\": \"success\"}, {\"name\": \"$js\", \"conclusion\": \"${SC:-failure}\"}]"
    lb=$(printf '%s' "${jl:-macos-15}" | jq -R 'if . == "none" then [] else split(",") end')
    j="$j$sep{\"name\": \"$jn\", \"conclusion\": \"$jc\", \"labels\": $lb, \"steps\": $st}"; sep=,
  done
  echo "$j]}" > "$(fx "repos/o/r/actions/runs/77/attempts/$a/jobs?per_page=100")"
}
alarm() {  # expect-exit case [env...]
  local want=$1 name=$2; shift 2
  env GITHUB_REPOSITORY=o/r GITHUB_STEP_SUMMARY="$F/sum" GH_TOKEN=t RETRY_S=0 RUN_ID=77 ATTEMPT=1 TAG=v1.2.3 \
    WF=.github/workflows/ci.yml RUN_URL=https://run/77 CONCLUSION=failure RELEASE_OWNER=owner AUTO_RERUN=true "$@" \
    bash "$S/tag-run-alarm.sh" > "$F/log" 2>&1
  local rc=$?
  [ "$rc" = "$want" ] && ok "$name" || bad "$name (rc $rc)" "$F/log"
}

# The 1.21.3 case: promote-assets failed downloading, release-complete after it.
world; jobs 1 "release version:success:" "promote-assets:failure:$DL" "release-complete:failure:Every job of this release passed" "homebrew-tap:skipped:"
alarm 0 "download-only failure of attempt 1: re-run"
grep -q "POST repos/o/r/actions/runs/77/rerun-failed-jobs" "$F/reruns" && ok "rerun: rerun-failed-jobs of run 77" || bad "rerun: no rerun call" "$F/log"
grep -q "Re-ran its failed jobs automatically (attempt 2" "$F/comments" && ! grep -q "@owner" "$F/comments" && grep -q "issues/5/comments" "$F/comments" \
  && ok "rerun: says so on PR #5, without a mention" || bad "rerun: comment" "$F/comments"
grep -q "promote-assets\` (failure, step \`$DL\`)" "$F/comments" && grep -q "<!-- tag-run-alarm 77/1 -->" "$F/comments" \
  && ok "rerun: names the failed job and step, with the run's marker" || bad "rerun: failed list" "$F/comments"
grep -q "Re-ran" "$F/sum" && ok "rerun: recorded in the job summary" || bad "rerun: summary" "$F/sum"
# A smoke job's download failed (promoted .deb), the rest skipped.
world; jobs 1 "promoted .deb on ubuntu-22.04:failure:Fetch the .deb and the tarball" "promoted macOS images:failure:Fetch the promoted images" "release-complete:failure:Every job of this release passed"
alarm 0 "smoke jobs' downloads failed: re-run"
[ -s "$F/reruns" ] && ok "rerun: download steps of the smoke jobs count" || bad "rerun: smoke downloads" "$F/log"
# The promoted macOS smoke on the Studio's test runner: its hook refuses the bot's rerun.
world; jobs 1 "promoted macOS images:failure:Fetch the promoted images:self-hosted,macOS,ARM64,studio-test" "release-complete:failure:Every job of this release passed"
alarm 0 "the macOS smoke's download failed on the Studio: alarm, no rerun"
[ ! -e "$F/reruns" ] && grep -q "@owner" "$F/comments" && grep -q "ran on a self-hosted runner (self-hosted,macOS,ARM64,studio-test)" "$F/comments" \
  && grep -q "gh run rerun 77 --failed" "$F/comments" && ok "alarm: a self-hosted job is re-run by hand, not by the bot" || bad "alarm: self-hosted smoke" "$F/comments"
world; jobs 1 "promoted macOS images:failure:Fetch the promoted images:macos-15" "release-complete:failure:Every job of this release passed"
alarm 0 "the macOS smoke's download failed on GitHub-hosted macos-15: re-run"
[ -s "$F/reruns" ] && ok "rerun: the GitHub-hosted macOS smoke's download counts" || bad "rerun: hosted macOS smoke" "$F/log"
world; jobs 1 "promoted macOS images:failure:Fetch the promoted images:none" "release-complete:failure:Every job of this release passed"
alarm 0 "a job without labels (never assigned): re-run"
[ -s "$F/reruns" ] && ok "rerun: a job with no labels is no self-hosted job" || bad "rerun: no labels" "$F/log"
world; jobs 1 "promote-assets:failure:Download the candidate's manifest" "release-complete:failure:Every job of this release passed"
alarm 0 "the manifest download failed: re-run"
[ -s "$F/reruns" ] && ok "rerun: the manifest download counts" || bad "rerun: manifest download" "$F/log"
world; touch "$F/rerun.fail"; jobs 1 "promote-assets:failure:$DL"
echo '{"run_attempt": 1, "status": "completed"}' > "$(fx repos/o/r/actions/runs/77)"
echo '{"run_attempt": 2, "status": "queued"}' > "$(fx repos/o/r/actions/runs/77 | sed 's/\.json$/.then.json/')"
alarm 0 "the rerun POST errs but attempt 2 exists: counted as started, no second POST"
[ "$(wc -l < "$F/reruns")" -eq 1 ] && grep -q "Re-ran its failed jobs" "$F/comments" && ok "rerun: one POST, settled by reading the run" || bad "rerun: reconcile" "$F/log"
# Not re-run:
world; jobs 1 "gui-linux .deb on ubuntu-22.04:failure:Fetch the .deb and the tarball" "release-complete:failure:Every job of this release passed"
alarm 0 "the candidate-run smoke job's download (forced rebuild): alarm, no rerun"
[ ! -e "$F/reruns" ] && grep -q "not a download" "$F/comments" && ok "alarm: only the promoted jobs' download steps count" || bad "alarm: rebuild smoke" "$F/comments"
world; SC=cancelled jobs 1 "promote-assets:failure:$DL"
alarm 0 "a failed job whose download step was cancelled: alarm, no rerun"
[ ! -e "$F/reruns" ] && grep -q "cancelled" "$F/comments" && ok "alarm: a cancelled step is no download failure" || bad "alarm: cancelled step" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"
alarm 0 "a cancelled tag run: alarm with a mention, no rerun" CONCLUSION=cancelled
[ ! -e "$F/reruns" ] && grep -q "@owner" "$F/comments" && grep -q "the run ended cancelled" "$F/comments" && ok "alarm: cancelled runs are reported" || bad "alarm: cancelled run" "$F/comments"
world; jobs 1 "promote-assets:failure:Check every byte" "release-complete:failure:Every job of this release passed"
alarm 0 "a byte check failed: alarm, no rerun"
[ ! -e "$F/reruns" ] && grep -q "@owner tag run of ci.yml (build) for \`v1.2.3\` \*\*failure\*\*" "$F/comments" \
  && grep -q "Not re-run automatically: \`promote-assets\` failed in \`Check every byte\`, not a download" "$F/comments" \
  && ok "alarm: mentions the owner and says why it was not re-run" || bad "alarm: byte check" "$F/comments"
world; jobs 1 "release-complete:failure:Every job of this release passed"
alarm 0 "only release-complete failed: alarm, no rerun"
[ ! -e "$F/reruns" ] && grep -q "no download step failed" "$F/comments" && ok "alarm: release-complete alone is no download failure" || bad "alarm: rc alone" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL" "windows.yml release gates:failure:Wait for windows.yml's release gates"
alarm 0 "a download and the Windows gate failed: alarm, no rerun"
[ ! -e "$F/reruns" ] && ok "alarm: any other failed step stops the rerun" || bad "alarm: mixed" "$F/log"
world; jobs 1 "promote-assets:timed_out:"
alarm 0 "a job timed out: alarm, no rerun"
[ ! -e "$F/reruns" ] && grep -q "ended timed_out" "$F/comments" && ok "alarm: a timed-out job is no download failure" || bad "alarm: timed out" "$F/comments"
world; jobs 2 "promote-assets:failure:$DL" "release-complete:failure:Every job of this release passed"
echo '{"run_attempt": 2, "status": "completed"}' > "$(fx repos/o/r/actions/runs/77)"
alarm 0 "attempt 2 red in a download: alarm, never a second rerun" ATTEMPT=2
[ ! -e "$F/reruns" ] && grep -q "@owner" "$F/comments" && grep -q "once per run" "$F/comments" && grep -q "77/2 -->" "$F/comments" \
  && ok "alarm: attempt 2 is reported with a mention" || bad "alarm: attempt 2" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"
alarm 0 "windows.yml tag run: alarm, never re-run here" WF=.github/workflows/windows.yml
[ ! -e "$F/reruns" ] && grep -q "tag run of windows.yml" "$F/comments" && ok "alarm: windows.yml is reported, not re-run" || bad "alarm: windows" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"
alarm 0 "RELEASE_AUTO_RERUN=false: alarm only" AUTO_RERUN=false
[ ! -e "$F/reruns" ] && grep -q "automatic rerun is off" "$F/comments" && ok "alarm: rerun switched off" || bad "alarm: switch" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"; echo '{"run_attempt": 2, "status": "queued"}' > "$(fx repos/o/r/actions/runs/77)"
alarm 0 "someone re-ran it already: no second rerun"
[ ! -e "$F/reruns" ] && grep -q "re-run by someone else" "$F/comments" && ok "alarm: a rerun in progress is not doubled" || bad "alarm: rerun race" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"; touch "$F/rerun.fail"
alarm 0 "rerun refused: alarm with a mention"
grep -q "@owner" "$F/comments" && grep -q "automatic rerun was refused" "$F/comments" && ok "alarm: a refused rerun is reported" || bad "alarm: refused" "$F/comments"
# A 502 on the POST, and the run still reads attempt 1: not known whether the rerun started (not "refused").
world; jobs 1 "promote-assets:failure:$DL"; touch "$F/rerun.fail5"
alarm 0 "rerun POST answered 502, the run still at attempt 1: unknown"
[ "$(wc -l < "$F/reruns")" -eq 1 ] && grep -q "unknown whether the automatic rerun started" "$F/comments" && ! grep -q "was refused" "$F/comments" \
  && ok "alarm: an unclear rerun POST is reported as unknown, never as refused, and not repeated" || bad "alarm: unclear POST" "$F/comments"
world; touch "$(fx "repos/o/r/actions/runs/77/attempts/1/jobs?per_page=100" | sed 's/\.json$/.fail/')"
alarm 0 "jobs unreadable: alarm anyway, no rerun"
[ ! -e "$F/reruns" ] && grep -q "@owner" "$F/comments" && grep -q "could not be read" "$F/comments" && ok "alarm: an API error still alarms" || bad "alarm: unreadable" "$F/comments"
# Where it goes.
world; jobs 1 "promote-assets:failure:$DL"; echo '[{"user": {"login": "github-actions[bot]"}, "body": "x <!-- tag-run-alarm 77/1 -->"}]' > "$(fx "repos/o/r/issues/5/comments?per_page=100")"
alarm 0 "the alarm of this run and attempt is there already: no second comment" AUTO_RERUN=false
[ ! -e "$F/comments" ] && ok "alarm: once per run and attempt" || bad "alarm: duplicate" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"; echo '[]' > "$(fx "repos/o/r/pulls?head=o:release/1.2.3&base=main&state=all&per_page=100")"
echo '[]' > "$(fx "repos/o/r/issues?state=open&per_page=100")"
alarm 0 "no merged release PR: opens an issue" AUTO_RERUN=false
grep -q "title=Release v1.2.3: tag run failed" "$F/issues" && grep -q "@owner" "$F/issues" && [ ! -e "$F/comments" ] && ok "alarm: issue with the mention" || bad "alarm: issue" "$F/issues"
world; jobs 1 "promote-assets:failure:$DL"
echo '[{"number": 5, "merged_at": null, "head": {"repo": {"full_name": "o/r"}}}, {"number": 6, "merged_at": "2026-12-07T08:00:00Z", "head": {"repo": {"full_name": "fork/r"}}}]' \
  > "$(fx "repos/o/r/pulls?head=o:release/1.2.3&base=main&state=all&per_page=100")"
echo '[{"number": 9, "title": "Release v1.2.3: tag run failed"}, {"number": 8, "title": "Release v1.2.3: tag run failed", "pull_request": {}}]' > "$(fx "repos/o/r/issues?state=open&per_page=100")"
echo '[]' > "$(fx "repos/o/r/issues/9/comments?per_page=100")"
alarm 0 "an unmerged PR or a fork's does not count; the open issue gets the comment" AUTO_RERUN=false
grep -q "issues/9/comments" "$F/comments" && [ ! -e "$F/issues" ] && ok "alarm: comments on the open issue" || bad "alarm: open issue" "$F/log"
world; jobs 1 "promote-assets:failure:$DL"; echo '[]' > "$(fx "repos/o/r/pulls?head=o:release/1.2.3&base=main&state=all&per_page=100")"
echo '[{"number": 9, "title": "Release v1.2.3: tag run failed"}]' > "$(fx "repos/o/r/issues?state=open&per_page=100")"
echo '{"user": {"login": "github-actions[bot]"}, "body": "x <!-- tag-run-alarm 77/1 -->"}' > "$(fx repos/o/r/issues/9)"; echo '[]' > "$(fx "repos/o/r/issues/9/comments?per_page=100")"
alarm 0 "the issue opened by this run's alarm: no second report" AUTO_RERUN=false
[ ! -e "$F/comments" ] && [ ! -e "$F/issues" ] && ok "alarm: the marker in the bot's issue body counts" || bad "alarm: issue body marker" "$F/log"
world; jobs 1 "promote-assets:failure:$DL"; echo '{"user": {"login": "someone"}, "body": "x <!-- tag-run-alarm 77/1 -->"}' > "$(fx repos/o/r/issues/5)"
alarm 0 "a marker a person put into the PR body: the alarm is posted anyway" AUTO_RERUN=false
grep -q "issues/5/comments" "$F/comments" && ok "alarm: a person's body cannot suppress it" || bad "alarm: body suppression" "$F/log"
world; jobs 1 "promote-assets:failure:$DL"; echo '{"user": {"login": "github-actions[bot]"}, "pull_request": {}, "body": "x <!-- tag-run-alarm 77/1 -->"}' > "$(fx repos/o/r/issues/5)"
alarm 0 "a marker in a bot-authored PR body: the alarm is posted anyway" AUTO_RERUN=false
grep -q "issues/5/comments" "$F/comments" && ok "alarm: only the alarm's own issue body counts" || bad "alarm: bot PR body" "$F/log"
world; jobs 1 "promote-assets:failure:$DL"
echo '[{"number": 4, "merged_at": "2026-12-06T08:00:00Z", "head": {"repo": {"full_name": "o/r"}, "sha": "old"}}, {"number": 5, "merged_at": "2026-12-07T08:00:00Z", "head": {"repo": {"full_name": "o/r"}, "sha": "tagsha"}}]' \
  > "$(fx "repos/o/r/pulls?head=o:release/1.2.3&base=main&state=all&per_page=100")"
alarm 0 "two merged PRs of the branch: the one whose head is the tag's commit" AUTO_RERUN=false HEAD_SHA=tagsha
grep -q "issues/5/comments" "$F/comments" && ok "alarm: PR chosen by the tag's commit" || bad "alarm: PR by sha" "$F/comments"
world; jobs 1 "promote-assets:failure:$DL"; touch "$F/comment.fail"; echo '[]' > "$(fx "repos/o/r/issues?state=open&per_page=100")"
alarm 0 "PR comment refused: falls back to an issue" AUTO_RERUN=false
[ -s "$F/issues" ] && ok "alarm: issue after a refused PR comment" || bad "alarm: fallback" "$F/log"
world; jobs 1 "promote-assets:failure:$DL"; touch "$F/comment.fail"; mkdir -p "$W/noissue"
cat > "$W/noissue/gh" <<'SH'
#!/usr/bin/env bash
case " $* " in *" -X POST repos/"*"/issues "*) echo "HTTP 403" >&2; exit 1;; esac
exec "$(dirname "$0")/../bin/gh" "$@"
SH
chmod +x "$W/noissue/gh"
PATH="$W/noissue:$PATH" alarm 1 "nowhere to report: red (GitHub's failed-run mail is the last resort)" AUTO_RERUN=false
world; alarm 0 "not a release tag: nothing" TAG=v1.2.3-rc1
[ ! -e "$F/comments" ] && [ ! -e "$F/issues" ] && ok "alarm: a non-release tag says nothing" || bad "alarm: odd tag"
world; alarm 0 "another workflow: nothing" WF=.github/workflows/ui.yml
[ ! -e "$F/comments" ] && ok "alarm: only ci.yml and windows.yml" || bad "alarm: other workflow"
# The job/step pairs the script names exist in ci.yml, and each such step
# only downloads (a rename would silently turn every download failure into an
# alarm without rerun; another command in the step would be re-run blindly).
if python3 -c 'import yaml' 2>/dev/null; then
  python3 - "$ROOT/.github/workflows/ci.yml" "$S/tag-run-alarm.sh" > "$W/pairs" <<'PY' || bad "the step checker crashed (see above)"
import re, sys, yaml
jobs = yaml.safe_load(open(sys.argv[1]))["jobs"]; src = open(sys.argv[2]).read()
for job, disp, step in (("promote-assets", "promote-assets", "Download the candidate's manifest"),
                        ("promote-assets", "promote-assets", "Download the candidate's files"),
                        ("promoted-smoke-deb", "promoted .deb on ", "Fetch the .deb and the tarball"),
                        ("promoted-smoke-macos", "promoted macOS images", "Fetch the promoted images"),
                        ("release-complete", "release-complete", "Every job of this release passed")):
    j = jobs[job]; name = j.get("name", job)
    st = [s for s in j["steps"] if s.get("name") == step]
    ok = len(st) == 1 and (name == disp or name.startswith(disp)) and step in src
    if ok and job != "release-complete":
        cmds = [l.strip() for l in st[0]["run"].splitlines() if l.strip() and not l.strip().startswith("#")]
        allowed = re.compile(r'^(set -euo pipefail|export FETCH_BUDGET=\d+|pids=\(\)|while read -r a; do|done < "\$RUNNER_TEMP/artifacts\.txt"|'
                             r'bash \.github/scripts/fetch-artifact\.sh [^;&|`$()]*(\$\w+|\$\{[\w:-]+\}|"[^";&|`()]*"|[^;&|`$()])*( & pids\+=\(\$!\))?|'
                             r'ls -l "\$RUNNER_TEMP/gui"|rc=0; for p in "\$\{pids\[@\]\}"; do wait "\$p" \|\| rc=1; done|exit "\$rc")$')
        ok = all(allowed.match(c) for c in cmds) and any(c.startswith("bash .github/scripts/fetch-artifact.sh ") for c in cmds)
    print(("ok  " if ok else "FAIL") + " ci.yml %s (%s): step '%s' exists%s" % (job, name, step, "" if job == "release-complete" else " and only downloads"))
PY
  while read -r st rest; do [ "$st" = ok ] && ok "$rest" || bad "$rest"; done < "$W/pairs"
  [ "$(grep -c . "$W/pairs")" -eq 5 ] && ok "the step checker reported all 5 pairs" || bad "the step checker reported $(grep -c . "$W/pairs") of 5"
else bad "no PyYAML: cannot check the download steps"; fi

# ------------------------------------------- release-label-relay.yml (relay)
if python3 -c 'import yaml' 2>/dev/null; then
  python3 - "$ROOT/.github/workflows/release-label-relay.yml" > "$W/relay.sh" <<'PY'
import sys, yaml
wf = yaml.safe_load(open(sys.argv[1]))
print(wf["jobs"]["relay"]["steps"][0]["run"])
PY
  PRS5='[{"number": 5, "base": {"ref": "main"}, "head": {"ref": "release/1.2.3"}}]'
  relay() {  # expect-exit case BRANCH
    world; local want=$1 name=$2
    env GITHUB_STEP_SUMMARY="$F/sum" GH_TOKEN=t REPO=o/r PRS="$PRS5" BRANCH="$3" bash "$W/relay.sh" > "$F/log" 2>&1
    local rc=$?
    [ "$rc" = "$want" ] && ok "relay: $name" || bad "relay: $name (rc $rc)" "$F/log"
  }
  relay 0 "release/1.2.3 starts release-finish on main, not a dry run" release/1.2.3
  [ "$(cat "$F/dispatches")" = "workflow run release-finish.yml -R o/r --ref main -f version=1.2.3 -f dry_run=false -f pr=5" ] \
    && ok "relay: the exact dispatch" || bad "relay: dispatch" "$F/dispatches"
  world; env GITHUB_STEP_SUMMARY="$F/sum" GH_TOKEN=t REPO=o/r PRS='[]' BRANCH=release/1.2.3 bash "$W/relay.sh" > "$F/log" 2>&1 \
    && grep -q -- "-f dry_run=false -f pr=$" "$F/dispatches" && ok "relay: no PR in the run's payload: release-finish looks it up" || bad "relay: empty PR" "$F/log"
  world; env GITHUB_STEP_SUMMARY="$F/sum" GH_TOKEN=t REPO=o/r BRANCH=release/1.2.3 \
    PRS='[{"number": 7, "base": {"ref": "maint"}, "head": {"ref": "release/1.2.3"}}, {"number": 5, "base": {"ref": "main"}, "head": {"ref": "release/1.2.3"}}]' \
    bash "$W/relay.sh" > "$F/log" 2>&1 && grep -q -- "-f pr=5$" "$F/dispatches" && ok "relay: the PR into main, not the one into another base" || bad "relay: PR pick" "$F/log"
  world; env GITHUB_STEP_SUMMARY="$F/sum" GH_TOKEN=t REPO=o/r BRANCH=release/1.2.3 PRS='[{"number": "5 -f x", "base": {"ref": "main"}, "head": {"ref": "release/1.2.3"}}]' \
    bash "$W/relay.sh" > "$F/log" 2>&1 && bad "relay: odd PR must fail" "$F/log" || { [ ! -e "$F/dispatches" ] && ok "relay: an odd PR number starts nothing" || bad "relay: odd PR dispatched"; }
  relay 0 "release/rehearsal-1.2.3 starts a dry run" release/rehearsal-1.2.3
  grep -q -- "-f version=1.2.3 -f dry_run=true -f pr=$" "$F/dispatches" && ok "relay: rehearsal is a dry run" || bad "relay: rehearsal" "$F/dispatches"
  for b in release/1.2 'release/1.2.3;id' 'release/1.2.3 -f dry_run=false' release/rehearsal-x release/1.2.3-rc1; do
    relay 1 "'$b' is refused" "$b"
    [ ! -e "$F/dispatches" ] && ok "relay: nothing started for '$b'" || bad "relay: dispatched '$b'" "$F/dispatches"
  done
  world; touch "$F/dispatch.fail"; mkdir -p "$W/fastsleep"; printf '#!/bin/sh\nexit 0\n' > "$W/fastsleep/sleep"; chmod +x "$W/fastsleep/sleep"
  env GITHUB_STEP_SUMMARY="$F/sum" GH_TOKEN=t REPO=o/r PRS="$PRS5" BRANCH=release/1.2.3 PATH="$W/fastsleep:$PATH" bash "$W/relay.sh" > "$F/log" 2>&1 \
    && bad "relay: a failing dispatch must fail" "$F/log" || { [ "$(wc -l < "$F/dispatches")" -eq 3 ] && ok "relay: three tries, then red" || bad "relay: tries" "$F/dispatches"; }
else
  bad "no PyYAML: cannot run the relay's step (studio_runner_test installs it)"
fi

echo "tag_run_alarm_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
