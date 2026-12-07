#!/usr/bin/env bash
# shellcheck disable=SC2016  # jq programs and Markdown backticks in single quotes
# tag-run-alarm.sh: a red tag run of ci.yml or windows.yml is reported on
# GitHub, not left to a local watch (doc/CI.md, "Release finish and
# post-release"; .github/workflows/release-notify.yml, job tag-run). On
# 1.21.3 the ci.yml tag run sat red for 40 minutes: post-release only said
# "not published", and the session's wake-up never came.
#
# It comments on the release PR that was merged for the tag (head
# release/X.Y.Z of this repository into main), mentioning RELEASE_OWNER, with
# the failed jobs and steps and the run link. Without such a PR it comments
# on the open issue "Release vX.Y.Z: tag run failed", or opens it. Once per
# run and attempt (a marker in the comment).
#
# One automatic rerun: when a ci.yml tag run's first attempt failed only in
# artifact downloads (the steps in DL_STEPS; release-complete's check of its
# needs may fail after them), the failed jobs are re-run once
# (rerun-failed-jobs) and the comment says so, without a mention; a red
# second attempt is reported with one. windows.yml is never re-run here: its
# receipt is per attempt, and ci.yml's windows gate has failed on it already,
# so both tag runs must be re-run together, by hand (stuck-release triage).
# AUTO_RERUN=false switches the rerun off (repository variable
# RELEASE_AUTO_RERUN).
#
# Env: GH_TOKEN (actions: write, pull-requests: write, issues: write),
# GITHUB_REPOSITORY, RUN_ID, ATTEMPT, TAG, WF (the run's workflow path),
# RUN_URL, CONCLUSION, RELEASE_OWNER, AUTO_RERUN, RETRY_S (between tries).
# Exit 1 when the alarm could not be posted (the run then shows red).
set -uo pipefail
R=${GITHUB_REPOSITORY:?}
SUM=${GITHUB_STEP_SUMMARY:-/dev/null}
RETRY_S=${RETRY_S:-5}
RUN_ID=${RUN_ID:?}; ATTEMPT=${ATTEMPT:?}; TAG=${TAG:?}; WF=${WF:?}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# The download-only steps of a promoted ci.yml tag run (release_finish_test
# checks that each still exists in ci.yml).
DL_STEPS=("Download the candidate's files" "Fetch the .deb and the tarball" "Fetch the promoted images")
AFTER_JOB=release-complete AFTER_STEP="Every job of this release passed"

# api ARGS...: gh api with three tries; prints the answer, 1 when it failed.
api() {
  local i o
  for i in 1 2 3; do
    if o=$(gh api "$@" 2> "$T/err"); then printf '%s\n' "$o"; return 0; fi
    [ "$i" = 3 ] || sleep $((RETRY_S * i))
  done
  echo "::warning::gh api $*: $(tail -1 "$T/err")" >&2
  return 1
}

[[ "$RUN_ID" =~ ^[0-9]+$ && "$ATTEMPT" =~ ^[0-9]+$ ]] || { echo "::error::odd run id or attempt '$RUN_ID' '$ATTEMPT'"; exit 1; }
[[ "$TAG" =~ ^v([0-9]+\.[0-9]+\.[0-9]+)$ ]] || { echo "tag '$TAG' is not vX.Y.Z: not a release, nothing to say"; exit 0; }
V=${BASH_REMATCH[1]}
case "$WF" in
  *.github/workflows/ci.yml) what="ci.yml (build)"; can_rerun=1 ;;
  *.github/workflows/windows.yml) what="windows.yml"; can_rerun="" ;;
  *) echo "workflow $WF: not a tag run that publishes; nothing to say"; exit 0 ;;
esac
mention=""; [[ "${RELEASE_OWNER:-}" =~ ^[A-Za-z0-9-]+$ ]] && mention="@$RELEASE_OWNER "
marker="<!-- tag-run-alarm $RUN_ID/$ATTEMPT -->"

# The jobs of this attempt that did not pass, with their failed steps:
# name TAB conclusion TAB step|step...
jobs_ok=1
if ! api --paginate "repos/$R/actions/runs/$RUN_ID/attempts/$ATTEMPT/jobs?per_page=100" \
    --jq '.jobs[] | select(.conclusion != null and .conclusion != "success" and .conclusion != "skipped" and .conclusion != "neutral")
          | [.name, .conclusion, ([.steps[]? | select(.conclusion == "failure" or .conclusion == "timed_out" or .conclusion == "cancelled") | .name] | join("|"))] | join("\t")' \
    > "$T/bad"; then
  jobs_ok=""
fi
failed=""
if [ -n "$jobs_ok" ]; then
  while IFS=$'\t' read -r jn jc js; do
    [ -n "$jn" ] || continue
    bt='`'; item="$bt$jn$bt ($jc"
    [ -z "$js" ] || item="$item, step $bt${js//|/$bt, $bt}$bt"
    failed="${failed:+$failed; }$item)"
  done < "$T/bad"
fi

# May this attempt be re-run automatically?
why=""
if [ -z "$can_rerun" ]; then why="windows.yml is not re-run automatically (rerun both tag runs together)"
elif [ "${AUTO_RERUN:-true}" = false ]; then why="automatic rerun is off (RELEASE_AUTO_RERUN=false)"
elif [ "$ATTEMPT" != 1 ]; then why="attempt $ATTEMPT: the automatic rerun is once per run"
elif [ -z "$jobs_ok" ]; then why="its jobs could not be read"
elif [ ! -s "$T/bad" ]; then why="no failed job is listed"
else
  dl=0
  while IFS=$'\t' read -r jn jc js; do
    [ -n "$jn" ] || continue
    if [ "$jn" = "$AFTER_JOB" ] && [ "$jc" = failure ] && [ "$js" = "$AFTER_STEP" ]; then continue; fi
    if [ "$jc" != failure ] || [ -z "$js" ]; then why="\`$jn\` ended $jc${js:+ in $js}, not in a download"; break; fi
    IFS='|' read -r -a steps <<< "$js"
    for st in "${steps[@]}"; do
      hit=""; for d in "${DL_STEPS[@]}"; do [ "$st" = "$d" ] && hit=1; done
      [ -n "$hit" ] || { why="\`$jn\` failed in \`$st\`, not a download"; break 2; }
    done
    dl=1
  done < "$T/bad"
  [ -n "$why" ] || [ "$dl" = 1 ] || why="no download step failed"
fi
rerun=""
if [ -z "$why" ]; then
  # Not if someone re-ran it meanwhile.
  if ! cur=$(api "repos/$R/actions/runs/$RUN_ID" --jq '"\(.run_attempt) \(.status)"'); then why="the run could not be read before re-running it"
  elif [ "$cur" != "$ATTEMPT completed" ]; then why="the run is at attempt/status '$cur' already (re-run by someone else)"
  elif api -X POST "repos/$R/actions/runs/$RUN_ID/rerun-failed-jobs" > /dev/null; then rerun=1
  else why="the automatic rerun was refused: $(tail -1 "$T/err")"
  fi
fi

if [ -n "$rerun" ]; then
  body="tag run of $what for \`$TAG\` **$CONCLUSION** (attempt $ATTEMPT), only in artifact downloads: $RUN_URL"
  [ -z "$failed" ] || body="$body"$'\n\n'"Failed: $failed"
  body="$body"$'\n\n'"Re-ran its failed jobs automatically (attempt $((ATTEMPT + 1)); once per run). A red attempt $((ATTEMPT + 1)) is reported here with a mention; a green one publishes, and post-release reports."
else
  body="${mention}tag run of $what for \`$TAG\` **$CONCLUSION** (attempt $ATTEMPT): $RUN_URL"
  if [ -n "$failed" ]; then body="$body"$'\n\n'"Failed: $failed"
  elif [ -z "$jobs_ok" ]; then body="$body"$'\n\n'"(its jobs could not be read)"; fi
  body="$body"$'\n\n'"Not re-run automatically: $why. Triage: doc/CI.md (\"Release finish and post-release\"); rerun ci.yml and windows.yml tag runs together when both failed."
fi
body="$body"$'\n\n'"$marker"
{ echo "## Tag run $TAG ($what, attempt $ATTEMPT): $CONCLUSION"; echo; echo "$body"; } >> "$SUM"
echo "$body"

# Where to say it: the merged release PR, else an issue.
pr=""
if p=$(api "repos/$R/pulls?head=${R%%/*}:release/$V&base=main&state=all&per_page=10" \
    --jq "[.[] | select(.merged_at != null and .head.repo.full_name == \"$R\")][0].number // empty"); then pr=$p; fi
post() {  # post ISSUE-OR-PR-NUMBER: comment once per run and attempt
  local n=$1
  if mine=$(api --paginate "repos/$R/issues/$n/comments?per_page=100" --jq '.[] | select(.user.login == "github-actions[bot]") | .body') \
     && [[ "$mine" == *"$marker"* ]]; then
    echo "#$n already has the alarm for run $RUN_ID attempt $ATTEMPT"; return 0
  fi
  api -X POST "repos/$R/issues/$n/comments" -f "body=$body" --jq .html_url
}
if [[ "$pr" =~ ^[0-9]+$ ]]; then
  post "$pr" && exit 0
  echo "::warning::could not comment on PR #$pr; trying an issue"
fi
title="Release $TAG: tag run failed"
# An unreadable list opens a new issue: a duplicate beats a missed alarm.
iss=$(api --paginate "repos/$R/issues?state=open&per_page=100" --jq ".[] | select(.pull_request == null and .title == \"$title\") | .number" | head -1)
if [[ "$iss" =~ ^[0-9]+$ ]]; then post "$iss" && exit 0
else api -X POST "repos/$R/issues" -f "title=$title" -f "body=$body" --jq .html_url && exit 0
fi
echo "::error::could not report the red tag run $RUN_ID of $TAG on a PR or an issue"
exit 1
