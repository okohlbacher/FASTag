#!/usr/bin/env bash
# wait-release-gates.sh <workflow file> <release> <release id> <dir> [seconds]
# wait-release-gates.sh recheck <workflow file> <run id> <attempt> [job]
# wait-release-gates.sh gui <release> <dir> [seconds]
#
# ci.yml publishes; this is how it waits for windows.yml. windows.yml's
# release-complete, once every Windows gate passed and its two files are on
# the release with the right digests, uploads the receipt release-gates-<release>
# (gates.json: release, release_id, commit, run, run_attempt, event, ref,
# pair and the files with size and sha256). Only one run of <workflow file>
# can give it:
#
#   <release> a v* tag: the NEWEST push run of that tag (event push,
#     head_branch <release>, head_sha $GITHUB_SHA; receipt event push, ref
#     refs/tags/<release>). Older push runs of the tag neither count nor stop
#     the wait;
#   <release> a ci-promotion-test-* draft: the workflow_dispatch run of
#     $GITHUB_SHA dispatched with the same pair id (input pair, env PAIR):
#     the receipt must carry it. No time window: two dispatch pairs of one
#     draft never satisfy each other.
#
# and only from its LATEST attempt: the receipt must name this release,
# release id, commit, that run and that attempt, and that attempt's
# release-complete job must have succeeded. The receipt goes into <dir>.
# The newest tag push run's latest attempt failed (completed, not success):
# fails at once. It completed GREEN but cannot give the receipt (its
# release-complete did not pass, or its receipt names another release id,
# attempt or commit -- v1.21.0's second draft): fails at once too, naming
# the run, the attempt and both release ids. Otherwise the wait ends after
# [seconds] (default 5400) and fails; the release stays a draft.
#
# A GitHub API error is "not known", never "no run": asked again at the next
# poll, and GATES_UNKNOWN_MAX (5) polls in a row that cannot tell fail with
# the reason (also in gui mode). An HTTP 502 once read as "nothing there"
# kept a gate waiting 99 minutes. Job lists are read with every page, and an
# empty or odd page is not known either.
#
# recheck (right before the publish): the accepted run's latest attempt is
# still <attempt>, its [job] (default release-complete) passed, and the run,
# if completed, succeeded. Anything else (a re-run started, failed or is
# going): exit 1, and the release stays a draft. A read that fails (or an
# empty or odd 200 body) is asked again, RECHECK_TRIES (5) times,
# RECHECK_SLEEP*i s apart (10: about 100 s); then exit 3, "unknown (GitHub
# API error)", never "no longer passed".
#
# gui (the GUI release gate, owner decision 2026-12-04, doc/CI.md "The GUI
# release gate"): a release is published only after a gui-matrix.yml run
# passed on the tag's tree. That run is the candidate's: gui-matrix.yml
# dispatched with candidate=true on the release branch (tools/
# release-preflight.sh --dispatch does it), which tests that commit's own
# candidate builds (the oracle, gui-replay with the e2e suite in Chromium and
# WebKit, the real app on Linux and Windows, coverage) and ends in job "gui
# release gate", which uploads the receipt gui-release-gate (gates.json:
# tree, commit, cli_sha, run, run_attempt). Accepted: a workflow_dispatch run
# of gui-matrix.yml, newest first, whose head commit has the tree of
# $GITHUB_SHA, whose LATEST attempt's "gui release gate" job passed, and whose
# receipt names that tree, that commit as both commit and cli_sha, that run
# and that attempt. Its run and attempt go to $GITHUB_OUTPUT (run=, attempt=)
# and the receipt into <dir>. While a run of the tree is still going it waits,
# up to [seconds] (default 3600); none, or only failed ones: exit 1.
#
# Needs GH_TOKEN (actions: read), GITHUB_REPOSITORY and GITHUB_SHA.
set -uo pipefail
api() { gh api -H "Accept: application/vnd.github+json" "$@"; }
if [ "${1:-}" = recheck ]; then
  WF="${2:?workflow file}"; RUN="${3:?run id}"; ATT="${4:?attempt}"; JOB="${5:-release-complete}"; REPO="${GITHUB_REPOSITORY:?}"
  [[ "$RUN" =~ ^[0-9]+$ && "$ATT" =~ ^[0-9]+$ ]] || { echo "::error::recheck: odd run/attempt '$RUN' '$ATT'"; exit 2; }
  TRIES=${RECHECK_TRIES:-5}; [[ "$TRIES" =~ ^[1-9][0-9]*$ ]] || TRIES=5
  ERRF=$(mktemp); trap 'rm -f "$ERRF"' EXIT
  # An answer that cannot be read is "unknown" (exit 3), never "no longer passed": an HTTP 502 here once failed the
  # 1.21.4 publish as "gui release gate no longer passed".
  unknown() {
    echo "::error::$WF run $RUN attempt $ATT: unknown ($1 after $TRIES tries: $(tail -1 "$ERRF" 2>/dev/null | tr -d '\r')): not known whether $JOB still stands; not publishing. A GitHub API error, not a failed gate: re-run the failed jobs of this run (gh run rerun <this run> --failed) once the API answers."
    exit 3
  }
  # read_try <out-var> <check> <command...>: up to TRIES tries, RECHECK_SLEEP*i s apart; rc 1 when none answered.
  # <check> is a regex the whole answer must match (an empty or odd 200 body is not an answer).
  read_try() {
    local _v=$1 _re=$2 _i _o; shift 2
    for ((_i = 1; _i <= TRIES; _i++)); do
      if _o=$("$@" 2> "$ERRF") && [[ "$_o" =~ $_re ]]; then printf -v "$_v" '%s' "$_o"; return 0; fi
      [ -s "$ERRF" ] || echo "odd answer: '${_o:0:200}'" > "$ERRF"
      [ "$_i" = "$TRIES" ] || sleep $((_i * ${RECHECK_SLEEP:-10}))
    done
    return 1
  }
  # Gate job of the workflow that accepted this run, for the recovery text (a superseded attempt needs that job
  # re-run: `--failed` keeps its outputs, which name the old attempt).
  case "$WF" in gui-matrix.yml) GATEJOB="GUI release gate" ;; *) GATEJOB="$WF release gates" ;; esac
  superseded() {
    echo "::error::$WF run $RUN is at attempt $1, not the gated attempt $ATT (re-run since it was accepted): not publishing. Re-run the job '$GATEJOB' of this run (it re-runs release-complete), or the whole run; not --failed, which keeps the old attempt."
    exit 1
  }
  # shellcheck disable=SC2329  # called through read_try
  run_state() { api "repos/$REPO/actions/runs/$RUN" --jq '"\(.run_attempt) \(.status) \(.conclusion)"'; }
  # Every page a job list; the job's state in that attempt: success (every entry of that name passed), absent, or
  # the first other conclusion ("pending" when it has none: inconsistent for an attempt that was accepted).
  # shellcheck disable=SC2329  # called through read_try
  jobs_state() {
    api "repos/$REPO/actions/runs/$RUN/attempts/$ATT/jobs?per_page=100" --paginate \
      | jq -ers --arg j "$JOB" 'if length == 0 or any(.[]; (.jobs | type) != "array") then error("no job list")
          else [.[].jobs[] | select(.name == $j)] as $m
            | if ($m | length) == 0 then "absent" elif all($m[]; .conclusion == "success") then "success"
              else ([$m[] | select(.conclusion != "success") | .conclusion // "pending"][0]) end end'
  }
  # One observation: the run, the jobs of the attempt, the run again (a re-run starting in between must not pass).
  # An inconsistent one (attempt below the gated one: a lagging read; a completed run without a conclusion; the job
  # without a conclusion; the two run reads disagreeing) is asked again like an API error.
  st="" st2="" js=""   # set by read_try (printf -v)
  for ((k = 1; k <= TRIES; k++)); do
    read_try st '^[0-9]+ [a-z_]+ ' run_state || unknown "the run could not be read"
    read -r latest status conclusion <<< "$st"
    [ "$latest" -le "$ATT" ] || superseded "$latest"
    # Consistent: completed with a conclusion, or not completed (queued, in_progress, waiting, ...) without one.
    if [ "$latest" = "$ATT" ] && { { [ "$status" = completed ] && [ "$conclusion" != null ]; } || { [ "$status" != completed ] && [ "$conclusion" = null ]; }; }; then
      read_try js '^[a-z_]+$' jobs_state || unknown "the jobs of the attempt could not be read"
      read_try st2 '^[0-9]+ [a-z_]+ ' run_state || unknown "the run could not be read again"
      [ "${st2%% *}" -le "$ATT" ] || superseded "${st2%% *}"
      if [ "$st2" = "$st" ] && [ "$js" != pending ]; then break; fi
      echo "inconsistent answers (run '$st', then '$st2'; $JOB $js): asking again" > "$ERRF"
    else
      echo "inconsistent answer: run '$st' for gated attempt $ATT" > "$ERRF"
    fi
    cat "$ERRF"
    [ "$k" -lt "$TRIES" ] || unknown "the run gave no consistent answer"
    sleep $((k * ${RECHECK_SLEEP:-10}))
  done
  [ "$js" = success ] || { echo "::error::$WF run $RUN attempt $ATT: $JOB no longer passed ($js): not publishing"; exit 1; }
  if [ "$status" = completed ] && [ "$conclusion" != success ]; then
    echo "::error::$WF run $RUN attempt $ATT completed $conclusion: not publishing"; exit 1
  fi
  echo "$WF run $RUN attempt $ATT still stands ($status${conclusion:+ $conclusion})"
  exit 0
fi
if [ "${1:-}" = gui ]; then
  REL="${2:?release}"; DIR="${3:?dir}"; WAIT="${4:-3600}"
  REPO="${GITHUB_REPOSITORY:?}"; SHA="${GITHUB_SHA:?}"
  HERE=$(cd "$(dirname "$0")" && pwd)
  GWF=gui-matrix.yml GJOB="gui release gate" GART=gui-release-gate
  [[ "$WAIT" =~ ^[0-9]+$ ]] || { echo "::error::gui gate: odd wait '$WAIT'"; exit 2; }
  # Trees by commit, looked up once per commit for the whole wait (a poll
  # lists up to 100 runs); a failed lookup is not cached and counts as
  # unknown (the run may be ours: keep waiting), never as another tree.
  TC=$(mktemp -d); trap 'rm -rf "$TC"' EXIT
  # tree_of <commit>: its tree; rc 1 not known (gh's error in $TC/terr; a 404 too: a commit a run was started on
  # exists, so a 404 is a lagging replica, not "another tree").
  tree_of() {
    [[ "$1" =~ ^[0-9A-Za-z]+$ ]] || { echo "odd commit id '$1'" > "$TC/terr"; return 1; }   # also a safe file name
    if [ ! -s "$TC/$1" ]; then
      if api "repos/$REPO/git/commits/$1" --jq '.tree.sha' > "$TC/$1.tmp" 2> "$TC/terr" && [[ "$(cat "$TC/$1.tmp")" =~ ^[0-9a-f]{40}$ ]]; then
        mv "$TC/$1.tmp" "$TC/$1"
      else
        rm -f "$TC/$1.tmp"
        [ -s "$TC/terr" ] || echo "odd answer for commit $1" > "$TC/terr"
        return 1
      fi
    fi
    cat "$TC/$1"
  }
  # The tag's own tree: asked three times (one HTTP 502 must not fail the gate).
  for i in 1 2 3; do
    TREE=$(tree_of "$SHA") && break
    [ "$i" = 3 ] || sleep $((i * ${GATES_POLL:-60} / 6))
  done
  [[ "${TREE:-}" =~ ^[0-9a-f]{40}$ ]] || { echo "::error::gui gate: cannot read the tree of $SHA (GitHub API: $(tail -1 "$TC/terr" 2>/dev/null)): unknown; not publishing"; exit 1; }
  end=$(( $(date +%s) + WAIT ))
  unknown=0
  while :; do
    # going: runs of this tree still running, or whose state could not be
    # read this time (API errors are asked again, not taken for "no
    # candidate"). why: this poll could not read the run list, or the jobs or
    # receipt of a run of this tree; GATES_UNKNOWN_MAX such polls in a row
    # fail -- unless another run of the tree is still running (a run that
    # cannot be read must not cut off one that may still pass; the deadline
    # bounds that). (A run whose commit cannot be read is waited for, and
    # counts as not known: it may be of this tree.)
    going=0; why=""; listfail=0; running=0
    # The body must be a run list: an empty or odd 2xx body is "not known", never "no runs".
    if ! runs=$(api "repos/$REPO/actions/workflows/$GWF/runs?event=workflow_dispatch&per_page=100" 2> "$TC/err" \
          | jq -er '(.workflow_runs | arrays) as $r | ($r | sort_by(.id) | reverse | .[] | "\(.id) \(.run_attempt) \(.status) \(.conclusion) \(.head_sha)"), ""'); then
      why="the $GWF runs could not be listed (GitHub API: $(tr '\n' ' ' < "$TC/err"))"
      runs=""; going=1; listfail=1
    fi
    while read -r id attempt status conclusion head; do
      [ -n "$id" ] || continue
      if ! t=$(tree_of "$head"); then
        # Not known: waited for (it may be this tree's run), and counted toward GATES_UNKNOWN_MAX.
        why="the commit ${head:0:12} of $GWF run $id could not be read (GitHub API: $(tail -1 "$TC/terr" 2>/dev/null))"
        going=$((going + 1)); continue
      fi
      [ "$t" = "$TREE" ] || continue
      if ! ok=$(api "repos/$REPO/actions/runs/$id/attempts/$attempt/jobs?per_page=100" --paginate 2> "$TC/err" \
                | jq -ers --arg j "$GJOB" 'if length == 0 or any(.[]; (.jobs | type) != "array") then error("no job list")
                                           else [.[].jobs[] | select(.name == $j and .conclusion == "success")] | length end'); then
        why="the jobs of $GWF run $id attempt $attempt could not be read (GitHub API: $(tr '\n' ' ' < "$TC/err"))"
        going=$((going + 1)); continue
      fi
      if [ "${ok:-0}" -ge 1 ]; then
        rm -rf "$DIR"
        if ! bash "$HERE/fetch-artifact.sh" "$id" "$GART" "$DIR" 3 120 > /dev/null; then
          echo "$GWF run $id attempt $attempt: its receipt could not be fetched (retrying)"
          why="the receipt of $GWF run $id could not be fetched"
          going=$((going + 1)); continue
        fi
        if jq -e --arg t "$TREE" --arg h "$head" --argjson run "$id" --argjson att "$attempt" \
             '.tree == $t and .commit == $h and .cli_sha == $h and .run == $run and .run_attempt == $att' \
             "$DIR/gates.json" > /dev/null; then
          echo "$GWF run $id (attempt $attempt, commit ${head:0:12}): the GUI matrix passed on tree ${TREE:0:12} for $REL"
          printf 'run=%s\nattempt=%s\n' "$id" "$attempt" >> "${GITHUB_OUTPUT:-/dev/null}"
          exit 0
        fi
        echo "$GWF run $id attempt $attempt: its receipt is not for tree ${TREE:0:12} at ${head:0:12} from this attempt"
        continue
      fi
      [ "$status" = completed ] || { going=$((going + 1)); running=$((running + 1)); }
    done <<< "$runs"
    if [ -n "$why" ] && [ "$listfail" = 0 ] && [ "$running" -gt 0 ]; then
      echo "gui gate: $why (another run of the tree is still running: waiting for it)"
    elif [ -n "$why" ]; then
      unknown=$((unknown + 1))
      echo "gui gate: not known this time ($unknown of ${GATES_UNKNOWN_MAX:-5} in a row): $why"
      [ "$unknown" -lt "${GATES_UNKNOWN_MAX:-5}" ] \
        || { echo "::error::gui gate: $why, ${GATES_UNKNOWN_MAX:-5} polls in a row; not known whether the GUI matrix passed on tree ${TREE:0:12}: not publishing"; exit 1; }
    else
      unknown=0
    fi
    if [ "$going" = 0 ]; then
      echo "::error::no gui-matrix.yml candidate run (dispatch with candidate=true; tools/release-preflight.sh --dispatch) passed on tree ${TREE:0:12} of $REL, and none is running: not publishing"
      exit 1
    fi
    [ "$(date +%s)" -lt "$end" ] || { echo "::error::no gui-matrix.yml run of tree ${TREE:0:12} passed within ${WAIT} s; the release stays a draft"; exit 1; }
    echo "waiting for $going gui-matrix.yml run(s) of tree ${TREE:0:12}, running or unreadable ($(( end - $(date +%s) )) s left)"
    sleep "${GATES_POLL:-60}"
  done
fi
WF="${1:?workflow file}"; REL="${2:?release}"; RID="${3:?release id}"; DIR="${4:?dir}"; WAIT="${5:-5400}"
REPO="${GITHUB_REPOSITORY:?}"; SHA="${GITHUB_SHA:?}"
HERE=$(cd "$(dirname "$0")" && pwd)
NAME="release-gates-$REL"
case "$REL" in
  v[0-9]*) MODE=tag ;;
  ci-promotion-test-*) MODE=draft ;;
  *) echo "::error::wait-release-gates.sh: '$REL' is neither a v* tag nor a ci-promotion-test-* draft"; exit 2 ;;
esac
[[ "$RID" =~ ^[0-9]+$ ]] || { echo "::error::wait-release-gates.sh: '$RID' is not a release id"; exit 2; }
PAIR="${PAIR:-}"
if [ "$MODE" = draft ]; then
  [[ "$PAIR" =~ ^[A-Za-z0-9._-]{1,64}$ ]] || { echo "::error::wait-release-gates.sh: a ci-promotion-test-* draft needs the dispatch pair id (PAIR), got '$PAIR'"; exit 2; }
fi
end=$(( $(date +%s) + WAIT ))
ERRF=$(mktemp); trap 'rm -f "$ERRF"' EXIT

# receipt <run id> <attempt>: rc 0 with the receipt in $DIR when that attempt passed its gates; 1 its
# release-complete has not ended (yet); 2 not known (a GitHub API error, an empty or odd body, a failed download);
# 3 the receipt is not this release's (another release, release id, commit, run, attempt or pair); 4 its
# release-complete ended without success; 5 its release-complete job is absent, or it has no receipt of that name
# (in draft mode: another draft's run; on a tag, final only when seen on two polls in a row: a listing may lag).
# $WHY says which.
receipt() {
  local id=$1 attempt=$2 rc_state names
  WHY=""
  rc_state=$(api "repos/$REPO/actions/runs/$id/attempts/$attempt/jobs?per_page=100" --paginate 2> "$ERRF" \
    | jq -ers 'if length == 0 or any(.[]; (.jobs | type) != "array") then error("no job list") else
              ([.[].jobs[] | select(.name == "release-complete")][0]) as $j
              | if $j == null then "absent" elif $j.conclusion == null then "pending" else $j.conclusion end end') \
    || { WHY="the jobs of $WF run $id attempt $attempt could not be read: $(tr '\n' ' ' < "$ERRF")"; return 2; }
  case "$rc_state" in
    success) ;;
    pending) WHY="release-complete of $WF run $id attempt $attempt has not ended"; return 1 ;;
    absent) WHY="$WF run $id attempt $attempt has no release-complete job"; return 5 ;;
    *) WHY="release-complete of $WF run $id attempt $attempt ended $rc_state"; return 4 ;;
  esac
  # Every page must be an artifact list (one odd page is "not known", not "no receipt").
  names=$(api "repos/$REPO/actions/runs/$id/artifacts?per_page=100" --paginate 2> "$ERRF" \
    | jq -ers 'if length == 0 or any(.[]; (.artifacts | type) != "array") then error("no artifact list")
               else [.[] | .artifacts[] | select(.expired == false) | .name] | join("\n") end') \
    || { WHY="the artifacts of $WF run $id could not be listed: $(tr '\n' ' ' < "$ERRF")"; return 2; }
  grep -qxF "$NAME" <<< "$names" || { WHY="$WF run $id has no receipt $NAME"; return 5; }
  bash "$HERE/fetch-artifact.sh" "$id" "$NAME" "$DIR" 3 120 > /dev/null \
    || { WHY="the receipt $NAME of $WF run $id could not be fetched"; return 2; }
  jq -e --arg r "$REL" --arg s "$SHA" --argjson rid "$RID" --argjson run "$id" --argjson att "$attempt" \
    --arg mode "$MODE" --arg pair "$PAIR" \
    '.release == $r and .release_id == $rid and .commit == $s and .run == $run and .run_attempt == $att and (.files | length) > 0
     and (if $mode == "tag" then .event == "push" and .ref == "refs/tags/\($r)"
          else .event == "workflow_dispatch" and .pair == $pair end)' \
    "$DIR/gates.json" > /dev/null || {
      WHY="its receipt names $(jq -c '{release, release_id, commit, run, run_attempt, event, ref, pair}' "$DIR/gates.json" 2>/dev/null || echo 'nothing readable')"
      echo "$WF run $id attempt $attempt: its receipt is not for $REL ($RID) at $SHA from this attempt: $WHY"
      return 3; }
}
# current <run id>: the run read directly (not from the list): prints "<attempt> <status> <conclusion>"; rc 2 (and
# why) when it cannot be read or the answer is odd.
current() {
  local st a status conclusion
  st=$(api "repos/$REPO/actions/runs/$1" --jq '"\(.run_attempt) \(.status) \(.conclusion)"' 2> "$ERRF") \
    || { echo "$WF run $1 could not be read: $(tr '\n' ' ' < "$ERRF")"; return 2; }
  read -r a status conclusion <<< "$st"
  [[ "$a" =~ ^[0-9]+$ ]] && [ -n "$status" ] || { echo "$WF run $1: odd answer '$st'"; return 2; }
  echo "$a $status $conclusion"
}
# settled <run id> <attempt>: rc 0 when the run, read directly, is still at <attempt> and completed with a
# conclusion; it prints the conclusion. 1: a re-run started since the list, or no conclusion yet (not settled);
# 2: not readable (it prints why).
settled() {
  local st a status conclusion
  st=$(current "$1") || { echo "$st"; return 2; }
  read -r a status conclusion <<< "$st"
  [ "$a" = "$2" ] && [ "$status" = completed ] && [ -n "$conclusion" ] && [ "$conclusion" != null ] || return 1
  echo "$conclusion"
}

unknown=0; strike=""
while :; do
  # Newest first. A failed listing, or an empty or odd body, is "not known" (asked again), never "no run".
  # progressing: in draft mode, a dispatch still running whose release-complete has not ended (this pair's run may
  # be it): another run that cannot be read does not count toward GATES_UNKNOWN_MAX then (the deadline bounds it).
  poll_unknown=""; progressing=0; last_strike=$strike; strike=""
  if ! runs=$(api "repos/$REPO/actions/workflows/$WF/runs?head_sha=$SHA&per_page=100" 2> "$ERRF" \
      | jq -er '(.workflow_runs | arrays) as $r | ($r | sort_by(.id) | reverse | .[] | "\(.id) \(.run_attempt) \(.event) \(.status) \(.conclusion) \(.head_branch)"), ""'); then
    poll_unknown="the $WF runs of $SHA could not be listed: $(tr '\n' ' ' < "$ERRF")"; runs=""
  fi
  while read -r id attempt event status conclusion branch; do
    [ -n "$id" ] || continue
    if [ "$MODE" = tag ]; then
      [ "$event" = push ] && [ "$branch" = "$REL" ] || continue
    else
      [ "$event" = workflow_dispatch ] || continue
    fi
    receipt "$id" "$attempt"; r=$?
    if [ "$r" = 0 ]; then
      # Still that attempt (a re-run started since the list supersedes the receipt: the publish's recheck would
      # refuse it, so wait for the new attempt's instead).
      if ! cur=$(current "$id"); then poll_unknown="$cur"
      elif [ "${cur%% *}" = "$attempt" ]; then
        echo "$WF run $id (attempt $attempt, $event): its gates passed for $REL ($RID) at $SHA"
        exit 0
      else
        echo "$WF run $id: a receipt of attempt $attempt, but the run is at attempt ${cur%% *} now: waiting for that one"
        r=1
      fi
    fi
    # A run still going may not list its release-complete job or receipt yet: pending, not final.
    [ "$r" = 5 ] && [ "$status" != completed ] && r=1
    [ "$r" = 2 ] && poll_unknown="$WHY"
    [ "$r" = 1 ] && [ "$status" != completed ] && progressing=$((progressing + 1))
    if [ "$MODE" = tag ]; then
      # A completed run decides only once read directly at the same attempt (a re-run started since the list
      # keeps the wait going).
      c=""; sr=1
      if [ "$status" = completed ] && { [ "$conclusion" != success ] || [ "$r" -ge 3 ]; }; then
        c=$(settled "$id" "$attempt"); sr=$?
        [ "$sr" = 2 ] && poll_unknown="$c"
      fi
      if [ "$sr" = 0 ]; then
        if [ "$c" != success ]; then
          echo "::error::$WF run $id of $REL (attempt $attempt) completed ($c) without passing its release gates; not publishing. Re-run its failed jobs too (gh run rerun $id --failed; e.g. its job version found no draft when this run's version had failed), then this job."
          exit 1
        fi
        # No release-complete job, or no receipt: final only when the previous poll saw the same (a lagging listing).
        if [ "$r" = 5 ] && [ "$last_strike" != "$id/$attempt" ]; then
          echo "$WHY; asking once more before failing"; strike="$id/$attempt"; r=1
        fi
        if [ "$r" -ge 3 ]; then
          # Completed green, and no receipt for this release can come from it any more (v1.21.0 waited 349
          # minutes for a receipt that named the tag's other draft).
          echo "::error::$WF run $id of $REL (attempt $attempt) completed green without a receipt for release id $RID at $SHA: $WHY. No receipt can come from it; not publishing (doc/CI.md, stuck-release triage: compare the drafts' release ids)"
          exit 1
        fi
      fi
      break  # only the newest push run of the tag counts
    fi
  done <<< "$runs"
  if [ -n "$poll_unknown" ] && [ "$progressing" -gt 0 ]; then
    echo "not known this time: $poll_unknown (a dispatch of this commit is still running: waiting for it)"
  elif [ -n "$poll_unknown" ]; then
    unknown=$((unknown + 1))
    echo "not known this time ($unknown of ${GATES_UNKNOWN_MAX:-5} in a row): $poll_unknown"
    [ "$unknown" -lt "${GATES_UNKNOWN_MAX:-5}" ] \
      || { echo "::error::$WF's release gates for $REL could not be read ${GATES_UNKNOWN_MAX:-5} times in a row: $poll_unknown; the release stays a draft"; exit 1; }
  else
    unknown=0
  fi
  [ "$(date +%s)" -lt "$end" ] || { echo "::error::no $WF run of $SHA passed its release gates for $REL within ${WAIT} s; the release stays a draft"; exit 1; }
  echo "waiting for $WF's release gates for $REL ($(( end - $(date +%s) )) s left)"
  sleep "${GATES_POLL:-60}"
done
