#!/bin/bash
# PREREG-delta-shifts (acceptance/1.22): run 1.21.3 (before) and the frozen candidate (after) on the held-out runs of
# runs.tsv, extract the authors' PSMs of those runs, score. On dax (IBMI), as the 1.21.4 .raw proof.
#   run.sh <candidate FASTag> <candidate source tree> <work dir>
set -u
CAND=$1; SRC=$2; W=$3
OPT=/ceph/ibmi/abi/oliver/opt; REL=$OPT/fastag-1.21.3/FASTag/FASTag
RAW=/ceph/ibmi/abi/data/PXD/PXD000865/raw
FASTA=/ceph/ibmi/abi/oliver/fastag-bench/qc-validation/fasta/uniprot-UP000005640-sp.fasta
HERE=$(cd "$(dirname "$0")" && pwd)
export DOTNET_ROOT=$OPT/dotnet-8 OPENMS_TMPDIR=/dev/shm/$USER-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
mkdir -p "$OPENMS_TMPDIR" "$W/in" "$W/before" "$W/after" "$W/authors"
sha256sum "$CAND" "$REL" "$FASTA" "$HERE/score.py" "$HERE/runs.tsv" > "$W/inputs.sha256"
tail -n +2 "$HERE/runs.tsv" | cut -f1 | while read -r n; do
  [ -f "$W/in/$n.raw" ] || cp "$RAW/$n.raw" "$W/in/"
  sha256sum "$W/in/$n.raw" >> "$W/inputs.sha256"
  for side in before after; do
    bin=$REL; [ $side = after ] && bin=$CAND
    d=$W/$side/$n; mkdir -p "$d"
    ( cd "$d" && if [ $side = after ]; then export FASTAG_DIGEST_DIR=$SRC/data/digest; fi
      "$bin" -in "$W/in/$n.raw" -out tags.tsv -fasta "$FASTA" -recon_out recon.tsv -delta_out delta.tsv \
        -massgap_out massgap.tsv -delta_counts_out delta_counts.tsv -delta_spectra_out delta_spectra.tsv \
        -tag_length 4 -extension 6 -threads 48 > run.out 2> run.err < /dev/null
      echo "$side $n rc $?" >> "$W/RUNS.STATUS" )
  done
done
# The authors' PSMs (Cellzome_adopted.zip, phosphostudy_A204_(P75412)_PSMs.csv) of the held-out runs.
( cd "$W/authors" && unzip -o -q "$RAW/Cellzome_adopted.zip" "Cellzome_adopted/phosphostudy_A204_(P75412)_PSMs.csv" )
python3 -I "$HERE/score.py" "$HERE/runs.tsv" "$W/before" "$W/after" \
  "$W/authors/Cellzome_adopted/phosphostudy_A204_(P75412)_PSMs.csv" "$W/result.json" > "$W/score.log" 2>&1
echo "score rc $?" >> "$W/RUNS.STATUS"; echo PREREG_DONE >> "$W/RUNS.STATUS"
