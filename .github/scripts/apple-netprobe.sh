#!/usr/bin/env bash
# apple-netprobe.sh: can this Mac reach Apple through NSURLSession, the stack
# that codesign's timestamp and notarytool use? Seconds, no secrets.
#
# On 2026-12-05 (about 20:05-22:30 CET) every NSURLSession request on the
# Studio timed out (-1001) while curl to the same hosts answered in 0.2 s: the
# 1.21.0 candidate failed three times, each after a slow timeout in codesign's
# timestamp or notarytool. This probe runs before those steps (ci.yml, the
# signing jobs on the studio; tools/studio-preflight.sh netprobe and start)
# and fails at once with a message naming the cause.
#
#   1. nscurl (NSURLSession) to https://www.apple.com: answered, or not.
#   2. notarytool history with made-up credentials (no secret anywhere): a
#      401 from Apple means notarytool reaches the notary service; a timeout
#      means it does not.
#
# Exit 0 reachable, 1 not (or an answer the probe does not know), 2 usage.
# NETPROBE_TIMEOUT seconds per request (default 30). NSCURL and NOTARYTOOL
# replace the commands (the stub test). By default both are called by their
# absolute paths: the Studio preflight's replay puts an xcrun shim first in
# PATH that answers every notarytool call without asking Apple.
set -uo pipefail
T=${NETPROBE_TIMEOUT:-30}
[[ "$T" =~ ^[1-9][0-9]*$ ]] || { echo "apple-netprobe: NETPROBE_TIMEOUT must be whole seconds, not '$T'" >&2; exit 2; }
read -ra NSCURL <<< "${NSCURL:-/usr/bin/nscurl}"
read -ra NOTARYTOOL <<< "${NOTARYTOOL:-/usr/bin/xcrun notarytool}"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
# GitHub annotations on a runner, plain text elsewhere.
err() { if [ -n "${GITHUB_ACTIONS:-}" ]; then echo "::error title=Apple unreachable::$*"; else echo "apple-netprobe: $*"; fi >&2; }

# kill_tree <signal> <pid>: the process and all its descendants (children first, found before any is signalled).
kill_tree() {
  local c
  for c in $(pgrep -P "$2" 2>/dev/null); do kill_tree "$1" "$c"; done
  kill "-$1" "$2" 2>/dev/null
}
# bounded <seconds> <out> <cmd...>: rc of cmd, 124 when it was stopped after <seconds> (with its descendants).
bounded() {
  local s=$1 o=$2 p i=0; shift 2
  "$@" > "$o" 2>&1 < /dev/null &
  p=$!
  while kill -0 "$p" 2>/dev/null; do
    if [ "$i" -ge "$s" ]; then
      kill_tree TERM "$p"; sleep 1
      kill_tree KILL "$p"; wait "$p" 2>/dev/null
      return 124
    fi
    sleep 1; i=$((i + 1))
  done
  wait "$p"
}
# The NSURLError code and text of an answer, one short line (never the whole output).
nserr() { grep -oE 'Code=-?[0-9]+ "[^"]{0,120}"' "$1" | head -1 | grep . || echo "no NSURLError in its output"; }

fail=0
t0=$(date +%s)
bounded "$((T + 5))" "$W/nscurl" "${NSCURL[@]}" -m "$T" -I -o /dev/null https://www.apple.com; rc=$?
# nscurl exits 0 even when the load failed ("Load failed with error: ..."): the output decides.
if [ "$rc" = 124 ]; then
  err "nscurl https://www.apple.com did not finish within $((T + 5)) s: the NSURLSession stack is down (codesign's timestamp and notarytool would time out)"; fail=1
elif [ "$rc" != 0 ] || grep -q 'Load failed' "$W/nscurl"; then
  err "nscurl https://www.apple.com failed (rc $rc, $(nserr "$W/nscurl")): NSURLSession cannot reach Apple"; fail=1
else
  echo "apple-netprobe: nscurl https://www.apple.com answered ($(($(date +%s) - t0)) s)"
fi

t0=$(date +%s)
# Made-up credentials: Apple answers 401. Nothing here is a secret, and no keychain profile is read.
bounded "$T" "$W/notary" "${NOTARYTOOL[@]}" history --apple-id netprobe@example.invalid --team-id 0000000000 \
  --password not-a-secret-netprobe --output-format plist; rc=$?
# A timeout first: its text may hold a "401" elsewhere (a timestamp's milliseconds). Then Apple's own answer.
if [ "$rc" = 124 ]; then
  err "notarytool did not answer within $T s: the notary service is unreachable (NSURLSession down?)"; fail=1
elif grep -qE 'Code=-1001|timed out' "$W/notary"; then
  err "notarytool timed out ($(nserr "$W/notary")): the notary service is unreachable"; fail=1
elif grep -qE 'status code: 401|Invalid credentials|Unable to authenticate' "$W/notary"; then
  echo "apple-netprobe: notarytool reached Apple (401 for made-up credentials, $(($(date +%s) - t0)) s)"
else
  # An answer the probe does not know: one line of it, from a run that had no secret to leak.
  err "notarytool gave no 401 (rc $rc): $(grep -m1 -iE 'error|fail' "$W/notary" | cut -c1-200)"; fail=1
fi

if [ "$fail" != 0 ]; then
  err "the Studio's NSURLSession is down or Apple is unreachable: signing and notarization would fail after long timeouts. Curl may still work (2026-12-05). Wait and re-run, or switch to GitHub's runners (doc/CI.md, \"When the Studio is down\")."
fi
exit "$fail"
