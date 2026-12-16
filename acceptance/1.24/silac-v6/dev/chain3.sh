#!/bin/bash
# silac-next review round 2 (2026-12-16): build3 (feat/silac-v6 after round 2) on a sample, into ev3.
#   v6: FASTAG_LABEL_FORMAT=5 on PXD084776 A1_GD3 (timsTOF) and PXD066753 Seq76083 (Orbitrap), compared with build2's
#       label.tsv (ev2/v6): only the format-5 Arg6 shift-median rows may differ (text and n), calls and tags not.
#   off: without the variable on six runs, against main (ev/main) with identity_v6.sh (exit, tags, label, stdout, stderr).
#   nohup ./chain3.sh > logs/chain3.log 2>&1 < /dev/null &        marker: ev3/CHAIN_DONE
set -u
W=/scratch/kohlbach/w1216-silac-next; cd $W
B=$W/build3/FASTag
export DEDUP_REF=$W/ev/main
echo "$(date '+%F %T') start; $($B --version 2>&1 | head -1)"
for t in silac3_test silac2_test; do
  OPENMS_DATA_PATH=/ceph/ibmi/abi/oliver/opt/openms-develop-efc03828-vendor/share/OpenMS $W/build3/$t; echo "$t exit $?"
done
V6="PXD084776 timsTOF_HT_LFQ_CF006_A1_GD3_1_7206.d.zip
PXD066753 Seq76083_QE2.raw"
OFF="$V6
PXD066402 PR832_Neve_20250415_T11_20250417180804.raw
PXD068487 20210624_BI2217_Mix1_1.raw
PXD084070 20250610_bkc_25-1040_Cavalli_Ansari_Blank-2.raw
PXD077889 CAR4751A100MA3DigestofJC-ATPBetA9-BLCh-1-210910-SJD.raw"
echo "$V6" | while read -r p f; do ./run_v6.sh "$B" "$p" "$f" $W/ev3/v6 FASTAG_LABEL_FORMAT=5; done
echo "$OFF" | while read -r p f; do ./run_v6.sh "$B" "$p" "$f" $W/ev3/off; done
# the reference: main's outputs of the same six runs (links to ev/main)
echo "$OFF" | while read -r p f; do mkdir -p ev3/mainref/$p; ln -sfn $W/ev/main/$p/$f ev3/mainref/$p/$f; done
./identity_v6.sh ev3/mainref ev3/off > logs/identity3-off.txt
echo "$V6" | while read -r p f; do
  echo "== $p $f: exit $(cat ev2/v6/$p/$f/exit) / $(cat ev3/v6/$p/$f/exit); tags.tsv $(cmp -s ev2/v6/$p/$f/tags.tsv ev3/v6/$p/$f/tags.tsv && echo same || echo DIFF)"
  diff ev2/v6/$p/$f/label.tsv ev3/v6/$p/$f/label.tsv
done > logs/label3-v6.txt
echo "$(date '+%F %T') done"
touch ev3/CHAIN_DONE
