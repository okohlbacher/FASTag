#!/bin/bash
# alkdbfree3 prefetch 2 (procedural, added 2026-12-04 ~23:10 while stage.py was stopped; it only does earlier, in
# parallel, what stage.py would do): lane k of n over the projects of the classes given that stage.py has not yet
# staged (held-out first, then spares, in truth order): for candidate files 1..3 in order, pxd get + pxd convert +
# qualify.py; stop at the first that qualifies. Writes prefetch2/lane<k>.tsv (pxd, file, qualify result).
# PXD_ROOT is set by the caller. usage: prefetch2.sh <k> <n> <classes, e.g. CAM,PROP,NEM,MMTS>
k=$1; n=$2; CLS=$3
W=/scratch/kohlbach/alkdbfree3/heldout
P=/ceph/ibmi/abi/opt/pxd-mirror/bin/pxd
cd $W || exit 1
mkdir -p prefetch2
out=prefetch2/lane$k.tsv
staged=$(cat stage/*/manifest.tsv 2>/dev/null | cut -f1 | sort -u | tr '\n' ' ')
i=0
awk -F'\t' -v cls="$CLS" 'BEGIN{split(cls,a,","); for(x in a) want[a[x]]=1}
  NR>1 && ($2 in want) && $5=="heldout" {print $1} ' inputs/truth.tsv > prefetch2/list_$k.txt
awk -F'\t' -v cls="$CLS" 'BEGIN{split(cls,a,","); for(x in a) want[a[x]]=1}
  NR>1 && ($2 in want) && $5=="eligible_not_used" {print $1} ' inputs/truth.tsv >> prefetch2/list_$k.txt
while read pxd; do
  i=$((i+1)); [ $((i % n)) -eq $k ] || continue
  case " $staged " in *" $pxd "*) continue;; esac
  awk -F'\t' -v p=$pxd '$1==p && $4!="-" {print $4}' inputs/candidate_files.tsv | while read f; do
    m=$($P path $pxd "$f" --kind mzML < /dev/null 2>/dev/null)
    if [ -z "$m" ]; then
      $P get $pxd --files "$f" < /dev/null > /dev/null 2>&1
      $P convert $pxd --files "$f" --to mzML --threads 8 < /dev/null > /dev/null 2>&1
      m=$($P path $pxd "$f" --kind mzML < /dev/null 2>/dev/null)
    fi
    if [ -z "$m" ]; then printf '%s\t%s\tno_mzml\n' $pxd "$f" >> $out; continue; fi
    q=$(python3 -I scripts/qualify.py "$m" < /dev/null)
    printf '%s\t%s\t%s\n' $pxd "$f" "$q" >> $out
    case "$q" in qualifies*) break;; esac
  done
done < prefetch2/list_$k.txt
echo PREFETCH2_DONE >> $out
