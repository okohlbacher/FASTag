#!/usr/bin/env bash
# dmg.sh: disk images for ci.yml's promoted-smoke-macos, every hdiutil call bounded.
#
#   dmg.sh attach IMAGE MOUNTPOINT   attach read-only (-nobrowse -noautoopen); a try that fails or
#                                    exceeds DMG_ATTACH_S (180) s is stopped, the image's devices are
#                                    detached by force, and it is tried once more
#   dmg.sh detach MOUNTPOINT IMAGE   detach; one that fails or exceeds DMG_DETACH_S (120) s is
#                                    followed by a forced detach of the image's devices
#   dmg.sh devices PREFIX            the whole-disk devices of attached images whose file is under PREFIX
#   dmg.sh run SECONDS COMMAND...    COMMAND, sent TERM after SECONDS and KILL 10 s later (exit 124)
#
# Why: on 1.23.2's tag run (49640078303, attempt 1) `hdiutil attach` of the CLI image never returned on
# mac-studio-test; the job's 30-minute timeout cancelled it with the image still attached and no mount
# point, which the always() step (it detached by mount point) did not remove. The rerun passed.
set -uo pipefail

# As fetch-artifact.sh: coreutils' timeout where there is one, else perl (macOS); the child gets its own
# process group, TERM then KILL after 10 s, always reaped.
bounded() {
  local s=$1; shift
  if command -v timeout >/dev/null 2>&1 && timeout --version >/dev/null 2>&1; then
    timeout -k 10 "$s" "$@"
  else
    perl -e '
      my $s = shift; my $pid = fork // die "fork: $!";
      if (!$pid) { setpgrp(0, 0); exec @ARGV or exit 127 }
      local $SIG{ALRM} = sub { kill "TERM", -$pid; sleep 10; kill "KILL", -$pid; waitpid $pid, 0; exit 124 };
      alarm $s; waitpid $pid, 0; alarm 0;
      exit($? & 127 ? 128 + ($? & 127) : $? >> 8)' "$s" "$@"
  fi
}

# hdiutil info: a block per image, "image-path : FILE", then its devices ("/dev/disk4<TAB>...",
# "/dev/disk4s1<TAB>..."); the first whole-disk line is the one to detach.
devices() {
  bounded 60 hdiutil info | awk -v p="$1" '
    /^image-path[ \t]*:/ { sub(/^image-path[ \t]*:[ \t]*/, ""); hit = (index($0, p) == 1); next }
    hit && /^\/dev\/disk[0-9]+([ \t]|$)/ { print $1; hit = 0 }'
}

force_off() {  # IMAGE: detach its devices by force
  local d
  for d in $(devices "$1"); do bounded 60 hdiutil detach "$d" -force > /dev/null 2>&1; done
}

case "${1:-}" in
  run)
    shift; bounded "$@"; rc=$?
    [ "$rc" != 124 ] || echo "::error::stopped after $1 s: ${*:2}" >&2
    exit "$rc" ;;
  devices)
    devices "${2:?prefix}" ;;
  attach)
    img=${2:?image}; mnt=${3:?mount point}; s=${DMG_ATTACH_S:-180}
    for try in 1 2; do
      # `yes` answers a licence prompt; PAGER=cat keeps one from opening a pager.
      bounded "$s" env PAGER=cat hdiutil attach "$img" -readonly -nobrowse -noautoopen -mountpoint "$mnt" < <(yes) > /dev/null && exit 0
      echo "::warning::hdiutil attach $img: try $try failed or exceeded $s s; its devices are detached by force"
      force_off "$img"
    done
    echo "::error::could not attach $img in two tries"
    exit 1 ;;
  detach)
    mnt=${2:?mount point}; img=${3:?image}; s=${DMG_DETACH_S:-120}
    bounded "$s" hdiutil detach "$mnt" && exit 0
    echo "::warning::hdiutil detach $mnt failed or exceeded $s s; the image's devices are detached by force"
    force_off "$img"
    # An unreadable hdiutil info is a failure, never "nothing attached".
    left=$(devices "$img") || { echo "::error::cannot list the attached images (hdiutil info)"; exit 1; }
    [ -z "$left" ] || { echo "::error::$img is still attached ($left)"; exit 1; } ;;
  *)
    echo "usage: dmg.sh attach IMAGE MOUNTPOINT | detach MOUNTPOINT IMAGE | devices PREFIX | run SECONDS COMMAND..." >&2
    exit 2 ;;
esac
