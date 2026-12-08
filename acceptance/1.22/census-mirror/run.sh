#!/bin/bash
# PREREG-census-mirror-check (acceptance/1.22), DRAFT: OFF / ON (-census_mirror_check) per run of runs.tsv, then score.
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run stratum role(heldout|nofasta) raw truth_kind(tabb|ursgal) truth fasta label(none|TMT|iTRAQ)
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
{ sha256sum "$BIN" "$HERE/run.sh" "$HERE/score.py" "$RUNS"
  tail -n +2 "$RUNS" | awk -F'\t' '{ print $4; if ($6 != "-") print $6; print $7 }' | sort -u |
    while read -r f; do sha256sum "$f"; done; } > "$W/inputs.sha256" || invalid "an input file is missing"

tail -n +2 "$RUNS" | while IFS=$'\t' read -r run stratum role raw tk truth fasta label; do
  for arm in OFF ON; do printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$run" "$arm" "$role" "$raw" "$fasta" "$label"; done
done > "$W/jobs.tsv"

one() {
  IFS=$'\t' read -r run arm role raw fasta label <<< "$1"
  local d=$W/$arm/$run
  mkdir -p "$d"
  local o=(-census_out "$d/census.tsv" -census_summary_out "$d/census_summary.tsv" -census_score)
  case $label in
    none) ;;
    TMT) o+=(-fixed_modifications "Carbamidomethyl (C)" "TMT6plex (K)" "TMT6plex (N-term)") ;;
    iTRAQ) o+=(-fixed_modifications "Carbamidomethyl (C)" "iTRAQ4plex (K)" "iTRAQ4plex (N-term)") ;;
    *) echo 98 > "$d/rc"; return ;;
  esac
  [ "$role" = heldout ] && o+=(-fasta "$fasta" -extension 3 -recon_out "$d/recon.tsv" -shortlist_out "$d/shortlist.tsv")
  [ "$arm" = ON ] && o+=(-census_mirror_check)
  local rc=0
  ( cd "$d" && /usr/bin/time -f "%e %U %S %M" -o time.txt "$BIN" -in "$raw" -out "$d/tags.tsv" "${o[@]}" \
      -threads 16 -no_progress > run.out 2> run.err < /dev/null ) || rc=$?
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
