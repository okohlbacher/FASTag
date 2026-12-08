#!/bin/bash
# PREREG-gap-groups (acceptance/1.22), DRAFT: W0/W1 (600 ppm, without / with -gap_groups), D0/D1 (defaults),
# P0/P1 (defaults, FTMS controls) per runs.tsv, then score.py. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: the columns of ../extension-da-stop/runs.tsv; roles heldout|control (the preregistered run) or
# pilot only (the sizing pilot on development data). Shared rules: ../optins-common/run_lib.sh
# WITHDRAWN (owner 2026-12-08): -gap_groups was removed in 1.22.0 without this test (PREREG-gap-groups.md).
echo "PREREG-gap-groups is withdrawn: -gap_groups was removed in 1.22.0" >&2; exit 2
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../optins-common/run_lib.sh"
jobs() {
  tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw rest; do
    case $role in heldout) a="W0 W1 D0 D1" ;; pilot) a="W0 W1" ;; control) a="P0 P1" ;;
      *) echo "bad role $role" >&2; return 1 ;; esac
    for arm in $a; do printf '%s\t%s\t%s\t%s\t-\n' "$arm" "$role" "$run" "$raw"; done
  done
}
one_job() {  # -> O; census and qc in every arm (the CLI test's identity files; W0's census is the MS2 list)
  O=(-max_tags 25 -census_out auto -qc_out "$D/qc.tsv")
  case $1 in W*) O+=(-uniform_tolerance -fragment_tolerance 600 -fragment_tolerance_unit ppm) ;; esac
  case $1 in *1) O+=(-gap_groups) ;; esac
}
run_all
