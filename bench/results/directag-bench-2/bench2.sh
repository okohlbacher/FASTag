#!/bin/bash
# directag-bench-2 measurement harness (PREREG.md sections 5-6). Runs on dax from $B, after stage2.sh.
#   usage: bench2.sh runs.tsv          (env: FT = FASTag wrapper, FT_LABEL = e.g. fastag-1.21.6; ARMS = "A B1 B2")
# Protocol of site_why.sh (site-why-1.14.0 to 1.21.3) extended to a thread sweep and CPU time:
# load gate < 0.25 per core before every run, input hashed once (warms the page cache), one uncounted FASTag warm-up
# per input file, 3 reps alternating F,D / D,F / F,D, /usr/bin/time -v, per-run wall cap, outputs hashed then deleted.
set -u
RUNS=$(readlink -f "$1")
B=${B:-/scratch/kohlbach/directag-bench-2}
W=${W:-$B/out}; RAW=$W/raw.tsv; GATE=${GATE:-0.25}; GATE_MAX_WAIT=${GATE_MAX_WAIT:-1800}
FT=${FT:?FT must name the FASTag wrapper}; FT_LABEL=${FT_LABEL:?}
DT=${DT:-$B/opt/directag-1.4.21142}                 # bumbershoot 3_0_21142 binary, sha256 1bdc5c63...
DT2=${DT2:-$B/opt/directag-5211b18}                 # native build of ProteoWizard 5211b18, sha256 48f78f05...
DTCACHE=${DTCACHE:-$B/opt/dtcache-21142/directag_intensity_ranksum_bins.cache}
DT2CACHE=${DT2CACHE:-$B/opt/dtcache-5211b18/directag_intensity_ranksum_bins.cache}
CAP=${CAP:-10800}            # per-run wall cap, s (3 h)
LONG=${LONG:-2700}           # a DirecTag cell at <= 32 threads whose rep 1 exceeds this keeps n = 1
THREADS=${THREADS:-"128 32 8 1"}
ARMS=${ARMS:-"A B1 B2"}
ONLY=${ONLY:-}               # optional: run only these ids (space separated)
export OPENMS_TMPDIR=${OPENMS_TMPDIR:-/dev/shm/kohlbach-tmp} OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
mkdir -p $OPENMS_TMPDIR $W/runs
N=$(nproc)
[ -s $RAW ] || echo -e "arm\ttool\tbuild\tid\tinput\tthreads\trep\tstart_utc\tload1_before\tload_per_core_before\tgate_wait_s\tload1_after\tload_per_core_after\texit\tcapped\twall_s\tuser_s\tsys_s\tmaxrss_kb\tspectra_read\tout_sha256\tout_lines\trundir" > $RAW

gate() {
  local w0=$(date +%s) l
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg)
    awk -v l=$l -v n=$N -v g=$GATE 'BEGIN{exit !((l/n)<g)}' && break
    [ $(( $(date +%s) - w0 )) -gt $GATE_MAX_WAIT ] && break
    sleep 10
  done
  echo $(( $(date +%s) - w0 ))
}

run() { # arm tool id input threads rep tol  ->  appends one row; prints "exit wall spectra"
  local arm=$1 tool=$2 id=$3 in=$4 t=$5 rep=$6 tol=$7
  local gw=$(gate)
  local l0=$(cut -d' ' -f1 /proc/loadavg); local lpc=$(awk -v l=$l0 -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local r=$W/runs/${arm}_${tool}_${id}_$(basename $in | sed 's/.*\.//')_t${t}_r${rep}
  rm -rf $r; mkdir -p $r
  local st=$(date -u +%FT%TZ) build
  case $tool in
    fastag)
      build=$FT_LABEL
      ( cd $r && env LC_ALL=C /usr/bin/time -v -o time.txt timeout -s KILL $CAP "$FT" -in "$in" -out tags.tsv \
          -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
          -fragment_tolerance $tol -fragment_tolerance_unit Da -fixed_modifications "" -threads $t \
          > out.log 2> err.log ) ;;
    directag|directag2)
      local bin=$DT cache=$DTCACHE; build=directag-1.4.21142
      [ $tool = directag2 ] && { bin=$DT2; cache=$DT2CACHE; build=directag-5211b18; }
      cp $cache $r/
      ( cd $r && env LC_ALL=C /usr/bin/time -v -o time.txt timeout -s KILL $CAP "$bin" -TagLength 3 -MaxTagCount 50 \
          -MaxPeakCount 100 -FragmentMzTolerance $tol -PrecursorMzTolerance 1.5 -cpus $t "$in" > out.log 2> err.log ) ;;
  esac
  local rc=$(grep -m1 "Exit status" $r/time.txt | awk -F': ' '{print $NF}')
  [ -z "$rc" ] && rc=$(grep -m1 -o 'Command terminated by signal [0-9]*' $r/time.txt | awk '{print "sig" $NF}')
  local wall=$(awk -F': ' '/Elapsed \(wall clock\)/{n=split($NF,a,":"); s=0; for(i=1;i<=n;i++) s=s*60+a[i]; printf "%.2f", s}' $r/time.txt)
  local us=$(awk -F': ' '/User time \(seconds\)/{print $NF}' $r/time.txt)
  local ss=$(awk -F': ' '/System time \(seconds\)/{print $NF}' $r/time.txt)
  local rss=$(awk -F': ' '/Maximum resident set size/{print $NF}' $r/time.txt)
  local capped=0; awk -v w=${wall:-0} -v c=$CAP 'BEGIN{exit !(w>=c-1)}' && capped=1
  local l1=$(cut -d' ' -f1 /proc/loadavg); local lpc1=$(awk -v l=$l1 -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local sp=-
  if [ $tool = fastag ]; then sp=$(grep -h -o -E '[0-9]+ MS2 spectra, [0-9]+ tags' $r/out.log $r/err.log | head -1 | awk '{print $1}')
  else sp=$(grep -h -o -E 'Read [0-9]+ spectra with' $r/out.log $r/err.log | head -1 | awk '{print $2}'); fi
  local of=$(ls $r/tags.tsv $r/*.tags 2>/dev/null | head -1) sha=- rows=-
  if [ -n "$of" ]; then sha=$(sha256sum $of | cut -d' ' -f1); rows=$(grep -c . $of); rm -f $of; fi
  rm -f $r/*.cache
  echo -e "$arm\t$tool\t$build\t$id\t$(basename $in)\t$t\t$rep\t$st\t$l0\t$lpc\t$gw\t$l1\t$lpc1\t${rc:-NA}\t$capped\t${wall:-NA}\t${us:-NA}\t${ss:-NA}\t${rss:-NA}\t${sp:-NA}\t$sha\t$rows\t$r" >> $RAW
  echo "${rc:-NA} ${wall:-0} ${sp:-0}"
}

readable() { # exit spectra mgf_blocks -> 0 when DirecTag read the file (exit 0, >= 90 % of the MGF blocks)
  [ "$1" = 0 ] && awk -v s=${2:-0} -v n=$3 'BEGIN{exit !(n>0 && s>=0.9*n)}'
}

echo "start $(date -u +%FT%TZ) load $(cut -d' ' -f1-3 /proc/loadavg) nproc $N ft $FT_LABEL arms $ARMS" >> $W/STATUS
lscpu > $W/lscpu.txt; uname -a > $W/uname.txt; free -g > $W/free.txt
sha256sum "$FT" "$(dirname $FT)/FASTag.bin" $DT $DT2 $DTCACHE $DT2CACHE > $W/binary.sha256 2>&1
"$FT" -help </dev/null 2>&1 | grep -m1 '^Version' > $W/fastag-version.txt || true
# each DirecTag build's rank-sum cache: the 21142 one is the file of site-why-1.21.3 (sha256 b0f25771...); the
# 5211b18 one is written by one uncounted run of that build on I1 (PREREG 6.2)
for c in $DTCACHE:$DT $DT2CACHE:$DT2; do
  f=${c%%:*}; b=${c#*:}
  [ -s $f ] || ( mkdir -p $(dirname $f) && cd $(dirname $f) && LC_ALL=C "$b" -TagLength 3 -MaxTagCount 50 \
      -MaxPeakCount 100 -FragmentMzTolerance 0.5 -PrecursorMzTolerance 1.5 -cpus 128 $B/in/I1.mgf > cache.log 2>&1; \
      rm -f *.tags )
done
sha256sum $DTCACHE $DT2CACHE >> $W/binary.sha256

tail -n +2 "$RUNS" | while IFS=$'\t' read -r id class tier acc dep route src mz tol inst note; do
  [ -n "$ONLY" ] && ! [[ " $ONLY " == *" $id "* ]] && continue
  mgf=$B/in/$id.mgf; mzml=$B/in/$id.mzML
  nb=$(grep -c '^BEGIN IONS' $mgf)
  sha256sum $mgf >> $W/inputs.hashed      # records the input and warms the page cache
  [[ " $ARMS " == *" A "* || " $ARMS " == *" B2 "* ]] && run warmup fastag $id $mgf 128 0 $tol > /dev/null
  dt_ok=1
  if [[ " $ARMS " == *" A "* ]]; then
    for t in $THREADS; do
      reps=3; dt_n=3
      for rep in 1 2 3; do
        if [ $((rep % 2)) = 1 ]; then order="fastag directag"; else order="directag fastag"; fi
        for tool in $order; do
          if [ $tool = directag ]; then
            [ $dt_ok = 1 ] && [ $rep -le $dt_n ] || continue
            read rc wall sp < <(run A directag $id $mgf $t $rep $tol)
            if [ $t = 128 ] && [ $rep = 1 ] && ! readable "$rc" "$sp" "$nb"; then
              dt_ok=0; echo "$id DirecTag unreadable (exit $rc, read $sp of $nb)" >> $W/STATUS
            fi
            if [ $rep = 1 ] && [ $t -le 32 ] && awk -v w=$wall -v l=$LONG 'BEGIN{exit !(w>l)}'; then
              dt_n=1; echo "$id t$t DirecTag rep 1 took ${wall} s > $LONG: n = 1" >> $W/STATUS
            fi
          else
            run A fastag $id $mgf $t $rep $tol > /dev/null
          fi
        done
      done
      echo "$id A t$t done $(date -u +%FT%TZ)" >> $W/STATUS
    done
  fi
  if [[ " $ARMS " == *" B1 "* ]] && [ -s "$mzml" ]; then
    sha256sum $mzml >> $W/inputs.hashed
    run warmup fastag $id $mzml 128 0 $tol > /dev/null
    for t in $THREADS; do for rep in 1 2 3; do run B1 fastag $id $mzml $t $rep $tol > /dev/null; done; done
    echo "$id B1 done $(date -u +%FT%TZ)" >> $W/STATUS
  fi
  if [[ " $ARMS " == *" B2 "* ]]; then
    for rep in 1 2 3; do
      read rc wall sp < <(run B2 directag2 $id $mgf 128 $rep $tol)
      [ $rep = 1 ] && ! readable "$rc" "$sp" "$nb" && { echo "$id DirecTag 5211b18 unreadable (exit $rc, read $sp of $nb)" >> $W/STATUS; break; }
    done
    echo "$id B2 done $(date -u +%FT%TZ)" >> $W/STATUS
  fi
done
echo "DONE $(date -u +%FT%TZ)" >> $W/STATUS
touch $W/DONE
