#!/bin/bash
# PREREG-extension-ppm-stop (acceptance/1.22), DRAFT: the frozen FASTag with and without -extension_ppm_stop on the
# held-out Orbitrap runs and the ion-trap controls of runs.tsv, then score.py. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run study role(heldout|control) raw truth_kind(msms|mzid|tabb) truth taxids proteome
# Shared rules (preflight, freeze check, INVALID, PREREG_DONE): ../optins-common/run_lib.sh
HERE=$(cd "$(dirname "$0")" && pwd)
# r1h (2026-12-18): runs.tsv is written after the freeze tag by ../optins-common/postfreeze.py (eligibility on the
# author files, draw, manifest; the owner's PRIDE rule as extended 2026-12-17) and must reproduce before any job;
# FASTag runs on the .NET runtime of the frozen bundle. Read by run_lib.sh and, literally, by postfreeze.py.
OPTINS_POSTFREEZE_TAG=prereg/extension-ppm-stop-1
OPTINS_POSTFREEZE_ELIGIBILITY="--analyzer FTMS --fragmentation any"
OPTINS_DOTNET_BUNDLED=1
. "$HERE/../optins-common/run_lib.sh"
jobs() {
  tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw tk truth tax prot; do
    case $role in
      heldout) a="e6off e6on e3off e3on e2off e2on e0 e0on spoff spon sloff slon choff chon" ;;
      control) a="i6off i6on" ;;
      *) echo "bad role $role" >&2; return 1 ;;
    esac
    for arm in $a; do printf '%s\t%s\t%s\t%s\t%s\n' "$arm" "$role" "$run" "$raw" "$prot"; done
  done
}
one_job() {  # arm role run raw proteome -> O
  local arm=$1 prot=$5 T=(-max_tags 25)
  case ${arm%on} in
    e6|e6off|i6|i6off) O=(-extension 6 "${T[@]}") ;;
    e3|e3off) O=(-extension 3 "${T[@]}") ;;
    e2|e2off) O=(-extension 2 "${T[@]}") ;;
    e0) O=("${T[@]}") ;;
    sp|spoff) O=(-preset species -species_out "$D/species.tsv") ;;
    sl|sloff) O=(-preset db_reduction -recon_fasta "$prot" -shortlist_out "$D/shortlist.tsv") ;;
    ch|choff) O=(-preset characterize -digest_out "$D/digest.tsv" -label_out "$D/label.tsv" -alkylation_out "$D/alkylation.tsv") ;;
    *) return 1 ;;
  esac
  # The census lists every MS2 read (the truth join check); -qc_out counts the MS2 by analyser (the analyzer rules).
  # Neither changes the tags.
  case $arm in e6off|i6off) O+=(-census_out "$D/census.tsv" -qc_out "$D/qc.tsv") ;; esac
  case $arm in *on) O+=(-extension_ppm_stop) ;; esac
}
run_all
