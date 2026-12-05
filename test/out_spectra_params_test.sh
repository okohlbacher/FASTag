#!/usr/bin/env bash
# The -out_spectra compatibility shim (1.12 P3): at defaults the exported
# mzML lists exactly the "parameter: <name>" entries 1.11 wrote
# (FASTag::Cli::kLegacyOutSpectraParameters, printed by cli_param_test), so
# options added in 1.12 do not change the exported bytes. A legacy option at a
# non-default value is still listed with that value.
#
# Compared as sets: the ORDER follows OpenMS's MetaInfoRegistry, i.e. the
# order in which the process first registered each name, and that differs
# between inputs (on this fixture TOPPBase's common options come right after
# -out, on the gate's PXD010783 case they come last) -- identically for 1.11
# and this binary. The gate compares the bytes.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
BIN="$1"
LIST="$2"   # cli_param_test
IN="$3"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-outspectra-test.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
names() { tr -d '\r' < "$1" | grep -o 'name="parameter: [^"]*"' | sed 's/^name="parameter: //; s/"$//' | LC_ALL=C sort; }

"$LIST" --print-legacy-out-spectra-parameters | tr -d '\r' | LC_ALL=C sort > "$TMP/legacy.txt" || fail "cli_param_test cannot print the list"
[ "$(wc -l < "$TMP/legacy.txt")" -eq 77 ] || fail "the legacy list does not have 77 names"

"$BIN" -in "$IN" -out "$TMP/t.tsv" -out_spectra "$TMP/s.mzML" -threads 2 > "$TMP/log" 2>&1 \
  || { cat "$TMP/log" >&2; fail "FASTag -out_spectra"; }
names "$TMP/s.mzML" > "$TMP/written.txt"
if ! cmp -s "$TMP/legacy.txt" "$TMP/written.txt"; then
  diff "$TMP/legacy.txt" "$TMP/written.txt" | head -10 >&2
  fail "the -out_spectra parameter list at defaults is not the 1.11 list"
fi

"$BIN" -in "$IN" -out "$TMP/t2.tsv" -out_spectra "$TMP/s2.mzML" -max_tags 7 -threads 2 > "$TMP/log" 2>&1 \
  || { cat "$TMP/log" >&2; fail "FASTag -out_spectra -max_tags 7"; }
names "$TMP/s2.mzML" > "$TMP/written2.txt"
cmp -s "$TMP/legacy.txt" "$TMP/written2.txt" || fail "a non-default legacy option changed the list"
tr -d '\r' < "$TMP/s2.mzML" | grep -q 'name="parameter: max_tags" type="xsd:int" value="7"' \
  || tr -d '\r' < "$TMP/s2.mzML" | grep 'parameter: max_tags' | grep -q '"7"' \
  || fail "-max_tags 7 is not listed with its value"
# A 1.12 option set away from its default is listed, a flag as well as a
# string (a flag's registered default never equals its Param value, so the
# shim asks the flag).
"$BIN" -in "$IN" -out "$TMP/t3.tsv" -out_spectra "$TMP/s3.mzML" -pick_profile off -shortlist_force -threads 2 \
  > "$TMP/log" 2>&1 || { cat "$TMP/log" >&2; fail "FASTag -out_spectra -pick_profile off -shortlist_force"; }
names "$TMP/s3.mzML" > "$TMP/written3.txt"
printf 'pick_profile\nshortlist_force\n' | cat - "$TMP/legacy.txt" | LC_ALL=C sort > "$TMP/want3.txt"
cmp -s "$TMP/want3.txt" "$TMP/written3.txt" || { diff "$TMP/want3.txt" "$TMP/written3.txt" >&2; fail "non-default 1.12 options are not listed exactly"; }
tr -d '\r' < "$TMP/s3.mzML" | grep 'parameter: pick_profile' | grep -q '"off"' || fail "-pick_profile off is not listed with its value"
tr -d '\r' < "$TMP/s3.mzML" | grep 'parameter: shortlist_force' | grep -q '"true"' || fail "-shortlist_force is not listed as true"
# 1.21: options of the frozen list that are no longer registered (-mzpeak_read_memory) are still written,
# with the value 1.20 wrote: the list above at defaults is the full 77 names.
tr -d '\r' < "$TMP/s.mzML" | grep 'parameter: mzpeak_read_memory' | grep -q 'value="0"' \
  || fail "the frozen -mzpeak_read_memory is not written as 0"
# 1.21: frozen names of merged options keep the value the 1.20 spelling of the run wrote (-columns proforma was
# -proforma, -subsample 50 was -subsample_spectra 50), and the merged option is not listed apart: the list is the
# 1.11 list, as the 1.20 spelling's. -columns with terminus is listed as 1.20's -terminus (not frozen), never as
# -columns.
"$BIN" -in "$IN" -out "$TMP/t5.tsv" -out_spectra "$TMP/s5.mzML" -columns proforma -subsample 50 -threads 2 \
  > "$TMP/log" 2>&1 || { cat "$TMP/log" >&2; fail "FASTag -out_spectra -columns proforma -subsample 50"; }
names "$TMP/s5.mzML" > "$TMP/written5.txt"
cmp -s "$TMP/legacy.txt" "$TMP/written5.txt" || { diff "$TMP/legacy.txt" "$TMP/written5.txt" >&2; fail "merged options: the list is not the 1.11 list"; }
tr -d '\r' < "$TMP/s5.mzML" | grep 'parameter: proforma"' | grep -q '"true"' || fail "-columns proforma: the frozen proforma is not true"
tr -d '\r' < "$TMP/s5.mzML" | grep 'parameter: res_conf"' | grep -q '"false"' || fail "the frozen res_conf is not false"
tr -d '\r' < "$TMP/s5.mzML" | grep 'parameter: subsample_spectra"' | grep -q '"50"' || fail "-subsample 50: the frozen subsample_spectra is not 50"
"$BIN" -in "$IN" -out "$TMP/t6.tsv" -out_spectra "$TMP/s6.mzML" -columns terminus -threads 2 > "$TMP/log" 2>&1 \
  || { cat "$TMP/log" >&2; fail "FASTag -out_spectra -columns terminus"; }
names "$TMP/s6.mzML" > "$TMP/written6.txt"
printf 'terminus\n' | cat - "$TMP/legacy.txt" | LC_ALL=C sort > "$TMP/want6.txt"
cmp -s "$TMP/want6.txt" "$TMP/written6.txt" || { diff "$TMP/want6.txt" "$TMP/written6.txt" >&2; fail "-columns terminus is not listed as -terminus"; }
tr -d '\r' < "$TMP/s6.mzML" | grep 'parameter: terminus"' | grep -q '"true"' || fail "-columns terminus: terminus is not true"
# 1.21 renames (Q22): the frozen 1.20 names carry the new options' values, and the new names are not listed apart.
"$BIN" -in "$IN" -out "$TMP/t7.tsv" -out_spectra "$TMP/s7.mzML" -progress_events -species_min_length 5 -fasta_min_length 9 \
  -db_orientation forward -threads 2 > "$TMP/log" 2>&1 || { cat "$TMP/log" >&2; fail "FASTag -out_spectra with the renamed options"; }
names "$TMP/s7.mzML" > "$TMP/written7.txt"
cmp -s "$TMP/legacy.txt" "$TMP/written7.txt" || { diff "$TMP/legacy.txt" "$TMP/written7.txt" >&2; fail "renamed options: the list is not the 1.11 list"; }
for nv in progress:true species_min_len:5 min_filter_length:9 orientation:forward; do
  tr -d '\r' < "$TMP/s7.mzML" | grep "parameter: ${nv%%:*}\"" | grep -q "\"${nv#*:}\"" \
    || fail "renamed options: the frozen ${nv%%:*} is not ${nv#*:}"
done
# 1.21 flags and renames outside the frozen names (Q21, Q22): listed under their 1.20 names and values, never the
# new names; -params_out (set by the app on every run, Q28) not at all.
"$BIN" -in "$IN" -out "$TMP/t8.tsv" -out_spectra "$TMP/s8.mzML" -uniform_tolerance -keep_subsumed_tags -extension_da_stop \
  -gap_groups -precursor_isotope_errors 0 1 -fragment_tolerance 0.02 -fragment_tolerance_unit Da -params_out "$TMP/p8.ini" \
  -threads 2 > "$TMP/log" 2>&1 || { cat "$TMP/log" >&2; fail "FASTag -out_spectra with the 1.21 flags"; }
for nv in tolerance_by_analyzer:off subsume_tags:off extension_da_stop:on gap_groups:on; do
  tr -d '\r' < "$TMP/s8.mzML" | grep "parameter: ${nv%%:*}\"" | grep -q "\"${nv#*:}\"" \
    || fail "1.21 flags: ${nv%%:*} is not listed as ${nv#*:}"
done
tr -d '\r' < "$TMP/s8.mzML" | grep -q 'parameter: isotope_error"' || fail "-precursor_isotope_errors is not listed as isotope_error"
grep -Eq 'parameter: (uniform_tolerance|keep_subsumed_tags|precursor_isotope_errors|params_out)"' "$TMP/s8.mzML" \
  && fail "a 1.21 name (or -params_out) is listed in -out_spectra"
echo "out_spectra_params_test: passed"
