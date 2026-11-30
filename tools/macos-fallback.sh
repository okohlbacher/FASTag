#!/usr/bin/env bash
# tools/macos-fallback.sh [options] <run-id>
#
# The macOS fallback (doc/CI.md): when a run's macOS jobs got no GitHub-hosted
# runner -- still queued after --min-queued minutes, or cancelled before a
# single step ran -- dispatch the same workflow on the same branch again with
# macos_runner=studio, so its macOS jobs run on the owner's self-hosted Mac
# Studio. Prints the new run's URL. GitHub Actions has no automatic fallback
# between runners; this is the manual (or watch-triggered) one.
#
# Only ci.yml, test-matrix.yml and gui-matrix.yml (the workflows with a
# macos_runner input), only runs of this repository's own branches other
# than main (never a fork's pull request, never a tag; for main, push a
# branch at its head first), only for the repository owner (the runner
# refuses anyone else). A dispatch's other inputs come from its
# dispatch-inputs artifact; a push, pull_request or schedule run is
# re-dispatched with the defaults. The dispatch tests the branch as it is
# NOW: a pull_request run tested the merge with main, a moved branch tested
# an older head (both are said).
#
#   --min-queued M   a macOS job that waited M minutes (default 20) for a
#                    runner counts as stuck: still queued, or cancelled after
#                    that long without a runner or a step (a job cancelled
#                    sooner was most likely superseded by a newer push); one
#                    that failed without a runner or a step (an unknown
#                    label) counts at once
#   --cancel         cancel the original run once the new one exists (it may
#                    sit queued for up to a day otherwise)
#   --force          dispatch even when no macOS job is stuck
#   -f key=value     override (or add) an input of the new dispatch
#   -n, --dry-run    print what would be dispatched, dispatch nothing
#
# Exit 0: dispatched (or would, with -n); 3: nothing stuck yet (the run goes
# on); 4: the run finished with nothing to fall back for; 1: refused.
# Env: REPO (default okohlbacher/FASTag). Needs gh (authenticated) and jq.
set -euo pipefail
REPO=${REPO:-okohlbacher/FASTag}
MINQ=20 CANCEL=0 FORCE=0 DRY=0 RUN=""
OVR=()
die() { echo "macos-fallback: $*" >&2; exit 1; }
while [ $# -gt 0 ]; do
  case "$1" in
    --min-queued) MINQ=${2:?}; shift 2 ;;
    --cancel) CANCEL=1; shift ;;
    --force) FORCE=1; shift ;;
    -n|--dry-run) DRY=1; shift ;;
    -f) [[ "${2:-}" =~ ^[a-z_]+=.*$ ]] || die "-f wants key=value, not '${2:-}'"; OVR+=("$2"); shift 2 ;;
    -h|--help) sed -n '2,/^set -euo/p' "$0" | sed -e '$d' -e 's/^# \{0,1\}//'; exit 0 ;;
    -*) die "unknown option $1" ;;
    *) [ -z "$RUN" ] || die "one run id"; RUN=$1; shift ;;
  esac
done
[[ "$RUN" =~ ^[0-9]+$ ]] || die "usage: tools/macos-fallback.sh [--min-queued M] [--cancel] [--force] [-f k=v]... [-n] <run-id>"
[[ "$MINQ" =~ ^[0-9]+$ ]] || die "--min-queued wants minutes"
command -v gh >/dev/null && command -v jq >/dev/null || die "needs gh and jq"

R=$(gh api "repos/$REPO/actions/runs/$RUN") || die "cannot read run $RUN of $REPO"
WF=$(jq -r '.path | sub("@.*$"; "") | split("/") | last' <<< "$R")
EVENT=$(jq -r .event <<< "$R")
BRANCH=$(jq -r .head_branch <<< "$R")
SHA=$(jq -r .head_sha <<< "$R")
HEADREPO=$(jq -r '.head_repository.full_name // ""' <<< "$R")
STATUS=$(jq -r .status <<< "$R")
URL=$(jq -r .html_url <<< "$R")
echo "run $RUN: $WF, $EVENT on $BRANCH ($STATUS) $URL"

case "$WF" in ci.yml|test-matrix.yml|gui-matrix.yml) ;; *) die "$WF has no macos_runner input (ci.yml, test-matrix.yml, gui-matrix.yml)" ;; esac
[ "$HEADREPO" = "$REPO" ] || die "the run's code comes from $HEADREPO, not $REPO: a fork's code never runs on the studio"
ME=$(gh api user --jq .login) || die "gh is not signed in"
OWNER=${REPO%%/*}
[ "$ME" = "$OWNER" ] || die "only $OWNER can use the studio runner (gh is signed in as $ME)"
[ "$BRANCH" != main ] || die "not on main (its caches and artifacts are what tags and nightly tests read): git push origin $SHA:refs/heads/studio/main, then dispatch that branch (doc/CI.md)"
gh api "repos/$REPO/git/ref/heads/$BRANCH" --jq .object.sha > /dev/null 2>&1 \
  || die "'$BRANCH' is not a branch of $REPO (a tag, or deleted): tags and releases stay GitHub-hosted"
NOW_SHA=$(gh api "repos/$REPO/git/ref/heads/$BRANCH" --jq .object.sha)

# The macOS jobs: those GitHub gave a macos-* label (all attempts' latest).
JOBS=$(gh api --paginate "repos/$REPO/actions/runs/$RUN/jobs?per_page=100" --jq '.jobs[]' | jq -s .) \
  || die "cannot read the jobs of run $RUN"
MAC=$(jq '[.[] | select(any(.labels[]?; test("^macos-"; "i")))]' <<< "$JOBS")
NMAC=$(jq length <<< "$MAC")
if [ "$NMAC" -eq 0 ]; then
  echo "run $RUN has no GitHub-hosted macOS job (already on the studio, or none planned yet)"
  if [ "$FORCE" != 1 ]; then [ "$STATUS" = completed ] && exit 4; exit 3; fi
fi
NOWS=$(date -u +%s)
STUCK=$(jq --argjson now "$NOWS" --argjson minq "$MINQ" '[.[] | select(
    (.status == "queued"
      and (($now - ((.created_at // .started_at) | fromdateiso8601)) >= $minq * 60))
    or (.status == "completed" and ((.steps // []) | length) == 0 and ((.runner_name // "") == "")
        and (.conclusion == "failure"
             or (.conclusion == "cancelled" and .completed_at != null
                 and (((.completed_at | fromdateiso8601) - ((.created_at // .completed_at) | fromdateiso8601)) >= $minq * 60))))
  ) | "\(.name): \(.status)/\(.conclusion // "-"), runner \(.runner_name // "none"), \((.steps // []) | length) steps"]' <<< "$MAC")
jq -r '.[] | "  macOS job " + .name + ": " + .status + "/" + (.conclusion // "-") + ", runner " + ((.runner_name // "") | if . == "" then "none" else . end) + ", " + (((.steps // []) | length) | tostring) + " steps"' <<< "$MAC"
if [ "$(jq length <<< "$STUCK")" -eq 0 ]; then
  echo "no macOS job without a runner (queued under $MINQ min counts as waiting)"
  if [ "$FORCE" != 1 ]; then
    [ "$STATUS" = completed ] && { echo "run $RUN is finished: nothing to fall back for"; exit 4; }
    exit 3
  fi
  echo "--force: dispatching anyway"
fi

# The new dispatch's inputs: the original dispatch's (its artifact), the overrides, macos_runner=studio.
IN='{}'
if [ "$EVENT" = workflow_dispatch ]; then
  T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
  if gh run download "$RUN" -R "$REPO" -n dispatch-inputs -D "$T" > /dev/null 2>&1 && [ -s "$T/inputs.json" ]; then
    IN=$(jq -c 'with_entries(.value |= (if type == "string" then . else tostring end))' "$T/inputs.json")
  elif [ "$FORCE" = 1 ]; then
    echo "run $RUN has no dispatch-inputs artifact (older than the fallback, or expired): only the -f inputs are given"
  else
    die "run $RUN is a dispatch without a dispatch-inputs artifact: give its inputs with -f and add --force"
  fi
elif [ "$EVENT" != push ] && [ "$EVENT" != pull_request ] && [ "$EVENT" != schedule ]; then
  die "a $EVENT run is not re-dispatched"
fi
for kv in ${OVR[@]+"${OVR[@]}"}; do IN=$(jq -c --arg k "${kv%%=*}" --arg v "${kv#*=}" '.[$k] = $v' <<< "$IN"); done
IN=$(jq -c '.macos_runner = "studio"' <<< "$IN")
if [ "$WF" = ci.yml ]; then
  bad=$(jq -r '[to_entries[] | select((.key | IN("gui_dry_run","gui_full_payload","tap_dry_run","force_rebuild")) and .value == "true"
                or (.key | IN("promote_to","pair")) and .value != "") | .key] | join(", ")' <<< "$IN")
  [ -z "$bad" ] || die "ci.yml with $bad is a release path, GitHub-hosted only: the studio refuses it (doc/CI.md)"
fi
[ "$EVENT" = pull_request ] && echo "note: the pull request's run tested its merge with main; the dispatch tests branch $BRANCH itself"
[ "$NOW_SHA" = "$SHA" ] || echo "note: $BRANCH moved since run $RUN (${SHA:0:10} -> ${NOW_SHA:0:10}): the dispatch tests ${NOW_SHA:0:10}"
echo "dispatch: $WF on $BRANCH with $IN"
[ "$DRY" = 0 ] || { echo "(dry run: nothing dispatched)"; exit 0; }

SINCE=$(date -u +%Y-%m-%dT%H:%M:%SZ)
OUT=$(gh workflow run "$WF" -R "$REPO" --ref "$BRANCH" --json <<< "$IN" 2>&1) || die "dispatch failed: $OUT"
NEW=$(grep -oE 'https://github\.com/[^ ]+/actions/runs/[0-9]+' <<< "$OUT" | head -1 || true)
if [ -z "$NEW" ]; then  # older gh: find the run
  for _ in 1 2 3 4 5 6 7 8 9 10 11 12; do
    NEW=$(gh run list -R "$REPO" --workflow "$WF" --branch "$BRANCH" --event workflow_dispatch --user "$ME" --limit 5 \
            --json url,createdAt --jq "[.[] | select(.createdAt >= \"$SINCE\")][0].url // empty" 2>/dev/null || true)
    [ -n "$NEW" ] && break; sleep 5
  done
fi
[ -n "$NEW" ] || die "dispatched, but the new run did not show up yet (original left as it is): gh run list -R $REPO --workflow $WF --branch $BRANCH"
# Only now, with the replacement running, the original.
if [ "$CANCEL" = 1 ] && [ "$STATUS" != completed ]; then
  gh run cancel "$RUN" -R "$REPO" > /dev/null && echo "cancelled run $RUN" >&2
fi
echo "$NEW"
