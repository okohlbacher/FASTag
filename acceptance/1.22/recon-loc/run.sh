#!/bin/bash
# PREREG-recon-loc-detail and PREREG-recon-loc-neutral-loss (acceptance/1.22), DRAFT: one run set, four arms:
#   OFF -recon_localize | DET + -recon_loc_detail | NL + -recon_loc_detail -recon_loc_neutral_loss
#   NLX -recon_localize -recon_loc_neutral_loss (no detail; integrity only)
# Phospho is NOT given to FASTag (a phosphorylation is a +79.966 gap), as in development (F5).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run study role(enriched|unenriched|library|library_pY) raw truth_kind(msms|library) truth fasta label
# INVALID in STATUS on an existing work dir, any FASTag exit other than 0, or invalid scoring input.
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
  tail -n +2 "$RUNS" | awk -F'\t' '{ print $4; print $6; print $7 }' | sort -u |
    while read -r f; do sha256sum "$f"; done; } > "$W/inputs.sha256" || invalid "an input file is missing"

tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw tk truth fasta label; do
  for arm in OFF DET NL NLX; do printf '%s\t%s\t%s\t%s\t%s\n' "$run" "$arm" "$raw" "$fasta" "$label"; done
done > "$W/jobs.tsv"

one() {
  IFS=$'\t' read -r run arm raw fasta label <<< "$1"
  local d=$W/$arm/$run
  mkdir -p "$d"
  local o=(-fragment_tolerance 20 -fragment_tolerance_unit ppm -extension 3 -recon_fasta "$fasta"
           -recon_out "$d/recon.tsv" -recon_localize -variable_modifications "Oxidation (M)")
  case $label in
    none) o+=(-fixed_modifications "Carbamidomethyl (C)") ;;
    TMTpro) o+=(-fixed_modifications "Carbamidomethyl (C)" "TMTpro (K)" "TMTpro (N-term)") ;;
    *) echo 98 > "$d/rc"; return ;;
  esac
  case $arm in
    DET) o+=(-recon_loc_detail -delta_out "$d/delta.tsv") ;;
    NL) o+=(-recon_loc_detail -recon_loc_neutral_loss -delta_out "$d/delta.tsv") ;;
    NLX) o+=(-recon_loc_neutral_loss) ;;
  esac
  local rc=0
  ( cd "$d" && "$BIN" -in "$raw" -out "$d/tags.tsv" "${o[@]}" -threads 16 -no_progress \
      > run.out 2> run.err < /dev/null ) || rc=$?
  echo "$rc" > "$d/rc"
}
export -f one; export W BIN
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
