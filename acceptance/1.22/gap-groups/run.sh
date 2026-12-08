#!/bin/bash
# PREREG-gap-groups (acceptance/1.22), DRAFT: arms W0/W1 (600 ppm, without / with -gap_groups), D0/D1 (defaults),
# P0/P1 (defaults, FTMS controls) per runs.tsv, then score. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: the columns of ../extension-da-stop/runs.tsv (role heldout|control|pilot; pilot runs get W0/W1 only).
# INVALID in STATUS on an existing work dir, any FASTag exit other than 0, or invalid scoring input.
set -euo pipefail
BIN=$1; RUNS=$(cd "$(dirname "$2")" && pwd)/$(basename "$2"); W=$3; LANES=${4:-8}
HERE=$(cd "$(dirname "$0")" && pwd)
[ -e "$W" ] && { echo "work dir $W exists: use a new one" >&2; exit 1; }
mkdir -p "$W"
ST=$W/STATUS
invalid() { echo "INVALID: $*" >> "$ST"; exit 1; }
export OPENMS_TMPDIR=/dev/shm/$USER-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
export DOTNET_ROOT=${DOTNET_ROOT:-/ceph/ibmi/abi/oliver/opt/dotnet-8}
mkdir -p "$OPENMS_TMPDIR"
echo "start $(date '+%F %T %Z') $("$BIN" --version 2>&1 | head -1)" > "$ST"
{ sha256sum "$BIN" "$HERE/run.sh" "$HERE/score.py" "$HERE/../extension-da-stop/score.py" "$RUNS"
  tail -n +2 "$RUNS" | awk -F'\t' '{ print $4; print $6 }' | sort -u |
    while read -r f; do sha256sum "$f"; done; } > "$W/inputs.sha256" || invalid "an input file is missing"

tail -n +2 "$RUNS" | while IFS=$'\t' read -r run study role raw rest; do
  case $role in heldout) a="W0 W1 D0 D1" ;; pilot) a="W0 W1" ;; control) a="P0 P1" ;;
    *) echo "bad role $role" >&2; exit 1 ;; esac
  for arm in $a; do printf '%s\t%s\t%s\n' "$run" "$arm" "$raw"; done
done > "$W/jobs.tsv"

one() {
  IFS=$'\t' read -r run arm raw <<< "$1"
  local d=$W/$arm/$run o=(-max_tags 25)
  mkdir -p "$d"
  case $arm in W*) o+=(-uniform_tolerance -fragment_tolerance 600 -fragment_tolerance_unit ppm) ;; esac
  case $arm in *1) o+=(-gap_groups) ;; esac
  local rc=0
  ( cd "$d" && /usr/bin/time -f "%e %U %S %M" -o time.txt "$BIN" -in "$raw" -out "$d/tags.tsv" -census_out auto \
      -qc_out "$d/qc.tsv" "${o[@]}" -threads 16 -no_progress > run.out 2> run.err < /dev/null ) || rc=$?
  echo "$rc" > "$d/rc"
}
export -f one; export W BIN
tr '\n' '\0' < "$W/jobs.tsv" | xargs -0 -P "$LANES" -I{} bash -c 'one "$@"' _ {}
bad=$(awk -F'\t' '{ print $2 "/" $1 }' "$W/jobs.tsv" | while read -r p; do
        [ "$(cat "$W/$p/rc" 2>/dev/null)" = 0 ] || echo "$p"; done)
[ -z "$bad" ] || invalid "FASTag failed: $(echo $bad | head -c 400)"
echo "fastag done $(date '+%F %T %Z')" >> "$ST"
rc=0
python3 -I "$HERE/score.py" "$RUNS" "$W" "$W/result.json" > "$W/score.log" 2>&1 || rc=$?
[ $rc = 0 ] && [ -s "$W/result.json" ] || invalid "score.py exited $rc (score.log)"
echo "score rc 0 $(date '+%F %T %Z')" >> "$ST"
echo PREREG_DONE >> "$ST"
