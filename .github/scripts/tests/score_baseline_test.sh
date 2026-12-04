#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# score-baseline.sh (#156) against a local fake release: the scope from the
# OpenMS identity, the sha256 and --version checks, a suspended pin, malformed
# pins and a failed download; and score_identity_test.sh's scope argument.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
S="$HERE/.."
ROOT=$(cd "$S/../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
sha() { (sha256sum "$1" 2>/dev/null || shasum -a 256 "$1") | cut -d' ' -f1; }
ID_A=$(printf 'a%.0s' $(seq 64)); ID_B=$(printf 'b%.0s' $(seq 64))
# The fake release: FASTag/FASTag prints a version line.
mkdir -p "$W/pkg/FASTag" "$W/rel"
printf '#!/bin/sh\necho "FASTag 9.8.7 (OpenMS 3.7.0-pre)"\n' > "$W/pkg/FASTag/FASTag"; chmod +x "$W/pkg/FASTag/FASTag"
tar -czf "$W/rel/FASTag-9.8.7-linux-x64.tar.gz" -C "$W/pkg" FASTag
SHA=$(sha "$W/rel/FASTag-9.8.7-linux-x64.tar.gz")
pin() {  # version asset sha identity [extra line]
  printf '# test\nversion=%s\nasset=%s\nsha256=%s\nopenms_identity=%s\n%s\n' "$1" "$2" "$3" "$4" "${5:-}" > "$W/pin"
}
n=0
sb() {  # identity; runs score-baseline.sh into a fresh dir, outputs in $E/$O
  n=$((n + 1)); E="$W/env$n"; O="$W/out$n"; L="$W/log$n"; : > "$E"; : > "$O"
  GITHUB_ENV="$E" GITHUB_OUTPUT="$O" GITHUB_STEP_SUMMARY=/dev/null SCORE_BASELINE_RETRY_S=0 \
    FASTAG_SCORE_BASELINE_URL="file://$W/rel" bash "$S/score-baseline.sh" "$W/pin" "$1" "$W/d$n" > "$L" 2>&1
}
pin 9.8.7 FASTag-9.8.7-linux-x64.tar.gz "$SHA" "$ID_A"
sb "$ID_A"; rc=$?
[ $rc = 0 ] && grep -qx "FASTAG_SCORE_SCOPE=all" "$E" && grep -qx "FASTAG_SCORE_REQUIRED=1" "$E" \
  && grep -qx "FASTAG_SCORE_BASELINE_BIN=$W/d$n/FASTag/FASTag" "$E" && grep -qx required=true "$O" \
  && ok "same OpenMS identity: scope all, required" || bad "same OpenMS identity: scope all, required" "$L"
sb "$ID_B"; rc=$?
[ $rc = 0 ] && grep -qx "FASTAG_SCORE_SCOPE=scoring" "$E" && grep -qx required=true "$O" \
  && ok "other OpenMS identity: scope scoring" || bad "other OpenMS identity: scope scoring" "$L"
sb ""; rc=$?
[ $rc = 0 ] && grep -qx "FASTAG_SCORE_SCOPE=scoring" "$E" && grep -qx "FASTAG_SCORE_REQUIRED=1" "$E" && grep -qx required=true "$O" \
  && ok "no OpenMS identity: scope scoring, still required" || bad "no OpenMS identity: scope scoring, still required" "$L"
# A FASTag/ left in the directory by an earlier run does not stand in for an archive without one.
mkdir -p "$W/emptypkg/x" "$W/rel2"; tar -czf "$W/rel2/FASTag-9.8.7-linux-x64.tar.gz" -C "$W/emptypkg" x
pin 9.8.7 FASTag-9.8.7-linux-x64.tar.gz "$(sha "$W/rel2/FASTag-9.8.7-linux-x64.tar.gz")" "$ID_A"
mkdir -p "$W/stale/FASTag"; cp "$W/pkg/FASTag/FASTag" "$W/stale/FASTag/"
GITHUB_ENV="$W/stale.env" GITHUB_OUTPUT=/dev/null GITHUB_STEP_SUMMARY=/dev/null SCORE_BASELINE_RETRY_S=0 \
  FASTAG_SCORE_BASELINE_URL="file://$W/rel2" bash "$S/score-baseline.sh" "$W/pin" "$ID_A" "$W/stale" > "$W/stale.log" 2>&1; rc=$?
[ $rc = 1 ] && ! grep -q FASTAG_SCORE "$W/stale.env" 2>/dev/null && ok "a stale FASTag/ in the directory is not taken for the archive's" \
  || bad "a stale FASTag/ in the directory is not taken for the archive's" "$W/stale.log"
# A binary whose --version fails is refused even when its first line matches.
mkdir -p "$W/pkg3/FASTag" "$W/rel3"
printf '#!/bin/sh\necho "FASTag 9.8.7 (OpenMS 3.7.0-pre)"\nexit 1\n' > "$W/pkg3/FASTag/FASTag"; chmod +x "$W/pkg3/FASTag/FASTag"
tar -czf "$W/rel3/FASTag-9.8.7-linux-x64.tar.gz" -C "$W/pkg3" FASTag
pin 9.8.7 FASTag-9.8.7-linux-x64.tar.gz "$(sha "$W/rel3/FASTag-9.8.7-linux-x64.tar.gz")" "$ID_A"
GITHUB_ENV="$W/v3.env" GITHUB_OUTPUT=/dev/null GITHUB_STEP_SUMMARY=/dev/null SCORE_BASELINE_RETRY_S=0 \
  FASTAG_SCORE_BASELINE_URL="file://$W/rel3" bash "$S/score-baseline.sh" "$W/pin" "$ID_A" "$W/v3" > "$W/v3.log" 2>&1; rc=$?
[ $rc = 1 ] && grep -q -- "--version failed" "$W/v3.log" && ok "a failing --version is refused" || bad "a failing --version is refused" "$W/v3.log"
pin 9.8.7 FASTag-9.8.7-linux-x64.tar.gz "$(printf '0%.0s' $(seq 64))" "$ID_A"
sb "$ID_A"; rc=$?
[ $rc = 1 ] && ! grep -q FASTAG_SCORE "$E" && grep -q "the pin says" "$L" \
  && ok "wrong sha256: refused" || bad "wrong sha256: refused" "$L"
pin 9.8.8 FASTag-9.8.7-linux-x64.tar.gz "$SHA" "$ID_A"
sb "$ID_A"; rc=$?
[ $rc = 1 ] && ! grep -q FASTAG_SCORE "$E" && grep -q "not FASTag 9.8.8" "$L" \
  && ok "version not the pinned one: refused" || bad "version not the pinned one: refused" "$L"
pin 9.8.7 FASTag-9.8.6-linux-x64.tar.gz "$SHA" "$ID_A"
sb "$ID_A"; rc=$?
[ $rc = 1 ] && ! grep -q FASTAG_SCORE "$E" && ok "download fails: refused" || bad "download fails: refused" "$L"
pin 9.8.7 FASTag-9.8.7-linux-x64.tar.gz "$SHA" "$ID_A" "suspended=output change in #999, no release yet"
sb "$ID_A"; rc=$?
[ $rc = 0 ] && ! grep -q FASTAG_SCORE "$E" && grep -qx required=false "$O" && grep -q "#999" "$L" \
  && ok "suspended: not required, reason shown" || bad "suspended: not required, reason shown" "$L"
for broken in "1.19 FASTag-9.8.7-linux-x64.tar.gz $SHA $ID_A" "9.8.7 ../x.tar.gz $SHA $ID_A" \
              "9.8.7 FASTag-9.8.7-linux-x64.tar.gz xyz $ID_A" "9.8.7 FASTag-9.8.7-linux-x64.tar.gz $SHA short"; do
  # shellcheck disable=SC2086  # four words on purpose
  pin $broken
  sb "$ID_A"; rc=$?
  [ $rc = 1 ] && ! grep -q FASTAG_SCORE "$E" && ok "malformed pin refused: ${broken:0:40}" || bad "malformed pin refused: ${broken:0:40}" "$L"
done
rm -f "$W/pin"; sb "$ID_A"; [ $? = 1 ] && ok "no pin file: refused" || bad "no pin file: refused" "$W/log$n"
# The repository's pin parses (format only; no download).
P="$ROOT/.github/env/score-baseline"
v() { sed -n "s/^$1=//p" "$P" | tail -1; }
[[ "$(v version)" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$(v sha256)" =~ ^[0-9a-f]{64}$ && "$(v openms_identity)" =~ ^[0-9a-f]{64}$ \
   && "$(v asset)" = "FASTag-$(v version)-linux-x64.tar.gz" ]] \
  && ok "the repository's pin is well formed ($(v version))" || bad "the repository's pin is well formed"
# score_identity_test.sh refuses an unknown scope before anything else.
FASTAG_SCORE_SCOPE=everything FASTAG_SCORE_BASELINE_BIN='' bash "$ROOT/test/score_identity_test.sh" /bin/false /bin/false "$ROOT" > "$W/st.log" 2>&1
[ $? = 1 ] && grep -q "FASTAG_SCORE_SCOPE=everything" "$W/st.log" && ok "score_identity_test: unknown scope refused" \
  || bad "score_identity_test: unknown scope refused" "$W/st.log"
FASTAG_SCORE_SCOPE=scoring FASTAG_SCORE_BASELINE_BIN='' bash "$ROOT/test/score_identity_test.sh" /bin/false /bin/false "$ROOT" > "$W/st.log" 2>&1
[ $? = 77 ] && ok "score_identity_test: no baseline skips (77)" || bad "score_identity_test: no baseline skips (77)" "$W/st.log"
echo "score_baseline_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
