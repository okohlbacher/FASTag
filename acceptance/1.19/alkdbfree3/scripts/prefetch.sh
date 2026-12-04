#!/bin/bash
# alkdbfree3 prefetch (planned; it only does earlier, in parallel, what stage.py does first):
# lane k of n: pxd get + pxd convert of each held-out project's first candidate file. PXD_ROOT is set by the caller.
k=$1; n=$2; C=$3   # C = inputs dir with truth.tsv and candidate_files.tsv
P=/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd
i=0
awk -F'\t' 'NR==FNR { if ($5=="heldout") h[$1]=1; next } FNR>1 && $3==1 && ($1 in h) {print $1"\t"$4}' $C/truth.tsv $C/candidate_files.tsv |
while IFS=$'\t' read pxd f; do
  i=$((i+1)); [ $((i % n)) -eq $k ] || continue
  echo "== $pxd $f $(date +%T)"
  $P get $pxd --files "$f" 2>&1 | tail -1
  $P convert $pxd --files "$f" --to mzML --threads 8 2>&1 | tail -1
done
echo PREFETCH_DONE
