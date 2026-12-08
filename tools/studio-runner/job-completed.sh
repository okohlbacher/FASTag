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
# persistent caches of the job HOME when they outgrow their budget. Before
# the workspace goes, processes the job left running from it are stopped.
# Never fails the job.
set -u
# Best effort throughout: the runner runs hooks with bash -e -o pipefail, and
# a failed clean-up command must not fail the job.
set +e +o pipefail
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
# Processes the job left running from the workspace (owner decision
# 2026-12-08): a cancelled step's child outlives the step's shell (ci.yml
# 47905755644: the bundle's FASTag, started with cwd /tmp, was still in dyld
# when the workspace went, and macOS wrote a crash report). Stopped before
# the workspace is removed: every process of this account whose executable
# or working directory is inside $WS (physical paths, at a directory
# boundary), except this hook, its ancestors (Runner.Worker, the listener)
# and its own children. SIGTERM, up to 5 s, then SIGKILL to those that a
# fresh scan still finds there; each one checked again right before its
# signal. Executable and working directory from the kernel (libproc on
# macOS, /proc on Linux), never from argv. A failed process listing stops
# nothing. Logged by name and pid only, never arguments or paths. Processes
# outside $WS (Hermes, Ollama, Orca, the other runner) are never signalled.
PY=''
for p in "$R"/pristine/python-*-arm64/bin/python3 /usr/bin/python3; do [ -x "$p" ] && { PY=$p; break; }; done
[ -n "$PY" ] || PY=$(command -v python3 2>/dev/null)
if [ -d "$WS" ] && [ -n "$PY" ]; then
  left=$("$PY" -I - "$WS" "$$" 2>&1 <<'STOP'
import os, signal, subprocess, sys, time
ws, hook = os.path.realpath(sys.argv[1]), int(sys.argv[2])
me, uid = os.getpid(), os.getuid()
if sys.platform == "darwin":
    import ctypes
    lib = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)
    def exe(pid):
        b = ctypes.create_string_buffer(4096)
        n = lib.proc_pidpath(pid, b, 4096)
        return b.value.decode(errors="replace") if n > 0 else None
    def cwd(pid):
        # struct proc_vnodepathinfo: pvi_cdir = {struct vnode_info (152 bytes), char vip_path[1024]}, pvi_rdir alike.
        b = ctypes.create_string_buffer(2352)
        n = lib.proc_pidinfo(pid, 9, ctypes.c_uint64(0), b, 2352)  # PROC_PIDVNODEPATHINFO
        return b.raw[152:1176].split(b"\0", 1)[0].decode(errors="replace") if n == 2352 else None
else:
    def exe(pid):
        try: return os.readlink(f"/proc/{pid}/exe")
        except OSError: return None
    def cwd(pid):
        try: return os.readlink(f"/proc/{pid}/cwd")
        except OSError: return None
def inside(path):
    if not path: return False
    try: path = os.path.realpath(path)
    except (OSError, ValueError): return False
    return path == ws or path.startswith(ws + "/")
def table():
    out = subprocess.run(["ps", "-axo", "pid=,ppid=,uid="], capture_output=True, text=True, check=True).stdout
    t = {}
    for line in out.splitlines():
        pid, ppid, u = (int(x) for x in line.split())
        t[pid] = (ppid, u)
    if me not in t or hook not in t:
        raise RuntimeError("the process list misses this hook")
    return t
def chain(t, pid):
    seen = []
    while pid in t and pid not in seen and pid > 1:
        seen.append(pid); pid = t[pid][0]
    return seen
def scan():
    t = table()
    spare = set(chain(t, me))          # this helper, the hook and their ancestors
    if hook not in spare:
        raise RuntimeError("the hook is not an ancestor of its helper")
    found = []
    for pid, (_, u) in t.items():
        if u != uid or pid in spare or hook in chain(t, pid):   # another account, an ancestor, the hook's own children
            continue
        if inside(exe(pid)) or inside(cwd(pid)):
            found.append(pid)
    return found
def name(pid):
    e = exe(pid)
    return os.path.basename(e) if e else "?"
def alive(pid):
    try: os.kill(pid, 0)
    except ProcessLookupError: return False
    except PermissionError: return True
    # A zombie (exited, not yet reaped by its parent) counts as gone.
    r = subprocess.run(["ps", "-o", "stat=", "-p", str(pid)], capture_output=True, text=True)
    return r.returncode == 0 and not r.stdout.strip().startswith("Z")
def signal_all(pids, sig):
    # Each one checked again right before its signal, on a fresh process
    # list: still this account's, not this hook's ancestor or child, still inside.
    t = table()
    spare = set(chain(t, me))
    done = []
    for pid in pids:
        if pid not in t or t[pid][1] != uid or pid in spare or hook in chain(t, pid):
            continue
        if inside(exe(pid)) or inside(cwd(pid)):
            try: os.kill(pid, sig); done.append(pid)
            except (ProcessLookupError, PermissionError): pass
    return done
try:
    found = scan()
    if not found:
        sys.exit(0)
    names = {pid: name(pid) for pid in found}
    termed = signal_all(found, signal.SIGTERM)
except Exception as e:
    print(f"leftover processes NOT CHECKED: {type(e).__name__}: {e}"); sys.exit(0)
end = time.time() + 5
while time.time() < end and any(alive(p) for p in termed):
    time.sleep(0.2)
killed = []
try:
    # One that appeared meanwhile (a child of a leftover) gets its SIGTERM
    # and 2 s first, as the others did.
    fresh = [p for p in scan() if p not in termed]
    if fresh:
        for pid in fresh: names.setdefault(pid, name(pid))
        termed += signal_all(fresh, signal.SIGTERM)
        end = time.time() + 2
        while time.time() < end and any(alive(p) for p in fresh):
            time.sleep(0.2)
    again = scan()
    for pid in again: names.setdefault(pid, name(pid))
    killed = signal_all(again, signal.SIGKILL) if again else []
except Exception as e:
    print(f"leftover processes: a later scan failed ({type(e).__name__}: {e}), no SIGKILL")
end = time.time() + 2
while time.time() < end and any(alive(p) for p in killed):
    time.sleep(0.2)
left = [p for p in set(termed) | set(killed) if alive(p)]
fmt = lambda ps: " ".join(f"{names.get(p, '?')}[{p}]" for p in sorted(ps))
print(f"leftover processes stopped: {fmt(set(termed) - set(killed))}" + (f"; killed: {fmt(killed)}" if killed else "")
      + (f" -- STILL RUNNING: {fmt(left)}" if left else ""))
STOP
)
  [ -z "$left" ] || log "$(printf '%s' "$left" | tr '\n' ' ' | cut -c1-2000)"
elif [ -d "$WS" ]; then
  log "leftover processes NOT CHECKED: no python3"
fi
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
