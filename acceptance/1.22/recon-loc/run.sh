#!/bin/bash
# PREREG-recon-loc-detail and PREREG-recon-loc-neutral-loss (acceptance/1.22), DRAFT: one run set, four arms:
#   OFF -recon_localize | DET + -recon_loc_detail | NL + -recon_loc_detail -recon_loc_neutral_loss
#   NLX -recon_localize -recon_loc_neutral_loss (no detail; integrity only)
# Every arm writes -delta_out (so OFF and DET differ only by the flag); OFF also writes the census (the MS2 list
# for the truth join). Phospho is NOT given to FASTag (a phosphorylation is a +79.966 gap), as in development (F5).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run study role(enriched|unenriched|library|library_pY) raw truth_kind(msms|library) truth fasta label
# Shared rules: ../optins-common/run_lib.sh
HERE=$(cd "$(dirname "$0")" && pwd)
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
