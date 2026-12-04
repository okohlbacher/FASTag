#!/bin/bash
# D1 retry: the data sets whose first pass ended with missing files (same get/stage commands as fetch_v5_d1.sh)
DEST=data; ROOT=/scratch/kohlbach/silac-heldout-v5/pxdroot; P=/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd
for pxd in "$@"; do (
  L="$DEST/.lists/$pxd.txt"
  for m in https ftp https; do "$P" --root "$ROOT" get "$pxd" --file-list "$L" --method $m >> "$DEST/.lists/$pxd.get.retry" 2>&1 && break; done
  "$P" --root "$ROOT" stage "$pxd" --file-list "$L" --to "$DEST/$pxd" > "$DEST/.lists/$pxd.stage" 2>&1
  echo "$pxd retry get/stage exit $?" ) &
done; wait
