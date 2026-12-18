#!/usr/bin/env bash
# shellcheck disable=SC2016,SC2015  # jq programs in single quotes; A && B || C: C on either failing
# release-finish.sh: the server-side finish of a release (doc/CI.md, "Release
# finish and post-release"; .github/workflows/release-finish.yml).
#
#   release-finish.sh decide   # read-only: may the release PR be merged and tagged now?
#   release-finish.sh apply    # merge and tag what decide decided (RELEASE_TOKEN)
#
# decide (GH_TOKEN: the workflow's token, read access is enough):
#   VERSION   X.Y.Z or release/X.Y.Z (the release branch is release/X.Y.Z)
#   PR        the release PR's number, if the event names it (else: the PR of
#             head release/X.Y.Z, newest first)
#   TRIGGER   gate (the GUI release gate's run completed green) or dispatch
#             (by hand, or release-label-relay.yml when the label was added)
#   DRY_RUN   true: every check is made and reported, nothing is changed; a
#             missing label is reported but does not stop the report
#   TAG       dry run only: evaluate this tag name instead of vX.Y.Z (a
#             rehearsal on a finished release reaches the tag decision)
#   RELEASE_OWNER  the login whose release-approved label counts (required)
#   WAIT_S    gate trigger: how long candidates still running are waited for
#             (default 2700); POLL_S between looks (60)
# It checks, in this order, and stops at the first that fails:
#   1. the PR: head release/X.Y.Z in this repository (never a fork), base
#      main, open or merged (closed unmerged: fail);
#   2. its head commit names X.Y.Z (CMakeLists.txt project(FASTag VERSION));
#   3. the three candidates of the head's tree (tools/release-preflight.sh
#      --candidates, server-side): a workflow_dispatch run on the release branch
#      whose job passed, by tree, for ci.yml "release candidate", windows.yml
#      "release candidate" and gui-matrix.yml "gui release gate". An API error
#      is retried and then fails (never read as "absent"). Runs still going:
#      on the gate trigger waited for up to WAIT_S, otherwise "not ready".
#      A completed red run with no green or running one of the tree: fail.
#      The tag run must also be able to take what passed, asked with the tag
#      run's own lookups (not a copy of them, which drifted: the newest-50
#      rule of 2026-12-06 could call a promotable candidate unpromotable):
#      for ci.yml and windows.yml release-candidate.sh in RC_CHECK_ONLY mode
#      for the head commit (its runs and its parents' by head_sha, the newest
#      100 dispatch runs; every run tried, manifest verified and downloaded,
#      payloads unexpired, no foreign self-hosted runner, latest attempt), for
#      gui-matrix.yml wait-release-gates.sh gui with no wait (the receipt of
#      the tree, commit, run and attempt). Not promotable: "unpromotable",
#      fail; not known (an API error): fail, rerun; a run of the tree still
#      going: pending. windows.yml's tag run asks with signing policy none
#      and signer none (Windows ships unsigned: SIGNPATH_PROJECT_SLUG was
#      empty, and the owner dropped SignPath, #336); so does decide
#      (release_finish_test.sh fails if windows.yml grows a signing path).
#      The lookups are main's copies (this script's directory), the tag run
#      uses the tag tree's: equal as long as the release branch carries
#      main's scripts.
#   4. the tag: on another commit, or lightweight -> fail (never moved). PR
#      merged and the annotated tag on the head commit -> noop (label or not);
#   5. the label release-approved is on the PR, its newest "labeled" event
#      was made by RELEASE_OWNER, after the push that made the branch point at
#      the head (repository activity API): a push after the OK needs the label
#      re-applied (else not-ready, with a comment when the label is stale).
#   Then: merge if the PR is open, tag if the tag is absent.
# Outputs (GITHUB_OUTPUT): result = apply | noop | not-ready | dry-run,
#   pr, sha, tree, tag, version, merge (true/false), tagit (true/false).
#   Exit 1 on fail; the reason is in $FINISH_MSG (a file) for the PR comment.
#
# apply (GH_TOKEN: the workflow's token for comments and every read;
# RELEASE_TOKEN: the owner's fine-grained PAT, contents and pull-requests
# write, for the merge and the tag only; not an App token, whose bot actor
# the Studio runner refuses for the tag run): PR, SHA, TAG, VERSION, MERGE,
# TAGIT from decide. It first runs decide again (no wait): a withdrawn label,
# a moved head/base/tag stop it, a finished release is a noop. Without
# RELEASE_TOKEN it comments the exact commands on the PR and exits 0 (1 if the
# comment fails). Otherwise, before the merge, it waits until GitHub would
# take it (the label itself starts a gui-matrix run on the head, and the
# required "merge gate (gui)" is pending until it ends; 1.25.0): up to
# MERGE_WAIT_S (2400) seconds by the clock, a look every MERGE_POLL_S (60), at
# the PR's head, base, state and merge state and at the newest check run on
# the head of each required check of the base branch (branch protection and
# rulesets, from the API) that did not skip. A moved head or base, a closed
# PR, a failed required check with no pull_request run of its workflow going
# on the head stop it at once. A required check (or the list of them) that
# cannot be read holds the merge like a pending one; at the bound it stops,
# naming the API error. A sleep, or MERGE_FRESH_S (30) seconds, make
# the decision old: it decides again, then looks once more, before the merge
# and before the tag of a PR merged by hand meanwhile (a withdrawn label
# stops it); more than MERGE_DECISIONS_MAX (10) such decisions stop it. Then
# it merges with --match-head-commit SHA (a merge refused by
# the base branch policy is tried again within the same bound, the n-th
# retry after n MERGE_POLL_S), checks that the PR is merged into main with
# head SHA, and pushes the annotated tag TAG on SHA, both with RELEASE_TOKEN:
# a tag pushed with the workflow's own token starts no workflow, and the tag
# run is what promotes and publishes. Then it comments.
#
# Needs gh, jq, git, python3; GITHUB_REPOSITORY.
set -uo pipefail
MODE=${1:?usage: release-finish.sh decide|apply}
R=${GITHUB_REPOSITORY:?}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${GITHUB_OUTPUT:-/dev/null}
SUM=${GITHUB_STEP_SUMMARY:-/dev/null}
MSG=${FINISH_MSG:-/dev/null}
RETRY_S=${RETRY_S:-5}
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
say() { echo "$*"; echo "- $*" >> "$SUM"; }
fail() { echo "::error title=release-finish::$*"; echo "- **FAIL** $*" >> "$SUM"; printf '%s\n' "$*" > "$MSG"; exit 1; }
out() { echo "$1=$2" >> "$OUT"; }

# api ENDPOINT [JQ]: prints the answer. Returns 0, 4 (HTTP 404: absent) or 1
# (anything else after three tries: unknown).
api() {
  local i o
  for i in 1 2 3; do
    # Each try's answer is kept apart: gh prints an error body on stdout too.
    if o=$(gh api "$1" ${2:+--jq "$2"} 2> "$T/err"); then printf '%s\n' "$o"; return 0; fi
    grep -q 'HTTP 404' "$T/err" && return 4
    [ "$i" = 3 ] || sleep $((RETRY_S * i))
  done
  echo "api $1: $(tail -1 "$T/err")" >&2
  return 1
}
# apierr: why the last api call gave no answer (its last error line; none: an empty or odd 200 body).
apierr() { local e; e=$(tail -1 "$T/err" 2> /dev/null); echo "${e:-an empty or odd answer}"; }

comment() {  # comment PR BODY: 1 when the comment could not be posted (warned)
  [ -n "${1:-}" ] || return 0
  gh api -X POST "repos/$R/issues/$1/comments" -f "body=$2" --jq .html_url 2> "$T/cerr" && return 0
  echo "::warning::could not comment on #$1: $(tail -1 "$T/cerr")"; return 1
}

# tag_commit TAG: the commit the tag names ("" when absent), with the tag's
# kind in $T/tagkind (annotated or lightweight); return 1 unknown. Only a 404
# of the ref is "absent": an empty or odd answer, or a 404 while peeling an
# existing tag, is unknown (an empty body once would have read as "no tag").
tag_commit() {
  local ref t s rc
  : > "$T/tagkind"
  ref=$(api "repos/$R/git/ref/tags/$1" '"\(.object.type) \(.object.sha)"'); rc=$?
  [ $rc = 4 ] && { echo ""; return 0; }
  [ $rc = 0 ] && [[ "$ref" =~ ^(tag|commit)\ [0-9a-f]{40}$ ]] || return 1
  read -r t s <<< "$ref"
  if [ "$t" = tag ]; then echo annotated > "$T/tagkind"; else echo lightweight > "$T/tagkind"; fi
  while [ "$t" = tag ]; do   # annotated: peel
    ref=$(api "repos/$R/git/tags/$s" '"\(.object.type) \(.object.sha)"') && [[ "$ref" =~ ^(tag|commit)\ [0-9a-f]{40}$ ]] || return 1
    read -r t s <<< "$ref"
  done
  echo "$s"
}

if [ "$MODE" = decide ]; then
  V=${VERSION:?}; V=${V#release/}
  [[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "not a release version: '$V' (release branches are release/X.Y.Z)"
  BR=release/$V
  DRY=${DRY_RUN:-false}; TRIG=${TRIGGER:-dispatch}
  OWNER=${RELEASE_OWNER:-}
  [ -n "$OWNER" ] || fail "RELEASE_OWNER is empty: set the repository variable RELEASE_OWNER to the login whose release-approved label counts"
  TAG=v$V
  if [ -n "${TAG_OVERRIDE:-}" ]; then
    [ "$DRY" = true ] || fail "the tag input is for dry runs only"
    [[ "$TAG_OVERRIDE" =~ ^v[0-9A-Za-z._-]+$ ]] || fail "odd tag '$TAG_OVERRIDE'"
    TAG=$TAG_OVERRIDE
  fi
  out version "$V"; out tag "$TAG"
  echo "## release-finish $V ($TRIG$([ "$DRY" = true ] && echo ", dry run"))" >> "$SUM"

  # 1. the release PR
  if [ -n "${PR:-}" ]; then
    [[ "$PR" =~ ^[0-9]+$ ]] || fail "odd PR number '$PR'"
    pj=$(api "repos/$R/pulls/$PR") || fail "cannot read PR #$PR"
  else
    pj=$(api "repos/$R/pulls?head=${R%%/*}:$BR&base=${BASE:-main}&state=all&per_page=10" '.[0] // empty') || fail "cannot list the PRs of $BR"
    [ -n "$pj" ] || fail "no pull request from $BR"
  fi
  # A non-blank separator: empty fields (merged_at) keep their place.
  IFS=$'\x1f' read -r PR st merged hrepo href base SHA < <(jq -r '[.number, .state, (.merged_at // ""), (.head.repo.full_name // ""), .head.ref, .base.ref, .head.sha] | map(tostring) | join("\u001f")' <<< "$pj")
  out pr "$PR"; echo "$PR" > "${FINISH_PR:-/dev/null}"
  [ "$hrepo" = "$R" ] || fail "PR #$PR comes from '$hrepo', not $R"
  [ "$href" = "$BR" ] || fail "PR #$PR's head is '$href', not $BR"
  [ "$base" = "${BASE:-main}" ] || fail "PR #$PR goes into '$base', not ${BASE:-main}"
  [[ "$SHA" =~ ^[0-9a-f]{40}$ ]] || fail "PR #$PR: odd head sha '$SHA'"
  if [ "$st" = closed ] && [ -z "$merged" ]; then fail "PR #$PR is closed without a merge"; fi
  TREE=$(api "repos/$R/git/commits/$SHA" .tree.sha) || fail "cannot read commit $SHA"
  [[ "$TREE" =~ ^[0-9a-f]{40}$ ]] || fail "commit $SHA: odd tree '$TREE'"
  out sha "$SHA"; out tree "$TREE"
  say "PR #$PR ($st${merged:+, merged $merged}), head ${SHA:0:12}, tree ${TREE:0:12}"

  # 2. the head names the version
  cm=$(api "repos/$R/contents/CMakeLists.txt?ref=$SHA" .content) || fail "cannot read CMakeLists.txt at $SHA"
  got=$(printf '%s' "$cm" | python3 -c 'import base64,re,sys; t=base64.b64decode(sys.stdin.read()).decode(); m=re.search(r"^project\(FASTag VERSION ([0-9.]+)", t, re.M); print(m[1] if m else "")')
  [ "$got" = "$V" ] || fail "CMakeLists.txt at ${SHA:0:12} names version '$got', not $V"
  say "CMakeLists.txt at ${SHA:0:12}: version $V"

  # 3. the candidates of the tree
  # windows.yml's tag run's RC_META (windows.yml, step "Release intent, promotion and the draft"): unsigned.
  WIN_META=$(printf 'windows_signing_policy=none\nwindows_signer=none')
  # promo WF RUN: may the tag run take this workflow's candidates of the tree? (the tag run's own lookups, see the
  # header) -> ok RUN | unpromotable RUN | pending | unknown
  RC_SCRIPT=${RC_SCRIPT:-$HERE/release-candidate.sh}; GUI_SCRIPT=${GUI_SCRIPT:-$HERE/wait-release-gates.sh}
  promo() {
    local wf=$1 id=$2 rc got
    : > "$T/promo.out"
    if [ "$wf" = gui-matrix.yml ]; then
      GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA GITHUB_OUTPUT="$T/promo.out" GATES_UNKNOWN_MAX=1 GATES_POLL=$((RETRY_S * 12)) \
        bash "$GUI_SCRIPT" gui "v$V" "$T/gui" 0 > "$T/promo.log" 2>&1; rc=$?
      if [ $rc = 0 ]; then got=$(sed -n 's/^run=//p' "$T/promo.out" | tail -1); echo "ok ${got:-$id}"
      elif grep -q 'none is running' "$T/promo.log"; then echo "unpromotable $id"
      # An API error (its "not known" / "cannot read the tree" exit) is unknown, not pending.
      elif grep -q 'not known whether\|cannot read the tree' "$T/promo.log"; then echo unknown
      else echo pending; fi
    else
      # ci.yml's tag run asks with RC_META macos_signed=true (ci.yml, step "Release intent, promotion and the draft");
      # windows.yml's with WIN_META (above).
      local meta=macos_signed=true; [ "$wf" = windows.yml ] && meta=$WIN_META
      GITHUB_REPOSITORY=$R GITHUB_SHA=$SHA VERSION=$V GITHUB_OUTPUT="$T/promo.out" GITHUB_STEP_SUMMARY=/dev/null \
        RC_CHECK_ONLY=1 RC_WORKFLOW=$wf RC_META="$meta" RC_API_SLEEP=$RETRY_S \
        bash "$RC_SCRIPT" "$T/rc" > "$T/promo.log" 2>&1; rc=$?
      case $rc in
        0) got=$(sed -n 's/^run_id=//p' "$T/promo.out" | tail -1); echo "ok ${got:-$id}" ;;
        1) echo "unpromotable $id" ;;
        3) echo pending ;;
        *) echo unknown ;;
      esac
    fi
    echo "$wf: the tag run's lookup: $(grep -v '^ *$' "$T/promo.log" | tail -1)" >&2
  }
  # state SPEC -> ok RUN | pending | red | absent | unknown | unpromotable RUN
  # (Each list is one page with a "#read" mark: an empty or odd 200 body is unknown, never "no run" or "red".)
  cand() {
    local wf=${1%%:*} job=${1#*:} runs id status concl jc any_pending=0 any_done=0
    runs=$(api "repos/$R/actions/workflows/$wf/runs?event=workflow_dispatch&branch=$BR&per_page=100" \
      "(.workflow_runs | arrays) as \$r | (\$r[] | select(.head_commit.tree_id == \"$TREE\") | \"\(.id) \(.status) \(.conclusion)\"), \"#read\"") \
      && grep -qx '#read' <<< "$runs" || { echo unknown; return; }
    while read -r id status concl; do
      [ -n "$id" ] && [ "$id" != '#read' ] || continue
      if [ "$status" != completed ]; then any_pending=1; continue; fi
      any_done=1
      [ "$concl" = success ] || continue
      jc=$(api "repos/$R/actions/runs/$id/jobs?per_page=100&filter=latest" "(.jobs | arrays) as \$j | (\$j[] | select(.name == \"$job\") | .conclusion), \"#read\"") \
        && grep -qx '#read' <<< "$jc" || { echo unknown; return; }
      jc=$(grep -vx '#read' <<< "$jc" || true)
      # Every job of that name passed (two of one name, one failed: not passed).
      [ -n "$jc" ] && ! grep -vqx success <<< "$jc" || continue
      # A green run of the tree on the branch: may the tag run take it (or another of the tree)? Its lookup
      # looks at every run, so its answer stands for this workflow.
      promo "$wf" "$id"; return
    done <<< "$runs"
    if [ $any_pending = 1 ]; then echo pending
    elif [ $any_done = 1 ]; then echo red
    else echo absent; fi
  }
  SPECS=("ci.yml:release candidate" "windows.yml:release candidate" "gui-matrix.yml:gui release gate")
  WAIT_S=${WAIT_S:-2700}; POLL_S=${POLL_S:-60}; waited=0
  while :; do
    states=(); notok=0; worst=""
    for s in "${SPECS[@]}"; do
      x=$(cand "$s"); states+=("$x")
      case "$x" in
        ok*) ;;
        unknown) worst=unknown ;;
        unpromotable*|red) [ "$worst" = unknown ] || worst=red ;;
        absent) [ -n "$worst" ] || worst=absent; notok=1 ;;
        pending) notok=1; [ -n "$worst" ] && [ "$worst" != absent ] || worst=pending ;;
      esac
    done
    [ "$worst" = unknown ] && fail "the candidates of tree ${TREE:0:12}: GitHub's API did not answer (unknown, not absent): rerun this workflow"
    if [ "$worst" = red ]; then
      for i in 0 1 2; do say "${SPECS[$i]%%:*} \"${SPECS[$i]#*:}\": ${states[$i]}"; done
      fail "a candidate of tree ${TREE:0:12} failed, or passed but the tag run's own lookup would not take it (unpromotable: e.g. its manifest or a payload expired, a job ran on a foreign self-hosted runner, a re-run superseded it, or the GUI gate's receipt does not match; the log names the reason), and none of that workflow passed or is running: dispatch new candidates or rerun the failed jobs"
    fi
    [ $notok = 0 ] && break
    if [ "$TRIG" = gate ] && [ "$worst" = pending ] && [ "$waited" -lt "$WAIT_S" ]; then
      echo "waiting for candidates still running: ${states[*]} (${waited}s of ${WAIT_S}s)"
      sleep "$POLL_S"; waited=$((waited + POLL_S)); continue
    fi
    for i in 0 1 2; do say "${SPECS[$i]%%:*} \"${SPECS[$i]#*:}\": ${states[$i]}"; done
    if [ "$TRIG" = gate ]; then
      fail "the GUI gate passed, but the candidates of tree ${TREE:0:12} are not all green (${states[*]}) after ${waited}s"
    fi
    say "not ready: the candidates of tree ${TREE:0:12} are not all green yet; the gate's completion finishes the release"
    out result not-ready; exit 0
  done
  for i in 0 1 2; do say "${SPECS[$i]%%:*} \"${SPECS[$i]#*:}\" of tree ${TREE:0:12}: passed in run ${states[$i]#ok }"; done

  # 4. what is left to do (idempotent): a finished release is a no-op,
  # with or without the label
  tc=$(tag_commit "$TAG") || fail "cannot read tag $TAG (API error)"
  if [ -n "$tc" ] && [ "$tc" != "$SHA" ]; then fail "tag $TAG exists on ${tc:0:12}, not on the candidates' commit ${SHA:0:12}: never moved; decide by hand"; fi
  if [ -n "$tc" ] && [ "$(cat "$T/tagkind")" != annotated ]; then fail "tag $TAG on ${SHA:0:12} is a lightweight tag: the citation needs an annotated one (swh:1:rel); decide by hand"; fi
  merge=false; tagit=false
  [ "$st" = open ] && merge=true
  [ -z "$tc" ] && tagit=true
  out merge "$merge"; out tagit "$tagit"
  if [ "$merge" = false ] && [ "$tagit" = false ]; then
    say "nothing to do: PR #$PR is merged and $TAG is on ${SHA:0:12}"
    out result noop; exit 0
  fi
  what="$([ $merge = true ] && echo "merge PR #$PR (--match-head-commit ${SHA:0:12})")$([ $merge = true ] && [ $tagit = true ] && echo ", then ")$([ $tagit = true ] && echo "tag $TAG (annotated) on ${SHA:0:12}, tree ${TREE:0:12}")"
  # 5. the owner's label, given for this head: the newest "labeled
  # release-approved" event must be the owner's and newer than the push that
  # made the branch point at SHA (repository activity). One OK covers exactly
  # the tested tree; a later push needs the label re-applied (owner decision
  # 2026-12-07).
  has=$(jq -r 'any(.labels[]?; .name == "release-approved")' <<< "$pj")
  blocked=""; stale=""
  if [ "$has" != true ]; then
    blocked="label release-approved is not on PR #$PR"
  else
    # Newest by time, whatever the pages' order.
    ev=$(gh api --paginate "repos/$R/issues/$PR/events?per_page=100" --jq '.[] | select(.event == "labeled" and .label.name == "release-approved") | "\(.created_at) \(.actor.login)"' 2> "$T/err") \
      || fail "cannot read PR #$PR's events: $(tail -1 "$T/err")"
    read -r lat who <<< "$(sort <<< "$ev" | tail -1)"
    if [ "$who" != "$OWNER" ]; then
      blocked="label release-approved on PR #$PR was added by '${who:-?}', not $OWNER"
    else
      pushed=$(api "repos/$R/activity?ref=refs/heads/$BR&per_page=100" "[.[] | select(.after == \"$SHA\")][0].timestamp // empty") \
        || fail "cannot read the push history of $BR (repository activity)"
      [[ "$pushed" =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9:]{8}Z$ ]] || fail "no push of ${SHA:0:12} to $BR in the repository activity ('$pushed'): cannot tell whether the label came after it"
      [[ "$lat" =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9:]{8}Z$ ]] || fail "odd label time '$lat'"
      if [[ "$lat" > "$pushed" ]]; then :
      else
        blocked="label release-approved ($lat) predates the push of the head ${SHA:0:12} ($pushed): the tree changed after the OK; re-apply the label"
        stale=1
      fi
    fi
  fi
  if [ -n "$blocked" ]; then
    if [ "$DRY" = true ]; then say "would stop here: $blocked (dry run: continuing the report)"
    else
      say "gates green; waiting for the owner: $blocked"
      [ -n "$stale" ] && comment "$PR" "${OWNER:+@$OWNER }release-finish: the candidates of ${SHA:0:12} are green, but $blocked (remove and add it to release this tree)."
      out result not-ready; exit 0
    fi
  else
    say "label release-approved added by $OWNER at $lat, after the push of ${SHA:0:12} ($pushed)"
  fi

  [ "$merge" = false ] && say "PR #$PR is already merged"
  [ -n "$tc" ] && say "$TAG is already on ${SHA:0:12}"
  if [ "$DRY" = true ]; then say "DRY RUN: would $what${blocked:+ (once: $blocked)}"; out result dry-run; exit 0; fi
  say "decided: $what"
  out result apply; exit 0
fi

if [ "$MODE" = apply ]; then
  PR=${PR:?}; SHA=${SHA:?}; TAG=${TAG:?}; V=${VERSION:?}
  [[ "$PR" =~ ^[0-9]+$ && "$SHA" =~ ^[0-9a-f]{40}$ && "$TAG" = "v$V" && "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "apply: odd inputs PR=$PR SHA=$SHA TAG=$TAG"
  AT=${RELEASE_OWNER:+@$RELEASE_OWNER }
  RUNURL="${GITHUB_SERVER_URL:-https://github.com}/$R/actions/runs/${GITHUB_RUN_ID:-0}"
  BASE=${BASE:-main}
  AGAIN="gh workflow run release-finish.yml --ref main -f version=$V -f dry_run=false -f pr=$PR"
  re() { sed -n "s/^$1=//p" "$T/re" | tail -1; }
  # Decide again, right before changing anything (one apply at a time per
  # version): the label may have been withdrawn, the head, base or tag may
  # have moved, or another run may have finished it meanwhile. recheck
  # [merging|tagging]: sets MERGE and TAGIT, clears undecided (set by each
  # sleep of a look or a retry after it) and notes the time (decided_at);
  # exits on noop and not-ready.
  recheck() {
    local before="before ${1:-merging}"
    : > "$T/re"
    GITHUB_OUTPUT="$T/re" FINISH_MSG="$T/remsg" TRIGGER=recheck DRY_RUN=false TAG_OVERRIDE="" VERSION="$V" PR="$PR" \
      bash "$0" decide > "$T/relog" 2>&1 || fail "re-check $before: $(cat "$T/remsg" 2>/dev/null || tail -1 "$T/relog")"
    case "$(re result)" in
      apply) ;;
      noop) say "re-check: nothing left to do (another run finished it)"; exit 0 ;;
      *) say "re-check: $(re result): $(grep -v '^waiting' "$T/relog" | tail -1)"
         comment "$PR" "${AT}release-finish stopped $before: $(tail -1 "$T/relog") $RUNURL" || true
         exit 0 ;;
    esac
    [ "$(re sha)" = "$SHA" ] || fail "re-check: the head is now $(re sha), not the decided ${SHA:0:12}"
    MERGE=$(re merge); TAGIT=$(re tagit); undecided=0; decided_at=$SECONDS
  }
  recheck
  if [ -z "${RELEASE_TOKEN:-}" ]; then
    cmds=""
    [ "$MERGE" = true ] && cmds="gh pr merge $PR -R $R --merge --match-head-commit $SHA && "
    [ "$TAGIT" = true ] && cmds="${cmds}git fetch origin && git tag -a $TAG -m \"FASTag $V\" $SHA && git push origin $TAG"
    cmds=${cmds% && }
    { echo "RELEASE_TOKEN is not set; by hand:"; echo '```'; echo "$cmds"; echo '```'; } >> "$SUM"
    comment "$PR" "${AT}gates green and release-approved for $V (checked: $RUNURL); set RELEASE_TOKEN or tag by hand (one line: it stops at the first failure):"$'\n\n```\n'"$cmds"$'\n```' \
      || fail "RELEASE_TOKEN is not set and the commands could not be commented on #$PR (they are in the job summary)"
    say "RELEASE_TOKEN is not set: commented the commands on PR #$PR"
    exit 0
  fi

  # The merge waits until GitHub would take it. Adding the label starts a
  # gui-matrix pull_request run on the head (on: labeled; a release head that
  # is no version-bump commit runs its whole PR plan), and while it runs the
  # required "merge gate (gui)" is pending: GitHub refused 1.25.0's merge
  # (run 50250458834, "the base branch policy prohibits the merge"). With the
  # workflow's token, a look every MERGE_POLL_S (60) seconds, up to
  # MERGE_WAIT_S (2400) by the clock (slow API calls count too): the PR (head,
  # base, state, GitHub's merge state) and the newest check run on the head of
  # each required check of the base branch (classic branch protection and
  # rulesets, read from the API) that did not skip: every merge gate job runs
  # on pull_request only (if: always() && github.event_name ==
  # 'pull_request') and never skips there, while each candidate's and tag
  # run's merge gate on the same commit skips, later than the PR run's (on
  # #401's head all three newest were such skips; read as passed, they hid
  # the PR runs' gates). It stops at once when the head or base moved, the PR
  # was closed, or a required check failed and no pull_request run of that
  # check's workflow is going on the head that could replace it. It waits
  # while GitHub's merge state is blocked or unknown (a run going on the head
  # whose required job does not exist yet) or a required check is pending. It
  # never merges on an unknown merge state: the owner's token is an admin's,
  # main's rules do not bind admins (enforce_admins off), and only gh's own
  # check of a blocked state refused 1.25.0's merge. Nor while a required
  # check, or the list of them, cannot be read (an API error, e.g. HTTP 403
  # without checks: read): that holds like a pending check, and at the bound
  # it stops naming the error. GitHub's merge state is no fallback there: it
  # counts a newer skipped gate (a candidate's) as passed and can be clean
  # over a failed PR run's gate. The decision gets old
  # with each sleep of a look or a retry (undecided=1), and by the clock
  # after MERGE_FRESH_S (30) seconds (slow or retried reads): then it decides
  # again and looks once more (a ready look does not sleep), so the merge, or
  # the tag of a PR merged by hand meanwhile, follows a decision less than
  # MERGE_FRESH_S old and a look made after it. A merge still refused by the
  # base branch policy (a check that restarted, a merge state that lagged) is
  # tried again within the same bound, the n-th retry after n * MERGE_POLL_S
  # (8 retries at most in 40 min). Each sleep that a ready look follows (a
  # held look, a refused merge) makes one more decision, some dozens of
  # GITHUB_TOKEN requests (the repository's 1000 an hour): a merge state
  # going between held and ready on every other look would make about
  # MERGE_WAIT_S / (2 * MERGE_POLL_S), 20 in 40 min. A normal release makes
  # two; more than MERGE_DECISIONS_MAX (10) after the first stop it.
  MERGE_WAIT_S=${MERGE_WAIT_S:-2400}; MERGE_POLL_S=${MERGE_POLL_S:-60}; MERGE_FRESH_S=${MERGE_FRESH_S:-30}
  MERGE_DECISIONS_MAX=${MERGE_DECISIONS_MAX:-10}
  req_ok=0; undecided=0; merged_here=0
  # req_read: the base branch's required checks into $T/req, one per line; 1 when not known.
  req_read() {
    local b r rc
    b=$(api "repos/$R/branches/$BASE" '(objects | select(has("name"))) as $b
      | (($b.protection.required_status_checks // {}) | select(.enforcement_level != "off") | (.contexts // []) + [(.checks // [])[].context] | .[]), "#read"') \
      && grep -qx '#read' <<< "$b" || return 1
    r=$(api "repos/$R/rules/branches/$BASE" 'arrays as $a | ($a[] | select(.type == "required_status_checks") | .parameters.required_status_checks[]?.context), "#read"'); rc=$?
    if [ $rc = 4 ]; then r='#read'; elif [ $rc != 0 ] || ! grep -qx '#read' <<< "$r"; then return 1; fi
    # (None at all is an empty list, not unknown: grep's "no line" is no error here.)
    { printf '%s\n%s\n' "$b" "$r" | grep -v -e '^#read$' -e '^$' || true; } | sort -u > "$T/req"
  }
  # chk NAME -> pass | pending STATUS | failed CONCLUSION URL SUITE | expected (none yet) | unknown WHY: the
  # newest check run of that name on the head that did not skip (the latest attempt of each run; SUITE: its
  # check suite, "-" when not given; WHY: the API error). A merge gate skips only in a run that is no
  # pull_request run (a candidate's, a tag's): newer, but never the one main requires.
  chk() {
    local c
    c=$(api "repos/$R/commits/$SHA/check-runs?check_name=$(jq -rn --arg n "$1" '$n | @uri')&filter=latest&per_page=100" \
      '(objects | select((.check_runs | type) == "array" and (.total_count // 0) <= (.check_runs | length))) as $o
      | ([$o.check_runs[] | select(.conclusion != "skipped")] | if length == 0 then "expected" else max_by(.id)
          | if .status != "completed" then "pending \(.status)"
            elif .conclusion == "success" or .conclusion == "neutral" then "pass"
            else "failed \(.conclusion) \(.html_url // "-") \(.check_suite.id // "-")" end end), "#read"') \
      && grep -qx '#read' <<< "$c" || { echo "unknown $(apierr)"; return; }
    grep -vx '#read' <<< "$c" | head -1
  }
  # runs_read: the workflow runs on the head into $T/runs, one per line: "status event workflow_id
  # check_suite_id run_id name"; 1 when not known. A run's name comes from the PR's workflow file: control
  # characters blanked, so no line of it can start a workflow command. Read once per look, and only for a
  # failed check and for the first and last message (GITHUB_TOKEN's 1000 requests an hour are the repository's).
  runs_read() {
    local g
    g=$(api "repos/$R/actions/runs?head_sha=$SHA&per_page=100" \
      '(.workflow_runs | arrays) as $w | ($w[] | "\(.status) \(.event) \(.workflow_id) \(.check_suite_id) \(.id) \(.name // "-")" | gsub("[[:cntrl:]]"; " ")), "#read"') \
      && grep -qx '#read' <<< "$g" || return 1
    grep -vx '#read' <<< "$g" > "$T/runs" || true
  }
  # going [SUITE]: the runs going on the head (as runs_read left them), "name (event, run id)", comma-separated
  # ("" none). With SUITE, a failed check's check suite: only the runs that could replace that check, the
  # pull_request runs of the workflow whose run made it (any pull_request run when that run is not listed). A
  # candidate's or a tag run's gate skips, and another workflow makes no check of that name.
  going() {
    local wf=""
    [ -z "${1:-}" ] || wf=$(awk -v s="$1" '$4 == s { print $3; exit }' "$T/runs")
    awk -v one="${1:-}" -v wf="$wf" '$1 != "completed" && (one == "" || ($2 == "pull_request" && (wf == "" || $3 == wf))) {
        n = $6; for (i = 7; i <= NF; i++) n = n " " $i
        printf "%s%s (%s, run %s)", (k++ ? ", " : ""), n, $2, $5 }' "$T/runs"
  }
  # runs_now: runs_read at most once per look, in wait_merge (its rq: 0 not read, 1 read, 2 not known);
  # 1 when not known.
  runs_now() { [ "$rq" != 0 ] || { runs_read && rq=1 || rq=2; }; [ "$rq" = 1 ]; }
  # wait_merge: returns when GitHub would merge (merged=1: the PR was merged
  # meanwhile); each sleep sets undecided=1. A look reads the PR and one check
  # run list per required check (4 requests on main), and the runs on the head
  # at most once (runs_now).
  wait_merge() {
    local p pst pmat phead pbase pms n s concl url suite pend exp unk g gw rq what hint el look=0
    merged=0
    while :; do
      look=$((look + 1)); pend=""; exp=""; unk=""; pms=unknown; g=""; rq=0
      if p=$(api "repos/$R/pulls/$PR" '"\(.state) \(.merged_at // "-") \(.head.sha) \(.base.ref) \(.mergeable_state // "unknown")"') \
         && read -r pst pmat phead pbase pms <<< "$p" && [[ "$phead" =~ ^[0-9a-f]{40}$ ]]; then
        [ "$phead" = "$SHA" ] || fail "the head of PR #$PR moved to ${phead:0:12} while release-finish waited to merge ${SHA:0:12}: not merged, no tag (a push after the OK needs the label re-applied)"
        [ "$pbase" = "$BASE" ] || fail "PR #$PR now goes into '$pbase', not $BASE: not merged, no tag"
        [ "$pmat" = - ] || { merged=1; return 0; }
        [ "$pst" = open ] || fail "PR #$PR was closed while release-finish waited to merge it: no tag"
        [[ "$pms" =~ ^[a-z_]+$ ]] || pms=unknown
      else pms=unknown; unk="PR #$PR ($(apierr))"; fi
      if [ $req_ok = 0 ] && req_read; then
        req_ok=1; say "required checks of $BASE: $(tr '\n' ',' < "$T/req" | sed 's/,$//; s/,/, /g')"
      fi
      if [ $req_ok = 1 ]; then
        while IFS= read -r n; do
          s=$(chk "$n")
          case "$s" in
            pass) ;;
            pending*) pend="$pend, $n (${s#pending })" ;;
            # None yet: GitHub's merge state tells (a context may be a commit status, not read here).
            expected) exp="$exp, $n" ;;
            # Final, unless GitHub holds the merge and a pull_request run of the check's workflow is going on
            # the head: a re-run's job of that name (the label added again after a flaky job) appears only
            # once the jobs it needs ended, and is newer. A merge state neither blocked nor unknown, no such
            # run, or the runs not readable: it stops at once.
            failed*) read -r _ concl url suite <<< "$s"; gw=""
              if { [ "$pms" = blocked ] || [ "$pms" = unknown ]; } && runs_now; then gw=$(going "$suite"); fi
              [ -n "$gw" ] || fail "the required check \"$n\" of ${SHA:0:12} ended $concl ($url): not merged, no tag. Rerun it; when it passes: $AGAIN"
              pend="$pend, $n (ended $concl, $url; may be replaced by: $gw)" ;;
            # Not read (API error): held like a pending check, never left to GitHub's merge state, which counts
            # a newer skipped gate as passed (a failed PR run's gate under it would merge).
            *) unk="$unk, $n (${s#unknown })" ;;
          esac
        done < "$T/req"
      else unk="$unk, the required checks of $BASE ($(apierr))"; fi
      unk=${unk#, }
      [ -n "$pend" ] || [ -n "$unk" ] || [ "$pms" = blocked ] || [ "$pms" = unknown ] || return 0
      el=$((SECONDS - t0))
      if [ $look = 1 ] || [ "$el" -ge "$MERGE_WAIT_S" ]; then runs_now && g=$(going); fi
      what="GitHub's merge state of PR #$PR: $pms${pend:+; pending: ${pend#, }}${exp:+; not reported yet: ${exp#, }}${unk:+; not known: $unk}${g:+; runs going on the head: $g}"
      if [ "$el" -ge "$MERGE_WAIT_S" ]; then
        hint=" When the checks pass: $AGAIN"
        [ -z "$unk" ] || hint=" It never merges while a required check cannot be read (GitHub's merge state counts a newer skipped gate as passed, which can hide a failed one). HTTP 403: job apply's token lacks a permission (checks: read for the check runs); otherwise GitHub's API failed. When the checks can be read and pass: $AGAIN"
        fail "the merge of PR #$PR is still held after ${el}s ($what): not merged, no tag.$hint"
      fi
      if [ $look = 1 ]; then say "waiting to merge (up to ${MERGE_WAIT_S}s, a look every ${MERGE_POLL_S}s): $what"
      else echo "waiting to merge (${el}s of ${MERGE_WAIT_S}s): $what"; fi
      sleep "$MERGE_POLL_S"; undecided=1
    done
  }
  if [ "$MERGE" = true ]; then
    t0=$SECONDS; tries=0; slow=0; again=0
    while :; do
      wait_merge
      [ "$merged" = 1 ] && say "PR #$PR was merged meanwhile (not by this run)"
      # The decision is old (a sleep since, or MERGE_FRESH_S by the clock): decide again, then look once more,
      # so that GitHub's state is read after the decision and right before the merge.
      if [ "$undecided" = 1 ] || [ $((SECONDS - decided_at)) -ge "$MERGE_FRESH_S" ]; then
        # Old with no sleep since: the look itself took that long (reads that answered only on a retry; a read
        # with no answer holds the merge instead). Once is a slow moment of the API; twice in a row it stops,
        # rather than deciding again and again (dozens of requests each).
        if [ "$undecided" = 1 ]; then slow=0; else slow=$((slow + 1)); fi
        [ "$slow" -lt 2 ] \
          || fail "PR #$PR not merged: twice in a row the look before the merge took ${MERGE_FRESH_S}s or more (GitHub's API slow, its reads answered only on a retry), so the decision was old each time: not merged, no tag. Later: $AGAIN"
        # A merge state going between held and ready would decide again on every other look (dozens of
        # GITHUB_TOKEN requests each, of the repository's 1000 an hour): bounded. (Merged by hand meanwhile: the
        # decision before the tag is the last one.)
        again=$((again + 1))
        [ "$merged" = 1 ] || [ "$again" -le "$MERGE_DECISIONS_MAX" ] \
          || fail "PR #$PR not merged: GitHub held or refused the merge again after each of $MERGE_DECISIONS_MAX decisions since the first (each decision makes dozens of GITHUB_TOKEN requests, of the repository's 1000 an hour): not merged, no tag. When the required checks have settled: $AGAIN"
        recheck "$([ "$merged" = 1 ] && echo tagging || echo merging)"
        say "decided again after $((SECONDS - t0))s: merge $MERGE, tag $TAGIT"
        [ "$MERGE" = true ] || break
        continue
      fi
      [ "$merged" = 1 ] && break
      tries=$((tries + 1))
      GH_TOKEN=$RELEASE_TOKEN gh pr merge "$PR" -R "$R" --merge --match-head-commit "$SHA" > "$T/m" 2>&1 && { merged_here=1; break; }
      # Refused by the base branch policy (gh's own check, or the API's): a required check (re)started.
      if grep -Eiq 'base branch policy prohibits the merge|required status checks? .*(expected|in progress|pending)' "$T/m"; then
        d=$((MERGE_POLL_S * tries)); el=$((SECONDS - t0))
        [ $((el + d)) -le "$MERGE_WAIT_S" ] \
          || fail "the merge of PR #$PR at ${SHA:0:12} is still refused by the base branch policy after ${el}s ($tries tries; $(head -1 "$T/m")): not merged, no tag. When the checks pass: $AGAIN"
        say "merge refused (try $tries): $(head -1 "$T/m"); again in ${d}s"
        sleep "$d"; undecided=1; continue
      fi
      fail "merging PR #$PR at ${SHA:0:12} failed$([ "$tries" -gt 1 ] && echo " ($tries tries)"): $(tr '\n' ' ' < "$T/m" | cut -c1-400)"
    done
    # gh reports success for a PR that is already merged, whatever head it
    # merged: what was merged, where?
    got=$(api "repos/$R/pulls/$PR" '"\(.merged_at // "") \(.base.ref) \(.head.sha)"') || fail "cannot read PR #$PR after merging"
    read -r mat mbase mhead <<< "$got"
    [ -n "$mat" ] && [ "$mat" != null ] && [ "$mbase" = "$BASE" ] && [ "$mhead" = "$SHA" ] \
      || fail "PR #$PR after the merge: merged '${mat:-no}', base '$mbase', head '${mhead:0:12}', not ${SHA:0:12} into $BASE: no tag"
    say "PR #$PR (head ${SHA:0:12}) is merged into $BASE"
  fi
  if [ "$TAGIT" = true ]; then
    tc=$(tag_commit "$TAG") || fail "cannot read tag $TAG (API error)"
    if [ -z "$tc" ]; then
      who=$(GH_TOKEN=$RELEASE_TOKEN api user '"\(.login) \(.id) \(.name // .login)"') || fail "RELEASE_TOKEN cannot read its user (expired?)"
      read -r login uid name <<< "$who"
      G=${GIT:-git}
      d="$T/repo"; "$G" init -q "$d" || fail "git init"
      auth=$(printf 'x-access-token:%s' "$RELEASE_TOKEN" | base64 | tr -d '\n')
      echo "::add-mask::$auth"
      # The credential through the environment, never argv or a URL.
      export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0="http.https://github.com/.extraheader" GIT_CONFIG_VALUE_0="AUTHORIZATION: basic $auth"
      "$G" -C "$d" fetch -q --no-tags --depth=1 "https://github.com/$R.git" "$SHA" > "$T/g" 2>&1 || fail "fetching $SHA: $(tail -1 "$T/g")"
      "$G" -C "$d" -c "user.name=$name" -c "user.email=$uid+$login@users.noreply.github.com" tag -a "$TAG" -m "FASTag $V" "$SHA" > "$T/g" 2>&1 || fail "git tag: $(tail -1 "$T/g")"
      "$G" -C "$d" push -q "https://github.com/$R.git" "refs/tags/$TAG" > "$T/g" 2>&1 || {
        tc=$(tag_commit "$TAG") && [ "$tc" = "$SHA" ] || fail "pushing $TAG failed: $(tail -1 "$T/g")"
      }
      unset GIT_CONFIG_COUNT GIT_CONFIG_KEY_0 GIT_CONFIG_VALUE_0
      tc=$(tag_commit "$TAG") || fail "cannot read tag $TAG after the push"
    fi
    [ "$tc" = "$SHA" ] || fail "tag $TAG is on ${tc:0:12}, not ${SHA:0:12}"
    say "tag $TAG is on ${SHA:0:12}: its tag run promotes the candidates and publishes"
  fi
  comment "$PR" "${AT}release-finish: $([ "$merged_here" = 1 ] && echo "merged #$PR, ")tag $TAG on ${SHA:0:12}. The tag run (build, windows) promotes and publishes; post-release.yml then checks the tap and updates the page. $RUNURL" || true
  exit 0
fi
echo "usage: release-finish.sh decide|apply" >&2; exit 2
