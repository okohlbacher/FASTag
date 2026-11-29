#!/usr/bin/env bash
# 1.16.6 atomic outputs (src/OutputGuard.h, FASTag::Outputs): every file a
# run writes goes to a temporary file beside it and is renamed onto its name
# only when the whole run succeeded. Against the real binary:
#   (a) a run over the outputs of an earlier one replaces every output (a
#       rename over an existing file, MoveFileExW on Windows) and leaves no
#       temporary file; a second identical run gives identical bytes
#   (b) a run that fails after its outputs were opened (a corrupt -taxdb,
#       read after the tagging loop) leaves every earlier output unchanged
#       and no temporary file, with the exit code of 1.16.5
#   (c) SIGTERM and SIGINT with every output written and staged
#       (FASTAG_TEST_HOLD_BEFORE_COMMIT): the earlier outputs unchanged, no
#       temporary file, the process ended by the signal (not on Windows)
#   (d) -search_config_out names the final -fasta_out; no output names a
#       temporary file
#   (e) a rename that fails during the commit (FASTAG_TEST_FAIL_RENAME, on
#       the last output, -out): every output renamed before it is put back,
#       no temporary or backup file, exit 5 (CANNOT_WRITE_OUTPUT_FILE)
#   (f) -write_ini and -write_ctd over existing files: replaced, nothing left
#   (g) an exit code that reports a finding after every output was written
#       (-out_spectra with no tagged spectrum: 13) still commits the outputs
#       and removes the stale -out_spectra of an earlier run
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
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
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-atomic.XXXXXX") || exit 1
trap 'chmod -R u+w "$TMP" 2>/dev/null; rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
WINDOWS=0
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) WINDOWS=1 ;; esac

# leftovers DIR: the temporary and backup files of FASTag::Outputs in DIR.
leftovers() { ls -A "$1" | grep -E '^\..*\.fastag-(tmp|bak)-|^\.fastag-tmp-' ; }
no_leftovers() { local l; l=$(leftovers "$1"); [ -z "$l" ] || fail "$2: temporary files left: $l"; }
# sums DIR: one line per regular file (name and checksum), sorted.
sums() { ( cd "$1" && for f in $(ls -A | sort); do [ -f "$f" ] && echo "$f $(cksum < "$f")"; done ); }

# A two-taxon index for -species (as test/baseline_identity_test.sh builds it).
mkdir -p "$TMP/prot"
cp "$DB" "$TMP/prot/562.fasta"
awk '/^>/ { if (s != "") print s; print $0 "_rev"; s = ""; next } { s = s $0 } END { if (s != "") print s }' "$DB" \
  | awk '/^>/ { print; next } { r = ""; for (i = length($0); i > 0; --i) r = r substr($0, i, 1); print r }' \
  > "$TMP/prot/9606.fasta"
"$BUILDTAXDB" "$TMP/prot" "$TMP/fixture.taxdb" 7 > "$TMP/buildtaxdb.log" 2>&1 \
  || { cat "$TMP/buildtaxdb.log" >&2; fail "buildtaxdb"; }
printf 'not an index\n' > "$TMP/corrupt.taxdb"

TOL=(-fragment_tolerance 0.5 -fragment_tolerance_unit Da -threads 2)
# Every output a tagging run writes, relative to the run's folder.
OUTS=(-out t.tsv -recon_fasta "$DB" -recon_out r.tsv -delta_out d.tsv -massgap_out m.tsv -digest_out dg.tsv
      -label_out l.tsv -glyco -recon_id_out ids.idXML -out_spectra s.mzML -census -qc_out qc.tsv
      -check_header_charge warn -check_header_out ch.tsv -species -species_out sp.tsv
      -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp"
      -shortlist_out sl.tsv -fasta_out red.fasta -search_config_out sage.json -tag_length 4)
# run DIR TAXDB [ENV...]: one run in DIR; its exit code in $rc.
run() {
  local d=$1 taxdb=$2; shift 2
  mkdir -p "$d"
  ( cd "$d" && env "$@" "$BIN" -in "$IN" "${OUTS[@]}" -taxdb "$taxdb" "${TOL[@]}" > run.log 2>&1 )
  rc=$?
}
EXPECTED="t.tsv r.tsv d.tsv m.tsv dg.tsv l.tsv t.glyco.tsv ids.idXML s.mzML t.census.tsv t.census_summary.tsv qc.tsv ch.tsv sp.tsv sl.tsv red.fasta sage.json"

# ---- (a) a first run, then one over its outputs ----
R="$TMP/run"
run "$R" "$TMP/fixture.taxdb" FASTAG_UNUSED=1
[ "$rc" = 0 ] || { cat "$R/run.log" >&2; fail "(a) first run exit $rc"; }
for f in $EXPECTED; do [ -s "$R/$f" ] || fail "(a) $f not written"; done
no_leftovers "$R" "(a) first run"
mkdir -p "$TMP/first"
for f in $EXPECTED; do cp "$R/$f" "$TMP/first/$f"; done
before=$(sums "$R" | grep -v run.log)
run "$R" "$TMP/fixture.taxdb" FASTAG_UNUSED=1
[ "$rc" = 0 ] || { cat "$R/run.log" >&2; fail "(a) second run exit $rc"; }
no_leftovers "$R" "(a) second run"
# The tag table and the reports carry no date: identical bytes. idXML and
# mzML carry the run's date and random ids, so they only have to be there.
for f in $EXPECTED; do
  case "$f" in ids.idXML|s.mzML) [ -s "$R/$f" ] || fail "(a) $f missing after the second run" ;;
    *) cmp -s "$R/$f" "$TMP/first/$f" || fail "(a) $f differs between two identical runs" ;; esac
done

# ---- (d) final paths inside the outputs ----
grep -q "$(basename "$R")/red.fasta\|red.fasta" "$R/sage.json" || fail "(d) sage.json does not name red.fasta"
grep -rl 'fastag-tmp\|fastag-bak' "$R" | grep -v run.log && fail "(d) an output names a temporary file"
mkdir -p "$TMP/abs"
( cd "$TMP/abs" && "$BIN" -in "$IN" -recon_fasta "$DB" -out "$TMP/abs/t.tsv" -fasta_out "$TMP/abs/red.fasta" \
    -search_config_out "$TMP/abs/comet.params" -search_engine comet -tag_length 4 "${TOL[@]}" > run.log 2>&1 ) \
  || { cat "$TMP/abs/run.log" >&2; fail "(d) comet run"; }
grep -q "^database_name = $TMP/abs/red.fasta" "$TMP/abs/comet.params" \
  || { grep database_name "$TMP/abs/comet.params" >&2; fail "(d) comet.params does not name the final -fasta_out"; }
no_leftovers "$TMP/abs" "(d)"

# ---- (b) a run that fails after its outputs were opened ----
before=$(sums "$R" | grep -v run.log)
run "$R" "$TMP/corrupt.taxdb" FASTAG_UNUSED=1
[ "$rc" = 3 ] || { cat "$R/run.log" >&2; fail "(b) a corrupt -taxdb exited $rc, not 3 (INPUT_FILE_CORRUPT)"; }
grep -q "Failed to load -taxdb" "$R/run.log" || fail "(b) no -taxdb message"
[ "$(sums "$R" | grep -v run.log)" = "$before" ] || fail "(b) a failed run changed an earlier output"
no_leftovers "$R" "(b) failed run"
# ...and into a folder without earlier outputs: nothing at all.
run "$TMP/fresh" "$TMP/corrupt.taxdb" FASTAG_UNUSED=1
[ "$rc" = 3 ] || fail "(b) fresh folder exit $rc"
[ "$(ls -A "$TMP/fresh")" = run.log ] || fail "(b) a failed run left files: $(ls -A "$TMP/fresh" | tr '\n' ' ')"

# ---- (e) a rename that fails during the commit ----
run "$R" "$TMP/fixture.taxdb" FASTAG_TEST_FAIL_RENAME=t.tsv
[ "$rc" = 5 ] || { cat "$R/run.log" >&2; fail "(e) a failed rename exited $rc, not 5"; }
grep -q "No output of this run was kept; the earlier files are back in place" "$R/run.log" \
  || { cat "$R/run.log" >&2; fail "(e) no rollback message"; }
[ "$(sums "$R" | grep -v run.log)" = "$before" ] || fail "(e) a failed commit changed an earlier output"
no_leftovers "$R" "(e) failed commit"
# A new output (no earlier file) renamed before the failure is removed again.
rm -f "$R/qc.tsv"
before_noqc=$(sums "$R" | grep -v run.log)
run "$R" "$TMP/fixture.taxdb" FASTAG_TEST_FAIL_RENAME=t.tsv
[ "$rc" = 5 ] || fail "(e) second failed rename exited $rc"
[ ! -e "$R/qc.tsv" ] || fail "(e) a new output of a failed commit was kept"
[ "$(sums "$R" | grep -v run.log)" = "$before_noqc" ] || fail "(e) a failed commit changed an earlier output (new qc)"
no_leftovers "$R" "(e) failed commit, new output"

# ---- (c) SIGTERM and SIGINT with every output staged ----
if [ "$WINDOWS" = 0 ]; then
  set -m  # background jobs get SIGINT live (not ignored) in their own group
  run "$R" "$TMP/fixture.taxdb" FASTAG_UNUSED=1  # qc.tsv back
  before=$(sums "$R" | grep -v run.log)
  for sig in TERM INT; do
    ( cd "$R" && exec env FASTAG_TEST_HOLD_BEFORE_COMMIT=60 "$BIN" -in "$IN" "${OUTS[@]}" -taxdb "$TMP/fixture.taxdb" \
        "${TOL[@]}" > "$TMP/sig.log" 2>&1 ) &
    pid=$!
    for _ in $(seq 1 600); do grep -q "FASTAG_TEST hold_before_commit" "$TMP/sig.log" 2>/dev/null && break; sleep 0.1; done
    grep -q "FASTAG_TEST hold_before_commit" "$TMP/sig.log" || { kill -KILL $pid; cat "$TMP/sig.log" >&2; fail "(c) the run never reached the commit"; }
    [ -n "$(leftovers "$R")" ] || fail "(c) no temporary file while staged"
    kill -$sig $pid
    wait $pid
    st=$?
    want=$((128 + $(kill -l $sig)))
    [ "$st" = "$want" ] || { cat "$TMP/sig.log" >&2; fail "(c) SIG$sig: exit status $st, not $want"; }
    [ "$(sums "$R" | grep -v run.log)" = "$before" ] || fail "(c) SIG$sig changed an earlier output"
    no_leftovers "$R" "(c) SIG$sig"
  done
  set +m
fi

# ---- (f) -write_ini and -write_ctd over existing files ----
mkdir -p "$TMP/ini"
printf 'old\n' > "$TMP/ini/f.ini"
"$BIN" -write_ini "$TMP/ini/f.ini" > "$TMP/ini/log" 2>&1 || { cat "$TMP/ini/log" >&2; fail "(f) -write_ini"; }
grep -q '<PARAMETERS' "$TMP/ini/f.ini" || fail "(f) -write_ini did not replace the file"
printf 'old\n' > "$TMP/ini/FASTag.ctd"
"$BIN" -write_ctd "$TMP/ini" > "$TMP/ini/log" 2>&1 || { cat "$TMP/ini/log" >&2; fail "(f) -write_ctd"; }
grep -q '<tool ' "$TMP/ini/FASTag.ctd" || fail "(f) -write_ctd did not replace FASTag.ctd"
no_leftovers "$TMP/ini" "(f)"

# ---- (g) a finding exit code still commits ----
mkdir -p "$TMP/g"
printf 'stale\n' > "$TMP/g/s.mzML"
printf 'old\n' > "$TMP/g/t.tsv"
( cd "$TMP/g" && "$BIN" -in "$IN" -out t.tsv -out_spectra s.mzML -max_evalue 1e-300 "${TOL[@]}" > run.log 2>&1 )
rc=$?
[ "$rc" = 13 ] || { cat "$TMP/g/run.log" >&2; fail "(g) no tagged spectrum exited $rc, not 13 (UNEXPECTED_RESULT)"; }
[ ! -e "$TMP/g/s.mzML" ] || fail "(g) the stale -out_spectra was not removed"
grep -q '^spectrum' "$TMP/g/t.tsv" || fail "(g) the tag table of a finding exit was not committed"
no_leftovers "$TMP/g" "(g)"

echo "atomic_outputs_cli_test: all checks passed"
