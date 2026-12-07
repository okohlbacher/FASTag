#!/bin/bash
# Stage inputs for site-why-1.21.3 / accuracy-1.21.3 on dax: copy the cached derived inputs from
# ibminode05:/scratch (low I/O priority, bandwidth-limited; that node is used by another session),
# download the v1.21.3 linux-x64 release and verify it against the GitHub digest.
set -eu
B=/scratch/kohlbach/bench-1.21.3
S=ibminode05
RS=(rsync -a --partial --bwlimit=200000 --rsync-path="ionice -c3 nice -n19 rsync")
mkdir -p $B/in $B/data/PXD000001 $B/data/PXD054073 $B/data/PXD076528 $B/opt $B/dl $B/sage $B/dtcache
echo "stage start $(date -u +%FT%TZ)"
"${RS[@]}" $S:/scratch/kohlbach/rt047793/directag_cache/directag_intensity_ranksum_bins.cache $B/dtcache/
"${RS[@]}" $S:/scratch/kohlbach/jpr-acc/data/PXD000001/ $B/data/PXD000001/
"${RS[@]}" --exclude '*.d' --exclude '*.mgf' $S:/scratch/kohlbach/jpr-acc/data/PXD054073/ $B/data/PXD054073/
"${RS[@]}" $S:/scratch/kohlbach/jpr-acc/data/PXD076528/ $B/data/PXD076528/
for ds in PXD000001_Erwinia_TMT6 PXD054073_HeLa_ddaPASEF_R02 PXD076528_Astral_7673; do
  mkdir -p $B/sage/$ds
  "${RS[@]}" $S:/scratch/kohlbach/jpr-acc-v190/work/runs/$ds/sage/default $B/sage/$ds/
done
echo "small inputs done $(date -u +%FT%TZ)"
cd $B/dl
curl -fsSL -o FASTag-1.21.3-linux-x64.tar.gz https://github.com/okohlbacher/FASTag/releases/download/v1.21.3/FASTag-1.21.3-linux-x64.tar.gz
echo "2251a1fd73b4d3f8fd1e6584ba1b6b8a58d211ed552f54602f5eca003c070a65  FASTag-1.21.3-linux-x64.tar.gz" | sha256sum -c - | tee $B/release.sha256.check
tar -xzf FASTag-1.21.3-linux-x64.tar.gz -C $B/opt
echo "release done $(date -u +%FT%TZ)"
"${RS[@]}" $S:/scratch/kohlbach/rt047793/in/4223_TIMS2_006_2_Slot2-6_1_2877_diatracer.mzML $B/in/
"${RS[@]}" $S:/scratch/kohlbach/fastag-carryover-1.12/timing/in/PXD028735_Gamma_01.mzML $B/in/
echo "big inputs done $(date -u +%FT%TZ)"
cd $B && sha256sum in/*.mzML data/PXD000001/*.mzML data/PXD000001/F063721.dat data/PXD054073/*.mzML data/PXD076528/*.mzML sage/*/default/results.sage.tsv > $B/inputs.sha256
echo "stage DONE $(date -u +%FT%TZ)"
