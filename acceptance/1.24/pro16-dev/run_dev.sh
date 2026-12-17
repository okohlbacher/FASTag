#!/bin/bash
# Pro+16 blind spot (w1217-science): FASTag 1.23.2 survey (as Dave's ms_target run) and Sage closed searches on
# Dave's run and the six PXD045734 development runs (57-year-old donor). Development data only.
set -u
W=/scratch/kohlbach/w1217-science
B=/scratch/kohlbach/w1216-dave/science/bin/FASTag/FASTag
S=/ceph/ibmi/abi/oliver/opt/sage-0.14.7/sage-v0.14.7-x86_64-unknown-linux-gnu/sage
FA=/scratch/kohlbach/w1216-dave/science/fasta/human_up000005640_2026_04.fasta
MZ=/ceph/ibmi/abi/dont-backup/pride/PXD045734/mzML
RUNS="ah_4068_ZW_032115_UIF_IC_57yo ah_4068_ZW_032115_UIF_N_57yo ah_4068_ZW_032115_USF_IC_57yo ah_4068_ZW_032115_USF_N_57yo ah_4068_ZW_032115_WSF_IC_57yo ah_4068_ZW_032115_WSF_N_57yo"
cd $W/dev
for r in $RUNS; do
  o=$W/dev/$r; mkdir -p $o; s=$o/run
  $B -in $MZ/$r.mzML -out $s.tags.tsv -recon_fasta $FA -recon_out $s.recon.tsv -delta_out $s.delta.tsv \
    -delta_spectra_out $s.delta_spectra.tsv -delta_counts_out $s.delta_counts.tsv -extension 3 -threads 32 \
    -params_out $s.params.ini > $o/log.txt 2>&1
  echo "$r fastag exit $?" >> $W/dev/status.txt
done
export RAYON_NUM_THREADS=48
cd $W/sage
$S -o dev_closed --batch-size 1 dev_closed.json > dev_closed.log 2>&1; echo "dev_closed exit $?" >> $W/sage/status.txt
$S -o dev_wide --batch-size 1 dev_wide.json > dev_wide.log 2>&1; echo "dev_wide exit $?" >> $W/sage/status.txt
$S -o dave_wide --batch-size 1 dave_wide.json > dave_wide.log 2>&1; echo "dave_wide exit $?" >> $W/sage/status.txt
echo ALLDONE >> $W/sage/status.txt
