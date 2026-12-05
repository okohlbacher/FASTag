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
# Inputs: the E. coli fixture (ITMS MS2: tagged at 0.5 Da by analyzer whatever
# the run tolerance, cases itms-*/da-*), compltol_hires.mgf (high-resolution, no
# analyzer: a genuine 20 ppm run, cases ppm-*), and, when set, the real files
# FASTAG_SCORE_HYBRID_IN (an EThcD run: -ion_series auto -ion_series_hybrid both,
# two passes per spectrum) and FASTAG_SCORE_ORBITRAP_IN (an Orbitrap HCD run).
# FAILs when a case compares nothing, a comparison is missing or not SAME, the
# mzPeak export fails, or the delegated baseline_identity_test skips. The
# delegated interface case (--help, --helphelp, CTD, INI: option metadata,
# which the GUI oracle and gui-cli-consistency pin) is reported, not failed on
# (FASTAG_IDENTITY_INTERFACE=report): an intended change to an existing
# option's text would otherwise fail every PR until the pin moves.
#
#   score_identity_test.sh <FASTag> <buildtaxdb> <source dir>
#
# The reference build is FASTAG_SCORE_BASELINE_BIN (e.g. the 1.16.4 release or
# a build of the commit before the speedups); SKIPs (77) without it. In CI
# (linux-x64) it is the release pinned in .github/env/score-baseline (#156).
#
# FASTAG_SCORE_SCOPE: all (default) or scoring. scoring compares only FASTag's
# own scoring outputs: the tag, census and alkylation tables of the cases
# below. It leaves out the mzPeak case, the delegated default cases (files
# OpenMS writes: mzPeak, mzML, mzIdentML, idXML, mzTab; the interface), the
# -qc_out reports (instrument and acquisition metadata OpenMS reads) and the
# optional real inputs. CI sets it when the job's OpenMS identity is not the
# baseline's. Both binaries still read the fixtures' peaks through their own
# OpenMS, so a pin move that changed how a peak list is read would still
# show; doc/CI.md "Score baseline" says what to do then.
set -u
BIN="$1"; BT="$2"; SRC="$3"
FIX="$SRC/test/fixtures"
skip() { echo "SKIP: $*" >&2; exit 77; }
BASE=${FASTAG_SCORE_BASELINE_BIN:-}
SCOPE=${FASTAG_SCORE_SCOPE:-all}
case "$SCOPE" in all|scoring) ;; *) echo "FAIL: FASTAG_SCORE_SCOPE=$SCOPE (all or scoring)" >&2; exit 1 ;; esac
[ -n "$BASE" ] || skip "FASTAG_SCORE_BASELINE_BIN is not set (a FASTag build without the scoring speedups)"
[ -x "$BASE" ] || skip "FASTAG_SCORE_BASELINE_BIN=$BASE is not executable"
PY=""
for c in python3 python; do command -v "$c" >/dev/null 2>&1 && { PY="$c"; break; }; done
[ -n "$PY" ] || skip "no python3"
"$BIN" --help >/dev/null 2>&1 || skip "binary cannot initialize"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-score-identity.XXXXXX") || exit 1
[ "${FASTAG_BASELINE_KEEP:-0}" = 1 ] && echo "work directory kept: $TMP" || trap 'rm -rf "$TMP"' EXIT
# A baseline that predates a default change is compared with the candidate at the legacy values
# (tools/baseline_compat.sh; tools/baseline_identity.sh's default FASTAG_IDENTITY_CANDIDATE_ARGS=auto).
H="$SRC/tools/baseline_identity.sh"
export FASTAG_PYTHON="$PY"
MZ="$FIX/Ecoli_MS2_small.mzML"
DA="-fragment_tolerance 0.5 -fragment_tolerance_unit Da"
# The gap-penalty and cutoff cases need gapped rows at Da: a baseline with -gaps_da (1.16.6 or later, off by
# default) runs them, like the candidate, at -gaps_da on; an older one has gaps at Da anyway (#178).
GAPS=""
"$BASE" --helphelp 2>&1 | tr -d '\r' | grep -qE '^ +-gaps_da ' && GAPS="-gaps_da on"
rc=0
LABELS=""
fail_now() { echo "FAIL: $*" >&2; rc=1; }
run() { # label input "cases" "common"
  # scoring scope: no -qc_out report (its instrument fields come from OpenMS).
  [ "$SCOPE" = scoring ] && set -- "$1" "$2" "$3" "$(printf '%s' "$4" | sed 's/ *-qc_out [^ ]*//')"
  LABELS="$LABELS $1"
  [ -f "$2" ] || { fail_now "$1: input $2 missing"; return; }
  bash "$H" --full-precision --label "$1" --in "$2" --cases "$3" --common "$4" --threads "1 8" \
    "$BIN" "$BASE" "$TMP/$1" > "$TMP/$1.log" 2>&1 || { rc=1; cat "$TMP/$1.log" >&2; }
}
ITMS=$MZ                                   # E. coli: ITMS MS2, tagged at 0.5 Da by analyzer at any run tolerance
HIRES="$FIX/compltol_hires.mgf"            # high-resolution MS2 without analyzer information: a genuine ppm run
run da-census      "$ITMS"  plain "$DA -census -qc_out qc.tsv"
run itms-census    "$ITMS"  plain "-census -qc_out qc.tsv"
run ppm-census     "$HIRES" plain "-census -qc_out qc.tsv"
run da-nocut       "$ITMS"  plain "$DA $GAPS -max_evalue 0 -max_tags 0 -gap_penalty 7"
run itms-nocut     "$ITMS"  plain "-max_evalue 0 -max_tags 0"
run ppm-nocut      "$HIRES" plain "-max_evalue 0 -max_tags 0 -gap_penalty 7"
# 1.20.1 (G3): -isotope_error other than 0 is refused on ion-trap MS2 tagged at 0.5 Da, so this case tags them at 0.04 Da.
run itms-hyp       "$ITMS"  plain "-fragment_tolerance_itms 0.04 -tag_lengths 3 4 -isotope_error 0 1 -check_header_charge both -complement_rule both -complement_midp -census -qc_out qc.tsv"
run ppm-hyp        "$HIRES" plain "-tag_lengths 3 4 -isotope_error 0 1 -complement_rule both -complement_midp -census -qc_out qc.tsv"
run noz-enumerate  "$FIX/prm_noz_like.mgf" plain "-unknown_charge enumerate -isotope_error 0 1 -tag_lengths 3 4 -complement_rule both -complement_midp"
run da-cz          "$ITMS"  plain "$DA -ion_series cz -complement_rule both -complement_midp"
run da-peaks       "$ITMS"  plain "$DA -no_deisotope -peaks_per_window 0 -max_peaks 200 -extension 3 -diversity -res_conf"
run tmt-on         "$ITMS"  plain "-tmt_pseudo_filter on -tmt_reporter_filter"
run ppm-tmt-auto   "$HIRES" plain "-tmt_pseudo_filter auto"
run da-alk         "$ITMS"  plain "$DA -alkylation_out alk.tsv"
run da-nocut-alk   "$ITMS"  plain "$DA -max_evalue 0 -alkylation_out alk.tsv"
# 1.21 CI gate: the defaults, and each app workflow's argument set (the gui_ref cases of test/spec/matrix.json,
# which gui/e2e-real/oracle.mjs holds to what the app's build_args sends) are defaults too: the extension_da_stop
# regression of 1.20.0 emptied the app's Species report while the CLI's defaults were unchanged. The species
# workflows read a fixture index (-taxdb, built here as baseline_identity_test builds it) and the repository's
# taxonomy dump, the same files for both binaries, instead of the bundled index.
APPTAX="$TMP/apptax"; mkdir -p "$APPTAX/prot"
cp "$FIX/Ecoli_MS2_small.fasta" "$APPTAX/prot/562.fasta"
"$BT" "$APPTAX/prot" "$APPTAX/fixture.taxdb" 7 > "$APPTAX/buildtaxdb.log" 2>&1 || { cat "$APPTAX/buildtaxdb.log" >&2; fail_now "buildtaxdb for the app workflows"; }
run app-defaults "$ITMS" plain ""
"$PY" "$SRC/test/workflow_cases.py" "$SRC" "$APPTAX/fixture.taxdb" > "$TMP/appcases.tsv" || fail_now "the gui_ref cases of test/spec/matrix.json"
napp=0
while IFS=$'\t' read -r ref inp args; do
  [ -n "$ref" ] || continue
  napp=$((napp + 1))
  run "app-$ref" "$inp" plain "$args"
done < "$TMP/appcases.tsv"
[ "$napp" = 7 ] || fail_now "expected the 7 app workflows in test/spec/matrix.json, found $napp"
# Real files, when given (not in the repository): a hybrid EThcD run for the -ion_series auto two-pass
# (multiplicity 2), and an Orbitrap run at 20 ppm.
if [ "$SCOPE" = scoring ] && [ -n "${FASTAG_SCORE_HYBRID_IN:-}${FASTAG_SCORE_ORBITRAP_IN:-}" ]; then
  echo "score_identity_test: scope scoring: FASTAG_SCORE_HYBRID_IN / FASTAG_SCORE_ORBITRAP_IN not compared"
  unset FASTAG_SCORE_HYBRID_IN FASTAG_SCORE_ORBITRAP_IN
fi
if [ -n "${FASTAG_SCORE_HYBRID_IN:-}" ]; then
  run hybrid-auto  "$FASTAG_SCORE_HYBRID_IN" plain "-ion_series auto -ion_series_hybrid both -complement_rule both -complement_midp -census -qc_out qc.tsv"
fi
if [ -n "${FASTAG_SCORE_ORBITRAP_IN:-}" ]; then
  run orbitrap-ppm "$FASTAG_SCORE_ORBITRAP_IN" plain "-census -qc_out qc.tsv"
  run orbitrap-nocut "$FASTAG_SCORE_ORBITRAP_IN" plain "-max_evalue 0"
fi
# The raw cutoff at, one ulp below and one ulp above the raw E of a gapped row.
mkdir -p "$TMP/probe"
FASTAG_FULL_PRECISION=1 "$BASE" -in "$MZ" -out "$TMP/probe/t.tsv" $DA $GAPS -gap_penalty 7 -max_tags 0 -no_progress \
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
  i=$((i + 1)); run "da-cut$i" "$MZ" plain "$DA $GAPS -gap_penalty 7 -max_evalue $c -max_tags 0"
done
[ "$i" = 3 ] || fail_now "expected 3 cutoff cases, got $i"
if [ "$SCOPE" = all ]; then
# mzPeak input: this build's export must work, and both binaries read the archive the BASELINE writes. An
# archive written against OpenMS with OpenMS/OpenMS#10955 (FASTag's pin from 8024a93964) keeps the spectra's
# filter strings and activation, which a baseline built against an older OpenMS does not read: it would tag
# that archive at -fragment_tolerance where this build, like the mzML run, reads ion trap. An archive of the
# baseline's carries what both read alike.
if "$BIN" -in "$MZ" -out "$TMP/mzp.tsv" -out_spectra "$TMP/fixture-cand.mzpeak" -max_evalue 0 -no_progress > "$TMP/mzp.log" 2>&1 \
   && [ -s "$TMP/fixture-cand.mzpeak" ]; then
  if "$BASE" -in "$MZ" -out "$TMP/mzpb.tsv" -out_spectra "$TMP/fixture.mzpeak" -max_evalue 0 -no_progress > "$TMP/mzpb.log" 2>&1 \
     && [ -s "$TMP/fixture.mzpeak" ]; then
    run mzpeak-in "$TMP/fixture.mzpeak" plain "$DA -census -qc_out qc.tsv"
  else
    cat "$TMP/mzpb.log" >&2; fail_now "the baseline's mzPeak export failed"
  fi
else
  cat "$TMP/mzp.log" >&2; fail_now "mzPeak export failed"
fi
# The default cases (recon, digest, label, mass gap, glyco, id formats, ProForma, spectra, species) at full
# precision. A skip (77) is a failure here: those comparisons are part of this test.
FASTAG_IDENTITY_FULL_PRECISION=1 FASTAG_BASELINE_BIN="$BASE" FASTAG_BASELINE_BUILDTAXDB="$BT" FASTAG_BASELINE_REQUIRED=1 \
  FASTAG_IDENTITY_INTERFACE=report \
  bash "$SRC/test/baseline_identity_test.sh" "$BIN" "$BT" "$MZ" "$FIX/Ecoli_MS2_small.fasta" "$SRC/data/digest" \
  "$SRC/data/taxonomy" > "$TMP/default.log" 2>&1
d=$?
[ $d = 0 ] || { cat "$TMP/default.log" >&2; fail_now "baseline_identity_test exit $d"; }
grep -q "^baseline_identity_test: all passed" "$TMP/default.log" || fail_now "baseline_identity_test did not report a pass"
else
  echo "score_identity_test: scope scoring: the mzPeak case and the delegated default cases (OpenMS-written formats) not compared"
fi
# Every case must have compared something, and every comparison must be SAME (or an allowed ADDED/PREFIX).
for l in $LABELS; do
  r="$TMP/$l/report.tsv"
  [ -s "$r" ] || { fail_now "$l: no report"; continue; }
  k=$(awk -F'\t' 'NR > 1 && $5 !~ /^INFO/' "$r" | wc -l | tr -d ' ')
  [ "$k" -gt 0 ] || fail_now "$l: no comparison"
  awk -F'\t' 'NR > 1 && $5 !~ /^(SAME|INFO|ADDED|PREFIX)/ { bad = 1 } END { exit bad }' "$r" || fail_now "$l: not all SAME"
done
cat "$TMP"/*/report.tsv 2>/dev/null | awk -F'\t' '$5 != "status"' > "$TMP/report.tsv"
if [ $rc != 0 ]; then
  awk -F'\t' '$5 != "SAME" && $5 !~ /^(INFO|ADDED|PREFIX)/' "$TMP/report.tsv" >&2
  echo "FAIL: score identity against $BASE" >&2; exit 1
fi
echo "score_identity_test: compared (label, case, threads, item, status):"
awk -F'\t' '$5 !~ /^INFO/ { print "  " $0 }' "$TMP/report.tsv"
n=$(awk -F'\t' '$5 !~ /^INFO/' "$TMP/report.tsv" | wc -l | tr -d ' ')
echo "score_identity_test: $n comparisons SAME against $BASE at full precision, 1 and 8 threads, scope $SCOPE; cutoffs $CUTS"
if [ "$SCOPE" = all ]; then grep -E "^baseline_identity(_test)?: |^  interface reported" "$TMP/default.log" | sed 's/^/  /'; fi
exit 0
