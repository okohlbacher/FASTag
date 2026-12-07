#!/bin/bash
# Control for site-why-1.21.3 on dax: is the PXD028735 change (7.70 s on ibminode05 with 1.15.0, 10.76 s on dax
# with 1.21.3) the node or the version? Same protocol as site_why.sh (gate, hash-warm, warm-up, 3 reps), FASTag only:
#   v1150        FASTag 1.15.0 release (FASTag-1.15.0-linux-x64.tar.gz) at the matched settings
#   v1213_noprobe FASTag 1.21.3 at the matched settings with the 1.15.5 run probes switched off
#                (-tolerance_by_analyzer off -complement_window 0.02Da), i.e. 1.15.0's behaviour
set -u
B=/scratch/kohlbach/bench-1.21.3
W=$B/control; RAW=$W/raw.tsv; GATE=0.25; T=128
D47=$B/in/4223_TIMS2_006_2_Slot2-6_1_2877_diatracer.mzML
D28=$B/in/PXD028735_Gamma_01.mzML
export OPENMS_TMPDIR=/dev/shm/kohlbach-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
mkdir -p $OPENMS_TMPDIR $W/runs $B/opt115
if [ ! -x $B/opt115/FASTag/FASTag ]; then
  ( cd $B/dl && curl -fsSL -o FASTag-1.15.0-linux-x64.tar.gz \
      https://github.com/okohlbacher/FASTag/releases/download/v1.15.0/FASTag-1.15.0-linux-x64.tar.gz &&
    echo "804d516813043bd4ad263e933d6fffdcecea55855043257fc01f387a9393872c  FASTag-1.15.0-linux-x64.tar.gz" | sha256sum -c - &&
    tar -xzf FASTag-1.15.0-linux-x64.tar.gz -C $B/opt115 ) > $W/v1150-download.log 2>&1 || { echo "download failed"; exit 2; }
fi
N=$(nproc)
[ -s $RAW ] || echo -e "variant\tdataset\trep\tstart_utc\tload_per_core_before\texit\twall_s\tmaxrss_kb\ttags_sha256\ttags_lines" > $RAW
run() { # variant ft dataset input rep [extra args]
  local v=$1 ft=$2 ds=$3 in=$4 rep=$5; shift 5
  local w0=$(date +%s)
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg)
    awk -v l=$l -v n=$N -v g=$GATE 'BEGIN{exit !((l/n)<g)}' && break
    [ $(( $(date +%s) - w0 )) -gt 1800 ] && break
    sleep 10
  done
  local lpc=$(awk -v l=$(cut -d' ' -f1 /proc/loadavg) -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local r=$W/runs/${v}_${ds}_r${rep}; rm -rf $r; mkdir -p $r
  local st=$(date -u +%FT%TZ)
  ( cd $r && env LC_ALL=C /usr/bin/time -v -o time.txt "$ft" -in "$in" -out tags.tsv \
      -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
      -fragment_tolerance 0.02 -fragment_tolerance_unit Da -fixed_modifications "" -threads $T "$@" \
      > out.log 2> err.log )
  local rc=$(grep -m1 "Exit status" $r/time.txt | awk -F': ' '{print $NF}')
  local wall=$(awk -F': ' '/Elapsed \(wall clock\)/{n=split($NF,a,":"); s=0; for(i=1;i<=n;i++) s=s*60+a[i]; printf "%.2f", s}' $r/time.txt)
  local rss=$(awk -F': ' '/Maximum resident set size/{print $NF}' $r/time.txt)
  local sha=- rows=-
  [ -f $r/tags.tsv ] && { sha=$(sha256sum $r/tags.tsv | cut -d' ' -f1); rows=$(grep -c . $r/tags.tsv); rm -f $r/tags.tsv; }
  echo -e "$v\t$ds\t$rep\t$st\t$lpc\t$rc\t$wall\t$rss\t$sha\t$rows" >> $RAW
}
echo "start $(date -u +%FT%TZ)" > $W/STATUS
sha256sum $B/opt115/FASTag/FASTag.bin > $W/v1150-binary.sha256
for ds in PXD028735 PXD047793; do
  case $ds in PXD047793) in=$D47; X=();; PXD028735) in=$D28; X=(-acquisition_check warn);; esac
  sha256sum $in >> $W/inputs.sha256
  for v in v1150 v1213_noprobe; do
    case $v in
      v1150) ft=$B/opt115/FASTag/FASTag; Y=();;
      v1213_noprobe) ft=$B/opt/FASTag/FASTag; Y=(-tolerance_by_analyzer off -complement_window 0.02Da);;
    esac
    for rep in 0 1 2 3; do run $v $ft $ds $in $rep "${X[@]}" "${Y[@]}"; done
  done
done
echo "DONE $(date -u +%FT%TZ)" >> $W/STATUS
