# Shared runner of the five 1.21 opt-in preregistrations (acceptance/1.22), DRAFT. Sourced by ../<option>/run.sh,
# which defines jobs() (one line per job: <arm>\t<role>\t<run>\t<raw>\t<extra>) and one_job() (the FASTag options
# of a job into the array O; $D is the job directory). Rules:
# - absolute paths for the binary, manifest and work directory; a new work directory;
# - the freeze is enforced: when the option's FROZEN.sha256 exists (written at the freeze by ../optins-common/
#   freeze.py: binary bundle, species index, manifest, scripts, every truth file, MGF and FASTA), `sha256sum -c`
#   must pass before the binary is first run and before any job starts, and so must FROZEN-RAW.sha256 (the RAW
#   hashes, a dated amendment after the fetch) when it exists; the manifest and the binary must be listed in it
#   (literal, whole-path comparison);
# - without FROZEN.sha256 the run is refused (INVALID) unless OPTINS_DRY_RUN=1 marks it a development dry run;
#   with FROZEN.sha256 the variable changes nothing (the freeze is always checked);
# - Python runs isolated and writes no bytecode (python3 -I -B); only optins-common's *.py and *.sh are hashed;
# - any failure (FASTag exit != 0, launcher error, scorer error) writes INVALID to STATUS; PREREG_DONE only after
#   result.json.
# Two opt-ins, set by the option's run.sh before it sources this file (r1h of PREREG-extension-ppm-stop, 2026-12-18;
# an option that sets neither runs exactly as before, so a preregistration frozen earlier keeps its behaviour):
# - OPTINS_DOTNET_BUNDLED=1: DOTNET_ROOT is the .NET runtime inside the frozen bundle (<binary dir>/dotnet, which
#   freeze.py hashes with the bundle), and with FROZEN.sha256 every file under it must be listed there (the #374
#   verifier: the default below names a runtime outside FROZEN.sha256). r1i: the environment that could load or read
#   anything outside the frozen bundle is cleared (every FASTAG_*, LD_*, MALLOC_* and DOTNET_* variable but
#   DOTNET_ROOT; GLIBC_TUNABLES, OPENMS_THERMO_MANAGED_DIR, OPENMS_DATA_PATH, which the launcher sets itself) and
#   what is left of those families is written to STATUS;
# - OPTINS_POSTFREEZE_TAG=<tag> (with OPTINS_POSTFREEZE_ELIGIBILITY, read by postfreeze.py): the manifest is written
#   after the freeze tag by optins-common/postfreeze.py (the owner's PRIDE rule as extended 2026-12-17). With
#   FROZEN.sha256: the manifest must be <option dir>/runs.tsv and listed in postfreeze.sha256 (instead of
#   FROZEN.sha256), which must verify; `postfreeze.py check` must reproduce eligibility, draw and manifest from the
#   hashed author files and the amendment committed at HEAD; FROZEN-RAW.sha256 must exist and list exactly the raw
#   column of the manifest; every *.py and *.sh beside run.sh and in optins-common must be in FROZEN.sha256 (an
#   unlisted module would be imported); no tracked file there may differ from HEAD, and the commits after the tag may
#   change nothing there but the amendment files (postfreeze.py's outputs, postfreeze.sha256, raw-failures.tsv,
#   postfreeze-attempts.log, FROZEN-RAW.sha256); HEAD, the tag and that list go to STATUS. Else INVALID, before the
#   binary first runs (r1h; r1i the manifest path, RAW coverage, code listing and git checks).
set -euo pipefail
# Relative paths against the physical working directory (pwd -P), as freeze.py's os.path.abspath sees it.
abspath() { case $1 in /*) echo "$1" ;; *) echo "$(pwd -P)/$1" ;; esac; }
BIN=$(abspath "$1"); RUNS=$(abspath "$2"); W=$(abspath "$3"); LANES=${4:-8}
[ -e "$W" ] && { echo "work dir $W exists: use a new one" >&2; exit 1; }
mkdir -p "$W"
ST=$W/STATUS
invalid() { echo "INVALID: $*" >> "$ST"; exit 1; }
trap 'invalid "runner error at line $LINENO"' ERR
export OPENMS_TMPDIR=/dev/shm/$USER-tmp OPENBLAS_NUM_THREADS=1 OPENMS_DISABLE_UPDATE_CHECK=ON
# No __pycache__ beside the frozen scripts (a second run would hash a directory; dev dry run 2026-12-16): the scorer
# runs as python3 -I -B (-I ignores PYTHON* variables, so -B is what counts).
if [ "${OPTINS_DOTNET_BUNDLED:-}" = 1 ]; then
  DOTNET_ROOT=$(dirname "$BIN")/dotnet
  export DOTNET_ROOT
  for v in $(compgen -e); do
    case $v in
      DOTNET_ROOT) ;;
      FASTAG_*|LD_*|MALLOC_*|DOTNET_*) unset "$v" ;;
    esac
  done
  unset GLIBC_TUNABLES OPENMS_THERMO_MANAGED_DIR OPENMS_DATA_PATH
else
  export DOTNET_ROOT=${DOTNET_ROOT:-/ceph/ibmi/abi/oliver/opt/dotnet-8}
fi
mkdir -p "$OPENMS_TMPDIR"
echo "start $(date '+%F %T %Z')" > "$ST"
if [ "${OPTINS_DOTNET_BUNDLED:-}" = 1 ]; then
  [ -d "$DOTNET_ROOT" ] || invalid "OPTINS_DOTNET_BUNDLED: no $DOTNET_ROOT beside the binary"
  echo "dotnet: the bundle's, $DOTNET_ROOT" >> "$ST"
  echo "environment: $(env | LC_ALL=C sort | grep -E '^(FASTAG|OPENMS|DOTNET|LD|MALLOC|GLIBC)_' | tr '\n' ' ')" >> "$ST"
fi
# Is path $1 listed in the sha256sum file $2? The path is the text after the 64-hex hash and two spaces (column 67
# on), compared literally and whole (grep -qxF; no pipe, so pipefail cannot see a SIGPIPE of cut).
listed() { grep -qxF -- "$1" < <(cut -c67- "$2"); }
if [ -f "$HERE/FROZEN.sha256" ]; then
  ( cd / && sha256sum -c --quiet "$HERE/FROZEN.sha256" ) > "$W/freeze-check.log" 2>&1 || invalid "frozen inputs changed"
  if [ -f "$HERE/FROZEN-RAW.sha256" ]; then
    ( cd / && sha256sum -c --quiet "$HERE/FROZEN-RAW.sha256" ) >> "$W/freeze-check.log" 2>&1 || invalid "RAW files changed"
  fi
  if [ "${OPTINS_DOTNET_BUNDLED:-}" = 1 ]; then
    unlisted=$(find "$DOTNET_ROOT" \( -type f -o -type l \) | LC_ALL=C sort \
                 | LC_ALL=C comm -23 - <(cut -c67- "$HERE/FROZEN.sha256" | LC_ALL=C sort))
    [ -z "$unlisted" ] || invalid "files of $DOTNET_ROOT not in FROZEN.sha256: $(echo $unlisted | head -c 300)"
    echo "dotnet: all $(find "$DOTNET_ROOT" -type f | wc -l | tr -d ' ') files in FROZEN.sha256" >> "$ST"
  fi
  if [ -n "${OPTINS_POSTFREEZE_TAG:-}" ]; then
    HP=$(cd "$HERE" && pwd -P); CP=$(cd "$HERE/../optins-common" && pwd -P)
    [ "$RUNS" = "$HP/runs.tsv" ] || invalid "$RUNS is not $HP/runs.tsv, the post-tag manifest"
    [ -f "$HERE/postfreeze.sha256" ] || invalid "no postfreeze.sha256: the post-tag step (postfreeze.py write) has not run"
    ( cd / && sha256sum -c --quiet "$HERE/postfreeze.sha256" ) >> "$W/freeze-check.log" 2>&1 \
      || invalid "post-tag files changed (postfreeze.sha256)"
    listed "$RUNS" "$HERE/postfreeze.sha256" || invalid "$RUNS is not the post-tag manifest"
    [ -f "$HERE/FROZEN-RAW.sha256" ] || invalid "no FROZEN-RAW.sha256: the RAW hashes (freeze.py raws) are missing"
    [ "$(cut -c67- "$HERE/FROZEN-RAW.sha256" | LC_ALL=C sort)" = "$(tail -n +2 "$RUNS" | cut -f4 | LC_ALL=C sort -u)" ] \
      || invalid "FROZEN-RAW.sha256 does not list exactly the RAWs of $RUNS"
    unfrozen=$(find "$HP" "$CP" -maxdepth 1 \( -type f -o -type l \) \( -name '*.py' -o -name '*.sh' \) | LC_ALL=C sort \
                 | LC_ALL=C comm -23 - <(cut -c67- "$HERE/FROZEN.sha256" | LC_ALL=C sort))
    [ -z "$unfrozen" ] || invalid "code not in FROZEN.sha256: $(echo $unfrozen | head -c 300)"
    [ -z "$(git -C "$HP" status --porcelain --untracked-files=no -- "$HP" "$CP")" ] \
      || invalid "tracked files differ from HEAD (git status)"
    pre=$(git -C "$HP" rev-parse --show-prefix)
    changed=$(git -C "$HP" diff --name-only "$OPTINS_POSTFREEZE_TAG" HEAD -- "$HP" "$CP") \
      || invalid "no tag $OPTINS_POSTFREEZE_TAG in this checkout (git fetch --tags)"
    other=$(printf '%s\n' "$changed" | grep -vxF -e '' \
              $(for f in eligibility.tsv drawn.tsv runs.tsv draw.log postfreeze.sha256 raw-failures.tsv \
                         postfreeze-attempts.log FROZEN-RAW.sha256; do printf -- '-e %s%s ' "$pre" "$f"; done) || true)
    echo "git: HEAD $(git -C "$HP" rev-parse HEAD), tag $OPTINS_POSTFREEZE_TAG $(git -C "$HP" rev-parse "$OPTINS_POSTFREEZE_TAG^{commit}"); changed since the tag here: $(echo $changed)" >> "$ST"
    [ -z "$other" ] || invalid "changed since the tag, not an amendment file: $(echo $other | head -c 300)"
    python3 -I -B "$CP/postfreeze.py" check "$HERE" "$W/postfreeze" > "$W/postfreeze.log" 2>&1 \
      || invalid "the post-tag step does not reproduce (postfreeze.log)"
    echo "post-tag step reproduced (tag $OPTINS_POSTFREEZE_TAG; $W/postfreeze)" >> "$ST"
    echo "post-tag: $(tail -n 1 "$W/postfreeze.log")" >> "$ST"
  else
    listed "$RUNS" "$HERE/FROZEN.sha256" || invalid "$RUNS is not the frozen manifest"
  fi
  listed "$BIN" "$HERE/FROZEN.sha256" || invalid "$BIN is not the frozen binary"
  echo "freeze verified" >> "$ST"
elif [ "${OPTINS_DRY_RUN:-}" = 1 ]; then
  echo "no FROZEN.sha256, OPTINS_DRY_RUN=1: a development dry run, not a preregistered run" >> "$ST"
else
  invalid "no FROZEN.sha256: a preregistered run needs the freeze (OPTINS_DRY_RUN=1 marks a development dry run)"
fi
# The binary runs for the first time only after the freeze check.
echo "binary $("$BIN" --version 2>&1 | head -1)" >> "$ST"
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
