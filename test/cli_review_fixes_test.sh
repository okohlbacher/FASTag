#!/usr/bin/env bash
# 1.20.1: the CLI review's G items (output/cli-review PROPOSAL.md, section G),
# against the real binary. Each check failed on 1.20.0.
#   G1  -qc_out naming the -qc_psm_calibration table is refused; the table is unchanged
#   G1  every input-file option of the CLI is registered with the output guard (source check)
#   G2  NaN or inf in ANY floating-point option is refused (exit 6), from the CTD's list
#   G3  -precursor_isotope_errors 0 1 on ion-trap MS2 tagged at -fragment_tolerance_itms 0.5 Da is refused
#   G4  an explicit -complement_window auto gives the default's tags and ion-trap window
#   G6  -qc_psm_calibration with an .mzQC -qc_out warns that it is ignored
#   G7  -stream with -subsample (a count or a share) is refused
#   G8  -probe_input with -data_paths is refused
#   G9  -fragment_tolerance_itms with -uniform_tolerance warns
#   (G10 is gone: 1.21 merged -tag_lengths into -tag_length)
#   G12 the help of -delta_out, -massgap_out, -recon_loc_detail
#   G13 the -preset log line says what an INI value equal to the default does (1.21: -preset db_reduction
#       is the shortlist recipe; a shortlist run without it logs no preset)
#   G14 -params_out writes the parameters in force; -ini <it> repeats the tags (also a
#       -preset db_reduction run with -tag_length given at its default: the INI holds the preset's values
#       and no preset), and the default -out is unchanged; a species run with the bundled taxonomy names the
#       taxonomy and species-call files it read, and its INI repeats it without the bundled directory (1.21)
# Usage: cli_review_fixes_test.sh <FASTag> <Ecoli_MS2_small.mzML> <Ecoli_MS2_small.fasta> <source dir>
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C
BIN="$1"
IN="$2"
DB="$3"
SRC="$4"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-cli-review.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
nfail=0
fail() { echo "FAIL: $*" >&2; nfail=$((nfail + 1)); }
run() { "$BIN" -threads 2 -no_progress "$@" >"$TMP/stdout" 2>"$TMP/stderr"; }

# ---- G1 ----
printf '# version: test\nclass\tp_tagged\tp_untagged\tfactor\tvalidated\nITMS\t0.5\t0.1\t2\t0\n' > "$TMP/cal.tsv"
before=$(cksum <"$TMP/cal.tsv")
run -in "$IN" -out "$TMP/g1.tsv" -qc_out "$TMP/cal.tsv" -qc_psm_calibration "$TMP/cal.tsv" \
  && fail "G1: -qc_out equal to -qc_psm_calibration ran (exit 0)"
[ "$(cksum <"$TMP/cal.tsv")" = "$before" ] || fail "G1: the -qc_psm_calibration table was overwritten"
grep -q "qc_psm_calibration" "$TMP/stderr" || fail "G1: the refusal does not name -qc_psm_calibration"
# Every registered input file (the removed 1.14 ones and the separate modes
# aside) is a guard.input() of FASTag.cpp.
# The removed ones, from the binary's own INI (their help says so).
"$BIN" -write_ini "$TMP/all.ini" >/dev/null 2>&1 || fail "-write_ini failed"
removed=$(grep 'Removed in 1.14' "$TMP/all.ini" | sed -E 's/.*name="([^"]*)".*/\1/')
inputs=$(grep -oE 'registerInputFile(List)?_\("[a-z_0-9]+"' "$SRC/src/FASTagOptions.cpp" \
         | sed -E 's/.*_\("([a-z_0-9]+)"/\1/' | sort -u | grep -vxF "$removed")
[ "$(echo "$inputs" | wc -w)" -ge 12 ] || fail "G1: the source check found only $(echo "$inputs" | wc -w) input options"
echo "$inputs" | grep -qx qc_psm_calibration || fail "G1: source check found no -qc_psm_calibration"
awk '/FASTag::PathGuard guard;/{on=1} on{print} on&&/guard.check\(\)/{exit}' "$SRC/src/FASTag.cpp" >"$TMP/guard.cpp"
[ -s "$TMP/guard.cpp" ] || fail "G1: no output-guard block found in FASTag.cpp"
for opt in $inputs; do
  case "$opt" in probe_input|qc_read|qc_merge) continue ;; esac  # separate modes; -qc_merge guards its own
  grep -q "\"$opt\"" "$TMP/guard.cpp" || fail "G1: input -$opt is not in the output guard"
done

# ---- G2 ----
doubles=$(grep 'type="double"' "$TMP/all.ini" | grep -v 'Removed in 1.14' | sed 's/.*name="\([^"]*\)".*/\1/')
# (1.21 made 30 thresholds constants: 16 double options are left.)
[ "$(echo "$doubles" | wc -w)" -ge 12 ] || fail "G2: only $(echo "$doubles" | wc -w) double options found in -write_ini"
for opt in $doubles; do
  for bad in nan inf; do
    run -in "$IN" -out "$TMP/g2.tsv" "-$opt" "$bad"
    rc=$?
    [ "$rc" = 6 ] || { fail "G2: -$opt $bad gave exit $rc, not 6"; continue; }
    # TOPPBase itself refuses inf above a maximum, naming the option in quotes.
    grep -qE -- "-$opt must be a finite number|parameter '$opt'" "$TMP/stderr" \
      || fail "G2: -$opt $bad refused without naming it"
  done
done

# ---- G3 ---- (the fixture's MS2 are all ion trap)
run -in "$IN" -out "$TMP/g3.tsv" -precursor_isotope_errors 0 1 && fail "G3: -precursor_isotope_errors 0 1 on ion-trap MS2 at 0.5 Da ran (exit 0)"
grep -q "fragment_tolerance_itms" "$TMP/stderr" || fail "G3: the refusal does not name -fragment_tolerance_itms"
grep -qF "give -fragment_tolerance_itms below 0.05, or -uniform_tolerance." "$TMP/stderr" \
  || fail "G3: the refusal does not point to -uniform_tolerance"
run -in "$IN" -out "$TMP/g3b.tsv" -precursor_isotope_errors 0 1 -uniform_tolerance \
  || fail "G3: -precursor_isotope_errors 0 1 with -uniform_tolerance (20 ppm) was refused"

# ---- G4 ----
run -in "$IN" -out "$TMP/g4d.tsv" || fail "G4: default run failed"
grep "Tolerance by analyzer" "$TMP/stderr" >"$TMP/g4d.win"
run -in "$IN" -out "$TMP/g4a.tsv" -complement_window auto || fail "G4: auto run failed"
grep "Tolerance by analyzer" "$TMP/stderr" >"$TMP/g4a.win"
cmp -s "$TMP/g4d.tsv" "$TMP/g4a.tsv" || fail "G4: -complement_window auto changed the tags"
cmp -s "$TMP/g4d.win" "$TMP/g4a.win" || fail "G4: -complement_window auto changed the ion-trap window: $(cat "$TMP/g4a.win")"
grep -q "(given)" "$TMP/g4a.win" && fail "G4: the ion-trap window is still 'given' under auto"

# ---- G6 ----
# (1.21: -qc_psm_estimate and -qc_psm_estimate_v2 were removed; removed_options_cli_test checks the refusal.)
run -in "$IN" -out "$TMP/g6.tsv" -qc_out "$TMP/g6.mzQC" -qc_psm_calibration "$TMP/cal.tsv" || fail "G6: -qc_psm_calibration with .mzQC failed"
grep -q -- "qc_psm_calibration is only read for -qc_out with a .tsv report" "$TMP/stderr" || fail "G6: -qc_psm_calibration with .mzQC is silent"
run -in "$IN" -out "$TMP/g6b.tsv" -qc_out "$TMP/g6b.qc.tsv" -qc_psm_calibration "$TMP/cal.tsv" || fail "G6: TSV run failed"
grep -q "qc_psm_calibration is only read" "$TMP/stderr" && fail "G6: warned with a .tsv -qc_out"

# ---- G7 ----
for o in "-subsample 1" "-subsample 50%"; do
  # shellcheck disable=SC2086
  "$BIN" -stream $o </dev/null >"$TMP/stdout" 2>"$TMP/stderr" && fail "G7: -stream $o ran (exit 0)"
  grep -q "cannot be combined with -subsample" "$TMP/stderr" || fail "G7: -stream $o refused without naming it"
done
# -subsample 0 is every spectrum (1.20's -subsample_spectra 0, its default): -stream takes it.
"$BIN" -stream -subsample 0 </dev/null >"$TMP/stdout" 2>"$TMP/stderr" || { cat "$TMP/stderr" >&2; fail "G7: -stream -subsample 0 refused"; }

# ---- G8 ----
run -probe_input "$IN" -data_paths && fail "G8: -probe_input with -data_paths ran (exit 0)"
grep -q "separate modes" "$TMP/stderr" || fail "G8: no 'separate modes' message"

# ---- G9 ----
run -in "$IN" -out "$TMP/g9.tsv" -uniform_tolerance -fragment_tolerance_itms 0.1 || fail "G9: run failed"
grep -qF -- "-fragment_tolerance_itms is only read for the per-analyser tolerance (not -uniform_tolerance)" "$TMP/stderr" || fail "G9: -fragment_tolerance_itms silent"
# (1.21: -massgap_min_spectra, whose warning was checked here, is a constant.)

# ---- G10 ---- (1.21: -tag_lengths was merged into -tag_length; there is no second option to ignore.)

# ---- G12 ----
"$BIN" --helphelp >"$TMP/help" 2>&1
for opt in delta_out massgap_out; do
  grep -E "^ +-$opt " "$TMP/help" | grep -q "shortlist_out" || fail "G12: -$opt help still says only -recon_out"
done
grep -E "^ +-recon_loc_detail " "$TMP/help" | grep -q "pep_start" || fail "G12: -recon_loc_detail help lacks pep_start"
# (1.21: -complement_probe, whose help was checked here, is a constant.)

# ---- G13 ----
run -in "$IN" -out "$TMP/g13.tsv" -recon_fasta "$DB" -shortlist_out "$TMP/g13.sl.tsv" -tag_length 3 -preset db_reduction \
  || fail "G13: run failed"
grep -h "^Preset db_reduction: " "$TMP/stdout" "$TMP/stderr" | grep -q "INI value equal to the default counts as not given" \
  || fail "G13: the preset log line does not say what an INI default does"
run -in "$IN" -out "$TMP/g13p.tsv" -recon_fasta "$DB" -shortlist_out "$TMP/g13p.sl.tsv" -tag_length 3 || fail "G13: plain run failed"
grep -hi "^Preset \|recipe" "$TMP/stdout" "$TMP/stderr" && fail "G13: a shortlist run without -preset logs a preset or recipe"

# ---- G14 ----
run -in "$IN" -out "$TMP/g14.tsv" -params_out "$TMP/g14.ini" || fail "G14: -params_out run failed"
cmp -s "$TMP/g14.tsv" "$TMP/g4d.tsv" || fail "G14: -params_out changed -out"
grep -q 'name="version"' "$TMP/g14.ini" || fail "G14: no version in -params_out"
run -ini "$TMP/g14.ini" -out "$TMP/g14b.tsv" || fail "G14: -ini <params_out> failed"
cmp -s "$TMP/g14.tsv" "$TMP/g14b.tsv" || fail "G14: -ini <params_out> gave other tags"
run -in "$IN" -out "$TMP/g14r.tsv" -recon_fasta "$DB" -shortlist_out "$TMP/g14r.sl.tsv" -tag_length 3 -preset db_reduction \
  -params_out "$TMP/g14r.ini" || fail "G14: preset run failed"
run -ini "$TMP/g14r.ini" -out "$TMP/g14r2.tsv" -shortlist_out "$TMP/g14r2.sl.tsv" || fail "G14: preset -ini run failed"
cmp -s "$TMP/g14r.tsv" "$TMP/g14r2.tsv" || fail "G14: the preset run's -ini repeat gave other tags (-tag_length 3 lost)"
grep 'name="preset"' "$TMP/g14r.ini" | grep -q 'value=""' || fail "G14: the preset run's INI names a preset"
grep 'name="shortlist_max_evalue"' "$TMP/g14r.ini" | grep -q 'value="100' || fail "G14: the preset run's INI lacks -shortlist_max_evalue 100"
grep 'name="shortlist_gapped"' "$TMP/g14r.ini" | grep -q 'value="on"' || fail "G14: the preset run's INI lacks -shortlist_gapped on"
grep -q 'name="shortlist_defaults"' "$TMP/g14r.ini" && fail "G14: the INI holds the removed -shortlist_defaults"
# The shortlist rows too (its header lists the preset's values as given in the repeat).
grep -v '^#' "$TMP/g14r.sl.tsv" > "$TMP/side.a"
grep -v '^#' "$TMP/g14r2.sl.tsv" > "$TMP/side.b"
cmp -s "$TMP/side.a" "$TMP/side.b" || fail "G14: the repeat's shortlist rows differ"
run -stream -params_out "$TMP/s.ini" </dev/null && fail "G14: -stream -params_out ran (exit 0)"
for mode in "-probe_input $IN" "-data_paths"; do
  # shellcheck disable=SC2086
  run $mode -params_out "$TMP/m.ini" && fail "G14: $mode -params_out ran (exit 0)"
  grep -q "params_out records the parameters of a tagging run" "$TMP/stderr" || fail "G14: $mode -params_out refused without the reason"
  [ -e "$TMP/m.ini" ] && fail "G14: $mode wrote -params_out"
done
# 1.21: a species run with the bundled taxonomy (-taxdb, -taxonomy_nodes/_names and -species_call_params left
# empty) names the files it read, so -ini repeats it where no taxonomy is found by itself. Without a bundled
# index (no FASTAG_TAXONOMY_DIR, none next to the binary) this check is skipped.
run -in "$IN" -out "$TMP/g14s.tsv" -species_out auto -species_call decoy -extension 2 -params_out "$TMP/g14s.ini"
src=$?
if [ "$src" != 0 ] && grep -q -- "-species: no taxdb" "$TMP/stderr"; then
  echo "cli_review_fixes_test: G14 species -params_out skipped (no bundled taxonomy index)"
elif [ "$src" != 0 ]; then
  cat "$TMP/stderr" >&2; fail "G14: species -params_out run failed (exit $src)"
else
  for o in taxdb taxonomy_nodes taxonomy_names species_call_params; do
    v=$(grep "<ITEM name=\"$o\" " "$TMP/g14s.ini" | sed -n 's/.* value="\([^"]*\)".*/\1/p')
    [ -n "$v" ] || { fail "G14: the species run's -params_out leaves -$o empty"; continue; }
    [ -f "$v" ] || fail "G14: the species run's -params_out names -$o $v, not a file"
  done
  mkdir -p "$TMP/notax"
  FASTAG_TAXONOMY_DIR="$TMP/notax" run -ini "$TMP/g14s.ini" -out "$TMP/g14s2.tsv" \
    || { cat "$TMP/stderr" >&2; fail "G14: -ini <the species run's -params_out> failed without a bundled taxonomy"; }
  for f in tsv species.tsv; do
    cmp -s "$TMP/g14s.$f" "$TMP/g14s2.$f" || fail "G14: the species run's -ini repeat gave another g14s.$f"
  done
fi

[ "$nfail" = 0 ] || { echo "cli_review_fixes_test: $nfail failures" >&2; exit 1; }
echo "cli_review_fixes_test: passed"
