#!/bin/bash
# site_why.sh (dax): the website's head-to-head example run (README "One large run, measured earlier") for one FASTag
# build, with the protocol of bench/results/site-why-1.21.3/site_why.sh (frozen since site-why-1.14.0) on the same
# inputs and node:
#   - 128 threads, DirecTag's settings (tag length 3, 50 tags, 100 peaks, no gaps, no deisotoping, 0.02 Da), LC_ALL=C;
#   - per run: the timing lock, then fewer than QUIET busy CPUs and the 1-min load per core below 0.25 (the frozen gate);
#   - each input hashed first (checked against site-why-1.21.3, and it warms the page cache);
#   - one uncounted FASTag warm-up per input, then 3 reps: FASTag only (DIRECTAG=0, as site-why-1.15.0, which kept
#     DirecTag's times of the same node), or alternating F,D / D,F / F,D (DIRECTAG=1, as 1.14.0 and 1.21.3);
#   - /usr/bin/time -v (wall time, ru_maxrss kB; MB = kB/1024); tag files hashed, checked against the digests of
#     1.14.0 to 1.21.3, then deleted; PXD000001 once at the matched settings (rep 0, accuracy only), tag file kept.
# Added to the frozen protocol: the lock, the busy-CPU check, the foreign load per run (recorded, not redone).
# Usage (inputs read-only from /scratch/kohlbach/bench-1.21.3):
#   LABEL=1.23.0-rc-<sha8> FASTAG_TAR=/scratch/.../FASTag-linux-x64-portable.tar.gz bash site_why.sh
#   LABEL=1.23.0 FASTAG_TAR=.../FASTag-1.23.0-linux-x64.tar.gz FASTAG_SHA256=<GitHub digest> bash site_why.sh
#   DIRECTAG=1 re-times DirecTag too (about 50 min more, the lock held about 10 min per DirecTag run); T (128), REPS (3).
# Out: $ROOT/site-why/$LABEL/{STATUS,raw.tsv,SUMMARY.md,inputs.sha256,binary.sha256,fastag-version.txt,env.txt,runs/,acc/}
H=$(cd "$(dirname "$0")" && pwd)
. "$H/../common/lib.sh"
fastag_from_env
sanitize_env
B=/scratch/kohlbach/bench-1.21.3
D47=${D47:-$B/in/4223_TIMS2_006_2_Slot2-6_1_2877_diatracer.mzML}
D28=${D28:-$B/in/PXD028735_Gamma_01.mzML}
D01=${D01:-$B/data/PXD000001/TMT_Erwinia_1uLSike_Top10HCD_isol2_45stepped_60min_01-20141210.mzML}
DT=${DT:-/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag}
DTCACHE=${DTCACHE:-$B/dtcache/directag_intensity_ranksum_bins.cache}
T=${T:-128}; REPS=${REPS:-3}; DIRECTAG=${DIRECTAG:-0}; GATE_LOAD=${GATE_LOAD:-0.25}
W=$ROOT/site-why/$LABEL; RAW=$W/raw.tsv; fresh_dir $W
export OPENMS_TMPDIR=${OPENMS_TMPDIR:-/dev/shm/kohlbach-tmp}
mkdir -p "$OPENMS_TMPDIR" $W/runs $W/acc
declare -A ESHA=([PXD047793]=8f199c90f09f327ed981fa354c16b4988999dcbd60d6a1915975db1088513e77
                 [PXD028735]=72045ead6b47f654ccba0105f935e33773f262ede711bd0b19c4935ddd7f8ee1
                 [PXD000001]=038dd84702b01463b1aadfae09cecc4176f319376ff85e9dba883cdc3208fa67)
declare -A TSHA=([PXD047793]=2440d7db917f53143010d72920014ca3d928d642a6ccd8c5f9b974793fa2c3bc
                 [PXD028735]=1a8913d086080321b7fdb294e90873c8f48c2a24e1673e79447784d3219c4e47
                 [PXD000001]=fcdd18222ca6e42ea8ea38a259f476fe02976fe6872e5ee9b6fefed9521bfc32)
DTCACHE_SHA=b0f257711f15ca3c73564f38e690258b14a2c355597ed610a36cc60672e2d7da
[ -s $RAW ] || echo -e "tool\tlabel\tdataset\trep\tstart\tload1_before\tload_per_core_before\tgate_wait_s\tpre_busy\tpre_waits\tload1_after\tload_per_core_after\tstatus\t$TIMING_COLS\tout_sha256\tout_lines\ttags_check\trundir" > $RAW

run() { # tool dataset input rep [extra FASTag args]
  local tool=$1 ds=$2 in=$3 rep=$4; shift 4
  local r=$W/runs/${tool}_${ds}_r${rep}
  rm -rf $r; mkdir -p $r
  lock_quiet
  local l0 lpc0 st; l0=$(cut -d' ' -f1 /proc/loadavg); lpc0=$(awk -v l=$l0 -v n=$NCPU 'BEGIN{printf "%.4f", l/n}')
  st=$(date '+%FT%T%z')
  if [ $tool = fastag ]; then
    timed $r env LC_ALL=C "$FT" -in "$in" -out tags.tsv \
      -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
      -fragment_tolerance 0.02 -fragment_tolerance_unit Da -fixed_modifications "" -threads $T "$@"
  else
    cp $DTCACHE $r/
    timed $r env LC_ALL=C "$DT" -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 \
      -FragmentMzTolerance 0.02 -PrecursorMzTolerance 1.5 -cpus $T "$in"
  fi
  local l1 lpc1; l1=$(cut -d' ' -f1 /proc/loadavg); lpc1=$(awk -v l=$l1 -v n=$NCPU 'BEGIN{printf "%.4f", l/n}')
  local of sha=- rows=- chk=- status; status=$(run_status)
  of=$(ls $r/tags.tsv $r/*.tags 2>/dev/null | head -1)
  if [ -n "$of" ]; then
    sha=$(sha256sum "$of" | cut -d' ' -f1); rows=$(grep -c . "$of")
    [ $tool = fastag ] && { [ "$sha" = "${TSHA[$ds]}" ] && chk=same_as_1.21.3 || chk=DIFFERS; }
    [ "$ds" = PXD000001 ] && cp "$of" $W/acc/pxd000001_fastag-${LABEL}_matched.tsv
    rm -f "$of"
  fi
  rm -f $r/*.cache
  unlock
  echo -e "$tool\t$LABEL\t$ds\t$rep\t$st\t$l0\t$lpc0\t$LOCK_WAIT_S\t$PRE_BUSY\t$PRE_WAITS\t$l1\t$lpc1\t$status\t$(timing_fields)\t$sha\t$rows\t$chk\t$r" >> $RAW
  echo "$(now) $tool $ds rep $rep: wall $R_WALL s, maxrss $R_RSS kB, rc $R_RC, tags $chk, pre_busy $PRE_BUSY, foreign $R_FOREIGN ($status)" >> $W/STATUS
}

{
  echo "start $(now) label $LABEL FT $FT T=$T REPS=$REPS DIRECTAG=$DIRECTAG QUIET=$QUIET GATE_LOAD=$GATE_LOAD lock $LOCK"
} >> $W/STATUS
env_header > $W/env.txt
lscpu > $W/lscpu.txt; uname -a > $W/uname.txt
cp $ROOT/opt/$LABEL.provenance $W/
sha256sum "$(dirname "$FT")/FASTag.bin" "$FT" > $W/binary.sha256
"$FT" -help < /dev/null 2>&1 | grep -m1 '^Version' > $W/fastag-version.txt || true
if [ "$DIRECTAG" = 1 ]; then
  sha256sum "$(readlink -f "$DT")" >> $W/binary.sha256
  [ "$(sha256sum < $DTCACHE | cut -d' ' -f1)" = $DTCACHE_SHA ] || { echo "DirecTag rank-sum cache differs from site-why-1.21.3: stop" >> $W/STATUS; exit 4; }
fi
hash_input PXD000001 $D01 ${ESHA[PXD000001]} $W/inputs.sha256
run fastag PXD000001 $D01 0                    # accuracy only (tag file kept), not timed for the page
for ds in PXD047793 PXD028735; do
  case $ds in PXD047793) in=$D47; X=();; PXD028735) in=$D28; X=(-acquisition_check warn);; esac
  hash_input $ds $in ${ESHA[$ds]} $W/inputs.sha256
  run fastag $ds $in 0 "${X[@]}"               # warm-up, not counted
  for rep in $(seq 1 $REPS); do
    if [ "$DIRECTAG" = 1 ]; then
      if [ $((rep % 2)) = 1 ]; then run fastag $ds $in $rep "${X[@]}"; run directag $ds $in $rep
      else run directag $ds $in $rep; run fastag $ds $in $rep "${X[@]}"; fi
    else
      run fastag $ds $in $rep "${X[@]}"
    fi
    echo "$ds rep $rep done $(now)" >> $W/STATUS
  done
done
python3 -I $H/summary.py $W > $W/SUMMARY.md 2>> $W/STATUS || echo "summary.py failed" >> $W/STATUS
echo "DONE $(now)" >> $W/STATUS
touch $W/DONE
