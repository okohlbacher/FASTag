#!/bin/bash
# FASTag's runners on the Studio: job-completed hook of both, "mac-studio"
# and "mac-studio-test" (ACTIONS_RUNNER_HOOK_JOB_COMPLETED in each runner's
# .env; deployed as <runner>/hooks/job-completed.sh, doc/CI.md).
# Runs after the job's last post step. Removes what the job left: disk
# images mounted under the runner's work folder, the workspace (OpenMS
# install, build trees: several GB), the micromamba env,
# the shell init blocks, the fixed /tmp names of ci.yml (mac-studio only),
# App Store Connect key material and any signing keychain of the job
# (search list, default keychain); trims the
# persistent caches of the job HOME when they outgrow their budget. Never
# fails the job.
set -u
R=$(cd "$(dirname "$0")/.." && pwd -P)   # the runner root: this script is <runner>/hooks/job-completed.sh
LOG="$R/_diag/hooks.log"
mkdir -p "$R/_diag"
# This runner's registered name: .runner, the JSON config.sh wrote (with a
# byte-order mark, which /usr/bin/jq 1.7 reads). Unreadable: no name, every job refused.
NAME=$(/usr/bin/jq -r '.agentName // ""' "$R/.runner" 2>/dev/null) || NAME=
log() { printf '%s job-completed run=%s job=%s %s\n' "$(date -u +%FT%TZ)" "${GITHUB_RUN_ID:-?}" "${GITHUB_JOB:-?}" "$*" >> "$LOG"; }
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
# The fixed /tmp names of ci.yml's build steps: only on mac-studio, which
# runs them (the test runner would pull them away from a build beside it).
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
# App Store Connect API key material (ci.yml's import step,
# RUNNER_TEMP/asc-api-key.<random>/): normally gone with the job's always()
# cleanup; this covers a job whose steps were cut short. The fixed path,
# never RUNNER_TEMP. Names only, never contents.
T="$R/_work/_temp"
# A temp folder that exists but cannot be searched is logged, never read as "none".
asc=$(find "$T" -maxdepth 1 -name 'asc-api-key.*' 2>/dev/null) || { asc=; [ ! -d "$T" ] || log "App Store Connect key material NOT CHECKED: $T cannot be searched"; }
if [ -n "$asc" ]; then
  find "$T" -maxdepth 1 -name 'asc-api-key.*' -exec rm -rf {} + 2>/dev/null || true
  left=$(find "$T" -maxdepth 1 -name 'asc-api-key.*' 2>/dev/null) || left=
  log "App Store Connect key material removed: $(printf '%s\n' "$asc" | sed 's|.*/||' | tr '\n' ' ')${left:+-- STILL THERE: $(printf '%s\n' "$left" | sed 's|.*/||' | tr '\n' ' ')}"
fi
# The seeded tool-cache Python (setup-python's macOS package needs sudo, so
# the runner carries a python-build-standalone 3.12 in _work/_tool): back to
# its pristine copy, so what one job pip-installed never reaches the next.
for p in "$R"/pristine/python-*-arm64; do
  [ -d "$p" ] || continue
  v=$(basename "$p" | sed -E 's/^python-(.*)-arm64$/\1/')
  /usr/bin/rsync -a --delete "$p/" "$R/_work/_tool/Python/$v/arm64/" 2>/dev/null
done
# Caches that only save downloads: emptied when the job HOME passes 25 GB.
# Toolchains (.rustup, .cargo/bin, Playwright's browsers) are kept.
kb=$(du -sk "$H" 2>/dev/null | cut -f1)
if [ "${kb:-0}" -gt 26214400 ]; then
  rm -rf "$H/.npm/_cacache" "$H/Library/Caches/pip" "$H/.cache/pip" "$H/.cargo/registry/cache" "$H/.cargo/git/db" 2>/dev/null
  trimmed=" (caches trimmed)"
fi
printf '%s job-completed run=%s job=%s home=%sMB%s free=%s\n' "$(date -u +%FT%TZ)" "${GITHUB_RUN_ID:-?}" "${GITHUB_JOB:-?}" \
  "$(( ${kb:-0} / 1024 ))" "${trimmed:-}" "$(df -h / | awk 'NR==2{print $4}')" >> "$LOG"
exit 0
