#!/usr/bin/env bash
# openms-prebuilt.sh fetch | stage | upload DIR
#
# The prebuilt OpenMS installs of the deps release deps-openms-<OPENMS_REF, 8>.
# The trust anchor is the repository, not the release: PIN_FILE (default
# .github/env/openms-prebuilt.sha256) pins each install by its tree digest
# (det-tar.py digest), one line "<digest>  <cache key>". The release only
# carries the bytes.
#
#   fetch  (an OpenMS cache miss) needs a pin for KEY and a published
#          prerelease named deps-openms-<8 hex>; downloads KEY.tar.gz (or, the
#          same tree under its pre-recipe name, LEGACY.tar.gz), unpacks it in a
#          staging folder (det-tar.py extract: nothing outside openms-install/)
#          and keeps it only if its digest is the pin. Anything else: got=false
#          and a warning, and the job builds OpenMS from source.
#   stage  (main pushes) when the pin is this install's digest and the
#          release lacks KEY.tar.gz: writes openms-prebuilt/KEY.tar.gz for
#          job deps-openms (stage=true). Unpinned or different: the pin line
#          to add, stage=false.
#   upload (job deps-openms, main pushes) attaches DIR/<key>.tar.gz for each
#          pinned key the release lacks, creating the release as a prerelease
#          (never Latest) when there is none. Never replaces an asset: a
#          concurrent upload of the same name counts as done.
#
# Env: KEY, LEGACY (optional), OPENMS_REF, GITHUB_REPOSITORY, GH_TOKEN,
# GITHUB_OUTPUT; PREBUILT_TIMEOUT (seconds per download, default 900).
set -uo pipefail

MODE="${1:-}"
OUT="${GITHUB_OUTPUT:-/dev/stdout}"
PIN_FILE="${PIN_FILE:-$(dirname "$0")/../env/openms-prebuilt.sha256}"
DET="$(dirname "$0")/det-tar.py"
REPO="$GITHUB_REPOSITORY"
REL="deps-openms-${OPENMS_REF:0:8}"
PY=
for p in python3 python; do
  "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null && { PY=$p; break; }
done
[ -n "$PY" ] || { echo "::error::no Python 3"; exit 1; }
pin_of() { awk -v k="$1" '$2 == k { print $1; exit }' "$PIN_FILE" 2>/dev/null; }
has_asset() { gh api "repos/$REPO/releases/tags/$REL" --jq '.assets[].name' 2>/dev/null | grep -qxF "$1"; }
if [ "$MODE" != upload ]; then
  [[ "$KEY" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "::error::odd OpenMS key: $KEY"; exit 1; }
  pin=$(pin_of "$KEY")
fi

case "$MODE" in
fetch)
  miss() { echo "got=false" >> "$OUT"; echo "::warning::prebuilt OpenMS: $1 -- building it from source (about an hour)"; exit 0; }
  [[ "$pin" =~ ^[0-9a-f]{64}$ ]] || miss "$KEY is not pinned in $PIN_FILE"
  [[ "$REL" =~ ^deps-openms-[0-9a-f]{8}$ ]] || miss "odd deps release name $REL"
  # releases/tags/ never returns a draft; it must be a prerelease of that tag.
  st=$(gh api "repos/$REPO/releases/tags/$REL" --jq '"\(.prerelease) \(.draft) \(.tag_name)"' 2>/dev/null) \
    || miss "no release $REL"
  [ "$st" = "true false $REL" ] || miss "$REL is not a published prerelease ($st)"
  d="${RUNNER_TEMP:-/tmp}/openms-prebuilt"
  start=$(date +%s)
  for n in "$KEY" ${LEGACY:+"$LEGACY"}; do
    rm -rf "$d"; mkdir -p "$d"
    # perl's alarm outlives the exec: a stalled download is killed.
    perl -e 'alarm shift; exec @ARGV' "${PREBUILT_TIMEOUT:-900}" \
      gh release download "$REL" --repo "$REPO" -p "$n.tar.gz" -D "$d" 2>/dev/null || continue
    [ -s "$d/$n.tar.gz" ] || continue
    rm -rf openms-install
    if "$PY" "$DET" extract "$d/$n.tar.gz" . openms-install "$pin"; then
      rm -rf "$d"
      echo "got=true" >> "$OUT"
      echo "prebuilt OpenMS $n.tar.gz from $REL (digest $pin, pinned) in $(( $(date +%s) - start )) s" \
        | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
      exit 0
    fi
    rm -rf openms-install
    echo "::warning::$REL: $n.tar.gz is not the pinned install"
  done
  rm -rf "$d"
  miss "no pinned install $KEY in $REL"
  ;;
stage)
  dg=$("$PY" "$DET" digest openms-install) || { echo "::error::no digest of openms-install"; exit 1; }
  if [ -z "$pin" ]; then
    echo "::notice title=OpenMS install not pinned::add to $(basename "$PIN_FILE"): $dg  $KEY"
    echo "stage=false" >> "$OUT"; exit 0
  fi
  if [ "$pin" != "$dg" ]; then
    echo "::warning::this OpenMS install ($dg) is not the pinned one ($pin) for $KEY: not staged"
    echo "stage=false" >> "$OUT"; exit 0
  fi
  if has_asset "$KEY.tar.gz"; then
    echo "$REL has $KEY.tar.gz"; echo "stage=false" >> "$OUT"; exit 0
  fi
  mkdir -p openms-prebuilt
  "$PY" "$DET" create openms-install "openms-prebuilt/$KEY.tar.gz" || exit 1
  echo "stage=true" >> "$OUT"
  ;;
upload)
  shopt -s nullglob
  files=("${2:?usage: upload DIR}"/*.tar.gz)
  [ ${#files[@]} -gt 0 ] || { echo "nothing staged: the deps release has every pinned install"; exit 0; }
  [[ "$REL" =~ ^deps-openms-[0-9a-f]{8}$ ]] || { echo "::error::odd deps release name $REL"; exit 1; }
  if ! gh api "repos/$REPO/releases/tags/$REL" > /dev/null 2>&1; then
    gh release create "$REL" --repo "$REPO" --prerelease --latest=false --target "${GITHUB_SHA:?}" --title "$REL" \
      --notes "OpenMS $OPENMS_REF, built for FASTag's CI: one install per platform, toolchain and recipe, the actions/cache key as the file name. CI uses an archive only when its tree digest is pinned in .github/env/openms-prebuilt.sha256. Not a FASTag release." \
      || echo "release create failed (a concurrent job may have made it); checking"
  fi
  st=$(gh api "repos/$REPO/releases/tags/$REL" --jq '"\(.prerelease) \(.draft) \(.tag_name)"') || { echo "::error::no release $REL"; exit 1; }
  [ "$st" = "true false $REL" ] || { echo "::error::$REL is not a published prerelease ($st)"; exit 1; }
  for f in "${files[@]}"; do
    n=$(basename "$f"); k=${n%.tar.gz}
    [ -n "$(pin_of "$k")" ] || { echo "::warning::$n is not pinned: not uploaded"; continue; }
    if has_asset "$n"; then echo "$REL has $n"; continue; fi
    if gh release upload "$REL" "$f" --repo "$REPO"; then
      echo "- uploaded $n to $REL" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
    else
      has_asset "$n" || { echo "::error::could not upload $n to $REL"; exit 1; }
      echo "$REL has $n (uploaded concurrently)"
    fi
  done
  ;;
*)
  echo "usage: openms-prebuilt.sh fetch | stage | upload DIR" >&2; exit 2 ;;
esac
