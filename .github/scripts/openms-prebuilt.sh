#!/usr/bin/env bash
# openms-prebuilt.sh check | fetch | stage | upload DIR
#
# The prebuilt OpenMS installs of the deps release deps-openms-<OPENMS_REF, 8>.
# The trust anchor is the repository, not the release: PIN_FILE (default
# .github/env/openms-prebuilt.sha256) pins each install by its tree digest
# (det-tar.py digest), one line "<digest>  <cache key>". The release only
# carries the bytes.
#
#   check  (after the cache restore) a restored ./openms-install is kept only
#          when its digest is KEY's pin (ok=true); unpinned, another digest or
#          nothing restored: it is removed (ok=false), and the job fetches the
#          pinned prebuilt or builds from source. A cache entry is thus never
#          trusted for itself, whoever wrote it.
#   fetch  (no pinned install restored) needs a pin for KEY and a published
#          prerelease named deps-openms-<8 hex>; downloads KEY.tar.gz (or, the
#          same tree under its pre-recipe name, LEGACY.tar.gz), unpacks it in a
#          staging folder (det-tar.py extract: nothing outside openms-install/)
#          and keeps it only if its digest is the pin. Anything else: got=false
#          and a warning, and the job builds OpenMS from source.
#   stage  (main pushes, or the main-only dependency dispatch) when the pin is
#          this install's digest and the release lacks KEY.tar.gz: writes
#          openms-prebuilt/KEY.tar.gz for job deps-openms (stage=true). Unpinned
#          or different: the pin line to add, stage=false. With
#          PREBUILT_ALLOW_UNPINNED=1, an unpinned install is staged with
#          digests-<key>.sha256 for review; bytes alone never authorize its use.
#   saved  (main pushes, after "Save OpenMS") the cache entry KEY must exist
#          in main's scope, non-empty, within SAVED_WAIT seconds (default
#          1200: the other job of the leg may be uploading the same key). A
#          save that failed (actions/cache only warns: a missing zstd or
#          zstdmt, a full cache, a network error) is an error here, not a
#          green main run that leaves every later job building OpenMS.
#   upload (job deps-openms, main pushes or the main-only dependency dispatch)
#          attaches DIR/<key>.tar.gz for each pinned key the release lacks,
#          creating the release as a prerelease (never Latest) when there is
#          none. PREBUILT_ALLOW_UNPINNED=1 permits the first, not-yet-pinned
#          archives; only that dispatch sets it. An asset counts only when its
#          state is "uploaded" and its size non-zero; a broken one (an
#          interrupted upload leaves a "starter" asset) is deleted and the
#          file uploaded again. A complete asset is never replaced: a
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
ALLOW=${PREBUILT_ALLOW_UNPINNED:-0}
[[ "$ALLOW" =~ ^[01]$ ]] || { echo "::error::PREBUILT_ALLOW_UNPINNED must be 0 or 1"; exit 1; }
PY=
for p in python3 python; do
  "$p" -c 'import sys; sys.exit(sys.version_info < (3, 8))' 2>/dev/null && { PY=$p; break; }
done
[ -n "$PY" ] || { echo "::error::no Python 3"; exit 1; }
pin_of() { awk -v k="$1" '$2 == k { print $1; exit }' "$PIN_FILE" 2>/dev/null; }
PB_ERR=$(mktemp); trap 'rm -f "$PB_ERR"' EXIT
# ghr ARGS...: a gh api read, three tries (PREBUILT_API_SLEEP*i s apart, default 5). rc 0 (the answer on stdout),
# 4 (HTTP 404: absent) or 1 (unknown: gh's last line in $PB_ERR). An API error is never "absent": that built
# OpenMS from source for an hour, and in a release candidate the build then differs from the test's install.
ghr() {
  local i o
  for i in 1 2 3; do
    if o=$(gh api "$@" 2> "$PB_ERR"); then printf '%s\n' "$o"; return 0; fi
    grep -q 'HTTP 404' "$PB_ERR" && return 4
    [ "$i" = 3 ] || sleep $((i * ${PREBUILT_API_SLEEP:-5}))
  done
  return 1
}
unknown() { echo "::error::prebuilt OpenMS: $1: unknown (GitHub API: $(tail -1 "$PB_ERR" 2>/dev/null)), not absent; re-run this job"; exit 1; }
# asset NAME: "ok <id>", "broken <id>", "none" or "unknown" (the API failed; all pages, one array).
# RID: the release's id once a read confirmed it (fetch, upload): then a later 404 of the tag (a lagging replica) is
# not "no release".
RID=""
asset() {
  local rid=$RID a rc=0
  [ -n "$rid" ] || rid=$(ghr "repos/$REPO/releases/tags/$REL" --jq .id) || rc=$?
  [ "$rc" = 4 ] && { echo none; return; }
  [ "$rc" = 0 ] && [[ "$rid" =~ ^[0-9]+$ ]] || { echo unknown; return; }
  a=$(ghr "repos/$REPO/releases/$rid/assets?per_page=100" --paginate) || { echo unknown; return; }
  a=$(jq -ers --arg n "$1" 'if length == 0 or any(.[]; type != "array") then error("not an asset list") else
        [add | .[] | select(.name == $n)][0] | if . == null then "none"
          else "\(if .state == "uploaded" and .size > 0 then "ok" else "broken" end) \(.id)" end end' <<< "$a") \
    || { echo "not an asset list" > "$PB_ERR"; echo unknown; return; }
  echo "$a"
}
has_asset() { [ "$(asset "$1" | cut -d' ' -f1)" = ok ]; }
# Removes ./openms-install and makes sure it is gone: a source build installs
# into the same prefix, and files of a rejected install that survived (a
# permission or filesystem error) would end up in it (review finding 15).
drop_install() {
  rm -rf openms-install
  [ ! -e openms-install ] && [ ! -L openms-install ] || { echo "::error::could not remove the rejected openms-install: $(ls -ld openms-install)"; exit 1; }
}
if [ "$MODE" != upload ]; then
  [[ "$KEY" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "::error::odd OpenMS key: $KEY"; exit 1; }
  pin=$(pin_of "$KEY")
fi

case "$MODE" in
check)
  if [ ! -d openms-install ]; then echo "ok=false" >> "$OUT"; echo "no OpenMS install restored"; exit 0; fi
  dg=$("$PY" "$DET" digest openms-install) || dg=""
  if [[ "$pin" =~ ^[0-9a-f]{64}$ ]] && [ "$dg" = "$pin" ]; then
    echo "ok=true" >> "$OUT"; echo "restored OpenMS install $KEY is the pinned one ($dg)"; exit 0
  fi
  drop_install
  echo "ok=false" >> "$OUT"
  echo "::warning::the restored OpenMS install ($dg) is not pinned for $KEY (pin: ${pin:-none}): discarded"
  ;;
fetch)
  miss() { echo "got=false" >> "$OUT"; echo "::warning::prebuilt OpenMS: $1 -- building it from source (about an hour)"; exit 0; }
  [[ "$pin" =~ ^[0-9a-f]{64}$ ]] || miss "$KEY is not pinned in $PIN_FILE"
  [[ "$REL" =~ ^deps-openms-[0-9a-f]{8}$ ]] || miss "odd deps release name $REL"
  # releases/tags/ never returns a draft; it must be a prerelease of that tag.
  rc=0; st=$(ghr "repos/$REPO/releases/tags/$REL" --jq '"\(.prerelease) \(.draft) \(.tag_name) \(.id)"') || rc=$?
  [ "$rc" != 4 ] || miss "no release $REL"
  [ "$rc" = 0 ] || unknown "the release $REL could not be read"
  # An odd 200 body (no booleans, no id) is not "not a prerelease".
  [[ "$st" =~ ^(true|false)\ (true|false)\ [^\ ]+\ [0-9]+$ ]] || { echo "odd answer: '$st'" > "$PB_ERR"; unknown "the release $REL gave an odd answer"; }
  RID=${st##* }; st=${st% *}
  [ "$st" = "true false $REL" ] || miss "$REL is not a published prerelease ($st)"
  d="${RUNNER_TEMP:-/tmp}/openms-prebuilt"
  start=$(date +%s)
  for n in "$KEY" ${LEGACY:+"$LEGACY"}; do
    a=$(asset "$n.tar.gz")
    case "${a%% *}" in
      ok) ;;
      unknown) unknown "the assets of $REL could not be listed" ;;
      *) continue ;;
    esac
    # Two tries; perl's alarm outlives the exec: a stalled download is killed. A listed, complete asset that cannot
    # be downloaded is an error (re-run), not a source build.
    got_it=""
    for t in 1 2; do
      rm -rf "$d"; mkdir -p "$d"
      if perl -e 'alarm shift; exec @ARGV' "${PREBUILT_TIMEOUT:-900}" \
           gh release download "$REL" --repo "$REPO" -p "$n.tar.gz" -D "$d" 2> "$PB_ERR" && [ -s "$d/$n.tar.gz" ]; then
        got_it=1; break
      fi
      echo "::warning::$REL: download of $n.tar.gz failed (try $t of 2): $(tail -1 "$PB_ERR" 2>/dev/null)"
    done
    [ -n "$got_it" ] || unknown "$n.tar.gz is listed in $REL but could not be downloaded"
    drop_install
    if "$PY" "$DET" extract "$d/$n.tar.gz" . openms-install "$pin"; then
      rm -rf "$d"
      echo "got=true" >> "$OUT"
      echo "prebuilt OpenMS $n.tar.gz from $REL (digest $pin, pinned) in $(( $(date +%s) - start )) s" \
        | tee -a "${GITHUB_STEP_SUMMARY:-/dev/null}"
      exit 0
    fi
    drop_install
    echo "::warning::$REL: $n.tar.gz is not the pinned install"
  done
  rm -rf "$d"
  miss "no pinned install $KEY in $REL"
  ;;
stage)
  dg=$("$PY" "$DET" digest openms-install) || { echo "::error::no digest of openms-install"; exit 1; }
  if [ -z "$pin" ] && [ "$ALLOW" != 1 ]; then
    echo "::notice title=OpenMS install not pinned::add to $(basename "$PIN_FILE"): $dg  $KEY"
    echo "stage=false" >> "$OUT"; exit 0
  fi
  if [ -n "$pin" ] && [ "$pin" != "$dg" ]; then
    echo "::warning::this OpenMS install ($dg) is not the pinned one ($pin) for $KEY: not staged"
    echo "stage=false" >> "$OUT"; exit 0
  fi
  if has_asset "$KEY.tar.gz"; then
    echo "$REL has $KEY.tar.gz"; echo "stage=false" >> "$OUT"; exit 0
  fi
  mkdir -p openms-prebuilt
  printf '%s  %s\n' "$dg" "$KEY" > "openms-prebuilt/digests-$KEY.sha256"
  [ -n "$pin" ] || echo "::notice title=Unverified OpenMS dependency::review and pin $dg  $KEY before CI uses this install"
  "$PY" "$DET" create openms-install "openms-prebuilt/$KEY.tar.gz" || exit 1
  echo "stage=true" >> "$OUT"
  ;;
upload)
  shopt -s nullglob
  files=("${2:?usage: upload DIR}"/*.tar.gz)
  [ ${#files[@]} -gt 0 ] || { echo "nothing staged: the deps release has every pinned install"; exit 0; }
  if [ "$ALLOW" != 1 ]; then
    pinned=0
    for f in "${files[@]}"; do
      k=$(basename "$f" .tar.gz)
      [ -n "$(pin_of "$k")" ] && { pinned=1; break; }
    done
    [ "$pinned" = 1 ] || { echo "nothing pinned: no dependency release is created or changed"; exit 0; }
  fi
  [[ "$REL" =~ ^deps-openms-[0-9a-f]{8}$ ]] || { echo "::error::odd deps release name $REL"; exit 1; }
  rc=0; ghr "repos/$REPO/releases/tags/$REL" > /dev/null || rc=$?
  [ "$rc" = 0 ] || [ "$rc" = 4 ] || unknown "the release $REL could not be read (not creating it)"
  if [ "$rc" = 4 ]; then
    gh release create "$REL" --repo "$REPO" --prerelease --latest=false --target "${GITHUB_SHA:?}" --title "$REL" \
      --notes "OpenMS $OPENMS_REF, built for FASTag's CI: one install per platform, toolchain and recipe, the actions/cache key as the file name. CI uses an archive only when its tree digest is pinned in .github/env/openms-prebuilt.sha256. Not a FASTag release." \
      || echo "release create failed (a concurrent job may have made it); checking"
  fi
  st=$(ghr "repos/$REPO/releases/tags/$REL" --jq '"\(.prerelease) \(.draft) \(.tag_name) \(.id)"') || unknown "the release $REL could not be read"
  [[ "$st" =~ ^(true|false)\ (true|false)\ [^\ ]+\ [0-9]+$ ]] || { echo "odd answer: '$st'" > "$PB_ERR"; unknown "the release $REL gave an odd answer"; }
  RID=${st##* }; st=${st% *}
  [ "$st" = "true false $REL" ] || { echo "::error::$REL is not a published prerelease ($st)"; exit 1; }
  for f in "${files[@]}"; do
    n=$(basename "$f"); k=${n%.tar.gz}
    [ -n "$(pin_of "$k")" ] || [ "$ALLOW" = 1 ] || { echo "::warning::$n is not pinned: not uploaded"; continue; }
    read -r state aid <<< "$(asset "$n")"
    [ "$state" != unknown ] || unknown "the assets of $REL could not be listed"
    if [ "$state" = ok ]; then echo "$REL has $n"; continue; fi
    if [ "$state" = broken ]; then
      echo "::warning::$REL: $n is an incomplete asset ($aid): deleting it and uploading again"
      gh api -X DELETE "repos/$REPO/releases/assets/$aid" > /dev/null || true
    fi
    up=0; gh release upload "$REL" "$f" --repo "$REPO" || up=$?
    a=$(asset "$n"); a=${a%% *}
    [ "$a" != unknown ] || unknown "$n: whether the upload to $REL landed"
    if [ "$a" = ok ] && [ "$up" = 0 ]; then echo "- uploaded $n to $REL" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
    elif [ "$a" = ok ]; then echo "$REL has $n (uploaded concurrently)"
    else echo "::error::could not upload $n to $REL (the asset reads $a)"; exit 1
    fi
  done
  ;;
saved)
  end=$(( $(date +%s) + ${SAVED_WAIT:-1200} ))
  while :; do
    n=$(gh api -X GET "repos/$REPO/actions/caches" -f key="$KEY" -f ref=refs/heads/main -F per_page=100 \
        --jq "[.actions_caches[] | select(.key == \"$KEY\" and .size_in_bytes > 0)] | length" 2> "$PB_ERR") || n=""
    if [[ "$n" =~ ^[0-9]+$ ]]; then lasterr=""; else lasterr=$(tail -1 "$PB_ERR" 2>/dev/null); lasterr=${lasterr:-odd answer}; fi
    if [ "${n:-0}" -ge 1 ] 2>/dev/null; then echo "main's cache holds $KEY"; exit 0; fi
    [ "$(date +%s)" -lt "$end" ] || break
    echo "no cache entry $KEY on main yet (${n:-API error}); asking again in 30 s"
    sleep 30
  done
  if [ -n "${lasterr:-}" ]; then
    echo "::error title=OpenMS cache: unknown::main's cache list could not be read at the end of ${SAVED_WAIT:-1200} s (GitHub API: $lasterr): not known whether $KEY was saved; re-run this job"
    exit 1
  fi
  echo "::error title=OpenMS cache not saved::main's cache has no entry $KEY after ${SAVED_WAIT:-1200} s: step \"Save OpenMS\" failed (its log says why: a missing zstd or zstdmt on the runner, the cache full, a network error). Every later job would build OpenMS from source; fix the runner and re-run this job."
  exit 1
  ;;
*)
  echo "usage: openms-prebuilt.sh check | fetch | stage | saved | upload DIR" >&2; exit 2 ;;
esac
