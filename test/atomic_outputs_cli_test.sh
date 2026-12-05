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
#   (f) -write_ini and -write_ctd over existing files: replaced, nothing
#       left; --help with -write_ini leaves the existing INI untouched
#   (g) exit 13 runs keep none of their outputs and touch no earlier file:
#       -out_spectra with no tagged spectrum (the stale -out_spectra stays)
#       and an -entrapment_fasta whose key space is the target's
#   (h) a signal during the commit's renames (FASTAG_TEST_SIGNAL_AT_RENAME):
#       rolled back, the process ended by SIGTERM (not on Windows)
#   (i) a writable output in a read-only folder: no temporary file possible,
#       so the run fails (5) and the file is untouched (not on Windows)
# The test hooks are live only with FASTAG_TEST_HOOKS=1.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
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
      -label_out l.tsv -glyco_out auto -recon_id_out ids.idXML -out_spectra s.mzML -census_out auto -qc_out qc.tsv
      -check_header_charge warn -check_header_out ch.tsv -species_out sp.tsv
      -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp"
      -shortlist_out sl.tsv -fasta_out red.fasta -search_config_out sage.json -tag_length 4)
# (1.21: -preset db_reduction is the shortlist recipe these runs had by default until 1.20; its -extension 6 lets
# the 4-mers reach the index k of 7)
OUTS+=(-preset db_reduction)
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
# The final path (on Windows FASTag spells it natively, so only its end is compared).
grep -q "^database_name = .*abs[/\\]red\.fasta" "$TMP/abs/comet.params" \
  || { grep database_name "$TMP/abs/comet.params" >&2; fail "(d) comet.params does not name the final -fasta_out"; }
grep -q 'fastag-tmp' "$TMP/abs/comet.params" && fail "(d) comet.params names a temporary file"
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

# ---- (l) a rename that took effect but reported an error (NFS) ----
# The earlier file comes back, as after any failed rename (decision 17: the
# check after symlink_status must count ENOENT as "gone").
printf 'earlier qc\n' > "$R/qc.tsv"
before_l=$(sums "$R" | grep -v run.log)
run "$R" "$TMP/fixture.taxdb" FASTAG_TEST_RENAME_TOOK_EFFECT=qc.tsv
[ "$rc" = 5 ] || { cat "$R/run.log" >&2; fail "(l) a rename that took effect but failed exited $rc, not 5"; }
[ "$(cat "$R/qc.tsv")" = "earlier qc" ] || fail "(l) the earlier qc.tsv was not put back after a rename that took effect"
[ "$(sums "$R" | grep -v run.log)" = "$before_l" ] || fail "(l) a failed commit changed an earlier output"
no_leftovers "$R" "(l)"

# ---- (k) a SIGTERM right after the commit: the run succeeded (exit 0) ----
if [ "$WINDOWS" = 0 ]; then
  run "$R" "$TMP/fixture.taxdb" FASTAG_TEST_SIGNAL_AFTER_COMMIT=1
  [ "$rc" = 0 ] || { cat "$R/run.log" >&2; fail "(k) a SIGTERM after the commit ended a committed run with $rc, not 0"; }
  [ -s "$R/qc.tsv" ] && [ "$(cat "$R/qc.tsv")" != "earlier qc" ] || fail "(k) the committed qc.tsv is not the new one"
  no_leftovers "$R" "(k)"
fi

# ---- (c) SIGTERM and SIGINT with every output staged ----
if [ "$WINDOWS" = 0 ]; then
  set -m  # background jobs get SIGINT live (not ignored) in their own group
  run "$R" "$TMP/fixture.taxdb" FASTAG_UNUSED=1  # qc.tsv back
  before=$(sums "$R" | grep -v run.log)
  for sig in TERM INT; do
    ( cd "$R" && exec env FASTAG_TEST_HOLD_BEFORE_COMMIT=300 "$BIN" -in "$IN" "${OUTS[@]}" -taxdb "$TMP/fixture.taxdb" \
        "${TOL[@]}" > "$TMP/sig-$sig.log" 2>&1 ) &
    pid=$!
    for _ in $(seq 1 600); do grep -q "FASTAG_TEST hold_before_commit" "$TMP/sig-$sig.log" 2>/dev/null && break; sleep 0.1; done
    grep -q "FASTAG_TEST hold_before_commit" "$TMP/sig-$sig.log" || { kill -KILL $pid; cat "$TMP/sig-$sig.log" >&2; fail "(c) the run never reached the commit"; }
    [ -n "$(leftovers "$R")" ] || fail "(c) no temporary file while staged"
    kill -$sig $pid
    wait $pid
    st=$?
    want=$((128 + $(kill -l $sig)))
    [ "$st" = "$want" ] || { cat "$TMP/sig-$sig.log" >&2; fail "(c) SIG$sig: exit status $st, not $want"; }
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

# ---- (j) mzPeak -out_spectra: through a temporary folder, never to a device ----
# (only with an OpenMS built with mzPeak: a build without it says so)
MZPEAK=1
mkdir -p "$TMP/mp"
( cd "$TMP/mp" && "$BIN" -in "$IN" -out t.tsv -out_spectra s.mzpeak "${TOL[@]}" > run.log 2>&1 ); rc=$?
if grep -q "This build has no mzPeak support" "$TMP/mp/run.log"; then
  MZPEAK=0
else
  [ "$rc" = 0 ] || { cat "$TMP/mp/run.log" >&2; fail "(j) mzPeak run"; }
  [ -s "$TMP/mp/s.mzpeak" ] || fail "(j) no mzPeak archive"
fi
no_leftovers "$TMP/mp" "(j) mzPeak"
if [ "$MZPEAK" = 1 ] && [ "$WINDOWS" = 0 ]; then
  ln -s /dev/null "$TMP/mp/null.mzpeak"
  ( cd "$TMP/mp" && "$BIN" -in "$IN" -out t2.tsv -out_spectra null.mzpeak "${TOL[@]}" > run2.log 2>&1 ); rc=$?
  [ "$rc" = 5 ] && [ -L "$TMP/mp/null.mzpeak" ] && [ ! -e "$TMP/mp/t2.tsv" ] \
    || { cat "$TMP/mp/run2.log" >&2; fail "(j) mzPeak onto a device link: rc $rc, or the link was replaced"; }
  no_leftovers "$TMP/mp" "(j) mzPeak onto a device"
fi

# FASTAG_SPECIES_DUMP naming -out_spectra: the second writer is refused, the
# earlier file untouched.
mkdir -p "$TMP/dc"; printf 'old\n' > "$TMP/dc/s.mzML"
( cd "$TMP/dc" && FASTAG_SPECIES_DUMP="$TMP/dc/s.mzML" "$BIN" -in "$IN" -out t.tsv -out_spectra "$TMP/dc/s.mzML" -species_out auto \
    -taxdb "$TMP/fixture.taxdb" -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp" -tag_length 7 \
    "${TOL[@]}" > run.log 2>&1 ); rc=$?
[ "$rc" = 5 ] && grep -q "is written twice" "$TMP/dc/run.log" && [ "$(cat "$TMP/dc/s.mzML")" = old ] || { cat "$TMP/dc/run.log" >&2; fail "(j2) a dump on -out_spectra: rc $rc or the file was touched"; }
# ...also by another spelling of the same file
( cd "$TMP/dc" && FASTAG_SPECIES_DUMP=./s.mzML "$BIN" -in "$IN" -out t.tsv -out_spectra "$TMP/dc/s.mzML" -species_out auto \
    -taxdb "$TMP/fixture.taxdb" -taxonomy_nodes "$TAXDIR/nodes.dmp" -taxonomy_names "$TAXDIR/names.dmp" -tag_length 7 \
    "${TOL[@]}" > run2.log 2>&1 ); rc=$?
[ "$rc" = 5 ] && [ "$(cat "$TMP/dc/s.mzML")" = old ] || { cat "$TMP/dc/run2.log" >&2; fail "(j2) a dump on -out_spectra by another spelling: rc $rc or the file was touched"; }
no_leftovers "$TMP/dc" "(j2)"

# ---- (f2) --help with -write_ini: nothing written, the INI untouched ----
printf 'keep\n' > "$TMP/ini/k.ini"
"$BIN" --help -write_ini "$TMP/ini/k.ini" > "$TMP/ini/log" 2>&1 || fail "(f2) --help -write_ini: exit non-zero"
[ "$(cat "$TMP/ini/k.ini")" = keep ] || fail "(f2) --help -write_ini replaced the INI"
# a value TOPPBase reads as a value although it starts with '-'
( cd "$TMP/ini" && "$BIN" -write_ini -_dash.ini > log 2>&1 ) || fail "(f2) -write_ini -_dash.ini"
grep -q '<PARAMETERS' "$TMP/ini/-_dash.ini" || fail "(f2) -write_ini -_dash.ini not written"
no_leftovers "$TMP/ini" "(f2)"

# ---- (g) exit 13 runs keep nothing and touch no earlier file ----
mkdir -p "$TMP/g"
printf 'stale\n' > "$TMP/g/s.mzML"
printf 'old\n' > "$TMP/g/t.tsv"
( cd "$TMP/g" && "$BIN" -in "$IN" -out t.tsv -out_spectra s.mzML -max_evalue 1e-300 "${TOL[@]}" > run.log 2>&1 )
rc=$?
[ "$rc" = 13 ] || { cat "$TMP/g/run.log" >&2; fail "(g) no tagged spectrum exited $rc, not 13 (UNEXPECTED_RESULT)"; }
[ "$(cat "$TMP/g/s.mzML")" = stale ] || fail "(g) the earlier -out_spectra was touched by an exit-13 run"
[ "$(cat "$TMP/g/t.tsv")" = old ] || fail "(g) the earlier tag table was replaced by an exit-13 run"
no_leftovers "$TMP/g" "(g) no tagged spectrum"
printf 'old\n' > "$TMP/g/e.tsv"
( cd "$TMP/g" && "$BIN" -in "$IN" -out e.tsv -fasta "$DB" -entrapment_fasta "$DB" -recon_fasta "$DB" -recon_out er.tsv \
    -tag_length 4 "${TOL[@]}" > run2.log 2>&1 )
rc=$?
[ "$rc" = 13 ] || { cat "$TMP/g/run2.log" >&2; fail "(g) an entrapment refusal exited $rc, not 13"; }
grep -q "q_db cannot be calibrated" "$TMP/g/run2.log" || fail "(g) no entrapment refusal message"
[ "$(cat "$TMP/g/e.tsv")" = old ] || fail "(g) the earlier tag table was replaced by an entrapment refusal"
[ ! -e "$TMP/g/er.tsv" ] || fail "(g) an entrapment refusal wrote -recon_out"
no_leftovers "$TMP/g" "(g) entrapment refusal"

if [ "$WINDOWS" = 0 ]; then
  # ---- (h) a signal during the commit's renames (after several renames:
  # sp.tsv is staged late, -out is renamed last) ----
  before=$(sums "$R" | grep -v run.log)
  run "$R" "$TMP/fixture.taxdb" FASTAG_TEST_SIGNAL_AT_RENAME=sp.tsv
  [ "$rc" = 143 ] || { cat "$R/run.log" >&2; fail "(h) a signal in the commit: exit $rc, not 143"; }
  [ "$(sums "$R" | grep -v run.log)" = "$before" ] || fail "(h) a signal in the commit changed an earlier output"
  no_leftovers "$R" "(h)"
  # ---- (i) a writable output in a read-only folder ----
  if [ "$(id -u)" != 0 ]; then
    mkdir -p "$TMP/ro"; printf 'old\n' > "$TMP/ro/t.tsv"; chmod 555 "$TMP/ro"
    "$BIN" -in "$IN" -out "$TMP/ro/t.tsv" "${TOL[@]}" > "$TMP/ro.log" 2>&1
    rc=$?; chmod 755 "$TMP/ro"
    [ "$rc" = 5 ] || { cat "$TMP/ro.log" >&2; fail "(i) a read-only folder exited $rc, not 5"; }
    grep -q "cannot create a temporary file in" "$TMP/ro.log" || fail "(i) no message for the read-only folder"
    [ "$(cat "$TMP/ro/t.tsv")" = old ] || fail "(i) the file in a read-only folder was touched"
    no_leftovers "$TMP/ro" "(i)"
    # the same for the OpenMS writers: -recon_id_out, -out_spectra (mzML), -write_ini
    chmod 755 "$TMP/ro"; printf 'old ids\n' > "$TMP/ro/ids.idXML"; printf 'old\n' > "$TMP/ro/s.mzML"
    cp "$R/s.mzML" "$TMP/ro/s.mzML"; printf 'old ini\n' > "$TMP/ro/f.ini"; chmod 555 "$TMP/ro"
    mkdir -p "$TMP/rw"
    "$BIN" -in "$IN" -out "$TMP/rw/t.tsv" -recon_fasta "$DB" -recon_out "$TMP/rw/r.tsv" -recon_id_out "$TMP/ro/ids.idXML" \
      -tag_length 4 "${TOL[@]}" > "$TMP/ro2.log" 2>&1; rc=$?
    [ "$rc" = 5 ] && [ "$(cat "$TMP/ro/ids.idXML")" = "old ids" ] || { chmod 755 "$TMP/ro"; cat "$TMP/ro2.log" >&2; fail "(i) -recon_id_out in a read-only folder: rc $rc or the file was touched"; }
    cmp -s "$TMP/ro/s.mzML" "$R/s.mzML" || fail "(i) setup"
    "$BIN" -in "$IN" -out "$TMP/rw/t2.tsv" -out_spectra "$TMP/ro/s.mzML" "${TOL[@]}" > "$TMP/ro3.log" 2>&1; rc=$?
    [ "$rc" = 5 ] && cmp -s "$TMP/ro/s.mzML" "$R/s.mzML" || { chmod 755 "$TMP/ro"; cat "$TMP/ro3.log" >&2; fail "(i) -out_spectra in a read-only folder: rc $rc or the file was touched"; }
    "$BIN" -write_ini "$TMP/ro/f.ini" > "$TMP/ro4.log" 2>&1; rc=$?
    [ "$rc" = 5 ] && [ "$(cat "$TMP/ro/f.ini")" = "old ini" ] || { chmod 755 "$TMP/ro"; cat "$TMP/ro4.log" >&2; fail "(i) -write_ini in a read-only folder: rc $rc or the file was touched"; }
    [ ! -e "$TMP/rw/t.tsv" ] && [ ! -e "$TMP/rw/t2.tsv" ] || fail "(i) a refused run committed -out"
    chmod 755 "$TMP/ro"
    no_leftovers "$TMP/ro" "(i) OpenMS writers"; no_leftovers "$TMP/rw" "(i) OpenMS writers"
    # an unused description option that cannot be staged does not fail the
    # run (TOPPBase writes the INI and ignores -write_ctd), and leaves nothing
    chmod 555 "$TMP/ro"
    "$BIN" -write_ini "$TMP/rw/ok.ini" -write_ctd "$TMP/ro" > "$TMP/ro5.log" 2>&1; rc=$?
    chmod 755 "$TMP/ro"
    [ "$rc" = 0 ] && grep -q '<PARAMETERS' "$TMP/rw/ok.ini" || { cat "$TMP/ro5.log" >&2; fail "(i) -write_ini with an unstageable -write_ctd: rc $rc"; }
    no_leftovers "$TMP/ro" "(i) unused -write_ctd"; no_leftovers "$TMP/rw" "(i) unused -write_ctd"
  fi
fi

echo "atomic_outputs_cli_test: all checks passed"
