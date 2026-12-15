# lib.sh (dax; sourced by the bench-1.23.0 "others" scripts; bash 4+). Shared parts:
#  - ROOT, the output root on node-local NVMe (default /scratch/kohlbach/bench-1.23.0/others; never /ceph), and LOCK, the
#    timing lock every timed run on dax takes (/scratch/kohlbach/mzpeak-fixes/dax-timing.lock);
#  - fastag_install / fastag_from_env: the build under test from FASTAG_TAR (a FASTag linux-x64 tarball: the PR's CI
#    artifact FASTag-linux-x64-portable.tar.gz or the release asset FASTag-<v>-linux-x64.tar.gz, same layout; optional
#    FASTAG_SHA256 to check it) or FASTAG_BIN (a FASTag wrapper or its folder), unpacked or copied to
#    $ROOT/opt/$LABEL/FASTag, with $ROOT/opt/$LABEL.provenance (source, sha256 of tarball, FASTag.bin and wrapper,
#    version line);
#  - sanitize_env: unsets every OMP_/GOMP_/KMP_/MALLOC_/GLIBC_/FASTAG_/OPENMS_MZPEAK variable and LD_PRELOAD. A glibc.malloc
#    tunable or MALLOC_TOP_PAD_/MALLOC_MMAP_THRESHOLD_/MALLOC_TRIM_THRESHOLD_ switches the heap pad of 1.23.0 off
#    (src/FASTag.cpp), so the runs measure what a user gets by default;
#  - lock_quiet / unlock: take the lock, then wait (the lock released while waiting, 30 s steps, at most MAXWAIT) until
#    fewer than QUIET CPUs were busy over 1 s (/proc/stat) and, when GATE_LOAD is set, the 1-min load per core is below
#    GATE_LOAD (the frozen site-why gate is 0.25);
#  - timed: one run under /usr/bin/time -v with the foreign load during the run.
# All times are Berlin local time.
set -u
export TZ=Europe/Berlin
ROOT=${ROOT:-/scratch/kohlbach/bench-1.23.0/others}
LOCK=${LOCK:-/scratch/kohlbach/mzpeak-fixes/dax-timing.lock}
QUIET=${QUIET:-10}        # busy CPUs (1-s sample) under the lock before a run must be below this
MAXWAIT=${MAXWAIT:-40}    # 30-s waits for a quiet node, then the run starts anyway and is marked disturbed
DISTURB=${DISTURB:-8}     # foreign cores during a run above this: the run is marked disturbed (redone where scripts say)
MAXATT=${MAXATT:-3}       # attempts per run where disturbed runs are redone
GATE_LOAD=${GATE_LOAD:-}  # optional: 1-min load per core must be below this (site-why: 0.25)
NCPU=$(nproc)
case $ROOT in /scratch/*) ;; *) echo "ROOT must be on /scratch (node-local NVMe), not $ROOT" >&2; exit 2;; esac
[ "$(hostname -s)" = dax ] || [ -n "${ALLOW_HOST:-}" ] \
  || { echo "these scripts are written for dax; elsewhere set ALLOW_HOST=1 and a LOCK of that node" >&2; exit 2; }
[ -e "$LOCK" ] || { echo "timing lock $LOCK missing" >&2; exit 2; }
mkdir -p "$ROOT/opt"

now() { date '+%F %T %Z'; }

# fresh_dir W: refuse an output folder that already holds a session (its STATUS), so a second session with the same
# LABEL neither appends rows to the first one's tables nor overwrites its run folders (REUSE_DIR=1 overrides).
fresh_dir() {
  [ -e "$1/STATUS" ] && [ "${REUSE_DIR:-0}" != 1 ] \
    && { echo "$1 already holds a session (STATUS); use a new LABEL or REUSE_DIR=1" >&2; exit 2; }
  return 0
}

sanitize_env() {
  local v
  for v in $(env | grep -oE '^(OMP_|GOMP_|KMP_|MALLOC_|GLIBC_|FASTAG_|OPENMS_MZPEAK)[A-Za-z0-9_]*' | sort -u); do unset "$v"; done
  unset LD_PRELOAD
  export OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
}

# fastag_install LABEL SRC [SHA256]: prints the wrapper path. Installs once per LABEL; a second call with a tarball
# checks that it is the same tarball (a LABEL never silently names two builds).
fastag_install() {
  local label=$1 src=$2 want=${3:-} d=$ROOT/opt/$1 p=$ROOT/opt/$1.provenance s=""
  case $label in ''|*[!A-Za-z0-9._-]*) echo "label '$label': letters, digits, . _ - only" >&2; return 2;; esac
  [ -e "$src" ] || { echo "fastag_install $label: $src not found" >&2; return 1; }
  case $src in
    *.tar.gz|*.tgz)
      s=$(sha256sum "$src" | cut -d' ' -f1)
      if [ -n "$want" ] && [ "$s" != "$want" ]; then echo "fastag_install $label: $src sha256 $s, expected $want" >&2; return 1; fi
      if [ -f "$p" ] && ! grep -q "^tarball_sha256 $s\$" "$p"; then
        echo "fastag_install $label: $ROOT/opt/$label holds another build ($p); use another LABEL" >&2; return 1; fi ;;
    *)
      if [ -f "$p" ] && ! grep -qxF "source $(readlink -f "$src")" "$p"; then
        echo "fastag_install $label: $ROOT/opt/$label holds another build ($p); use another LABEL" >&2; return 1; fi ;;
  esac
  if [ ! -x "$d/FASTag/FASTag" ]; then
    rm -rf "$d" "$d.partial"; mkdir -p "$d.partial"
    case $src in
      *.tar.gz|*.tgz) tar -xzf "$src" -C "$d.partial" ;;
      *) local w; w=$(readlink -f "$src"); [ -d "$w" ] || w=$(dirname "$w"); cp -a "$w" "$d.partial/FASTag" ;;
    esac
    mv "$d.partial" "$d"
    [ -x "$d/FASTag/FASTag" ] && [ -f "$d/FASTag/FASTag.bin" ] \
      || { echo "fastag_install $label: no FASTag/FASTag and FASTag.bin in $src" >&2; return 1; }
    {
      echo "label $label"
      echo "installed $(now) on $(hostname -s)"
      echo "source $(readlink -f "$src")"
      [ -n "$s" ] && echo "tarball_sha256 $s"
      [ -n "$want" ] && echo "tarball_expected $want (match)"
      echo "FASTag.bin_sha256 $(sha256sum "$d/FASTag/FASTag.bin" | cut -d' ' -f1)"
      echo "wrapper_sha256 $(sha256sum "$d/FASTag/FASTag" | cut -d' ' -f1)"
      echo "version $("$d/FASTag/FASTag" -help < /dev/null 2>&1 | grep -m1 '^Version' || echo unknown)"
    } > "$p"
  fi
  echo "$d/FASTag/FASTag"
}

# fastag_from_env: the build under test: LABEL plus FASTAG_TAR [FASTAG_SHA256] or FASTAG_BIN. Sets FT (the wrapper).
fastag_from_env() {
  : "${LABEL:?set LABEL, e.g. 1.23.0-rc-<sha8> for the CI artifact or 1.23.0 for the release}"
  if [ -n "${FASTAG_TAR:-}" ]; then FT=$(fastag_install "$LABEL" "$FASTAG_TAR" "${FASTAG_SHA256:-}") || exit 3
  elif [ -n "${FASTAG_BIN:-}" ]; then FT=$(fastag_install "$LABEL" "$FASTAG_BIN") || exit 3
  else echo "set FASTAG_TAR (tarball) or FASTAG_BIN (wrapper)" >&2; exit 2; fi
}

env_header() {
  echo "host $(hostname -s), $NCPU CPUs, $(lscpu | awk -F': *' '/Model name/{print $2; exit}'), kernel $(uname -r)"
  echo "THP $(cat /sys/kernel/mm/transparent_hugepage/enabled), $(ldd --version | head -1)"
  echo "load $(cat /proc/loadavg); $(free -g | awk '/^Mem/{print "memory GB: total "$2", used "$3", free "$4", cache "$6}')"
  echo "environment: $(env | grep -E '^(LD_|OMP|GOMP|KMP|MALLOC|GLIBC|FASTAG|OPENMS|OPENBLAS|LC_|TZ=)' | sort | tr '\n' ' ')"
}

exec 9>>"$LOCK"
busy_jiffies() { awk '/^cpu /{print $2+$3+$4+$7+$8+$9; exit}' /proc/stat; }
busy_cpus() { local b0 b1; b0=$(busy_jiffies); sleep 1; b1=$(busy_jiffies); awk -v d=$((b1 - b0)) 'BEGIN{printf "%.1f", d/100}'; }
quiet_ok() { # $1 busy CPUs
  awk -v q="$1" -v l="$QUIET" 'BEGIN{exit !(q < l)}' || return 1
  [ -z "$GATE_LOAD" ] && return 0
  awk -v l="$(cut -d' ' -f1 /proc/loadavg)" -v n="$NCPU" -v g="$GATE_LOAD" 'BEGIN{exit !((l / n) < g)}'
}
# lock_quiet: sets PRE_BUSY, PRE_WAITS, LOCK_WAIT_S (from the request to the start), LOCK_AT.
lock_quiet() {
  local t0 q w=0; t0=$(date +%s)
  flock 9
  while :; do
    q=$(busy_cpus)
    quiet_ok "$q" && break
    if [ $w -ge "$MAXWAIT" ]; then echo "$(now) node still busy ($q CPUs, load $(cut -d' ' -f1 /proc/loadavg)) after $w waits; running anyway" >&2; break; fi
    flock -u 9; sleep 30; w=$((w + 1)); flock 9
  done
  PRE_BUSY=$q PRE_WAITS=$w LOCK_WAIT_S=$(( $(date +%s) - t0 )) LOCK_AT=$(date +%T)
}
unlock() { flock -u 9; }

# timed DIR CMD...: CMD in DIR (stdin /dev/null, stdout DIR/out.log, stderr DIR/err.log, the lock's fd closed) under
# /usr/bin/time -v (DIR/time.txt). Sets R_RC, R_WALL (time -v, s), R_WALLNS (date around it, s), R_USER, R_SYS, R_RSS
# (kB), R_MINFLT, R_MAJFLT, R_VCS, R_ICS, R_FOREIGN (cores busy beyond the run: node busy CPU-s minus user+sys, / wall).
timed() {
  local d=$1; shift
  local b0 b1 t0 t1 f=$d/time.txt
  b0=$(busy_jiffies); t0=$(date +%s%N)
  ( cd "$d" && exec /usr/bin/time -v -o time.txt "$@" > out.log 2> err.log < /dev/null 9>&- )
  t1=$(date +%s%N); b1=$(busy_jiffies)
  R_RC=$(awk -F': ' '/Exit status/{print $NF; exit}' "$f"); R_RC=${R_RC:--1}
  grep -q 'Command terminated by signal' "$f" && R_RC="sig$(grep -m1 -o 'signal [0-9]*' "$f" | cut -d' ' -f2)"
  R_WALL=$(awk -F': ' '/Elapsed \(wall clock\)/{n=split($NF,a,":"); s=0; for(i=1;i<=n;i++) s=s*60+a[i]; printf "%.2f", s}' "$f")
  R_USER=$(awk -F': ' '/User time \(seconds\)/{print $NF}' "$f"); R_SYS=$(awk -F': ' '/System time \(seconds\)/{print $NF}' "$f")
  R_RSS=$(awk -F': ' '/Maximum resident set size/{print $NF}' "$f")
  R_MINFLT=$(awk -F': ' '/Minor \(reclaiming a frame\) page faults/{print $NF}' "$f")
  R_MAJFLT=$(awk -F': ' '/Major \(requiring I\/O\) page faults/{print $NF}' "$f")
  R_VCS=$(awk -F': ' '/Voluntary context switches/{print $NF}' "$f"); R_ICS=$(awk -F': ' '/Involuntary context switches/{print $NF}' "$f")
  R_WALLNS=$(awk -v ns=$((t1 - t0)) 'BEGIN{printf "%.4f", ns/1e9}')
  R_FOREIGN=$(awk -v b=$((b1 - b0)) -v u="${R_USER:-0}" -v s="${R_SYS:-0}" -v w="$R_WALLNS" 'BEGIN{printf "%.2f", (b/100 - u - s)/w}')
}
TIMING_COLS="wall_s\twall_ns\tuser_s\tsys_s\tmaxrss_kb\tminflt\tmajflt\tvcs\tics\tforeign_cores\trc"
timing_fields() { echo -e "$R_WALL\t$R_WALLNS\t$R_USER\t$R_SYS\t$R_RSS\t$R_MINFLT\t$R_MAJFLT\t$R_VCS\t$R_ICS\t$R_FOREIGN\t$R_RC"; }
# run_status: ok, or disturbed when the node was not quiet before (ran after MAXWAIT) or others used > DISTURB cores
run_status() {
  awk -v f="$R_FOREIGN" -v l="$DISTURB" -v q="$PRE_BUSY" -v Q="$QUIET" 'BEGIN{exit !(f > l || q >= Q)}' && echo disturbed || echo ok
}

# hash_input NAME FILE EXPECTED OUTFILE: sha256 under the lock (one core; also warms the page cache); stops on a mismatch
# (CHECK_INPUTS=0 only warns: for a dry test with stub inputs, never for a measurement)
CHECK_INPUTS=${CHECK_INPUTS:-1}
hash_input() {
  local name=$1 f=$2 want=$3 out=$4 s
  lock_quiet; s=$(sha256sum "$f" | cut -d' ' -f1); unlock
  echo -e "$s  $f" >> "$out"
  if [ -n "$want" ] && [ "$s" != "$want" ]; then
    echo "input $name: sha256 $s, expected $want" >&2
    [ "$CHECK_INPUTS" = 0 ] || { echo "stop" >&2; exit 4; }
  fi
}
