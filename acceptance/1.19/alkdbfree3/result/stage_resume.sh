#!/bin/bash
# alkdbfree3 staging, resumed after prefetch 2 (procedural): stage.py per class again for the classes given (it
# resumes from each class's manifest; the selection rule is unchanged), then the merge of stage_all.sh.
# usage: stage_resume.sh <lanes> <classes, e.g. CAM,PROP,NEM,MMTS>
set -u
W=/scratch/kohlbach/alkdbfree3/heldout
export PXD_ROOT=/scratch/kohlbach/alkdbfree3/pxdroot
cd $W
n=$1
for k in $(seq 0 $((n - 1))); do bash scripts/prefetch2.sh $k $n $2 > /dev/null 2>&1 & done
wait
for c in $(echo $2 | tr ',' ' '); do
  python3 -I scripts/stage.py stage/$c/truth.tsv inputs/candidate_files.tsv stage/$c >> stage/$c/stage.log 2>&1 &
done
wait
head -1 stage/CAM/manifest.tsv > manifest.tsv
for c in CAM PROP NEM MMTS NONE; do tail -n +2 stage/$c/manifest.tsv >> manifest.tsv; done
cat stage/*/staging_log.tsv > staging_log.tsv
echo STAGE_ALL_DONE >> stage_all.log
