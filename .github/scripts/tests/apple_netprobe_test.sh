#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# .github/scripts/apple-netprobe.sh against stand-ins for nscurl and notarytool:
# reachable, the 2026-12-05 outage (every NSURLSession request timing out
# while curl worked), and an answer it does not know. Seconds; no Mac needed.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
P="$HERE/../apple-netprobe.sh"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
stub() {  # name body: a stand-in command in $W/<name> that logs its argv
  printf '#!/usr/bin/env bash\necho "$*" >> "%s/argv"\n%s\n' "$W" "$2" > "$W/$1"; chmod +x "$W/$1"; }
UP='exit 0'
NS_DOWN='echo "Load failed with error: Error Domain=NSURLErrorDomain Code=-1001 \"The request timed out.\" UserInfo={...}"; exit 0'
HANG='exec sleep 60'
N401='echo "Error: HTTP status code: 401. Invalid credentials. Username or password is incorrect."; exit 1'
NTIMEOUT='echo "Error: Error Domain=NSURLErrorDomain Code=-1001 \"The request timed out.\""; exit 1'
NODD='echo "Error: something else entirely"; exit 1'
probe() {  # expect-rc case nscurl-body notary-body
  stub nscurl "$3"; stub notarytool "$4"; : > "$W/argv"
  env -u GITHUB_ACTIONS NETPROBE_TIMEOUT=2 NSCURL="$W/nscurl" NOTARYTOOL="$W/notarytool" MACOS_NOTARY_PASSWORD=s3cret-should-not-appear \
    bash "$P" > "$W/log" 2>&1
  local rc=$?
  [ "$rc" = "$1" ] && ok "netprobe: $2" || bad "netprobe: $2 (rc $rc, want $1)" "$W/log"
}
probe 0 "nscurl answered and notarytool got a 401: reachable" "$UP" "$N401"
grep -q 'history --apple-id netprobe@example.invalid' "$W/argv" && ! grep -q keychain-profile "$W/argv" \
  && ok "netprobe: notarytool gets made-up credentials, no keychain profile" || bad "netprobe: notarytool argv" "$W/argv"
! grep -q s3cret "$W/log" "$W/argv" && ok "netprobe: no secret from the environment reaches the output or argv" || bad "netprobe: secret leaked" "$W/log"
probe 1 "the 2026-12-05 outage: nscurl's load failed with -1001 (exit 0)" "$NS_DOWN" "$NTIMEOUT"
grep -q 'Code=-1001 "The request timed out."' "$W/log" && grep -q "NSURLSession is down" "$W/log" \
  && ok "netprobe: the message names the -1001 and the NSURLSession stack" || bad "netprobe: outage message" "$W/log"
s=$(date +%s); probe 1 "a hanging nscurl and notarytool are stopped" "$HANG" "$HANG"; e=$(( $(date +%s) - s ))
[ "$e" -lt 20 ] && grep -q "did not finish within 7 s" "$W/log" && grep -q "did not answer within 2 s" "$W/log" \
  && ok "netprobe: both bounded ($e s)" || bad "netprobe: bound ($e s)" "$W/log"
probe 1 "notarytool timing out while nscurl works fails" "$UP" "$NTIMEOUT"
probe 1 "an answer without a 401 fails, quoting one line" "$UP" "$NODD"
grep -q "something else entirely" "$W/log" && ok "netprobe: the unknown answer is quoted" || bad "netprobe: unknown answer" "$W/log"
# Review findings (PR #270, kimi): each matcher on its own; a "401" inside a timeout's text (a timestamp's
# milliseconds) is no answer from Apple; the preflight's xcrun shim answer is no 401; children of a hung command go too.
probe 0 "\"HTTP status code: 401\" alone means reachable" "$UP" 'echo "Error: HTTP status code: 401."; exit 1'
probe 0 "\"Invalid credentials\" alone means reachable" "$UP" 'echo "Error: Invalid credentials."; exit 1'
probe 1 "a timeout whose text holds .401 in a timestamp is still a timeout" "$UP" \
  'echo "Error Domain=NSURLErrorDomain Code=-1001 \"The request timed out.\" at 2026-12-06T12:34:56.401+00:00"; exit 1'
probe 1 "the Studio preflight shim's notarytool answer is not taken for Apple's" "$UP" \
  'echo "{\"id\":\"00000000-0000-0000-0000-000000000000\",\"status\":\"Accepted\",\"message\":\"studio-preflight: notarytool skipped (needs Apple)\"}"; exit 0'
grep -q 'NSCURL:-/usr/bin/nscurl}' "$P" && grep -q 'NOTARYTOOL:-/usr/bin/xcrun notarytool}' "$P" \
  && ok "netprobe: nscurl and xcrun by absolute path (the preflight's PATH shim answers notarytool without Apple)" || bad "netprobe: default commands not absolute"
probe 1 "a hung wrapper with a child is stopped" "$UP" "sleep 60 & echo \$! > $W/child; wait"
c=$(cat "$W/child" 2>/dev/null); sleep 1
[ -n "$c" ] && ! kill -0 "$c" 2>/dev/null && ok "netprobe: the hung command's child is gone too" || { bad "netprobe: child $c survived"; kill "$c" 2>/dev/null; }
# (vibe) a grandchild: a child that forks again, then execs.
probe 1 "a hung wrapper with a grandchild is stopped" "$UP" "bash -c 'sleep 60 & echo \$! > $W/grandchild; exec sleep 60' & wait"
c=$(cat "$W/grandchild" 2>/dev/null); sleep 1
[ -n "$c" ] && ! kill -0 "$c" 2>/dev/null && ok "netprobe: the hung command's grandchild is gone too" || { bad "netprobe: grandchild $c survived"; kill "$c" 2>/dev/null; }
GITHUB_ACTIONS=true NETPROBE_TIMEOUT=2 NSCURL="$W/nscurl" NOTARYTOOL="$W/notarytool" bash "$P" > "$W/log" 2>&1
grep -q '^::error title=Apple unreachable::' "$W/log" && ok "netprobe: GitHub annotations on a runner" || bad "netprobe: annotations" "$W/log"
NETPROBE_TIMEOUT=0 bash "$P" > "$W/log" 2>&1; [ $? = 2 ] && ok "netprobe: a bad NETPROBE_TIMEOUT is refused" || bad "netprobe: timeout check" "$W/log"
echo "apple_netprobe_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
