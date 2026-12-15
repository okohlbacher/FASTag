#!/bin/bash
# formats.sh (dax): one FASTag build ($LABEL) on one run in four containers, the same spectra each time:
#   mgf      written once from the mzML by tools/mzml_to_mgf.py (copy here, md5 9a7a7502, as in the repository on
#            2026-12-13), untimed, under the timing lock, to $ROOT/formats/in/large.mgf (the MS2 only)
#   mzml     PXD064064 1st_DDA_phospho_0_4.mzML (OpenMS FileConverter, 166,697 spectra; mzpeak-speed-2026-12-09)
#   point    the same run as point mzPeak    chunked   as chunked mzPeak (mzpeak-convert 0.18.0)
# at 128, 64, 32, 8 and 1 threads, default options, FASTAG_TIMING=1. Protocol of the perf/tagger-scratch timing
# (workcost/tsmain/timing): per cell (thread count) ROUNDS rounds (5) of one run per format, the order rotated by
# (round + cell index); one warm-up per file before its first cell (round 0, dropped); every run under the timing lock
# after a busy-CPU check (fewer than QUIET busy CPUs over 1 s), a run with more than DISTURB foreign cores redone (up to
# MAXATT); wall = date around /usr/bin/time -v; -out on NVMe, hashed, then deleted.
# Identity: mzml, point and chunked -out byte-identical (a9d5b31d for 1.22.0, PR #352 and perf/tagger-scratch); mgf
# identical to mzml once column 1 (the spectrum id) is cut (cut -f2-, as test/mgf_cli_test.sh).
# Expected difference by design: the 64 MiB heap pad of 1.23.0 applies to mzML and mzPeak input above 1 thread, not to MGF.
# Usage: LABEL=... FASTAG_TAR=...|FASTAG_BIN=... bash formats.sh   [THREADS="128 64 32 8 1"] [ROUNDS=5] [FORMATS=...]
# Out: $ROOT/formats/$LABEL/{STATUS,runs.tsv,SUMMARY.md,env.txt,inputs.sha256,runs/}; $ROOT/formats/in/large.mgf (+ .log, .sha256)
H=$(cd "$(dirname "$0")" && pwd)
. "$H/../common/lib.sh"
fastag_from_env
sanitize_env
IN=${IN:-/scratch/kohlbach/mzpeak-fixes/in}
PYT=${PYT:-/ceph/ibmi/abi/oliver/envs/prepdda/bin/python3}     # has pyteomics (the fastag-omsdev env has not)
MGFTOOL=${MGFTOOL:-$H/mzml_to_mgf.py}
THREADS=${THREADS:-"128 64 32 8 1"}; ROUNDS=${ROUNDS:-5}; FORMATS=${FORMATS:-"mgf mzml point chunked"}
REF=a9d5b31d3e7fd3aadc656fda4fbefb99
MI=$ROOT/formats/in; MGF=$MI/large.mgf
W=$ROOT/formats/$LABEL; R=$W/runs.tsv; fresh_dir $W
export OPENMS_TMPDIR=$W/tmp
mkdir -p $W/runs $W/tmp $MI
read -r -a F <<< "$FORMATS"; n=${#F[@]}
inpath() { case $1 in mgf) echo $MGF;; mzml) echo $IN/large.mzML;; point) echo $IN/large.point.mzpeak;;
  chunked) echo $IN/large.chunked.mzpeak;; *) echo "unknown format $1" >&2; exit 2;; esac; }
[ -f $R ] || echo -e "cell\tthreads\tround\tpos\tformat\tattempt\tstatus\tstart\tpre_busy\tpre_waits\tlock_wait_s\tload1\t$TIMING_COLS\tmd5\tmd5_cut\tfastag_lines\trundir" > $R

echo "start $(now) label $LABEL formats ${F[*]} threads $THREADS rounds $ROUNDS QUIET=$QUIET DISTURB=$DISTURB lock $LOCK" >> $W/STATUS
env_header > $W/env.txt
cp $ROOT/opt/$LABEL.provenance $W/

# 1. The MGF, once for every label (untimed; one core for about 5 min, so under the lock)
if [ ! -s $MGF ]; then
  lock_quiet
  t0=$(date +%s)
  {
    echo "mzml_to_mgf $(now): $PYT ($("$PYT" --version 2>&1)), tool $MGFTOOL md5 $(md5sum < "$MGFTOOL" | cut -c1-32), in $IN/large.mzML"
    "$PYT" -I "$MGFTOOL" $IN/large.mzML $MGF 9>&-
    echo "rc $? after $(( $(date +%s) - t0 )) s; $(grep -c '^BEGIN IONS' $MGF) blocks"
  } > $MI/large.mgf.log 2>&1
  [ -s $MGF ] && sha256sum $MGF > $MI/large.mgf.sha256
  unlock
  [ -s $MGF ] || { echo "MGF not written, see $MI/large.mgf.log: stop" >> $W/STATUS; exit 5; }
fi
for f in "${F[@]}"; do
  want=""; b=$(basename "$(inpath $f)")
  [ $f = mgf ] && want=$(cut -d' ' -f1 $MI/large.mgf.sha256)
  [ $f != mgf ] && [ -f $IN/SHA256SUMS ] && want=$(awk -v f=$b '$2==f{print $1}' $IN/SHA256SUMS)
  hash_input $f "$(inpath $f)" "$want" $W/inputs.sha256     # under the lock; also warms the page cache
done

run() { # cell threads round pos format
  local cell=$1 t=$2 r=$3 p=$4 f=$5 att=0
  local inp o=$W/tmp/o.$5.tsv; inp=$(inpath $f)
  while :; do
    att=$((att + 1))
    local d=$W/runs/$cell.r$r.$f.a$att; rm -rf $d; mkdir -p $d
    lock_quiet
    rm -f $o
    local l0 st; l0=$(cut -d' ' -f1 /proc/loadavg); st=$(date '+%F %T')
    timed $d env FASTAG_TIMING=1 "$FT" -in "$inp" -out "$o" -threads $t
    local m=none mc=none
    if [ -s $o ]; then m=$(md5sum < $o | cut -c1-32); mc=$(cut -f2- $o | md5sum | cut -c1-32); fi
    rm -f $o
    unlock
    local status; status=$(run_status)
    echo -e "$cell\t$t\t$r\t$p\t$f\t$att\t$status\t$st\t$PRE_BUSY\t$PRE_WAITS\t$LOCK_WAIT_S\t$l0\t$(timing_fields)\t$m\t$mc\t$(grep -h '^FASTAG_' $d/err.log $d/out.log 2>/dev/null | tr '\t\n' ' |')\t$d" >> $R
    echo "  $(date +%T) $cell r$r p$p $f a$att wall $R_WALLNS rc $R_RC md5 ${m:0:8} cut ${mc:0:8} pre_busy $PRE_BUSY foreign $R_FOREIGN $status" >> $W/STATUS
    [ $status = ok ] && break
    [ $att -ge $MAXATT ] && { echo "  $cell r$r $f: still disturbed after $att attempts, kept" >> $W/STATUS; break; }
    sleep 20
  done
  sleep 1
}

k=0; warm=0
for t in $THREADS; do
  cell=T$t
  echo "cell $cell start $(now) load $(cut -d' ' -f1-3 /proc/loadavg)" >> $W/STATUS
  if [ $warm = 0 ]; then for f in "${F[@]}"; do run $cell $t 0 0 $f; done; warm=1; fi
  for r in $(seq 1 $ROUNDS); do
    s=$(( (r + k) % n ))
    for p in $(seq 0 $((n - 1))); do run $cell $t $r $p ${F[$(( (s + p) % n ))]}; done
  done
  k=$((k + 1))
done
python3 -I $H/../common/cells.py $R --keys threads --arm format --drop round=0 --order "${F[*]}" \
  --ratio mgf:mzml --ratio point:mzml --ratio chunked:mzml --ratio chunked:point --md5 md5 --md5 md5_cut \
  > $W/SUMMARY.md 2>> $W/STATUS || echo "cells.py failed" >> $W/STATUS
{ echo; echo "Identity: -out md5 of mzml/point/chunked expected $REF; mgf: md5 of cut -f2- equal to mzml's (see the md5_cut table)."; } >> $W/SUMMARY.md
echo "DONE $(now)" >> $W/STATUS
touch $W/DONE
