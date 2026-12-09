#!/usr/bin/env bash
# .github/scripts/macos-local-rpaths.sh (the LC_RPATH audit of ci.yml's macOS
# test jobs) on real Mach-O files (macOS only; SKIP 77 elsewhere). The case of
# 2026-12-08 in miniature: a "libOpenMS" built with an LC_RPATH into ANOTHER
# runner's conda environment first, then another runner's build tree, then
# @loader_path/, then a directory of this job's workspace. Its dependency libdep
# exists in both environments and says which one it is.
#   1. the defect: an executable linked to it, run as the test job runs FASTag,
#      loads libdep from the other runner's environment;
#   2. the audit refuses that install (exit 1, names both foreign paths) and
#      changes no byte of it;
#   3. the relocatable install of the OpenMS pin efc0382897 (only
#      @loader_path/): the executable loads this job's libdep through its own
#      rpaths, and the audit passes, counting Mach-O files only (a text file
#      and a Java-class-like cafebabe file are not);
#   4. absolute rpaths into this job's environment and workspace pass;
#   5. an extensionless executable under bin/ with a foreign rpath is refused;
#   6. a path that climbs out of a root with '..', a failing otool, a fat
#      Mach-O, a folder with no Mach-O and a missing argument all fail.
# Run inside an activated conda env too (OTOOL set to cctools' name, as conda's
# activation does): the script must not take it.
# Usage: macos_local_rpaths_test.sh SCRIPT [CXX]
set -u
[ "$(uname -s)" = Darwin ] || { echo "SKIP: not macOS"; exit 77; }
S=${1:?script}
CXX=${2:-${CXX:-c++}}
for t in "$CXX" /usr/bin/otool; do
  command -v "$t" >/dev/null 2>&1 || { echo "SKIP: no $t"; exit 77; }
done
export INSTALL_NAME_TOOL=arm64-apple-darwin20.0.0-install_name_tool OTOOL=arm64-apple-darwin20.0.0-otool
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
W=$(cd "$W" && pwd -P)
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; }

OTHER=$W/FASTag.noindex/home/micromamba/envs/fastag
OWN=$W/FASTag-test.noindex/home/micromamba/envs/fastag
WS=$W/FASTag-test.noindex/_work/FASTag/FASTag
OBUILD=$W/FASTag.noindex/_work/openms-build/lib
mkdir -p "$OTHER/lib" "$OWN/lib" "$WS/openms-install/lib" "$WS/bin" "$OBUILD"
for who in other own; do
  d=$OTHER; [ $who = own ] && d=$OWN
  printf 'extern "C" const char* dep_who() { return "%s"; }\n' "$who" > "$W/dep.cc"
  "$CXX" -dynamiclib -o "$d/lib/libdep.dylib" -install_name @rpath/libdep.dylib "$W/dep.cc" || { echo "FAIL: cannot build libdep"; exit 1; }
done
printf 'extern "C" const char* dep_who(); extern "C" const char* top_who() { return dep_who(); }\n' > "$W/top.cc"
build_top() { # $1 = output, rest = rpaths
  local o=$1; shift; local a=() p
  for p in "$@"; do a+=(-Wl,-rpath,"$p"); done
  "$CXX" -dynamiclib -o "$o" -install_name @rpath/libtop.dylib "$W/top.cc" -L"$OTHER/lib" -ldep ${a[@]+"${a[@]}"}
}
audit() { bash "$S" "$WS/openms-install" "$OWN" "$WS" 2>&1; }
TOP=$WS/openms-install/lib/libtop.dylib
build_top "$TOP" "$OTHER/lib" "$OBUILD" @loader_path/ "$WS/bin" \
  || { echo "FAIL: cannot build libtop"; exit 1; }
printf '#include <cstdio>\nextern "C" const char* top_who();\nint main() { std::puts(top_who()); }\n' > "$W/main.cc"
# The test job's own FASTag: its environment's lib, then the install (as CMake links it).
"$CXX" -o "$WS/bin/main" "$W/main.cc" -L"$WS/openms-install/lib" -ltop \
  -Wl,-rpath,"$OWN/lib" -Wl,-rpath,"$WS/openms-install/lib" || { echo "FAIL: cannot build main"; exit 1; }
printf 'not a Mach-O\n' > "$WS/openms-install/lib/notes.txt"
printf '\xca\xfe\xba\xbe\x00\x00\x00\x34rest' > "$WS/openms-install/lib/Some.class"

# 1. the defect
w=$("$WS/bin/main" 2>&1)
[ "$w" = other ] && ok "before: the test's binary loads libdep from the other runner's environment" \
  || bad "before: expected 'other', got '$w'"
# 2. the audit refuses, names each foreign path, changes nothing
sum=$(shasum "$TOP")
out=$(audit); rc=$?
{ [ $rc = 1 ] && grep -q "searches $OTHER/lib " <<<"$out" && grep -q "searches $OBUILD " <<<"$out" \
  && grep -q "2 foreign LC_RPATH(s)" <<<"$out"; } && ok "the audit refuses both foreign LC_RPATHs" \
  || { bad "foreign: rc $rc"; echo "$out"; }
grep -q "searches $WS/bin " <<<"$out" && bad "the workspace path was taken as foreign" || ok "the workspace path is this job's"
[ "$(shasum "$TOP")" = "$sum" ] && ok "the audit changes no byte" || bad "the audit changed libtop"

# 3. the relocatable install (OpenMS pin efc0382897): only @loader_path/
build_top "$TOP" @loader_path/ || { echo "FAIL: cannot rebuild libtop"; exit 1; }
w=$("$WS/bin/main" 2>&1)
[ "$w" = own ] && ok "relocatable: the test's binary loads this job's libdep" || bad "relocatable: expected 'own', got '$w'"
out=$(audit); rc=$?
{ [ $rc = 0 ] && grep -q "1 Mach-O file(s) under .*every LC_RPATH this job's own" <<<"$out"; } \
  && ok "relocatable: the audit passes, counting the Mach-O file only" || { bad "relocatable: rc $rc"; echo "$out"; }

# 4. this job's environment and workspace
build_top "$TOP" "$OWN/lib" @loader_path/ "$WS/bin" || { echo "FAIL: cannot rebuild libtop"; exit 1; }
out=$(audit); rc=$?
[ $rc = 0 ] && ok "this job's environment and workspace pass" || { bad "own paths: rc $rc"; echo "$out"; }

# 5. an executable under bin/
O2=$W/elsewhere/micromamba/envs/other/lib; mkdir -p "$O2" "$WS/openms-install/bin"
"$CXX" -o "$WS/openms-install/bin/Tool" "$W/main.cc" -L"$WS/openms-install/lib" -ltop -Wl,-rpath,"$O2" -Wl,-rpath,@loader_path/../lib \
  || { echo "FAIL: cannot build Tool"; exit 1; }
out=$(audit); rc=$?
{ [ $rc = 1 ] && grep -q "bin/Tool searches $O2 " <<<"$out" && grep -q "1 foreign LC_RPATH(s)" <<<"$out"; } \
  && ok "executable under bin/: its foreign rpath refused" || { bad "executable: rc $rc"; echo "$out"; }
rm -f "$WS/openms-install/bin/Tool"

# 6. fails closed
build_top "$TOP" "$WS/../../../FASTag.noindex/home/micromamba/envs/fastag/lib" @loader_path/ || { echo "FAIL: rebuild"; exit 1; }
out=$(audit); rc=$?
{ [ $rc = 1 ] && grep -q "searches $WS/\.\./" <<<"$out"; } && ok "a '..' path is not taken as inside a root" \
  || { bad "a '..' path: rc $rc"; echo "$out"; }
build_top "$TOP" @loader_path/ || { echo "FAIL: rebuild"; exit 1; }
out=$(RPATHS_OTOOL=/usr/bin/false bash "$S" "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 1 ] && grep -q "otool -l failed" <<<"$out"; } && ok "a failing otool fails the audit" || { bad "failing otool: rc $rc"; echo "$out"; }
lipo -create "$TOP" -output "$WS/openms-install/lib/libfat.dylib" 2>/dev/null || cp "$TOP" "$WS/openms-install/lib/libfat.dylib"
printf '\xca\xfe\xba\xbe\x00\x00\x00\x01' | dd of="$WS/openms-install/lib/libfat.dylib" conv=notrunc 2>/dev/null
out=$(audit); rc=$?
{ [ $rc = 1 ] && grep -q "libfat.dylib is a fat Mach-O" <<<"$out"; } && ok "a fat Mach-O is refused" || { bad "fat: rc $rc"; echo "$out"; }
mkdir -p "$W/empty/lib"; printf 'x\n' > "$W/empty/lib/readme.txt"
out=$(bash "$S" "$W/empty" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 1 ] && grep -q "no Mach-O file under" <<<"$out"; } && ok "a folder with no Mach-O fails" || { bad "no Mach-O: rc $rc"; echo "$out"; }
bash "$S" "$WS/openms-install" >/dev/null 2>&1; rc=$?
[ $rc = 2 ] && ok "a missing argument: usage, exit 2" || bad "missing argument: rc $rc"

echo "macos_local_rpaths_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
