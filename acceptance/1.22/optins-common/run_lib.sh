# Shared runner of the five 1.21 opt-in preregistrations (acceptance/1.22), DRAFT. Sourced by ../<option>/run.sh,
# which defines jobs() (one line per job: <arm>\t<role>\t<run>\t<raw>\t<extra>) and one_job() (the FASTag options
# of a job into the array O; $D is the job directory). Rules:
# - absolute paths for the binary, manifest and work directory; a new work directory;
# - the freeze is enforced: when the option's FROZEN.sha256 exists (written at the freeze by ../optins-common/
#   freeze.py: binary bundle, species index, manifest, scripts, every truth file, MGF and FASTA), `sha256sum -c`
#   must pass before any job starts, and so must FROZEN-RAW.sha256 (the RAW hashes, a dated amendment after the
#   fetch) when it exists;
# - any failure (FASTag exit != 0, launcher error, scorer error) writes INVALID to STATUS; PREREG_DONE only after
#   result.json.
set -euo pipefail
abspath() { case $1 in /*) echo "$1" ;; *) echo "$PWD/$1" ;; esac; }
BIN=$(abspath "$1"); RUNS=$(abspath "$2"); W=$(abspath "$3"); LANES=${4:-8}
[ -e "$W" ] && { echo "work dir $W exists: use a new one" >&2; exit 1; }
mkdir -p "$W"
ST=$W/STATUS
invalid() { echo "INVALID: $*" >> "$ST"; exit 1; }
trap 'invalid "runner error at line $LINENO"' ERR
export OPENMS_TMPDIR=/dev/shm/$USER-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
# No __pycache__ beside the frozen scripts (a second run would hash a directory; dev dry run 2026-12-16).
export PYTHONDONTWRITEBYTECODE=1
export DOTNET_ROOT=${DOTNET_ROOT:-/ceph/ibmi/abi/oliver/opt/dotnet-8}
mkdir -p "$OPENMS_TMPDIR"
echo "start $(date '+%F %T %Z') $("$BIN" --version 2>&1 | head -1)" > "$ST"
if [ -f "$HERE/FROZEN.sha256" ]; then
  ( cd / && sha256sum -c --quiet "$HERE/FROZEN.sha256" ) > "$W/freeze-check.log" 2>&1 || invalid "frozen inputs changed"
  if [ -f "$HERE/FROZEN-RAW.sha256" ]; then
    ( cd / && sha256sum -c --quiet "$HERE/FROZEN-RAW.sha256" ) >> "$W/freeze-check.log" 2>&1 || invalid "RAW files changed"
  fi
  grep -q "  $RUNS\$" "$HERE/FROZEN.sha256" || invalid "$RUNS is not the frozen manifest"
  grep -q "  $BIN\$" "$HERE/FROZEN.sha256" || invalid "$BIN is not the frozen binary"
  echo "freeze verified" >> "$ST"
else
  echo "no FROZEN.sha256: a development dry run, not a preregistered run" >> "$ST"
fi
sha256sum "$BIN" "$RUNS" "$HERE"/*.sh "$HERE"/*.py "$HERE"/../optins-common/*.py "$HERE"/../optins-common/*.sh \
  > "$W/inputs.sha256"

run_all() {
  jobs > "$W/jobs.tsv"
  [ -s "$W/jobs.tsv" ] || invalid "no jobs"
  # Preflight: every RAW and every absolute path in the extra column ('|'-separated, e.g. fasta|label) exists before
  # any job starts (dev dry run 2026-12-16: a missing FASTA failed 22 jobs after the others had run).
  local arm role run raw extra p parts
  while IFS=$'\t' read -r arm role run raw extra; do
    [ -s "$raw" ] || invalid "missing RAW $raw"
    IFS='|' read -ra parts <<< "$extra"
    for p in "${parts[@]}"; do
      case $p in /*) [ -s "$p" ] || invalid "missing $p" ;; esac
    done
  done < "$W/jobs.tsv"
  echo "preflight: $(wc -l < "$W/jobs.tsv") jobs, inputs present" >> "$ST"
  export -f one_job run_job; export W BIN
  tr '\n' '\0' < "$W/jobs.tsv" | xargs -0 -P "$LANES" -I{} bash -c 'run_job "$@"' _ {} || true
  local bad
  bad=$(awk -F'\t' '{ print $1 "/" $2 "__" $3 }' "$W/jobs.tsv" | while read -r p; do
          [ "$(cat "$W/$p/rc" 2>/dev/null)" = 0 ] || echo "$p"; done)
  [ -z "$bad" ] || invalid "FASTag failed or did not run: $(echo $bad | head -c 400)"
  echo "fastag done $(date '+%F %T %Z')" >> "$ST"
  local rc=0
  python3 -I -B "$HERE/score.py" "$RUNS" "$W" "$W/result.json" > "$W/score.log" 2>&1 || rc=$?
  [ $rc = 0 ] && [ -s "$W/result.json" ] || invalid "score.py exited $rc (score.log)"
  echo "score rc 0 $(date '+%F %T %Z')" >> "$ST"
  trap - ERR
  echo PREREG_DONE >> "$ST"
}

run_job() {
  IFS=$'\t' read -r arm role run raw extra <<< "$1"
  D=$W/$arm/${role}__$run
  mkdir -p "$D"
  O=()
  one_job "$arm" "$role" "$run" "$raw" "$extra" || { echo 97 > "$D/rc"; return 0; }
  local rc=0
  ( cd "$D" && /usr/bin/time -f "%e %U %S %M" -o time.txt "$BIN" -in "$raw" -out "$D/tags.tsv" "${O[@]}" \
      -threads 16 -no_progress > run.out 2> run.err < /dev/null ) || rc=$?
  echo "$rc" > "$D/rc"
}
