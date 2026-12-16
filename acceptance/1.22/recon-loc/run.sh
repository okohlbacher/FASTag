#!/bin/bash
# PREREG-recon-loc-detail and PREREG-recon-loc-neutral-loss (acceptance/1.22), DRAFT: one run set, four arms:
#   OFF -recon_localize | DET + -recon_loc_detail | NL + -recon_loc_detail -recon_loc_neutral_loss
#   NLX -recon_localize -recon_loc_neutral_loss (no detail; integrity only)
# Every arm writes -delta_out (so OFF and DET differ only by the flag); OFF also writes the census (the MS2 list
# for the truth join). Phospho is NOT given to FASTag (a phosphorylation is a +79.966 gap), as in development (F5).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run study role(enriched|unenriched|library|library_pY) raw truth_kind(msms|library) truth fasta label
# Shared rules: ../optins-common/run_lib.sh
# Before any job, whichever run_lib.sh is beside this file (the old one only noted a missing freeze; the one of
# PR #376 refuses it unless OPTINS_DRY_RUN=1): without FROZEN.sha256 beside this file only a development dry run
# starts (RECON_LOC_DRY_RUN=1, which exports OPTINS_DRY_RUN=1 for run_lib.sh), and never on a run of the held-out
# manifest runs.tsv; beside FROZEN.sha256, RECON_LOC_DRY_RUN=1 is refused (the scorer refuses it again, but only
# after the jobs). thresholds.tsv must pass the scorer's check (score.py --thresholds) before any job.
HERE=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 3 ] || { echo "usage: run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes]" >&2; exit 1; }
if [ -f "$HERE/FROZEN.sha256" ]; then
  [ "${RECON_LOC_DRY_RUN:-}" != 1 ] || { echo "RECON_LOC_DRY_RUN=1 is refused once FROZEN.sha256 exists" >&2; exit 1; }
else
  [ "${RECON_LOC_DRY_RUN:-}" = 1 ] || { echo "no FROZEN.sha256 beside run.sh: a preregistered run needs the freeze" \
    "(PREREG-recon-loc-detail section 8); a development dry run sets RECON_LOC_DRY_RUN=1" >&2; exit 1; }
  [ -f "$HERE/runs.tsv" ] && [ -f "$2" ] || {
    echo "development dry run refused: needs $HERE/runs.tsv and $2" >&2; exit 1; }
  held=$(awk -F'\t' 'FNR == 1 { f++; for (i = 1; i <= NF; i++) c[f, $i] = i; next }
                     f == 1 { h[$c[f, "run"]] = 1; next }
                     ($c[f, "run"] in h) { print $c[f, "run"] }' "$HERE/runs.tsv" "$2" | sort -u)
  [ -z "$held" ] || { echo "development dry run refused, held-out runs in $2: $(echo $held | head -c 300)" >&2
                      exit 1; }
  export OPTINS_DRY_RUN=1
fi
python3 -I -B "$HERE/score.py" --thresholds > /dev/null || { echo "thresholds.tsv refused by score.py" >&2; exit 1; }
. "$HERE/../optins-common/run_lib.sh"
jobs() {
  tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw tk truth fasta label; do
    for arm in OFF DET NL NLX; do printf '%s\t%s\t%s\t%s\t%s|%s\n' "$arm" "$role" "$run" "$raw" "$fasta" "$label"; done
  done
}
one_job() {  # arm role run raw fasta|label -> O
  local arm=$1 fasta=${5%%|*} label=${5##*|}
  O=(-fragment_tolerance 20 -fragment_tolerance_unit ppm -extension 3 -recon_fasta "$fasta"
     -recon_out "$D/recon.tsv" -recon_localize -variable_modifications "Oxidation (M)" -delta_out "$D/delta.tsv")
  case $label in
    none) O+=(-fixed_modifications "Carbamidomethyl (C)") ;;
    TMTpro) O+=(-fixed_modifications "Carbamidomethyl (C)" "TMTpro (K)" "TMTpro (N-term)") ;;
    *) return 1 ;;
  esac
  case $arm in
    OFF) O+=(-census_out "$D/census.tsv") ;;
    DET) O+=(-recon_loc_detail) ;;
    NL) O+=(-recon_loc_detail -recon_loc_neutral_loss) ;;
    NLX) O+=(-recon_loc_neutral_loss) ;;
    *) return 1 ;;
  esac
}
run_all
