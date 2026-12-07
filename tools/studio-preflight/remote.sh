#!/bin/bash
# The Studio half of tools/studio-preflight.sh (doc/CI.md, "The Studio
# preflight"): runs on the Studio in RUN (ws/ holds the tree, plan.json the
# steps). Collects what a job of the runner would see (its PATH, .env,
# STUDIO_PYTHON), checks the runner's own set-up, then starts driver.py.
# Touches nothing of the runner: its folder is only read (the pristine
# Python and node are copied or put on PATH read-only).
set -uo pipefail
RUN=$1
R=${STUDIO_RUNNER_DIR:-$HOME/gh-runners/FASTag.noindex}
# The second runner, for test-macos only (doc/CI.md, "Two runners").
RT=${STUDIO_TEST_RUNNER_DIR:-$HOME/gh-runners/FASTag-test.noindex}
PF=$(dirname "$(dirname "$RUN")")
cd "$RUN" || exit 1
mkdir -p tool logs
# One preflight at a time on this Studio (they share cache/).
if ! mkdir "$PF/lock" 2>/dev/null; then
  echo "another preflight holds $PF/lock ($(cat "$PF/lock/run" 2>/dev/null)); not started" | tee driver.log
  echo "FAIL" > result; echo "finished $(date -u +%FT%TZ) rc=2" > finished; exit 2
fi
echo "$RUN" > "$PF/lock/run"
trap 'rm -rf "$PF/lock"' EXIT
abort() { echo "$1" | tee -a driver.log; echo "FAIL" > result; echo "finished $(date -u +%FT%TZ) rc=2" > finished; exit 2; }
checks=()
check() { checks+=("$1"$'\t'"$2"$'\t'"$3"); }   # name, PASS|WARN|FAIL, note

# --- the PATH of the runner's jobs -----------------------------------------
# The running listener's, which its jobs inherit; .path only takes effect at
# its next start, so a drifted .path is a failure waiting for a restart.
lpid=$(pgrep -f "$R/bin/Runner.Listener" | head -1)
lpath=""
[ -n "$lpid" ] && lpath=$(ps -E -ww -o command= -p "$lpid" | tr ' ' '\n' | sed -n 's/^PATH=//p' | head -1)
fpath=$(cat "$R/.path" 2>/dev/null)
want="$R/shims:$R/home/.cargo/bin:$HOME/gh-runners/bin:/usr/bin:/bin:/usr/sbin:/sbin"
if [ -z "$lpath" ]; then
  check "runner listener running" FAIL "no Runner.Listener under $R: jobs wait in the queue"
  jpath=$fpath
else
  check "runner listener running" PASS "pid $lpid"
  jpath=$lpath
fi
if [ "$fpath" = "$want" ] && [ "${lpath:-$want}" = "$want" ]; then
  check "runner PATH (.path and the listener) as documented" PASS ""
else
  check "runner PATH (.path and the listener) as documented" FAIL \
    "documented '$want'; .path '$fpath'; listener '${lpath:-none}'. At the next start the jobs get .path"
fi
JP() { PATH="$jpath" command -v "$1" 2>/dev/null; }
for t in zstd zstdmt unzstd dylibbundler brew; do
  p=$(JP "$t")
  case "$t:$p" in
    *:) check "job PATH has $t" FAIL "not found (actions/cache: zstd, zstdmt to save, unzstd to restore)" ;;
    brew:*) [ "$p" = "$R/shims/brew" ] && check "job PATH has brew (the shim)" PASS "$p" \
              || check "job PATH has brew (the shim)" FAIL "$p is not the refusing shim" ;;
    *) check "job PATH has $t" PASS "$p" ;;
  esac
done
for t in cargo rustc; do
  p=$(PATH="$jpath" RUSTUP_HOME="$R/home/.rustup" command -v $t)
  if [ -n "$p" ] && PATH="$jpath" RUSTUP_HOME="$R/home/.rustup" $t --version > /dev/null 2>&1; then check "job PATH has $t" PASS "$p"
  else check "job PATH has $t" FAIL "the desktop app cannot build (${p:-not found})"; fi
done
[ -x /usr/bin/jq ] && check "/usr/bin/jq (the job-started hook)" PASS "" || check "/usr/bin/jq (the job-started hook)" FAIL "every job is denied"

# --- hooks and .env ------------------------------------------------------------
for h in job-started job-completed; do
  if cmp -s "$R/hooks/$h.sh" "ws/tools/studio-runner/$h.sh"; then check "hook $h.sh deployed = tree" PASS ""
  else check "hook $h.sh deployed = tree" FAIL "differs from tools/studio-runner/$h.sh: CI runs the deployed one (deploy it while idle, then preflight again)"; fi
done
envf="$R/.env"
grep -qx "HOME=$R/home" "$envf" && check ".env HOME is the runner's" PASS "" || check ".env HOME is the runner's" FAIL "keychain search list would be the account's"
SP=$(sed -n 's/^STUDIO_PYTHON=//p' "$envf")
if [ -x "$SP" ] && "$SP" -c 'import sys; assert sys.version_info[:2] == (3, 12)' 2>/dev/null; then check "STUDIO_PYTHON 3.12" PASS "$SP"
else check "STUDIO_PYTHON 3.12" FAIL "${SP:-unset}"; fi
pt=$(plutil -extract ProcessType raw ~/Library/LaunchAgents/actions.runner.okohlbacher-FASTag.mac-studio.plist 2>/dev/null)
case "$pt" in
  Background) check "runner LaunchAgent ProcessType" FAIL "Background: jobs get the 8 efficiency cores only (doc/CI.md)" ;;
  "") check "runner LaunchAgent ProcessType" WARN "no LaunchAgent plist found" ;;
  *) check "runner LaunchAgent ProcessType" PASS "$pt" ;;
esac

# --- the test runner (mac-studio-test): set up like the first, its own folder ---
# test-macos waits in the queue while it is missing or stopped.
if [ ! -d "$RT" ]; then
  check "test runner mac-studio-test" FAIL "no $RT: ci.yml's test-macos waits for a runner with label studio-test (doc/CI.md)"
else
  tpid=$(pgrep -f "$RT/bin/Runner.Listener" | head -1)
  tlp=""
  [ -n "$tpid" ] && tlp=$(ps -E -ww -o command= -p "$tpid" | tr ' ' '\n' | sed -n 's/^PATH=//p' | head -1)
  [ -n "$tpid" ] && check "test runner: listener running" PASS "pid $tpid" \
    || check "test runner: listener running" FAIL "no Runner.Listener under $RT: test-macos waits in the queue"
  tname=$(sed -n 's/^.*"agentName": *"\([^"]*\)".*$/\1/p' "$RT/.runner" 2>/dev/null | head -1)
  [ "$tname" = mac-studio-test ] && check "test runner: registered as mac-studio-test" PASS "" \
    || check "test runner: registered as mac-studio-test" FAIL "'${tname:-none}': its hooks refuse every job"
  tpf=$(cat "$RT/.path" 2>/dev/null)
  twant="$RT/shims:$RT/home/.cargo/bin:$HOME/gh-runners/bin:/usr/bin:/bin:/usr/sbin:/sbin"
  if [ "$tpf" = "$twant" ] && [ "${tlp:-$twant}" = "$twant" ]; then check "test runner: PATH (.path and the listener) as documented" PASS ""
  else check "test runner: PATH (.path and the listener) as documented" FAIL "documented '$twant'; .path '$tpf'; listener '${tlp:-none}'"; fi
  for t in zstd zstdmt unzstd brew; do
    p=$(PATH="${tlp:-$tpf}" command -v "$t" 2>/dev/null)
    case "$t:$p" in
      *:) check "test runner: job PATH has $t" FAIL "not found" ;;
      brew:*) [ "$p" = "$RT/shims/brew" ] && check "test runner: job PATH has brew (the shim)" PASS "$p" \
                || check "test runner: job PATH has brew (the shim)" FAIL "$p is not the refusing shim" ;;
      *) check "test runner: job PATH has $t" PASS "$p" ;;
    esac
  done
  for h in job-started job-completed; do
    if cmp -s "$RT/hooks/$h.sh" "ws/tools/studio-runner/$h.sh"; then check "test runner: hook $h.sh deployed = tree" PASS ""
    else check "test runner: hook $h.sh deployed = tree" FAIL "differs from tools/studio-runner/$h.sh (deploy it while idle)"; fi
  done
  grep -qx "HOME=$RT/home" "$RT/.env" 2>/dev/null && check "test runner: .env HOME is its own" PASS "" \
    || check "test runner: .env HOME is its own" FAIL "a job's keychain search list would be the account's or the first runner's"
  grep -qx "ACTIONS_RUNNER_HOOK_JOB_STARTED=$RT/hooks/job-started.sh" "$RT/.env" 2>/dev/null \
    && grep -qx "ACTIONS_RUNNER_HOOK_JOB_COMPLETED=$RT/hooks/job-completed.sh" "$RT/.env" 2>/dev/null \
    && check "test runner: .env runs its own hooks" PASS "" || check "test runner: .env runs its own hooks" FAIL "no gate on the test runner"
  TSP=$(sed -n 's/^STUDIO_PYTHON=//p' "$RT/.env" 2>/dev/null)
  case "$TSP" in "$RT"/*) ;; *) TSP="" ;; esac
  if [ -x "$TSP" ] && "$TSP" -c 'import sys; assert sys.version_info[:2] == (3, 12)' 2>/dev/null; then check "test runner: STUDIO_PYTHON 3.12 (its own)" PASS "$TSP"
  else check "test runner: STUDIO_PYTHON 3.12 (its own)" FAIL "${TSP:-unset or not under $RT}"; fi
  tpt=$(plutil -extract ProcessType raw ~/Library/LaunchAgents/actions.runner.okohlbacher-FASTag.mac-studio-test.plist 2>/dev/null)
  case "$tpt" in
    Standard) check "test runner: LaunchAgent ProcessType" PASS "$tpt" ;;
    *) check "test runner: LaunchAgent ProcessType" FAIL "'${tpt:-no plist}' (Standard, from tools/studio-runner/actions.runner.plist.template)" ;;
  esac
fi

# --- signing: the account-wide parts no secret can test --------------------------
# codesign takes Apple's Developer ID G2 intermediate only from the
# account's keychains (doc/CI.md, point 2). Read only.
if security find-certificate -a -c "Developer ID Certification Authority" -Z "$HOME/Library/Keychains/login.keychain-db" 2>/dev/null \
     | grep -q "5B45F61068B29FCC8FFFF1A7E99B78DA9E9C4635"; then
  check "Developer ID G2 intermediate in the account's login keychain" PASS "SHA-1 5B45F610..."
else
  check "Developer ID G2 intermediate in the account's login keychain" FAIL "every Developer ID signing fails (MissingIntermediate)"
fi
if out=$(security verify-cert -c ws/.github/certs/DeveloperIDG2CA.cer -p basic 2>&1); then
  check "Developer ID G2 chains to Apple's root" PASS ""
else
  check "Developer ID G2 chains to Apple's root" FAIL "$(echo "$out" | tail -1)"
fi
df_g=$(df -g / | awk 'NR==2{print $4}')
[ "${df_g:-0}" -ge 40 ] && check "free disk" PASS "${df_g} GB" || check "free disk" FAIL "${df_g} GB (< 40)"

# --- the job's STUDIO_PYTHON: a copy of the runner's pristine one --------------------
pp=$(ls -d "$R"/pristine/python-*-arm64 2>/dev/null | head -1)
v=$(basename "${pp:-x}" | sed -E 's/^python-(.*)-arm64$/\1/')
# Never the runner's own: the steps pip-install into it.
[ -n "$pp" ] || abort "no pristine Python under $R/pristine: not started (the steps would pip-install into the runner's STUDIO_PYTHON)"
/usr/bin/rsync -a "$pp/" "tool/Python/$v/arm64/"
spy="$RUN/tool/Python/$v/arm64/bin/python"

/usr/bin/python3 - "$RUN" "$R" "$PF/cache" "$jpath" "$spy" "${checks[@]}" <<'PY'
import json, sys
run, r, cache, jpath, spy = sys.argv[1:6]
checks = [c.split("\t", 2) for c in sys.argv[6:]]
plan = json.load(open(run + "/plan.json"))
env = {}
for line in open(r + "/.env"):
    if "=" in line:
        k, v = line.rstrip("\n").split("=", 1)
        env[k] = v
plan.update({"runner_dir": r, "cache_dir": cache, "job_path": jpath, "studio_python": spy,
             "runner_env": env, "config_checks": checks})
json.dump(plan, open(run + "/plan.json", "w"), indent=1)
PY
# The last look before starting: a job the runner took since the laptop's
# busy check (GitHub's runners API) stops the preflight here.
pgrep -f "$R/bin/Runner.Worker" > /dev/null && abort "a FASTag CI job started on the Studio meanwhile: not started"
pgrep -f "$RT/bin/Runner.Worker" > /dev/null && abort "a FASTag CI job started on the Studio's test runner meanwhile: not started"
echo "started $(date -u +%FT%TZ)" > started
hooks_before=$(wc -l < "$R/_diag/hooks.log" 2>/dev/null || echo 0)
thooks_before=$(wc -l < "$RT/_diag/hooks.log" 2>/dev/null || echo 0)
# Nice 10 like the runner, but not ProcessType Background: all cores.
nice -n 10 /usr/bin/python3 "$RUN/driver.py" "$RUN/plan.json" > driver.log 2>&1
rc=$?
new=$(tail -n +"$((hooks_before + 1))" "$R/_diag/hooks.log" 2>/dev/null | grep -c 'job-started' || true)
tnew=$(tail -n +"$((thooks_before + 1))" "$RT/_diag/hooks.log" 2>/dev/null | grep -c 'job-started' || true)
new=$(( ${new:-0} + ${tnew:-0} ))
[ "${new:-0}" -eq 0 ] || echo "NOTE: $new FASTag CI job(s) started on the Studio during this preflight (timings shared the machine)" >> driver.log
echo "finished $(date -u +%FT%TZ) rc=$rc" > finished
