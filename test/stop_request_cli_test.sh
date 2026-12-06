#!/usr/bin/env bash
# The app's Cancel (#173): the stop request the CLI acts on. Elsewhere it is
# SIGTERM; on Windows, where no SIGTERM can be sent to a program without a
# console, the event FASTAG_STOP_EVENT names (src/OutputGuard.h). Both must
# end a run the same way, so every check runs on both:
#   (a) a request before the commit (every output written and staged,
#       FASTAG_TEST_HOLD_BEFORE_COMMIT): exit 143, every earlier output
#       unchanged, no temporary file left, well within the app's grace (10 s)
#   (b) a request during the commit, after several renames
#       (FASTAG_TEST_STOP_AT_RENAME=sp.tsv; -out is renamed last): rolled
#       back, exit 143, every earlier output unchanged, nothing left: never a
#       mix of old and new outputs
#   (c) a request right after the commit (FASTAG_TEST_STOP_AFTER_COMMIT): the
#       run has succeeded, exit 0, every output new, nothing left
# Windows only:
#   (d) a request made before the CLI starts watching (the event already set
#       when it opens it): exit 143, nothing written; and the CLI tells the
#       app it listens and that it is stopping (<name>-listening and
#       <name>-stopping are set)
#   (e) an event name that cannot be opened: a warning, the run goes on (0)
#   (f) a request inside TOPPBase's read of an output option
#       (FASTAG_TEST_STOP_IN_OPTION_READ=out), where OpenMS creates and
#       removes a writable probe (.<date>_<time>_<pid>_<n>.omswt): the watcher
#       waits for the read to end (the hook's line is written), exit 143, and
#       nothing is left, the probe included (it once was: (d), 1.21.0)
#   (g) a request during a -write_ini export (TOPPBase's own path check):
#       held the same way, exit 143, nothing left
# The test hooks are live only with FASTAG_TEST_HOOKS=1.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C
BIN="$1"
BUILDTAXDB="$2"
IN="$3"       # test/fixtures/Ecoli_MS2_small.mzML
DB="$4"       # test/fixtures/Ecoli_MS2_small.fasta
DATA="$5"     # data/digest
TAXDIR="$6"   # data/taxonomy

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
export FASTAG_DIGEST_DIR="$DATA"
export FASTAG_TEST_HOOKS=1
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-stop.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
WINDOWS=0
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) WINDOWS=1 ;; esac

leftovers() { ls -A "$1" | grep -E '^\..*\.fastag-(tmp|bak)-|^\.fastag-tmp-' ; }
no_leftovers() { local l; l=$(leftovers "$1"); [ -z "$l" ] || fail "$2: temporary files left: $l"; }
sums() { ( cd "$1" && for f in $(ls -A | sort); do [ -f "$f" ] && echo "$f $(cksum < "$f")"; done ); }

# The event of one run (Windows); SIGTERM elsewhere.
EVENT="Local\\fastag-stop-test-$$-$RANDOM"
# request_stop PID: what the app's Cancel sends first.
request_stop() {
  if [ "$WINDOWS" = 1 ]; then
    powershell.exe -NoProfile -NonInteractive -Command \
      "[System.Threading.EventWaitHandle]::OpenExisting('$EVENT').Set() | Out-Null" \
      || fail "cannot set the stop event $EVENT"
  else
    kill -TERM "$1"
  fi
}

mkdir -p "$TMP/prot"
cp "$DB" "$TMP/prot/562.fasta"
awk '/^>/ { if (s != "") print s; print $0 "_rev"; s = ""; next } { s = s $0 } END { if (s != "") print s }' "$DB" \
  | awk '/^>/ { print; next } { r = ""; for (i = length($0); i > 0; --i) r = r substr($0, i, 1); print r }' \
  > "$TMP/prot/9606.fasta"
"$BUILDTAXDB" "$TMP/prot" "$TMP/fixture.taxdb" 7 > "$TMP/buildtaxdb.log" 2>&1 \
  || { cat "$TMP/buildtaxdb.log" >&2; fail "buildtaxdb"; }

TOL=(-fragment_tolerance 0.5 -fragment_tolerance_unit Da -threads 2)
OUTS=(-out t.tsv -recon_fasta "$DB" -recon_out r.tsv -delta_out d.tsv -digest_out dg.tsv -qc_out qc.tsv
      -species_out sp.tsv -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp"
      -taxdb "$TMP/fixture.taxdb" -shortlist_out sl.tsv -tag_length 4)
# (1.21: -preset db_reduction is the shortlist recipe this run had by default until 1.20; its -extension 6 lets
# the 4-mers reach the index k of 7)
OUTS+=(-preset db_reduction)
EXPECTED="t.tsv r.tsv d.tsv dg.tsv qc.tsv sp.tsv sl.tsv"
# run DIR [ENV...]: one run in DIR; its exit code in $rc.
run() {
  local d=$1; shift
  mkdir -p "$d"
  ( cd "$d" && env "$@" "$BIN" -in "$IN" "${OUTS[@]}" "${TOL[@]}" > run.log 2>&1 )
  rc=$?
}

R="$TMP/run"
run "$R" FASTAG_STOP_EVENT="$EVENT"
[ "$rc" = 0 ] || { cat "$R/run.log" >&2; fail "first run exit $rc"; }
for f in $EXPECTED; do [ -s "$R/$f" ] || fail "$f not written"; done
no_leftovers "$R" "first run"
# Earlier outputs that differ from what a run writes: a run that keeps them
# is told from one that replaced them.
for f in $EXPECTED; do printf 'earlier %s\n' "$f" > "$R/$f"; done
before=$(sums "$R" | grep -v run.log)

# ---- (a) before the commit ----
( cd "$R" && exec env FASTAG_STOP_EVENT="$EVENT" FASTAG_TEST_HOLD_BEFORE_COMMIT=300 "$BIN" -in "$IN" "${OUTS[@]}" \
    "${TOL[@]}" > "$TMP/a.log" 2>&1 ) &
pid=$!
for _ in $(seq 1 600); do grep -q "FASTAG_TEST hold_before_commit" "$TMP/a.log" 2>/dev/null && break; sleep 0.1; done
grep -q "FASTAG_TEST hold_before_commit" "$TMP/a.log" || { kill -KILL $pid; cat "$TMP/a.log" >&2; fail "(a) the run never reached the commit"; }
[ -n "$(leftovers "$R")" ] || fail "(a) no temporary file while staged"
t0=$(date +%s)
request_stop $pid
wait $pid
st=$?
took=$(( $(date +%s) - t0 ))
[ "$st" = 143 ] || { cat "$TMP/a.log" >&2; fail "(a) a stop before the commit: exit $st, not 143"; }
[ "$took" -lt 10 ] || fail "(a) the run took ${took} s to stop (the app's grace is 10 s)"
[ "$(sums "$R" | grep -v run.log)" = "$before" ] || fail "(a) a stop before the commit changed an earlier output"
no_leftovers "$R" "(a)"
if [ "$WINDOWS" = 1 ]; then
  grep -q "Stopped on request" "$TMP/a.log" || { cat "$TMP/a.log" >&2; fail "(a) no stop message"; }
fi

# ---- (b) during the commit ----
EVENT="Local\\fastag-stop-test-$$-$RANDOM"
run "$R" FASTAG_STOP_EVENT="$EVENT" FASTAG_TEST_STOP_AT_RENAME=sp.tsv
[ "$rc" = 143 ] || { cat "$R/run.log" >&2; fail "(b) a stop during the commit: exit $rc, not 143"; }
[ "$(sums "$R" | grep -v run.log)" = "$before" ] || fail "(b) a stop during the commit left a mix of old and new outputs"
no_leftovers "$R" "(b)"
if [ "$WINDOWS" = 1 ]; then
  grep -q "Interrupted by a stop request while renaming the outputs" "$R/run.log" \
    || { cat "$R/run.log" >&2; fail "(b) no rollback message"; }
fi

# ---- (c) after the commit ----
EVENT="Local\\fastag-stop-test-$$-$RANDOM"
run "$R" FASTAG_STOP_EVENT="$EVENT" FASTAG_TEST_STOP_AFTER_COMMIT=1
[ "$rc" = 0 ] || { cat "$R/run.log" >&2; fail "(c) a stop after the commit ended a committed run with $rc, not 0"; }
for f in $EXPECTED; do
  [ -s "$R/$f" ] && [ "$(cat "$R/$f")" != "earlier $f" ] || fail "(c) $f is not the committed one"
done
no_leftovers "$R" "(c)"
if [ "$WINDOWS" = 1 ]; then
  grep -q "FASTAG_TEST stop_after_commit left the committed run" "$R/run.log" \
    || { cat "$R/run.log" >&2; fail "(c) the watcher did not see the request"; }
fi

if [ "$WINDOWS" = 1 ]; then
  # ---- (d) a request made before the CLI watches; the listening event ----
  F="$TMP/early"
  mkdir -p "$F"
  cat > "$TMP/early.ps1" <<'PS'
$ErrorActionPreference = 'Stop'
$stop = New-Object System.Threading.EventWaitHandle($true, [System.Threading.EventResetMode]::ManualReset, $env:FT_EVENT)
$listening = New-Object System.Threading.EventWaitHandle($false, [System.Threading.EventResetMode]::ManualReset, "$($env:FT_EVENT)-listening")
$stopping = New-Object System.Threading.EventWaitHandle($false, [System.Threading.EventResetMode]::ManualReset, "$($env:FT_EVENT)-stopping")
$env:FASTAG_STOP_EVENT = $env:FT_EVENT
# Process.Start, not Start-Process: Windows PowerShell's Start-Process (with a redirect) closes the handle
# CreateProcess returned and hands back Process.GetProcessById(pid), so a CLI that ends before the handle is
# reopened ($p.Handle) loses its exit code, and ExitCode reads $null: an empty "exit=" (windows.yml runs
# 47291047830 and, with the handle cached at once, 47682111844). This CLI ends within milliseconds (TerminateProcess
# from its watcher, the request already set). Process.Start keeps CreateProcess's own handle, so ExitCode is there.
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $env:FT_BIN
$psi.Arguments = "-in `"$env:FT_IN`" -out t.tsv -qc_out qc.tsv"
$psi.WorkingDirectory = $env:FT_DIR
$psi.UseShellExecute = $false
$psi.RedirectStandardError = $true
$p = [System.Diagnostics.Process]::Start($psi)
$err = $p.StandardError.ReadToEnd()
$p.WaitForExit()
[System.IO.File]::WriteAllText((Join-Path $env:FT_DIR 'run.log'), $err)
"exit=$($p.ExitCode) listening=$($listening.WaitOne(0)) stopping=$($stopping.WaitOne(0))"
$stop.Dispose(); $listening.Dispose(); $stopping.Dispose()
PS
  out=$(FT_EVENT="Local\\fastag-stop-test-$$-$RANDOM" FT_BIN="$(cygpath -w "$BIN")" FT_IN="$(cygpath -w "$IN")" \
        FT_DIR="$(cygpath -w "$F")" powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$(cygpath -w "$TMP/early.ps1")" | tr -d '\r' | grep '^exit=')
  [ "$out" = "exit=143 listening=True stopping=True" ] || { cat "$F/run.log" >&2; fail "(d) a request made before the run: '$out'"; }
  [ "$(ls -A "$F")" = run.log ] || fail "(d) a run stopped before it began left files: $(ls -A "$F" | tr '\n' ' ')"

  # ---- (e) an event that cannot be opened: the run goes on ----
  run "$TMP/bad" 'FASTAG_STOP_EVENT=NoSuchNamespace\fastag-stop'
  [ "$rc" = 0 ] || { cat "$TMP/bad/run.log" >&2; fail "(e) an unusable stop event failed the run ($rc)"; }
  grep -q "cannot watch the stop request" "$TMP/bad/run.log" || { cat "$TMP/bad/run.log" >&2; fail "(e) no warning"; }

  # ---- (f) a request inside an output option's read (OpenMS's writable probe) ----
  EVENT="Local\\fastag-stop-test-$$-$RANDOM"
  F="$TMP/inread"
  run "$F" FASTAG_STOP_EVENT="$EVENT" FASTAG_TEST_STOP_IN_OPTION_READ=out
  [ "$rc" = 143 ] || { cat "$F/run.log" >&2; fail "(f) a stop inside an option read: exit $rc, not 143"; }
  grep -q "FASTAG_TEST stop_in_option_read held" "$F/run.log" \
    || { cat "$F/run.log" >&2; fail "(f) the watcher ended the run inside an option read"; }
  [ "$(ls -A "$F")" = run.log ] || fail "(f) a stop inside an option read left files: $(ls -A "$F" | tr '\n' ' ')"

  # ---- (g) a request during a -write_ini export (TOPPBase checks that path itself) ----
  EVENT="Local\\fastag-stop-test-$$-$RANDOM"
  F="$TMP/export"
  mkdir -p "$F"
  ( cd "$F" && env FASTAG_STOP_EVENT="$EVENT" FASTAG_TEST_STOP_IN_OPTION_READ=-write_ini "$BIN" -write_ini x.ini > run.log 2>&1 )
  rc=$?
  [ "$rc" = 143 ] || { cat "$F/run.log" >&2; fail "(g) a stop during an export: exit $rc, not 143"; }
  grep -q "FASTAG_TEST stop_in_option_read held" "$F/run.log" \
    || { cat "$F/run.log" >&2; fail "(g) the watcher ended the run inside the export"; }
  [ "$(ls -A "$F")" = run.log ] || fail "(g) a stop during an export left files: $(ls -A "$F" | tr '\n' ' ')"
fi

echo "stop_request_cli_test: all checks passed"
