#!/usr/bin/env bash
# release-candidate.sh <dir>
#
# On a v* tag build (or a promote_to dry run): is there a release CANDIDATE
# for this exact source tree, whose files can be attached instead of built
# again? A candidate is an earlier workflow_dispatch run of THIS workflow,
# completed, whose head commit has the same git tree, whose job
# "release candidate" succeeded (it runs only when every gate of that run
# passed: tests, packaging, smoke and installed-app checks), and whose
# release-candidate-manifest artifact names this tree, this version, that
# run, its latest attempt and this workflow (rc-manifest.py verify), and
# none of whose jobs, in any attempt, ran on a self-hosted runner other than
# the studio (mac-studio, labels self-hosted + studio; its test runner
# mac-studio-test, labels self-hosted + studio-test; doc/CI.md), and
# whose every payload artifact still exists, unexpired (a candidate whose
# files expired is skipped). Newest first; the first that passes every check
# wins. The runs looked at: the dispatch runs of this commit and of its
# parents (by head_sha, no recency window: the release branch's head, also
# when the tag is on the merge commit), and the 100 newest dispatch runs (any
# other commit of the tree); each must have the tree.
#
# Writes promote=true|false, run_id, run_attempt, manifest_sha256, run_url
# and reason to $GITHUB_OUTPUT,
# the manifest to <dir>/manifest.json, and a line to $GITHUB_STEP_SUMMARY.
#
# Fails closed (RC_REQUIRE, default 1; the callers are a tag push and a
# promote_to dry run): no promotion is an error (exit 1, the reason in the log
# and the summary), never a silent rebuild -- the rebuild path is the one no
# candidate exercised (v1.18.0, v1.21.0). An answer that is not known yet
# (the GitHub API failed, or a dispatch run of the tree is still running) is
# asked again every RC_POLL seconds (60) for up to RC_LOOKUP_WAIT seconds
# (600); "no candidate" is final at once. The bound is on starting work, not
# a hard wall clock: the first pass always looks at every run, the last
# pause is cut so that one more pass starts at the deadline, and a later
# pass stops before its next run once past it (a fetch under way, itself
# bounded by fetch-artifact.sh, finishes). A rebuild is only ever explicit:
# force_rebuild (promote_to) or the repository variable RELEASE_FORCE_REBUILD
# naming the tag, which the workflows handle without calling this script.
# RC_REQUIRE=0 (exactly; any other value counts as 1): the old answer
# (promote=false, exit 0) without retries. Each run's attempt and status are
# read from the run itself, not from the run lists (a re-run started between
# two list queries must not leave its superseded attempt promotable).
#
# RC_CHECK_ONLY=1 (release-finish.sh, before the tag exists): the same lookup,
# one pass, no wait, no ::error and no summary line: exit 0 promotable (the
# outputs as above), 1 no candidate, 2 not known (an API error), 3 not known
# yet (a dispatch run of the tree still running); reason= says why. RC_WORKFLOW
# (a workflow file name) then names the workflow instead of this run's, and
# GITHUB_RUN_ID is not needed.
#
# Needs GH_TOKEN (actions: read), GITHUB_REPOSITORY, GITHUB_RUN_ID (or
# RC_WORKFLOW), GITHUB_SHA and VERSION (the release version). RC_META may hold extra
# KEY=VALUE pairs (one per line; a value may contain spaces) the manifest
# must carry, e.g. the signing policy and signer a tag build would use.
set -uo pipefail
DIR="${1:-rc}"
OUT="${GITHUB_OUTPUT:-/dev/stdout}"
SUMMARY="${GITHUB_STEP_SUMMARY:-/dev/null}"
HERE=$(cd "$(dirname "$0")" && pwd)
PY=$(command -v python3 || command -v python)
REQUIRE=1
CHECK=""; [ "${RC_CHECK_ONLY:-}" = 1 ] && CHECK=1
case "${RC_REQUIRE:-1}" in
  0) REQUIRE=0 ;;
  1) ;;
  *) echo "::warning::RC_REQUIRE='${RC_REQUIRE}' is neither 0 nor 1: failing closed (1)" ;;
esac

no() {
  if [ -n "$CHECK" ]; then echo "reason=$1" >> "$OUT"; echo "Promotion check: $1"; exit "${2:-1}"; fi
  { echo "promote=false"; echo "run_id="; echo "run_attempt="; echo "manifest_sha256="; echo "run_url="; echo "reason=$1"; } >> "$OUT"
  if [ "$REQUIRE" = 1 ]; then
    echo "::error title=No release candidate::$1. Not building the release files here (that path is untested): dispatch the candidates (tools/release-preflight.sh --dispatch), or rebuild on purpose with force_rebuild (promote_to) or RELEASE_FORCE_REBUILD=<tag>, then re-run."
    echo "- **no release candidate**: $1 (fails closed; a rebuild needs force_rebuild or RELEASE_FORCE_REBUILD)" >> "$SUMMARY"
    exit 1
  fi
  echo "Promotion: $1 -- building the release files here."
  echo "- release files built here: $1" >> "$SUMMARY"
  exit 0
}
for v in GITHUB_REPOSITORY GITHUB_SHA GH_TOKEN VERSION; do
  [ -n "${!v:-}" ] || no "$v is not set" 2
done
if [ -n "${RC_WORKFLOW:-}" ]; then
  # Only with RC_CHECK_ONLY: a tag or promote_to run always asks for its own workflow and leaves itself out.
  [ -n "$CHECK" ] || no "RC_WORKFLOW needs RC_CHECK_ONLY=1" 2
  [[ "$RC_WORKFLOW" =~ ^[A-Za-z0-9._-]+\.ya?ml$ ]] || no "odd RC_WORKFLOW '$RC_WORKFLOW'" 2
  GITHUB_RUN_ID=0   # no run of our own to leave out
else
  [[ "${GITHUB_RUN_ID:-}" =~ ^[0-9]+$ ]] || no "GITHUB_RUN_ID is not set" 2
fi
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || no "version '$VERSION' is not X.Y.Z" 2
command -v gh >/dev/null 2>&1 || no "gh is not installed" 2
REPO="$GITHUB_REPOSITORY"
api() { gh api -H "Accept: application/vnd.github+json" "$@"; }
# api with up to three tries, gh's own error printed on each failed one (the v1.21.0 tag's lookup failed once on
# the runners query of its candidate, its reason lost: gh's stderr was dropped, and no try was repeated).
api_retry() {
  local i out err
  err=$(mktemp)
  for i in 1 2 3; do
    if out=$(api "$@" 2> "$err"); then rm -f "$err"; printf '%s' "$out"; [ -z "$out" ] || echo; return 0; fi
    echo "Promotion: gh api $1 failed (try $i of 3): $(tr '\n' ' ' < "$err")" >&2
    [ "$i" = 3 ] || sleep $((i * ${RC_API_SLEEP:-10}))
  done
  rm -f "$err"
  return 1
}

META=()
while IFS= read -r kv; do [ -n "$kv" ] && META+=(--meta "$kv"); done <<< "${RC_META:-}"

# lookup: one pass. rc 0: promoted (outputs written); 1: no candidate (final); 2: not known yet (an API error;
# $WHY says which); 3: not known yet (a dispatch run of the tree still running). A candidate found is taken even
# when another run could not be read. (The loop below treats 2 and 3 alike; RC_CHECK_ONLY reports them apart.)
WHY=""
lookup() {
  local unknown="" running="" head tree parents p q out list id run rtree attempt branch sha status ok hosted live gone a msha url now
  # The tree must be a SHA and every parent one too: an empty or odd body ("null") is not known, never "no candidate".
  if ! head=$(api_retry "repos/$REPO/git/commits/$GITHUB_SHA" --jq '"\(.tree.sha) \([(.parents // [])[].sha] | join(" "))"') \
     || ! read -r tree parents <<< "$head" || ! [[ "$tree" =~ ^[0-9A-Za-z]+$ ]] || [ "$tree" = null ] \
     || ! [[ "$parents" =~ ^[0-9A-Za-z\ ]*$ ]] || [[ " $parents " == *" null "* ]]; then
    WHY="could not read the tree of $GITHUB_SHA"; return 2
  fi
  TREE=$tree
  if [ -z "${WID:-}" ]; then
    if [ -n "${RC_WORKFLOW:-}" ]; then
      WID=$(api_retry "repos/$REPO/actions/workflows/$RC_WORKFLOW" --jq .id) && [[ "$WID" =~ ^[0-9]+$ ]] \
        || { WID=""; WHY="could not read the workflow id of $RC_WORKFLOW"; return 2; }
    else
      WID=$(api_retry "repos/$REPO/actions/runs/$GITHUB_RUN_ID" --jq .workflow_id) && [[ "$WID" =~ ^[0-9]+$ ]] \
        || { WID=""; WHY="could not read this run's workflow id"; return 2; }
    fi
  fi
  echo "Promotion: $GITHUB_SHA, tree $TREE, version $VERSION, workflow $WID"
  list=""
  for q in $(for p in $GITHUB_SHA $parents; do echo "head_sha=$p&"; done) ""; do
    # The raw body, checked to be a run list: an empty or odd 2xx body is "not known", never "no runs".
    if out=$(api_retry "repos/$REPO/actions/workflows/$WID/runs?event=workflow_dispatch&${q}per_page=100") \
       && out=$(jq -er --argjson me "$GITHUB_RUN_ID" --arg t "$TREE" '
            (.workflow_runs | arrays) as $r | ($r[] | select(.id != $me and .head_commit.tree_id == $t) | "\(.id)"), ""' <<< "$out"); then
      list="$list$out"$'\n'
    else
      unknown="could not list this workflow's dispatch runs (${q:-newest 100})"
    fi
  done
  # Newest first, each run once (the queries overlap; attempt and status are read from the run below).
  list=$(printf '%s' "$list" | grep . | sort -nru)
  while read -r id; do
    [ -n "$id" ] || continue
    if [ "$PASS" -gt 1 ] && [ "$(date +%s)" -ge "$END" ]; then
      unknown="${unknown:-the lookup ran out of its ${RC_LOOKUP_WAIT:-600} s before run $id}"; break
    fi
    run=$(api_retry "repos/$REPO/actions/runs/$id" --jq '"\(.run_attempt) \(.status) \(.head_branch) \(.head_sha) \(.head_commit.tree_id)"') \
      && read -r attempt status branch sha rtree <<< "$run" && [[ "$attempt" =~ ^[0-9]+$ ]] \
      && [[ "$rtree" =~ ^[0-9A-Za-z]+$ ]] && [ "$rtree" != null ] \
      || { echo "Promotion: could not read run $id; skipping it"; unknown="could not read run $id"; continue; }
    [ "$rtree" = "$TREE" ] || continue
    if [ "$status" != completed ]; then
      echo "Promotion: run $id ($branch) of the tree is still $status"; running="dispatch run $id of tree $TREE is still $status"; continue
    fi
    # The jobs of the run's latest attempt: its "release candidate" job passed.
    # (Every query below prints something on a readable body; an empty answer is "not known".)
    ok=$(api_retry "repos/$REPO/actions/runs/$id/attempts/$attempt/jobs?per_page=100" --jq '
      .jobs | arrays | [.[] | select(.name == "release candidate" and .conclusion == "success")] | length') && [ -n "$ok" ] \
      || { echo "Promotion: could not read the jobs of run $id attempt $attempt; skipping it"; unknown="could not read the jobs of run $id"; continue; }
    if [ "${ok:-0}" -lt 1 ]; then
      echo "Promotion: run $id ($branch) has the tree but no successful release candidate job"
      continue
    fi
    # Every job of every attempt ran on a GitHub-hosted runner or on the
    # studio (labels self-hosted + studio, runner mac-studio; or the test
    # runner, labels self-hosted + studio-test, runner mac-studio-test;
    # doc/CI.md): any other self-hosted job anywhere in the run disqualifies
    # it. The test runner builds no release file: rc-manifest.py refuses a
    # part from it. The manifest
    # says the same per file (rc-manifest.py); this asks the API, not the
    # run's own record. An API error skips the run (not known). A job that
    # never ran (skipped: no runner, no steps) built nothing and is passed
    # over: since #319 every dispatch run holds the skipped tag-only job
    # "promoted macOS images" with the studio-test labels and no runner
    # (v1.21.5's tag run found no candidate for that reason).
    # Every page is read whole (no per-page --jq: a good first page must not stand for an odd or lost later one):
    # each must be a job list with total_count, and the jobs of all pages together must number total_count.
    hosted=$(api_retry "repos/$REPO/actions/runs/$id/jobs?filter=all&per_page=100" --paginate \
      | jq -ers 'if length == 0 or any(.[]; (.jobs | type) != "array" or (.total_count | type) != "number")
                   or (.[0].total_count as $n | any(.[]; .total_count != $n))
                   or ([.[].jobs[]] | length) != .[0].total_count then error("not a complete job list") else
              [.[].jobs[]] | ((.[] | select((.labels // []) | any(. == "self-hosted"))
              | select(.conclusion == "skipped" and (.runner_name // "") == "" and .runner_id == null and ((.steps // []) | length) == 0 | not)
              | select((((.labels // []) | any(. == "studio")) and .runner_name == "mac-studio")
                       or (((.labels // []) | any(. == "studio-test")) and .runner_name == "mac-studio-test") | not) | .name), "#read") end') \
      && grep -qx '#read' <<< "$hosted" && hosted=$(grep -vx '#read' <<< "$hosted" || true) \
      || { echo "Promotion: could not read the runners of run $id; skipping it"; unknown="could not read the runners of run $id"; continue; }
    if [ -n "$hosted" ]; then
      echo "Promotion: run $id ran jobs on a self-hosted runner other than the studio ($(tr '\n' ',' <<< "$hosted" | sed 's/,$//')); never a candidate"
      continue
    fi
    # Its unexpired artifacts (also: is the manifest there at all, before fetching it).
    live=$(api_retry "repos/$REPO/actions/runs/$id/artifacts?per_page=100" --paginate --jq '.artifacts | arrays | ((.[] | select(.expired == false) | .name), "#read")') \
      && grep -qx '#read' <<< "$live" \
      || { echo "Promotion: could not list the artifacts of run $id; skipping it"; unknown="could not list the artifacts of run $id"; continue; }
    if ! grep -qxF release-candidate-manifest <<< "$live"; then
      echo "Promotion: run $id: no release-candidate-manifest artifact; skipping it"; continue
    fi
    rm -rf "$DIR"; mkdir -p "$DIR"
    if ! bash "$HERE/fetch-artifact.sh" "$id" release-candidate-manifest "$DIR/a" 3 120; then
      echo "Promotion: run $id: its release-candidate-manifest could not be fetched; skipping it"; unknown="could not fetch the manifest of run $id"; continue
    fi
    mv "$DIR/a/manifest.json" "$DIR/manifest.json" 2>/dev/null || { echo "Promotion: run $id: no manifest.json in the artifact"; continue; }
    if ! "$PY" "$HERE/rc-manifest.py" verify "$DIR/manifest.json" --tree "$TREE" --version "$VERSION" \
         --run-id "$id" --workflow-id "$WID" --meta "run_attempt=$attempt" "${META[@]}"; then
      echo "Promotion: run $id: its manifest does not match; skipping it"; continue
    fi
    # Every artifact the manifest names is still there and unexpired.
    gone=""
    for a in $("$PY" "$HERE/rc-manifest.py" list "$DIR/manifest.json" | cut -f1 | sort -u); do
      grep -qxF "$a" <<< "$live" || gone="$gone $a"
    done
    if [ -n "$gone" ]; then
      echo "Promotion: run $id: artifacts expired or missing:$gone; skipping it"; continue
    fi
    # Still the run's latest attempt (a re-run started during this check supersedes it: not known yet).
    now=$(api_retry "repos/$REPO/actions/runs/$id" --jq '"\(.run_attempt) \(.status)"') \
      || { unknown="could not read run $id again"; continue; }
    if [ "$now" != "$attempt completed" ]; then
      echo "Promotion: run $id is now '$now', not attempt $attempt completed; asking again"; unknown="run $id changed during the check (a re-run?)"; continue
    fi
    msha=$("$PY" -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' "$DIR/manifest.json")
    url="https://github.com/$REPO/actions/runs/$id"
    if [ -n "$CHECK" ]; then echo "Promotion check: tree $TREE: candidate run $id ($branch, $sha, attempt $attempt) would be promoted: $url"
    else echo "::notice title=Release files promoted::tree $TREE: the files of candidate run $id ($branch, $sha, attempt $attempt): $url"; fi
    { echo "promote=true"; echo "run_id=$id"; echo "run_attempt=$attempt"; echo "manifest_sha256=$msha"; echo "run_url=$url"; echo "reason=candidate run $id"; } >> "$OUT"
    [ -n "$CHECK" ] || echo "- **release files promoted** from candidate run [$id]($url) (\`$branch\`, \`${sha:0:12}\`, tree \`$TREE\`)" >> "$SUMMARY"
    return 0
  done <<< "$list"
  if [ -n "$unknown" ]; then WHY="$unknown"; return 2; fi
  if [ -n "$running" ]; then WHY="$running"; return 3; fi
  WHY="no completed dispatch run of tree $TREE with a successful release candidate job and a matching manifest"
  return 1
}

TREE=""; WID=""; PASS=0
# The bound (see the header): the first pass looks at every run; the last pause ends at END for one more pass,
# which stops before its next run once past END.
END=$(( $(date +%s) + ${RC_LOOKUP_WAIT:-600} ))
while :; do
  PASS=$((PASS + 1))
  lookup; rc=$?
  [ "$rc" = 0 ] && exit 0
  [ -n "$CHECK" ] && no "$WHY" "$rc"
  [ "$rc" = 1 ] && no "$WHY"
  # Not known yet.
  if [ "$REQUIRE" != 1 ]; then no "$WHY"; fi
  left=$(( END - $(date +%s) ))
  [ "$left" -gt 0 ] || no "$WHY (still not known after ${RC_LOOKUP_WAIT:-600} s)"
  w=${RC_POLL:-60}; [ "$w" -lt "$left" ] || w=$left
  echo "Promotion: not known yet ($WHY); asking again in $w s ($left s left)"
  sleep "$w"
done
