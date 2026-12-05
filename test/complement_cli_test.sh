#!/usr/bin/env bash
# The 1.12 E2 complement options against the real binary:
#   - every option at its default equals the option absent (tags, and the
#     -out_spectra mzML byte for byte: the shim keeps the 1.11 parameter list)
#   - with FASTAG_BASELINE_BIN, the option absent equals that release (at
#     -tolerance_by_analyzer off; tools/baseline_compat.sh for an older one)
#   - -complement_tolerance_unit fragment alone runs at k = 0.5, and
#     -complement_tolerance (Da) does not reach the fragment unit
#   - the fragment-tied window away from its default reaches the tags, so
#     the defaults are not identical by accident of a disconnected option
#   - a non-default value is listed in the -out_spectra provenance
# (1.21: -complement_rule and -complement_midp were removed; same_charge and
# P(X>=c) are fixed.)
#   - -stream accepts the options
# Exits 77 (ctest SKIP) when the binary cannot start.
set -u
BIN="$1"
IN="$2"
# A baseline (FASTAG_BASELINE_BIN) that predates a default change (#178): tools/baseline_compat.sh gives this
# build's compared runs the legacy values (bc_extra) and strips them from the baseline's arguments (bc_base).
. "$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)/tools/baseline_compat.sh"
export LC_ALL=C LANG=C  # sort, comm and join in the C order whatever the caller's locale

if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-complement-cli.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
run() { local name=$1; shift; "$BIN" -in "$IN" -out "$TMP/$name.tsv" -threads 2 -tolerance_by_analyzer off "$@" >"$TMP/$name.log" 2>&1 \
          || { cat "$TMP/$name.log" >&2; fail "run $name failed"; }; }
# The run's time stamps (completionTime and the MS:1000747 "completion time"
# cvParam, minute resolution) are the only run-dependent fields.
mzml_masked() { tr -d '\r' < "$1" | sed -E 's/completionTime="[^"]*"//; s/(name="completion time" value=")[^"]*"/\1"/; s/<fileChecksum>[^<]*</<fileChecksum></'; }

# The same relative output names in two directories: -out and -out_spectra
# are themselves listed in the exported mzML.
mkdir -p "$TMP/a" "$TMP/e"
IN_ABS=$(cd "$(dirname "$IN")" && pwd)/$(basename "$IN")
( cd "$TMP/a" && "$BIN" -in "$IN_ABS" -out t.tsv -out_spectra s.mzML -threads 2 -tolerance_by_analyzer off > log 2>&1 ) \
  || { cat "$TMP/a/log" >&2; fail "run at defaults failed"; }
( cd "$TMP/e" && "$BIN" -in "$IN_ABS" -out t.tsv -out_spectra s.mzML -threads 2 -tolerance_by_analyzer off \
    -complement_tolerance 0.02 -complement_tol_factor 0.5 \
    -complement_tolerance_unit Da > log 2>&1 ) \
  || { cat "$TMP/e/log" >&2; fail "run with the complement defaults spelled out failed"; }
cp "$TMP/a/t.tsv" "$TMP/absent.tsv"
[ "$(wc -l < "$TMP/absent.tsv")" -gt 10 ] || fail "too few tags at defaults; the comparisons would prove nothing"
cmp -s "$TMP/a/t.tsv" "$TMP/e/t.tsv" || fail "the complement options at their defaults changed the tags"
cmp -s <(mzml_masked "$TMP/a/s.mzML") <(mzml_masked "$TMP/e/s.mzML") \
  || { diff <(mzml_masked "$TMP/a/s.mzML") <(mzml_masked "$TMP/e/s.mzML") | head -6 >&2
       fail "the complement options at their defaults changed the -out_spectra mzML"; }
grep -q 'parameter: complement' "$TMP/a/s.mzML" && fail "a default complement option is listed in -out_spectra"

if [ -n "${FASTAG_BASELINE_BIN:-}" ]; then
  # run()'s options (-tolerance_by_analyzer off) for both; an older baseline lacks options whose legacy values
  # this build's compared run then adds (tools/baseline_compat.sh).
  [ -x "$FASTAG_BASELINE_BIN" ] || fail "FASTAG_BASELINE_BIN=$FASTAG_BASELINE_BIN is not executable"
  bc_init "$BIN" "$FASTAG_BASELINE_BIN" || fail "cannot read the options of $BIN or $FASTAG_BASELINE_BIN"
  bc_base_into BARGS -in "$IN" -out "$TMP/base.tsv" -threads 2 -tolerance_by_analyzer off || fail "the baseline cannot take run()'s options"
  "$FASTAG_BASELINE_BIN" "${BARGS[@]}" >"$TMP/base.log" 2>&1 \
    || { cat "$TMP/base.log" >&2; fail "the baseline binary failed"; }
  cmpto=absent
  bc_extra_into BC_EXTRA -tolerance_by_analyzer off
  if [ ${#BC_EXTRA[@]} -gt 0 ]; then run absent_bc "${BC_EXTRA[@]}"; cmpto=absent_bc; fi
  cmp -s "$TMP/$cmpto.tsv" "$TMP/base.tsv" || fail "tags at defaults differ from $FASTAG_BASELINE_BIN"
  echo "complement_cli_test: defaults equal the baseline binary"
elif [ "${FASTAG_BASELINE_REQUIRED:-0}" = 1 ]; then
  fail "FASTAG_BASELINE_REQUIRED=1 but FASTAG_BASELINE_BIN is not set"
fi

# Away from the defaults.
run frag -complement_tol_factor 2 -complement_tolerance_unit fragment
# The unit alone runs at k = 0.5 (its own default), not at the Da default
# 0.02 read as k: equal to k 0.5 spelled out, different from k 0.02.
run frag_unit -complement_tolerance_unit fragment
run frag_k05 -complement_tolerance_unit fragment -complement_tol_factor 0.5
run frag_k002 -complement_tolerance_unit fragment -complement_tol_factor 0.02
cmp -s "$TMP/frag_unit.tsv" "$TMP/frag_k05.tsv" || fail "-complement_tolerance_unit fragment alone is not k 0.5"
cmp -s "$TMP/frag_unit.tsv" "$TMP/frag_k002.tsv" && fail "-complement_tolerance_unit fragment alone equals k 0.02"
# -complement_tolerance is the Da window only: it does not reach the fragment unit.
run frag_da -complement_tolerance_unit fragment -complement_tolerance 0.3
cmp -s "$TMP/frag_unit.tsv" "$TMP/frag_da.tsv" || fail "-complement_tolerance changed the fragment-unit window"
cmp -s "$TMP/absent.tsv" "$TMP/frag.tsv" && fail "the fragment-tied window left the tags unchanged"

# Provenance: a non-default value is listed in -out_spectra.
run provenance -complement_tolerance_unit fragment -out_spectra "$TMP/frag.mzML"
grep -Eq 'name="parameter: complement_tolerance_unit"[^>]*value="fragment"' "$TMP/frag.mzML" \
  || fail "-out_spectra does not list -complement_tolerance_unit fragment"

# -stream takes the options.
"$BIN" -stream -complement_tolerance_unit fragment -complement_tol_factor 0.2 < /dev/null > "$TMP/stream.out" 2>"$TMP/stream.log" \
  || { cat "$TMP/stream.log" >&2; fail "-stream refused the complement options"; }

echo "complement_cli_test: all checks passed"
