#!/usr/bin/env bash
# ci.yml's step "Test" (jobs test and test-macos) run, not read: its script,
# taken from the workflow as it runs (YAML anchors resolved), in a scratch
# folder with a stub ctest and the real .github/scripts/macos_kill_reasons.py
# reading written crash reports (owner decision 2026-12-08, doc/CI.md "A test
# killed by macOS"):
#   - not macOS: a failure fails, no re-run;
#   - macOS, every failed test killed for an invalid code signature: exactly
#     those tests run once more (-R '^(...)$'); passed there, the step passes,
#     and a required test that passed only on the re-run counts;
#   - any other failure beside it, a failed re-run, or a re-run that does not
#     show the test passed: the step fails; never a second re-run;
#   - nothing failed: one ctest call.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
python3 -c 'import yaml' 2>/dev/null || python3 -m pip install -q --user pyyaml==6.0.2 >/dev/null 2>&1 \
  || python3 -m pip install -q --user --break-system-packages pyyaml==6.0.2 >/dev/null 2>&1 \
  || { echo "ctest_rerun_test: no PyYAML"; exit 1; }
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; [ -z "${2:-}" ] || sed 's/^/     /' "$2"; }

python3 - "$ROOT/.github/workflows/ci.yml" "$W/step.sh" <<'EOF' || { echo "ctest_rerun_test: no step Test in ci.yml's jobs test and test-macos"; exit 1; }
import sys, yaml
wf = yaml.safe_load(open(sys.argv[1]))
runs = [s.get("run") for j in ("test", "test-macos") for s in wf["jobs"][j]["steps"] if s.get("id") == "ctest"]
assert len(runs) == 2 and runs[0] == runs[1] and runs[0], runs
open(sys.argv[2], "w").write(runs[0])
EOF

# The stub ctest: call k prints $W/case/logK and exits with $W/case/rcK; it
# drops $W/case/ipsK/* into the reports folder first (written "now", after
# the step's start); every call's arguments go to $W/case/calls.
mkdir -p "$W/bin"
cat > "$W/bin/ctest" <<'EOF'
#!/usr/bin/env bash
C="${STUB_CASE:?}"
echo "$*" >> "$C/calls"
k=$(wc -l < "$C/calls" | tr -d ' ')
[ -d "$C/ips$k" ] && cp "$C/ips$k"/* "$FASTAG_DIAG_REPORTS/" 2>/dev/null
cat "$C/log$k" 2>/dev/null
exit "$(cat "$C/rc$k" 2>/dev/null || echo 0)"
EOF
chmod +x "$W/bin/ctest"

REQ="mzpeak_roundtrip mzpeak_validate mzpeak_stream_test mzpeak_random_test bruker_cli_test thermo_cli_test gui_cli_test shipped_data_test charge_cli_test_defaults charge_cli_test_calls charge_cli_test_threads charge_cli_test_species mzqc_test mzqc_cli_test removed_options_cli_test golden_ini_cli_test macos_local_rpaths_test macos_local_share_test"
line() { printf '%3d/40 Test #%d: %s %s%s    1.00 sec\n' "$1" "$1" "$2" "$(printf '%*s' $((44 - ${#2})) '' | tr ' ' .)" "$3"; }
# passes EXCEPT...: result lines of every required test, Passed except the ones named.
passes() { local i=0 t; for t in $REQ; do i=$((i + 1)); case " $* " in *" $t "*) ;; *) line "$i" "$t" "   Passed" ;; esac; done; }
kill9() { echo "/x/_work/FASTag/FASTag/test/t.sh: line 70: $1 Killed: 9               \"\$BIN\" \"\$@\" > run.log 2>&1"; }
ips() {  # ips DIR PID KIND
  mkdir -p "$1"
  case "$3" in
    codesign) body='{"exception":{"type":"EXC_BAD_ACCESS","signal":"SIGKILL (Code Signature Invalid)"},"termination":{"namespace":"CODESIGNING","indicator":"Invalid Page"}}' ;;
    jetsam) body='{"exception":{"type":"EXC_RESOURCE","signal":"SIGKILL"},"termination":{"namespace":"JETSAM"}}' ;;
  esac
  printf '{"app_name":"FASTag"}\n%s\n' "$(echo "$body" | sed "s/^{/{\"pid\":$2,\"procName\":\"FASTag\",/")" > "$1/FASTag-$2.ips"
}
summary() { printf '\n95%% tests passed, %d tests failed out of 40\n\nThe following tests FAILED:\n' $#; for t in "$@"; do printf '\t 1 - %s (Failed)\n' "$t"; done; echo "Errors while running CTest"; }

# run CASE OS: the step as the runner runs it (bash -e), in the case's folder.
run() {
  local C="$W/$1"
  mkdir -p "$C/rep" "$C/tmp" "$C/ws"
  ln -sfn "$ROOT/.github" "$C/ws/.github"
  (cd "$C/ws" && env -i PATH="$W/bin:/usr/bin:/bin:/usr/sbin:/sbin" HOME="$C" RUNNER_OS="$2" RUNNER_TEMP="$C/tmp" \
     STUB_CASE="$C" FASTAG_DIAG_REPORTS="$C/rep" bash -e "$W/step.sh") > "$C/out" 2>&1
}
calls() { wc -l < "$W/$1/calls" | tr -d ' '; }

# 1. Linux: a failure fails, once.
C=$W/linux; mkdir -p "$C"
{ passes mzqc_cli_test; line 13 mzqc_cli_test '***Failed'; kill9 501; summary mzqc_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 501 codesign
if run linux Linux; then bad "Linux: a failure fails" "$C/out"; else [ "$(calls linux)" = 1 ] && ok "Linux: a failure fails, no re-run" || bad "Linux: no re-run" "$C/calls"; fi

# 2. macOS, a required test killed for an invalid code signature, passed on the re-run.
C=$W/codesign; mkdir -p "$C"
{ passes mzqc_cli_test; line 13 mzqc_cli_test '***Failed'; kill9 502; echo "FAIL: exit non-zero"; summary mzqc_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 502 codesign
line 1 mzqc_cli_test '   Passed' > "$C/log2"; echo 0 > "$C/rc2"
if run codesign macOS; then
  [ "$(calls codesign)" = 2 ] && [ "$(sed -n 2p "$C/calls" | sed 's/-j [0-9]*/-j N/')" = '--test-dir build --output-on-failure -j N -R ^(mzqc_cli_test)$' ] \
    && ok "macOS codesign kill: exactly that test once more, then the step passes" || bad "macOS codesign kill: the re-run's arguments" "$C/calls"
  grep -q '::warning title=Passed on the re-run' "$C/out" && grep -q '::warning title=macOS killed a test process::mzqc_cli_test: pid 502' "$C/out" \
    && ok "macOS codesign kill: the kill and the re-run are reported as warnings" || bad "macOS codesign kill: warnings" "$C/out"
else bad "macOS codesign kill: passes after the re-run" "$C/out"; fi

# 3. macOS, a codesign kill and a second, ordinary failure: no re-run.
C=$W/mixed; mkdir -p "$C"
{ passes mzqc_cli_test; line 13 mzqc_cli_test '***Failed'; kill9 503; line 30 nontryptic_cli_test '***Failed'; echo "FAIL: wrong tags"
  summary mzqc_cli_test nontryptic_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 503 codesign
if run mixed macOS; then bad "macOS, another failure beside a codesign kill: fails" "$C/out"
else [ "$(calls mixed)" = 1 ] && grep -q 'no re-run: nontryptic_cli_test failed without' "$C/out" \
  && ok "macOS, another failure beside a codesign kill: fails, no re-run" || bad "macOS mixed: no re-run" "$C/out"; fi

# 4. macOS, a kill of another kind: no re-run.
C=$W/jetsam; mkdir -p "$C"
{ passes mzqc_cli_test; line 13 mzqc_cli_test '***Failed'; kill9 504; summary mzqc_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 504 jetsam
if run jetsam macOS; then bad "macOS, a jetsam kill: fails" "$C/out"
else [ "$(calls jetsam)" = 1 ] && ok "macOS, a kill of another kind: fails, no re-run" || bad "macOS jetsam: no re-run" "$C/calls"; fi

# 5. macOS, eligible, the re-run fails again (a codesign kill again): fails, never a third call.
C=$W/again; mkdir -p "$C"
{ passes mzqc_cli_test; line 13 mzqc_cli_test '***Failed'; kill9 505; summary mzqc_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 505 codesign
{ line 1 mzqc_cli_test '***Failed'; kill9 506; summary mzqc_cli_test; } > "$C/log2"; echo 8 > "$C/rc2"
ips "$C/ips2" 506 codesign
if run again macOS; then bad "macOS, the re-run fails too: fails" "$C/out"
else [ "$(calls again)" = 2 ] && grep -q '::error::the re-run of mzqc_cli_test' "$C/out" && grep -q 'pid 506' "$C/out" \
  && ok "macOS, the re-run fails too: fails, its kill reported, no third run" || bad "macOS again" "$C/out"; fi

# 6. macOS, the re-run exits 0 but does not show the test passed: fails.
C=$W/empty; mkdir -p "$C"
{ passes mzqc_cli_test; line 13 mzqc_cli_test '***Failed'; kill9 507; summary mzqc_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 507 codesign
echo "No tests were found!!!" > "$C/log2"; echo 0 > "$C/rc2"
if run empty macOS; then bad "macOS, a re-run without the test's Passed line: fails" "$C/out"
else grep -q '::error::mzqc_cli_test did not pass on the re-run' "$C/out" && ok "macOS, a re-run without the test's Passed line: fails" || bad "macOS empty re-run" "$C/out"; fi

# 7. Nothing failed: one call, passes. 8. A required test skipped: fails (a skip is never re-run).
C=$W/green; mkdir -p "$C"; passes > "$C/log1"; echo 0 > "$C/rc1"
run green macOS && [ "$(calls green)" = 1 ] && ok "all passed: one ctest call, passes" || bad "all passed" "$C/out"
C=$W/skip; mkdir -p "$C"; { passes mzqc_cli_test; line 13 mzqc_cli_test '***Skipped'; } > "$C/log1"; echo 0 > "$C/rc1"
if run skip macOS; then bad "a skipped required test fails" "$C/out"
else [ "$(calls skip)" = 1 ] && grep -q '::error::mzqc_cli_test did not pass' "$C/out" && ok "a skipped required test fails, no re-run" || bad "skip" "$C/out"; fi

# 9. A required test skipped in the first run is not rescued by the re-run pulling it in (a fixture).
C=$W/fixture; mkdir -p "$C"
{ passes mzqc_cli_test mzpeak_roundtrip; line 1 mzpeak_roundtrip '***Skipped'; line 13 mzqc_cli_test '***Failed'; kill9 508; summary mzqc_cli_test; } > "$C/log1"; echo 8 > "$C/rc1"
ips "$C/ips1" 508 codesign
{ line 1 mzpeak_roundtrip '   Passed'; line 2 mzqc_cli_test '   Passed'; } > "$C/log2"; echo 0 > "$C/rc2"
if run fixture macOS; then bad "a required skip is not rescued by the re-run" "$C/out"
else [ "$(calls fixture)" = 2 ] && grep -q '::error::mzpeak_roundtrip did not pass' "$C/out" && ok "a required skip is not rescued by a fixture the re-run pulled in" || bad "fixture" "$C/out"; fi

echo "ctest_rerun_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
