#!/usr/bin/env bash
# -search_engine msfragger (1.13, backlog #18) against the real binary, on
# Ecoli_MS2_small.mzML and fixtures/Ecoli_shortlist.fasta:
#   a. with -fasta_out: exit 0; the config is a complete fragger.params naming
#      -fasta_out with the run's tolerances (separate precursor lower/upper/
#      units, true tolerance equal), mods and 0 as mass_offsets; -fasta_out is
#      the Sage run's -fasta_out followed by one reversed rev_ decoy per entry;
#   b. the shared outputs (-out, -recon_out, -shortlist_out) equal the Sage run's;
#   c. without -fasta_out a database without decoys is refused, nothing
#      written; a target-decoy database (rev_ on half the entries) is accepted;
#      -search_decoy_prefix sets the prefix of the appended decoys;
#   d. -search_config_template with msfragger is refused;
#   e. no mass offsets exported, num_threads is -threads (-search_shifts,
#      removed in 1.14, stops a run since 1.21: removed_options_cli_test);
#   f. decoys never enter the protease background: sage = msfragger on a
#      decoy-heavy database, and Sage's protease call on it equals the one on
#      the same targets without the decoys (no FASTAG_PREV_BIN needed); with
#      FASTAG_PREV_BIN the Sage and Comet hand-off outputs and logs equal that
#      build's (FASTAG_IDENTITY_REQUIRED=1: fail when it is unset);
#   h. the by-engine export defaults (isotope errors, missed cleavages,
#      precursor window, N-terminal acetylation);
#   i. -preset db_reduction (1.21; the implicit shortlist recipe of 1.15.4 to
#      1.20, at -shortlist_max_evalue 10): the shortlist and exports equal a run
#      that gives its values (-shortlist_gapped on -shortlist_max_evalue 100
#      -shortlist_min_spectra 1 -recon_min_length 6 -recon_missed_cleavages 2),
#      log and shortlist header say so; without the preset every engine keeps
#      the plain defaults; a value on the command line or in an INI (other than
#      the default) wins, an INI value equal to the default does not;
# Cases a, b and f give the four options explicitly (1.13.1 values, gapped on),
# so Sage and MSFragger runs share one shortlist.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
BIN="$1"
FIX="$2"     # test/fixtures
DATA="$3"    # data/digest
IN="$FIX/Ecoli_MS2_small.mzML"
DB="$FIX/Ecoli_shortlist.fasta"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
export FASTAG_DIGEST_DIR="$DATA"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-msfragger-cli.XXXXXX") || exit 1
# Windows (MSYS): the native binary and python see C:/..., not /tmp/...; compare and pass that form.
command -v cygpath >/dev/null 2>&1 && TMP=$(cygpath -m "$TMP")
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
ARGS=(-in "$IN" -recon_fasta "$DB" -tag_length 4 -extension 1 -fragment_tolerance 0.5
      -fragment_tolerance_unit Da -fixed_modifications 'Carbamidomethyl (C)'
      -variable_modifications 'Oxidation (M)' 'Acetyl (Protein N-term)'
      -search_precursor_tolerance 15 -search_isotope_errors 2 -search_missed_cleavages 1 -threads 2
      -shortlist_gapped on -shortlist_max_evalue 0.1 -recon_min_length 0 -recon_missed_cleavages 1)
run() {
  local d=$1; shift
  mkdir -p "$d"
  ( cd "$d" && "$BIN" "${ARGS[@]}" "$@" > run.log 2>&1 ) || { cat "$d/run.log" >&2; fail "$(basename "$d"): exit non-zero"; }
}
key() { sed -n "s/^$2 = //p" "$1"; }
# fasta2tsv FASTA: id<TAB>sequence per entry
fasta2tsv() { awk '/^>/ { if (id != "") print id "\t" seq; id = substr($1, 2); seq = ""; next } { seq = seq $0 } END { if (id != "") print id "\t" seq }' "$1"; }

# ---- a/b
run "$TMP/s" -out t.tsv -recon_out r.tsv -shortlist_out sl.tsv -fasta_out red.fasta -search_config_out sage.json
run "$TMP/m" -out t.tsv -recon_out r.tsv -shortlist_out sl.tsv -fasta_out red.fasta -search_config_out fragger.params \
  -search_engine msfragger
C="$TMP/m/fragger.params"
head -1 "$C" | grep -q '^# MSFragger-4.4.1 parameters written by FASTag' || fail "a: no MSFragger header"
[ "$(key "$C" database_name)" = red.fasta ] || fail "a: database_name is not -fasta_out"
[ "$(key "$C" precursor_mass_lower)" = -15 ] && [ "$(key "$C" precursor_mass_upper)" = 15 ] \
  && [ "$(key "$C" precursor_mass_units)" = 1 ] || fail "a: precursor window"
[ "$(key "$C" precursor_true_tolerance)" = 15 ] && [ "$(key "$C" precursor_true_units)" = 1 ] || fail "a: true tolerance"
[ "$(key "$C" fragment_mass_tolerance)" = 0.5 ] && [ "$(key "$C" fragment_mass_units)" = 0 ] || fail "a: fragment tolerance"
[ "$(key "$C" isotope_error)" = 0/1/2 ] || fail "a: isotope_error"
[ "$(key "$C" mass_offsets)" = 0 ] || fail "a: mass_offsets is not 0"
[ "$(key "$C" decoy_prefix)" = rev_ ] || fail "a: decoy_prefix"
[ "$(key "$C" add_C_cysteine)" = 57.021464 ] || fail "a: fixed CAM"
[ "$(key "$C" variable_mod_01)" = "15.994915 M 3" ] && [ "$(key "$C" variable_mod_02)" = "42.010565 [^ 1" ] \
  || fail "a: variable mods"
grep -q '^variable_mod_03' "$C" && fail "a: an unused variable slot is written"
[ "$(key "$C" search_enzyme_cut_1)" = KR ] && [ "$(key "$C" search_enzyme_nocut_1)" = P ] \
  && [ "$(key "$C" allowed_missed_cleavage_1)" = 1 ] || fail "a: enzyme"
grep -q 'reversed decoys' "$TMP/m/run.log" || fail "a: the log does not report the decoys"
fasta2tsv "$TMP/s/red.fasta" > "$TMP/s.tsv"
fasta2tsv "$TMP/m/red.fasta" > "$TMP/m.tsv"
n=$(wc -l < "$TMP/s.tsv" | tr -d ' ')
[ "$n" -ge 3 ] || fail "a: the Sage run's FASTA holds $n entries"
[ "$(wc -l < "$TMP/m.tsv" | tr -d ' ')" -eq $((2 * n)) ] || fail "a: not one decoy per entry"
head -n "$n" "$TMP/m.tsv" | cmp -s - "$TMP/s.tsv" || fail "a: the targets differ from the Sage run's -fasta_out"
tail -n "$n" "$TMP/m.tsv" > "$TMP/side.b"
awk -F'\t' '{ s = ""; for (i = length($2); i > 0; --i) s = s substr($2, i, 1); print "rev_" $1 "\t" s }' "$TMP/s.tsv" \
  | cmp -s - "$TMP/side.b" || fail "a: the decoys are not the reversed targets with rev_"
grep -q '(no decoys)' "$TMP/s/run.log" || fail "a: the Sage run's log changed"
for f in t.tsv r.tsv sl.tsv; do cmp -s "$TMP/s/$f" "$TMP/m/$f" || fail "b: $f differs between sage and msfragger"; done

# ---- c
mkdir -p "$TMP/c1"
( cd "$TMP/c1" && "$BIN" "${ARGS[@]}" -out t.tsv -search_config_out f.params -search_engine msfragger > run.log 2>&1 ) \
  && fail "c: a database without a decoy set is accepted"
grep -q 'MSFragger generates no decoys' "$TMP/c1/run.log" || { cat "$TMP/c1/run.log" >&2; fail "c: no refusal message"; }
[ -e "$TMP/c1/f.params" ] && fail "c: the refused config was written"
# A target-decoy database: every entry and its reversed rev_ twin.
fasta2tsv "$DB" | grep -v '^rev_' | awk -F'\t' '{ print ">" $1 "\n" $2 } { s = ""; for (i = length($2); i > 0; --i) s = s substr($2, i, 1); d = d ">rev_" $1 "\n" s "\n" } END { printf "%s", d }' > "$TMP/td.fasta"
mkdir -p "$TMP/c2"
( cd "$TMP/c2" && "$BIN" "${ARGS[@]/$DB/$TMP/td.fasta}" -out t.tsv -search_config_out f.params -search_engine msfragger \
    > run.log 2>&1 ) || { cat "$TMP/c2/run.log" >&2; fail "c: a target-decoy database is refused"; }
[ "$(key "$TMP/c2/f.params" database_name)" = "$TMP/td.fasta" ] || fail "c: database_name is not the input database"
grep -q "entries with the decoy prefix 'rev_'" "$TMP/c2/run.log" || fail "c: no decoy count in the log"
run "$TMP/c3" -out t.tsv -fasta_out red.fasta -search_config_out f.params -search_engine msfragger -search_decoy_prefix XXX_
[ "$(key "$TMP/c3/f.params" decoy_prefix)" = XXX_ ] || fail "c: -search_decoy_prefix not in the config"
[ "$(grep -c '^>XXX_' "$TMP/c3/red.fasta")" -eq "$n" ] || fail "c: the decoys do not carry -search_decoy_prefix"

# ---- d
mkdir -p "$TMP/d"
echo "x = 1" > "$TMP/d/t.params"
( cd "$TMP/d" && "$BIN" "${ARGS[@]}" -out t.tsv -fasta_out r.fasta -search_config_out f.params -search_engine msfragger \
    -search_config_template t.params > run.log 2>&1 ) && fail "d: -search_config_template with msfragger accepted"
grep -q 'needs -search_engine comet' "$TMP/d/run.log" || fail "d: no refusal message"

# ---- e: no mass offsets
run "$TMP/e1" -out t.tsv -fasta_out red.fasta -search_config_out f.params -search_engine msfragger
[ "$(key "$TMP/e1/f.params" mass_offsets)" = 0 ] && [ "$(key "$TMP/e1/f.params" localize_delta_mass)" = 0 ] \
  || fail "e: mass offsets exported"
[ "$(key "$TMP/e1/f.params" num_threads)" = 2 ] || fail "e: num_threads is not -threads"
# ---- f: decoys stay out of the protease background (sage and msfragger alike),
# and with FASTAG_PREV_BIN (a build without -search_engine msfragger) the Sage
# and Comet hand-off outputs are byte-identical to it. The database has many
# W-only rev_ and DECOY_ entries, so counting them would move the background.
{ cat "$DB"; for i in $(seq 1 40); do printf '>rev_W%d\n%s\n>DECOY_W%d\n%s\n' $i "$(printf 'W%.0s' $(seq 1 300))" $i "$(printf 'W%.0s' $(seq 1 300))"; done; } > "$TMP/skew.fasta"
# The in-silico chymotryptic MGF at 20 ppm, so the protease check is scored
# against the database background (a Da run is never scored).
# The forced tryptic shortlist keeps no protein; a background keeps -fasta_out
# from being empty (1.14: an empty one is not written, exit 13).
printf '>BG1 host protein\nMKWVTFISLLLLFSSAYSRGVFRR\n' > "$TMP/bg.fasta"
SK=(-in "$FIX/chymo_insilico.mgf" -recon_fasta "$TMP/skew.fasta" -fragment_tolerance 20 -fragment_tolerance_unit ppm
    -shortlist_background "$TMP/bg.fasta" -shortlist_force -threads 2 -shortlist_gapped on -shortlist_max_evalue 0.1 -recon_min_length 0 -recon_missed_cleavages 1)
runf() { local d=$1 bin=$2; shift 2; mkdir -p "$d"; ( cd "$d" && "$bin" "${SK[@]}" -out t.tsv -shortlist_out sl.tsv "$@" > run.log 2>&1 ) || { cat "$d/run.log" >&2; fail "f: $(basename "$d") exit non-zero"; }; }
runf "$TMP/fs" "$BIN" -fasta_out red.fasta -search_config_out sage.json
runf "$TMP/fm" "$BIN" -fasta_out red.fasta -search_config_out f.params -search_engine msfragger
for f in t.tsv sl.tsv; do cmp -s "$TMP/fs/$f" "$TMP/fm/$f" || fail "f: $f differs between sage and msfragger on the decoy-heavy database"; done
grep -q '^# protease: non_tryptic Chymotrypsin' "$TMP/fs/sl.tsv" || fail "f: the protease check was not scored"
# Lines of a run log matching a pattern, with every path the test passes in
# masked: a checkout or work path that contains "protease" (e.g. a tree under
# /scratch/.../protease-dev) must not turn a path-bearing line, such as the
# decoy count of the fixture FASTA, into a protease line.
loglines() { local pat=$1 l; while IFS= read -r l; do
    l=${l//"$TMP"/<tmp>}; l=${l//"$FIX"/<fix>}; l=${l//"$DATA"/<data>}; l=${l//"$BIN"/<bin>}
    printf '%s\n' "$l"; done < "$2" | grep -i "$pat"; }
loglines 'protease\|chymotrypsin\|fits' "$TMP/fs/run.log" | sed 's#<tmp>/f[sm]#<run>#g' > "$TMP/side.a"
loglines 'protease\|chymotrypsin\|fits' "$TMP/fm/run.log" | sed 's#<tmp>/f[sm]#<run>#g' > "$TMP/side.b"
diff "$TMP/side.a" "$TMP/side.b" > /dev/null \
  || fail "f: the protease call differs between sage and msfragger"
# The same targets without the decoys: the background, and so the call, is equal.
SKT=()
for x in "${SK[@]}"; do [ "$x" = "$TMP/skew.fasta" ] && SKT+=("$DB") || SKT+=("$x"); done
mkdir -p "$TMP/ft"
( cd "$TMP/ft" && "$BIN" "${SKT[@]}" -out t.tsv -shortlist_out sl.tsv -fasta_out red.fasta -search_config_out sage.json \
    > run.log 2>&1 ) || { cat "$TMP/ft/run.log" >&2; fail "f: ft exit non-zero"; }
grep -q -- "-recon_fasta $DB" <<< "${SKT[*]}" || fail "f: the target-only run does not use $DB"
grep '^# protease' "$TMP/fs/sl.tsv" > "$TMP/side.a"
grep '^# protease' "$TMP/ft/sl.tsv" > "$TMP/side.b"
diff "$TMP/side.a" "$TMP/side.b" > /dev/null \
  || fail "f: the sl.tsv protease call moves when decoys are added (decoys in the background)"
loglines 'protease' "$TMP/fs/run.log" > "$TMP/side.a"
loglines 'protease' "$TMP/ft/run.log" > "$TMP/side.b"
diff "$TMP/side.a" "$TMP/side.b" > /dev/null \
  || fail "f: the logged protease check moves when decoys are added (decoys in the background)"
if [ -z "${FASTAG_PREV_BIN:-}" ] && [ "${FASTAG_IDENTITY_REQUIRED:-0}" = 1 ]; then
  fail "f: FASTAG_IDENTITY_REQUIRED=1 but FASTAG_PREV_BIN is unset"
fi
if [ -n "${FASTAG_PREV_BIN:-}" ]; then
  for eng in sage comet; do
    X=(-fasta_out red.fasta -search_config_out cfg -search_engine $eng)
    runf "$TMP/fp_$eng" "$FASTAG_PREV_BIN" "${X[@]}"
    runf "$TMP/fn_$eng" "$BIN" "${X[@]}"
    for f in t.tsv sl.tsv red.fasta cfg; do
      cmp -s "$TMP/fp_$eng/$f" "$TMP/fn_$eng/$f" || fail "f: $eng $f differs from FASTAG_PREV_BIN"
    done
    grep -v 'took\|Peak Memory' "$TMP/fp_$eng/run.log" > "$TMP/side.a"
    grep -v 'took\|Peak Memory' "$TMP/fn_$eng/run.log" > "$TMP/side.b"
    diff "$TMP/side.a" "$TMP/side.b" > /dev/null \
      || fail "f: $eng log differs from FASTAG_PREV_BIN"
  done
  echo "f: sage and comet hand-off outputs equal FASTAG_PREV_BIN"
fi
# ---- h: without -search_isotope_errors MSFragger gets its own default 0..3, Sage none; an explicit 0 stays 0
HARGS=(-in "$IN" -recon_fasta "$DB" -tag_length 4 -extension 1 -fragment_tolerance 0.5 -fragment_tolerance_unit Da
       -out t.tsv -shortlist_out sl.tsv -fasta_out red.fasta -threads 2)
runh() {
  local d=$1; shift
  mkdir -p "$d"
  ( cd "$d" && "$BIN" "${HARGS[@]}" "$@" > run.log 2>&1 ) || { cat "$d/run.log" >&2; fail "$(basename "$d"): exit non-zero"; }
}
runh "$TMP/h1" -search_config_out f.params -search_engine msfragger
[ "$(key "$TMP/h1/f.params" isotope_error)" = 0/1/2/3 ] || fail "h: msfragger default isotope_error is not 0/1/2/3"
runh "$TMP/h2" -search_config_out f.params -search_engine msfragger -search_isotope_errors 0
[ "$(key "$TMP/h2/f.params" isotope_error)" = 0 ] || fail "h: an explicit -search_isotope_errors 0 is not kept"
runh "$TMP/h3" -search_config_out sage.json
grep -q '"isotope_errors": \[0, 0\]' "$TMP/h3/sage.json" || fail "h: the Sage default isotope errors changed"
# the other by-engine defaults: MSFragger 2 missed cleavages, 20 ppm, protein N-terminal acetylation;
# Sage keeps -recon_missed_cleavages, 10 ppm and no acetylation; explicit values are kept
H1=$TMP/h1/f.params
[ "$(key "$H1" allowed_missed_cleavage_1)" = 2 ] || fail "h: msfragger default missed cleavages are not 2"
[ "$(key "$H1" precursor_mass_upper)" = 20 ] && [ "$(key "$H1" precursor_true_tolerance)" = 20 ] \
  || fail "h: msfragger default precursor tolerance is not 20 ppm"
[ "$(key "$H1" variable_mod_01)" = "42.010565 [^ 1" ] || fail "h: msfragger default lacks protein N-terminal acetylation"
runh "$TMP/h4" -search_config_out f.params -search_engine msfragger -search_missed_cleavages 1 \
  -search_precursor_tolerance 10 -search_nterm_acetyl no
[ "$(key "$TMP/h4/f.params" allowed_missed_cleavage_1)" = 1 ] && [ "$(key "$TMP/h4/f.params" precursor_mass_upper)" = 10 ] \
  || fail "h: explicit missed cleavages / tolerance are not kept"
grep -q '^variable_mod_01' "$TMP/h4/f.params" && fail "h: -search_nterm_acetyl no still writes the modification"
# (Sage follows -recon_missed_cleavages: 1 by default, 2 under -preset db_reduction; 1.21, the recipe set 2 until 1.20)
grep -q '"missed_cleavages": 1,' "$TMP/h3/sage.json" && grep -q '"ppm": \[-10, 10\]' "$TMP/h3/sage.json" \
  || fail "h: the Sage default missed cleavages or precursor tolerance changed"
runh "$TMP/h3p" -search_config_out sage.json -preset db_reduction
grep -q '"missed_cleavages": 2,' "$TMP/h3p/sage.json" || fail "h: -preset db_reduction: Sage missed cleavages not 2"
grep -q '42\.01' "$TMP/h3/sage.json" && fail "h: Sage got protein N-terminal acetylation by default"
echo "h: isotope error, missed cleavage, tolerance and acetylation defaults by engine"
# ---- i: -preset db_reduction (1.21; the implicit recipe of every tryptic shortlist run from 1.15.4 to 1.20, any
# engine, at E-value 10; HARGS give -tag_length and -extension, so the preset sets the other five)
REC=(-shortlist_gapped on -shortlist_max_evalue 100 -shortlist_min_spectra 1 -recon_min_length 6 -recon_missed_cleavages 2)
ALL='-shortlist_min_spectra 1, -shortlist_gapped on, -recon_min_length 6, -shortlist_max_evalue 100, -recon_missed_cleavages 2'
I=(-recon_out r.tsv -search_config_out cfg)
plog() { grep -h '^Preset ' "$@"; }  # the -preset log line
runh "$TMP/i1" "${I[@]}" -search_engine msfragger -preset db_reduction
runh "$TMP/i2" "${I[@]}" -search_engine msfragger "${REC[@]}"
for f in t.tsv r.tsv red.fasta cfg; do cmp -s "$TMP/i1/$f" "$TMP/i2/$f" || fail "i: $f differs from the explicit preset values"; done
grep -v '^# preset db_reduction' "$TMP/i1/sl.tsv" > "$TMP/side.a"
diff "$TMP/side.a" "$TMP/i2/sl.tsv" > /dev/null || fail "i: sl.tsv differs from the explicit preset values"
grep -q '^# settings: max_evalue 100, min_spectra 1, gapped yes,' "$TMP/i1/sl.tsv" || fail "i: shortlist header settings"
grep -qxF "# preset db_reduction (doc/SHORTLIST.md): $ALL" "$TMP/i1/sl.tsv" || fail "i: shortlist header lacks the preset line"
grep -qF "Preset db_reduction: $ALL;" "$TMP/i1/run.log" || fail "i: no log line for the preset"
grep -q 'min tag length 6 (preset db_reduction)' "$TMP/i1/run.log" || fail "i: recon min length not logged as the preset's"
grep -q '^# preset\|recipe' "$TMP/i2/sl.tsv" && fail "i: a preset or recipe in the header of a run without -preset"
plog "$TMP/i2/run.log" && fail "i: a preset logged without -preset"
# every option of the preset given: the preset sets nothing, says so, and the outputs equal the explicit run
runh "$TMP/i2p" "${I[@]}" -search_engine msfragger "${REC[@]}" -preset db_reduction
grep -q 'Preset db_reduction: every option given;' "$TMP/i2p/run.log" || fail "i: no 'every option given' log line"
for f in t.tsv r.tsv sl.tsv red.fasta cfg; do cmp -s "$TMP/i2/$f" "$TMP/i2p/$f" || fail "i: $f: a preset that sets nothing changed it"; done
# Sage takes the same preset; without it every engine keeps its plain defaults and derives the length
runh "$TMP/i3" "${I[@]}" -preset db_reduction
grep -q '^# settings: max_evalue 100, min_spectra 1, gapped yes,' "$TMP/i3/sl.tsv" || fail "i: Sage did not take the preset"
runh "$TMP/i3p" "${I[@]}"
grep -q '^# settings: max_evalue 0.1, min_spectra 2, gapped no,' "$TMP/i3p/sl.tsv" || fail "i: without -preset: Sage shortlist settings changed"
grep -q '^# preset\|recipe' "$TMP/i3p/sl.tsv" && fail "i: without -preset the header names a preset or recipe"
plog "$TMP/i3p/run.log" && fail "i: without -preset a preset was logged"
grep -q 'min tag length [0-9]* (derived)' "$TMP/i3p/run.log" || fail "i: without -preset: recon min length not derived"
runh "$TMP/i3m" "${I[@]}" -search_engine msfragger
grep -q '^# settings: max_evalue 0.1, min_spectra 2, gapped no,' "$TMP/i3m/sl.tsv" || fail "i: without -preset: MSFragger shortlist settings changed"
# a shortlist output alone (no -search_config_out) takes the preset too
runh "$TMP/i4" -recon_out r.tsv -search_engine msfragger -preset db_reduction
grep -q '^# preset db_reduction' "$TMP/i4/sl.tsv" || fail "i: no preset with -shortlist_out alone"
# explicit values win, the rest stay the preset's (a value equal to the default counts: it is on the command line)
runh "$TMP/i5" "${I[@]}" -search_engine msfragger -preset db_reduction -shortlist_max_evalue 0.1 -recon_min_length 0 -recon_missed_cleavages 1
grep -q '^# settings: max_evalue 0.1, min_spectra 1, gapped yes,' "$TMP/i5/sl.tsv" || fail "i: explicit -shortlist_max_evalue lost"
grep -qx '# preset db_reduction (doc/SHORTLIST.md): -shortlist_min_spectra 1, -shortlist_gapped on' "$TMP/i5/sl.tsv" \
  || fail "i: header lists a preset value the command line set"
grep -q 'min tag length [0-9]* (derived)' "$TMP/i5/run.log" || fail "i: explicit -recon_min_length 0 lost"
# an INI value other than the default wins too
( cd "$TMP/i5" && "$BIN" -write_ini x.ini > /dev/null 2>&1 ) || fail "i: -write_ini"
sed 's/name="recon_min_length" value="0"/name="recon_min_length" value="7"/' "$TMP/i5/x.ini" > "$TMP/i5/y.ini"
grep -q 'name="recon_min_length" value="7"' "$TMP/i5/y.ini" || fail "i: INI edit"
# (min length 7 places nothing here; the background keeps -fasta_out from being empty)
runh "$TMP/i6" "${I[@]}" -search_engine msfragger -ini "$TMP/i5/y.ini" -shortlist_background "$TMP/bg.fasta" -preset db_reduction
grep -q 'min tag length 7 (set)' "$TMP/i6/run.log" || fail "i: the INI -recon_min_length 7 lost"
grep '^# preset db_reduction' "$TMP/i6/sl.tsv" | grep -q -- '-recon_min_length' && fail "i: header lists the INI value as the preset's"
grep '^# preset db_reduction' "$TMP/i6/sl.tsv" | grep -q -- '-shortlist_max_evalue 100' || fail "i: the INI run lost the preset's other values"
# ... but an INI value equal to the default does not (an INI cannot tell it from no value): the preset sets it
runh "$TMP/i6d" "${I[@]}" -search_engine msfragger -ini "$TMP/i5/x.ini" -preset db_reduction
grep -q 'min tag length 6 (preset db_reduction)' "$TMP/i6d/run.log" || fail "i: an INI value equal to the default won over the preset"
for f in t.tsv r.tsv sl.tsv red.fasta cfg; do cmp -s "$TMP/i1/$f" "$TMP/i6d/$f" || fail "i: $f: an INI at the defaults changed the preset run"; done
# a shortlist protease other than trypsin keeps the plain defaults without the preset
runh "$TMP/i7" "${I[@]}" -search_engine msfragger -shortlist_protease auto
grep -q '^# preset\|recipe' "$TMP/i7/sl.tsv" && fail "i: a preset or recipe with -shortlist_protease auto"
grep -q '^# settings: max_evalue 0.1, min_spectra 2, gapped no,' "$TMP/i7/sl.tsv" || fail "i: -shortlist_protease auto settings changed"
echo "i: -preset db_reduction, the plain defaults without it, explicit values and a non-default INI value win"
echo "msfragger_cli_test: all checks passed"
