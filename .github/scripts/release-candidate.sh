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
# the studio (mac-studio, labels self-hosted + studio; doc/CI.md), and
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
# (600); "no candidate" is final at once. A rebuild is only ever explicit:
# force_rebuild (promote_to) or the repository variable RELEASE_FORCE_REBUILD
# naming the tag, which the workflows handle without calling this script.
# RC_REQUIRE=0: the old answer (promote=false, exit 0) without retries.
#
# Needs GH_TOKEN (actions: read), GITHUB_REPOSITORY, GITHUB_RUN_ID,
# GITHUB_SHA and VERSION (the release version). RC_META may hold extra
# KEY=VALUE pairs (one per line; a value may contain spaces) the manifest
# must carry, e.g. the signing policy and signer a tag build would use.
set -uo pipefail
DIR="${1:-rc}"
OUT="${GITHUB_OUTPUT:-/dev/stdout}"
SUMMARY="${GITHUB_STEP_SUMMARY:-/dev/null}"
HERE=$(cd "$(dirname "$0")" && pwd)
PY=$(command -v python3 || command -v python)
REQUIRE=${RC_REQUIRE:-1}

no() {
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
for v in GITHUB_REPOSITORY GITHUB_RUN_ID GITHUB_SHA GH_TOKEN VERSION; do
  [ -n "${!v:-}" ] || no "$v is not set"
done
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || no "version '$VERSION' is not X.Y.Z"
command -v gh >/dev/null 2>&1 || no "gh is not installed"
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

# lookup: one pass. rc 0: promoted (outputs written); 1: no candidate (final); 2: not known yet ($WHY says why:
# an API error, or a dispatch run of the tree still running). A candidate found is taken even when another run
# could not be read.
WHY=""
lookup() {
  local unknown="" running="" head tree parents p q out list id attempt branch sha status ok hosted live gone a msha url
  if ! head=$(api_retry "repos/$REPO/git/commits/$GITHUB_SHA" --jq '"\(.tree.sha) \([(.parents // [])[].sha] | join(" "))"') \
     || ! read -r tree parents <<< "$head" || [ -z "$tree" ]; then
    WHY="could not read the tree of $GITHUB_SHA"; return 2
  fi
  TREE=$tree
  if [ -z "${WID:-}" ]; then
    WID=$(api_retry "repos/$REPO/actions/runs/$GITHUB_RUN_ID" --jq .workflow_id) && [ -n "$WID" ] \
      || { WID=""; WHY="could not read this run's workflow id"; return 2; }
  fi
  echo "Promotion: $GITHUB_SHA, tree $TREE, version $VERSION, workflow $WID"
  list=""
  for q in $(for p in $GITHUB_SHA $parents; do echo "head_sha=$p&"; done) ""; do
    if out=$(api_retry "repos/$REPO/actions/workflows/$WID/runs?event=workflow_dispatch&${q}per_page=100" --jq "
        .workflow_runs[]
        | select(.id != $GITHUB_RUN_ID)
        | select(.head_commit.tree_id == \"$TREE\")
        | \"\(.id) \(.run_attempt) \(.head_branch) \(.head_sha) \(.status)\""); then
      list="$list$out"$'\n'
    else
      unknown="could not list this workflow's dispatch runs (${q:-newest 100})"
    fi
  done
  # Newest first, each run once (the queries overlap).
  list=$(printf '%s' "$list" | grep . | sort -k1,1nr | awk '!seen[$1]++')
  while read -r id attempt branch sha status; do
    [ -n "$id" ] || continue
    if [ "$status" != completed ]; then
      echo "Promotion: run $id ($branch) of the tree is still $status"; running="dispatch run $id of tree $TREE is still $status"; continue
    fi
    # The jobs of the run's latest attempt: its "release candidate" job passed.
    ok=$(api_retry "repos/$REPO/actions/runs/$id/attempts/$attempt/jobs?per_page=100" --jq '
      [.jobs[] | select(.name == "release candidate" and .conclusion == "success")] | length') \
      || { echo "Promotion: could not read the jobs of run $id attempt $attempt; skipping it"; unknown="could not read the jobs of run $id"; continue; }
    if [ "${ok:-0}" -lt 1 ]; then
      echo "Promotion: run $id ($branch) has the tree but no successful release candidate job"
      continue
    fi
    # Every job of every attempt ran on a GitHub-hosted runner or on the
    # studio (labels self-hosted + studio, runner mac-studio, doc/CI.md): any
    # other self-hosted job anywhere in the run disqualifies it. The manifest
    # says the same per file (rc-manifest.py); this asks the API, not the
    # run's own record. An API error skips the run (not known).
    hosted=$(api_retry "repos/$REPO/actions/runs/$id/jobs?filter=all&per_page=100" --paginate --jq '
      .jobs[] | select((.labels // []) | any(. == "self-hosted"))
              | select(((.labels // []) | any(. == "studio")) and .runner_name == "mac-studio" | not) | .name') \
      || { echo "Promotion: could not read the runners of run $id; skipping it"; unknown="could not read the runners of run $id"; continue; }
    if [ -n "$hosted" ]; then
      echo "Promotion: run $id ran jobs on a self-hosted runner other than the studio ($(tr '\n' ',' <<< "$hosted" | sed 's/,$//')); never a candidate"
      continue
    fi
    # Its unexpired artifacts (also: is the manifest there at all, before fetching it).
    live=$(api_retry "repos/$REPO/actions/runs/$id/artifacts?per_page=100" --paginate --jq '.artifacts[] | select(.expired == false) | .name') \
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
    msha=$("$PY" -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())' "$DIR/manifest.json")
    url="https://github.com/$REPO/actions/runs/$id"
    echo "::notice title=Release files promoted::tree $TREE: the files of candidate run $id ($branch, $sha, attempt $attempt): $url"
    { echo "promote=true"; echo "run_id=$id"; echo "run_attempt=$attempt"; echo "manifest_sha256=$msha"; echo "run_url=$url"; echo "reason=candidate run $id"; } >> "$OUT"
    echo "- **release files promoted** from candidate run [$id]($url) (\`$branch\`, \`${sha:0:12}\`, tree \`$TREE\`)" >> "$SUMMARY"
    return 0
  done <<< "$list"
  if [ -n "$unknown" ]; then WHY="$unknown"; return 2; fi
  if [ -n "$running" ]; then WHY="$running"; return 2; fi
  WHY="no completed dispatch run of tree $TREE with a successful release candidate job and a matching manifest"
  return 1
}

TREE=""; WID=""
END=$(( $(date +%s) + ${RC_LOOKUP_WAIT:-600} ))
while :; do
  lookup; rc=$?
  [ "$rc" = 0 ] && exit 0
  [ "$rc" = 1 ] && no "$WHY"
  # Not known yet.
  if [ "$REQUIRE" != 1 ]; then no "$WHY"; fi
  [ "$(date +%s)" -lt "$END" ] || no "$WHY (still not known after ${RC_LOOKUP_WAIT:-600} s)"
  echo "Promotion: not known yet ($WHY); asking again in ${RC_POLL:-60} s ($(( END - $(date +%s) )) s left)"
  sleep "${RC_POLL:-60}"
done
