#!/usr/bin/env bash
# wait-release-gates.sh <workflow file> <release> <release id> <dir> [seconds]
# wait-release-gates.sh recheck <workflow file> <run id> <attempt>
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
# fails at once. Otherwise the wait ends after [seconds] (default 5400) and fails;
# the release stays a draft.
#
# recheck (right before the publish): the accepted run's latest attempt is
# still <attempt>, its release-complete job passed, and the run, if
# completed, succeeded. Anything else (a re-run started, failed or is going):
# exit 1, and the release stays a draft.
#
# Needs GH_TOKEN (actions: read), GITHUB_REPOSITORY and GITHUB_SHA.
set -uo pipefail
api() { gh api -H "Accept: application/vnd.github+json" "$@"; }
if [ "${1:-}" = recheck ]; then
  WF="${2:?workflow file}"; RUN="${3:?run id}"; ATT="${4:?attempt}"; REPO="${GITHUB_REPOSITORY:?}"
  [[ "$RUN" =~ ^[0-9]+$ && "$ATT" =~ ^[0-9]+$ ]] || { echo "::error::recheck: odd run/attempt '$RUN' '$ATT'"; exit 2; }
  st=$(api "repos/$REPO/actions/runs/$RUN" --jq '"\(.run_attempt) \(.status) \(.conclusion)"') || { echo "::error::recheck: cannot read $WF run $RUN"; exit 1; }
  read -r latest status conclusion <<< "$st"
  [ "$latest" = "$ATT" ] || { echo "::error::$WF run $RUN is at attempt $latest, not the gated attempt $ATT: not publishing"; exit 1; }
  ok=$(api "repos/$REPO/actions/runs/$RUN/attempts/$ATT/jobs?per_page=100" \
    | jq -r '[.jobs[] | select(.name == "release-complete" and .conclusion == "success")] | length') || ok=0
  [ "${ok:-0}" -ge 1 ] || { echo "::error::$WF run $RUN attempt $ATT: release-complete no longer passed: not publishing"; exit 1; }
  if [ "$status" = completed ] && [ "$conclusion" != success ]; then
    echo "::error::$WF run $RUN attempt $ATT completed $conclusion: not publishing"; exit 1
  fi
  echo "$WF run $RUN attempt $ATT still stands ($status${conclusion:+ $conclusion})"
  exit 0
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

# receipt <run id> <attempt>: rc 0 with the receipt in $DIR when that attempt passed its gates.
receipt() {
  local id=$1 attempt=$2 ok
  ok=$(api "repos/$REPO/actions/runs/$id/attempts/$attempt/jobs?per_page=100" \
    | jq -r '[.jobs[] | select(.name == "release-complete" and .conclusion == "success")] | length') || return 1
  [ "${ok:-0}" -ge 1 ] || return 1
  bash "$HERE/fetch-artifact.sh" "$id" "$NAME" "$DIR" 3 120 > /dev/null || return 1
  jq -e --arg r "$REL" --arg s "$SHA" --argjson rid "$RID" --argjson run "$id" --argjson att "$attempt" \
    --arg mode "$MODE" --arg pair "$PAIR" \
    '.release == $r and .release_id == $rid and .commit == $s and .run == $run and .run_attempt == $att and (.files | length) > 0
     and (if $mode == "tag" then .event == "push" and .ref == "refs/tags/\($r)"
          else .event == "workflow_dispatch" and .pair == $pair end)' \
    "$DIR/gates.json" > /dev/null || { echo "$WF run $id attempt $attempt: its receipt is not for $REL ($RID) at $SHA from this attempt"; return 1; }
}

while :; do
  # Newest first.
  runs=$(api "repos/$REPO/actions/workflows/$WF/runs?head_sha=$SHA&per_page=100" \
    | jq -r '.workflow_runs | sort_by(.id) | reverse | .[] | "\(.id) \(.run_attempt) \(.event) \(.status) \(.conclusion) \(.head_branch)"') || runs=""
  while read -r id attempt event status conclusion branch; do
    [ -n "$id" ] || continue
    if [ "$MODE" = tag ]; then
      [ "$event" = push ] && [ "$branch" = "$REL" ] || continue
    else
      [ "$event" = workflow_dispatch ] || continue
    fi
    if receipt "$id" "$attempt"; then
      echo "$WF run $id (attempt $attempt, $event): its gates passed for $REL ($RID) at $SHA"
      exit 0
    fi
    if [ "$MODE" = tag ]; then
      if [ "$status" = completed ] && [ "$conclusion" != success ]; then
        echo "::error::$WF run $id of $REL (attempt $attempt) completed ($conclusion) without passing its release gates; not publishing"
        exit 1
      fi
      break  # only the newest push run of the tag counts
    fi
  done <<< "$runs"
  [ "$(date +%s)" -lt "$end" ] || { echo "::error::no $WF run of $SHA passed its release gates for $REL within ${WAIT} s; the release stays a draft"; exit 1; }
  echo "waiting for $WF's release gates for $REL ($(( end - $(date +%s) )) s left)"
  sleep "${GATES_POLL:-60}"
done
