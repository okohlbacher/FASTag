#!/bin/bash
# directag-bench-2 measurement harness (PREREG.md sections 5-6). Runs on dax after stage2.sh.
#   usage: bench2.sh runs.tsv SESSION
# env (required): FT = FASTag wrapper of the unpacked release (or of the main build), FT_LABEL = fastag-1.21.6 (or
#   fastag-main-<sha>), FT_SHA256 = sha256 of $FT.bin (the release digest check is stage-time, this pins the binary).
# One session = one immutable folder $B/sessions/$SESSION holding every row of both tools; a second campaign (the
# 1.21.6 re-run of PREREG 2) is a new session that re-runs both tools.
set -uo pipefail
RUNS=$(readlink -f "$1"); SESSION=${2:?session name}
B=${B:-/scratch/kohlbach/directag-bench-2}
W=$B/sessions/$SESSION; RAW=$W/raw.tsv
FT=${FT:?}; FT_LABEL=${FT_LABEL:?}; FT_SHA256=${FT_SHA256:?}
DT=/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag;  DT_SHA256=1bdc5c63bed8fed386ea0605284e976efff96340f0a603d0242fb22840e59f04
DT2=/ceph/ibmi/abi/oliver/fastag-directag-scaling-20261111/bin/directag-5211b18;   DT2_SHA256=48f78f051e077b69c7f59baf1085bea445669ed32db4c335182d919b9ceb4669
DTCACHE=$B/opt/dtcache-21142/directag_intensity_ranksum_bins.cache
DTCACHE_SHA256=b0f257711f15ca3c73564f38e690258b14a2c355597ed610a36cc60672e2d7da
DT2CACHE=$B/opt/dtcache-5211b18/directag_intensity_ranksum_bins.cache
CAP=10800                      # per-run wall cap, s (timeout -k 60: TERM at the cap, KILL 60 s later; exit 124/137)
THREADS="128 32 8 1"
GATE=0.25                      # 1-minute load per logical CPU
BUSY=0.05                      # mean busy fraction of the run's CPU set over 5 s
GATE_MAX_WAIT=1800
export OPENMS_TMPDIR=/dev/shm/kohlbach-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
N=$(nproc)
die() { echo "ABORT: $*" | tee -a $W/STATUS >&2; exit 3; }

[ -e $W ] && { echo "session $W exists; sessions are immutable" >&2; exit 2; }
mkdir -p $W/runs $OPENMS_TMPDIR

# ---- preflight: pinned binaries, cache, inputs (PREREG 6.1) ----
echo "$FT_SHA256  $(dirname $FT)/FASTag.bin" | sha256sum -c - > $W/preflight.txt 2>&1 || die "FASTag.bin digest"
echo "$DT_SHA256  $DT" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "DirecTag 1.4.21142 digest"
echo "$DT2_SHA256  $DT2" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "DirecTag 5211b18 digest"
echo "$DTCACHE_SHA256  $DTCACHE" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "21142 rank-sum cache digest"
expected=$(tail -n +2 "$RUNS" | awk -F'\t' '{print $1".mgf"; if ($8!="-") print $1".mzML"}' | sort)
present=$(cd $B/in && ls | sort)
[ "$expected" = "$present" ] || die "input set differs from runs.tsv: $(diff <(echo "$expected") <(echo "$present") | tr '\n' ' ')"
( cd $B/in && sha256sum -c $B/inputs.sha256 ) >> $W/preflight.txt 2>&1 || die "input digests"
cp "$RUNS" $W/runs.tsv; cp $B/inputs.sha256 $B/inputs.tsv $W/
sha256sum "$RUNS" "$0" > $W/frozen-files.sha256
# the 5211b18 cache: written once, before any timing, by an uncounted run of that build on I1 (PREREG 6.2)
if [ ! -s $DT2CACHE ]; then
  mkdir -p $(dirname $DT2CACHE)
  ( cd $(dirname $DT2CACHE) && LC_ALL=C "$DT2" -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance 0.5 \
      -PrecursorMzTolerance 1.5 -cpus 128 $B/in/I1.mgf > cache.log 2>&1 ) || die "5211b18 cache run failed"
  rm -f $(dirname $DT2CACHE)/*.tags
  [ -s $DT2CACHE ] || die "5211b18 cache not written"
fi
sha256sum $FT $(dirname $FT)/FASTag.bin $DT $DT2 $DTCACHE $DT2CACHE > $W/binary.sha256
"$FT" -help </dev/null 2>&1 | grep -m1 '^Version' > $W/fastag-version.txt || true
lscpu > $W/lscpu.txt; uname -a > $W/uname.txt; free -g > $W/free.txt

# ---- CPU set: T physical cores (thread siblings excluded) from CPU 8 up, the same set for both tools; CPUs 0-7
# are left to the system (interrupts, other users' shells) ----
cpuset() { # threads -> comma list
  local t=$1 c out=()
  for c in $(seq 8 $((N-1))); do
    local first=$(cut -d, -f1 /sys/devices/system/cpu/cpu$c/topology/thread_siblings_list | cut -d- -f1)
    [ "$first" = "$c" ] && out+=($c)
    [ ${#out[@]} -ge $t ] && break
  done
  local IFS=,; echo "${out[*]}"
}
busy() { # comma list -> mean busy fraction over 5 s
  local a b
  a=$(grep -E '^cpu[0-9]+ ' /proc/stat); sleep 5; b=$(grep -E '^cpu[0-9]+ ' /proc/stat)
  awk -v set="$1" 'BEGIN{n=split(set,s,","); for(i=1;i<=n;i++) want["cpu" s[i]]=1}
    NR==FNR{ if($1 in want){t=0; for(i=2;i<=NF;i++) t+=$i; T0[$1]=t; I0[$1]=$5+$6}; next }
    { if($1 in want){t=0; for(i=2;i<=NF;i++) t+=$i; dt=t-T0[$1]; di=$5+$6-I0[$1]; if(dt>0){acc+= (dt-di)/dt; k++}} }
    END{ printf "%.4f", (k? acc/k : 1) }' <(echo "$a") <(echo "$b")
}
gate() { # cpuset -> "wait_s busy contended"
  local w0=$(date +%s) l bz
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg); bz=$(busy "$1"); [ -n "$bz" ] || bz=1
    awk -v l=$l -v n=$N -v g=$GATE -v b=$bz -v m=$BUSY 'BEGIN{exit !((l/n)<g && b<m)}' && { echo "$(( $(date +%s) - w0 )) $bz 0"; return; }
    [ $(( $(date +%s) - w0 )) -gt $GATE_MAX_WAIT ] && { echo "$(( $(date +%s) - w0 )) $bz 1"; return; }
    sleep 10
  done
}

echo -e "session\tarm\ttool\tbuild\tid\tinput\tthreads\trep\tstart_utc\tcpuset_first_last\tgate_wait_s\tbusy_before\tcontended\tload_per_core_before\tload_per_core_after\tshell_rc\texit\tstatus\twall_s\tuser_s\tsys_s\tmaxrss_kb\tspectra_read\texpected_spectra\ttag_records\tout_sha256\trundir" > $RAW

# run arm tool id input threads rep tol expected -> one row; prints "status spectra_read"
# status: ok | capped | tool_fail (exit != 0) | short_read (spectra read < required) | no_output | telemetry_fail
run() {
  local arm=$1 tool=$2 id=$3 in=$4 t=$5 rep=$6 tol=$7 exp=$8
  local cs=$(cpuset $t); read gw bz cont < <(gate $cs)
  local lpc=$(awk -v l=$(cut -d' ' -f1 /proc/loadavg) -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local r=$W/runs/${arm}_${tool}_${id}_${in##*.}_t${t}_r${rep}
  mkdir $r || die "run folder exists: $r"
  local st=$(date -u +%FT%TZ) build bin cache
  case $tool in
    fastag)
      build=$FT_LABEL
      ( cd $r && env LC_ALL=C taskset -c $cs /usr/bin/time -v -o time.txt timeout -k 60 $CAP "$FT" -in "$in" \
          -out tags.tsv -tag_length 3 -max_tags 50 -max_peaks 100 -peaks_per_window 0 -gaps 0 -no_deisotope \
          -fragment_tolerance $tol -fragment_tolerance_unit Da -fixed_modifications "" -threads $t \
          > out.log 2> err.log; echo $? > shell_rc ) ;;
    directag|directag2)
      bin=$DT; cache=$DTCACHE; build=directag-1.4.21142
      [ $tool = directag2 ] && { bin=$DT2; cache=$DT2CACHE; build=directag-5211b18; }
      cp $cache $r/ && cmp -s $cache $r/$(basename $cache) || die "cache copy into $r"
      ( cd $r && env LC_ALL=C taskset -c $cs /usr/bin/time -v -o time.txt timeout -k 60 $CAP "$bin" -TagLength 3 \
          -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance $tol -PrecursorMzTolerance 1.5 -cpus $t "$in" \
          > out.log 2> err.log; echo $? > shell_rc ) ;;
  esac
  local lpc1=$(awk -v l=$(cut -d' ' -f1 /proc/loadavg) -v n=$N 'BEGIN{printf "%.4f", l/n}')
  local src=$(cat $r/shell_rc 2>/dev/null || echo NA)
  local tt=$r/time.txt
  local ex=$(awk -F': ' '/Exit status/{print $NF}' $tt 2>/dev/null)
  local wall=$(awk -F': ' '/Elapsed \(wall clock\)/{n=split($NF,a,":"); s=0; for(i=1;i<=n;i++) s=s*60+a[i]; printf "%.2f", s}' $tt 2>/dev/null)
  local us=$(awk -F': ' '/User time \(seconds\)/{print $NF}' $tt 2>/dev/null)
  local ss=$(awk -F': ' '/System time \(seconds\)/{print $NF}' $tt 2>/dev/null)
  local rss=$(awk -F': ' '/Maximum resident set size/{print $NF}' $tt 2>/dev/null)
  local sp=NA recs=0 of=
  if [ $tool = fastag ]; then
    sp=$(cat $r/out.log $r/err.log | sed -n -E 's/^([0-9,]+) MS2 spectra, [0-9,]+ tags.*/\1/p' | tail -1 | tr -d ,)
    of=$r/tags.tsv; [ -s $of ] && recs=$(( $(grep -c . $of) - 1 ))
  else
    sp=$(cat $r/out.log $r/err.log | sed -n -E 's/.*Read ([0-9]+) spectra.*/\1/p' | tail -1)
    of=$(ls $r/*.tags 2>/dev/null | head -n 1); [ -n "$of" ] && recs=$(grep -c '^T' $of)
  fi
  local sha=-; [ -n "$of" ] && [ -s "$of" ] && sha=$(sha256sum $of | cut -d' ' -f1)
  rm -f $r/tags.tsv $r/*.tags $r/*.cache
  # FASTag skips MS2 without peaks: it must report >= 98 % of the MGF blocks; DirecTag must report all of them
  local need=$exp; [ $tool = fastag ] && need=$(awk -v e=$exp 'BEGIN{printf "%d", 0.98*e}')
  local status
  if [ "$src" = 124 ] || { [ "$src" = 137 ] && awk -v w=${wall:-0} -v c=$CAP 'BEGIN{exit !(w>=c)}'; }; then status=capped
  elif [ -z "$wall" ] || [ -z "$us" ] || [ -z "$ss" ] || [ -z "$rss" ]; then status=telemetry_fail
  elif [ "$src" != 0 ]; then status=tool_fail
  elif [ -z "$sp" ] || [ "$sp" -lt "$need" ]; then status=short_read
  elif [ "$recs" -lt 1 ]; then status=no_output
  else status=ok; fi
  printf '%s\n' "$SESSION	$arm	$tool	$build	$id	$(basename $in)	$t	$rep	$st	${cs%%,*}-${cs##*,}	$gw	$bz	$cont	$lpc	$lpc1	$src	${ex:-NA}	$status	${wall:-NA}	${us:-NA}	${ss:-NA}	${rss:-NA}	${sp:-NA}	$exp	$recs	$sha	$r" >> $RAW \
    || die "cannot append to $RAW"
  echo "$status ${sp:-NA}"
}

echo "start $(date -u +%FT%TZ) session $SESSION ft $FT_LABEL load $(cut -d' ' -f1-3 /proc/loadavg)" >> $W/STATUS
i=0
while IFS=$'\t' read -r id class tier acc dep route src mz tol inst note; do
  i=$((i+1))
  mgf=$B/in/$id.mgf; mzml=$B/in/$id.mzML
  nb=$(awk -F'\t' -v f=$id.mgf '$1==f{print $3}' $B/inputs.tsv); [ -n "$nb" ] || die "no block count for $id"
  cat $mgf > /dev/null                                 # page cache, immediately before this input's runs
  # uncounted warm-ups, both tools; DirecTag's decides readability (PREREG 6.3)
  run warmup fastag $id $mgf 128 0 $tol $nb > /dev/null
  read wst wsp < <(run warmup directag $id $mgf 128 0 $tol $nb)
  dt=1
  if [ "$wst" = capped ]; then dt=1; echo "$id DirecTag warm-up capped: readability unresolved, sweep continues" >> $W/STATUS
  elif [ "$wsp" = NA ] || [ "$wsp" -lt $(awk -v e=$nb 'BEGIN{printf "%d", 0.9*e}') ]; then
    dt=0; echo "$id DirecTag 1.4.21142 unreadable (status $wst, read $wsp of $nb)" >> $W/STATUS; fi
  # arm A: first tool alternates by input (odd inputs F first) and by rep
  for t in $THREADS; do
    for rep in 1 2 3; do
      if [ $(( (i + rep) % 2 )) = 0 ]; then order="fastag directag"; else order="directag fastag"; fi
      for tool in $order; do
        [ $tool = directag ] && [ $dt = 0 ] && continue
        run A $tool $id $mgf $t $rep $tol $nb > /dev/null
      done
    done
    echo "$id A t$t done $(date -u +%FT%TZ)" >> $W/STATUS
  done
  if [ "$mz" != "-" ]; then
    cat $mzml > /dev/null
    run warmup fastag $id $mzml 128 0 $tol $nb > /dev/null
    for t in $THREADS; do for rep in 1 2 3; do run B1 fastag $id $mzml $t $rep $tol $nb > /dev/null; done; done
    echo "$id B1 done $(date -u +%FT%TZ)" >> $W/STATUS
  fi
  read wst wsp < <(run warmup directag2 $id $mgf 128 0 $tol $nb)
  if [ "$wsp" != NA ] && [ "$wsp" -ge $(awk -v e=$nb 'BEGIN{printf "%d", 0.9*e}') ]; then
    for rep in 1 2 3; do run B2 directag2 $id $mgf 128 $rep $tol $nb > /dev/null; done
  else echo "$id DirecTag 5211b18 unreadable (status $wst, read $wsp of $nb)" >> $W/STATUS; fi
  echo "$id B2 done $(date -u +%FT%TZ)" >> $W/STATUS
done < <(tail -n +2 "$RUNS")

# ---- completeness: every planned row present (PREREG 6.8) ----
python3 - "$RUNS" "$RAW" > $W/grid-check.txt <<'PY'
import csv, sys
runs = list(csv.DictReader(open(sys.argv[1]), delimiter="\t"))
rows = list(csv.DictReader(open(sys.argv[2]), delimiter="\t"))
have = {(r["arm"], r["tool"], r["id"], r["threads"], r["rep"]) for r in rows}
def unreadable(r):  # the harness's rule: warm-up not capped and read < 90 % of the blocks
    sp = r["spectra_read"]
    return r["status"] != "capped" and (sp in ("NA", "") or int(sp) < int(0.9 * int(r["expected_spectra"])))
unread = {r["id"] for r in rows if r["arm"] == "warmup" and r["tool"] == "directag" and unreadable(r)}
miss = []
for r in runs:
    for t in ("128", "32", "8", "1"):
        for rep in "123":
            miss += [k for k in [("A", "fastag", r["id"], t, rep)] if k not in have]
            if r["id"] not in unread:
                miss += [k for k in [("A", "directag", r["id"], t, rep)] if k not in have]
            if r["mzml_for_arm_B"] != "-":
                miss += [k for k in [("B1", "fastag", r["id"], t, rep)] if k not in have]
print("missing", len(miss)); [print(*m) for m in miss]
PY
if head -1 $W/grid-check.txt | grep -qx 'missing 0'; then echo "COMPLETE $(date -u +%FT%TZ)" >> $W/STATUS; touch $W/COMPLETE
else echo "INCOMPLETE $(date -u +%FT%TZ)" >> $W/STATUS; touch $W/INCOMPLETE; fi
touch $W/DONE
