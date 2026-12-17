#!/bin/bash
# PREREG-census-mirror-check (acceptance/1.22), DRAFT: OFF / ON (-census_mirror_check) per run of runs.tsv, then
# score.py. On dax (IBMI).
#   run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes=8]
# runs.tsv: run stratum role(heldout|nofasta) raw truth_kind(tabb|ursgal) truth fasta label(none|TMT|iTRAQ)
# Shared rules: ../optins-common/run_lib.sh
# Before any job, whichever run_lib.sh is beside this file (the old one only noted a missing freeze; the one of
# PR #376 refuses it unless OPTINS_DRY_RUN=1): without FROZEN.sha256 beside this file only a development dry run
# starts (CENSUS_MIRROR_DEV set; it exports OPTINS_DRY_RUN=1 for run_lib.sh), and never on a run of the held-out
# manifest runs.tsv or of reserves.tsv, nor on a run of a project group of the pool (draw.py groups: a PXD000865
# sub-project or the PXD037803 series DT_M2105) unless CENSUS_MIRROR_DEV_SIBLINGS (comma-separated run names)
# names that run; beside FROZEN.sha256, CENSUS_MIRROR_DEV is refused (the scorer refuses both again). A
# preregistered run re-draws and re-checks the truth before any job (r3e, below).
HERE=$(cd "$(dirname "$0")" && pwd)
[ $# -ge 3 ] || { echo "usage: run.sh <FASTag binary> <runs.tsv> <new work dir> [lanes]" >&2; exit 1; }
if [ -f "$HERE/FROZEN.sha256" ]; then
  [ -z "${CENSUS_MIRROR_DEV:-}" ] || { echo "CENSUS_MIRROR_DEV is refused once FROZEN.sha256 exists" >&2; exit 1; }
else
  [ -n "${CENSUS_MIRROR_DEV:-}" ] || { echo "no FROZEN.sha256 beside run.sh: a preregistered run needs the freeze" \
    "(PREREG section 8); a development dry run sets CENSUS_MIRROR_DEV" >&2; exit 1; }
  [ -f "$HERE/runs.tsv" ] && [ -f "$HERE/reserves.tsv" ] && [ -f "$2" ] || {
    echo "development dry run refused: needs $HERE/runs.tsv, $HERE/reserves.tsv and $2" >&2; exit 1; }
  held=$(awk -F'\t' 'FNR == 1 { f++; for (i = 1; i <= NF; i++) c[f, $i] = i; next }
                     f <= 2 { h[$c[f, "run"]] = 1; next }
                     ($c[f, "run"] in h) { print $c[f, "run"] }' "$HERE/runs.tsv" "$HERE/reserves.tsv" "$2" | sort -u)
  [ -z "$held" ] || { echo "development dry run refused, held-out or reserve runs in $2: $(echo $held | head -c 300)" >&2
                      exit 1; }
  groups=$(python3 -I -B "$HERE/draw.py" groups | tr '\n' ' ') && [ -n "${groups// /}" ] || {
    echo "development dry run refused: draw.py groups failed" >&2; exit 1; }
  sib=$(awk -F'\t' -v groups="$groups" -v allow=",${CENSUS_MIRROR_DEV_SIBLINGS:-}," '
          BEGIN { n = split(groups, g, " ") }
          FNR == 1 { for (i = 1; i <= NF; i++) c[$i] = i; next }
          { r = $c["run"]; for (k = 1; k <= n; k++) if (index(r, g[k]) == 1 && index(allow, "," r ",") == 0) print r }
        ' "$2" | sort -u)
  [ -z "$sib" ] || { echo "development dry run refused, runs of a project group of the pool in $2 (name each in" \
    "CENSUS_MIRROR_DEV_SIBLINGS to run it anyway): $(echo $sib | head -c 300)" >&2; exit 1; }
  export OPTINS_DRY_RUN=1
fi
. "$HERE/../optins-common/run_lib.sh"
# After the freeze tag only (r3e; the owner's PRIDE rule, extended 2026-12-17: script reads of author result files
# for eligibility and the draw move after the tag, their outputs hashed and checked by the runner). In a
# preregistered run, after run_lib.sh has verified FROZEN.sha256 and before any job: the frozen draw.py heldout and
# truthcheck.py run again on the truth tables; the run is INVALID unless the draw reproduces the frozen runs.tsv,
# reserves.tsv and draw.log byte for byte and the truth check exits 0. Their outputs stay in <work dir>/postfreeze/,
# hashed in <work dir>/postfreeze.sha256.
if [ -f "$HERE/FROZEN.sha256" ]; then
  RD=$(awk -F'\t' 'NR == 1 { for (i = 1; i <= NF; i++) c[$i] = i; next } { n = split($c["raw"], p, "/")
         d = substr($c["raw"], 1, length($c["raw"]) - length(p[n]) - 1); print d }' "$RUNS" | sort -u)
  [ -n "$RD" ] && [ "$(printf '%s\n' "$RD" | wc -l | tr -d ' ')" = 1 ] \
    || invalid "the manifest's RAWs are not in one directory"
  MD=$(dirname "$RUNS")
  mkdir "$W/postfreeze"
  python3 -I -B "$HERE/draw.py" heldout "$RD" "$W/postfreeze" > "$W/postfreeze/draw.out" 2>&1 \
    || invalid "draw.py heldout failed after the freeze (postfreeze/draw.out)"
  for f in runs.tsv reserves.tsv draw.log; do
    cmp -s "$W/postfreeze/$f" "$MD/$f" || invalid "the draw after the freeze does not reproduce the frozen $f"
  done
  python3 -I -B "$HERE/truthcheck.py" "$RUNS" > "$W/postfreeze/truthcheck.out" 2>&1 \
    || invalid "truthcheck.py failed after the freeze (postfreeze/truthcheck.out)"
  ( cd "$W/postfreeze" && sha256sum draw.out runs.tsv reserves.tsv draw.log truthcheck.out ) > "$W/postfreeze.sha256"
  echo "after the freeze: draw reproduced, truth check passed $(date '+%F %T %Z')" >> "$ST"
fi
jobs() {
  tail -n +2 "$RUNS" | while IFS=$'\t' read -r run stratum role raw tk truth fasta label; do
    for arm in OFF ON; do printf '%s\t%s\t%s\t%s\t%s|%s\n' "$arm" "$role" "$run" "$raw" "$fasta" "$label"; done
  done
}
one_job() {  # arm role run raw fasta|label -> O
  local arm=$1 role=$2 fasta=${5%%|*} label=${5##*|}
  O=(-census_out "$D/census.tsv" -census_summary_out "$D/census_summary.tsv" -census_score)
  case $label in
    none) ;;
    TMT) O+=(-fixed_modifications "Carbamidomethyl (C)" "TMT6plex (K)" "TMT6plex (N-term)") ;;
    iTRAQ) O+=(-fixed_modifications "Carbamidomethyl (C)" "iTRAQ4plex (K)" "iTRAQ4plex (N-term)") ;;
    *) return 1 ;;
  esac
  case $role in
    heldout) O+=(-fasta "$fasta" -extension 3 -recon_out "$D/recon.tsv" -shortlist_out "$D/shortlist.tsv") ;;
    nofasta) ;;
    *) return 1 ;;
  esac
  [ "$arm" = ON ] && O+=(-census_mirror_check)
  return 0
}
run_all
