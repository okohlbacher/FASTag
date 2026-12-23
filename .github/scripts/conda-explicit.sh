#!/usr/bin/env bash
# conda-explicit.sh export FILE | fetch LEG DIR
#
# One conda solve per run (owner decision 2026-12-07, BACKLOG finding #18):
# the build job of a leg solves .github/env/openms.yml (plus the leg's
# compilers) and exports the environment it got as an explicit list (conda's
# @EXPLICIT format: one package URL#md5 per line); the test job of that leg
# installs exactly that list, without a solve. The release gates' identity
# check (openms-identity.sh: build == test per leg) then compares one
# environment, not two solves that a conda-forge upload between them tells
# apart (glog, 1.20.0). No lock file is committed: each run still solves once.
#
#   export FILE    in the activated environment (bash -el): the explicit list
#                  to FILE. Every package line must carry an md5, which
#                  micromamba checks on install.
#   fetch LEG DIR  this run's artifact conda-explicit-LEG, uploaded by the
#                  current attempt of job "LEG build" (created at or after
#                  that job's start: a re-run build's new list, never the
#                  last attempt's), unpacked into DIR (DIR/conda-explicit.txt)
#                  once its zip matches the artifact's digest (the listing's
#                  "digest", sha256 of the zip that upload-artifact recorded;
#                  an artifact without one fails, as in fetch-artifact.sh).
#                  Waits while that job is queued or running, at most
#                  CONDA_LIST_WAIT minutes (default 45); fails at once when it
#                  completed without one; an API error is retried, then fails
#                  (5 in a row). Needs GH_TOKEN with actions: read. The bound
#                  is checked between API calls (a hanging call ends with the
#                  job's timeout). CONDA_LIST_SLEEP: seconds between polls (20).
set -euo pipefail
PY=
for p in python3 python; do
  "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null && { PY=$p; break; }
done

# FILE: @EXPLICIT, at least one package, every package URL#md5; sets N.
check_list() {
  local f=$1 bad
  grep -qx '@EXPLICIT' "$f" || { echo "::error::$f: no @EXPLICIT line"; exit 1; }
  N=$(grep -cE '^https?://' "$f" || true)
  [ "$N" -gt 0 ] || { echo "::error::$f lists no packages"; exit 1; }
  bad=$(grep -vE '^(#|@EXPLICIT$|$)' "$f" | grep -vE '^https?://[^ ]+#[0-9a-f]{32}$' || true)
  [ -z "$bad" ] || { echo "::error::$f: package lines without an md5:"; printf '%s\n' "$bad" | head -5; exit 1; }
}
# sha256 of a file, read from stdin (GNU sha256sum escapes a path holding a backslash, as Windows' RUNNER_TEMP does).
sha_of() { { if command -v sha256sum >/dev/null 2>&1; then sha256sum; else shasum -a 256; fi; } < "$1" | cut -d' ' -f1; }

case "${1:-}" in
export)
  out=${2:?FILE}
  MAMBA_EXE=${MAMBA_EXE:-$(command -v micromamba || true)}
  [ -n "$MAMBA_EXE" ] && [ -n "${CONDA_PREFIX:-}" ] || { echo "::error::no micromamba/CONDA_PREFIX: not in the conda environment"; exit 1; }
  mkdir -p "$(dirname "$out")"
  "$MAMBA_EXE" env export -p "$CONDA_PREFIX" --explicit --md5 | tr -d '\r' > "$out"
  check_list "$out"; n=$N h=$(sha_of "$out")
  echo "conda environment of this build: $n packages, explicit list sha256 $h"
  echo "- conda environment: $n packages, explicit list \`$h\` (the test job installs exactly this list)" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  ;;
fetch)
  leg=${2:?LEG} dir=${3:?DIR}
  [[ "$leg" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "::error::odd leg: $leg"; exit 1; }
  [ -n "$PY" ] || { echo "::error::no Python 3"; exit 1; }
  : "${GITHUB_REPOSITORY:?}" "${GITHUB_RUN_ID:?}"
  name="conda-explicit-$leg" job="$leg build"
  R="repos/$GITHUB_REPOSITORY/actions/runs/$GITHUB_RUN_ID"
  deadline=$(( $(date +%s) + ${CONDA_LIST_WAIT:-45} * 60 ))
  errs=0 id="" digest=""
  while :; do
    # The build job's latest attempt, and this run's artifacts of that name.
    # A job of a called workflow is listed as "<calling job> / <name>" (windows.yml in the release run).
    if j=$(gh api --paginate "$R/jobs?filter=latest&per_page=100" \
             --jq ".jobs[] | select(.name == \"$job\" or (.name | endswith(\" / $job\"))) | [.status, (.conclusion // \"-\"), (.started_at // \"-\")] | @tsv") \
       && a=$(gh api --paginate "$R/artifacts?name=$name&per_page=100" \
             --jq '.artifacts[] | select(.expired | not) | [.created_at, .id, (.digest // "-")] | @tsv'); then
      errs=0
      st=$(cut -f1 <<< "$j" | head -1) concl=$(cut -f2 <<< "$j" | head -1) since=$(cut -f3 <<< "$j" | head -1)
      if [ -n "$j" ] && [ "$since" != - ]; then
        # ISO 8601 UTC strings compare as text: the newest upload of this attempt.
        pick=$(awk -F'\t' -v s="$since" '$1 >= s' <<< "$a" | LC_ALL=C sort | tail -1)
        id=$(cut -f2 <<< "$pick") digest=$(cut -f3 <<< "$pick")
      fi
      [ -n "$id" ] && break
      if [ "$st" = completed ]; then
        echo "::error::job '$job' completed ($concl) without uploading $name in its latest attempt: no conda list to install"; exit 1
      fi
      echo "waiting for $name from job '$job' (${st:-not listed yet})"
    else
      errs=$((errs + 1))
      echo "GitHub API error ($errs of 5) while looking for $name"
      [ "$errs" -lt 5 ] || { echo "::error::the GitHub API failed 5 times in a row: cannot tell whether '$job' uploaded $name"; exit 1; }
    fi
    [ "$(date +%s)" -lt "$deadline" ] || { echo "::error::no $name from job '$job' within ${CONDA_LIST_WAIT:-45} min (last state: ${st:-unknown})"; exit 1; }
    sleep "${CONDA_LIST_SLEEP:-20}"
  done
  [[ "$digest" =~ ^sha256:[0-9a-f]{64}$ ]] \
    || { echo "::error::artifact $id ($name) has no sha256 digest ($digest): nothing to check its zip against"; exit 1; }
  mkdir -p "$dir"
  ok=0
  for i in 1 2 3; do
    if gh api "repos/$GITHUB_REPOSITORY/actions/artifacts/$id/zip" > "$dir/list.zip"; then
      got="sha256:$(sha_of "$dir/list.zip")"
      [ "$got" = "$digest" ] && { ok=1; break; }
      echo "::warning::artifact $id ($name): the zip has $got, the artifact's digest is $digest"
    fi
    [ "$i" = 3 ] || sleep $((i * 10))
  done
  [ "$ok" = 1 ] || { echo "::error::could not download artifact $id ($name) with its digest $digest"; exit 1; }
  "$PY" -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$dir/list.zip" "$dir"
  rm -f "$dir/list.zip"
  f="$dir/conda-explicit.txt"
  [ -s "$f" ] || { echo "::error::artifact $id ($name) has no conda-explicit.txt"; exit 1; }
  check_list "$f"; n=$N h=$(sha_of "$f")
  echo "conda list of job '$job' (artifact $id, zip $digest): $n packages, sha256 $h"
  echo "- conda environment from job '$job' (artifact $id): $n packages, explicit list \`$h\`, installed without a solve" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
  ;;
*) echo "usage: conda-explicit.sh export FILE | fetch LEG DIR" >&2; exit 2 ;;
esac
