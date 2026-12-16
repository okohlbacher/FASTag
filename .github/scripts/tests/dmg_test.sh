#!/usr/bin/env bash
# shellcheck disable=SC2015  # ok/bad never fail: A && ok || bad is the intent
# .github/scripts/dmg.sh against a stand-in hdiutil: an attach that hangs once
# (1.23.2's tag run) or always, a detach that hangs, an unreadable hdiutil info,
# the device lookup by image path, and the bound itself, all through the perl
# bound the Studio takes (it has no timeout; DMG_PERL=1). On macOS also against
# the real hdiutil with a 2 MB image. About a minute; no Mac needed.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
D="$HERE/../dmg.sh"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
pass=0; fail=0
ok() { pass=$((pass + 1)); echo "ok   $1"; }
bad() { fail=$((fail + 1)); echo "FAIL $1"; [ -n "${2:-}" ] && cat "$2"; }
mkdir -p "$W/bin"
# The stand-in: attached images in $W/state ("IMAGE DEVICE MOUNTPOINT"), argv in $W/argv; $W/attach
# (ok | hang-once | hang) and $W/detach (ok | hang) choose the behaviour, $W/info-fails breaks hdiutil info.
cat > "$W/bin/hdiutil" <<EOF
#!/usr/bin/env bash
W="$W"
EOF
cat >> "$W/bin/hdiutil" <<'EOF'
echo "$* PAGER=${PAGER:-}" >> "$W/argv"
touch "$W/state"
case "$1" in
  info)
    [ -e "$W/info-fails" ] && exit 1
    echo "framework       : 671"
    while read -r img dev mnt; do
      printf '================================================\nimage-path      : %s\nimage-type      : read-only disk image\n' "$img"
      printf '%s\tGUID_partition_scheme\t\n%ss1\tApple_HFS\t%s\n' "$dev" "$dev" "$mnt"
    done < "$W/state" ;;
  attach)
    img=$2; mnt=${*: -1}; n=$(( $(wc -l < "$W/state") + 7 ))
    echo "$img /dev/disk$n $mnt" >> "$W/state"
    case "$(cat "$W/attach")" in
      hang-once) echo ok > "$W/attach"; exec sleep 60 ;;
      hang) exec sleep 60 ;;
    esac ;;
  detach)
    [ "${3:-}" != -force ] && [ "$(cat "$W/detach")" = hang ] && exec sleep 60
    grep -v -F " $2" "$W/state" > "$W/state.n"; mv "$W/state.n" "$W/state" ;;
esac
EOF
chmod +x "$W/bin/hdiutil"
run() {  # expect-rc case dmg.sh-args...: with the stand-in, bounds of 2 s
  local want=$1 name=$2; shift 2
  local t0; t0=$(date +%s)
  PATH="$W/bin:$PATH" DMG_PERL=1 DMG_ATTACH_S=2 DMG_DETACH_S=2 bash "$D" "$@" > "$W/log" 2>&1
  local rc=$?; el=$(( $(date +%s) - t0 ))
  [ "$rc" = "$want" ] && ok "dmg: $name (${el} s)" || bad "dmg: $name (rc $rc, want $want)" "$W/log"
}
reset() { : > "$W/argv"; : > "$W/state"; rm -f "$W/info-fails"; echo "${1:-ok}" > "$W/attach"; echo "${2:-ok}" > "$W/detach"; }

reset; run 0 "attach" attach /i/cli.dmg /m/cli
grep -c '^attach /i/cli.dmg -readonly -nobrowse -noautoopen -mountpoint /m/cli PAGER=cat$' "$W/argv" | grep -qx 1 \
  && ok "dmg: one attach, read-only, no browse, PAGER=cat" || bad "dmg: attach argv" "$W/argv"
reset hang-once; run 0 "an attach that hangs once is stopped and tried again" attach /i/cli.dmg /m/cli
[ "$el" -lt 40 ] && grep -q '^detach /dev/disk7 -force' "$W/argv" && [ "$(grep -c '^attach ' "$W/argv")" = 2 ] \
  && grep -q 'try 1 failed or exceeded 2 s' "$W/log" && grep -q '^forced detach of /dev/disk7 (/i/cli.dmg): exit 0$' "$W/log" \
  && ok "dmg: its device detached by force between the tries, logged" || bad "dmg: retry" "$W/log"
reset hang; run 1 "an attach that always hangs fails after two tries" attach /i/cli.dmg /m/cli
grep -q '::error::could not attach /i/cli.dmg in two tries' "$W/log" && [ "$(grep -c '^attach ' "$W/argv")" = 2 ] \
  && [ ! -s "$W/state" ] && ok "dmg: named, nothing left attached" || bad "dmg: two hung tries" "$W/log"

reset; echo "/i/cli.dmg /dev/disk7 /m/cli" > "$W/state"; run 0 "detach" detach /m/cli /i/cli.dmg
[ ! -s "$W/state" ] && ! grep -q -- -force "$W/argv" && ok "dmg: detached by mount point, no force" || bad "dmg: detach" "$W/argv"
reset ok hang; echo "/i/cli.dmg /dev/disk7 /m/cli" > "$W/state"; run 0 "a detach that hangs is followed by a forced one" detach /m/cli /i/cli.dmg
grep -q '^detach /dev/disk7 -force' "$W/argv" && [ ! -s "$W/state" ] && ok "dmg: the image's device detached by force" || bad "dmg: forced detach" "$W/argv"
reset ok hang; echo "/i/cli.dmg /dev/disk7 /m/cli" > "$W/state"; touch "$W/info-fails"
run 1 "an unreadable hdiutil info is a failure, never 'detached'" detach /m/cli /i/cli.dmg
grep -q '::error::cannot list the attached images' "$W/log" && grep -q 'hdiutil info could not be read' "$W/log" \
  && ok "dmg: named as unreadable" || bad "dmg: unreadable info message" "$W/log"

reset; printf '%s\n' "/r/cleanroom/dl/a.dmg /dev/disk5 /r/cleanroom/mnt/a" "/elsewhere/b.dmg /dev/disk6 /Volumes/b" \
  "/r/cleanroom/dl/c.dmg /dev/disk8 /r/cleanroom/mnt/c" "/r/cleanroom2/dl/a.dmg /dev/disk9 /r/cleanroom2/mnt/a" \
  "/r/cleanroom/dl/a.dmg2.dmg /dev/disk10 /r/cleanroom/mnt/a2" > "$W/state"
out=$(PATH="$W/bin:$PATH" DMG_PERL=1 bash "$D" devices /r/cleanroom/ 2>&1)
[ "$out" = "$(printf '/dev/disk5\n/dev/disk8\n/dev/disk10')" ] && ok "dmg: devices under a folder, whole disks only, not cleanroom2" || bad "dmg: devices gave '$out'"
out=$(PATH="$W/bin:$PATH" DMG_PERL=1 bash "$D" devices /r/cleanroom/dl/a.dmg 2>&1)
[ "$out" = /dev/disk5 ] && ok "dmg: devices of one image, exact (not a.dmg2.dmg)" || bad "dmg: exact devices gave '$out'"

for perl in 1 ""; do  # the perl bound, then coreutils' timeout where there is one
  t0=$(date +%s); DMG_PERL=$perl bash "$D" run 2 sleep 30 > "$W/log" 2>&1; rc=$?; el=$(( $(date +%s) - t0 ))
  [ "$rc" = 124 ] && [ "$el" -lt 8 ] && grep -q '::error::stopped after 2 s: sleep 30' "$W/log" \
    && ok "dmg: run stops a hung command, named (DMG_PERL=$perl, $el s)" || bad "dmg: run bound (DMG_PERL=$perl, rc $rc, $el s)" "$W/log"
done
t0=$(date +%s); DMG_PERL=1 bash "$D" run 1 bash -c 'trap "" TERM; exec sleep 60' > "$W/log" 2>&1; rc=$?; el=$(( $(date +%s) - t0 ))
[ "$rc" = 124 ] && [ "$el" -lt 20 ] && ok "dmg: a command that ignores TERM is killed ($el s)" || bad "dmg: TERM ignored (rc $rc, $el s)" "$W/log"
DMG_PERL=1 bash "$D" run 5 sh -c 'exit 3' > /dev/null 2>&1; [ $? = 3 ] && ok "dmg: run keeps the command's exit status" || bad "dmg: run status"
DMG_PERL=1 bash "$D" run 5 sh -c 'kill -9 $$' > "$W/log" 2>&1; rc=$?
[ "$rc" = 137 ] && grep -q '::error::killed by signal 9: sh -c' "$W/log" && ok "dmg: a kill by a signal is named" || bad "dmg: signal (rc $rc)" "$W/log"
bash "$D" > /dev/null 2>&1; [ $? = 2 ] && ok "dmg: no subcommand is refused" || bad "dmg: usage"

# The real hdiutil (macOS): attach, find, detach.
if [ "$(uname)" = Darwin ] && command -v hdiutil > /dev/null; then
  R=$(cd "$W" && pwd -P)
  if hdiutil create -size 2m -fs HFS+ -volname dmgtest "$R/t.dmg" > /dev/null 2>&1; then
    mkdir -p "$R/m"
    bash "$D" attach "$R/t.dmg" "$R/m" > "$W/log" 2>&1 && [ -d "$R/m" ] && /sbin/mount | grep -qF " on $R/m " \
      && ok "dmg: real attach at the mount point" || bad "dmg: real attach" "$W/log"
    dev=$(bash "$D" devices "$R/")
    [[ "$dev" =~ ^/dev/disk[0-9]+$ ]] && ok "dmg: real devices lists $dev" || bad "dmg: real devices gave '$dev'"
    bash "$D" detach "$R/m" "$R/t.dmg" > "$W/log" 2>&1 && [ -z "$(bash "$D" devices "$R/")" ] \
      && ok "dmg: real detach, nothing left" || { bad "dmg: real detach" "$W/log"; hdiutil detach "$R/m" -force > /dev/null 2>&1; }
  else bad "hdiutil create"; fi
else
  echo "skip real disk-image cases (no hdiutil: not macOS)"
fi
echo "dmg_test: $pass passed, $fail failed"
[ "$fail" = 0 ]
