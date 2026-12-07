#!/usr/bin/env bash
# Guards on the command line and the output paths, against the real binary:
# inputs that used to run with the wrong result and exit 0, or destroy a file.
#   - an unknown modification name is refused (it ran without the shift)
#   - an output naming the input, or two outputs naming one file, is refused
#     (-out_spectra = -in truncated the raw file before re-reading it)
#   - an output naming another consumed input (-digest_models, -fasta,
#     -recon_fasta) is refused, by name, symlink or hard link; input unchanged
#   - an output naming another consumed input (-fasta, -recon_fasta) is
#     refused, also through a symlink or a hard link, the database unchanged
#   - a NaN / inf precursor in a -stream header is a bad header (it tagged
#     with nterm_mass 0, a false N-terminal claim)
#   - an entrapment database inside the target's key space is refused even
#     when it produced no event (every q_db came out 0)
#   - a native ID with a tab or newline stays one TSV field
#   - -max_peaks above the 1024 table ceiling is refused
#   - an empty -out_spectra result fails (13) and, like every failed run
#     (1.16.6), leaves an earlier run's file there untouched
#   - -out through a symlink writes the link's target and keeps the link;
#     -out /dev/stdout redirected to a file writes that file
#   - an unknown -species_rank is refused before the run, old table untouched,
#     and hides neither the one-set rule nor the -stream refusals; a word that
#     is not one of its NCBI ranks (1.21: valid strings) stops with exit 6
#   - -out replaces the old file by a rename: it keeps its mode, another hard
#     link keeps the old content, and a writable -out in a read-only
#     directory is refused (5, no temporary file possible) and left untouched
#   - a -complement_window with 0 or NaN in it (1.12 E2), or a malformed
#     -complement_window or -subsample value, is refused (1.21)
#   - NaN in any other 1.12 floating-point option is refused
#   - #5: -fasta_out naming -recon_fasta/-fasta (also by symlink) or
#     -shortlist_out naming -shortlist_background is refused, the database
#     unchanged; -stream -fasta_out, -shortlist_out without a database, an
#     unknown -search_engine, a template with sage and a template without an
#     enzyme table are refused; a database nothing places on gives an empty
#     shortlist and the background only, with a WARN; a conflicting duplicate
#     identifier is refused; a chymotryptic run writes no FASTA/configuration
#     and exits non-zero unless -shortlist_force
#   - #11B: -stream -census_ids*, census outputs naming -census_ids (by name,
#     symlink, hard link; the file unchanged) and a missing or unreadable
#     -census_ids are refused before -out is written
#   - outputs on inputs no option names are refused: the shipped digest
#     tables (-digest_out, -shortlist_out, -massgap_out on them). The
#     temporary files of the outputs (1.16.6: .<name>.fastag-tmp-<pid>-<random>,
#     created exclusively) cannot be another file; the q_db pass and the
#     -census_ids join write such files too, and a file at the names they used
#     to write (<out>.qtmp, <census_out>.part.part) is never touched
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
BIN="$1"
IN="$2"
DB="$3"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-cli-guards.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
ARGS=(-fragment_tolerance 0.3 -fragment_tolerance_unit Da -threads 2)

# Unknown modification.
"$BIN" -in "$IN" -out "$TMP/m.tsv" -fixed_modifications "Carbamidomethy (C)" "${ARGS[@]}" \
  >"$TMP/m.log" 2>&1 && fail "an unknown modification name ran (exit 0)"
grep -q "Unknown modification" "$TMP/m.log" || fail "no message naming the unknown modification"

# -out_spectra = -in, by the same name and through a symlink.
cp "$IN" "$TMP/run.mzML"
ln -s "$TMP/run.mzML" "$TMP/link.mzML"
sum_before=$(cksum < "$TMP/run.mzML")
"$BIN" -in "$TMP/run.mzML" -out "$TMP/o.tsv" -out_spectra "$TMP/run.mzML" "${ARGS[@]}" \
  >"$TMP/o.log" 2>&1 && fail "-out_spectra equal to -in ran (exit 0)"
# Git Bash on Windows makes ln -s a copy, which is no alias: test only a real symlink.
if [ -L "$TMP/link.mzML" ]; then
  "$BIN" -in "$TMP/link.mzML" -out "$TMP/o.tsv" -out_spectra "$TMP/run.mzML" "${ARGS[@]}" \
    >"$TMP/o2.log" 2>&1 && fail "-out_spectra aliasing -in through a symlink ran (exit 0)"
fi
[ "$(cksum < "$TMP/run.mzML")" = "$sum_before" ] || fail "the input file was modified"
# Two outputs, one file.
"$BIN" -in "$IN" -out "$TMP/same.tsv" -fasta "$DB" -recon_out "$TMP/same.tsv" -tag_length 4 "${ARGS[@]}" \
  >"$TMP/s.log" 2>&1 && fail "-recon_out equal to -out ran (exit 0)"
grep -q "name the same file" "$TMP/s.log" || fail "no message naming the colliding outputs"
# An output naming a consumed input other than -in, by the same name, through
# a symlink and through a hard link: refused, and the input unchanged. The
# outputs are .tsv and the databases .fasta by option format, so the same-name
# case uses -digest_models (.tsv) and the database is reached through a .fasta
# link to a .tsv file.
echo "not a model table" > "$TMP/models.tsv"
models_before=$(cksum < "$TMP/models.tsv")
"$BIN" -in "$IN" -out "$TMP/models.tsv" -digest_models "$TMP/models.tsv" "${ARGS[@]}" \
  >"$TMP/dm.log" 2>&1 && fail "-out equal to -digest_models ran (exit 0)"
grep -q "is the -digest_models file" "$TMP/dm.log" || fail "no message naming -digest_models as the clobbered input"
[ "$(cksum < "$TMP/models.tsv")" = "$models_before" ] || fail "the -digest_models file was modified"
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *)
    cp "$DB" "$TMP/db.tsv"
    db_before=$(cksum < "$TMP/db.tsv")
    ln -s "$TMP/db.tsv" "$TMP/dblink.fasta"
    "$BIN" -in "$IN" -out "$TMP/f1.tsv" -fasta "$TMP/dblink.fasta" -recon_out "$TMP/db.tsv" -tag_length 4 "${ARGS[@]}" \
      >"$TMP/f1.log" 2>&1 && fail "-recon_out aliasing -fasta through a symlink ran (exit 0)"
    grep -q "is the -fasta file" "$TMP/f1.log" || fail "no message naming -fasta as the clobbered input"
    "$BIN" -in "$IN" -out "$TMP/db.tsv" -recon_fasta "$TMP/dblink.fasta" -recon_out "$TMP/f2.tsv" -tag_length 4 "${ARGS[@]}" \
      >"$TMP/f2.log" 2>&1 && fail "-out aliasing -recon_fasta through a symlink ran (exit 0)"
    grep -q "is the -recon_fasta file" "$TMP/f2.log" || fail "no message naming -recon_fasta as the clobbered input"
    ln "$TMP/db.tsv" "$TMP/dbhard.fasta"
    "$BIN" -in "$IN" -out "$TMP/f3.tsv" -fasta "$TMP/dbhard.fasta" -recon_out "$TMP/f3r.tsv" -delta_out "$TMP/db.tsv" \
      -tag_length 4 "${ARGS[@]}" >"$TMP/f3.log" 2>&1 && fail "-delta_out aliasing -fasta through a hard link ran (exit 0)"
    grep -q "is the -fasta file" "$TMP/f3.log" || fail "no message for the hard-linked -fasta"
    [ "$(cksum < "$TMP/db.tsv")" = "$db_before" ] || fail "the database was modified" ;;
esac
# /dev/null twice is fine (not a regular file).
# Not on Windows: OpenMS's output check cannot create NUL there ("could not be created").
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *) "$BIN" -in "$IN" -out /dev/null -fasta "$DB" -recon_out /dev/null -tag_length 4 "${ARGS[@]}" >"$TMP/n.log" 2>&1 \
       || { cat "$TMP/n.log"; fail "-out and -recon_out both /dev/null was refused"; } ;;
esac

# NaN / inf precursor in -stream.
OUT=$(printf 'spectrum a nan 2\n300.1 10\n400.2 20\n\nspectrum b inf 2\n300.1 10\n\nspectrum c 500.25 2\n300.1 10\n400.2 20\n413.317 15\n' \
      | "$BIN" -stream -fragment_tolerance 0.3 -fragment_tolerance_unit Da 2>/dev/null)
[ "$(printf '%s\n' "$OUT" | grep -c '^#error ')" -eq 2 ] || { printf '%s\n' "$OUT" >&2; fail "nan/inf precursor headers were not refused"; }
printf '%s\n' "$OUT" | grep -q '^#end c ' || fail "a valid block after the bad ones lost its sentinel"

# Entrapment database identical to the target.
"$BIN" -in "$IN" -out "$TMP/e.tsv" -fasta "$DB" -entrapment_fasta "$DB" -tag_length 4 "${ARGS[@]}" \
  >"$TMP/e.log" 2>&1 && fail "an entrapment database equal to the target ran (exit 0)"
grep -q "entire key" "$TMP/e.log" || fail "no message about the shared key space"

# A native ID with a tab: same byte length (keeps the index valid), id and idRef alike.
sed 's/scan=11472"/s\&#9;11472"/g' "$IN" > "$TMP/tab.mzML"
grep -q 's&#9;11472' "$TMP/tab.mzML" || fail "fixture edit did not apply"
"$BIN" -in "$TMP/tab.mzML" -out "$TMP/tab.tsv" "${ARGS[@]}" >"$TMP/tab.log" 2>&1 \
  || fail "the run with a tab in a native ID failed ($(tail -1 "$TMP/tab.log"))"
grep -q 's 11472' "$TMP/tab.tsv" || fail "the tab-carrying native ID wrote no row"
BAD=$(awk -F'\t' 'NF != 12' "$TMP/tab.tsv" | head -1)
[ -z "$BAD" ] || fail "a row with a stray field: $BAD"

# -out_spectra with nothing to write fails; the earlier run's file stays.
echo stale > "$TMP/stale.mzML"
"$BIN" -in "$IN" -out "$TMP/z.tsv" -out_spectra "$TMP/stale.mzML" -max_evalue 1e-300 "${ARGS[@]}" \
  >"$TMP/z.log" 2>&1 && fail "an empty -out_spectra result exited 0"
[ "$(cat "$TMP/stale.mzML")" = stale ] || fail "a failed run touched an earlier run's -out_spectra file"
[ ! -e "$TMP/z.tsv" ] || fail "a failed run wrote -out"

# -max_peaks above the table ceiling.
"$BIN" -in "$IN" -out "$TMP/p.tsv" -max_peaks 5000 "${ARGS[@]}" >/dev/null 2>&1 \
  && fail "-max_peaks 5000 ran (exit 0)"

# -out: an existing file is overwritten; a symlink stays a link and its
# target gets the table; /dev/stdout redirected to a file is written directly.
"$BIN" -in "$IN" -out "$TMP/r.tsv" "${ARGS[@]}" >/dev/null 2>&1 || fail "the reference run failed"
echo old > "$TMP/x.tsv"
"$BIN" -in "$IN" -out "$TMP/x.tsv" "${ARGS[@]}" >/dev/null 2>&1 || fail "replacing an existing -out failed"
cmp -s "$TMP/r.tsv" "$TMP/x.tsv" || fail "an existing -out was not replaced by the table"
echo old > "$TMP/target.tsv"
ln -s "$TMP/target.tsv" "$TMP/l.tsv"
if [ -L "$TMP/l.tsv" ]; then
  "$BIN" -in "$IN" -out "$TMP/l.tsv" "${ARGS[@]}" >/dev/null 2>&1 || fail "-out through a symlink failed"
  [ -L "$TMP/l.tsv" ] || fail "-out replaced the symlink instead of writing its target"
  cmp -s "$TMP/r.tsv" "$TMP/target.tsv" || fail "the symlink's target did not get the table"
fi
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *) "$BIN" -in "$IN" -out /dev/stdout "${ARGS[@]}" >"$TMP/so.tsv" 2>/dev/null \
       || fail "-out /dev/stdout redirected to a file failed"
     grep -q '^spectrum	tag' "$TMP/so.tsv" || fail "-out /dev/stdout wrote no table header" ;;
esac

# -species_rank no node has: refused before tagging, the old table untouched.
printf '1\t|\t1\t|\tno rank\t|\n2\t|\t1\t|\tgenus\t|\n' > "$TMP/nodes.dmp"
printf '1\t|\troot\t|\t\t|\tscientific name\t|\n' > "$TMP/names.dmp"
echo notanindex > "$TMP/none.taxdb"
echo old > "$TMP/sp.tsv"
"$BIN" -in "$IN" -out "$TMP/sp.tsv" -species_out auto -species_rank superkingdom -taxdb "$TMP/none.taxdb" \
  -taxonomy_nodes "$TMP/nodes.dmp" -taxonomy_names "$TMP/names.dmp" -tag_length 7 "${ARGS[@]}" \
  >"$TMP/sp.log" 2>&1 && fail "-species_rank superkingdom ran (exit 0)"
grep -q "no node of the taxonomy has that rank" "$TMP/sp.log" || fail "no message naming the missing rank"
[ "$(cat "$TMP/sp.tsv")" = old ] || fail "a refused -species_rank touched the old table"
# ... but not ahead of the one-set rule or the -stream refusal.
"$BIN" -in "$IN" -out "$TMP/sp.tsv" -species_out auto -species_rank superkingdom -taxdb "$TMP/none.taxdb" \
  -taxonomy_nodes "$TMP/nodes.dmp" -tag_length 7 "${ARGS[@]}" >"$TMP/sp2.log" 2>&1 \
  && fail "-species_out with an incomplete taxonomy set ran (exit 0)"
grep -q "are one set" "$TMP/sp2.log" || fail "a bad -species_rank hid the one-set error"
"$BIN" -stream -species_out auto -species_rank superkingdom -taxdb "$TMP/none.taxdb" -taxonomy_nodes "$TMP/nodes.dmp" \
  -taxonomy_names "$TMP/names.dmp" -tag_length 7 "${ARGS[@]}" </dev/null >"$TMP/sp3.log" 2>&1 \
  && fail "-stream -species_out auto ran (exit 0)"
grep -q "stream cannot be combined" "$TMP/sp3.log" || fail "a bad -species_rank hid the -stream refusal"
# 1.21: -species_rank lists its NCBI ranks (valid strings); another word is TOPPBase's refusal, exit 6.
"$BIN" -in "$IN" -out "$TMP/sp.tsv" -species_out auto -species_rank strain -taxdb "$TMP/none.taxdb" \
  -taxonomy_nodes "$TMP/nodes.dmp" -taxonomy_names "$TMP/names.dmp" -tag_length 7 "${ARGS[@]}" >"$TMP/sp5.log" 2>&1
rc=$?
[ "$rc" = 6 ] || fail "-species_rank strain gave exit $rc, not 6"
grep -q "Invalid string parameter value 'strain' for parameter 'species_rank'" "$TMP/sp5.log" \
  || fail "-species_rank strain refused without naming the option"
[ "$(cat "$TMP/sp.tsv")" = old ] || fail "a refused -species_rank strain touched the old table"
# 1.21 (C1): the report paths are the switches; -stream names both.
for o in species_out glyco_out; do
  "$BIN" -stream -$o auto -tag_length 7 "${ARGS[@]}" </dev/null >"$TMP/sp4.log" 2>&1 && fail "-stream -$o auto ran (exit 0)"
  grep -qF -- "-stream cannot be combined with -species_out or -glyco_out." "$TMP/sp4.log" \
    || fail "-stream -$o auto: no refusal naming -species_out and -glyco_out"
done

# -out replaces the old file by a rename (1.16.6, OutputGuard.h): its mode is
# kept; another hard link keeps the old content (the name gets a new file); in
# a read-only directory no temporary file can be made, so it is not written
# (exit 5, the file untouched) (not on Windows: no POSIX modes, hard links or
# read-only directories there in Git Bash).
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *)
    mode_of() { stat -c %a "$1" 2>/dev/null || stat -f %Lp "$1"; }
    for m in 600 664; do
      echo old > "$TMP/m$m.tsv"; chmod $m "$TMP/m$m.tsv"
      "$BIN" -in "$IN" -out "$TMP/m$m.tsv" "${ARGS[@]}" >/dev/null 2>&1 || fail "overwriting a $m -out failed"
      [ "$(mode_of "$TMP/m$m.tsv")" = $m ] || fail "an overwritten -out lost mode $m (now $(mode_of "$TMP/m$m.tsv"))"
      cmp -s "$TMP/r.tsv" "$TMP/m$m.tsv" || fail "the $m -out did not get the table"
    done
    echo old > "$TMP/hl1.tsv"; ln "$TMP/hl1.tsv" "$TMP/hl2.tsv"
    "$BIN" -in "$IN" -out "$TMP/hl1.tsv" "${ARGS[@]}" >/dev/null 2>&1 || fail "a hard-linked -out failed"
    cmp -s "$TMP/r.tsv" "$TMP/hl1.tsv" || fail "the hard-linked -out did not get the table"
    [ "$(cat "$TMP/hl2.tsv")" = old ] || fail "the other hard link of -out did not keep the old content"
    if [ "$(id -u)" != 0 ]; then
      mkdir "$TMP/ro"; echo old > "$TMP/ro/t.tsv"; chmod 555 "$TMP/ro"
      "$BIN" -in "$IN" -out "$TMP/ro/t.tsv" "${ARGS[@]}" >"$TMP/ro.log" 2>&1
      rc=$?; chmod 755 "$TMP/ro"
      [ $rc = 5 ] || { cat "$TMP/ro.log"; fail "a writable -out in a read-only directory: rc $rc, not 5"; }
      [ "$(cat "$TMP/ro/t.tsv")" = old ] || fail "the -out in a read-only directory was touched"
      grep -q "cannot create a temporary file in" "$TMP/ro.log" \
        || { cat "$TMP/ro.log"; fail "no message for the -out in a read-only directory"; }
    fi ;;
esac

# -complement_window (1.12 E2; one option since 1.21) and -subsample (1.21): a window of 0 or NaN, and any value
# neither option reads, are refused (exit 6, the option named, -out not written), as for -fragment_tolerance; a
# positive window in either unit, and a count or a share, run.
for ov in complement_window:0Da complement_window:nanDa complement_window:0fragment complement_window:nanfragment \
          complement_window:auto:0Da complement_window:0.05 complement_window:0.05ppm complement_window:Da \
          subsample:1.5 subsample:0% subsample:101% subsample:nan% subsample:ten; do
  o=${ov%%:*} v=${ov#*:} f="$TMP/bad_${o}_$(printf '%s' "$v" | tr -c 'a-zA-Z0-9.' _)"
  "$BIN" -in "$IN" -out "$f.tsv" -$o "$v" "${ARGS[@]}" >"$f.log" 2>&1
  rc=$?
  [ $rc = 6 ] || { cat "$f.log"; fail "-$o $v: exit $rc, want 6 (ILLEGAL_PARAMETERS)"; }
  grep -q -- "-$o '$v' is" "$f.log" || { cat "$f.log"; fail "-$o $v: no message naming it"; }
  [ -e "$f.tsv" ] && fail "-$o $v: -out was written"
done
for ov in complement_window:0.05Da complement_window:0.5fragment complement_window:auto:0.05Da subsample:5 subsample:50%; do
  o=${ov%%:*} v=${ov#*:}
  "$BIN" -in "$IN" -out "$TMP/okw.tsv" -$o "$v" "${ARGS[@]}" >"$TMP/okw.log" 2>&1 \
    || { cat "$TMP/okw.log"; fail "-$o $v was refused"; }
done
# (1.21: -complement_rule was removed; removed_options_cli_test checks the refusal.)
# Every other 1.12 floating-point option: NaN is refused (exit 6, the
# option named, -out not written), as setMin/MaxFloat_ cannot refuse it.
# (1.21: charge_infer_margin, species_pi0, digest_min_confidence, alkylation_min_share and alkylation_window
# were removed from this list: constants or removed options since 1.21; 1.21.3: alkylation_alias_budget, removed,
# its kappa a constant.)
for o in shortlist_max_evalue search_precursor_tolerance census_ids_fdr census_triage_evalue; do
  "$BIN" -in "$IN" -out "$TMP/nan_$o.tsv" -$o nan "${ARGS[@]}" >"$TMP/nan_$o.log" 2>&1
  rc=$?
  [ $rc = 6 ] || { cat "$TMP/nan_$o.log"; fail "-$o nan: exit $rc, want 6 (ILLEGAL_PARAMETERS)"; }
  grep -q -- "-$o must be a finite number" "$TMP/nan_$o.log" || { cat "$TMP/nan_$o.log"; fail "-$o nan: no message naming it"; }
  [ ! -e "$TMP/nan_$o.tsv" ] || fail "-$o nan wrote -out"
done
# The census (1.12 #11; -census_out, the flag -census until 1.20): refused with -stream; its outputs may not name -out, each
# other, another output's default path or a consumed input (by name, symlink
# or hard link), and the input is unchanged afterwards.
"$BIN" -stream -census_out auto "${ARGS[@]}" </dev/null >"$TMP/cs.log" 2>&1 && fail "-stream -census_out auto ran (exit 0)"
grep -q "stream cannot be combined with -census_out" "$TMP/cs.log" || fail "no -stream refusal naming -census_out"
"$BIN" -stream -census_out "$TMP/cs.tsv" "${ARGS[@]}" </dev/null >"$TMP/cs2.log" 2>&1 && fail "-stream -census_out ran (exit 0)"
"$BIN" -in "$IN" -out "$TMP/c1.tsv" -census_out "$TMP/c1.tsv" "${ARGS[@]}" >"$TMP/c1.log" 2>&1 \
  && fail "-census_out equal to -out ran (exit 0)"
grep -q "name the same file" "$TMP/c1.log" || fail "no message for -census_out equal to -out"
"$BIN" -in "$IN" -out "$TMP/c2.tsv" -census_out "$TMP/c2c.tsv" -census_summary_out "$TMP/c2c.tsv" "${ARGS[@]}" \
  >"$TMP/c2.log" 2>&1 && fail "-census_summary_out equal to -census_out ran (exit 0)"
grep -q "name the same file" "$TMP/c2.log" || fail "no message for -census_summary_out equal to -census_out"
"$BIN" -in "$IN" -out "$TMP/c3.tsv" -census_out auto -glyco_out "$TMP/c3.census.tsv" "${ARGS[@]}" \
  >"$TMP/c3.log" 2>&1 && fail "-glyco_out on the default census path ran (exit 0)"
grep -q "name the same file" "$TMP/c3.log" || fail "no message for -glyco_out on the default census path"
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *)
    cp "$DB" "$TMP/cdb.tsv"
    cdb_before=$(cksum < "$TMP/cdb.tsv")
    ln -s "$TMP/cdb.tsv" "$TMP/cdblink.fasta"
    ln "$TMP/cdb.tsv" "$TMP/cdbhard.fasta"
    "$BIN" -in "$IN" -out "$TMP/c4.tsv" -fasta "$TMP/cdblink.fasta" -census_out "$TMP/cdb.tsv" -tag_length 4 "${ARGS[@]}" \
      >"$TMP/c4.log" 2>&1 && fail "-census_out aliasing -fasta through a symlink ran (exit 0)"
    grep -q "is the -fasta file" "$TMP/c4.log" || fail "no message naming -fasta for -census_out"
    "$BIN" -in "$IN" -out "$TMP/c5.tsv" -fasta "$TMP/cdbhard.fasta" -census_summary_out "$TMP/cdb.tsv" -tag_length 4 "${ARGS[@]}" \
      >"$TMP/c5.log" 2>&1 && fail "-census_summary_out aliasing -fasta through a hard link ran (exit 0)"
    grep -q "is the -fasta file" "$TMP/c5.log" || fail "no message naming -fasta for -census_summary_out"
    [ "$(cksum < "$TMP/cdb.tsv")" = "$cdb_before" ] || fail "the -fasta file was modified by a census run"
    cp "$IN" "$TMP/crun.mzML"
    crun_before=$(cksum < "$TMP/crun.mzML")
    ln -s "$TMP/crun.mzML" "$TMP/crun.tsv"
    "$BIN" -in "$TMP/crun.mzML" -out "$TMP/c6.tsv" -census_out "$TMP/crun.tsv" "${ARGS[@]}" \
      >"$TMP/c6.log" 2>&1 && fail "-census_out aliasing -in through a symlink ran (exit 0)"
    grep -q "is the input file" "$TMP/c6.log" || fail "no message naming the input for -census_out"
    [ "$(cksum < "$TMP/crun.mzML")" = "$crun_before" ] || fail "the input was modified by a census run" ;;
esac
# 1.21 (C1): -census_summary_out alone switches the census on (1.20 warned and ignored it): it is written, and
# -census_out at its derived path.
"$BIN" -in "$IN" -out "$TMP/c7.tsv" -census_summary_out "$TMP/c7s.tsv" "${ARGS[@]}" >"$TMP/c7.log" 2>&1 \
  || fail "-census_summary_out without -census_out failed"
grep -q -- "-census_summary_out is only read for" "$TMP/c7.log" && fail "-census_summary_out alone is still warned about"
[ -s "$TMP/c7s.tsv" ] && [ -s "$TMP/c7.census.tsv" ] || fail "-census_summary_out alone did not write the census"
# -census_ids (1.12 #11 phase B): refused with -stream; no census output may
# name it (by name, symlink or hard link; the file unchanged); a missing file
# is an input error. Collisions are refused before the file is read, so a
# placeholder file suffices here (census_ids_cli_test covers the join).
printf 'placeholder, never read\n' > "$TMP/ids.idXML"
"$BIN" -stream -census_ids "$TMP/ids.idXML" "${ARGS[@]}" </dev/null >"$TMP/ci0.log" 2>&1 && fail "-stream -census_ids ran (exit 0)"
grep -q "stream cannot be combined with -census_ids" "$TMP/ci0.log" || fail "no -stream refusal naming -census_ids"
"$BIN" -stream -census_ids_fdr 0.05 "${ARGS[@]}" </dev/null >"$TMP/ci0b.log" 2>&1 && fail "-stream -census_ids_fdr ran (exit 0)"
"$BIN" -stream -census_triage_evalue 0.05 "${ARGS[@]}" </dev/null >"$TMP/ci0c.log" 2>&1 && fail "-stream -census_triage_evalue ran (exit 0)"
ids_before=$(cksum < "$TMP/ids.idXML")
"$BIN" -in "$IN" -out "$TMP/ci1.tsv" -census_ids "$TMP/ids.idXML" -census_out "$TMP/ids.idXML" "${ARGS[@]}" \
  >"$TMP/ci1.log" 2>&1 && fail "-census_out equal to -census_ids ran (exit 0)"
# By the same name the .tsv-only output check refuses it first (the ids
# file is an idXML); through a .tsv alias (below) the guard has to.
grep -q -E "is the -census_ids file|Invalid output file extension" "$TMP/ci1.log" || fail "no refusal message for -census_out = -census_ids"
"$BIN" -in "$IN" -out "$TMP/ci2.tsv" -census_out auto -census_ids "$TMP/ids.idXML" -census_summary_out "$TMP/ids.idXML" "${ARGS[@]}" \
  >"$TMP/ci2.log" 2>&1 && fail "-census_summary_out equal to -census_ids ran (exit 0)"
grep -q -E "is the -census_ids file|Invalid output file extension" "$TMP/ci2.log" || fail "no refusal message for -census_summary_out = -census_ids"
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) ;;
  *)
    ln -s "$TMP/ids.idXML" "$TMP/idslink.tsv"
    ln "$TMP/ids.idXML" "$TMP/idshard.tsv"
    "$BIN" -in "$IN" -out "$TMP/ci3.tsv" -census_ids "$TMP/ids.idXML" -census_out "$TMP/idslink.tsv" "${ARGS[@]}" \
      >"$TMP/ci3.log" 2>&1 && fail "-census_out aliasing -census_ids through a symlink ran (exit 0)"
    grep -q "is the -census_ids file" "$TMP/ci3.log" || fail "no message naming -census_ids (symlink)"
    "$BIN" -in "$IN" -out "$TMP/ci4.tsv" -census_ids "$TMP/ids.idXML" -census_out "$TMP/idshard.tsv" "${ARGS[@]}" \
      >"$TMP/ci4.log" 2>&1 && fail "-census_out aliasing -census_ids through a hard link ran (exit 0)"
    grep -q "is the -census_ids file" "$TMP/ci4.log" || fail "no message naming -census_ids (hard link)" ;;
esac
[ "$(cksum < "$TMP/ids.idXML")" = "$ids_before" ] || fail "the -census_ids file was modified by a census run"
[ ! -e "$TMP/ci1.tsv" ] && [ ! -e "$TMP/ci3.tsv" ] || fail "a refused -census_ids collision wrote -out"
"$BIN" -in "$IN" -out "$TMP/ci5.tsv" -census_out auto -census_ids "$TMP/missing.idXML" "${ARGS[@]}" >"$TMP/ci5.log" 2>&1 \
  && fail "-census_ids on a missing file ran (exit 0)"
[ ! -e "$TMP/ci5.tsv" ] || fail "-census_ids on a missing file wrote -out"
"$BIN" -in "$IN" -out "$TMP/ci6.tsv" -census_out auto -census_ids "$TMP/ids.idXML" "${ARGS[@]}" >"$TMP/ci6.log" 2>&1 \
  && fail "-census_ids on an unreadable idXML ran (exit 0)"
grep -q "census_ids" "$TMP/ci6.log" || fail "no message naming -census_ids for an unreadable file"
# #5 shortlist, reduced FASTA and engine configuration. The protease check
# reads the shipped models.
export FASTAG_DIGEST_DIR="${FASTAG_DIGEST_DIR:-$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)/data/digest}"
SLA=(-in "$IN" -tag_length 4 -extension 1 -fragment_tolerance 0.5 -fragment_tolerance_unit Da -threads 2)
cp "$DB" "$TMP/sl_db.fasta"
db_sum=$(cksum < "$TMP/sl_db.fasta")
"$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -recon_fasta "$TMP/sl_db.fasta" -fasta_out "$TMP/sl_db.fasta" >"$TMP/sl1.log" 2>&1 \
  && fail "-fasta_out equal to -recon_fasta ran (exit 0)"
grep -q -- "-fasta_out (.*) is the -recon_fasta file" "$TMP/sl1.log" || fail "no message naming -fasta_out and -recon_fasta"
if [ -L "$TMP/link.mzML" ]; then
  ln -s "$TMP/sl_db.fasta" "$TMP/sl_link.fasta"
  "$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -fasta "$TMP/sl_db.fasta" -fasta_out "$TMP/sl_link.fasta" >"$TMP/sl1b.log" 2>&1 \
    && fail "-fasta_out aliasing -fasta through a symlink ran (exit 0)"
  grep -q -- "is the -fasta file" "$TMP/sl1b.log" || fail "no message naming -fasta_out and -fasta"
fi
# (the formats differ, so only a symlink can make the two one file)
if [ -L "$TMP/link.mzML" ]; then
  ln -s "$TMP/sl_db.fasta" "$TMP/sl_db_link.tsv"
  "$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -recon_fasta "$DB" -fasta_out "$TMP/bgx.fasta" -shortlist_background "$TMP/sl_db.fasta" \
    -shortlist_out "$TMP/sl_db_link.tsv" >"$TMP/sl1c.log" 2>&1 && fail "-shortlist_out aliasing -shortlist_background ran (exit 0)"
  grep -q -- "is the -shortlist_background file" "$TMP/sl1c.log" || fail "no message naming -shortlist_out and -shortlist_background"
fi
[ "$(cksum < "$TMP/sl_db.fasta")" = "$db_sum" ] || fail "a refused -fasta_out/-shortlist_out touched the database"
"$BIN" -stream -fasta_out "$TMP/x.fasta" -threads 2 </dev/null >"$TMP/sl2.log" 2>&1 && fail "-stream -fasta_out ran (exit 0)"
grep -q "stream cannot be combined with -fasta_out" "$TMP/sl2.log" || fail "no -stream refusal for -fasta_out"
"$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -shortlist_out "$TMP/x.tsv" >"$TMP/sl3.log" 2>&1 && fail "-shortlist_out without a database ran (exit 0)"
grep -q "shortlist_out needs a database" "$TMP/sl3.log" || fail "no message that -shortlist_out needs a database"
for e in msfragger foo; do
  "$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -recon_fasta "$DB" -search_config_out "$TMP/x.cfg" -search_engine $e \
    >"$TMP/sl4.log" 2>&1 && fail "-search_engine $e ran (exit 0)"
done
[ ! -e "$TMP/x.cfg" ] || fail "a refused -search_engine wrote a configuration"
printf '# comet_version x\n[COMET_ENZYME_INFO]\n1.  Trypsin  1  KR  P\n' > "$TMP/t.params"
"$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -recon_fasta "$DB" -search_config_out "$TMP/x.cfg" -search_config_template "$TMP/t.params" \
  >"$TMP/sl5.log" 2>&1 && fail "-search_config_template with sage ran (exit 0)"
grep -q "needs -search_engine comet" "$TMP/sl5.log" || fail "no message that the template needs comet"
printf 'database_name = x\n' > "$TMP/bad.params"
"$BIN" "${SLA[@]}" -out "$TMP/sl.tsv" -recon_fasta "$DB" -search_config_out "$TMP/x.cfg" -search_engine comet \
  -search_config_template "$TMP/bad.params" >"$TMP/sl5b.log" 2>&1 && fail "a template without an enzyme table ran (exit 0)"
grep -q "no \[COMET_ENZYME_INFO\]" "$TMP/sl5b.log" || fail "no message about the template's missing enzyme table"
[ ! -s "$TMP/sl5b.log" ] || ! grep -q "MS2 spectra," "$TMP/sl5b.log" || fail "a bad template was refused only after tagging"
# A database nothing places on: empty shortlist, the background only, a WARN, exit 0.
printf '>W1\nWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWK\n>W2\nWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWR\n' > "$TMP/w.fasta"
printf '>BG1 background\nMKWVTFISLLLLFSSAYSR\n' > "$TMP/wbg.fasta"
"$BIN" "${SLA[@]}" -out "$TMP/w.tsv" -recon_fasta "$TMP/w.fasta" -shortlist_out "$TMP/w.sl.tsv" -fasta_out "$TMP/w.red.fasta" \
  -shortlist_background "$TMP/wbg.fasta" >"$TMP/w.log" 2>&1 || { cat "$TMP/w.log" >&2; fail "a W-only database did not exit 0"; }
grep -q "no protein has 2 qualifying spectra; -fasta_out holds the background only" "$TMP/w.log" || fail "no WARN for an empty shortlist"
[ "$(grep -c '^>' "$TMP/w.red.fasta")" = 1 ] && grep -q '^>BG1 background' "$TMP/w.red.fasta" || fail "-fasta_out is not the background only"
[ "$(grep -vc '^#' "$TMP/w.sl.tsv")" = 2 ] || fail "the empty shortlist is not header plus the background row"
# Conflicting duplicate identifiers.
printf '>D1\nPEPTIDEKAAAAR\n>D1\nPEPTIDEKCCCCR\n' > "$TMP/dup.fasta"
"$BIN" "${SLA[@]}" -out "$TMP/dup.tsv" -recon_fasta "$TMP/dup.fasta" -shortlist_out "$TMP/dup.sl.tsv" >"$TMP/dup.log" 2>&1
rc=$?
[ $rc = 0 ] && fail "a conflicting duplicate identifier ran (exit 0)"
grep -q "'D1' names two different sequences" "$TMP/dup.log" || fail "no message naming the duplicate identifier"
# A non-tryptic run without -digest_out: protease ERROR, no FASTA/configuration, non-zero exit; -shortlist_force writes.
CHY="$(dirname "$IN")/chymo_insilico.mgf"
if [ -f "$CHY" ]; then
  CHA=(-in "$CHY" -recon_fasta "$DB" -out "$TMP/ch.tsv" -shortlist_out "$TMP/ch.sl.tsv" -fasta_out "$TMP/ch.fasta"
       -search_config_out "$TMP/ch.cfg" -threads 2)
  "$BIN" "${CHA[@]}" >"$TMP/ch.log" 2>&1 && fail "a chymotryptic run wrote the hand-off outputs (exit 0)"
  grep -q "ERROR.*Chymotrypsin fits the tag ends best\|Chymotrypsin fits the tag ends best.*Not writing" "$TMP/ch.log" \
    || fail "no protease ERROR for a chymotryptic run"
  [ ! -e "$TMP/ch.fasta" ] && [ ! -e "$TMP/ch.cfg" ] || fail "a refused run wrote -fasta_out or -search_config_out"
  # The forced tryptic shortlist keeps no protein; a background keeps
  # -fasta_out from being empty (1.14: an empty one is not written, exit 13).
  printf '>BG1 host protein\nMKWVTFISLLLLFSSAYSRGVFRR\n' > "$TMP/chbg.fasta"
  "$BIN" "${CHA[@]}" -shortlist_force -shortlist_background "$TMP/chbg.fasta" >"$TMP/chf.log" 2>&1 \
    || fail "-shortlist_force did not exit 0"
  [ -e "$TMP/ch.fasta" ] && [ -s "$TMP/ch.cfg" ] && grep -q "shortlist_force writes" "$TMP/chf.log" \
    || fail "-shortlist_force did not write with a WARN"
else
  fail "fixture $CHY missing"
fi

# Inputs no option names are guarded too (OutputGuard.h): the shipped
# digest tables resolved from FASTAG_DIGEST_DIR. A copy of the digest
# directory, so the shipped data is never at risk.
mkdir -p "$TMP/dig"
cp "$FASTAG_DIGEST_DIR"/* "$TMP/dig/"
dm_before=$(cksum < "$TMP/dig/digest_models.tsv")
FASTAG_DIGEST_DIR="$TMP/dig" "$BIN" -in "$IN" -out "$TMP/g1.tsv" -digest_out "$TMP/dig/digest_models.tsv" "${ARGS[@]}" \
  >"$TMP/g1.log" 2>&1 && fail "-digest_out on the shipped digest_models.tsv ran (exit 0)"
grep -q "is the -digest_models (shipped) file" "$TMP/g1.log" || { cat "$TMP/g1.log"; fail "no message naming the shipped digest_models.tsv for -digest_out"; }
FASTAG_DIGEST_DIR="$TMP/dig" "$BIN" "${SLA[@]}" -out "$TMP/g2.tsv" -recon_fasta "$DB" -shortlist_out "$TMP/dig/digest_models.tsv" \
  >"$TMP/g2.log" 2>&1 && fail "-shortlist_out on the shipped digest_models.tsv ran (exit 0)"
grep -q "is the -digest_models (shipped) file" "$TMP/g2.log" || { cat "$TMP/g2.log"; fail "no message naming the shipped digest_models.tsv for -shortlist_out"; }
FASTAG_DIGEST_DIR="$TMP/dig" "$BIN" -in "$IN" -out "$TMP/g3.tsv" -recon_fasta "$DB" -recon_out "$TMP/g3.recon.tsv" -massgap_out "$TMP/dig/massgap_mods.tsv" -tag_length 4 "${ARGS[@]}" \
  >"$TMP/g3.log" 2>&1 && fail "-massgap_out on the shipped massgap_mods.tsv ran (exit 0)"
grep -q "is the -massgap_mods (shipped) file" "$TMP/g3.log" || { cat "$TMP/g3.log"; fail "no message naming the shipped massgap_mods.tsv"; }
[ "$(cksum < "$TMP/dig/digest_models.tsv")" = "$dm_before" ] || fail "the shipped digest_models.tsv was modified"
[ ! -e "$TMP/g1.tsv" ] && [ ! -e "$TMP/g2.tsv" ] && [ ! -e "$TMP/g3.tsv" ] && [ ! -e "$TMP/g3.recon.tsv" ] || fail "a refused shipped-table collision wrote -out"
# The names the q_db pass and the -census_ids join wrote before 1.16.6 are
# no longer written: an input there is read, never replaced.
cp "$DB" "$TMP/q.tsv.qtmp"
ln -s "$TMP/q.tsv.qtmp" "$TMP/qlink.fasta"  # Git Bash: a copy, which is fine here
q_before=$(cksum < "$TMP/q.tsv.qtmp")
printf '>ENT1\nMWWHHGWWYHHWWPHHWWHFHWWHNHWWHHKWWHHWMWHHWWHYHWWHHWWQHHWWHHR\n' > "$TMP/qent.fasta"
"$BIN" -in "$IN" -out "$TMP/q.tsv" -fasta "$TMP/qlink.fasta" -entrapment_fasta "$TMP/qent.fasta" -tag_length 4 "${ARGS[@]}" \
  >"$TMP/q.log" 2>&1 || { cat "$TMP/q.log"; fail "-fasta at the old q_db temporary name did not run"; }
[ "$(cksum < "$TMP/q.tsv.qtmp")" = "$q_before" ] || fail "the -fasta file at <out>.qtmp was modified"
grep -q 'q_db' "$TMP/q.tsv" || fail "no q_db column"
ls -A "$TMP" | grep -q 'fastag-tmp' && fail "the q_db run left a temporary file"

echo "cli_guards_test: all checks passed"
