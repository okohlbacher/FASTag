#!/bin/bash
# PREREG-extension-da-stop (acceptance/1.22), DRAFT: the frozen release binary with and without -extension_da_stop
# on the held-out runs and the FTMS controls of runs.tsv, then score.py. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run study role(heldout|control) raw truth_kind(msms|mzid|tabb) truth taxids proteome
# Shared rules (freeze check, INVALID, PREREG_DONE): ../optins-common/run_lib.sh
# WITHDRAWN (owner 2026-12-24): -extension_da_stop was removed in 1.29.0 without this test (PREREG-extension-da-stop.md).
echo "PREREG-extension-da-stop is withdrawn: -extension_da_stop was removed in 1.29.0" >&2; exit 2
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../optins-common/run_lib.sh"
jobs() {
  tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw tk truth tax prot; do
    case $role in
      heldout) a="e6off e6on e3off e3on e2off e2on e0 e0on spoff spon sloff slon" ;;
      control) a="p6off p6on d6off d6on" ;;
      *) echo "bad role $role" >&2; return 1 ;;
    esac
    for arm in $a; do printf '%s\t%s\t%s\t%s\t%s\n' "$arm" "$role" "$run" "$raw" "$prot"; done
  done
}
one_job() {  # arm role run raw proteome -> O
  local arm=$1 prot=$5 T=(-max_tags 25)
  case ${arm%on} in
    e6|e6off) O=(-extension 6 "${T[@]}") ;;
    e3|e3off) O=(-extension 3 "${T[@]}") ;;
    e2|e2off) O=(-extension 2 "${T[@]}") ;;
    e0) O=("${T[@]}") ;;
    sp|spoff) O=(-preset species -species_out "$D/species.tsv") ;;
    sl|sloff) O=(-preset db_reduction -recon_fasta "$prot" -shortlist_out "$D/shortlist.tsv") ;;
    p6|p6off) O=(-extension 6 "${T[@]}") ;;
    d6|d6off) O=(-uniform_tolerance -fragment_tolerance 0.02 -fragment_tolerance_unit Da -extension 6 "${T[@]}") ;;
    *) return 1 ;;
  esac
  # The census lists every MS2 read: the truth join check; -qc_out counts the MS2 by analyser: the analyzer rules
  # (neither changes the tags).
  case $arm in e6off|p6off|d6off) O+=(-census_out "$D/census.tsv" -qc_out "$D/qc.tsv") ;; esac
  case $arm in *on) O+=(-extension_da_stop) ;; esac
}
run_all
