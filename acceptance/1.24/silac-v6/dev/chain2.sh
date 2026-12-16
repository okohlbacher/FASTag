#!/bin/bash
# silac-next review fixes (2026-12-16): the development evaluation again, on build2 (feat/silac-v6 after the review
# fixes) into ev2: off, f4 (format 4's rules in this build), v6, v6a, v6b, v6r; v5 (frozen binary) and main (df4d7b47)
# reused from ev, their binaries unchanged. Then identity against main and the scores (truth2: truth_v6.py after the fix).
#   nohup ./chain2.sh > logs/chain2.log 2>&1 < /dev/null &        marker: ev2/CHAIN_DONE
set -u
W=/scratch/kohlbach/w1216-silac-next; cd $W
export EV=ev2 BUILD=build2
echo "$(date '+%F %T') start; $($W/build2/FASTag --version 2>&1 | head -1)"
for v in off f4 v6 v6a v6b v6r; do ./eval_all.sh $v 8 A B C D; done
ln -sfn ../ev/v5 ev2/v5; ln -sfn ../ev/main ev2/main
echo "$(date '+%F %T') identity"
./identity_v6.sh ev/main ev2/off > logs/identity2-off.txt
./identity_v6.sh ev/main ev2/v6 label_prefix > logs/identity2-v6.txt
echo "$(date '+%F %T') scores"
SILAC_MAN=$W/manifests python3 -I tools2/eval_v6.py ev2 truth2 eval2 v5 f4 v6 v6a v6b v6r > logs/score2.log 2>&1
echo "$(date '+%F %T') done"
touch ev2/CHAIN_DONE
