#!/usr/bin/env bash
# Fetch the FASTag build that test-matrix.yml and gui-matrix.yml test
# (doc/TEST-SPEC.md 6.5). Nothing is built here.
#
#   tools/fetch_test_cli.sh <linux-x64|linux-arm64|macos-arm64|windows-x64|windows-gui> <dest>
#
# CLI_SOURCE  ci (default): the newest green ci.yml run of CLI_REF (default
#             main) that still has the platform's artifact (the portable
#             Linux tarballs, the macOS bundle);
#             release: the release RELEASE_TAG (default: the latest).
# CLI_SHA     a commit, for example a release tag's or a pull request's head.
#             The ci.yml run of that commit is used, after waiting for it to
#             finish (a tag's release build runs alongside). windows-gui uses
#             its windows.yml run. A tag whose run promoted an earlier release
#             candidate uploads no build artifacts: then the release itself is
#             used, once it is published (RELEASE_WAIT minutes, default 240).
# CLI_RUN_BRANCH  with CLI_SHA: the run's branch or tag (a release commit is
#             also on main, whose push run builds no installer).
# CLI_SHA_EVENT  with CLI_SHA: workflow_dispatch takes that commit's release
#             candidate run instead of a push or pull request run (gui-matrix.yml
#             dispatched with candidate=true, the GUI release gate; doc/CI.md):
#             a trusted producer's dispatch run whose "release candidate" job
#             passed. Newest first, a dispatch whose candidate job already ended
#             otherwise (skipped: no gui_full_payload; failed) is passed over;
#             the run taken is checked again once it has finished.
# CLI_FIND_ONLY  non-empty: wait for and name the build (run=), download
#             nothing.
# CLI_NO_WAIT non-empty, with CLI_SHA: take the run only if it has already
#             finished green, and a promoted release only if it is already
#             published; never poll (a job on the single studio runner).
# CLI_RUN_WAIT  with CLI_SHA: minutes to wait for the run to end, or with
#             CLI_WAIT=artifact for its artifact (default 280; for a release
#             candidate, CLI_SHA_EVENT=workflow_dispatch: 60 for ci.yml, whose
#             runs take 15-35, and 150 for windows.yml, whose runs take about
#             20 but 80-105 with a cold OpenMS cache; then an error naming the
#             run, not the job's timeout).
# CLI_WAIT    with CLI_SHA: run (default) waits for the whole run to pass;
#             artifact takes the platform's artifact as soon as its build job
#             has uploaded it (a pull request's GUI checks).
# CLI_RUN_ID  the run= a CLI_FIND_ONLY call printed (gui-matrix.yml job
#             cli-ready): that run, or "release <tag>", and no new lookup. The
#             run is checked again as below, and must be finished green; with
#             CLI_SHA it must be a run of exactly that commit (as cli-ready
#             found it), not any trusted producer's.
# CLI_SAME_RUN  non-empty: the artifact of this very run (GITHUB_RUN_ID), the
#             release run's own builds; nothing is looked up or waited for.
# TAXDB_TAG / TAXDB_SHA256  the taxonomy index copied beside a CLI that
#             carries none (Species, Characterize).
#
# Windows has no runnable CLI outside a release (ci.yml keeps only the bare
# exe), so windows-x64 is always a release zip. windows-gui fetches the NSIS
# installer: of the commit's windows.yml run with CLI_SHA (a tag), of a
# green windows.yml run of CLI_REF that has one (a gui_dry_run dispatch on
# the branch), else of the release.
#
# Only trusted producers (the executable runs on the test runner, the studio
# included): a run of this repository's own branches (head repository), that
# the owner started and (re-)ran (actor and triggering actor), of a push, a
# dispatch or the owner's pull request from this repository. With CLI_SHA:
# the run of exactly that commit (a push or pull request run); on a
# self-hosted runner from this repository too, so a fork's run of the same
# commit is never taken there. Anything else is skipped as if it were absent.
#
# Prints bin=, dir=, env=, source= (and installer= for windows-gui), and
# appends them to $GITHUB_OUTPUT when set. Needs gh with a token
# (GH_TOKEN); REPO defaults to $GITHUB_REPOSITORY, else okohlbacher/FASTag.
set -euo pipefail
PLAT=${1:?platform}
DEST=${2:?destination folder}
mkdir -p "$DEST"
DEST=$(cd "$DEST" && pwd)
FTC_ERR=$(mktemp); trap 'rm -f "$FTC_ERR" "$FTC_ERR.killed"' EXIT
REPO=${REPO:-${GITHUB_REPOSITORY:-okohlbacher/FASTag}}
SRC=${CLI_SOURCE:-ci}
REF=${CLI_REF:-main}
OWNER=${OWNER:-${GITHUB_REPOSITORY_OWNER:-${REPO%%/*}}}
[[ "$REPO" =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] && [[ "$OWNER" =~ ^[A-Za-z0-9_.-]+$ ]] \
  || { echo "fetch_test_cli.sh: odd repository $REPO or owner $OWNER" >&2; exit 2; }
[ -z "${CLI_SHA:-}" ] || [[ "$CLI_SHA" =~ ^[0-9a-f]{40}$ ]] \
  || { echo "fetch_test_cli.sh: CLI_SHA must be a full commit SHA, not '$CLI_SHA'" >&2; exit 2; }
# The trusted producers (jq over a workflow run; see above).
SAME_REPO="(.head_repository.full_name == \"$REPO\")"
TRUSTED="($SAME_REPO and .actor.login == \"$OWNER\" and .triggering_actor.login == \"$OWNER\" and (.event == \"push\" or .event == \"workflow_dispatch\" or .event == \"pull_request\"))"
SHA_OK=false
case "${CLI_SHA_EVENT:-}" in
  ""|workflow_dispatch) ;;
  *) echo "fetch_test_cli.sh: CLI_SHA_EVENT must be empty or workflow_dispatch, not '$CLI_SHA_EVENT'" >&2; exit 2 ;;
esac
if [ -n "${CLI_SHA:-}" ] && [ "${CLI_SHA_EVENT:-}" = workflow_dispatch ]; then
  SHA_OK="(.head_sha == \"$CLI_SHA\" and .event == \"workflow_dispatch\" and $TRUSTED)"
elif [ -n "${CLI_SHA:-}" ]; then
  SHA_OK="(.head_sha == \"$CLI_SHA\" and (.event == \"push\" or .event == \"pull_request\")"
  if [ "${RUNNER_ENVIRONMENT:-}" = self-hosted ]; then SHA_OK="$SHA_OK and $SAME_REPO"; fi
  SHA_OK="$SHA_OK)"
fi
# rc_job <run id>: the conclusion of the run's "release candidate" job (latest
# attempt), "pending" while it has none, "none" when the run has no such job,
# "unknown" when the jobs could not be read five times in a row (an API error
# is no "pending": that once took any run and waited on it).
rc_job() {
  local i c
  for i in 1 2 3 4 5; do
    if c=$(gh api "repos/$REPO/actions/runs/$1/jobs?per_page=100&filter=latest" \
         -q '([.jobs[] | select(.name == "release candidate")][0]) as $j | if $j == null then "none" else ($j.conclusion // "pending") end') \
       && [ -n "$c" ]; then
      echo "$c"; return 0
    fi
    echo "the jobs of $WF run $1 could not be read (try $i of 5)" >&2
    [ "$i" = 5 ] || sleep $((i * ${FETCH_CLI_SLEEP:-10}))
  done
  echo unknown
}
# bounded <seconds> <command...>: the command, killed after <seconds> (no timeout(1) on macOS; plain bash, so it
# works in Git Bash too); rc 124 when it was killed.
bounded() {
  local lim=$1 p w rc; shift
  rm -f "$FTC_ERR.killed"
  "$@" & p=$!
  # The mark first, then the kill: the caller reads the mark only when the command failed.
  # The watcher kills its own sleep when it is stopped (no sleep left behind after a fast download).
  ( trap 'kill "$s" 2>/dev/null; exit 0' TERM; sleep "$lim" & s=$!; wait "$s" || exit 0
    : > "$FTC_ERR.killed"; kill "$p" 2>/dev/null ) & w=$!
  wait "$p"; rc=$?
  kill "$w" 2>/dev/null; wait "$w" 2>/dev/null
  if [ "$rc" != 0 ] && [ -e "$FTC_ERR.killed" ]; then rc=124; fi
  rm -f "$FTC_ERR.killed"
  return $rc
}
# download <what> <command...>: up to three tries of a download into $DEST/dl, each bounded by FETCH_CLI_DL_TIMEOUT
# (300) seconds (a stalled artifact download once hung for 900 s; the next try took 2 min), then an error.
download() {
  local what=$1 i rc; shift
  for i in 1 2 3; do
    rm -rf "$DEST/dl"; rc=0
    bounded "${FETCH_CLI_DL_TIMEOUT:-300}" "$@" || rc=$?
    [ "$rc" = 0 ] && return 0
    echo "download of $what: try $i of 3 failed ($([ "$rc" = 124 ] && echo "stalled, killed after ${FETCH_CLI_DL_TIMEOUT:-300} s" || echo "exit $rc"))" >&2
    [ "$i" = 3 ] || sleep $((i * ${FETCH_CLI_SLEEP:-10}))
  done
  echo "::error::the download of $what failed three times" >&2
  return 1
}
# runs_of <gh -f/-F args...> -- <jq filter>: the ids of WF's runs that pass the filter, newest first (as listed),
# one per line; rc 1 when the list could not be read, or the answer is no run list (an empty or odd 200 body is
# "not known", never "no run"; gh's error or the odd body in $FTC_ERR).
runs_of() {
  local args=() body out
  while [ "$1" != -- ]; do args+=("$1"); shift; done; shift
  body=$(gh api -X GET "repos/$REPO/actions/workflows/$WF/runs" ${args[@]+"${args[@]}"} 2> "$FTC_ERR") || return 1
  out=$(jq -er "(.workflow_runs | arrays) as \$r | (\$r[] | select($1) | .id), \"\"" <<< "$body" 2>> "$FTC_ERR") \
    || { echo "no run list in the answer: '${body:0:120}'" >> "$FTC_ERR"; return 1; }
  grep . <<< "$out" || true
}
# run_read <run id> <jq> [view]: the run read with up to five tries (FETCH_CLI_SLEEP*i s apart; "view": through gh
# run view's status and conclusion); prints the jq answer, rc 1 when it could not be read (gh's last line in
# $FTC_ERR): "unknown", never an answer.
run_read() {
  local i o
  for i in 1 2 3 4 5; do
    if [ "${3:-}" = view ]; then
      if o=$(gh run view "$1" -R "$REPO" --json status,conclusion -q "$2" 2> "$FTC_ERR") && [ -n "$o" ]; then printf '%s\n' "$o"; return 0; fi
    elif o=$(gh api "repos/$REPO/actions/runs/$1" -q "$2" 2> "$FTC_ERR"); then printf '%s\n' "$o"; return 0; fi
    echo "$WF run $1 could not be read (try $i of 5): $(tail -1 "$FTC_ERR")" >&2
    [ "$i" = 5 ] || sleep $((i * ${FETCH_CLI_SLEEP:-10}))
  done
  return 1
}
# A candidate fetch: the run must be a release candidate whose job passed.
check_candidate() {
  [ "${CLI_SHA_EVENT:-}" = workflow_dispatch ] || return 0
  local c; c=$(rc_job "$1")
  [ "$c" != unknown ] || { echo "::error::$WF run $1 of ${CLI_SHA:-?}: its \"release candidate\" job could not be read (GitHub API); re-run this job" >&2; return 1; }
  [ "$c" = success ] || { echo "::error::$WF run $1 of ${CLI_SHA:-?} is no passed release candidate (its \"release candidate\" job: $c)" >&2; return 1; }
}
mkdir -p "$DEST"
out() {
  echo "$1"
  if [ -n "${GITHUB_OUTPUT:-}" ]; then echo "$1" >> "$GITHUB_OUTPUT"; fi
}

case "$PLAT" in
  linux-x64) ART=FASTag-linux-x64-portable ASSET=linux-x64.tar.gz WF=ci.yml ;;
  linux-arm64) ART=FASTag-linux-arm64-portable ASSET=linux-arm64.tar.gz WF=ci.yml ;;
  macos-arm64) ART=FASTag-bundle-macos-arm64 ASSET=macos-arm64.dmg WF=ci.yml ;;
  windows-x64) ART='' ASSET=windows-x64.zip WF=windows.yml ;;
  windows-gui) ART=FASTag-gui-windows-x64-installer ASSET=gui-windows-x64-setup.exe WF=windows.yml ;;
  *) echo "fetch_test_cli.sh: unknown platform $PLAT" >&2; exit 2 ;;
esac

# wait_run <run id>: wait, at most CLI_RUN_WAIT minutes, for the run to end; rc 0 when it ended green. Once `gh run
# watch`, which has no bound of its own: only the job's timeout (330 minutes) ended a wait on a run stuck in a queue
# (the studio offline, busy), with no message naming the cause. The default (280; 60 for a candidate) leaves room in such a job for the
# lookup above (up to 30 minutes); the error says what to do. (A promoted release's own wait, RELEASE_WAIT, comes
# after it and is bounded separately.) A failed status query is asked again,
# up to 15 times in a row.
# run_wait_limit: CLI_RUN_WAIT as a number of minutes (base 10: "08" is 8), or an error. A release candidate's
# default is about twice its run, a cold cache included: 60 for ci.yml, 150 for windows.yml (280 let the GUI gate
# wait hours for a candidate that was not coming).
run_wait_limit() {
  local d=280 l
  if [ "${CLI_SHA_EVENT:-}" = workflow_dispatch ]; then
    if [ "$WF" = windows.yml ]; then d=150; else d=60; fi
  fi
  l=${CLI_RUN_WAIT:-$d}
  [[ "$l" =~ ^[0-9]+$ ]] || { echo "::error::CLI_RUN_WAIT must be whole minutes, not '$l'" >&2; return 1; }
  echo $((10#$l))
}
wait_run() {
  local limit poll=${FETCH_CLI_POLL:-60} st errs=0 start now
  limit=$(run_wait_limit) || return 1
  start=$(date +%s)
  echo "waiting for $WF run $1 of ${CLI_SHA:0:10} (at most $limit minutes)" >&2
  while :; do
    # A completed run without a conclusion yet is no verdict: counted like an unreadable status.
    if st=$(gh run view "$1" -R "$REPO" --json status,conclusion -q '"\(.status) \(.conclusion)"' 2>/dev/null) && [ -n "$st" ] \
       && [ "$st" != "completed null" ] && [ "$st" != "completed " ]; then
      errs=0
      case "$st" in
        "completed success") return 0 ;;
        completed\ *) echo "$WF run $1 of ${CLI_SHA:0:10} failed (${st#completed })" >&2; return 1 ;;
      esac
    else
      errs=$((errs + 1))
      [ "$errs" -lt 15 ] || { echo "::error::the GitHub API failed 15 times in a row for the status of $WF run $1" >&2; return 1; }
    fi
    now=$(date +%s)
    if [ $((now - start)) -ge $((limit * 60)) ]; then
      echo "::error::$WF run $1 of ${CLI_SHA:0:10} did not finish within $limit minutes (CLI_RUN_WAIT; last status: ${st:-unknown}). Is its runner offline or busy (the studio)? Once that run is green, re-run this job (gh run rerun <this run> --failed)." >&2
      return 1
    fi
    sleep "$poll"
  done
}

# The run of WF that has artifact ART: of commit CLI_SHA (waited for), or the
# newest green one of REF. rc 0 with the run id (none found: nothing, for REF
# only), 1 an error, 2 unknown (the GitHub API kept failing: never "no run",
# never an older run or the release instead).
find_run() {
  local id cands lerr=0 lmsg=""
  if [ -n "${CLI_SHA:-}" ]; then
    # CLI_NO_WAIT: one look, no polling (see below). A list query that fails is "not known": asked again at the next
    # look, and five in a row end the lookup as unknown (it once read as "no run yet" for 30 minutes).
    for _ in $(seq 1 "$([ -n "${CLI_NO_WAIT:-}" ] && echo 1 || echo 60)"); do
      id=""
      if cands=$(runs_of -f head_sha="$CLI_SHA" ${CLI_RUN_BRANCH:+-f branch="$CLI_RUN_BRANCH"} -F per_page=10 -- "$SHA_OK"); then
        lerr=0
        if [ "${CLI_SHA_EVENT:-}" = workflow_dispatch ]; then
          # Newest first; pass over a dispatch whose candidate job already ended otherwise.
          for cand in $cands; do
            c=$(rc_job "$cand")
            case "$c" in
              success|pending) id=$cand; break ;;
              unknown) echo "::error::$WF run $cand of ${CLI_SHA:0:10}: its \"release candidate\" job could not be read (GitHub API); re-run this job" >&2; return 2 ;;
            esac
          done
        else
          id=$(head -1 <<< "$cands")
        fi
      else
        lerr=$((lerr + 1)); lmsg=$(tail -1 "$FTC_ERR" 2>/dev/null)
        echo "the $WF runs of ${CLI_SHA:0:10} could not be listed ($lerr in a row): $lmsg" >&2
        if [ "$lerr" -ge 5 ] || [ -n "${CLI_NO_WAIT:-}" ]; then
          echo "::error::the $WF runs of $CLI_SHA could not be listed (GitHub API: $lmsg): unknown, not \"no run\"; re-run this job" >&2
          return 2
        fi
      fi
      [ -n "$id" ] && break
      [ -n "${CLI_NO_WAIT:-}" ] || sleep "${FETCH_CLI_LIST_POLL:-30}"
    done
    [ -n "$id" ] || { echo "no $WF run of $CLI_SHA" >&2; return 1; }
    if [ "${CLI_WAIT:-run}" = artifact ] && [ -n "$ART" ]; then
      # A pull request's GUI checks (gui-matrix.yml, mode pr): the build job
      # uploads ART long before the whole run (tests, other legs) ends.
      # Bounded as wait_run is (CLI_RUN_WAIT minutes).
      local st arts errs=0 done_checks=0 limit start
      limit=$(run_wait_limit) || return 1
      start=$(date +%s)
      echo "waiting for $ART of $WF run $id of ${CLI_SHA:0:10} (at most $limit minutes)" >&2
      # An attempt of "Re-run all jobs" may still list the previous
      # attempt's artifact; the run is the unit here, as in the default path.
      while :; do
        st=$(gh run view "$id" -R "$REPO" --json status -q .status 2>/dev/null) || st=""
        if arts=$(gh api --paginate "repos/$REPO/actions/runs/$id/artifacts?per_page=100" 2>/dev/null \
                    | jq -ers "if length == 0 or any(.[]; (.artifacts | type) != \"array\") then error(\"no artifact list\")
                               else [.[].artifacts[] | select(.name == \"$ART\" and .expired != true) | .name] | join(\"\\n\") end") && [ -n "$st" ]; then
          errs=0
          if [ -n "$arts" ]; then echo "$id"; return 0; fi
          # Finished without it: ask twice more before giving up.
          if [ "$st" = completed ]; then
            done_checks=$((done_checks + 1))
            [ "$done_checks" -lt 3 ] || { echo "$WF run $id of ${CLI_SHA:0:10} ended without $ART" >&2; return 1; }
          fi
        else
          errs=$((errs + 1))
          [ "$errs" -lt 15 ] || { echo "the GitHub API failed 15 times in a row for $WF run $id" >&2; return 1; }
        fi
        if [ $(($(date +%s) - start)) -ge $((limit * 60)) ]; then
          echo "::error::$WF run $id of ${CLI_SHA:0:10} has no $ART after $limit minutes (CLI_RUN_WAIT; run status: ${st:-unknown}). Is its build job queued (no runner)? Once it has uploaded $ART, re-run this job." >&2
          return 1
        fi
        sleep "${FETCH_CLI_POLL:-60}"
      done
    fi
    if [ -n "${CLI_NO_WAIT:-}" ]; then
      # On the studio (gui-matrix.yml, after job cli-ready waited on Linux):
      # never wait here, on the only runner the run's own macOS jobs need.
      local cs
      cs=$(run_read "$id" '"\(.status) \(.conclusion)"' view) \
        || { echo "::error::$WF run $id of ${CLI_SHA:0:10}: unknown (GitHub API: $(tail -1 "$FTC_ERR")): not known whether it finished green; re-run this job" >&2; return 2; }
      [ "$cs" = "completed success" ] || { echo "$WF run $id of ${CLI_SHA:0:10} is '$cs', not a finished green run (CLI_NO_WAIT; re-run this job once it is)" >&2; return 1; }
      check_candidate "$id" || return 1
      echo "$id"; return 0
    fi
    wait_run "$id" || return 1
    check_candidate "$id" || return 1
    echo "$id"
    return 0
  fi
  # The newest green run of REF that still has ART. A failed query is asked again (five tries); still failing, it is
  # unknown (rc 2): an artifacts query that failed once skipped that run and took an older one, and a failed list
  # tested the release instead.
  local i r
  for i in 1 2 3 4 5; do
    if cands=$(runs_of -f branch="$REF" -f status=success -F per_page=30 -- "$TRUSTED"); then lerr=0; break; fi
    lerr=1; lmsg=$(tail -1 "$FTC_ERR" 2>/dev/null)
    echo "the green $WF runs of $REF could not be listed (try $i of 5): $lmsg" >&2
    [ "$i" = 5 ] || sleep $((i * ${FETCH_CLI_SLEEP:-10}))
  done
  [ "$lerr" = 0 ] || { echo "::error::the green $WF runs of $REF could not be listed (GitHub API: $lmsg): unknown; not testing an older build or the release instead" >&2; return 2; }
  for id in $cands; do
    r=0; has_art "$id" live || r=$?
    case "$r" in
      0) echo "$id"; return 0 ;;
      2) echo "::error::the artifacts of $WF run $id could not be read (GitHub API): unknown; not testing an older build or the release instead" >&2; return 2 ;;
    esac
  done
}

unpack() {
  case "$1" in
    *.zip) (cd "$DEST" && 7z x -y "$1" >/dev/null) ;;
    *.tar.gz) tar -xzf "$1" -C "$DEST" ;;
    *.dmg)
      # A disk image with a licence: attach it non-interactively at a mount
      # point of our own (ci.yml's form: yes on stdin, no pipe for pipefail
      # to trip on), and detach it whatever the copy does.
      local m="$DEST/mnt" rc=0
      mkdir -p "$m"
      hdiutil attach -nobrowse -readonly -noautoopen -mountpoint "$m" "$1" < <(yes) >/dev/null
      cp -R "$m/FASTag" "$DEST/" || rc=$?
      hdiutil detach "$m" >/dev/null || hdiutil detach -force "$m" >/dev/null || true
      return $rc ;;
    *.exe) ;;
  esac
}

got=""
# CLI_RUN_ID: the build job cli-ready found (and waited for) on Linux, checked
# again here, so that the studio job tests the run named in cli-ready's log.
PINNED_RUN=""
# CLI_SAME_RUN: the release run (ci.yml with the input release, doc/CI.md):
# gui-matrix.yml is a called job of the run that built the files, so the
# artifacts are this run's own: no lookup, no other run. The calling job
# needs the Linux and macOS builds; the Windows installer (the called
# windows.yml) is waited for below, without waiting for windows.yml's tests.
if [ -n "${CLI_SAME_RUN:-}" ]; then
  [[ "${GITHUB_RUN_ID:-}" =~ ^[0-9]+$ ]] && [ -n "$ART" ] \
    || { echo "::error::CLI_SAME_RUN needs GITHUB_RUN_ID and a platform with a build artifact (not $PLAT)" >&2; exit 1; }
  SRC=ci; CLI_RUN_ID=""; unset CLI_SHA
  PINNED_RUN=$GITHUB_RUN_ID
fi
case "${CLI_RUN_ID:-}" in
  "") ;;
  "release "*)
    SRC=release; unset CLI_SHA
    t=${CLI_RUN_ID#release }; [ "$t" = latest ] || RELEASE_TAG=$t ;;
  *)
    [[ "$CLI_RUN_ID" =~ ^[0-9]+$ ]] || { echo "::error::odd CLI_RUN_ID '$CLI_RUN_ID'" >&2; exit 1; }
    [ -n "$ART" ] || { echo "::error::CLI_RUN_ID with $PLAT, which has no build artifact" >&2; exit 1; }
    # With CLI_SHA: a run of that commit (SHA_OK, what cli-ready's lookup took); a trusted producer's run of another
    # commit once passed here (#323 review).
    if [ -n "${CLI_SHA:-}" ]; then PIN_OK=$SHA_OK; else PIN_OK=$TRUSTED; fi
    # The answer is the id or "no", never empty: an empty 200 body is unknown, not "not a green run".
    ok=$(run_read "$CLI_RUN_ID" "if (.id | type) != \"number\" then error(\"no run in the answer\") elif (.path == \".github/workflows/$WF\" and .status == \"completed\" and .conclusion == \"success\" and $PIN_OK) then .id else \"no\" end") \
      && [ -n "$ok" ] || { echo "::error::$WF run $CLI_RUN_ID: unknown (GitHub API: $(tail -1 "$FTC_ERR")): not known whether it is a finished green run; re-run this job" >&2; exit 1; }
    [ "$ok" = "$CLI_RUN_ID" ] || { echo "::error::$WF run $CLI_RUN_ID is not a finished green run of a trusted producer${CLI_SHA:+ of $CLI_SHA}" >&2; exit 1; }
    check_candidate "$CLI_RUN_ID" || exit 1
    PINNED_RUN=$CLI_RUN_ID ;;
esac
if [ -n "${CLI_FIND_ONLY:-}" ] && { [ "$SRC" != ci ] || [ -z "$ART" ]; }; then
  out "run=release ${RELEASE_TAG:-latest}"; exit 0
fi
# has_art <run id> [live]: the run's artifacts list names ART (rc 0; with "live" an unexpired one), or does not
# (rc 1); a failed API call is asked again, up to five times, then rc 2. A failed call was once read as "no
# artifact" (an HTTP 502 for the 1.21.1 GUI gate's candidate): the job then waited for a release that was never
# coming.
has_art() {
  local i names live=""
  [ "${2:-}" = live ] && live=' and .expired != true'
  for i in 1 2 3 4 5; do
    if names=$(gh api --paginate "repos/$REPO/actions/runs/$1/artifacts?per_page=100" \
                 | jq -ers "if length == 0 or any(.[]; (.artifacts | type) != \"array\") then error(\"no artifact list\")
                            else [.[].artifacts[] | select(.name == \"$ART\"$live) | .name] | join(\"\\n\") end"); then
      [ -n "$names" ] && return 0 || return 1
    fi
    echo "the artifacts of $WF run $1 could not be read (try $i of 5)" >&2
    sleep $((i * ${FETCH_CLI_SLEEP:-10}))
  done
  return 2
}
if [ -n "${CLI_SAME_RUN:-}" ]; then
  # ponytail: a deadline only. A failed build is noticed when it runs out, not at once.
  waited=0
  while :; do
    arc=0; has_art "$GITHUB_RUN_ID" live || arc=$?
    [ "$arc" != 0 ] || break
    [ "$arc" != 2 ] || { echo "::error::the GitHub API failed five times for this run's artifacts" >&2; exit 1; }
    [ "$waited" -lt "${CLI_SAME_RUN_WAIT:-3600}" ] \
      || { echo "::error::no $ART in this run after ${CLI_SAME_RUN_WAIT:-3600} s: did its build job fail?" >&2; exit 1; }
    echo "waiting for this run's $ART" >&2
    sleep "${FETCH_CLI_LIST_POLL:-30}"; waited=$((waited + ${FETCH_CLI_LIST_POLL:-30}))
  done
fi
if [ "$SRC" = ci ] && [ -n "$ART" ]; then
  if [ -n "$PINNED_RUN" ]; then run=$PINNED_RUN
  else
    frc=0; run=$(find_run) || frc=$?
    # Unknown (the GitHub API kept failing) is an error here, never "no run": no older run, no release instead.
    [ "$frc" != 2 ] || exit 1
  fi
  # (CLI_WAIT=artifact has just seen the artifact: never a promoted release. A release candidate,
  # CLI_SHA_EVENT=workflow_dispatch, is a full build: never one either.)
  art=0
  if [ -z "$PINNED_RUN" ] && [ -n "$run" ] && [ -n "${CLI_SHA:-}" ] && [ "${CLI_WAIT:-run}" != artifact ]; then
    has_art "$run" || art=$?
    [ "$art" != 2 ] || { echo "::error::the GitHub API failed five times for the artifacts of $WF run $run" >&2; exit 1; }
    if [ "$art" = 1 ] && [ "${CLI_SHA_EVENT:-}" = workflow_dispatch ]; then
      echo "::error::$WF run $run of ${CLI_SHA:0:10} is a release candidate without $ART" >&2; exit 1
    fi
  fi
  if [ "$art" = 1 ]; then
    # A promoted release candidate: the tag's run built nothing. Use the
    # release once it is published. Only a tag's push run promotes: any other
    # run without ART (a pull request's run, a branch push) is an error, not
    # a wait for a release named after a branch (#323 review). The run's own
    # event and ref decide; unreadable is unknown.
    ev=$(run_read "$run" 'if (.event | type) != "string" then error("no run in the answer") else "\(.event) \(.head_branch)" end') \
      && [ -n "$ev" ] || { echo "::error::$WF run $run of ${CLI_SHA:0:10}: unknown (GitHub API: $(tail -1 "$FTC_ERR")): not known whether it is a tag's run; re-run this job" >&2; exit 1; }
    case "$ev" in
      "push ${CLI_RUN_BRANCH:-}") [[ "${CLI_RUN_BRANCH:-}" == v[0-9]* ]] ;;
      *) false ;;
    esac || { echo "::error::$WF run $run of ${CLI_SHA:0:10} has no $ART and is not a tag's push run ('$ev', CLI_RUN_BRANCH '${CLI_RUN_BRANCH:-}'): no promoted release to wait for" >&2; exit 1; }
    echo "::notice::$WF run $run of ${CLI_SHA:0:10} has no $ART (a promoted release): waiting for the release ${CLI_RUN_BRANCH:-}" >&2
    # CLI_NO_WAIT: the release must be published already (job cli-ready
    # waited for it on Linux); one look, never hours on the studio.
    pub=""; last=""; errs=0
    for _ in $(seq 1 "$([ -n "${CLI_NO_WAIT:-}" ] && echo 1 || echo $(( ${RELEASE_WAIT:-240} * 2 )))"); do
      # An API error is "not known yet" while waiting (15 in a row end it); the last answer is named if the wait
      # runs out.
      if d=$(gh release view "${CLI_RUN_BRANCH:?}" -R "$REPO" --json isDraft -q '.isDraft' 2> "$FTC_ERR") && [[ "$d" =~ ^(true|false)$ ]]; then
        errs=0
        [ "$d" = false ] && { pub=1; break; }
        last="a draft ($d)"
      else
        errs=$((errs + 1)); last="unknown (GitHub API: $(tail -1 "$FTC_ERR")${d:+; answer $d})"
        [ "$errs" -lt 15 ] || { echo "::error::the release ${CLI_RUN_BRANCH} could not be read 15 times in a row: $last" >&2; exit 1; }
      fi
      [ -n "${CLI_NO_WAIT:-}" ] || sleep "${FETCH_CLI_RELEASE_POLL:-30}"
    done
    if [ -n "${CLI_NO_WAIT:-}" ] && [ -z "$pub" ]; then
      echo "::error::the release ${CLI_RUN_BRANCH} is not published (CLI_NO_WAIT: no draft, no waiting; re-run this job once it is; last answer: $last)" >&2
      exit 1
    fi
    # The wait ran out: an error naming the last answer, never a download of whatever the tag holds.
    [ -n "$pub" ] || { echo "::error::the release ${CLI_RUN_BRANCH} is not published after ${RELEASE_WAIT:-240} minutes (RELEASE_WAIT; last answer: $last)" >&2; exit 1; }
    RELEASE_TAG=$CLI_RUN_BRANCH
    run=""
    unset CLI_SHA
  fi
  # CLI_FIND_ONLY: only wait for and name the build (gui-matrix.yml job
  # cli-ready, on Linux, so that the macOS job never waits on the only
  # studio runner for a run whose own macOS jobs need it).
  # A commit's build that is not there fails here too: cli-ready must not
  # name the latest release for gui-replay to test instead (CLI_RUN_ID).
  if [ -n "${CLI_FIND_ONLY:-}" ]; then
    [ -n "$run" ] || [ -z "${CLI_SHA:-}" ] || { echo "::error::the $WF build of ${CLI_SHA} is not available" >&2; exit 1; }
    out "run=${run:-release ${RELEASE_TAG:-latest}}"
    exit 0
  fi
  if [ -n "$run" ]; then
    download "$ART of $WF run $run" gh run download "$run" -R "$REPO" -n "$ART" -D "$DEST/dl" || exit 1
    sha=$(gh run view "$run" -R "$REPO" --json headSha -q .headSha)
    for f in "$DEST"/dl/*; do unpack "$f"; done
    got="$WF run $run (${CLI_SHA:+commit }${CLI_SHA:-$REF} @ ${sha:0:10}), artifact $ART"
    out "run=$run"
  elif [ -n "${CLI_SHA:-}" ]; then
    echo "::error::the $WF build of ${CLI_SHA} is not available" >&2
    exit 1
  else
    echo "::warning::no green $WF run of $REF with $ART: testing the release instead" >&2
  fi
fi
if [ -z "$got" ]; then
  tag=${RELEASE_TAG:-}
  [ -n "$tag" ] || tag=$(gh release view -R "$REPO" --json tagName -q .tagName)
  download "FASTag-${tag#v}-$ASSET of $tag" gh release download "$tag" -R "$REPO" -p "FASTag-${tag#v}-$ASSET" -D "$DEST/dl" || exit 1
  for f in "$DEST"/dl/*; do unpack "$f"; done
  got="release $tag"
fi
out "source=$got"

if [ "$PLAT" = windows-gui ]; then
  inst=""
  for f in "$DEST"/dl/*setup*.exe; do [ -e "$f" ] && { inst=$f; break; }; done
  [ -n "$inst" ] || { echo "::error::no installer in $DEST/dl" >&2; ls -la "$DEST/dl" >&2; exit 1; }
  # For PowerShell: a Windows path, not Git Bash's /d/a/...
  if command -v cygpath >/dev/null; then inst=$(cygpath -w "$inst"); fi
  out "installer=$inst"
  exit 0
fi

case "$PLAT" in
  windows-*)
    bin=$(cygpath -m "$DEST/FASTag/FASTag.core.exe")
    out "env=--env OPENMS_DATA_PATH=$(cygpath -m "$DEST/FASTag/share-OpenMS") --env OPENBLAS_NUM_THREADS=1" ;;
  *)
    bin="$DEST/FASTag/FASTag"
    out "env=" ;;
esac
[ -e "$bin" ] || { ls -la "$DEST" "$DEST/FASTag" >&2 || true; echo "::error::no CLI at $bin" >&2; exit 1; }
out "bin=$bin"
out "dir=$DEST/FASTag"

# The taxonomy index beside the CLI, where it finds it (share-FASTag-taxonomy).
D="$DEST/FASTag/share-FASTag-taxonomy"
if ! ls "$D"/tax_k7.* >/dev/null 2>&1 && [ -n "${TAXDB_TAG:-}" ]; then
  gh release download "$TAXDB_TAG" -R "$REPO" -p 'FASTag-taxonomy-k7.tar.gz' -D "$DEST/taxdb"
  have=$( (sha256sum 2>/dev/null || shasum -a 256) < "$DEST/taxdb/FASTag-taxonomy-k7.tar.gz" | cut -d' ' -f1)
  [ "$have" = "${TAXDB_SHA256:-}" ] || { echo "::error::taxonomy sha256 $have" >&2; exit 1; }
  (cd "$DEST/taxdb" && tar -xzf FASTag-taxonomy-k7.tar.gz)
  mkdir -p "$D"
  cp "$DEST"/taxdb/share-FASTag-taxonomy/tax_k7.* "$D/"
fi
