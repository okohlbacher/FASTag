#!/usr/bin/env bash
# studio-preflight.sh: replay ci.yml's macOS jobs on the Studio over ssh,
# outside the runner, before a CI round trip (doc/CI.md, "The Studio
# preflight").
#
#   tools/studio-preflight.sh start [--ref REF] [--keep-going] [--openms-source] [--skip-netprobe]   # prints the run's id
#   tools/studio-preflight.sh netprobe      # Apple through NSURLSession on the Studio; exit 0 reachable, 1 not
#   tools/studio-preflight.sh status [ID]   # summary; exit 0 PASS, 1 FAIL, 3 still running
#   tools/studio-preflight.sh wait [ID]     # status every minute until it ends
#   tools/studio-preflight.sh fetch ID DIR  # summary, logs and step summary into DIR
#   tools/studio-preflight.sh clean ID      # moves the run to the Studio's to-delete folder
#
# It runs the steps of build-macos and test-macos as ci.yml has them at REF
# (default HEAD; a committed tree, `git archive`): the conda env from
# .github/env/openms.yml, OpenMS (the preflight's own cache, a pinned
# prebuilt, or the source build with the workflow's recipe and toolchain
# file), configure/build/ctest, the bundle, the minos and architecture
# checks, actions/cache's tar+zstdmt round trip, signing with a throwaway
# self-signed identity in a job keychain (the account's keychains are
# checked to be untouched), and the desktop app and its dmg. No GitHub
# (beyond public downloads) and no secrets. Notarization and stapling need
# Apple and the real certificate: not covered. Reaching Apple is: `start`
# first runs the network probe (.github/scripts/apple-netprobe.sh, the step
# that also runs before signing in ci.yml's studio jobs) over ssh and stops
# when NSURLSession cannot reach Apple (2026-12-05: down for 2.5 h while curl
# worked); --skip-netprobe skips that check (the replayed step still runs).
#
# Refuses to start while either of the Studio's FASTag runners has a job. Needs ssh to
# the Studio (STUDIO, default oliver@100.94.67.26), and here git, gh (the
# busy check; without it the hook log decides) and python3 with PyYAML.
set -euo pipefail
STUDIO=${STUDIO:-oliver@100.94.67.26}
PFDIR='gh-runners/FASTag-preflight.noindex'
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=25 "$STUDIO")
die() { echo "studio-preflight: $*" >&2; exit 2; }

busy() {
  # 0 = a FASTag job runs on the Studio now, on either runner (or we cannot
  # tell), 1 = idle.
  local b
  if b=$(gh api repos/okohlbacher/FASTag/actions/runners --jq '[.runners[] | select(.name == "mac-studio" or .name == "mac-studio-test") | .busy] | if length == 0 then "" else (any | tostring) end' 2>/dev/null) \
     && [ -n "$b" ]; then
    [ "$b" = true ]; return
  fi
  # The hook logs: the last job-started without its job-completed.
  local last d
  for d in FASTag.noindex FASTag-test.noindex; do
    last=$("${SSH[@]}" "f=~/gh-runners/$d/_diag/hooks.log; [ -f \$f ] || exit 0; grep -E 'job-(started|completed)' \$f | grep -v DENIED | tail -1") || return 0
    case "$last" in *job-started*) return 0 ;; esac
  done
  return 1
}

# The network probe on the Studio, over ssh (the script on stdin; seconds, no secrets).
netprobe() {
  local t=${NETPROBE_TIMEOUT:-30}
  [[ "$t" =~ ^[1-9][0-9]*$ ]] || die "NETPROBE_TIMEOUT must be whole seconds, not '$t'"
  "${SSH[@]}" "NETPROBE_TIMEOUT=$t bash -s" < "$ROOT/.github/scripts/apple-netprobe.sh"
}

latest() { "${SSH[@]}" "ls -1t ~/$PFDIR/runs 2>/dev/null | head -1"; }
valid_id() { [[ "$1" =~ ^[0-9]{8}T[0-9]{6}Z-[0-9a-f]{8}$ ]] || die "odd run id '$1'"; }

cmd=${1:-}; shift || true
case "$cmd" in
start)
  REF=HEAD KEEP=false SRC=false PROBE=true
  while [ $# -gt 0 ]; do
    case "$1" in
      --ref) REF=$2; shift 2 ;;
      --keep-going) KEEP=true; shift ;;
      --openms-source) SRC=true; shift ;;
      --skip-netprobe) PROBE=false; shift ;;
      *) die "unknown option $1" ;;
    esac
  done
  cd "$ROOT"
  SHA=$(git rev-parse --verify "$REF^{commit}") || die "no commit $REF"
  if busy; then die "a FASTag runner on the Studio has a job (or its state is unknown): not now"; fi
  if [ "$PROBE" = true ]; then
    netprobe || die "the Studio cannot reach Apple through NSURLSession (above): its signing and notarization would time out. Wait and retry, or pass --skip-netprobe"
  fi
  python3 -c 'import yaml' 2>/dev/null || die "python3 needs PyYAML (pip install pyyaml)"
  STAMP=$(date -u +%Y%m%dT%H%M%SZ)-${SHA:0:8}
  RUN="$PFDIR/runs/$STAMP"
  VER=$(git show "$SHA:CMakeLists.txt" | sed -n 's/^project(FASTag VERSION \([0-9.]*\).*/\1/p')
  TMPD=$(mktemp -d)
  trap 'rm -rf "$TMPD"' EXIT
  git show "$SHA:.github/workflows/ci.yml" > "$TMPD/ci.yml"
  python3 "$HERE/studio-preflight/plan.py" "$TMPD/ci.yml" "$STAMP" "$SHA" "$VER" > "$TMPD/plan.json"
  python3 - "$TMPD/plan.json" "$KEEP" "$SRC" <<'PY'
import json, sys
p = json.load(open(sys.argv[1])); p["keep_going"] = sys.argv[2] == "true"; p["openms_source"] = sys.argv[3] == "true"
json.dump(p, open(sys.argv[1], "w"))
PY
  "${SSH[@]}" "mkdir -p ~/$PFDIR/runs ~/$PFDIR/cache && mkdir ~/$RUN && mkdir ~/$RUN/ws" || die "cannot create ~/$RUN (exists?)"
  git archive --format=tar "$SHA" | "${SSH[@]}" "tar -xf - -C ~/$RUN/ws"
  for f in "$TMPD/plan.json" "$HERE/studio-preflight/driver.py" "$HERE/studio-preflight/remote.sh"; do
    "${SSH[@]}" "cat > ~/$RUN/$(basename "$f")" < "$f"
  done
  "${SSH[@]}" "cd ~/$RUN && nohup bash remote.sh \"\$HOME/$RUN\" > preflight.log 2>&1 < /dev/null &"
  echo "$STAMP"
  echo "studio-preflight: started $STAMP ($SHA) on $STUDIO; tools/studio-preflight.sh status $STAMP" >&2
  ;;
status|wait)
  ID=${1:-$(latest)}
  [ -n "$ID" ] || die "no preflight run on the Studio"
  valid_id "$ID"
  while :; do
    out=$("${SSH[@]}" "cd ~/$PFDIR/runs/$ID 2>/dev/null || exit 9
      cat summary.tsv 2>/dev/null; echo '@@'; cat result 2>/dev/null; echo '@@'; cat finished 2>/dev/null; tail -3 driver.log 2>/dev/null") \
      || die "no run $ID"
    sum=${out%%@@*}; rest=${out#*@@}; res=$(echo "${rest%%@@*}" | tr -d '[:space:]'); fin=${rest#*@@}
    if [ "$cmd" = status ] || [ -n "$res" ] || [ -n "$(echo "$fin" | grep finished)" ]; then
      printf '%s\n' "$sum" | awk -F'\t' 'NF >= 3 && $3 != "skip" { printf "%-14s %-5s %6ss  %s%s\n", $1, $3, $4, $2, ($5 != "" ? "  [" $5 "]" : "") }'
      echo "$fin" | grep -E 'NOTE|finished' || true
      case "$res" in
        PASS) echo "RESULT: PASS ($ID)"; exit 0 ;;
        FAIL) echo "RESULT: FAIL ($ID)"; exit 1 ;;
      esac
      if echo "$fin" | grep -q finished; then echo "RESULT: driver ended without a result ($ID)"; exit 1; fi
      [ "$cmd" = status ] && { echo "RUNNING ($ID)"; exit 3; }
    fi
    sleep 60
  done
  ;;
netprobe)
  netprobe
  ;;
fetch)
  ID=${1:?usage: fetch ID DIR}; DEST=${2:?usage: fetch ID DIR}
  valid_id "$ID"
  mkdir -p "$DEST"
  "${SSH[@]}" "cd ~/$PFDIR/runs/$ID && tar -cf - summary.tsv result driver.log preflight.log step-summary.md logs 2>/dev/null" | tar -xf - -C "$DEST"
  echo "$DEST"
  ;;
clean)
  ID=${1:?usage: clean ID}
  valid_id "$ID"
  # Never deleted here: moved to a dated to-delete folder beside the runs.
  D=".to-delete-$(date -v+12d +%F 2>/dev/null || date -d '+12 days' +%F)-preflight"
  "${SSH[@]}" "cd ~/$PFDIR && { [ -e 'runs/$ID/finished' ] || { echo 'runs/$ID is still running (no finished file): not moved' >&2; exit 1; }; } \
    && mkdir -p '$D' && mv 'runs/$ID' '$D/' && echo moved runs/$ID to ~/$PFDIR/$D/"
  ;;
*)
  sed -n '2,30p' "$0"; exit 2 ;;
esac
