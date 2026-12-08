#!/usr/bin/env bash
# shellcheck disable=SC2016  # jq programs and Markdown backticks in single quotes
# tag-run-alarm.sh: a tag run of ci.yml or windows.yml that did not pass is
# reported on GitHub, not left to a local watch (doc/CI.md, "Release finish
# and post-release"; .github/workflows/release-notify.yml, job tag-run). On
# 1.21.3 the ci.yml tag run sat red for 40 minutes: post-release only said
# "not published", and the session's wake-up never came.
#
# It comments on the release PR that was merged for the tag (head
# release/X.Y.Z of this repository into main, preferably the one whose head
# is the tag's commit), mentioning RELEASE_OWNER, with the failed jobs and
# steps and the run link. Without such a PR it comments on the open issue
# "Release vX.Y.Z: tag run failed", or opens it. Once per run and attempt (a
# marker in the comment or the issue's body).
#
# One automatic rerun: when a ci.yml tag run's first attempt ended failure
# only in artifact downloads (the job/step pairs in dl_step; release-complete's
# check of its needs may fail after them), its failed jobs are re-run once
# (rerun-failed-jobs, a single POST) and the comment says so, without a
# mention; attempt 2 is reported with one if it does not pass (cancelled
# too). windows.yml is never re-run here: its receipt is per attempt, and
# ci.yml's windows gate has failed on it already, so both tag runs must be
# re-run together, by hand (stuck-release triage). Nor a failed job that ran
# on a self-hosted runner (the promoted macOS smoke on the Studio's
# mac-studio-test): the rerun's triggering actor is the bot, which the
# Studio's hook refuses, so the owner re-runs it by hand. AUTO_RERUN=false
# switches the rerun off (repository variable RELEASE_AUTO_RERUN).
#
# Env: GH_TOKEN (actions: write, pull-requests: write, issues: write),
# GITHUB_REPOSITORY, RUN_ID, ATTEMPT, TAG, HEAD_SHA (the tag's commit), WF
# (the run's workflow path), RUN_URL, CONCLUSION, RELEASE_OWNER, AUTO_RERUN,
# RETRY_S (between tries). Exit 1 when the alarm could not be posted (the run
# then shows red).
set -uo pipefail
R=${GITHUB_REPOSITORY:?}
SUM=${GITHUB_STEP_SUMMARY:-/dev/null}
RETRY_S=${RETRY_S:-5}
RUN_ID=${RUN_ID:?}; ATTEMPT=${ATTEMPT:?}; TAG=${TAG:?}; WF=${WF:?}; CONCLUSION=${CONCLUSION:-?}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# The download-only steps of a promoted ci.yml tag run, by job (tag_run_alarm_test
# checks that each pair still exists in ci.yml). The smoke jobs' step is shared
# with the candidate-run smoke jobs ("gui-linux .deb on ..."), which a forced
# rebuild runs: only the promoted job names count.
dl_step() {  # dl_step JOB STEP: 0 when STEP of JOB only downloads
  case "$1|$2" in
    "promote-assets|Download the candidate's manifest"|"promote-assets|Download the candidate's files") return 0 ;;
    "promoted .deb on "*"|Fetch the .deb and the tarball") return 0 ;;
    "promoted macOS images|Fetch the promoted images") return 0 ;;
  esac
  return 1
}
AFTER_JOB=release-complete AFTER_STEP="Every job of this release passed"

# api ARGS...: gh api with three tries (reads only); prints the answer, 1 when it failed.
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

# The jobs of this attempt that did not pass, with their runner labels and failed steps:
# name TAB conclusion TAB label,label... (- for none) TAB step=conclusion|step=conclusion...
jobs_ok=1
if ! api --paginate "repos/$R/actions/runs/$RUN_ID/attempts/$ATTEMPT/jobs?per_page=100" \
    --jq '.jobs[] | select(.conclusion != null and .conclusion != "success" and .conclusion != "skipped" and .conclusion != "neutral")
          | [.name, .conclusion, ((.labels // []) | if length == 0 then "-" else join(",") end), ([.steps[]? | select(.conclusion == "failure" or .conclusion == "timed_out" or .conclusion == "cancelled") | "\(.name)=\(.conclusion)"] | join("|"))] | join("\t")' \
    > "$T/bad"; then
  jobs_ok=""
fi
failed=""; bt='`'
if [ -n "$jobs_ok" ]; then
  while IFS=$'\t' read -r jn jc _ js; do
    [ -n "$jn" ] || continue
    item="$bt$jn$bt ($jc"
    if [ -n "$js" ]; then
      IFS='|' read -r -a steps <<< "$js"; sl=""
      for x in "${steps[@]}"; do sl="${sl:+$sl, }$bt${x%=*}$bt$([ "${x##*=}" = failure ] || echo " ${x##*=}")"; done
      item="$item, step $sl"
    fi
    failed="${failed:+$failed; }$item)"
  done < "$T/bad"
fi

# May this attempt be re-run automatically?
why=""
if [ -z "$can_rerun" ]; then why="windows.yml is not re-run automatically (rerun both tag runs together)"
elif [ "${AUTO_RERUN:-true}" = false ]; then why="automatic rerun is off (RELEASE_AUTO_RERUN=false)"
elif [ "$CONCLUSION" != failure ]; then why="the run ended $CONCLUSION"
elif [ "$ATTEMPT" != 1 ]; then why="attempt $ATTEMPT: the automatic rerun is once per run"
elif [ -z "$jobs_ok" ]; then why="its jobs could not be read"
elif [ ! -s "$T/bad" ]; then why="no failed job is listed"
else
  dl=0
  while IFS=$'\t' read -r jn jc jl js; do
    [ -n "$jn" ] || continue
    case ",$jl," in *,self-hosted,*) why="$bt$jn$bt ran on a self-hosted runner ($jl), whose hook refuses the bot's rerun: rerun it by hand (gh run rerun $RUN_ID --failed)"; break ;; esac
    if [ "$jn" = "$AFTER_JOB" ] && [ "$jc" = failure ] && [ "$js" = "$AFTER_STEP=failure" ]; then continue; fi
    if [ "$jc" != failure ] || [ -z "$js" ]; then why="$bt$jn$bt ended $jc${js:+ in ${js//=/ }}, not in a download"; break; fi
    IFS='|' read -r -a steps <<< "$js"
    for x in "${steps[@]}"; do
      st=${x%=*} sc=${x##*=}
      [ "$sc" = failure ] || { why="$bt$jn$bt: step $bt$st$bt $sc"; break 2; }
      dl_step "$jn" "$st" || { why="$bt$jn$bt failed in $bt$st$bt, not a download"; break 2; }
    done
    dl=1
  done < "$T/bad"
  [ -n "$why" ] || [ "$dl" = 1 ] || why="no download step failed"
fi
rerun=""
if [ -z "$why" ]; then
  # Not if someone re-ran it meanwhile. One POST: a retried POST could start
  # a third attempt; an unclear answer is settled by reading the run.
  if ! cur=$(api "repos/$R/actions/runs/$RUN_ID" --jq '"\(.run_attempt) \(.status)"'); then why="the run could not be read before re-running it"
  elif [ "$cur" != "$ATTEMPT completed" ]; then why="the run is at attempt/status '$cur' already (re-run by someone else)"
  elif gh api -X POST "repos/$R/actions/runs/$RUN_ID/rerun-failed-jobs" > /dev/null 2> "$T/perr"; then rerun=1
  else
    # The POST may have started the rerun anyway (a 5xx, a dropped connection): read the run back, a few times (the
    # new attempt can show late); never POST again. A 4xx answer with the old attempt still there is a refusal;
    # anything else is not known.
    now=""
    for _ in 1 2 3; do
      sleep "$RETRY_S"
      now=$(api "repos/$R/actions/runs/$RUN_ID" --jq .run_attempt) || now=""
      [ "$now" = $((ATTEMPT + 1)) ] && break
    done
    if [ "$now" = $((ATTEMPT + 1)) ]; then rerun=1
    elif [ "$now" = "$ATTEMPT" ] && grep -qE 'HTTP 4[0-9][0-9]' "$T/perr"; then why="the automatic rerun was refused: $(tail -1 "$T/perr")"
    else why="unknown whether the automatic rerun started (the POST answered: $(tail -1 "$T/perr"); the run then read attempt '${now:-unreadable}')"
    fi
  fi
fi

if [ -n "$rerun" ]; then
  body="tag run of $what for $bt$TAG$bt **$CONCLUSION** (attempt $ATTEMPT), only in artifact downloads: ${RUN_URL:-}"
  [ -z "$failed" ] || body="$body"$'\n\n'"Failed: $failed"
  body="$body"$'\n\n'"Re-ran its failed jobs automatically (attempt $((ATTEMPT + 1)); once per run). If attempt $((ATTEMPT + 1)) does not pass, it is reported here with a mention; if it passes, it publishes and post-release reports."
else
  body="${mention}tag run of $what for $bt$TAG$bt **$CONCLUSION** (attempt $ATTEMPT): ${RUN_URL:-}"
  if [ -n "$failed" ]; then body="$body"$'\n\n'"Failed: $failed"
  elif [ -z "$jobs_ok" ]; then body="$body"$'\n\n'"(its jobs could not be read)"; fi
  body="$body"$'\n\n'"Not re-run automatically: $why. Triage: doc/CI.md (\"Release finish and post-release\"); rerun ci.yml and windows.yml tag runs together when both failed."
fi
body="$body"$'\n\n'"$marker"
{ echo "## Tag run $TAG ($what, attempt $ATTEMPT): $CONCLUSION"; echo; echo "$body"; } >> "$SUM"
echo "$body"

# Where to say it: the merged release PR (the one whose head is the tag's
# commit, else the newest merged one), else an issue.
pr=""
if p=$(api "repos/$R/pulls?head=${R%%/*}:release/$V&base=main&state=all&per_page=100" \
    --jq "[.[] | select(.merged_at != null and .head.repo.full_name == \"$R\")] | (map(select(.head.sha == \"${HEAD_SHA:-none}\")) + .)[0].number // empty"); then pr=$p; fi
post() {  # post ISSUE-OR-PR-NUMBER: comment once per run and attempt
  local n=$1 mine
  # The body counts only for the issue this alarm opened (the bot's).
  if mine=$(api "repos/$R/issues/$n" --jq 'select(.user.login == "github-actions[bot]" and .pull_request == null) | .body') && [[ "$mine" == *"$marker"* ]]; then
    echo "#$n already has the alarm for run $RUN_ID attempt $ATTEMPT (its body)"; return 0
  fi
  if mine=$(api --paginate "repos/$R/issues/$n/comments?per_page=100" --jq '.[] | select(.user.login == "github-actions[bot]") | .body') \
     && [[ "$mine" == *"$marker"* ]]; then
    echo "#$n already has the alarm for run $RUN_ID attempt $ATTEMPT"; return 0
  fi
  gh api -X POST "repos/$R/issues/$n/comments" -f "body=$body" --jq .html_url 2> "$T/perr" && return 0
  echo "::warning::could not comment on #$n: $(tail -1 "$T/perr")"; return 1
}
if [[ "$pr" =~ ^[0-9]+$ ]]; then
  post "$pr" && exit 0
  echo "::warning::could not comment on PR #$pr; trying an issue"
fi
title="Release $TAG: tag run failed"
# An unreadable list opens a new issue: a duplicate beats a missed alarm.
iss=$(api --paginate "repos/$R/issues?state=open&per_page=100" --jq ".[] | select(.pull_request == null and .title == \"$title\") | .number" | head -1)
if [[ "$iss" =~ ^[0-9]+$ ]]; then post "$iss" && exit 0
else gh api -X POST "repos/$R/issues" -f "title=$title" -f "body=$body" --jq .html_url && exit 0
fi
echo "::error::could not report the tag run $RUN_ID of $TAG on a PR or an issue"
exit 1
