#!/bin/bash
# FASTag runner "mac-studio" (the default macOS runner): job-completed hook
# (ACTIONS_RUNNER_HOOK_JOB_COMPLETED in the runner's .env;
# deployed as <runner>/hooks/job-completed.sh, doc/CI.md).
# Runs after the job's last post step. Removes what the job left: the
# workspace (OpenMS install, build trees: several GB), the micromamba env,
# the shell init blocks, the fixed /tmp names of ci.yml and any signing
# keychain of the job (search list, default keychain); trims the
# persistent caches of the job HOME when they outgrow their budget. Never
# fails the job.
set -u
R=$(cd "$(dirname "$0")/.." && pwd -P)   # the runner root: this script is <runner>/hooks/job-completed.sh
LOG="$R/_diag/hooks.log"
mkdir -p "$R/_diag"
log() { printf '%s job-completed run=%s job=%s %s\n' "$(date -u +%FT%TZ)" "${GITHUB_RUN_ID:-?}" "${GITHUB_JOB:-?}" "$*" >> "$LOG"; }
# The workspace of okohlbacher/FASTag is always <runner>/_work/FASTag/FASTag.
# A fixed path, never GITHUB_WORKSPACE: a step can rewrite that variable
# (GITHUB_ENV) before the job-completed hook reads it.
WS="$R/_work/FASTag/FASTag"
[ -d "$WS" ] && find "$WS" -mindepth 1 -maxdepth 1 -exec rm -rf {} + 2>/dev/null
H="$R/home"
rm -rf "$H/micromamba" "$H/micromamba-bin" "$H/.bash_profile" "$H/.bashrc" "$H/.zshrc" "$H/.profile" \
       "$H/.condarc" "$H/.mambarc" 2>/dev/null
rm -rf /tmp/ci-bruker.tsv /tmp/ci-bruker.log /tmp/ci-thermo.tsv /tmp/ci-thermo.log /tmp/ci-thermo-q1.* /tmp/ci-thermo-q2.* \
       /tmp/smoke-mzpeak.tsv /tmp/portability-check.tsv /tmp/mzpeak-check.tsv /tmp/bundle-mzpeak \
       /tmp/bundle-help.txt /tmp/taxdb /tmp/smoke.tsv /tmp/smoke.species.tsv /tmp/smoke_call.tsv /tmp/smoke_call.species.tsv \
       /tmp/disk.txt /tmp/needed.txt 2>/dev/null
# Signing keychains of a job (ci.yml keeps them in RUNNER_TEMP, under this
# runner): out of the user's search list and never the default keychain,
# even when the job was cancelled before its own cleanup step. Keychains
# outside this runner (the account's own, other services') are untouched.
kc=$(security list-keychains -d user 2>/dev/null | tr -d '"' | sed 's/^ *//')
keep=$(printf '%s\n' "$kc" | grep -v "^$R/" | grep .)
if [ "$kc" != "$keep" ]; then
  # shellcheck disable=SC2046
  security list-keychains -d user -s $(printf '%s\n' "$keep") 2>/dev/null
  log "keychain search list: removed this runner's keychains"
fi
case "$(security default-keychain -d user 2>/dev/null | tr -d '" ')" in
  "$R"/*) security default-keychain -d user -s "$HOME/Library/Keychains/login.keychain-db" 2>/dev/null
          log "default keychain: back to login.keychain-db" ;;
esac
find "$R/_work/_temp" -maxdepth 1 -name '*.keychain-db' -exec security delete-keychain {} \; 2>/dev/null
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
