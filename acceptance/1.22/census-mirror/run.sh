#!/bin/bash
# PREREG-census-mirror-check (acceptance/1.22), DRAFT: OFF / ON (-census_mirror_check) per run of runs.tsv, then
# score.py. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run stratum role(heldout|nofasta) raw truth_kind(tabb|ursgal) truth fasta label(none|TMT|iTRAQ)
# Shared rules: ../optins-common/run_lib.sh
# Before any job (run_lib.sh only notes a missing freeze): without FROZEN.sha256 beside this file only a development
# dry run starts (CENSUS_MIRROR_DEV set), and never on a run of the held-out manifest runs.tsv or of reserves.tsv;
# beside FROZEN.sha256, CENSUS_MIRROR_DEV is refused (the scorer refuses both again).
HERE=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 3 ] || { echo "usage: run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes]" >&2; exit 1; }
if [ -f "$HERE/FROZEN.sha256" ]; then
  [ -z "${CENSUS_MIRROR_DEV:-}" ] || { echo "CENSUS_MIRROR_DEV is refused once FROZEN.sha256 exists" >&2; exit 1; }
else
  [ -n "${CENSUS_MIRROR_DEV:-}" ] || { echo "no FROZEN.sha256 beside run.sh: a preregistered run needs the freeze" \
    "(PREREG section 8); a development dry run sets CENSUS_MIRROR_DEV" >&2; exit 1; }
  [ -f "$HERE/runs.tsv" ] && [ -f "$HERE/reserves.tsv" ] && [ -f "$2" ] || {
    echo "development dry run refused: needs $HERE/runs.tsv, $HERE/reserves.tsv and $2" >&2; exit 1; }
  held=$(awk -F'\t' 'FNR == 1 { f++; for (i = 1; i <= NF; i++) c[f, $i] = i; next }
                     f <= 2 { h[$c[f, "run"]] = 1; next }
                     ($c[f, "run"] in h) { print $c[f, "run"] }' "$HERE/runs.tsv" "$HERE/reserves.tsv" "$2" | sort -u)
  [ -z "$held" ] || { echo "development dry run refused, held-out or reserve runs in $2: $(echo $held | head -c 300)" >&2
                      exit 1; }
fi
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
