#!/usr/bin/env bash
# glibc builds: the 64 MiB heap pad and 32 MiB mmap threshold (src/FASTag.cpp,
# after the '-threads 0' block) are set only at more than one thread on mzML
# or mzPeak input, and not when the user tuned glibc's malloc. FASTAG_TIMING
# prints "FASTAG_ALLOC heap_pad=..." when they are set. Tags are the same
# either way, and -probe_input still ignores a stray -in (the pad reads -in
# before the mode dispatch, unchecked).
#
#   heap_pad_test.sh <FASTag> <fixture.mzML>
#
# Registered on Linux only. Exits 77 (ctest SKIP) when the binary cannot start
# or the C library is not glibc.
set -u
BIN="$1"
MZ="$2"
fail() { echo "FAIL: $*" >&2; exit 1; }
if ! "$BIN" --help >/dev/null 2>&1; then
  echo "SKIP: binary cannot initialize (OpenMS share data unreachable?)" >&2
  exit 77
fi
getconf GNU_LIBC_VERSION >/dev/null 2>&1 || { echo "SKIP: not glibc" >&2; exit 77; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/fastag-heap-pad-test.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT

# run <name> <expect: on|off> <threads> [VAR=value ...]
run() {
  local name="$1" expect="$2" t="$3"; shift 3
  env -u GLIBC_TUNABLES -u MALLOC_TOP_PAD_ -u MALLOC_MMAP_THRESHOLD_ -u MALLOC_TRIM_THRESHOLD_ \
    FASTAG_TIMING=1 "$@" "$BIN" -in "$MZ" -out "$TMP/$name.tsv" -threads "$t" </dev/null >"$TMP/$name.log" 2>&1 \
    || { cat "$TMP/$name.log" >&2; fail "$name: exited $?"; }
  if grep -q "^FASTAG_ALLOC heap_pad=64MiB mmap_threshold=32MiB$" "$TMP/$name.log"; then
    [ "$expect" = on ] || fail "$name: pad set, expected not"
  else
    [ "$expect" = off ] || { grep FASTAG_ "$TMP/$name.log" >&2; fail "$name: pad not set, expected it"; }
  fi
  cmp -s "$TMP/t1.tsv" "$TMP/$name.tsv" || fail "$name: tags differ from -threads 1"
}
run t1 off 1
[ "$(grep -c . "$TMP/t1.tsv")" -gt 1 ] || fail "-threads 1 wrote no tags; the comparisons would prove nothing"
run t2 on 2
run unrelated_tunable on 2 GLIBC_TUNABLES=glibc.pthread.rseq=1
run malloc_tunable off 2 GLIBC_TUNABLES=glibc.malloc.perturb=0
run top_pad_env off 2 MALLOC_TOP_PAD_=131072
run mmap_threshold_env off 2 MALLOC_MMAP_THRESHOLD_=1048576
run trim_threshold_env off 2 MALLOC_TRIM_THRESHOLD_=1048576

"$BIN" -probe_input "$MZ" -in "$TMP/missing.mzML" -threads 2 </dev/null >"$TMP/probe.out" 2>&1 \
  || { cat "$TMP/probe.out" >&2; fail "-probe_input with a missing -in exited $? (the pad must not check -in)"; }
echo "heap_pad_test: pad set only where expected (7 runs, tags identical); -probe_input ignores a missing -in"
