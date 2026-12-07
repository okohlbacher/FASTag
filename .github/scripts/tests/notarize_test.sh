#!/usr/bin/env bash
# notarize.sh against a fake xcrun: each case scripts what notarytool and
# stapler answer, and checks the exit code and how often each was called
# (above all: a lost wait never makes a second upload).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
SCRIPT="$HERE/../notarize.sh"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir -p "$W/bin"
# The fake: answers come from $W/case/<subcommand>, one line per call (the
# last line repeats); every call is logged to $W/calls.
cat > "$W/bin/xcrun" <<'EOF'
#!/usr/bin/env bash
tool=$1; sub=$2
key="$tool-$sub"; [ "$tool" = stapler ] && key="stapler-$sub"
echo "$key" >> "$CASE/calls"
echo "$*" >> "$CASE/argv"
[ "${HANG:-}" = "$key" ] && sleep 60
n=$(grep -c "^$key\$" "$CASE/calls")
f="$CASE/$key"
[ -f "$f" ] || { echo "no answer for $key" >&2; exit 9; }
line=$(sed -n "${n}p" "$f"); [ -n "$line" ] || line=$(tail -1 "$f")
rc=${line%%|*}; rest=${line#*|}
out=${rest%%||*}; err=""; [ "$rest" != "$out" ] && err=${rest#*||}
echo "$out"
[ -n "$err" ] && echo "$err" >&2
exit "$rc"
EOF
chmod +x "$W/bin/xcrun"
pass=0; fail=0
run_case() {  # name want_rc expected-calls... ; answers already in $CASE
  local name=$1 want=$2; shift 2
  : > "$CASE/calls"
  [ -n "${KEEP:-}" ] || rm -f "$CASE"/notary-*.id
  export CASE
  PATH="$W/bin:$PATH" RUNNER_TEMP="$CASE" GITHUB_STEP_SUMMARY="$CASE/summary" \
    NOTARY_PROFILE=fastag-notary NOTARY_KEYCHAIN="$CASE/kc" NOTARY_SLEEP=0 NOTARY_WAIT=1 NOTARY_DEADLINE=5 \
    bash "$SCRIPT" ${SPLIT:+"$SPLIT"} "$CASE/x.dmg" x > "$CASE/out" 2>&1
  local rc=$? ok=1
  [ "$rc" = "$want" ] || ok=0
  for c in "$@"; do  # key=count
    [ "$(grep -c "^${c%%=*}\$" "$CASE/calls")" = "${c#*=}" ] || ok=0
  done
  if [ $ok = 1 ]; then pass=$((pass + 1)); echo "ok   $name"; else fail=$((fail + 1)); echo "FAIL $name (exit $rc, want $want)"; sort "$CASE/calls" | uniq -c; cat "$CASE/out"; fi
}
new_case() { CASE="$W/$1"; mkdir -p "$CASE"; touch "$CASE/x.dmg"; }

new_case accepted
echo '0|{"id":"S1","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S1","status":"Accepted"}' > "$CASE/notarytool-wait"
echo '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
run_case "accepted at once" 0 notarytool-submit=1 notarytool-wait=1 stapler-staple=1
grep -q S1 "$CASE/notary-x.id" || { fail=$((fail + 1)); echo "FAIL the submission id was not persisted"; }

new_case lost-wait
echo '0|{"id":"S2","message":"ok"}' > "$CASE/notarytool-submit"
printf '%s\n' '1|Error: NSURLErrorDomain -1001' '1|Error: NSURLErrorDomain -1005' '0|{"id":"S2","status":"Accepted"}' > "$CASE/notarytool-wait"
printf '%s\n' '1|Error: offline' '1|Error: offline' > "$CASE/notarytool-info"
echo '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
run_case "two lost waits, the same submission" 0 notarytool-submit=1 notarytool-wait=3 notarytool-info=2

new_case lost-submit
printf '%s\n' '1|Error: NSURLErrorDomain -1001' '0|{"id":"S3","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S3","status":"Accepted"}' > "$CASE/notarytool-wait"
echo '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
run_case "an upload without an id is submitted again" 0 notarytool-submit=2 notarytool-wait=1

new_case no-id
echo '1|Error: offline' > "$CASE/notarytool-submit"
run_case "no id after three uploads fails" 1 notarytool-submit=3 notarytool-wait=0

new_case invalid
echo '0|{"id":"S4","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S4","status":"Invalid"}' > "$CASE/notarytool-wait"
echo '0|{"issues":[]}' > "$CASE/notarytool-log"
run_case "Invalid fails with the log, no staple" 1 notarytool-submit=1 notarytool-log=1 stapler-staple=0

new_case deadline
echo '0|{"id":"S5","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S5","status":"In Progress"}' > "$CASE/notarytool-wait"
run_case "still in progress at the deadline fails, one upload" 1 notarytool-submit=1 stapler-staple=0

new_case staple-retry
echo '0|{"id":"S6","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S6","status":"Accepted"}' > "$CASE/notarytool-wait"
printf '%s\n' '1|CloudKit -1005' '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
run_case "a failed staple is retried" 0 stapler-staple=2 notarytool-submit=1

# submit, then wait in a later step: one upload, the wait on the kept ID
new_case split
echo '0|{"id":"S7","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S7","status":"Accepted"}' > "$CASE/notarytool-wait"
echo '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
SPLIT="submit" run_case "submit alone uploads and stops" 0 notarytool-submit=1 notarytool-wait=0 stapler-staple=0
SPLIT="wait" KEEP=1 run_case "wait alone uses the kept ID" 0 notarytool-submit=0 notarytool-wait=1 stapler-staple=1
new_case wait-without-submit
SPLIT="wait" run_case "wait without a submit fails" 1 notarytool-submit=0 notarytool-wait=0

# a warning on stderr beside valid JSON on stdout: no second upload
new_case stderr-warning
echo '0|{"id":"S8","message":"ok"}||Warning: notarytool is deprecated' > "$CASE/notarytool-submit"
echo '0|{"id":"S8","status":"Accepted"}||Warning: slow network' > "$CASE/notarytool-wait"
echo '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
run_case "stderr warnings do not spoil the JSON" 0 notarytool-submit=1 notarytool-wait=1

# a hanging wait is cut at the deadline (NOTARY_DEADLINE=5), and stapling
# an accepted submission is not cut short
new_case hang
echo '0|{"id":"S9","message":"ok"}' > "$CASE/notarytool-submit"
echo '0|{"id":"S9","status":"In Progress"}' > "$CASE/notarytool-wait"
HANG=notarytool-wait run_case "a hanging wait ends at the deadline" 1 notarytool-submit=1 stapler-staple=0

# No keychain profile: refused, and notarytool is never called (no password
# fallback on its command line).
new_case noprofile
: > "$CASE/calls"
PATH="$W/bin:$PATH" RUNNER_TEMP="$CASE" MACOS_APPLE_ID=a MACOS_TEAM_ID=t MACOS_NOTARY_PASSWORD=p \
  bash "$SCRIPT" "$CASE/x.dmg" x > "$CASE/out" 2>&1
rc=$?
if [ "$rc" = 1 ] && [ ! -s "$CASE/calls" ] && grep -q 'no NOTARY_PROFILE' "$CASE/out"; then
  pass=$((pass + 1)); echo "ok   no keychain profile: refused, no password fallback"
else fail=$((fail + 1)); echo "FAIL no keychain profile: refused (exit $rc)"; cat "$CASE/out"; fi
# Credentials: the App Store Connect API key when all three are set (it wins
# over the keychain profile), the profile otherwise; a partial key set or a
# missing key file is refused before any notarytool call. The key's content
# never reaches a command line or the log.
key_case() {  # name want_rc
  local name=$1 want=$2 rc
  echo '0|{"id":"K1","message":"ok"}' > "$CASE/notarytool-submit"
  echo '0|{"id":"K1","status":"Accepted"}' > "$CASE/notarytool-wait"
  echo '0|stapled' > "$CASE/stapler-staple"; echo '0|valid' > "$CASE/stapler-validate"
  : > "$CASE/calls"; : > "$CASE/argv"; rm -f "$CASE"/notary-*.id
  PATH="$W/bin:$PATH" RUNNER_TEMP="$CASE" GITHUB_STEP_SUMMARY="$CASE/summary" \
    NOTARY_SLEEP=0 NOTARY_WAIT=1 NOTARY_DEADLINE=5 bash "$SCRIPT" "$CASE/x.dmg" x > "$CASE/out" 2>&1
  rc=$?
  [ "$rc" = "$want" ] && return 0
  fail=$((fail + 1)); echo "FAIL $name (exit $rc, want $want)"; cat "$CASE/out"; return 1
}
new_case apikey
umask 077; printf -- '-----BEGIN PRIVATE KEY-----\nSECRETKEYMATERIAL\n-----END PRIVATE KEY-----\n' > "$CASE/AuthKey.p8"; umask 022
export CASE
if NOTARY_KEY_PATH="$CASE/AuthKey.p8" NOTARY_KEY_ID=ABC123 NOTARY_ISSUER=iss-uuid \
   NOTARY_PROFILE=fastag-notary NOTARY_KEYCHAIN="$CASE/kc" key_case "API key" 0; then
  if grep -q -- "--key $CASE/AuthKey.p8 --key-id ABC123 --issuer iss-uuid" "$CASE/argv" \
     && ! grep -q -- '--keychain-profile' "$CASE/argv" \
     && [ "$(grep -c -- '--key-id ABC123' "$CASE/argv")" = "$(grep -c '^notarytool ' "$CASE/argv")" ] \
     && ! grep -q SECRETKEYMATERIAL "$CASE/argv" "$CASE/out"; then
    pass=$((pass + 1)); echo "ok   API key: --key/--key-id/--issuer on every notarytool call, over the profile, key content nowhere"
  else fail=$((fail + 1)); echo "FAIL API key: argv"; cat "$CASE/argv"; fi
fi
new_case profile-argv
if NOTARY_PROFILE=fastag-notary NOTARY_KEYCHAIN="$CASE/kc" key_case "keychain profile" 0; then
  if grep -q -- "--keychain-profile fastag-notary --keychain $CASE/kc" "$CASE/argv" && ! grep -q -- '--key ' "$CASE/argv"; then
    pass=$((pass + 1)); echo "ok   no API key: the keychain profile (Apple ID), as before"
  else fail=$((fail + 1)); echo "FAIL keychain profile: argv"; cat "$CASE/argv"; fi
fi
new_case partial-key
if NOTARY_KEY_ID=ABC123 NOTARY_ISSUER=iss-uuid NOTARY_PROFILE=fastag-notary NOTARY_KEYCHAIN="$CASE/kc" key_case "partial key" 1; then
  if [ ! -s "$CASE/calls" ] && grep -q 'go together' "$CASE/out"; then
    pass=$((pass + 1)); echo "ok   a partial API key set is refused (no fallback to the profile), no notarytool call"
  else fail=$((fail + 1)); echo "FAIL partial key"; cat "$CASE/out"; fi
fi
new_case missing-key
if NOTARY_KEY_PATH="$CASE/none.p8" NOTARY_KEY_ID=ABC123 NOTARY_ISSUER=iss-uuid key_case "missing key file" 1; then
  if [ ! -s "$CASE/calls" ] && grep -q 'missing or empty' "$CASE/out"; then
    pass=$((pass + 1)); echo "ok   a missing key file is refused, no notarytool call"
  else fail=$((fail + 1)); echo "FAIL missing key file"; cat "$CASE/out"; fi
fi
# codesign-retry.sh (A5): codesign --timestamp, 3 tries. A fake codesign fails its first N calls ($CS_FAILS).
CS="$W/cs"; mkdir -p "$CS/bin"
cat > "$CS/bin/codesign" <<'EOF2'
#!/usr/bin/env bash
echo "$*" >> "$CS_DIR/calls"
n=$(wc -l < "$CS_DIR/calls")
[ "$n" -gt "${CS_FAILS:-0}" ] || { echo "A timestamp was expected but was not found." >&2; exit 1; }
exit 0
EOF2
chmod +x "$CS/bin/codesign"
cs_case() {  # name fails want_rc want_calls
  : > "$CS/calls"
  PATH="$CS/bin:$PATH" CS_DIR="$CS" CS_FAILS=$2 CODESIGN_RETRY_SLEEP=0 \
    bash "$HERE/../codesign-retry.sh" --force --timestamp --sign "Developer ID" "$CS/x.dmg" > "$CS/out" 2>&1
  local rc=$? n; n=$(wc -l < "$CS/calls" | tr -d ' ')
  if [ "$rc" = "$3" ] && [ "$n" = "$4" ] && grep -q -- '--force --timestamp --sign Developer ID' "$CS/calls" && ! grep -q 'Developer ID' "$CS/out"; then
    pass=$((pass + 1)); echo "ok   codesign-retry: $1"
  else fail=$((fail + 1)); echo "FAIL codesign-retry: $1 (exit $rc, $n calls)"; cat "$CS/out"; fi
}
cs_case "signs on the first try" 0 0 1
cs_case "a timestamp failure is tried again (2 failures, then signed)" 2 0 3
cs_case "three failures fail, naming the file, not the identity" 3 1 3
grep -q 'codesign of .*x.dmg failed 3 times' "$CS/out" && { pass=$((pass + 1)); echo "ok   codesign-retry: the error names the file"; } \
  || { fail=$((fail + 1)); echo "FAIL codesign-retry: error message"; cat "$CS/out"; }
echo "notarize_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
