#!/bin/bash
# PREREG-delta-shifts (acceptance/1.22): run 1.21.3 (before) and the frozen candidate (after) on the held-out runs of
# runs.tsv, extract the authors' PSMs, score. On dax (IBMI), as the 1.21.4 .raw proof.
#   run.sh <candidate FASTag> <candidate source tree (the tagged commit)> <new work dir>
# Fails fast: a work dir that exists, a FASTag run that does not exit 0, or invalid scoring input stop the run with
# INVALID in STATUS (an invalid execution, not a gate failure); PREREG_DONE only after score.py wrote result.json.
set -euo pipefail
CAND=$1; SRC=$2; W=$3
OPT=/ceph/ibmi/abi/oliver/opt; REL=$OPT/fastag-1.21.3/FASTag/FASTag
RAW=/ceph/ibmi/abi/data/PXD/PXD000865/raw
FASTA=/ceph/ibmi/abi/oliver/fastag-bench/qc-validation/fasta/uniprot-UP000005640-sp.fasta
HERE=$(cd "$(dirname "$0")" && pwd)
[ -e "$W" ] && { echo "work dir $W exists: use a new one" >&2; exit 1; }
mkdir -p "$W/in" "$W/before" "$W/after" "$W/authors"
ST=$W/STATUS
invalid() { echo "INVALID: $*" >> "$ST"; exit 1; }
export DOTNET_ROOT=$OPT/dotnet-8 OPENMS_TMPDIR=/dev/shm/$USER-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
mkdir -p "$OPENMS_TMPDIR"
echo "start $(date '+%F %T %Z') candidate $(git -C "$SRC" rev-parse HEAD 2>/dev/null || echo "$SRC")" > "$ST"
{ sha256sum "$CAND" "$REL" "$FASTA" "$HERE/score.py" "$HERE/runs.tsv" "$HERE/run.sh" "$RAW/Cellzome_adopted.zip"
  find "$SRC/data/digest" -type f -print0 | sort -z | xargs -0 sha256sum; } > "$W/inputs.sha256"
tail -n +2 "$HERE/runs.tsv" | cut -f1 | while read -r n; do
  cp "$RAW/$n.raw" "$W/in/"
  sha256sum "$W/in/$n.raw" >> "$W/inputs.sha256"
  for side in before after; do
    bin=$REL; [ $side = after ] && bin=$CAND
    d=$W/$side/$n; mkdir -p "$d"
    rc=0
    ( cd "$d"
      if [ $side = after ]; then
        export FASTAG_DIGEST_DIR=$SRC/data/digest FASTAG_DELTA_ISO_DUMP=$d/iso_control.tsv
        export FASTAG_DELTA_ISO_STEPS=0.85,0.875,1.125,1.15
      fi
      "$bin" -in "$W/in/$n.raw" -out tags.tsv -fasta "$FASTA" -recon_out recon.tsv -delta_out delta.tsv \
        -massgap_out massgap.tsv -delta_counts_out delta_counts.tsv -delta_spectra_out delta_spectra.tsv \
        -tag_length 4 -extension 6 -threads 48 > run.out 2> run.err < /dev/null ) || rc=$?
    echo "$side $n rc $rc" >> "$ST"
    [ $rc = 0 ] || invalid "$side $n exited $rc"
  done
done
( cd "$W/authors" && unzip -o -q "$RAW/Cellzome_adopted.zip" "Cellzome_adopted/phosphostudy_A204_(P75412)_PSMs.csv" )
rc=0
python3 -I "$HERE/score.py" "$HERE/runs.tsv" "$W/before" "$W/after" \
  "$W/authors/Cellzome_adopted/phosphostudy_A204_(P75412)_PSMs.csv" "$W/result.json" > "$W/score.log" 2>&1 || rc=$?
[ $rc = 0 ] && [ -s "$W/result.json" ] || invalid "score.py exited $rc (score.log)"
echo "score rc 0 $(date '+%F %T %Z')" >> "$ST"
echo PREREG_DONE >> "$ST"
