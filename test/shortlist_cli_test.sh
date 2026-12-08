#!/usr/bin/env bash
# -shortlist_out, -fasta_out and -search_config_out (#5) against the real
# binary, on Ecoli_MS2_small.mzML and fixtures/Ecoli_shortlist.fasta (3 E. coli
# proteins, 30 foreign ones, 3 DECOY_ and 1 rev_ entries):
#   a. prsA, metK and rplF rank 1-3 and are kept; no foreign protein reaches
#      -shortlist_min_spectra; no decoy is kept or written to -fasta_out;
#   b. -fasta_out holds exactly the kept proteins, verbatim but rewrapped,
#      then the background, without its decoys and without duplicates; a
#      background duplicate of a protein the shortlist left out is written once;
#   c. every shared output (-out, -recon_out, -delta_out, -massgap_out,
#      -recon_id_out as idXML and mzid) is identical with and without the new
#      options; with FASTAG_BASELINE_BIN also identical to that release
#      (an older one at the legacy defaults, tools/baseline_compat.sh);
#   d. the options at their defaults equal no options;
#   e. -threads 1, 4 and 8 give the same shortlist, FASTA and configuration;
#   f. without -recon_out the shortlist is written and no placement TSV;
#   g. the Sage configuration names the reduced FASTA and the run's
#      tolerances and mods; the Comet one merges into a template;
#   h. the protease check: an in-silico chymotryptic run refuses the FASTA and
#      the configuration (shortlist written, non-zero exit) unless
#      -shortlist_force; with -shortlist_out alone nothing is withheld (WARN,
#      exit 0); a Da run is inconclusive and proceeds.
#   i. 1.14: a reduced database without a protein (no protein reaches
#      -shortlist_min_spectra, no background) is not written, nor the
#      configuration naming it; a stale file is removed, the shortlist and the
#      tag TSV are written, the run exits 13 with an ERROR; with a background
#      the FASTA holds it and the run exits 0.
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
BIN="$1"
# A baseline (FASTAG_BASELINE_BIN) that predates a default change (#178): tools/baseline_compat.sh gives this
# build's compared runs the legacy values (bc_extra) and strips them from the baseline's arguments (bc_base).
. "$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)/tools/baseline_compat.sh"
export LC_ALL=C LANG=C  # sort, comm and join in the C order whatever the caller's locale
FIX="$2"     # test/fixtures
DATA="$3"    # data/digest
SRC=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
IN="$FIX/Ecoli_MS2_small.mzML"
DB="$FIX/Ecoli_shortlist.fasta"
CHYMO="$FIX/chymo_insilico.mgf"

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
export FASTAG_DIGEST_DIR="$DATA"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-shortlist-cli.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
PY="${FASTAG_PYTHON:-python3}"
"$PY" -c 'import sys; sys.exit(sys.version_info < (3, 9))' 2>/dev/null || PY=""
# canon FILE FASTAG_VERSION [OPENMS_VERSION]: the file with dates, versions and random XML ids masked
# (tools/baseline_canon.py)
canon() { "$PY" "$SRC/tools/baseline_canon.py" "$@"; }
VERSION=$("$BIN" --help 2>&1 | sed -n 's/^Version: \([^ ]*\).*/\1/p' | head -1)
# The OpenMS version a binary reports ("Version: 1.17.0 (OpenMS 3.7.0-...)"): a baseline built against
# another OpenMS writes another one into the mzIdentML's AnalysisSoftware.
oms() { "$1" --help 2>&1 | tr -d '\r' | sed -n 's/^Version: [^ ]* (OpenMS \([^)]*\)).*/\1/p' | head -1; }
OMS=$(oms "$BIN")

# The fixture's MS2 is ion trap.
ARGS=(-in "$IN" -recon_fasta "$DB" -tag_length 4 -extension 1 -fragment_tolerance 0.5
      -fragment_tolerance_unit Da)
# (1.21: a shortlist run without -preset db_reduction is at each option's default; section r tests the preset)
# run DIR BIN EXTRA...: one run in DIR, relative output names
run() {
  local d=$1 bin=$2; shift 2
  mkdir -p "$d"
  local args=("${ARGS[@]}" "$@")
  if [ "$bin" = "$BIN" ]; then args+=(${BC_EXTRA[@]+"${BC_EXTRA[@]}"})
  else bc_base_into args "${args[@]}" || fail "the baseline cannot take: ${ARGS[*]} $*"; fi
  ( cd "$d" && "$bin" "${args[@]}" > run.log 2>&1 ) || { cat "$d/run.log" >&2; fail "$(basename "$d"): exit non-zero"; }
}
# col TSV NAME: column NAME of the shortlist, data rows only (no '#' lines)
rows() { tr -d '\r' < "$1" | grep -v '^#' | tail -n +2; }
SHARED=(-out t.tsv -recon_out r.tsv -delta_out d.tsv -massgap_out m.tsv)
BC_EXTRA=()
if [ -n "${FASTAG_BASELINE_BIN:-}" ]; then
  [ -x "$FASTAG_BASELINE_BIN" ] || fail "FASTAG_BASELINE_BIN=$FASTAG_BASELINE_BIN is not executable"
  bc_init "$BIN" "$FASTAG_BASELINE_BIN" || fail "cannot read the options of $BIN or $FASTAG_BASELINE_BIN"
  bc_extra_into BC_EXTRA "${ARGS[@]}" "${SHARED[@]}"
  [ -z "$BC_NOTE" ] || echo "shortlist_cli_test: $BC_NOTE; this build runs with ${BC_EXTRA[*]-}"
fi
NEW=(-shortlist_out sl.tsv -fasta_out red.fasta -search_config_out sage.json)

# ---- a/b: ranking, decoys, the reduced FASTA
run "$TMP/b" "$BIN" "${SHARED[@]}" -recon_id_out ids.idXML "${NEW[@]}" -threads 2
SL="$TMP/b/sl.tsv"
head -1 "$SL" | grep -q 'NOT FDR-controlled' || fail "shortlist header does not say NOT FDR-controlled"
grep -q '^# protease: inconclusive' "$SL" || fail "a Da run's protease check is not inconclusive"
grep -q 'protease check inconclusive' "$TMP/b/run.log" || fail "no inconclusive protease WARN in the log"
top3=$(rows "$SL" | awk -F'\t' '$1 != "-" && $1 <= 3 { print $2 }' | awk '{ print $1 }' | sort | tr '\n' ' ')
[ "$top3" = "VIMSS15329 VIMSS17021 VIMSS17368 " ] || fail "prsA/metK/rplF are not ranks 1-3 (got: $top3)"
rows "$SL" | awk -F'\t' '$1 != "-" && $1 <= 3 && $11 != 1 { bad = 1 } END { exit bad }' || fail "a top-3 protein is not kept"
min_spectra=2
foreign=$(rows "$SL" | awk -F'\t' -v m=$min_spectra '$2 !~ /^VIMSS/ && $12 != "decoy" && $3 >= m' | wc -l | tr -d ' ')
[ "$foreign" = 0 ] || fail "$foreign foreign proteins reach -shortlist_min_spectra"
rows "$SL" | awk -F'\t' '$2 ~ /^(DECOY_|rev_)/ && ($11 != 0 || $12 != "decoy") { bad = 1 } END { exit bad }' \
  || fail "a decoy is kept or not marked decoy"
rows "$SL" | awk -F'\t' 'NF != 12 { bad = 1 } END { exit bad }' || fail "a shortlist row without 12 fields"
grep -E '^>(DECOY_|rev_)' "$TMP/b/red.fasta" && fail "a decoy in -fasta_out"
kept=$(rows "$SL" | awk -F'\t' '$11 == 1 && $12 == "selected" { print $2 }' | sort)
written=$(grep '^>' "$TMP/b/red.fasta" | sed 's/^>//; s/ .*//' | sort)
[ "$kept" = "$written" ] || fail "-fasta_out does not hold exactly the kept proteins"
# verbatim but rewrapped: each written entry's sequence equals the database's
seqs() { awk '/^>/ { if (id) print id "\t" s; id = substr($1, 2); s = ""; next } { s = s $0 } END { if (id) print id "\t" s }' "$1" | sort; }
seqs "$DB" > "$TMP/db.seqs"
seqs "$TMP/b/red.fasta" > "$TMP/red.seqs"
join -t "$(printf '\t')" "$TMP/red.seqs" "$TMP/db.seqs" | awk -F'\t' '$2 != $3 { bad = 1 } END { exit bad }' \
  || fail "a -fasta_out sequence differs from the database's"
[ "$(wc -l < "$TMP/red.seqs")" = "$(join -t "$(printf '\t')" "$TMP/red.seqs" "$TMP/db.seqs" | wc -l)" ] \
  || fail "-fasta_out holds an entry the database does not"
grep -q 'Shortlist: 3 of' "$TMP/b/run.log" || fail "the log does not report 3 kept proteins"
# background: decoys and database duplicates left out
{ printf '>BG1 host protein\nMKWVTFISLLLLFSSAYSRGVFRR\n'; printf '>DECOY_BG2\nRRFVGRSYASSFLLLLSIFTVWKM\n'
  awk '/^>VIMSS15329/ { p = 1; print; next } /^>/ { p = 0 } p' "$DB"; } > "$TMP/bg.fasta"
run "$TMP/bg" "$BIN" -out t.tsv -shortlist_out sl.tsv -fasta_out red.fasta -shortlist_background "$TMP/bg.fasta" -threads 2
[ "$(grep -c '^>' "$TMP/bg/red.fasta")" = 4 ] || fail "background: expected 3 kept + 1 background entry"
tail -2 "$TMP/bg/red.fasta" | head -1 | grep -q '^>BG1 host protein$' || fail "background entry not last, or rewritten"
grep -q 'DECOY_BG2' "$TMP/bg/red.fasta" && fail "a background decoy was written"
[ "$(grep -c '^>VIMSS15329' "$TMP/bg/red.fasta")" = 1 ] || fail "a background duplicate of a kept protein was written twice"
rows "$TMP/bg/sl.tsv" | grep -q $'\tBG1\t.*\tbackground$' || fail "no background row in the shortlist"
# background: a duplicate of a database protein the shortlist did not keep
# (a foreign one, below -shortlist_min_spectra) is still written, exactly once
twin=$(grep '^>' "$DB" | sed 's/^>//; s/ .*//' | grep -v -E '^(VIMSS|DECOY_|rev_)' | head -1)
[ -n "$twin" ] || fail "no foreign protein in the fixture database"
rows "$TMP/b/sl.tsv" | awk -F'\t' -v t="$twin" '$2 == t && $11 == 1 { bad = 1 } END { exit bad }' \
  || fail "$twin is kept without the background (the case needs a protein that is not)"
awk -v t=">$twin" '$1 == t { p = 1; print; next } /^>/ { p = 0 } p' "$DB" > "$TMP/bgtwin.fasta"
run "$TMP/bgt" "$BIN" -out t.tsv -shortlist_out sl.tsv -fasta_out red.fasta -shortlist_background "$TMP/bgtwin.fasta" -threads 2
[ "$(awk -v t=">$twin" '$1 == t { n++ } END { print n + 0 }' "$TMP/bgt/red.fasta")" = 1 ] \
  || fail "a background duplicate of a database protein below min_spectra is not in -fasta_out exactly once"
[ "$(grep -c '^>' "$TMP/bgt/red.fasta")" = 4 ] || fail "background twin: expected 3 kept + the twin"
rows "$TMP/bgt/sl.tsv" | awk -F'\t' -v t="$twin" '$2 == t && $11 == 1 && $12 == "background" { ok = 1 } END { exit !ok }' \
  || fail "the background twin's shortlist row is not kept 1, reason background"
grep -q '1 database entries kept as background' "$TMP/bgt/sl.tsv" || fail "the shortlist header does not count the twin"

# ---- c: shared outputs identical with and without the new options
run "$TMP/a" "$BIN" "${SHARED[@]}" -recon_id_out ids.idXML -threads 2
for f in t.tsv r.tsv d.tsv m.tsv; do
  cmp -s "$TMP/a/$f" "$TMP/b/$f" || fail "$f differs with the #5 options"
done
if [ -n "$PY" ]; then
  [ "$(canon "$TMP/a/ids.idXML" "$VERSION")" = "$(canon "$TMP/b/ids.idXML" "$VERSION")" ] || fail "idXML differs with the #5 options"
  run "$TMP/az" "$BIN" "${SHARED[@]}" -recon_id_out ids.mzid -threads 2
  run "$TMP/bz" "$BIN" "${SHARED[@]}" -recon_id_out ids.mzid "${NEW[@]}" -threads 2
  [ "$(canon "$TMP/az/ids.mzid" "$VERSION")" = "$(canon "$TMP/bz/ids.mzid" "$VERSION")" ] || fail "mzid differs with the #5 options"
else
  echo "NOTE: no Python >= 3.9; idXML/mzid A/B compare skipped (FASTAG_PYTHON)" >&2
fi
if [ -n "${FASTAG_BASELINE_BIN:-}" ]; then
  [ -n "$PY" ] || fail "FASTAG_BASELINE_BIN set but no Python >= 3.9 for the masked compare"
  BV=$("$FASTAG_BASELINE_BIN" --help 2>&1 | sed -n 's/^Version: \([^ ]*\).*/\1/p' | head -1)
  BOMS=$(oms "$FASTAG_BASELINE_BIN")
  run "$TMP/base" "$FASTAG_BASELINE_BIN" "${SHARED[@]}" -recon_id_out ids.idXML -threads 2
  run "$TMP/basez" "$FASTAG_BASELINE_BIN" "${SHARED[@]}" -recon_id_out ids.mzid -threads 2
  for f in t.tsv r.tsv d.tsv m.tsv ids.idXML; do
    canon "$TMP/base/$f" "$BV" "$BOMS" > "$TMP/base.canon"; canon "$TMP/b/$f" "$VERSION" "$OMS" > "$TMP/cand.canon"
    cmp -s "$TMP/base.canon" "$TMP/cand.canon" && continue
    # -delta_out appended columns in 1.15.2: against a baseline older than 1.16.0 its columns are compared.
    [ "$f" = d.tsv ] && bc_legacy && bc_columns "$TMP/base.canon" "$TMP/cand.canon" > /dev/null && continue
    # 1.21.6 columns (#314-#316): a 1.16-1.21 baseline's 16 are compared, the five appended are not.
    [ "$f" = d.tsv ] && bc_delta122 "$TMP/base.canon" "$TMP/cand.canon" && continue
    fail "$f differs from the baseline binary"
  done
  [ "$(canon "$TMP/basez/ids.mzid" "$BV" "$BOMS")" = "$(canon "$TMP/bz/ids.mzid" "$VERSION" "$OMS")" ] || fail "mzid differs from the baseline binary"
elif [ "${FASTAG_BASELINE_REQUIRED:-0}" = 1 ]; then
  fail "FASTAG_BASELINE_REQUIRED=1 but FASTAG_BASELINE_BIN is not set"
else
  echo "NOTE: FASTAG_BASELINE_BIN not set; baseline compare skipped" >&2
fi

# ---- d: every #5 option at its default equals no option
run "$TMP/dflt" "$BIN" "${SHARED[@]}" -threads 2 -shortlist_max_evalue 0.1 -shortlist_min_spectra 2 \
  -shortlist_parsimony none -shortlist_top 0 -search_engine sage -search_precursor_tolerance -1 \
  -search_precursor_unit ppm -search_isotope_errors -1 -search_missed_cleavages -1 -search_nterm_acetyl engine \
  -search_decoy_prefix ""
for f in t.tsv r.tsv d.tsv m.tsv; do
  cmp -s "$TMP/a/$f" "$TMP/dflt/$f" || fail "$f: #5 options at their defaults differ from none"
done
grep -qi 'ignored' "$TMP/dflt/run.log" && fail "options at their defaults draw an ignored-option warning"
# ... and a non-default one without its output is warned about
run "$TMP/ign" "$BIN" -out t.tsv -shortlist_top 5 -search_engine comet -threads 2
grep -q -- '-shortlist_top is only read for' "$TMP/ign/run.log" || fail "no warning for an ignored -shortlist_top"
grep -q -- '-search_engine is only read for' "$TMP/ign/run.log" || fail "no warning for an ignored -search_engine"
cmp -s "$TMP/a/t.tsv" "$TMP/ign/t.tsv" || fail "ignored #5 options changed the tag TSV"

# ---- e: threads
for n in 1 4 8; do
  run "$TMP/t$n" "$BIN" -out t.tsv "${NEW[@]}" -threads $n
done
for n in 4 8; do
  for f in sl.tsv red.fasta sage.json; do
    cmp -s "$TMP/t1/$f" "$TMP/t$n/$f" || fail "$f differs between 1 and $n threads"
  done
done
cmp -s "$TMP/t1/sl.tsv" "$TMP/b/sl.tsv" || fail "the shortlist depends on -recon_out"

# ---- f: no -recon_out: shortlist written, no placement TSV
[ -s "$TMP/t1/sl.tsv" ] && [ ! -e "$TMP/t1/r.tsv" ] || fail "without -recon_out: no shortlist, or a placement TSV"
ls -A "$TMP/t1" | grep -q '\.part$\|fastag-tmp\|fastag-bak' && fail "a temporary file was left behind"

# ---- g: engine configurations
S="$TMP/b/sage.json"
grep -q '"fasta": "red.fasta"' "$S" || fail "the Sage configuration does not name -fasta_out"
grep -q '"da": \[-0.5, 0.5\]' "$S" || fail "the Sage fragment tolerance is not the run's 0.5 Da"
grep -q '"ppm": \[-10, 10\]' "$S" || fail "the Sage precursor tolerance is not the default 10 ppm"
grep -q '"C": 57.021464' "$S" || fail "the Sage configuration lacks the fixed Carbamidomethyl (C)"
grep -q '"generate_decoys": true' "$S" && grep -q '"decoy_tag": "rev_"' "$S" || fail "Sage decoys not generated with rev_"
grep -q "\"mzml_paths\": \[\"$IN\"\]" "$S" || fail "the Sage configuration does not name the run"
if [ -n "$PY" ]; then "$PY" -c 'import json,sys; json.load(open(sys.argv[1]))' "$S" || fail "the Sage configuration is not JSON"; fi
run "$TMP/c1" "$BIN" -out t.tsv -fasta_out red.fasta -search_config_out comet.params -search_engine comet \
  -search_config_template "$FIX/comet_template.params" -search_precursor_tolerance 0.02 \
  -search_precursor_unit Da -search_isotope_errors 2 -variable_modifications 'Oxidation (M)' -threads 2
C="$TMP/c1/comet.params"
head -1 "$C" | grep -q '^# comet_version' || fail "the Comet version header is not first"
grep -q '^database_name = red.fasta' "$C" || fail "Comet database_name is not -fasta_out"
grep -q '^peptide_mass_units = 0' "$C" && grep -q '^peptide_mass_tolerance_upper = 0.02' "$C" || fail "Comet precursor tolerance"
grep -q '^isotope_error = 2' "$C" || fail "Comet isotope_error"
grep -q '^fragment_bin_tol = 1.0005' "$C" && grep -q '^fragment_bin_offset = 0.4' "$C" || fail "Comet ion-trap bins"
grep -q '^variable_mod01 = 15.994915 M 0 3 -1 0 0 0.0' "$C" || fail "Comet Oxidation (M)"
grep -q '^add_Nterm_peptide = 0.0' "$C" && grep -q '^add_K_lysine = 0.0' "$C" || fail "the template's TMT survived"
grep -q '^search_enzyme_number = 1' "$C" || fail "Comet enzyme is not trypsin"
grep -q 'search_enzyme_number 3 is not trypsin' "$TMP/c1/run.log" || fail "no warning for the template's Lys_C"
[ "$(grep -n '^\[COMET_ENZYME_INFO\]' "$C" | cut -d: -f1)" -gt "$(grep -n '^allowed_missed_cleavage' "$C" | cut -d: -f1)" ] \
  || fail "a Comet key after [COMET_ENZYME_INFO]"
run "$TMP/c2" "$BIN" -out t.tsv -search_config_out comet.params -search_engine comet -threads 2
grep -q '^# A FRAGMENT' "$C" && fail "a merged template calls itself a fragment"
grep -q '^# A FRAGMENT' "$TMP/c2/comet.params" || fail "the Comet fragment does not say it is one"
grep -q "^database_name = $DB" "$TMP/c2/comet.params" || fail "without -fasta_out the configuration does not name the input database"
grep -q 'holds 4 decoys' "$TMP/c2/run.log" || fail "no warning that the configured database holds decoys"

# ---- h: protease check
CH=(-in "$CHYMO" -recon_fasta "$DB" -fragment_tolerance 20 -fragment_tolerance_unit ppm -threads 2)
( cd "$TMP" && "$BIN" "${CH[@]}" -out ch.tsv -shortlist_out ch.sl.tsv -fasta_out ch.fasta -search_config_out ch.json \
    > ch.log 2>&1 ); rc=$?
[ $rc != 0 ] || fail "a chymotryptic run wrote the hand-off outputs (exit 0)"
grep -q 'Chymotrypsin fits the tag ends best' "$TMP/ch.log" || { cat "$TMP/ch.log" >&2; fail "no chymotrypsin protease ERROR"; }
# 1.16.6: a refused (failed) run keeps none of its outputs; the call is in
# the log, and the shortlist-only run below writes it into its header.
[ ! -e "$TMP/ch.sl.tsv" ] && [ ! -e "$TMP/ch.tsv" ] || fail "a refused run kept its shortlist or tag TSV"
[ ! -e "$TMP/ch.fasta" ] && [ ! -e "$TMP/ch.json" ] || fail "a refused run wrote -fasta_out or -search_config_out"
# (with a background: the forced tryptic shortlist of this run is empty, see i)
( cd "$TMP" && "$BIN" "${CH[@]}" -out chf.tsv -shortlist_out chf.sl.tsv -fasta_out chf.fasta -search_config_out chf.json \
    -shortlist_force -shortlist_background "$TMP/bg.fasta" > chf.log 2>&1 ) || { cat "$TMP/chf.log" >&2; fail "-shortlist_force did not exit 0"; }
[ -e "$TMP/chf.fasta" ] && [ -s "$TMP/chf.json" ] || fail "-shortlist_force did not write the hand-off outputs"
grep -q 'shortlist_force writes the hand-off outputs anyway' "$TMP/chf.log" || fail "no WARN under -shortlist_force"
# nothing withheld: a shortlist-only run gets its TSV with the call, a WARN and exit 0
( cd "$TMP" && "$BIN" "${CH[@]}" -out cho.tsv -shortlist_out cho.sl.tsv > cho.log 2>&1 ) \
  || { cat "$TMP/cho.log" >&2; fail "a non-tryptic shortlist-only run did not exit 0"; }
cmp -s "$TMP/cho.tsv" "$TMP/chf.tsv" || fail "the protease check changed the tag TSV"
grep -q '^# protease: non_tryptic Chymotrypsin' "$TMP/cho.sl.tsv" || fail "the shortlist-only run's TSV lacks the call"
grep -q 'the call is in its header' "$TMP/cho.log" || fail "no protease WARN in a shortlist-only run"
grep -q 'Not writing' "$TMP/cho.log" && fail "a shortlist-only run names outputs it was not asked for"
# only -fasta_out asked: refused, and the ERROR names only -fasta_out
( cd "$TMP" && "$BIN" "${CH[@]}" -out chq.tsv -shortlist_out chq.sl.tsv -fasta_out chq.fasta > chq.log 2>&1 ); rc=$?
[ $rc != 0 ] && [ ! -e "$TMP/chq.fasta" ] || fail "a non-tryptic run with -fasta_out was not refused"
grep -q 'Not writing -fasta_out (' "$TMP/chq.log" || { cat "$TMP/chq.log" >&2; fail "the ERROR does not name exactly -fasta_out"; }

# ---- i: an empty reduced database is not written (exit 13)
mkdir -p "$TMP/e"
echo stale > "$TMP/e/red.fasta"; echo stale > "$TMP/e/sage.json"
( cd "$TMP/e" && "$BIN" "${ARGS[@]}" -out t.tsv "${NEW[@]}" -shortlist_min_spectra 100000 -threads 2 > run.log 2>&1 ); rc=$?
[ $rc = 13 ] || { cat "$TMP/e/run.log" >&2; fail "an empty reduced database: exit $rc, not 13"; }
grep -q 'the reduced database would be empty. Not writing -fasta_out and -search_config_out' "$TMP/e/run.log" \
  || { cat "$TMP/e/run.log" >&2; fail "no ERROR for the empty reduced database"; }
# 1.16.6: the failed run keeps none of its outputs and touches no earlier file.
[ "$(cat "$TMP/e/red.fasta")" = stale ] && [ "$(cat "$TMP/e/sage.json")" = stale ] \
  || fail "a failed empty-database run touched the earlier -fasta_out or -search_config_out"
[ ! -e "$TMP/e/sl.tsv" ] && [ ! -e "$TMP/e/t.tsv" ] || fail "the failed empty-database run kept its shortlist or tag TSV"
( cd "$TMP/e" && "$BIN" "${ARGS[@]}" -out t0.tsv -shortlist_out sl0.tsv -shortlist_min_spectra 100000 -threads 2 > run0.log 2>&1 ) \
  || { cat "$TMP/e/run0.log" >&2; fail "the shortlist-only run of the empty-database case did not exit 0"; }
grep -q 'proteins: [0-9]* with evidence, 0 kept' "$TMP/e/sl0.tsv" || fail "the shortlist header does not say 0 kept"
grep -q 'holds the background only' "$TMP/e/run.log" && fail "the WARN claims a background the run does not have"
( cd "$TMP/e" && "$BIN" "${ARGS[@]}" -out tb.tsv -shortlist_out slb.tsv -fasta_out redb.fasta -shortlist_min_spectra 100000 \
    -shortlist_background "$TMP/bg.fasta" -threads 2 > runb.log 2>&1 ) || { cat "$TMP/e/runb.log" >&2; fail "a background-only reduced database did not exit 0"; }
grep -q '^>BG1 host protein$' "$TMP/e/redb.fasta" || fail "the background-only reduced database lacks the background"
grep -q 'holds the background only' "$TMP/e/runb.log" || fail "no WARN for a background-only reduced database"

# ---- r: -preset db_reduction is the shortlist recipe (1.21, owner decision Q20; from 1.15.4 to 1.20 the implicit
# default of every tryptic shortlist run, at -shortlist_max_evalue 10). Without it a shortlist run is at each
# option's own default: no preset log line, no preset header line.
RIN=(-in "$IN" -recon_fasta "$DB" -fragment_tolerance 0.5 -fragment_tolerance_unit Da -threads 2)
RALL='-tag_length 4, -extension 6, -shortlist_min_spectra 1, -shortlist_gapped on, -recon_min_length 6, -shortlist_max_evalue 100, -recon_missed_cleavages 2'
rgo() { local d=$1; shift; mkdir -p "$d"; ( cd "$d" && "$BIN" "${RIN[@]}" "$@" > run.log 2>&1 ) || { cat "$d/run.log" >&2; fail "r: $(basename "$d") exit non-zero"; }; }
plog() { grep -h '^Preset ' "$@"; }  # the -preset log line
rgo "$TMP/r1" -out t.tsv "${NEW[@]}" -preset db_reduction
grep -qF "Preset db_reduction: $RALL; an option given on the command line wins" "$TMP/r1/run.log" \
  || fail "r: no preset log line with all seven values"
grep -qxF "# preset db_reduction (doc/SHORTLIST.md): $RALL" "$TMP/r1/sl.tsv" || fail "r: shortlist header lacks the preset line"
grep -q '^# settings: max_evalue 100, min_spectra 1, gapped yes,' "$TMP/r1/sl.tsv" || fail "r: shortlist settings are not the preset's"
grep -q 'min tag length 6 (preset db_reduction)' "$TMP/r1/run.log" || fail "r: recon min length not the preset's"
grep -qi 'recipe' "$TMP/r1/run.log" && fail "r: the log still names the shortlist recipe"
# without a preset and without a shortlist output: no preset line
rgo "$TMP/r2" -out t.tsv
plog "$TMP/r2/run.log" && fail "r: a preset line without -preset"
# a tryptic shortlist run without -preset is at the plain defaults (1.21; the recipe until 1.20): -tag_length 3
# without extension reaches no tag to the derived length 5 of this database, so the shortlist is empty (exit 13)
mkdir -p "$TMP/r3"; ( cd "$TMP/r3" && "$BIN" "${RIN[@]}" -out t.tsv "${NEW[@]}" > run.log 2>&1 ); rc=$?
[ $rc = 13 ] || { cat "$TMP/r3/run.log" >&2; fail "r: a shortlist run without -preset on this fixture: exit $rc, not 13 (empty shortlist)"; }
plog "$TMP/r3/run.log" && fail "r: a shortlist run without -preset logged a preset"
grep -qi 'recipe' "$TMP/r3/run.log" && fail "r: a shortlist run without -preset names a recipe"
# 1.16.6: the failed run keeps none of its outputs; the shortlist-only run at the plain defaults gives its tag TSV
[ ! -e "$TMP/r3/t.tsv" ] || fail "r: the failed run without -preset kept its tag TSV"
rgo "$TMP/r3s" -out t.tsv -shortlist_out sl.tsv
grep -q '^# preset\|recipe' "$TMP/r3s/sl.tsv" && fail "r: the shortlist header of a run without -preset names a preset or recipe"
plog "$TMP/r3s/run.log" && fail "r: a shortlist-only run without -preset logged a preset"
grep -q '^# settings: max_evalue 0.1, min_spectra 2, gapped no,' "$TMP/r3s/sl.tsv" || fail "r: without -preset the shortlist settings are not the defaults"
grep -q 'min tag length [0-9]* (derived)' "$TMP/r3s/run.log" || fail "r: without -preset the recon min length is not derived"
cmp -s "$TMP/r2/t.tsv" "$TMP/r3s/t.tsv" || fail "r: shortlist outputs without -preset changed the tag TSV"
# options given on the command line win over the preset: the tags equal a run without a shortlist
# (tags of 3 without extension cannot reach the preset's -recon_min_length 6: empty shortlist, exit 13)
mkdir -p "$TMP/r4"; ( cd "$TMP/r4" && "$BIN" "${RIN[@]}" -out t.tsv "${NEW[@]}" -preset db_reduction -tag_length 3 -extension 0 > run.log 2>&1 ); rc=$?
[ $rc = 13 ] || { cat "$TMP/r4/run.log" >&2; fail "r: r4: exit $rc, not 13"; }
plog "$TMP/r4/run.log" | grep -q -- '-tag_length\|-extension' && fail "r: the preset line lists a tagging value the command line set"
plog "$TMP/r4/run.log" | grep -q -- '-shortlist_max_evalue 100' || fail "r: r4: the preset did not set the options left"
# (1.16.6: that failed run keeps no output; its tags from the shortlist-only run)
rgo "$TMP/r4s" -out t.tsv -shortlist_out sl.tsv -preset db_reduction -tag_length 3 -extension 0
cmp -s "$TMP/r2/t.tsv" "$TMP/r4s/t.tsv" || fail "r: explicit -tag_length 3 -extension 0 lost under the preset"
# several lengths given: the preset leaves -tag_length alone
rgo "$TMP/r5" -out t.tsv "${NEW[@]}" -preset db_reduction -tag_length 3 4
plog "$TMP/r5/run.log" | grep -q -- '-tag_length' && fail "r: the preset set -tag_length although -tag_length 3 4 was given"
# -shortlist_gapped recipe (the default) follows the preset; on and off override it, with or without a preset
rgo "$TMP/r6" -out t.tsv "${NEW[@]}" -preset db_reduction -shortlist_gapped recipe
cmp -s "$TMP/r1/sl.tsv" "$TMP/r6/sl.tsv" || fail "r: -shortlist_gapped recipe under the preset differs from the preset alone"
rgo "$TMP/r7" -out t.tsv "${NEW[@]}" -preset db_reduction -shortlist_gapped off
grep -q '^# settings: max_evalue 100, min_spectra 1, gapped no,' "$TMP/r7/sl.tsv" || fail "r: -shortlist_gapped off lost under the preset"
plog "$TMP/r7/run.log" | grep -q -- '-shortlist_gapped' && fail "r: the preset line lists -shortlist_gapped although off was given"
grep '^# preset db_reduction' "$TMP/r7/sl.tsv" | grep -q -- '-shortlist_gapped' && fail "r: the header lists -shortlist_gapped although off was given"
rgo "$TMP/r8" -out t.tsv -shortlist_out sl.tsv -shortlist_gapped on
grep -q '^# settings: max_evalue 0.1, min_spectra 2, gapped yes,' "$TMP/r8/sl.tsv" || fail "r: -shortlist_gapped on without a preset"
plog "$TMP/r8/run.log" && fail "r: -shortlist_gapped on logged a preset"
rgo "$TMP/r9" -out t.tsv -shortlist_out sl.tsv -shortlist_gapped off
cmp -s "$TMP/r3s/sl.tsv" "$TMP/r9/sl.tsv" || fail "r: -shortlist_gapped off without a preset differs from the default (recipe = off)"
echo "r: -preset db_reduction, the plain defaults without it, -shortlist_gapped recipe|on|off, explicit options win"

# s. 1.16.2 (release-3): Database reduction on the example FASTA, which holds no decoys, must not warn of
#    a target-decoy database with an empty decoy affix.
mkdir -p "$TMP/s1"
( cd "$TMP/s1" && "$BIN" -in "$SRC/examples/Ecoli_MS2_small.mzML" -recon_fasta "$SRC/examples/Ecoli_MS2_small.fasta" \
    -fragment_tolerance 0.5 -fragment_tolerance_unit Da -tag_length 4 -extension 6 -shortlist_min_spectra 1 \
    -out t.tsv -shortlist_out sl.tsv -fasta_out reduced.fasta > run.log 2>&1 ); rc=$?
case $rc in 0|13) ;; *) cat "$TMP/s1/run.log" >&2; fail "s: exit $rc";; esac
grep -q "looks like a target-decoy database" "$TMP/s1/run.log" && { cat "$TMP/s1/run.log" >&2; fail "s: decoy warning on a database without decoys"; }
echo "s: no decoy warning on the example FASTA"

echo "shortlist_cli_test: all checks passed"
