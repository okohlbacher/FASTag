#!/bin/bash
# PREREG-census-mirror-check (acceptance/1.22), DRAFT: OFF / ON (-census_mirror_check) per run of runs.tsv, then
# score.py. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run stratum role(heldout|nofasta) raw truth_kind(tabb|ursgal) truth fasta label(none|TMT|iTRAQ)
# Shared rules: ../optins-common/run_lib.sh
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../optins-common/run_lib.sh"
jobs() {
  tail -n +2 "$RUNS" | while IFS=$'\t' read -r run stratum role raw tk truth fasta label; do
    for arm in OFF ON; do printf '%s\t%s\t%s\t%s\t%s|%s\n' "$arm" "$role" "$run" "$raw" "$fasta" "$label"; done
  done
}
one_job() {  # arm role run raw fasta|label -> O
  local arm=$1 role=$2 fasta=${5%%|*} label=${5##*|}
  O=(-census_out "$D/census.tsv" -census_summary_out "$D/census_summary.tsv" -census_score)
  case $label in
    none) ;;
    TMT) O+=(-fixed_modifications "Carbamidomethyl (C)" "TMT6plex (K)" "TMT6plex (N-term)") ;;
    iTRAQ) O+=(-fixed_modifications "Carbamidomethyl (C)" "iTRAQ4plex (K)" "iTRAQ4plex (N-term)") ;;
    *) return 1 ;;
  esac
  case $role in
    heldout) O+=(-fasta "$fasta" -extension 3 -recon_out "$D/recon.tsv" -shortlist_out "$D/shortlist.tsv") ;;
    nofasta) ;;
    *) return 1 ;;
  esac
  [ "$arm" = ON ] && O+=(-census_mirror_check)
  return 0
}
run_all
