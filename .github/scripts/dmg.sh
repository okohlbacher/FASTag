#!/usr/bin/env bash
# dmg.sh: disk images for ci.yml's promoted-smoke-macos, every hdiutil call bounded.
#
#   dmg.sh attach IMAGE MOUNTPOINT   attach read-only (-nobrowse -noautoopen); a try that fails or
#                                    exceeds DMG_ATTACH_S (180) s is stopped, the image's devices are
#                                    detached by force, and it is tried once more
#   dmg.sh detach MOUNTPOINT IMAGE   detach; one that fails or exceeds DMG_DETACH_S (120) s is
#                                    followed by a forced detach of the image's devices
#   dmg.sh devices PATH              the whole-disk devices of the attached image PATH, or of every
#                                    attached image under PATH when PATH ends in /
#   dmg.sh run SECONDS COMMAND...    COMMAND, sent TERM after SECONDS and KILL up to 10 s later (exit 124);
#                                    a timeout or a kill by a signal is named on stderr
#
# Why: on 1.23.2's tag run (49640078303, attempt 1) `hdiutil attach` of the CLI image never returned on
# mac-studio-test; the job's 30-minute timeout cancelled it with the image still attached and no mount
# point, which the always() step (it detached by mount point) did not remove. The rerun passed.
set -uo pipefail

# coreutils' timeout where there is one, else perl (macOS has none). The child gets its own process
# group: TERM, KILL if it is still there 10 s later, and after KILL at most 5 s more for it to be
# reaped, so a child stuck in the kernel (a wedged disk image) cannot hold this up; DMG_PERL=1 takes
# the perl path anywhere (the tests: CI runs on Linux, the Studio has no timeout).
bounded() {
  local s=$1; shift
  if [ -z "${DMG_PERL:-}" ] && command -v timeout >/dev/null 2>&1 && timeout --version >/dev/null 2>&1; then
    timeout -k 10 "$s" "$@"
  else
    perl -MPOSIX=:sys_wait_h -e '
      my $s = shift; my $pid = fork // die "fork: $!";
      if (!$pid) { setpgrp(0, 0); exec @ARGV or exit 127 }
      sub gone { my $n = shift; for (1 .. $n) { return 1 if waitpid($pid, WNOHANG) == $pid; select(undef, undef, undef, 0.5) } 0 }
      local $SIG{ALRM} = sub { kill "TERM", -$pid; gone(20) or do { kill "KILL", -$pid; gone(10) }; exit 124 };
      alarm $s; waitpid $pid, 0; alarm 0;
      exit($? & 127 ? 128 + ($? & 127) : $? >> 8)' "$s" "$@"
  fi
}

# hdiutil info: a block per image, "image-path : FILE", then its devices ("/dev/disk4<TAB>...",
# "/dev/disk4s1<TAB>..."); the first whole-disk line is the one to detach. PATH ending in / is a
# folder (every image under it), else one image file (exact: a.dmg is not a.dmg2.dmg).
devices() {
  bounded 60 hdiutil info | awk -v p="$1" '
    /^image-path[ \t]*:/ { sub(/^image-path[ \t]*:[ \t]*/, "")
                           hit = (substr(p, length(p)) == "/") ? (index($0, p) == 1) : ($0 == p); next }
    hit && /^\/dev\/disk[0-9]+([ \t]|$)/ { print $1; hit = 0 }'
}

force_off() {  # IMAGE: detach its devices by force, saying what was found and done
  local d rc found
  found=$(devices "$1") || { echo "hdiutil info could not be read: no forced detach of $1"; return; }
  [ -n "$found" ] || { echo "no device of $1 to detach"; return; }
  for d in $found; do
    bounded 60 hdiutil detach "$d" -force > /dev/null 2>&1; rc=$?
    echo "forced detach of $d ($1): exit $rc"
  done
}

case "${1:-}" in
  run)
    shift; bounded "$@"; rc=$?
    if [ "$rc" = 124 ]; then echo "::error::stopped after $1 s: ${*:2}" >&2
    elif [ "$rc" -gt 128 ]; then echo "::error::killed by signal $((rc - 128)): ${*:2}" >&2; fi
    exit "$rc" ;;
  devices)
    devices "${2:?path}" ;;
  attach)
    img=${2:?image}; mnt=${3:?mount point}; s=${DMG_ATTACH_S:-180}
    for try in 1 2; do
      # `yes` answers a licence prompt; PAGER=cat keeps one from opening a pager.
      bounded "$s" env PAGER=cat hdiutil attach "$img" -readonly -nobrowse -noautoopen -mountpoint "$mnt" < <(yes) > /dev/null && exit 0
      echo "::warning::hdiutil attach $img: try $try failed or exceeded $s s"
      force_off "$img"
    done
    echo "::error::could not attach $img in two tries"
    exit 1 ;;
  detach)
    mnt=${2:?mount point}; img=${3:?image}; s=${DMG_DETACH_S:-120}
    bounded "$s" hdiutil detach "$mnt" && exit 0
    echo "::warning::hdiutil detach $mnt failed or exceeded $s s"
    force_off "$img"
    # An unreadable hdiutil info is a failure, never "nothing attached".
    left=$(devices "$img") || { echo "::error::cannot list the attached images (hdiutil info)"; exit 1; }
    [ -z "$left" ] || { echo "::error::$img is still attached ($left)"; exit 1; } ;;
  *)
    echo "usage: dmg.sh attach IMAGE MOUNTPOINT | detach MOUNTPOINT IMAGE | devices PATH | run SECONDS COMMAND..." >&2
    exit 2 ;;
esac
