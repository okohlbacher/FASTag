#!/usr/bin/env bash
# Scoring identity (1.16.5 scoring speedups): every output of this build equals
# that of a FASTag build without them, at full precision (FASTAG_FULL_PRECISION=1),
# at 1 and 8 threads, over the paths the speedups touch: gap spellings at Da and
# ppm, no E-value cutoff (-max_evalue 0, the direct path), the raw cutoff exactly
# at, one ulp below and one ulp above a gapped tag's raw E with a gap penalty
# above 1, precursor-hypothesis multiplicity (-isotope_error, -unknown_charge
# enumerate on an uncharged MGF, -check_header_charge both), several seed
# lengths, c/z reading with -complement_rule both and mid-p, no deisotoping and
# no window quota, extension with -diversity and -res_conf, the TMT filters,
# the alkylation shadow pass, census and QC, mzPeak input, and (through
# tools/baseline_identity.sh's default cases) the recon, digest, label,
# mass-gap, glyco, mzIdentML/idXML/mzTab, ProForma and spectra outputs.
#
#   score_identity_test.sh <FASTag> <buildtaxdb> <source dir>
#
# The reference build is FASTAG_SCORE_BASELINE_BIN (e.g. the 1.16.4 release or
# a build of the commit before the speedups); SKIPs (77) without it.
set -u
BIN="$1"; BT="$2"; SRC="$3"
FIX="$SRC/test/fixtures"
skip() { echo "SKIP: $*" >&2; exit 77; }
BASE=${FASTAG_SCORE_BASELINE_BIN:-}
[ -n "$BASE" ] || skip "FASTAG_SCORE_BASELINE_BIN is not set (a FASTag build without the scoring speedups)"
[ -x "$BASE" ] || skip "FASTAG_SCORE_BASELINE_BIN=$BASE is not executable"
PY=""
for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY="$c"; break; }; done
[ -n "$PY" ] || skip "no python3"
"$BIN" --help >/dev/null 2>&1 || skip "binary cannot initialize"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-score-identity.XXXXXX") || exit 1
[ "${FASTAG_BASELINE_KEEP:-0}" = 1 ] && echo "work directory kept: $TMP" || trap 'rm -rf "$TMP"' EXIT
H="$SRC/tools/baseline_identity.sh"
export FASTAG_PYTHON="$PY"
MZ="$FIX/Ecoli_MS2_small.mzML"
DA="-fragment_tolerance 0.5 -fragment_tolerance_unit Da"
rc=0
run() { # label input "cases" "common"
  bash "$H" --full-precision --label "$1" --in "$2" --cases "$3" --common "$4" --threads "1 8" \
    "$BIN" "$BASE" "$TMP/$1" > "$TMP/$1.log" 2>&1 || { rc=1; cat "$TMP/$1.log" >&2; }
}
run da-census   "$MZ" plain "$DA -census -qc_out qc.tsv"
run ppm-census  "$MZ" plain "-census -qc_out qc.tsv"
run nocut-da    "$MZ" plain "$DA -max_evalue 0 -max_tags 0 -gap_penalty 7"
run nocut-ppm   "$MZ" plain "-max_evalue 0 -max_tags 0"
run hyp         "$MZ" plain "-tag_lengths 3 4 -isotope_error 0 1 -check_header_charge both -complement_rule both -complement_midp -census -qc_out qc.tsv"
run noz         "$FIX/prm_noz_like.mgf" plain "-unknown_charge enumerate -isotope_error 0 1 -tag_lengths 3 4 -complement_rule both -complement_midp"
run cz          "$MZ" plain "$DA -ion_series cz -complement_rule both -complement_midp"
run peaks       "$MZ" plain "$DA -no_deisotope -peaks_per_window 0 -max_peaks 200 -extension 3 -diversity -res_conf"
run tmt-on      "$MZ" plain "-tmt_pseudo_filter on -tmt_reporter_filter"
run tmt-auto    "$MZ" plain "-tmt_pseudo_filter auto"
run alk         "$MZ" plain "$DA -alkylation_out alk.tsv"
# The raw cutoff at, one ulp below and one ulp above the raw E of a gapped row.
mkdir -p "$TMP/probe"
FASTAG_FULL_PRECISION=1 "$BASE" -in "$MZ" -out "$TMP/probe/t.tsv" $DA -gap_penalty 7 -max_tags 0 -no_progress \
  > "$TMP/probe/log" 2>&1 || { echo "FAIL: cutoff probe" >&2; exit 1; }
CUTS=$("$PY" - "$TMP/probe/t.tsv" <<'PYEOF'
import csv, math, sys
rows = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
g = sorted(float(r["evalue"]) for r in rows if r["gapped"] == "1")
if not g:
    sys.exit("no gapped row")
e = g[len(g) // 2] / 7.0                     # FASTag's raw = evalue / gap_penalty, the same division
print(" ".join(repr(x) for x in (math.nextafter(e, 0.0), e, math.nextafter(e, math.inf))))
PYEOF
) || { echo "FAIL: no gapped row in the cutoff probe" >&2; exit 1; }
i=0
for c in $CUTS; do
  i=$((i + 1)); run "cut$i" "$MZ" plain "$DA -gap_penalty 7 -max_evalue $c -max_tags 0"
done
# mzPeak input, written by this build from the fixture.
if "$BIN" -in "$MZ" -out "$TMP/mzp.tsv" -out_spectra "$TMP/fixture.mzpeak" -max_evalue 0 -no_progress > "$TMP/mzp.log" 2>&1 \
   && [ -s "$TMP/fixture.mzpeak" ]; then
  run mzpeak "$TMP/fixture.mzpeak" plain "$DA -census -qc_out qc.tsv"
else
  echo "NOTE: no mzPeak support in this build; mzPeak input not compared" >&2
fi
# The default cases (recon, digest, label, mass gap, glyco, id formats, ProForma, spectra, species) at full precision.
FASTAG_IDENTITY_FULL_PRECISION=1 FASTAG_BASELINE_BIN="$BASE" FASTAG_BASELINE_BUILDTAXDB="$BT" \
  bash "$SRC/test/baseline_identity_test.sh" "$BIN" "$BT" "$MZ" "$FIX/Ecoli_MS2_small.fasta" "$SRC/data/digest" \
  "$SRC/data/taxonomy" > "$TMP/default.log" 2>&1
d=$?
[ $d = 0 ] || [ $d = 77 ] || { rc=1; cat "$TMP/default.log" >&2; }
cat "$TMP"/*/report.tsv > "$TMP/report.tsv" 2>/dev/null
if [ $rc != 0 ]; then
  awk -F'\t' '$5 != "status" && $5 != "SAME" && $5 !~ /^(INFO|ADDED|PREFIX)/' "$TMP/report.tsv" >&2
  echo "FAIL: outputs differ from $BASE" >&2; exit 1
fi
n=$(awk -F'\t' '$5 != "status" && $5 !~ /^INFO/' "$TMP/report.tsv" | wc -l | tr -d ' ')
echo "score_identity_test: $n comparisons SAME against $BASE at full precision, 1 and 8 threads; cutoffs $CUTS; $(tail -1 "$TMP/default.log")"
