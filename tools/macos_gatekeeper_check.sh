#!/usr/bin/env bash
# macos_gatekeeper_check.sh <CLI .dmg> <Thermo .raw> [work dir]
#
# Installs the CLI from its notarized disk image the way Homebrew's cask does,
# quarantine included, reads a Thermo .raw with it, and checks that the .NET
# runtime is still in place afterwards.
#
# Why: up to 1.17.0 the bundle kept the runtime in dotnet/shared/
# Microsoft.NETCore.App. macOS takes a directory named *.app (any case) for an
# application bundle. When the quarantined libhostpolicy.dylib in it was
# loaded, Gatekeeper assessed that "bundle", found no bundle signature, and
# refused the load ("library load disallowed by system policy"). It then
# offered to move Microsoft.NETCore.App to the Trash; after that, every .raw
# read failed with "No frameworks were found". A cask install, a DMG copied in
# the Finder and a tarball unpacked from a browser are all quarantined. CI
# runs the bundle unquarantined, so it never saw this.
# tools/vendor_bundle.py --gatekeeper-layout is the fix.
#
# The install, as Homebrew does it (Library/Homebrew/unpack_strategy/dmg.rb,
# cask/quarantine.rb): the image is mounted, its tree is copied with ditto
# (symlinks kept), and the download's quarantine is written onto every
# non-symlink path. Flags 0281 are the ones a cask install left on this Mac.
#
# Gatekeeper on a CI runner: whether a runner enforces it for library loads
# is not something this script can assume. So it also runs a CONTROL: the
# same files, quarantined, with the framework directory made real again (the
# 1.17.0 layout). Where the control is refused, Gatekeeper enforces and the
# check is meaningful. Where the control reads, Gatekeeper does not enforce
# here; the script then says so with a warning, and the check proves only
# that the installed layout reads its .raw.
#
# Exit: 0 pass, 1 fail. Needs network: the notarization tickets of the
# copied Mach-Os are looked up online, as on a user's Mac.
set -euo pipefail
DMG="${1:?CLI .dmg}"
RAW="${2:?Thermo .raw}"
WORK="${3:-${RUNNER_TEMP:-$(mktemp -d)}/gatekeeper-check}"
FX=dotnet/shared/Microsoft.NETCore.App
err() { echo "::error::macos_gatekeeper_check: $*"; exit 1; }

rm -rf "$WORK"; mkdir -p "$WORK"
WORK=$(cd "$WORK" && pwd -P)
RAW=$(cd "$(dirname "$RAW")" && pwd -P)/$(basename "$RAW")
MNT="$WORK/mnt"; mkdir -p "$MNT"
trash_list() { find "$HOME/.Trash" -mindepth 1 -maxdepth 1 -print 2>/dev/null | sed 's|.*/||' | sort || true; }
trash_before=$(trash_list)

echo "Gatekeeper: $(spctl --status 2>&1 || true)"
env PAGER=cat hdiutil attach "$DMG" -readonly -nobrowse -noautoopen -mountpoint "$MNT" < <(yes) > /dev/null
trap 'hdiutil detach "$MNT" -force > /dev/null 2>&1 || true' EXIT
[ -d "$MNT/FASTag" ] || err "the image has no FASTag/ folder"
ditto "$MNT/FASTag" "$WORK/install/FASTag"
hdiutil detach "$MNT" -force > /dev/null 2>&1 || echo "::warning::could not detach $MNT"
trap - EXIT

Q="0281;$(printf %x "$(date +%s)");FASTag CI;$(uuidgen)"
quarantine() { find "$1" ! -type l -print0 | xargs -0 xattr -w com.apple.quarantine "$Q"; }
quarantine "$WORK/install"
B="$WORK/install/FASTag"
xattr -p com.apple.quarantine "$B/FASTag.bin" > /dev/null || err "quarantine was not set"
[ -L "$B/$FX" ] || err "$FX in the image is not a symlink (tools/vendor_bundle.py --gatekeeper-layout)"

read_raw() {  # <bundle> <tag>: reads the .raw as a user would, 0 when scans were read
  # At most 300 s (no timeout(1) on macOS): a read that hangs fails here, not
  # at the step's timeout.
  perl -e 'alarm shift; exec @ARGV or exit 127' 300 \
    env -i HOME="$HOME" PATH=/usr/bin:/bin "$1/FASTag" -in "$RAW" -out "$WORK/$2.tsv" -threads 2 \
    > "$WORK/$2.log" 2>&1 && grep -Eq "Thermo .raw input: [1-9][0-9]* scans indexed" "$WORK/$2.log"
}
# The install's reads get three tries: Gatekeeper looks the notarization
# tickets up online, and a lost connection is not the failure under test.
read_install() {  # <tag>
  local t
  for t in 1 2 3; do
    read_raw "$B" "$1" && { grep -E "scans indexed" "$WORK/$1.log"; return 0; }
    echo "read $1, try $t, failed:"; sed -n '1,60p' "$WORK/$1.log"
    [ "$t" = 3 ] || sleep 30
  done
  err "the quarantined install cannot read a Thermo .raw ($1)"
}
runtime_in_place() {  # <when>
  [ -d "$B/$FX/" ] || err "$FX is gone from the install $1"
  ls "$B/$FX/"*/libhostpolicy.dylib "$B/$FX/"*/libcoreclr.dylib "$B"/dotnet/host/fxr/*/libhostfxr.dylib > /dev/null \
    || err "the install's .NET runtime is incomplete $1"
}

# The installed bundle, twice: a refused first load used to take the runtime
# away, and the second read is where that showed. Prompts are answered
# asynchronously, so the Trash is compared after a pause, and before the
# control runs (the control's folder may land there; it is meant to).
read_install install-1
read_install install-2
sleep 5
runtime_in_place "after two reads"
new=$(comm -13 <(echo "$trash_before") <(trash_list) || true)
if [ -n "$new" ]; then
  echo "new in ~/.Trash: $new"
  echo "$new" | grep -Eqi '^(Microsoft\.NETCore\.App|netcore-app)' && err "the install's .NET runtime was moved to the Trash"
fi

# The control: the same files, the framework directory real again (the
# 1.17.0 layout), quarantined the same way.
C="$WORK/control/FASTag"
ditto "$B" "$C"
if [ -L "$C/$FX" ]; then
  rm "$C/$FX"
  mv "$C/dotnet/netcore-app" "$C/$FX"
fi
quarantine "$WORK/control"
read_raw "$C" control && control=reads || control=refused
grep -q "library load disallowed by system policy" "$WORK/control.log" && control_gk=yes || control_gk=no

# And the install once more, after the control's refusal and its prompt.
sleep 5
read_install install-3
runtime_in_place "after the control"

if [ "$control" = refused ] && [ "$control_gk" = yes ]; then
  echo "control (1.17.0 layout, quarantined): refused by Gatekeeper, as expected; the check is meaningful here"
  summary="quarantined install reads .raw; Gatekeeper enforces (control refused)"
elif [ "$control" = reads ]; then
  echo "::warning::Gatekeeper did not refuse the control (the 1.17.0 layout, quarantined): this runner does not enforce library-load policy, so this check shows only that the installed layout reads a .raw"
  summary="quarantined install reads .raw; Gatekeeper NOT enforcing on this runner (control read)"
else
  sed -n '1,40p' "$WORK/control.log"
  echo "::warning::the control failed for another reason than Gatekeeper; see its log above"
  summary="quarantined install reads .raw; control failed otherwise"
fi
echo "macos_gatekeeper_check: $summary"
[ -n "${GITHUB_STEP_SUMMARY:-}" ] && echo "- Gatekeeper check: $summary" >> "$GITHUB_STEP_SUMMARY"
exit 0
