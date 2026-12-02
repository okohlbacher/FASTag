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
trash_before=$(ls -1A "$HOME/.Trash" 2>/dev/null | sort || true)

echo "Gatekeeper: $(spctl --status 2>&1 || true)"
env PAGER=cat hdiutil attach "$DMG" -readonly -nobrowse -noautoopen -mountpoint "$MNT" < <(yes) > /dev/null
trap 'hdiutil detach "$MNT" -force > /dev/null 2>&1 || true' EXIT
[ -d "$MNT/FASTag" ] || err "the image has no FASTag/ folder"
ditto "$MNT/FASTag" "$WORK/install/FASTag"
hdiutil detach "$MNT" -force > /dev/null 2>&1 || true
trap - EXIT

Q="0281;$(printf %x "$(date +%s)");FASTag CI;$(uuidgen)"
quarantine() { find "$1" ! -type l -print0 | xargs -0 xattr -w com.apple.quarantine "$Q"; }
quarantine "$WORK/install"
B="$WORK/install/FASTag"
xattr -p com.apple.quarantine "$B/FASTag.bin" > /dev/null || err "quarantine was not set"

# The control: the same files, the framework directory real again,
# quarantined the same way.
C="$WORK/control/FASTag"
ditto "$B" "$C"
if [ -L "$C/$FX" ]; then
  rm "$C/$FX"
  mv "$C/dotnet/netcore-app" "$C/$FX"
fi
quarantine "$WORK/control"

read_raw() {  # <bundle> <tag>: reads the .raw as a user would, 0 when scans were read
  env -i HOME="$HOME" PATH=/usr/bin:/bin "$1/FASTag" -in "$RAW" -out "$WORK/$2.tsv" -threads 2 \
    > "$WORK/$2.log" 2>&1 && grep -Eq "Thermo .raw input: [1-9][0-9]* scans indexed" "$WORK/$2.log"
}

# The installed bundle, twice: a refused first load used to take the runtime
# away, and the second read is where that showed.
for n in 1 2; do
  read_raw "$B" "install-$n" || { cat "$WORK/install-$n.log"; err "the quarantined install cannot read a Thermo .raw (read $n)"; }
  grep -E "scans indexed" "$WORK/install-$n.log"
done

read_raw "$C" control && control=reads || control=refused
grep -q "library load disallowed by system policy" "$WORK/control.log" && control_gk=yes || control_gk=no

# Prompts are answered asynchronously; give a "Move to Trash" time to land.
sleep 5
[ -d "$B/$FX/" ] || err "$FX is gone from the install after the reads"
ls "$B/$FX/"*/libhostpolicy.dylib > /dev/null 2>&1 || err "$FX has no libhostpolicy.dylib after the reads"
trash_after=$(ls -1A "$HOME/.Trash" 2>/dev/null | sort || true)
new=$(comm -13 <(echo "$trash_before") <(echo "$trash_after") || true)
if [ -n "$new" ]; then
  echo "new in ~/.Trash: $new"
  echo "$new" | grep -qi netcore && err "a .NET runtime directory was moved to the Trash"
fi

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
