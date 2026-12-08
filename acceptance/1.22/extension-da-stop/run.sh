#!/bin/bash
# PREREG-extension-da-stop (acceptance/1.22), DRAFT: run the frozen release binary with and without
# -extension_da_stop on the held-out runs and controls of runs.tsv, then score. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]   (the frozen runs.tsv; a dev runs file for the dry run)
# runs.tsv columns: run study role(heldout|control) raw truth_kind(msms|mzid|tabb) truth taxids proteome
# Fails fast: an existing work dir, any FASTag exit other than 0, or invalid scoring input write INVALID to STATUS
# (an invalid execution, rerun from scratch; not a gate result). PREREG_DONE only after score.py wrote result.json.
set -euo pipefail
BIN=$1; RUNS=$(cd "$(dirname "$2")" && pwd)/$(basename "$2"); W=$3; LANES=${4:-8}
HERE=$(cd "$(dirname "$0")" && pwd)
[ -e "$W" ] && { echo "work dir $W exists: use a new one" >&2; exit 1; }
mkdir -p "$W"
ST=$W/STATUS
invalid() { echo "INVALID: $*" >> "$ST"; exit 1; }
export OPENMS_TMPDIR=/dev/shm/$USER-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
export DOTNET_ROOT=${DOTNET_ROOT:-/ceph/ibmi/abi/oliver/opt/dotnet-8}
mkdir -p "$OPENMS_TMPDIR"
echo "start $(date '+%F %T %Z') $("$BIN" --version 2>&1 | head -1)" > "$ST"
{ sha256sum "$BIN" "$HERE/run.sh" "$HERE/score.py" "$RUNS"
  tail -n +2 "$RUNS" | awk -F'\t' '{ print $4; print $6; if ($8 != "-") print $8 }' | sort -u |
    while read -r f; do sha256sum "$f"; done; } > "$W/inputs.sha256" || invalid "an input file is missing"

# One job per (run, arm): <run>\t<arm>\t<raw>\t<proteome>
TAG="-max_tags 25"
arms_heldout="e6off e6on e3off e3on e2off e2on e0 e0on spoff spon sloff slon"
arms_control="p6off p6on d6off d6on"
tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw tk truth tax prot; do
  case $role in heldout) a=$arms_heldout ;; control) a=$arms_control ;; *) echo "bad role $role" >&2; exit 1 ;; esac
  for arm in $a; do printf '%s\t%s\t%s\t%s\n' "$run" "$arm" "$raw" "$prot"; done
done > "$W/jobs.tsv"

one() {
  IFS=$'\t' read -r run arm raw prot <<< "$1"
  local d=$W/$arm/$run o=()
  mkdir -p "$d"
  case ${arm%on} in
    e6|e6off) o=(-extension 6 $TAG) ;;
    e3|e3off) o=(-extension 3 $TAG) ;;
    e2|e2off) o=(-extension 2 $TAG) ;;
    e0) o=($TAG) ;;
    sp|spoff) o=(-preset species -species_out "$d/species.tsv") ;;
    sl|sloff) o=(-preset db_reduction -recon_fasta "$prot" -shortlist_out "$d/shortlist.tsv") ;;
    p6|p6off) o=(-extension 6 $TAG) ;;
    d6|d6off) o=(-uniform_tolerance -fragment_tolerance 0.02 -fragment_tolerance_unit Da -extension 6 $TAG) ;;
    *) echo 99 > "$d/rc"; return ;;
  esac
  case $arm in *on) o+=(-extension_da_stop) ;; esac
  local rc=0
  ( cd "$d" && "$BIN" -in "$raw" -out "$d/tags.tsv" "${o[@]}" -threads 16 -no_progress \
      > run.out 2> run.err < /dev/null ) || rc=$?
  echo "$rc" > "$d/rc"
}
export -f one; export W BIN TAG
tr '\n' '\0' < "$W/jobs.tsv" | xargs -0 -P "$LANES" -I{} bash -c 'one "$@"' _ {}
bad=$(awk -F'\t' '{ print $2 "/" $1 }' "$W/jobs.tsv" | while read -r p; do
        [ "$(cat "$W/$p/rc" 2>/dev/null)" = 0 ] || echo "$p"; done)
[ -z "$bad" ] || invalid "FASTag failed: $(echo $bad | head -c 400)"
echo "fastag done $(date '+%F %T %Z')" >> "$ST"
rc=0
python3 -I "$HERE/score.py" "$RUNS" "$W" "$W/result.json" > "$W/score.log" 2>&1 || rc=$?
[ $rc = 0 ] && [ -s "$W/result.json" ] || invalid "score.py exited $rc (score.log)"
echo "score rc 0 $(date '+%F %T %Z')" >> "$ST"
echo PREREG_DONE >> "$ST"
