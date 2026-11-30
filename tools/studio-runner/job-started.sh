#!/bin/bash
# FASTag fallback runner "mac-studio": job-started hook
# (ACTIONS_RUNNER_HOOK_JOB_STARTED in the runner's .env;
# deployed as <runner>/hooks/job-started.sh, doc/CI.md).
#
# Runs before the first step of every job this runner picks up. Exit != 0
# fails the job before any repository code or action runs.
#
# 1. GATE. Only a workflow_dispatch of okohlbacher/FASTag, started (and, for a
#    re-run, re-started) by okohlbacher, on a branch, of ci.yml, test-matrix.yml
#    or gui-matrix.yml, with the input macos_runner=studio, may run here.
#    Never on main (its run's caches and artifacts are what tags and nightly
#    tests read). A pull request (fork or not), a push, a tag, a schedule or anything else
#    that names this runner's labels is refused. The workflows only ever send
#    such dispatches here; this is the runner's own check, independent of
#    whatever YAML a branch or a fork carries.
# 2. CLEAN SLATE. The job's workspace is emptied and the job HOME loses what
#    the previous job may have left (the whole micromamba root: an env linked
#    from a kept package cache once ran clang from pkgs/, where its @rpath
#    libraries are not; shell init blocks).
set -u
R=$(cd "$(dirname "$0")/.." && pwd -P)   # the runner root: this script is <runner>/hooks/job-started.sh
LOG="$R/_diag/hooks.log"
mkdir -p "$R/_diag"
log() { printf '%s job-started run=%s job=%s %s\n' "$(date -u +%FT%TZ)" "${GITHUB_RUN_ID:-?}" "${GITHUB_JOB:-?}" "$*" >> "$LOG"; echo "mac-studio: $*"; }
deny() {
  log "DENIED: $*"
  echo "::error title=mac-studio refused this job::$* -- this self-hosted runner only takes workflow_dispatch runs of okohlbacher/FASTag by its owner with macos_runner=studio (doc/CI.md)."
  exit 1
}

EV=${GITHUB_EVENT_NAME:-}
REPO=${GITHUB_REPOSITORY:-}
ACTOR=${GITHUB_ACTOR:-}
TRIG=${GITHUB_TRIGGERING_ACTOR:-}
WF=${GITHUB_WORKFLOW_REF:-}
P=${GITHUB_EVENT_PATH:-}

[ "$REPO" = okohlbacher/FASTag ] || deny "repository '$REPO'"
[ "$EV" = workflow_dispatch ] || deny "event '$EV'"
[ "$ACTOR" = okohlbacher ] || deny "actor '$ACTOR'"
[ "$TRIG" = okohlbacher ] || deny "triggering actor '$TRIG'"
case "$WF" in
  # Never the default branch: a run on main writes artifacts and caches in
  # main's scope, which nightly tests and tag builds read.
  *@refs/heads/main) deny "workflow '$WF': not on main (dispatch on a branch at main's head)" ;;
  okohlbacher/FASTag/.github/workflows/ci.yml@refs/heads/*) ;;
  okohlbacher/FASTag/.github/workflows/test-matrix.yml@refs/heads/*) ;;
  okohlbacher/FASTag/.github/workflows/gui-matrix.yml@refs/heads/*) ;;
  *) deny "workflow '$WF' (ci.yml, test-matrix.yml or gui-matrix.yml on a branch)" ;;
esac
[ -n "$P" ] && [ -r "$P" ] || deny "no event payload"
# /usr/bin/jq ships with macOS 15 and later; without it every job is denied.
IN=$(/usr/bin/jq -r '.inputs.macos_runner // ""' "$P" 2>/dev/null) || IN=
SENDER=$(/usr/bin/jq -r '.sender.login // ""' "$P" 2>/dev/null) || SENDER=
PREPO=$(/usr/bin/jq -r '.repository.full_name // ""' "$P" 2>/dev/null) || PREPO=
[ "$IN" = studio ] || deny "input macos_runner is '$IN', not studio"
[ "$SENDER" = okohlbacher ] || deny "event sender '$SENDER'"
[ "$PREPO" = okohlbacher/FASTag ] || deny "event repository '$PREPO'"
log "accepted: $WF (actor $ACTOR, attempt ${GITHUB_RUN_ATTEMPT:-?})"

# --- clean slate ---------------------------------------------------------
# The workspace of okohlbacher/FASTag is always <runner>/_work/FASTag/FASTag.
# A fixed path, never GITHUB_WORKSPACE: a step can rewrite that variable
# (GITHUB_ENV) before the job-completed hook reads it.
WS="$R/_work/FASTag/FASTag"
[ -d "$WS" ] && find "$WS" -mindepth 1 -maxdepth 1 -exec rm -rf {} + 2>/dev/null
H="$R/home"
rm -rf "$H/micromamba" "$H/micromamba-bin" "$H/.bash_profile" "$H/.bashrc" "$H/.zshrc" "$H/.profile" \
       "$H/.condarc" "$H/.mambarc" 2>/dev/null
# The ci.yml steps write a few fixed names under /tmp; never the files of
# another runner's job (only these exact FASTag names).
rm -rf /tmp/ci-bruker.tsv /tmp/ci-bruker.log /tmp/ci-thermo.tsv /tmp/ci-thermo.log /tmp/ci-thermo-q1.* /tmp/ci-thermo-q2.* \
       /tmp/smoke-mzpeak.tsv /tmp/portability-check.tsv /tmp/mzpeak-check.tsv /tmp/bundle-mzpeak 2>/dev/null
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
