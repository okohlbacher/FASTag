#!/usr/bin/env bash
# The Studio runners' hooks (tools/studio-runner/job-started.sh and
# job-completed.sh) run, not read: in a scratch runner folder with a stub
# `security`, for each of the two runners (doc/CI.md, "Two runners"):
#   - App Store Connect key material (asc-api-key.* in the runner's temp)
#     is removed at job start and job end, logged by name, other files kept;
#   - mac-studio-test admits only ci.yml's test-macos and
#     promoted-smoke-macos, mac-studio any admitted job, an unknown runner
#     nothing;
#   - a disk image left mounted under the runner's work folder is detached
#     at job start and job end (macOS only: hdiutil);
#   - only mac-studio removes the fixed /tmp names of ci.yml's build steps;
#   - job-completed stops the processes the job left running from the
#     workspace (executable or working directory inside it; one ignoring
#     SIGTERM is killed), logged by name and pid only, while a process
#     outside it, one in another runner's workspace and the hook's own
#     ancestors (whose working directory is the workspace) are left alone,
#     and a failing process listing signals nothing.
# The hooks kill their Runner.Worker ancestor on a refusal; the copies here
# match a name no process has, so that a refusal never kills the CI job
# running this test (checked: exactly one line changed).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
[ -x /usr/bin/jq ] || { echo "studio_hooks_test: no /usr/bin/jq (the hook's gate needs it)"; exit 1; }
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; [ -z "${2:-}" ] || sed 's/^/     /' "$2"; }

mkdir -p "$W/bin"
cat > "$W/bin/security" <<'EOF'
#!/bin/sh
# stub: an empty runner search list and no default keychain
exit 0
EOF
chmod +x "$W/bin/security"

# runner NAME: a scratch runner folder with .runner (byte-order mark as config.sh writes it) and the hooks.
runner() {
  local d="$W/$1"
  rm -rf "$d"; mkdir -p "$d/hooks" "$d/_work/_temp" "$d/_work/FASTag/FASTag" "$d/home"
  printf '\357\273\277{\n  "agentId": 1,\n  "agentName": "%s",\n  "poolName": "Default"\n}\n' "$1" > "$d/.runner"
  for h in job-started job-completed; do
    sed 's/\*Runner\.Worker)/*Runner.Worker.never-in-tests)/' "$ROOT/tools/studio-runner/$h.sh" > "$d/hooks/$h.sh"
  done
  n=$(diff "$ROOT/tools/studio-runner/job-started.sh" "$d/hooks/job-started.sh" | grep -c '^>')
  [ "$n" = 1 ] || { echo "studio_hooks_test: the worker-kill line of job-started.sh changed ($n lines replaced); adjust this test"; exit 1; }
  # Key material as ci.yml's import step leaves it, and a file that must stay.
  mkdir -p "$d/_work/_temp/asc-api-key.AbC12345"; echo SECRET-P8-BODY > "$d/_work/_temp/asc-api-key.AbC12345/AuthKey.p8"
  echo SECRET-P8-BODY > "$d/_work/_temp/asc-api-key.loose"
  echo keep > "$d/_work/_temp/other.txt"
  echo "$d"
}
cat > "$W/event.json" <<'EOF'
{"inputs": {"macos_runner": "default"}, "sender": {"login": "okohlbacher"}, "repository": {"full_name": "okohlbacher/FASTag"}}
EOF
# hook DIR job-started|job-completed JOB [WORKFLOW]: as the runner calls it (bash -e -o pipefail), a clean environment.
hook() {
  env -i PATH="$W/bin:/usr/bin:/bin:/usr/sbin:/sbin" HOME="$1/home" \
    GITHUB_EVENT_NAME=workflow_dispatch GITHUB_REPOSITORY=okohlbacher/FASTag GITHUB_ACTOR=okohlbacher \
    GITHUB_TRIGGERING_ACTOR=okohlbacher GITHUB_EVENT_PATH="$W/event.json" GITHUB_RUN_ID=1 GITHUB_RUN_ATTEMPT=1 \
    GITHUB_JOB="$3" GITHUB_WORKFLOW_REF="okohlbacher/FASTag/.github/workflows/${4:-ci.yml}@refs/heads/x" \
    bash -e -o pipefail "$1/hooks/$2.sh" > "$W/out" 2>&1
}
nokey() { [ -z "$(find "$1/_work/_temp" -maxdepth 1 -name 'asc-api-key.*')" ] && [ -f "$1/_work/_temp/other.txt" ]; }

for name in mac-studio mac-studio-test; do
  job=test-macos; [ "$name" = mac-studio ] && job=build-macos
  for h in job-started job-completed; do
    d=$(runner "$name")
    if hook "$d" "$h" "$job" && nokey "$d"; then ok "$name $h: asc-api-key.* removed, other files kept"
    else bad "$name $h: asc-api-key.* removed, other files kept" "$W/out"; fi
    l=$(grep 'App Store Connect key material removed: ' "$d/_diag/hooks.log")   # find's order: the directory's
    [ -n "$l" ] && grep -q ' asc-api-key.AbC12345 ' <<< "$l " && grep -q ' asc-api-key.loose ' <<< "$l " \
      && ok "$name $h: the removal is logged by name" || bad "$name $h: the removal is logged by name" "$d/_diag/hooks.log"
    ! grep -q SECRET-P8-BODY "$d/_diag/hooks.log" "$W/out" && ok "$name $h: no key content in the log or output" \
      || bad "$name $h: no key content in the log or output"
  done
done
d=$(runner mac-studio-test); rm -rf "$d"/_work/_temp/asc-api-key.*
hook "$d" job-started test-macos && grep -q 'accepted:' "$d/_diag/hooks.log" && ! grep -q 'key material' "$d/_diag/hooks.log" \
  && ok "nothing to remove: no log line" || bad "nothing to remove: no log line" "$W/out"

# Roles.
d=$(runner mac-studio-test)
if hook "$d" job-started build-macos; then bad "mac-studio-test refuses build-macos" "$W/out"
else grep -q "DENIED: job 'build-macos'" "$d/_diag/hooks.log" && ok "mac-studio-test refuses build-macos (signing stays on mac-studio)" \
  || bad "mac-studio-test refuses build-macos" "$d/_diag/hooks.log"; fi
d=$(runner mac-studio-test)
if hook "$d" job-started test-macos gui-matrix.yml; then bad "mac-studio-test refuses gui-matrix.yml" "$W/out"
else ok "mac-studio-test refuses a gui-matrix.yml job (the GUI replay stays on mac-studio)"; fi
d=$(runner mac-studio-test)
hook "$d" job-started test-macos && ok "mac-studio-test admits ci.yml's test-macos" || bad "mac-studio-test admits ci.yml's test-macos" "$W/out"
d=$(runner mac-studio-test)
hook "$d" job-started promoted-smoke-macos && ok "mac-studio-test admits ci.yml's promoted-smoke-macos" \
  || bad "mac-studio-test admits ci.yml's promoted-smoke-macos" "$W/out"
for j in promoted-smoke-deb macos-release promote-assets gui-linux; do
  d=$(runner mac-studio-test)
  if hook "$d" job-started "$j"; then bad "mac-studio-test refuses ci.yml's $j" "$W/out"
  else grep -q "DENIED: job '$j'" "$d/_diag/hooks.log" && ok "mac-studio-test refuses ci.yml's $j" || bad "mac-studio-test refuses ci.yml's $j" "$d/_diag/hooks.log"; fi
done
for wf in gui-matrix.yml test-matrix.yml; do
  d=$(runner mac-studio-test)
  if hook "$d" job-started promoted-smoke-macos "$wf"; then bad "mac-studio-test refuses promoted-smoke-macos of $wf" "$W/out"
  else ok "mac-studio-test refuses a job named promoted-smoke-macos in $wf (only ci.yml's)"; fi
done
d=$(runner mac-studio)
hook "$d" job-started gui-replay gui-matrix.yml && ok "mac-studio admits gui-matrix.yml's gui-replay" || bad "mac-studio admits gui-matrix.yml's gui-replay" "$W/out"
d=$(runner other-box)
if hook "$d" job-started test-macos; then bad "an unknown runner name admits nothing" "$W/out"
else grep -q "DENIED: runner 'other-box'" "$d/_diag/hooks.log" && ok "an unknown runner name admits nothing" || bad "an unknown runner name admits nothing" "$d/_diag/hooks.log"; fi
d=$(runner mac-studio); rm -f "$d/.runner"
if hook "$d" job-started build-macos; then bad "no .runner: nothing admitted" "$W/out"; else ok "no .runner: nothing admitted"; fi
d=$(runner mac-studio-test)
printf '\357\273\277{\n  "agentName": "mac-studio",\n  "agentName": "mac-studio-test"\n}\n' > "$d/.runner"
if hook "$d" job-started build-macos; then bad "a duplicated agentName is read as JSON reads it (the last: the test runner)" "$W/out"
else ok "a duplicated agentName is read as JSON reads it (the last: the test runner)"; fi
d=$(runner mac-studio-test); printf '{"agentName" : "mac-studio-test"}' > "$d/.runner"
hook "$d" job-started test-macos && ok "any JSON layout of .runner" || bad "any JSON layout of .runner" "$W/out"
if [ "$(id -u)" != 0 ]; then
  d=$(runner mac-studio-test); chmod 000 "$d/_work/_temp"
  hook "$d" job-completed test-macos; rc=$?; chmod 755 "$d/_work/_temp"
  [ "$rc" = 0 ] && grep -q 'App Store Connect key material NOT CHECKED' "$d/_diag/hooks.log" \
    && ok "an unsearchable temp is logged, never read as no key material" || bad "an unsearchable temp is logged" "$d/_diag/hooks.log"
fi
d=$(runner mac-studio)
if hook "$d" job-started build-macos other.yml; then bad "the workflow gate still holds" "$W/out"; else ok "the workflow gate still holds (other.yml refused)"; fi

# The fixed /tmp names of the build steps: mac-studio only.
for h in job-started job-completed; do
  d=$(runner mac-studio-test); echo x > /tmp/ci-bruker.log
  hook "$d" "$h" test-macos; [ -f /tmp/ci-bruker.log ] && ok "mac-studio-test $h leaves /tmp/ci-bruker.log (a build beside it)" \
    || bad "mac-studio-test $h leaves /tmp/ci-bruker.log" "$W/out"
  d=$(runner mac-studio)
  hook "$d" "$h" build-macos; [ ! -e /tmp/ci-bruker.log ] && ok "mac-studio $h removes /tmp/ci-bruker.log" \
    || bad "mac-studio $h removes /tmp/ci-bruker.log" "$W/out"
done
# A disk image a hard-killed job left mounted in the runner's temp (the
# promoted macOS smoke mounts the promoted images there): detached by both
# hooks, on both runners, and logged. A mount elsewhere is never touched.
if [ "$(uname)" = Darwin ] && command -v hdiutil > /dev/null; then
  for i in img other; do hdiutil create -size 2m -fs HFS+ -volname "hooktest-$i" "$W/$i.dmg" > /dev/null 2>&1 || bad "hdiutil create $i"; done
  mkdir -p "$W/elsewhere"
  hdiutil attach "$W/other.dmg" -nobrowse -readonly -mountpoint "$W/elsewhere" > /dev/null 2>&1 || bad "hdiutil attach elsewhere"
  for name in mac-studio-test mac-studio; do
    job=promoted-smoke-macos; [ "$name" = mac-studio ] && job=build-macos
    for h in job-started job-completed; do
      d=$(runner "$name"); m="$d/_work/_temp/cleanroom/mnt/gui"; mkdir -p "$m"
      hdiutil attach "$W/img.dmg" -nobrowse -readonly -mountpoint "$m" > /dev/null 2>&1 || { bad "hdiutil attach"; continue; }
      hook "$d" "$h" "$job"
      if ! /sbin/mount | grep -qF " on $(cd "$m" && pwd -P) (" && grep -q "disk images detached: .*cleanroom/mnt/gui" "$d/_diag/hooks.log" \
         && ! grep -q 'STILL MOUNTED' "$d/_diag/hooks.log"; then ok "$name $h: detaches an image left mounted in the runner's temp, logged"
      else bad "$name $h: detaches an image left mounted in the runner's temp" "$d/_diag/hooks.log"; hdiutil detach "$m" -force > /dev/null 2>&1; fi
    done
  done
  /sbin/mount | grep -qF " on $(cd "$W/elsewhere" && pwd -P) (" && ok "a mount outside the runner's work folder is left alone" \
    || bad "a mount outside the runner's work folder is left alone"
  hdiutil detach "$W/elsewhere" -force > /dev/null 2>&1
else
  echo "skip disk-image cases (no hdiutil: not macOS)"
fi
# Leftover processes of the workspace (owner decision 2026-12-08).
# bg FILE DIR CMD...: CMD started in DIR, detached (reparented, as a
# cancelled step's orphan is), its pid in FILE.
bg() { local f=$1 dir=$2; shift 2; ( cd "$dir" && { "$@" > /dev/null 2>&1 & echo $! > "$f"; } ); }
gone() { ! kill -0 "$1" 2>/dev/null || ps -o stat= -p "$1" 2>/dev/null | grep -q '^Z'; }
if [ -x /usr/bin/python3 ]; then
  for name in mac-studio mac-studio-test; do
    job=test-macos; [ "$name" = mac-studio ] && job=build-macos
    d=$(runner "$name"); ws="$d/_work/FASTag/FASTag"; sib="$W/$name-x/_work/FASTag/FASTag"
    mkdir -p "$ws/dist/FASTag" "$sib" "$W/outside"
    cp /bin/sleep "$ws/dist/FASTag/FASTag"
    [ "$(uname)" != Darwin ] || codesign -f -s - "$ws/dist/FASTag/FASTag" > /dev/null 2>&1
    bg "$W/p-exe" /tmp "$ws/dist/FASTag/FASTag" 300                       # the 2026-12-07 case: cwd /tmp, executable inside
    bg "$W/p-cwd" "$ws" sleep 301                                          # cwd inside
    bg "$W/p-term" "$ws/dist" bash -c 'trap "" TERM; while :; do sleep 1; done'   # ignores SIGTERM
    bg "$W/p-out" "$W/outside" sleep 302                                   # outside
    bg "$W/p-sib" "$sib" sleep 303                                         # another runner's workspace
    sleep 1
    t0=$(date +%s)
    ( cd "$ws" && hook "$d" job-completed "$job" ); rc=$?
    secs=$(( $(date +%s) - t0 ))
    [ "$rc" = 0 ] && ok "$name job-completed: exits 0 with its working directory in the workspace" || bad "$name job-completed exit $rc" "$W/out"
    gone "$(cat "$W/p-exe")" && gone "$(cat "$W/p-cwd")" && gone "$(cat "$W/p-term")" \
      && ok "$name job-completed: stops the workspace's leftovers (executable inside, cwd inside, one ignoring SIGTERM)" \
      || bad "$name job-completed: stops the workspace's leftovers" "$d/_diag/hooks.log"
    ! gone "$(cat "$W/p-out")" && ! gone "$(cat "$W/p-sib")" \
      && ok "$name job-completed: leaves a process outside and one in another runner's workspace alone" \
      || bad "$name job-completed: leaves other processes alone" "$d/_diag/hooks.log"
    l=$(grep 'leftover processes' "$d/_diag/hooks.log")
    grep -q "stopped: .*FASTag\[$(cat "$W/p-exe")\]" <<< "$l" && grep -q "sleep\[$(cat "$W/p-cwd")\]" <<< "$l" \
      && grep -q "killed: .*bash\[$(cat "$W/p-term")\]" <<< "$l" && ! grep -q -e "$W" -e ' 30[0-9]' -e 'trap' <<< "$l" \
      && ok "$name job-completed: logged by name and pid, no paths or arguments" || bad "$name job-completed: the log line" "$d/_diag/hooks.log"
    [ "$secs" -lt 30 ] && ok "$name job-completed: done in ${secs} s" || bad "$name job-completed took ${secs} s"
    [ -z "$(ls -A "$ws")" ] && ok "$name job-completed: the workspace is emptied after" || bad "$name job-completed: workspace emptied"
    kill "$(cat "$W/p-out")" "$(cat "$W/p-sib")" 2>/dev/null
  done
  # A process listing that fails: nothing is signalled, the hook still exits 0.
  d=$(runner mac-studio-test); ws="$d/_work/FASTag/FASTag"
  bg "$W/p-cwd" "$ws" sleep 304
  printf '#!/bin/sh\nexit 1\n' > "$W/bin/ps"; chmod +x "$W/bin/ps"
  ( cd "$ws" && hook "$d" job-completed test-macos ); rc=$?
  rm -f "$W/bin/ps"
  [ "$rc" = 0 ] && ! gone "$(cat "$W/p-cwd")" && grep -q 'leftover processes NOT CHECKED' "$d/_diag/hooks.log" \
    && ok "a failing process listing: nothing signalled, logged, exit 0" || bad "a failing process listing" "$d/_diag/hooks.log"
  kill "$(cat "$W/p-cwd")" 2>/dev/null
else
  echo "skip leftover-process cases (no /usr/bin/python3)"
fi
echo "studio_hooks_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
