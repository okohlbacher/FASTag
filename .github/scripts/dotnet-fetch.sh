#!/usr/bin/env bash
# dotnet-fetch.sh sdk|runtime VERSION DEST
#
# Installs the .NET SDK or runtime VERSION for this runner (RUNNER_OS,
# RUNNER_ARCH) into DEST from Microsoft's archive of it, which must match its
# SHA-512 in .github/env/dotnet.sha512 byte for byte. It replaces
# dotnet-install.sh/.ps1 from dot.net: a script fetched from a moving URL
# that installed whatever bytes were served for the version (review finding 5).
# The layout is the one dotnet-install makes (the archive unpacked into DEST).
#
#   dotnet-fetch.sh --check   every archive ci.yml and windows.yml install is pinned
#
# Needs curl, tar (.tar.gz) or 7z/unzip (.zip), sha512sum or shasum.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
PINS="${DOTNET_PINS:-$HERE/../env/dotnet.sha512}"
BASE_URL=https://builds.dotnet.microsoft.com/dotnet

file_of() {  # KIND VERSION RID -> the archive's file name
  local ext=tar.gz
  case "$3" in win-*) ext=zip ;; esac
  echo "dotnet-$1-$2-$3.$ext"
}
pin_of() { awk -v f="$1" '$2 == f { print $1; exit }' "$PINS"; }

if [ "${1:-}" = --check ]; then
  # Every SDK/runtime version of ci.yml and windows.yml, for every RID CI uses.
  bad=0
  W="$HERE/../workflows"
  for wf in ci.yml windows.yml; do
    # The workflow-level env lines, quoted or not.
    sdk=$(sed -n "s/^  DOTNET_SDK_VERSION: [\"']\{0,1\}\([0-9.]*\)[\"']\{0,1\} *$/\1/p" "$W/$wf")
    rt=$(sed -n "s/^  DOTNET_RUNTIME_VERSION: [\"']\{0,1\}\([0-9.]*\)[\"']\{0,1\} *$/\1/p" "$W/$wf")
    [ -n "$sdk" ] && [ -n "$rt" ] || { echo "::error::$wf: no DOTNET_SDK_VERSION or DOTNET_RUNTIME_VERSION"; bad=1; continue; }
    case "$wf" in windows.yml) rids="win-x64" ;; *) rids="linux-x64 linux-arm64 osx-arm64" ;; esac
    for rid in $rids; do
      for f in "$(file_of sdk "$sdk" "$rid")" "$(file_of runtime "$rt" "$rid")"; do
        if [[ "$(pin_of "$f")" =~ ^[0-9a-f]{128}$ ]]; then echo "pinned  $f"; else echo "::error::$f ($wf) has no SHA-512 in $PINS"; bad=1; fi
      done
    done
  done
  exit $bad
fi

KIND=${1:?sdk or runtime}; VERSION=${2:?version}; DEST=${3:?destination}
case "$KIND" in sdk) DIR=Sdk ;; runtime) DIR=Runtime ;; *) echo "dotnet-fetch.sh: sdk or runtime, not $KIND" >&2; exit 2 ;; esac
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "dotnet-fetch.sh: odd version $VERSION" >&2; exit 2; }
case "${RUNNER_OS:-$(uname -s)}:${RUNNER_ARCH:-$(uname -m)}" in
  Linux:X64|Linux:x86_64) RID=linux-x64 ;;
  Linux:ARM64|Linux:aarch64) RID=linux-arm64 ;;
  macOS:ARM64|Darwin:arm64) RID=osx-arm64 ;;
  Windows:X64) RID=win-x64 ;;
  *) echo "::error::dotnet-fetch.sh: no .NET archive for ${RUNNER_OS:-?}/${RUNNER_ARCH:-?}"; exit 1 ;;
esac
F=$(file_of "$KIND" "$VERSION" "$RID")
WANT=$(pin_of "$F")
[[ "$WANT" =~ ^[0-9a-f]{128}$ ]] || { echo "::error::$F has no SHA-512 in $PINS: add it from Microsoft's release metadata"; exit 1; }
TMP="${RUNNER_TEMP:-/tmp}/dotnet-fetch-$$"
mkdir -p "$TMP"
trap 'rm -rf "$TMP"' EXIT
curl -fsSL --retry 3 -o "$TMP/$F" "$BASE_URL/$DIR/$VERSION/$F"
# From stdin: given a path with a backslash (RUNNER_TEMP=D:\a\_temp on
# Windows), sha512sum and shasum prefix their output line with "\".
if command -v sha512sum >/dev/null; then GOT=$(sha512sum < "$TMP/$F" | cut -d' ' -f1); else GOT=$(shasum -a 512 < "$TMP/$F" | cut -d' ' -f1); fi
[ "$GOT" = "$WANT" ] || { echo "::error::$F has SHA-512 $GOT, pinned $WANT: refusing it"; exit 1; }
mkdir -p "$DEST"
case "$F" in
  *.zip) if command -v 7z >/dev/null; then 7z x -y -o"$DEST" "$TMP/$F" >/dev/null; else unzip -q -o "$TMP/$F" -d "$DEST"; fi ;;
  # From stdin inside DEST: GNU tar reads a backslash in -C's or -f's path as
  # an escape ("a\b" -> "a<BS>"), which a Windows-style path would trip.
  *) (cd "$DEST" && tar -xzf -) < "$TMP/$F" ;;
esac
echo ".NET $KIND $VERSION ($RID): $F, SHA-512 pinned, into $DEST"
