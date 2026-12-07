#!/bin/bash
# FASTag's runners on the Studio: job-started hook of both, "mac-studio"
# (the default macOS runner: builds, signing, GUI replay) and
# "mac-studio-test" (ci.yml's test-macos and promoted-smoke-macos only);
# ACTIONS_RUNNER_HOOK_JOB_STARTED
# in each runner's .env, deployed as <runner>/hooks/job-started.sh (doc/CI.md).
#
# Runs before the first step of every job this runner picks up. A refused
# job's Runner.Worker is killed (SIGKILL), so that no step of it runs.
# exit 1 alone is not enough: it only marks the job failed, and the worker
# then still runs every step whose condition holds after a failure -- if:
# always() and if: failure() steps of whatever YAML the job carries. The
# probe run 47277854571 (2026-12-04, a workflow outside the allow-list) was
# DENIED here and its always() and failure() steps ran anyway. A TERM is
# no better: the worker treats it as a cancel, and a cancelled job runs its
# always() steps too.
#
# 1. GATE. Only runs of okohlbacher/FASTag's ci.yml, test-matrix.yml or
#    gui-matrix.yml that okohlbacher started (and, for a re-run, re-started)
#    and sent: a push (main, a v* tag), okohlbacher's own pull request whose
#    head is in okohlbacher/FASTag itself (never a fork's), or a workflow_dispatch whose
#    input macos_runner is not github. A schedule, a fork's pull request, a
#    bot's or a collaborator's run, pull_request_target and anything else
#    that names this runner's labels is refused. The workflows only send
#    such runs here (doc/CI.md, "The studio runner"); this is the runner's
#    own check, independent of whatever YAML a branch carries.
# 2. ROLE. Which runner this is comes from the name config.sh registered
#    (<runner>/.runner), never from the job. mac-studio-test takes only
#    ci.yml's jobs test-macos (ctest) and promoted-smoke-macos (a tag's check
#    of the promoted, notarized images): no signing, no GUI replay ever runs
#    there.
# 3. CLEAN SLATE. The job's workspace is emptied and the job HOME loses what
#    the previous job may have left (the whole micromamba root: an env linked
#    from a kept package cache once ran clang from pkgs/, where its @rpath
#    libraries are not; shell init blocks), and App Store Connect key
#    material a hard-killed job left in the runner's temp is deleted, and
#    disk images it left mounted under the runner's work folder detached.
set -u
R=$(cd "$(dirname "$0")/.." && pwd -P)   # the runner root: this script is <runner>/hooks/job-started.sh
LOG="$R/_diag/hooks.log"
mkdir -p "$R/_diag"
# This runner's registered name: .runner, the JSON config.sh wrote (with a
# byte-order mark, which /usr/bin/jq 1.7 reads). Unreadable: no name, every job refused.
NAME=$(/usr/bin/jq -r '.agentName // ""' "$R/.runner" 2>/dev/null) || NAME=
log() { printf '%s job-started run=%s job=%s %s\n' "$(date -u +%FT%TZ)" "${GITHUB_RUN_ID:-?}" "${GITHUB_JOB:-?}" "$*" >> "$LOG"; echo "${NAME:-mac-studio}: $*"; }
deny() {
  log "DENIED: $*"
  echo "::error title=${NAME:-mac-studio} refused this job::$* -- this self-hosted runner only takes okohlbacher/FASTag's own pushes, same-repository pull requests and dispatches by its owner (doc/CI.md)."
  # Kill the worker that would run the job's remaining steps (see above).
  # The listener reports the job as failed and takes the next one.
  local p=$$ c
  while [ "${p:-0}" -gt 1 ]; do
    c=$(ps -o comm= -p "$p" 2>/dev/null) || break
    case "$c" in
      *Runner.Worker)
        log "DENIED: killing Runner.Worker $p"
        kill -KILL "$p" 2>/dev/null || true
        sleep 2
        exit 1 ;;
    esac
    p=$(ps -o ppid= -p "$p" 2>/dev/null | tr -d ' ') || break
  done
  log "DENIED, but no Runner.Worker among the hook's ancestors: the job's always() steps may still run"
  exit 1
}

EV=${GITHUB_EVENT_NAME:-}
REPO=${GITHUB_REPOSITORY:-}
ACTOR=${GITHUB_ACTOR:-}
TRIG=${GITHUB_TRIGGERING_ACTOR:-}
WF=${GITHUB_WORKFLOW_REF:-}
P=${GITHUB_EVENT_PATH:-}

[ "$REPO" = okohlbacher/FASTag ] || deny "repository '$REPO'"
case "$EV" in push|pull_request|workflow_dispatch) ;; *) deny "event '$EV'" ;; esac
[ "$ACTOR" = okohlbacher ] || deny "actor '$ACTOR'"
[ "$TRIG" = okohlbacher ] || deny "triggering actor '$TRIG'"
case "$WF" in
  okohlbacher/FASTag/.github/workflows/ci.yml@*) ;;
  okohlbacher/FASTag/.github/workflows/test-matrix.yml@*) ;;
  okohlbacher/FASTag/.github/workflows/gui-matrix.yml@*) ;;
  *) deny "workflow '$WF' (ci.yml, test-matrix.yml or gui-matrix.yml)" ;;
esac
case "$EV:${WF#*@}" in
  push:refs/heads/main|push:refs/tags/v*) ;;
  pull_request:refs/pull/*/merge) ;;
  workflow_dispatch:refs/heads/*|workflow_dispatch:refs/tags/v*) ;;
  *) deny "event $EV on ref '${WF#*@}'" ;;
esac
[ -n "$P" ] && [ -r "$P" ] || deny "no event payload"
# /usr/bin/jq ships with macOS 15 and later; without it every job is denied.
IN=$(/usr/bin/jq -r '.inputs.macos_runner // ""' "$P" 2>/dev/null) || IN=
SENDER=$(/usr/bin/jq -r '.sender.login // ""' "$P" 2>/dev/null) || SENDER=
PREPO=$(/usr/bin/jq -r '.repository.full_name // ""' "$P" 2>/dev/null) || PREPO=
HREPO=$(/usr/bin/jq -r '.pull_request.head.repo.full_name // ""' "$P" 2>/dev/null) || HREPO=
PAUTH=$(/usr/bin/jq -r '.pull_request.user.login // ""' "$P" 2>/dev/null) || PAUTH=
[ "$SENDER" = okohlbacher ] || deny "event sender '$SENDER'"
[ "$PREPO" = okohlbacher/FASTag ] || deny "event repository '$PREPO'"
if [ "$EV" = pull_request ]; then
  [ "$HREPO" = okohlbacher/FASTag ] || deny "pull request from '$HREPO' (a fork's never runs here)"
  # The owner's own pull request: an owner's label or reopen on someone
  # else's pull request must not run that code here.
  [ "$PAUTH" = okohlbacher ] || deny "pull request by '$PAUTH'"
fi
if [ "$EV" = workflow_dispatch ]; then [ "$IN" != github ] || deny "input macos_runner is github"; fi
# --- role ------------------------------------------------------------------
# mac-studio-test runs ci.yml's ctest job and the tag's smoke of the
# promoted macOS images only (its labels: self-hosted, macOS, ARM64,
# studio-test). Signing (one keychain search list per job HOME, the
# account's login keychain) and the WebKit GUI replay (one WindowServer
# session) stay on mac-studio.
case "$NAME" in
  mac-studio) ;;
  mac-studio-test)
    case "${WF%%@*}:${GITHUB_JOB:-}" in
      okohlbacher/FASTag/.github/workflows/ci.yml:test-macos) ;;
      okohlbacher/FASTag/.github/workflows/ci.yml:promoted-smoke-macos) ;;
      *) deny "job '${GITHUB_JOB:-}' of '${WF%%@*}' on the test runner (it takes only ci.yml's test-macos and promoted-smoke-macos)" ;;
    esac ;;
  *) deny "runner '$NAME' (this hook serves mac-studio and mac-studio-test)" ;;
esac
log "accepted: $WF (actor $ACTOR, attempt ${GITHUB_RUN_ATTEMPT:-?})"

# --- clean slate ---------------------------------------------------------
# Disk images a job mounted under this runner's work folder (ci.yml's
# promoted-smoke-macos mounts the promoted images in its RUNNER_TEMP and
# detaches them in an always() step; a job killed hard never gets there).
# Only mounts under <runner>/_work/, by path; logged by mount point.
mnt=$(/sbin/mount 2>/dev/null | sed -n 's|^.* on \(/.*\) ([^()]*)$|\1|p' | grep -F "$R/_work/") || mnt=
if [ -n "$mnt" ]; then
  while IFS= read -r m; do /usr/bin/hdiutil detach "$m" -force > /dev/null 2>&1 || true; done <<< "$mnt"
  still=$(/sbin/mount 2>/dev/null | sed -n 's|^.* on \(/.*\) ([^()]*)$|\1|p' | grep -F "$R/_work/") || still=
  log "disk images detached: $(printf '%s\n' "$mnt" | tr '\n' ' ')${still:+-- STILL MOUNTED: $(printf '%s\n' "$still" | tr '\n' ' ')}"
fi
# The workspace of okohlbacher/FASTag is always <runner>/_work/FASTag/FASTag.
# A fixed path, never GITHUB_WORKSPACE: a step can rewrite that variable
# (GITHUB_ENV) before the job-completed hook reads it.
WS="$R/_work/FASTag/FASTag"
[ -d "$WS" ] && find "$WS" -mindepth 1 -maxdepth 1 -exec rm -rf {} + 2>/dev/null
H="$R/home"
rm -rf "$H/micromamba" "$H/micromamba-bin" "$H/.bash_profile" "$H/.bashrc" "$H/.zshrc" "$H/.profile" \
       "$H/.condarc" "$H/.mambarc" 2>/dev/null
# The ci.yml build steps write a few fixed names under /tmp; never the files
# of another runner's job (only these exact FASTag names). Only mac-studio,
# which runs those steps: the test runner's hooks would pull them away from
# a build running beside its job.
[ "$NAME" != mac-studio ] || rm -rf /tmp/ci-bruker.tsv /tmp/ci-bruker.log /tmp/ci-thermo.tsv /tmp/ci-thermo.log /tmp/ci-thermo-q1.* /tmp/ci-thermo-q2.* \
       /tmp/smoke-mzpeak.tsv /tmp/portability-check.tsv /tmp/mzpeak-check.tsv /tmp/bundle-mzpeak \
       /tmp/bundle-help.txt /tmp/taxdb /tmp/smoke.tsv /tmp/smoke.species.tsv /tmp/smoke_call.tsv /tmp/smoke_call.species.tsv \
       /tmp/disk.txt /tmp/needed.txt 2>/dev/null || true
# Keychains. HOME is the runner's own (<runner>/home, its .env), and with
# Library/Preferences there, `security` keeps the "user" keychain search
# list and default keychain of every job in <runner>/home, not in the
# account's: a job's signing keychain never enters the list that the
# account's other services (Hermes) use. Here the job's keychains (ci.yml
# keeps them in RUNNER_TEMP, under this runner) leave that runner list and
# are deleted, even when the job was cancelled before its own cleanup.
# (The runner runs hooks with bash -e -o pipefail: nothing here may fail
# the job, hence the || true.)
mkdir -p "$H/Library/Preferences" "$H/Library/Keychains" 2>/dev/null || true
kc=$(security list-keychains -d user 2>&1 | tr -d '"' | sed 's/^ *//') || kc="(security list-keychains failed: $kc)"
case "$kc" in
  /*) keep=$(printf '%s\n' "$kc" | grep -v "^$R/" | grep .) || keep=""
      if [ -n "$keep" ] && [ "$kc" != "$keep" ]; then
        kcs=()
        while IFS= read -r k; do [ -z "$k" ] || kcs+=("$k"); done <<< "$keep"
        security list-keychains -d user -s "${kcs[@]}" 2>/dev/null || true
        log "keychain search list: removed this runner's keychains"
      fi ;;
  "") ;;
  *) log "keychain search list unreadable: $(printf '%s' "$kc" | tr '\n' ' ')" ;;
esac
dk=$(security default-keychain -d user 2>/dev/null | tr -d '" ') || dk=""
case "$dk" in
  "$R"/*) security default-keychain -d user -s /Library/Keychains/System.keychain 2>/dev/null || true
          log "default keychain (runner domain): away from this runner's keychain" ;;
esac
find "$R/_work/_temp" -maxdepth 1 -name '*.keychain-db' -exec security delete-keychain {} \; 2>/dev/null || true
# The certificate file of ci.yml's import step, should a hard kill have
# come between writing it and its trap.
rm -f "$R/_work/_temp/cert.p12" 2>/dev/null || true
# App Store Connect API key material: ci.yml's import step writes the .p8
# into RUNNER_TEMP/asc-api-key.<random>/ and its always() step "Delete
# signing keychain" removes it; a job killed hard in between (its worker
# killed, the listener or the Studio down) never gets there. The fixed
# path, never RUNNER_TEMP (a step can rewrite it). Names only, never contents.
T="$R/_work/_temp"
# A temp folder that exists but cannot be searched is logged, never read as "none".
asc=$(find "$T" -maxdepth 1 -name 'asc-api-key.*' 2>/dev/null) || { asc=; [ ! -d "$T" ] || log "App Store Connect key material NOT CHECKED: $T cannot be searched"; }
if [ -n "$asc" ]; then
  find "$T" -maxdepth 1 -name 'asc-api-key.*' -exec rm -rf {} + 2>/dev/null || true
  left=$(find "$T" -maxdepth 1 -name 'asc-api-key.*' 2>/dev/null) || left=
  log "App Store Connect key material removed: $(printf '%s\n' "$asc" | sed 's|.*/||' | tr '\n' ' ')${left:+-- STILL THERE: $(printf '%s\n' "$left" | sed 's|.*/||' | tr '\n' ' ')}"
  [ -z "$left" ] || echo "::warning title=${NAME:-mac-studio}: App Store Connect key material left::$(printf '%s\n' "$left" | sed 's|.*/||' | tr '\n' ' ')in the runner's temp could not be removed (doc/CI.md)"
fi
# Login shells (`bash -el`, the conda steps) start from macOS's path_helper,
# which puts /usr/bin first: python3 would be the Command Line Tools' 3.9,
# too old for tools/*.py. GitHub's images give a current python3 there; this
# runner gives its Python 3.12 (STUDIO_PYTHON). setup-micromamba appends its
# activation block after this line.
if [ -x "${STUDIO_PYTHON:-}" ]; then
  printf 'PATH="%s:$PATH"; export PATH\n' "$(dirname "$STUDIO_PYTHON")" > "$H/.bash_profile"
fi
log "clean slate: workspace and job HOME reset"
exit 0
