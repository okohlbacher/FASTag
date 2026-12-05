#!/usr/bin/env bash
# The complement window (1.12 E2; one option, -complement_window, since 1.21) against the real binary:
#   - the default window spelled out (0.02Da) equals the option absent (tags, and the -out_spectra mzML:
#     the provenance lists the 1.20 complement options, which 0.02Da leaves at their defaults)
#   - with FASTAG_BASELINE_BIN, the option absent equals that release (at
#     -tolerance_by_analyzer off; tools/baseline_compat.sh for an older one)
#   - the factor k of <k>fragment reaches the tags (0.5 and 0.02 differ)
#   - the fragment-tied window away from the default reaches the tags, so
#     the defaults are not identical by accident of a disconnected option
#   - a non-default value is listed in the -out_spectra provenance under its 1.20 names
# (1.21: -complement_rule and -complement_midp were removed; same_charge and
# P(X>=c) are fixed.)
#   - -stream accepts a fixed window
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
    -complement_window 0.02Da > log 2>&1 ) \
  || { cat "$TMP/e/log" >&2; fail "run with the complement default spelled out failed"; }
cp "$TMP/a/t.tsv" "$TMP/absent.tsv"
[ "$(wc -l < "$TMP/absent.tsv")" -gt 10 ] || fail "too few tags at defaults; the comparisons would prove nothing"
cmp -s "$TMP/a/t.tsv" "$TMP/e/t.tsv" || fail "-complement_window 0.02Da changed the tags"
# 1.20's spelling (-complement_tolerance_unit Da -complement_tolerance 0.02) listed nothing; nor does 0.02Da.
cmp -s <(mzml_masked "$TMP/a/s.mzML") <(mzml_masked "$TMP/e/s.mzML") \
  || { diff <(mzml_masked "$TMP/a/s.mzML") <(mzml_masked "$TMP/e/s.mzML") | head -6 >&2
       fail "-complement_window 0.02Da changed the -out_spectra mzML"; }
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
run frag -complement_window 2fragment
# k reaches the tags. (1.21: "the unit alone runs at k 0.5" and "a Da window does not reach the fragment unit"
# are gone: <k>fragment always names its k, and one option holds one window.)
run frag_k05 -complement_window 0.5fragment
run frag_k002 -complement_window 0.02fragment
cmp -s "$TMP/frag_k05.tsv" "$TMP/frag_k002.tsv" && fail "-complement_window 0.5fragment equals 0.02fragment"
cmp -s "$TMP/absent.tsv" "$TMP/frag.tsv" && fail "the fragment-tied window left the tags unchanged"

# Provenance: a non-default value is listed in -out_spectra under the 1.20 names (unit fragment, k 0.5 its
# default), never as -complement_window.
run provenance -complement_window 0.5fragment -out_spectra "$TMP/frag.mzML"
grep -Eq 'name="parameter: complement_tolerance_unit"[^>]*value="fragment"' "$TMP/frag.mzML" \
  || fail "-out_spectra does not list -complement_tolerance_unit fragment"
grep -Eq 'parameter: complement_(window|tol_factor|tolerance")' "$TMP/frag.mzML" \
  && fail "-out_spectra lists a complement option 1.20 did not"
run provenance2 -complement_window 0.03Da -out_spectra "$TMP/da.mzML"
grep -Eq 'name="parameter: complement_tolerance"[^>]*value="0.03"' "$TMP/da.mzML" \
  || fail "-out_spectra does not list -complement_tolerance 0.03"

# -stream takes a fixed window.
"$BIN" -stream -complement_window 0.2fragment < /dev/null > "$TMP/stream.out" 2>"$TMP/stream.log" \
  || { cat "$TMP/stream.log" >&2; fail "-stream refused -complement_window 0.2fragment"; }

echo "complement_cli_test: all checks passed"
