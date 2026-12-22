#!/usr/bin/env bash
# The identity gate for byte-identical changes (the FASTag 1.12 prep items and
# every later refactor that must not change outputs), on node data. A branch
# counts as gated only when this prints GATE JOB PASS; reports quote that line.
#
#   gate_job.sh <candidate FASTag (wrapper or binary)> <outdir>
#
# Runs, and requires, all of:
#   1. gate.sh against GATE_REFS (default refs-1.28.0: the digests of the
#      pinned 1.28.0 release bundle, written on node data with gate.sh --refs;
#      gate.sh gives a 1.21 binary the 1.21 spelling of its cases; refs-1.10.0
#      failed 5 of 9 cases on 1.16.6 by design, #178): "GATE PASS";
#   2. tools/baseline_identity_gate.sh against the pinned release, 1.28.0
#      (the linux-x64 release bundle, and a buildtaxdb built from the v1.28.0
#      tree; #178), including buildtaxdb: "BASELINE IDENTITY PASS". The pin
#      moves to the newest release when a release changes outputs or option
#      descriptions by design (1.16.6 until 1.17.0 changed the -qc_out
#      description; 1.18.1 until 1.21.3 changed the alkylation default; 1.21.3
#      until 1.22.0 removed -gap_groups, appended -delta_out columns (1.21.6) and
#      moved the OpenMS pin to efc0382897; 1.22.0 until 1.25.0: 1.23.0
#      changed the parameter order of some -out_spectra mzML written from
#      mzPeak, 1.23.1 moved the OpenMS pin to cabcbfec42, 1.24.0 changed four
#      option descriptions, and 1.25.0 added a -qc_out row (qc_version 6) and
#      moved to index masses summed per range (#400; on the gate's fasta_recon,
#      delta_mass moves by 0.0001 Da in 20 of 46,157 recon.tsv rows, and one
#      delta.tsv row by 0.0005 Da); 1.25.0 until 1.26.0: 1.26.0 writes the
#      parameters of -out_spectra .mzML from mzPeak in the archive's order at
#      every thread count (#413; no gate case writes .mzML from mzPeak, so
#      refs-1.26.0 equal refs-1.25.0 but for the version info line), and CI's
#      OpenMS identity moved with conda-forge's packages. FASTag 1.27.0
#      adds spectrum_type to mzPeak and updates some delta annotations after
#      the OpenMS develop repin. Build candidates against
#      /ceph/ibmi/abi/oliver/opt/openms-develop-a37ab80b6c-vendor.
#      FASTag 1.28.0 uses OpenMS 3f5f455274 for streaming mzPeak export.
#      An older baseline runs through tools/baseline_compat.sh, which
#      restores legacy defaults; its interface case is not compared.
#   3. with GATE_JOB_BUILD=<build dir>: ctest of every test that compares
#      with FASTAG_BASELINE_BIN (baseline_identity_test, recon_ids_test,
#      shortlist_cli_test, the charge_cli_test parts, species_call_cli_test,
#      species_orientation_cli_test, ion_series_cli_test, complement_cli_test,
#      profile_cli_test, mzpeak_passes_test) with FASTAG_BASELINE_REQUIRED=1, so the fixture
#      comparison cannot skip (run it in the build environment).
#
# Appended columns (2026-12-08): gate.sh counts a -delta_out (-delta_counts_out)
# file as equal when its leading 16 columns (the reference's keys) are the
# reference output's byte for byte and only the columns (keys) of 1.21.6 follow
# (#324); the rule is bc_digest_appended of tools/baseline_compat.sh, which this
# script hands to gate.sh as GATE_COMPAT (gate.sh's own default is the copy in
# $GATE). Every other gate.sh line is compared byte for byte; GATE_APPENDED=0
# switches the rule off. Against refs-1.28.0 (1.22.0 and later write those
# columns) it accepts nothing; it acts only for refs of a release before 1.21.6.
#
# Environment: GATE (default /ceph/ibmi/abi/oliver/fastag-gate), GATE_REFS, GATE_COMPAT, GATE_APPENDED,
# FASTAG_BASELINE_BIN, FASTAG_CANDIDATE_BUILDTAXDB, FASTAG_BASELINE_BUILDTAXDB
# (defaults as in tools/baseline_identity_gate.sh), GATE_JOB_BUILD, and what
# gate.sh and baseline_identity_gate.sh read.
set -u
export LC_ALL=C LANG=C  # sort, comm, join and uniq in the C order whatever the caller's locale
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
CAND=${1:?candidate FASTag}
OUT=${2:?outdir}
GATE=${GATE:-/ceph/ibmi/abi/oliver/fastag-gate}
export GATE_REFS=${GATE_REFS:-$GATE/refs-1.28.0}
export GATE_COMPAT=${GATE_COMPAT:-$HERE/baseline_compat.sh}
export FASTAG_BASELINE_BIN=${FASTAG_BASELINE_BIN:-/ceph/ibmi/abi/oliver/opt/fastag-1.28.0/FASTag/FASTag}
export FASTAG_BASELINE_BUILDTAXDB=${FASTAG_BASELINE_BUILDTAXDB:-/ceph/ibmi/abi/oliver/opt/fastag-1.28.0-tools/buildtaxdb}
export FASTAG_DIGEST_DIR=${FASTAG_DIGEST_DIR:-$HERE/../data/digest}
mkdir -p "$OUT" || exit 2
OUT=$(CDPATH= cd -- "$OUT" && pwd)
res=""
rm -rf "$OUT/gate"
"$GATE/gate.sh" "$CAND" "$OUT/gate" > "$OUT/gate.log" 2>&1
g=$(grep -E '^GATE (PASS|FAIL)' "$OUT/gate.log" | tail -1)
case $g in "GATE PASS"*) res="$res ok:gate" ;; *) res="$res FAIL:gate" ;; esac
echo "1. ${g:-gate.sh gave no verdict} (log $OUT/gate.log)"
rm -rf "$OUT/baseline"
bash "$HERE/baseline_identity_gate.sh" "$CAND" "$OUT/baseline" > "$OUT/baseline.log" 2>&1
b=$(grep -E '^BASELINE IDENTITY (PASS|FAIL)' "$OUT/baseline.log" | tail -1)
case $b in "BASELINE IDENTITY PASS"*) res="$res ok:baseline" ;; *) res="$res FAIL:baseline" ;; esac
echo "2. ${b:-baseline_identity_gate.sh gave no verdict} (log $OUT/baseline.log)"
GATE_JOB_TESTS='^(baseline_identity_test|recon_ids_test|shortlist_cli_test|charge_cli_test_(defaults|calls|threads|species)|species_call_cli_test|species_orientation_cli_test|ion_series_cli_test|complement_cli_test|profile_cli_test|mzpeak_passes_test)$'
GATE_JOB_NTESTS=13  # every name above, the charge test in its four parts: fewer means a stale or partial build
if [ -n "${GATE_JOB_BUILD:-}" ]; then
  # ctest runs the FASTag of GATE_JOB_BUILD: it must be the candidate's binary (a wrapper may exec it).
  if [ ! "$CAND" -ef "$GATE_JOB_BUILD/FASTag" ] && ! cmp -s "$CAND" "$GATE_JOB_BUILD/FASTag" \
     && ! grep -qF "$GATE_JOB_BUILD/FASTag" "$CAND" 2>/dev/null; then
    echo "3. ctest FAILED: GATE_JOB_BUILD's FASTag ($GATE_JOB_BUILD/FASTag) is not the candidate ($CAND)"
    res="$res FAIL:ctest-build"
  fi
  FASTAG_BASELINE_REQUIRED=1 ctest --test-dir "$GATE_JOB_BUILD" -R "$GATE_JOB_TESTS" \
    --output-on-failure > "$OUT/ctest.log" 2>&1
  # CMake 3.x prints "100% tests passed, 0 tests failed out of N", 4.x "100% tests passed out of N".
  if [ $? = 0 ] && grep -Eq "^100% tests passed(, 0 tests failed)? out of $GATE_JOB_NTESTS\$" "$OUT/ctest.log" \
     && ! grep -q 'Skipped' "$OUT/ctest.log"; then res="$res ok:ctest"; echo "3. ctest of the baseline tests: passed (log $OUT/ctest.log)"
  else res="$res FAIL:ctest"; echo "3. ctest of the baseline tests: FAILED (log $OUT/ctest.log)"; fi
else
  echo "3. ctest not run here (GATE_JOB_BUILD unset): run it with FASTAG_BASELINE_REQUIRED=1"
fi
case $res in *FAIL:*) echo "GATE JOB FAIL:$res"; exit 1 ;; esac
echo "GATE JOB PASS:$res"
