#!/bin/bash
# alkdbfree3 staging on node data: prefetch in 8 lanes, then stage.py per class in parallel (each class keeps its
# own draw order and spares; manifests merged afterwards in class order CAM, PROP, NEM, MMTS, NONE).
set -u
W=/scratch/kohlbach/alkdbfree3/heldout
export PXD_ROOT=/scratch/kohlbach/alkdbfree3/pxdroot
mkdir -p $PXD_ROOT $W/stage $W/prefetch
cd $W
for k in 0 1 2 3 4 5 6 7; do bash scripts/prefetch.sh $k 8 inputs > prefetch/lane$k.log 2>&1 & done
wait
for c in CAM PROP NEM MMTS NONE; do
  mkdir -p stage/$c
  awk -F'\t' -v c=$c 'NR==1 || $2==c' inputs/truth.tsv > stage/$c/truth.tsv
  python3 -I scripts/stage.py stage/$c/truth.tsv inputs/candidate_files.tsv stage/$c > stage/$c/stage.log 2>&1 &
done
wait
head -1 stage/CAM/manifest.tsv > manifest.tsv
for c in CAM PROP NEM MMTS NONE; do tail -n +2 stage/$c/manifest.tsv >> manifest.tsv; done
cat stage/*/staging_log.tsv > staging_log.tsv
echo STAGE_ALL_DONE
