#!/bin/bash
# silac-next: run one variant on every fetched dev run of the given tiers (a finished run is skipped; rerun as data arrive).
#   eval_all.sh VARIANT PARALLEL TIER...      e.g. eval_all.sh v6 8 A B
# v5 = the frozen v5 binary (-label_format 4); v6 = format 5; v6a = (a) only; v6b = (b) only; v6r = v6 with decoy ratio 3;
# off = the v6 build without the env var; main = origin/main df4d7b47 (identity check).
set -u
W=/scratch/kohlbach/w1216-silac-next; R=$W/pxdroot
V=$1; PAR=$2; shift 2
case $V in
  v5)   BIN=/scratch/kohlbach/fastag/silac-v5-0a33b1af/FASTag/FASTag; ENV="";;
  v6)   BIN=$W/build/FASTag; ENV="FASTAG_LABEL_FORMAT=5";;
  v6a)  BIN=$W/build/FASTag; ENV="FASTAG_LABEL_FORMAT=5 FASTAG_SILAC3_SET=shift_tol=0";;
  v6b)  BIN=$W/build/FASTag; ENV="FASTAG_LABEL_FORMAT=5 FASTAG_SILAC3_SET=y1_hires_only=0,y1_both_confirms=0";;
  v6r)  BIN=$W/build/FASTag; ENV="FASTAG_LABEL_FORMAT=5 FASTAG_SILAC3_SET=decoy_ratio=3";;
  off)  BIN=$W/build/FASTag; ENV="";;
  main) BIN=$W/build-main/FASTag; ENV="";;
  *) echo "unknown variant $V"; exit 2;;
esac
OUT=$W/ev/$V; mkdir -p "$OUT" "$W/lists"
J=$W/lists/jobs-$V.txt
awk -F'\t' -v t="$*" 'BEGIN { n = split(t, a, " "); for (i = 1; i <= n; ++i) T[a[i]] = 1 } ($1 in T) { print $3 "\t" $6 }' \
  "$W/tiers.tsv" | while IFS=$'\t' read -r p f; do [ -f "$R/$p/raw/$f" ] && printf '%s %s\n' "$p" "$f"; done > "$J"
echo "$(date '+%F %T') $V: $(wc -l < "$J") runs" >> "$W/logs/eval.log"
export BIN OUT ENV W
xargs -P "$PAR" -L 1 bash -c '$W/run_v6.sh "$BIN" "$0" "$1" "$OUT" $ENV' < "$J"
echo "$(date '+%F %T') $V: done" >> "$W/logs/eval.log"
