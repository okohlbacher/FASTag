#!/bin/bash
# silac-next: after the fetcher (PID $1) ends: one retry pass, every variant on every tier, the identity check, the scores.
#   nohup ./chain.sh FETCH_PID > logs/chain.log 2>&1 < /dev/null &        marker: ev/CHAIN_DONE
set -u
W=/scratch/kohlbach/w1216-silac-next; cd $W
tail --pid="$1" -f /dev/null
echo "$(date '+%F %T') fetch ended; retry pass"
./fetch_dev.sh tiers.tsv $W/pxdroot $W/lists-retry
for v in v5 v6 v6a v6b v6r off main; do ./eval_all.sh $v 8 A B C D; done
echo "$(date '+%F %T') identity: main vs off (tags.tsv, label.tsv, exit)"
n=0; d=0
for o in ev/main/*/*/; do r=${o#ev/main/}; n=$((n+1))
  for f in tags.tsv label.tsv exit; do cmp -s "$o/$f" "ev/off/$r/$f" || { d=$((d+1)); echo "DIFF $r $f"; }; done; done > logs/identity.txt
echo "runs $n diffs $d" >> logs/identity.txt
n=0; d=0
for o in ev/main/*/*/; do r=${o#ev/main/}; [ -f "ev/v6/$r/tags.tsv" ] || continue; n=$((n+1)); cmp -s "$o/tags.tsv" "ev/v6/$r/tags.tsv" || d=$((d+1)); done
echo "tags.tsv main vs v6 (FASTAG_LABEL_FORMAT=5): runs $n diffs $d" >> logs/identity.txt
SILAC_MAN=$W/manifests python3 -I tools/eval_v6.py ev truth eval v5 v6 v6a v6b v6r > logs/score.log 2>&1
echo "$(date '+%F %T') done"
touch ev/CHAIN_DONE
