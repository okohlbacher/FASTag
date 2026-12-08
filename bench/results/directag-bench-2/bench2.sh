#!/bin/bash
# directag-bench-2 measurement harness (PREREG.md sections 5-6). Runs on dax after stage2.sh.
#   usage: bench2.sh SESSION        (the run list is runs.tsv next to this script, checked against SHA256SUMS)
# env (required): FT = FASTag wrapper of the unpacked release (or of the main build), FT_LABEL = fastag-1.21.6 (or
#   fastag-main-<sha>), FT_SHA256 = sha256 of FASTag.bin beside $FT (the release digest check is at unpacking).
# One session = one immutable folder $B/sessions/$SESSION holding every row of both tools; a second campaign (the
# 1.21.6 re-run of PREREG 2) is a new session that re-runs both tools.
set -uo pipefail
SD=$(dirname "$(readlink -f "$0")"); RUNS=$SD/runs.tsv; SESSION=${1:?session name}
B=${B:-/scratch/kohlbach/directag-bench-2}
W=$B/sessions/$SESSION; RAW=$W/raw.tsv
FT=${FT:?}; FT_LABEL=${FT_LABEL:?}; FT_SHA256=${FT_SHA256:?}
DT=/ceph/ibmi/abi/oliver/jpr-bench/envs/bumbershoot/bin/directag
DT_SHA256=1bdc5c63bed8fed386ea0605284e976efff96340f0a603d0242fb22840e59f04
DT2=/ceph/ibmi/abi/oliver/fastag-directag-scaling-20261111/bin/directag-5211b18
DT2_SHA256=48f78f051e077b69c7f59baf1085bea445669ed32db4c335182d919b9ceb4669
DTCACHE=$B/opt/dtcache-21142/directag_intensity_ranksum_bins.cache
DTCACHE_SHA256=b0f257711f15ca3c73564f38e690258b14a2c355597ed610a36cc60672e2d7da
DT2CACHE=$B/opt/dtcache-5211b18/directag_intensity_ranksum_bins.cache   # with .ok marker = its sha256
CAP=10800                      # per-run wall cap, s (timeout -k 60: TERM at the cap, KILL 60 s later)
THREADS="128 32 8 1"
GATE=0.25                      # 1-minute load per logical CPU
BUSY=0.05                      # mean busy fraction of the run's CPUs and their SMT siblings over 5 s
GATE_MAX_WAIT=1800
READER_ERR='unescapeXML|Invalid cvParam|SAXParser|Unsupported|unknown file|cannot read|could not read|unable to read|parse error|Compression error'
export OPENMS_TMPDIR=/dev/shm/kohlbach-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
N=$(nproc)

mkdir -p $B/sessions
mkdir $W 2>/dev/null || { echo "session $W exists; sessions are immutable" >&2; exit 2; }
die() { echo "ABORT: $*" | tee -a $W/STATUS >&2; touch $W/ABORTED; exit 3; }
mkdir -p $W/runs $OPENMS_TMPDIR || die "mkdir"

# ---- preflight (PREREG 6.1): frozen files, pinned binaries and cache, the exact input set ----
( cd $SD && sha256sum -c SHA256SUMS ) > $W/preflight.txt 2>&1 || die "frozen files differ from SHA256SUMS"
echo "$FT_SHA256  $(dirname $FT)/FASTag.bin" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "FASTag.bin digest"
grep -q 'FASTag.bin' "$FT" || die "$FT is not the wrapper of FASTag.bin"
echo "$DT_SHA256  $DT" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "DirecTag 1.4.21142 digest"
echo "$DT2_SHA256  $DT2" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "DirecTag 5211b18 digest"
echo "$DTCACHE_SHA256  $DTCACHE" | sha256sum -c - >> $W/preflight.txt 2>&1 || die "21142 rank-sum cache digest"
expected=$(tail -n +2 "$RUNS" | awk -F'\t' '{print $1".mgf"; if ($8!="-") print $1".mzML"}' | sort)
[ "$expected" = "$(cd $B/in && ls -A | sort)" ] || die "files in $B/in differ from runs.tsv"
[ "$expected" = "$(awk '{print $2}' $B/inputs.sha256 | sort)" ] || die "inputs.sha256 entries differ from runs.tsv"
[ "$(echo "$expected" | grep '\.mgf$')" = "$(tail -n +2 $B/inputs.tsv | awk -F'\t' '$1 ~ /\.mgf$/ {print $1}' | sort)" ] \
  || die "inputs.tsv MGF entries differ from runs.tsv"
( cd $B/in && sha256sum -c $B/inputs.sha256 ) >> $W/preflight.txt 2>&1 || die "input digests"
cp "$RUNS" $W/runs.tsv && cp $B/inputs.sha256 $B/inputs.tsv $W/ && cp $SD/SHA256SUMS $W/frozen-SHA256SUMS || die "copy"
# the 5211b18 cache: written once, before any timing, by an uncounted run of that build on I1, published atomically
if ! { [ -s $DT2CACHE.ok ] && echo "$(cat $DT2CACHE.ok)  $DT2CACHE" | sha256sum -c - > /dev/null 2>&1; }; then
  d=$(dirname $DT2CACHE); rm -rf $d $d.tmp; mkdir -p $d.tmp
  ( cd $d.tmp && LC_ALL=C "$DT2" -TagLength 3 -MaxTagCount 50 -MaxPeakCount 100 -FragmentMzTolerance 0.5 \
      -PrecursorMzTolerance 1.5 -cpus 128 $B/in/I1.mgf > cache.log 2>&1 ) || die "5211b18 cache run failed"
  [ -s $d.tmp/$(basename $DT2CACHE) ] || die "5211b18 cache not written"
  rm -f $d.tmp/*.tags; mv $d.tmp $d || die "cache publish"
  sha256sum $DT2CACHE | cut -d' ' -f1 > $DT2CACHE.ok
fi
sha256sum $FT $(dirname $FT)/FASTag.bin $DT $DT2 $DTCACHE $DT2CACHE > $W/binary.sha256 || die "binary.sha256"
"$FT" -help </dev/null 2>&1 | grep -m1 '^Version' > $W/fastag-version.txt || true
lscpu > $W/lscpu.txt; uname -a > $W/uname.txt; free -g > $W/free.txt

# ---- CPU set: T physical cores (the first CPU of each SMT pair) from CPU 8 up, the same set for both tools; CPUs
# 0-7 are left to the system. The gate also watches the SMT siblings. ----
cpuset() { # threads -> comma list of exactly T CPUs, or nothing
  local t=$1 c out=()
  for c in $(seq 8 $((N-1))); do
    local first=$(cut -d, -f1 /sys/devices/system/cpu/cpu$c/topology/thread_siblings_list | cut -d- -f1)
    [ "$first" = "$c" ] && out+=($c)
    [ ${#out[@]} -ge $t ] && break
  done
  [ ${#out[@]} = $t ] || return 1
  local IFS=,; echo "${out[*]}"
}
withsib() { # comma list -> the same plus SMT siblings
  local c out=()
  for c in ${1//,/ }; do out+=($(tr ',' ' ' < /sys/devices/system/cpu/cpu$c/topology/thread_siblings_list)); done
  local IFS=,; echo "${out[*]}"
}
for t in $THREADS; do cs=$(cpuset $t) || die "cannot find $t physical CPUs"; echo -e "$t\t$cs" >> $W/cpusets.tsv; done
busy() { # comma list -> mean busy fraction over 5 s
  local a b
  a=$(grep -E '^cpu[0-9]+ ' /proc/stat); sleep 5; b=$(grep -E '^cpu[0-9]+ ' /proc/stat)
  awk -v set="$1" 'BEGIN{n=split(set,s,","); for(i=1;i<=n;i++) want["cpu" s[i]]=1}
    NR==FNR{ if($1 in want){t=0; for(i=2;i<=NF;i++) t+=$i; T0[$1]=t; I0[$1]=$5+$6}; next }
    { if($1 in want){t=0; for(i=2;i<=NF;i++) t+=$i; dt=t-T0[$1]; di=$5+$6-I0[$1]; if(dt>0){acc+= (dt-di)/dt; k++}} }
    END{ printf "%.4f", (k? acc/k : 1) }' <(echo "$a") <(echo "$b")
}
gate() { # cpuset -> "wait_s busy contended"
  local w0=$(date +%s) l bz all=$(withsib $1)
  while :; do
    l=$(cut -d' ' -f1 /proc/loadavg); bz=$(busy "$all"); [ -n "$bz" ] || bz=1
    awk -v l=$l -v n=$N -v g=$GATE -v b=$bz -v m=$BUSY 'BEGIN{exit !((l/n)<g && b<m)}' && { echo "$(( $(date +%s) - w0 )) $bz 0"; return; }
    [ $(( $(date +%s) - w0 )) -gt $GATE_MAX_WAIT ] && { echo "$(( $(date +%s) - w0 )) $bz 1"; return; }
    sleep 10
  done
}

echo -e "session\tarm\ttool\tbuild\tid\tinput\tthreads\trep\tstart_utc\tcpuset\tgate_wait_s\tbusy_before\tcontended\tload_per_core_before\tload_per_core_after\tshell_rc\texit\tstatus\treader_error\twall_s\tuser_s\tsys_s\tmaxrss_kb\tspectra_read\texpected_spectra\ttag_records\tout_sha256\trundir" > $RAW || die "raw.tsv"

# run arm tool id input threads rep tol expected -> one row in raw.tsv; prints "status spectra_read reader_error"
# status (PREREG 6.7): capped | telemetry_fail | tool_fail | count_mismatch | no_output | ok
run() {
  local arm=$1 tool=$2 id=$3 in=$4 t=$5 rep=$6 tol=$7 exp=$8
  local cs=$(awk -F'\t' -v t=$t '$1==t{print $2}' $W/cpusets.tsv); read gw bz cont < <(gate $cs)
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
  local sp= recs=0 of= rerr=0
  grep -qiE "$READER_ERR" $r/out.log $r/err.log 2>/dev/null && rerr=1
  if [ $tool = fastag ]; then
    sp=$(cat $r/out.log $r/err.log 2>/dev/null | sed -n -E 's/^([0-9,]+) MS2 spectra, [0-9,]+ tags.*/\1/p' | tail -1 | tr -d ,)
    of=$r/tags.tsv
    [ -s $of ] && head -1 $of | grep -q $'^spectrum\ttag' && recs=$(awk -F'\t' 'NR>1 && NF>=12' $of | wc -l)
  else
    sp=$(cat $r/out.log $r/err.log 2>/dev/null | sed -n -E 's/.*Read ([0-9]+) spectra.*/\1/p' | tail -1)
    of=$(ls $r/*.tags 2>/dev/null | head -n 1); [ -n "$of" ] && recs=$(grep -c $'^T\t' $of)
  fi
  local sha=-; [ -n "$of" ] && [ -s "$of" ] && sha=$(sha256sum $of | cut -d' ' -f1)
  rm -f $r/tags.tsv $r/*.tags $r/*.cache
  local status
  if { [ "$src" = 124 ] || [ "$src" = 137 ]; } && awk -v w=${wall:-0} -v c=$CAP 'BEGIN{exit !(w>=c)}'; then status=capped
  elif [ -z "$wall" ] || [ -z "$us" ] || [ -z "$ss" ] || [ -z "$rss" ] || \
       ! awk -v w=$wall -v r=$rss -v u=$us -v s=$ss 'BEGIN{exit !(w>0 && r>0 && u+s>0)}'; then status=telemetry_fail
  elif [ "$src" != 0 ]; then status=tool_fail
  elif [ -z "$sp" ]; then status=count_mismatch
  elif [ $tool = fastag ] && ! { [ $((100*sp)) -ge $((98*exp)) ] && [ $sp -le $exp ]; }; then status=count_mismatch
  elif [ $tool != fastag ] && [ "$sp" != "$exp" ]; then status=count_mismatch
  elif [ "$recs" -lt 1 ]; then status=no_output
  else status=ok; fi
  printf '%s\n' "$SESSION	$arm	$tool	$build	$id	$(basename $in)	$t	$rep	$st	$cs	$gw	$bz	$cont	$lpc	$lpc1	$src	${ex:-NA}	$status	$rerr	${wall:-NA}	${us:-NA}	${ss:-NA}	${rss:-NA}	${sp:-NA}	$exp	$recs	$sha	$r" >> $RAW \
    || die "cannot append to $RAW"
  echo "$status ${sp:-NA} $rerr"
}

# readability of a DirecTag warm-up (PREREG 6.3): "unreadable" needs positive reader evidence (a count below 90 % of
# the blocks, or no count and a reader error in the log); a capped warm-up or one without either is "unresolved"
readability() { # status spectra reader_error blocks
  [ "$1" = capped ] && { echo unresolved; return; }
  if [ "$2" != NA ]; then [ $((10*$2)) -lt $((9*$4)) ] && echo unreadable || echo readable; return; fi
  [ "$3" = 1 ] && echo unreadable || echo unresolved
}

echo "start $(date -u +%FT%TZ) session $SESSION ft $FT_LABEL load $(cut -d' ' -f1-3 /proc/loadavg)" >> $W/STATUS
i=0
while IFS=$'\t' read -r id class tier acc dep route src mz tol inst note; do
  i=$((i+1))
  mgf=$B/in/$id.mgf; mzml=$B/in/$id.mzML
  nb=$(awk -F'\t' -v f=$id.mgf '$1==f{print $3}' $W/inputs.tsv); [ -n "$nb" ] || die "no block count for $id"
  cat $mgf > /dev/null                                 # page cache, immediately before this input's runs
  run warmup fastag $id $mgf 128 0 $tol $nb > $W/last.txt
  run warmup directag $id $mgf 128 0 $tol $nb > $W/last.txt; read wst wsp wre < $W/last.txt
  rd=$(readability "$wst" "$wsp" "$wre" $nb); echo -e "$id\tdirectag\t$rd" >> $W/readability.tsv
  [ $rd = readable ] || echo "$id DirecTag 1.4.21142 warm-up: $rd (status $wst, read $wsp of $nb, reader error $wre)" >> $W/STATUS
  for t in $THREADS; do
    for rep in 1 2 3; do
      if [ $(( (i + rep) % 2 )) = 0 ]; then order="fastag directag"; else order="directag fastag"; fi
      for tool in $order; do
        [ $tool = directag ] && [ $rd = unreadable ] && continue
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
  run warmup directag2 $id $mgf 128 0 $tol $nb > $W/last.txt; read wst wsp wre < $W/last.txt
  rd2=$(readability "$wst" "$wsp" "$wre" $nb); echo -e "$id\tdirectag2\t$rd2" >> $W/readability.tsv
  if [ $rd2 != unreadable ]; then for rep in 1 2 3; do run B2 directag2 $id $mgf 128 $rep $tol $nb > /dev/null; done
  else echo "$id DirecTag 5211b18 warm-up: unreadable (status $wst, read $wsp of $nb)" >> $W/STATUS; fi
  echo "$id B2 done $(date -u +%FT%TZ)" >> $W/STATUS
done < <(tail -n +2 "$RUNS")

# ---- completeness (PREREG 6.8): the exact planned set of rows, warm-ups included ----
python3 - "$W" > $W/grid-check.txt <<'PY'
import csv, sys, os
W = sys.argv[1]
runs = list(csv.DictReader(open(os.path.join(W, "runs.tsv")), delimiter="\t"))
rows = list(csv.DictReader(open(os.path.join(W, "raw.tsv")), delimiter="\t"))
rd = {(r[0], r[1]): r[2] for r in csv.reader(open(os.path.join(W, "readability.tsv")), delimiter="\t")} \
    if os.path.exists(os.path.join(W, "readability.tsv")) else {}
have = [(r["arm"], r["tool"], r["id"], r["input"], r["threads"], r["rep"]) for r in rows]
plan = []
for r in runs:
    i, mgf, mz = r["id"], r["id"] + ".mgf", r["id"] + ".mzML"
    plan += [("warmup", "fastag", i, mgf, "128", "0"), ("warmup", "directag", i, mgf, "128", "0"),
             ("warmup", "directag2", i, mgf, "128", "0")]
    for t in ("128", "32", "8", "1"):
        for rep in "123":
            plan.append(("A", "fastag", i, mgf, t, rep))
            if rd.get((i, "directag")) != "unreadable":
                plan.append(("A", "directag", i, mgf, t, rep))
            if r["mzml_for_arm_B"] != "-":
                plan.append(("B1", "fastag", i, mz, t, rep))
    if r["mzml_for_arm_B"] != "-":
        plan.append(("warmup", "fastag", i, mz, "128", "0"))
    if rd.get((i, "directag2")) != "unreadable":
        plan += [("B2", "directag2", i, mgf, "128", rep) for rep in "123"]
missing = sorted(set(plan) - set(have)); extra = sorted(set(have) - set(plan))
dups = len(have) - len(set(have))
print("missing", len(missing), "extra", len(extra), "duplicates", dups)
for m in missing: print("missing", *m)
for e in extra: print("extra", *e)
PY
if head -1 $W/grid-check.txt | grep -qx 'missing 0 extra 0 duplicates 0' && [ ! -e $W/ABORTED ]; then
  echo "COMPLETE $(date -u +%FT%TZ)" >> $W/STATUS; touch $W/COMPLETE
else echo "INCOMPLETE $(date -u +%FT%TZ)" >> $W/STATUS; touch $W/INCOMPLETE; fi
touch $W/DONE
