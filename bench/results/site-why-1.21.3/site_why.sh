#!/bin/bash
# site-why-1.21.3: FASTag 1.21.3 (release FASTag-1.21.3-linux-x64.tar.gz) and DirecTag 1.4.21142 at 128 threads
# on dax (2x AMD EPYC 9654, 384 logical CPUs, node-local NVMe). Protocol of site-why-1.14.0/bench.sh and
# site-why-1.15.0/bench.sh: load gate < 0.25 per core, input hashed (warms the page cache), one uncounted FASTag
# warm-up, 3 reps alternating F,D / D,F / F,D, /usr/bin/time -v. DirecTag is re-timed because the node differs
# from the 1.14.0/1.15.0 runs (ibminode05); its tag files are hashed.
#   W  output folder   FT  FASTag wrapper of the unpacked release   DT  directag   T  threads (128)
set -u
B=/scratch/kohlbach/bench-1.21.3
W=${W:-$B/site-why}; RAW=$W/raw.tsv; GATE=${GATE:-0.25}
FT=${FT:-$B/opt/FASTag/FASTag}
DT=${DT:-/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag}
DTCACHE=${DTCACHE:-$B/dtcache/directag_intensity_ranksum_bins.cache}
D47=${D47:-$B/in/4223_TIMS2_006_2_Slot2-6_1_2877_diatracer.mzML}
D28=${D28:-$B/in/PXD028735_Gamma_01.mzML}
D01=${D01:-$B/data/PXD000001/TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML}
T=${T:-128}
export OPENMS_TMPDIR=${OPENMS_TMPDIR:-/dev/shm/kohlbach-tmp} OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
mkdir -p $OPENMS_TMPDIR $W/runs $W/acc
N=$(nproc)
[ -s $RAW ] || echo -e "tool\tdataset\trep\tstart_utc\tload1_before\tload_per_core_before\tgate_wait_s\tload1_after\tload_per_core_after\texit\twall_s\tmaxrss_kb\tout_sha256\tout_lines\trundir" > $RAW

run() { # tool dataset input rep [extra fastag args]
  local tool=$1 ds=$2 in=$3 rep=$4; shift 4
  local w0=$(date +%s)
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg)
    awk -v l=$l -v n=$N -v g=$GATE 'BEGIN{exit !((l/n)<g)}' && break
    [ $(( $(date +%s) - w0 )) -gt 1800 ] && break
    sleep 10
  done
  local gw=$(( $(date +%s) - w0 ))
  local l0=$(cut -d' ' -f1 /proc/loadavg); local lpc=$(awk -v l=$l0 -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local r=$W/runs/${tool}_${ds}_r${rep}
  rm -rf $r; mkdir -p $r
  local st=$(date -u +%FT%TZ)
  if [ $tool = fastag ]; then
    ( cd $r && env LC_ALL=C /usr/bin/time -v -o time.txt "$FT" -in "$in" -out tags.tsv \
        -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
        -fragment_tolerance 0.02 -fragment_tolerance_unit Da -fixed_modifications "" -threads $T "$@" \
        > out.log 2> err.log )
  else
    cp $DTCACHE $r/
    ( cd $r && env LC_ALL=C /usr/bin/time -v -o time.txt "$DT" -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 \
        -FragmentMzTolerance 0.02 -PrecursorMzTolerance 1.5 -cpus $T "$in" > out.log 2> err.log )
  fi
  local rc=$(grep -m1 "Exit status" $r/time.txt | awk -F': ' '{print $NF}')
  local wall=$(awk -F': ' '/Elapsed \(wall clock\)/{n=split($NF,a,":"); s=0; for(i=1;i<=n;i++) s=s*60+a[i]; printf "%.2f", s}' $r/time.txt)
  local rss=$(awk -F': ' '/Maximum resident set size/{print $NF}' $r/time.txt)
  local l1=$(cut -d' ' -f1 /proc/loadavg); local lpc1=$(awk -v l=$l1 -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local of=$(ls $r/tags.tsv $r/*.tags 2>/dev/null | head -1) sha=- rows=-
  if [ -n "$of" ]; then
    sha=$(sha256sum $of | cut -d' ' -f1); rows=$(grep -c . $of)
    [ "$ds" = PXD000001 ] && cp $of $W/acc/pxd000001_fastag-1.21.3_matched.tsv
    rm -f $of
  fi
  rm -f $r/*.cache
  echo -e "$tool\t$ds\t$rep\t$st\t$l0\t$lpc\t$gw\t$l1\t$lpc1\t$rc\t$wall\t$rss\t$sha\t$rows\t$r" >> $RAW
}

echo "start $(date -u +%FT%TZ) load $(cut -d' ' -f1-3 /proc/loadavg) nproc $N" > $W/STATUS
lscpu > $W/lscpu.txt; uname -a > $W/uname.txt
sha256sum $FT.bin "$(dirname $FT)/FASTag" > $W/binary.sha256
"$FT" -help </dev/null 2>&1 | grep -m1 '^Version' > $W/fastag-version.txt || true
run fastag PXD000001 $D01 0                    # accuracy only (tag file kept), not timed for the page
for ds in PXD047793 PXD028735; do
  case $ds in PXD047793) in=$D47; X=();; PXD028735) in=$D28; X=(-acquisition_check warn);; esac
  sha256sum $in >> $W/inputs.sha256            # records the input and warms the page cache
  run fastag $ds $in 0 "${X[@]}"               # warm-up, not counted
  for rep in 1 2 3; do
    if [ $((rep % 2)) = 1 ]; then run fastag $ds $in $rep "${X[@]}"; run directag $ds $in $rep
    else run directag $ds $in $rep; run fastag $ds $in $rep "${X[@]}"; fi
    echo "$ds rep $rep done $(date -u +%FT%TZ)" >> $W/STATUS
  done
done
sha256sum $D01 >> $W/inputs.sha256
echo "DONE $(date -u +%FT%TZ)" >> $W/STATUS
touch $W/DONE
