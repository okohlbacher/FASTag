#!/usr/bin/env bash
# .github/scripts/macos-local-rpaths.sh on real Mach-O files (macOS only; SKIP 77
# elsewhere). The case of 2026-12-08 in miniature: a "libOpenMS" built with an
# LC_RPATH into ANOTHER runner's conda environment first, then another runner's
# build tree, then @loader_path/, then a directory of this job's workspace. Its
# dependency libdep exists in both environments and says which one it is.
#   1. before: an executable linked to it, run as the test job runs FASTag,
#      loads libdep from the other runner's environment (the defect);
#   2. --check refuses the install (exit 1, names the path);
#   3. after the script: the other environment's lib is replaced by this one's
#      at its place, the other build tree is gone, @loader_path/ and the
#      workspace path stay, in order; the file is validly signed; the
#      executable now loads this job's libdep; --check passes;
#   4. a second run changes nothing;
#   5. this environment's lib already in the list: the foreign one is removed;
#   6. a file that is not Mach-O (and a Java-class-like cafebabe file) is left alone;
#   7. two foreign environments in one file, and an extensionless executable
#      under bin/: the first becomes this one's lib, the second goes.
# Run inside an activated conda env too (INSTALL_NAME_TOOL/OTOOL set to cctools'
# names, as conda's activation does): the script must not take them.
# Usage: macos_local_rpaths_test.sh SCRIPT [CXX]
set -u
[ "$(uname -s)" = Darwin ] || { echo "SKIP: not macOS"; exit 77; }
S=${1:?script}
CXX=${2:-${CXX:-c++}}
for t in "$CXX" /usr/bin/otool /usr/bin/install_name_tool /usr/bin/codesign; do
  command -v "$t" >/dev/null 2>&1 || { echo "SKIP: no $t"; exit 77; }
done
export INSTALL_NAME_TOOL=arm64-apple-darwin20.0.0-install_name_tool OTOOL=arm64-apple-darwin20.0.0-otool
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
W=$(cd "$W" && pwd -P)
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; }
rp() { otool -l "$1" | awk '$1=="cmd"{r=($2=="LC_RPATH");next} r&&$1=="path"{print $2;r=0}' | tr '\n' ' '; }

OTHER=$W/FASTag.noindex/home/micromamba/envs/fastag
OWN=$W/FASTag-test.noindex/home/micromamba/envs/fastag
WS=$W/FASTag-test.noindex/_work/FASTag/FASTag
mkdir -p "$OTHER/lib" "$OWN/lib" "$WS/openms-install/lib" "$WS/bin" "$W/FASTag.noindex/_work/openms-build/lib"
for who in other own; do
  d=$OTHER; [ $who = own ] && d=$OWN
  printf 'extern "C" const char* dep_who() { return "%s"; }\n' "$who" > "$W/dep.cc"
  "$CXX" -dynamiclib -o "$d/lib/libdep.dylib" -install_name @rpath/libdep.dylib "$W/dep.cc" || { echo "FAIL: cannot build libdep"; exit 1; }
done
printf 'extern "C" const char* dep_who(); extern "C" const char* top_who() { return dep_who(); }\n' > "$W/top.cc"
build_top() { # $1 = output, rest = rpaths
  local o=$1; shift; local a=() p
  for p in "$@"; do a+=(-Wl,-rpath,"$p"); done
  "$CXX" -dynamiclib -o "$o" -install_name @rpath/libtop.dylib "$W/top.cc" -L"$OTHER/lib" -ldep "${a[@]}"
}
TOP=$WS/openms-install/lib/libtop.dylib
build_top "$TOP" "$OTHER/lib" "$W/FASTag.noindex/_work/openms-build/lib" @loader_path/ "$WS/bin" \
  || { echo "FAIL: cannot build libtop"; exit 1; }
printf '#include <cstdio>\nextern "C" const char* top_who();\nint main() { std::puts(top_who()); }\n' > "$W/main.cc"
# The test job's own FASTag: its environment's lib, then the install (as CMake links it).
"$CXX" -o "$WS/bin/main" "$W/main.cc" -L"$WS/openms-install/lib" -ltop \
  -Wl,-rpath,"$OWN/lib" -Wl,-rpath,"$WS/openms-install/lib" || { echo "FAIL: cannot build main"; exit 1; }
printf 'not a Mach-O\n' > "$WS/openms-install/lib/notes.txt"
printf '\xca\xfe\xba\xbe\x00\x00\x00\x34rest' > "$WS/openms-install/lib/Some.class"
cp "$WS/openms-install/lib/Some.class" "$W/class.orig"

# 1. the defect
w=$("$WS/bin/main" 2>&1)
[ "$w" = other ] && ok "before: the test's binary loads libdep from the other runner's environment" \
  || bad "before: expected 'other', got '$w'"
# 2. --check refuses
out=$(bash "$S" --check "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 1 ] && grep -q "searches $OTHER/lib" <<<"$out"; } && ok "--check refuses a foreign LC_RPATH" \
  || { bad "--check: rc $rc"; echo "$out"; }
# 3. the fix
out=$(bash "$S" "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
[ $rc = 0 ] && ok "fix: exit 0" || { bad "fix: rc $rc"; echo "$out"; }
got=$(rp "$TOP")
want="$OWN/lib @loader_path/ $WS/bin "
[ "$got" = "$want" ] && ok "fix: rpaths in order: $got" || bad "fix: rpaths '$got', want '$want'"
/usr/bin/codesign --verify "$TOP" 2>/dev/null && ok "fix: validly signed" || bad "fix: signature invalid"
w=$("$WS/bin/main" 2>&1)
[ "$w" = own ] && ok "after: the test's binary loads this job's libdep" || bad "after: expected 'own', got '$w'"
grep -q "libtop.dylib: $OTHER/lib -> $OWN/lib" <<<"$out" && grep -q "openms-build/lib removed" <<<"$out" \
  && ok "fix: each change logged" || { bad "fix: log"; echo "$out"; }
bash "$S" --check "$WS/openms-install" "$OWN" "$WS" >/dev/null 2>&1 && ok "--check passes after the fix" || bad "--check after the fix"
# 4. idempotent
sum=$(shasum "$TOP")
out=$(bash "$S" "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 0 ] && [ "$(shasum "$TOP")" = "$sum" ] && grep -q "0 of 1 Mach-O" <<<"$out"; } && ok "second run changes nothing" \
  || { bad "second run"; echo "$out"; }
# 5. this environment's lib already searched: the foreign one goes
build_top "$TOP" "$OWN/lib" "$OTHER/lib" @loader_path/ || { echo "FAIL: cannot rebuild libtop"; exit 1; }
bash "$S" "$WS/openms-install" "$OWN" "$WS" >/dev/null 2>&1 || bad "fix (own lib present): non-zero"
got=$(rp "$TOP")
[ "$got" = "$OWN/lib @loader_path/ " ] && ok "own lib present: the foreign one removed" || bad "own lib present: '$got'"
# 6. not Mach-O
{ grep -q 'not a Mach-O' "$WS/openms-install/lib/notes.txt" && cmp -s "$W/class.orig" "$WS/openms-install/lib/Some.class"; } \
  && ok "non-Mach-O files untouched" || bad "non-Mach-O files changed"

# 7. two foreign environments, an executable
O2=$W/elsewhere/micromamba/envs/other/lib; mkdir -p "$O2" "$WS/openms-install/bin"
build_top "$TOP" "$OTHER/lib" "$O2" @loader_path/ || { echo "FAIL: cannot rebuild libtop"; exit 1; }
"$CXX" -o "$WS/openms-install/bin/Tool" "$W/main.cc" -L"$WS/openms-install/lib" -ltop -Wl,-rpath,"$O2" -Wl,-rpath,@loader_path/../lib \
  || { echo "FAIL: cannot build Tool"; exit 1; }
bash "$S" "$WS/openms-install" "$OWN" "$WS" >/dev/null 2>&1 || bad "fix (two foreign envs): non-zero"
got=$(rp "$TOP")
[ "$got" = "$OWN/lib @loader_path/ " ] && ok "two foreign environments: the first replaced, the second removed" || bad "two foreign environments: '$got'"
got=$(rp "$WS/openms-install/bin/Tool")
[ "$got" = "$OWN/lib @loader_path/../lib " ] && ok "executable under bin/: rewritten" || bad "executable: '$got'"
/usr/bin/codesign --verify "$WS/openms-install/bin/Tool" 2>/dev/null && ok "executable: validly signed" || bad "executable: signature"
w=$("$WS/openms-install/bin/Tool" 2>&1)
[ "$w" = own ] && ok "executable: loads this job's libdep" || bad "executable: expected 'own', got '$w'"
# a path that climbs out of a root is foreign
build_top "$TOP" "$WS/../../../FASTag.noindex/home/micromamba/envs/fastag/lib" @loader_path/ || { echo "FAIL: rebuild"; exit 1; }
out=$(bash "$S" --check "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 1 ] && grep -q "searches $WS/\.\./" <<<"$out"; } && ok "a '..' path is not taken as inside a root" \
  || { bad "a '..' path: rc $rc"; echo "$out"; }
# a failing otool is an error, never "no rpaths"
out=$(RPATHS_OTOOL=/usr/bin/false bash "$S" --check "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 1 ] && grep -q "otool -l failed" <<<"$out"; } && ok "a failing otool fails the check" || { bad "failing otool: rc $rc"; echo "$out"; }
# a fat file is refused, not half-checked
lipo -create "$TOP" -output "$WS/openms-install/lib/libfat.dylib" 2>/dev/null || cp "$TOP" "$WS/openms-install/lib/libfat.dylib"
printf '\xca\xfe\xba\xbe\x00\x00\x00\x01' | dd of="$WS/openms-install/lib/libfat.dylib" conv=notrunc 2>/dev/null
out=$(bash "$S" --check "$WS/openms-install" "$OWN" "$WS" 2>&1); rc=$?
{ [ $rc = 1 ] && grep -q "libfat.dylib is a fat Mach-O" <<<"$out"; } && ok "a fat Mach-O is refused" || { bad "fat: rc $rc"; echo "$out"; }

echo "macos_local_rpaths_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
