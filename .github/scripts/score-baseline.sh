#!/usr/bin/env bash
# score-baseline.sh <pin file> <this job's OpenMS identity> <dir>
#
# The pinned baseline of ctest's score_identity_test (#156, doc/CI.md "Score
# baseline"): downloads the release tarball the pin file names, checks its
# sha256, unpacks it into <dir> and checks its --version. Writes to
# GITHUB_ENV:
#   FASTAG_SCORE_BASELINE_BIN  the baseline's FASTag
#   FASTAG_SCORE_SCOPE         all (this job's OpenMS identity is the
#                              baseline's) or scoring (it differs: only
#                              FASTag's own scoring outputs are compared)
#   FASTAG_SCORE_REQUIRED=1    the Test step requires score_identity_test to pass
# and to GITHUB_OUTPUT required=true|false. A pin with suspended=<reason>
# writes required=false and nothing else (a ::warning:: names the reason).
#
# The scope guard: scope scoring is a ::warning on a pull_request run (the
# author sees it on the pull request) and an ::error (exit 1) on any other run
# (GITHUB_EVENT_NAME push, workflow_dispatch, unset, ...: main, tags, release
# candidates), unless the pin says scope_drop=<reason>: then a ::warning names
# the reason. A scope_drop the job does not need (scope all) would let a later
# drop pass unnoticed: a ::warning on a pull request, an ::error elsewhere.
# A failed guard fails the step before the download, so the Test step (all of
# linux-x64's ctest) does not run until the drop is fixed or acknowledged.
#
# Exit 1 on a malformed pin (scope_drop without a reason too), an unacknowledged
# or stale scope drop outside a pull request, a failed download or a wrong digest.
# FASTAG_SCORE_BASELINE_URL overrides the download location (tests: a file://
# or local directory URL prefix; default the GitHub release of the pin).
set -euo pipefail
PIN=${1:?pin file}; IDENT=${2-}; DIR=${3:?dir}
REPO=${GITHUB_REPOSITORY:-okohlbacher/FASTag}
EVENT=${GITHUB_EVENT_NAME:-}
val() { sed -n "s/^$1=//p" "$PIN" | tail -1; }
out() { echo "$1" >> "${GITHUB_OUTPUT:-/dev/null}"; }
# A workflow command decodes %XX in its message: escape it there only (the summary and the log keep a literal %).
cmd() { printf '::%s::%s\n' "$1" "${2//%/%25}"; }
summary() { echo "- score_identity_test baseline: $1" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"; }
[ -s "$PIN" ] || { echo "::error::score baseline: no pin file $PIN"; exit 1; }
susp=$(val suspended)
if [ -n "$susp" ]; then
  echo "::warning title=score_identity_test suspended::$PIN: $susp"
  out required=false
  exit 0
fi
ver=$(val version) asset=$(val asset) sha=$(val sha256) pid=$(val openms_identity)
[[ "$ver" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "::error::score baseline: odd version '$ver' in $PIN"; exit 1; }
[[ "$asset" =~ ^[A-Za-z0-9._-]+\.tar\.gz$ ]] || { echo "::error::score baseline: odd asset '$asset' in $PIN"; exit 1; }
[[ "$sha" =~ ^[0-9a-f]{64}$ ]] || { echo "::error::score baseline: odd sha256 '$sha' in $PIN"; exit 1; }
[[ "$pid" =~ ^[0-9a-f]{64}$ ]] || { echo "::error::score baseline: odd openms_identity '$pid' in $PIN"; exit 1; }
drop=$(val scope_drop | tr -d '\r')
if grep -q '^scope_drop=' "$PIN" && ! [[ "$drop" =~ [^[:space:]] ]]; then
  echo "::error::score baseline: scope_drop without a reason in $PIN (scope_drop=<why the scope may drop, and the pull request>)"; exit 1
fi
case "$EVENT" in pull_request|pull_request_target) pr=true ;; *) pr=false ;; esac
where="this ${EVENT:-unknown} run"
fix="Either restore the identity (pin the moved conda package back: the compilers entry in ci.yml or .github/env/openms.yml), or acknowledge the drop with scope_drop=<reason> in $PIN. To move to this identity, scope_drop comes first: no release candidate passes without it; once a release is built with this identity, one pull request moves version, asset, sha256 and openms_identity in $PIN to it and removes scope_drop. doc/CI.md \"Score baseline\""
if [ -n "$IDENT" ] && [ "$IDENT" = "$pid" ]; then
  scope=all
  note="this job's OpenMS identity is the baseline's: every output is compared"
  if [ -n "$drop" ]; then
    stale="$PIN says scope_drop=$drop, but $note. Remove scope_drop: left in, it lets a later drop to scope scoring pass unnoticed"
    if $pr; then
      cmd "warning title=score_identity_test scope_drop not needed" "$stale"
    else
      cmd "error title=score_identity_test scope_drop not needed" "$stale"
      summary "scope **all**, but the pin still says scope_drop (failed): $stale"
      exit 1
    fi
  fi
else
  scope=scoring
  note="this job's OpenMS identity (${IDENT:-unknown}) is not the baseline's ($pid): only FASTag's own scoring outputs are compared"
  if [ -n "$drop" ]; then
    cmd "warning title=score_identity_test scope scoring (acknowledged)" "$note. $PIN acknowledges it: scope_drop=$drop"
    note="$note (scope_drop: $drop)"
  elif $pr; then
    cmd "warning title=score_identity_test scope scoring" "$note. On main, a tag or a release candidate this fails. $fix"
  else
    cmd "error title=score_identity_test scope scoring" "$note, and $PIN does not acknowledge it (scope_drop) on $where. linux-x64's ctest does not run until this is fixed or acknowledged. $fix"
    summary "scope **scoring**, not acknowledged (failed): $note. $fix"
    exit 1
  fi
fi
base=${FASTAG_SCORE_BASELINE_URL:-https://github.com/$REPO/releases/download/v$ver}
mkdir -p "$DIR"
tb="$DIR/$asset"
ok=false
for attempt in 1 2 3; do
  if curl -fsSL --retry 3 --retry-delay 10 -o "$tb.part" "$base/$asset"; then ok=true; break; fi
  echo "download failed (attempt $attempt)"; sleep "${SCORE_BASELINE_RETRY_S:-15}"
done
$ok || { echo "::error::score baseline: cannot download $base/$asset"; exit 1; }
got=$( (sha256sum "$tb.part" 2>/dev/null || shasum -a 256 "$tb.part") | cut -d' ' -f1)
if [ "$got" != "$sha" ]; then
  echo "::error::score baseline: $asset has sha256 $got, the pin says $sha"; rm -f "$tb.part"; exit 1
fi
mv "$tb.part" "$tb"
# A FASTag/ left by an earlier run in DIR must not stand in for this archive's.
rm -rf "$DIR/FASTag"
tar -xzf "$tb" -C "$DIR"
rm -f "$tb"
bin="$DIR/FASTag/FASTag"
[ -x "$bin" ] || { echo "::error::score baseline: $asset has no FASTag/FASTag"; exit 1; }
vo=$("$bin" --version 2>&1) || { echo "::error::score baseline: $bin --version failed"; exit 1; }
v=$(printf '%s\n' "$vo" | tr -d '\r' | head -1)
case "$v" in "FASTag $ver "*|"FASTag $ver") ;; *) echo "::error::score baseline: $bin --version says '$v', not FASTag $ver"; exit 1 ;; esac
{
  echo "FASTAG_SCORE_BASELINE_BIN=$bin"
  echo "FASTAG_SCORE_SCOPE=$scope"
  echo "FASTAG_SCORE_REQUIRED=1"
} >> "${GITHUB_ENV:-/dev/null}"
out required=true
echo "score baseline: FASTag $ver ($asset, sha256 $sha) in $DIR; scope $scope: $note"
summary "FASTag $ver (\`$sha\`), scope **$scope**: $note"
