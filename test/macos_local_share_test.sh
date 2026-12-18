#!/usr/bin/env bash
# .github/scripts/macos-local-share.sh (ci.yml's macOS test jobs) on real Mach-O files (macOS only; SKIP 77
# elsewhere). The case of 2026-12-16 in miniature: a "libOpenMS" built in ANOTHER runner's workspace looks for
# share/OpenMS as OpenMS does: the compiled-in install path (its length taken at run time), the compiled-in
# source tree's (its length compiled in), and only then OPENMS_DATA_PATH.
#   1. the defect: the binary of this job reads the other runner's share/OpenMS, OPENMS_DATA_PATH set or not;
#   2. the script rewrites the other workspace in place (the script checks the size; the mode stays), re-signs
#      ad hoc, and no byte of that path remains: the binary still loads, reads this job's OPENMS_DATA_PATH, and
#      finds none without it; the step output says share=env;
#   3. a second run (share=env) and an install built in this job's workspace (share=own) change nothing;
#   4. no compiled-in install path, or a missing argument: it fails.
# Usage: macos_local_share_test.sh SCRIPT [CXX]
set -u
[ "$(uname -s)" = Darwin ] || { echo "SKIP: not macOS"; exit 77; }
S=${1:?script}
CXX=${2:-${CXX:-c++}}
for t in "$CXX" /usr/bin/codesign /usr/bin/perl; do
  command -v "$t" >/dev/null 2>&1 || { echo "SKIP: no $t"; exit 77; }
done
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
T=$(cd "$T" && pwd -P)
passed=0 failed=0
ok() { passed=$((passed + 1)); echo "ok   $1"; }
bad() { failed=$((failed + 1)); echo "FAIL $1"; }

OTHER=$T/FASTag.noindex/_work/FASTag/FASTag
WS=$T/FASTag-test.noindex/_work/FASTag/FASTag
for d in "$OTHER/openms-install" "$OTHER/openms-src" "$WS/openms-install"; do
  mkdir -p "$d/share/OpenMS/CHEMISTRY" && : > "$d/share/OpenMS/CHEMISTRY/unimod.xml"
done
mkdir -p "$WS/openms-install/lib" "$WS/bin"
LIB=$WS/openms-install/lib/libOpenMS.dylib
cat > "$T/lib.cc" <<'EOF'
#include <cstdlib>
#include <string>
#include <sys/stat.h>
static bool has_data(const std::string& p) { struct stat st; return ::stat((p + "/CHEMISTRY/unimod.xml").c_str(), &st) == 0; }
extern "C" const char* data_path() {
  static std::string r;
  const char* volatile i = INSTALL_DATA;
  r = std::string(i);
  if (has_data(r)) return r.c_str();
  r = BUILD_DATA;
  if (has_data(r)) return r.c_str();
  const char* e = std::getenv("OPENMS_DATA_PATH");
  r = e ? e : "";
  return has_data(r) ? r.c_str() : "none";
}
EOF
build_lib() { # $1 = the workspace it was built in
  "$CXX" -dynamiclib -o "$LIB" -install_name @rpath/libOpenMS.dylib "$T/lib.cc" \
    -DINSTALL_DATA="\"$1/openms-install/share/OpenMS\"" -DBUILD_DATA="\"$1/openms-src/share/OpenMS\""
}
build_lib "$OTHER" || { echo "FAIL: cannot build libOpenMS"; exit 1; }
printf '#include <cstdio>\nextern "C" const char* data_path();\nint main() { std::puts(data_path()); }\n' > "$T/main.cc"
"$CXX" -o "$WS/bin/main" "$T/main.cc" -L"$WS/openms-install/lib" -lOpenMS -Wl,-rpath,"$WS/openms-install/lib" \
  || { echo "FAIL: cannot build main"; exit 1; }
OWN=$WS/openms-install/share/OpenMS
run() { OPENMS_DATA_PATH=$OWN "$WS/bin/main" 2>&1; }
# The script's step output and summary go here (never to those of a CI step running ctest).
export GITHUB_OUTPUT=$T/output GITHUB_STEP_SUMMARY=$T/summary
share() { : > "$GITHUB_OUTPUT"; bash "$S" "$WS/openms-install" "$WS" 2>&1; }
said() { [ "$(cat "$GITHUB_OUTPUT")" = "share=$1" ]; }

# 1. the defect
[ "$(run)" = "$OTHER/openms-install/share/OpenMS" ] && ok "before: the other runner's install share/OpenMS wins over OPENMS_DATA_PATH" \
  || bad "before: got '$(run)'"
mv "$OTHER/openms-install" "$T/away"
[ "$(run)" = "$OTHER/openms-src/share/OpenMS" ] && ok "before: then the other runner's source tree" || bad "before (src): got '$(run)'"
mv "$T/away" "$OTHER/openms-install"

# 2. the rewrite
mode=$(stat -f %Lp "$LIB")
out=$(share); rc=$?
{ [ $rc = 0 ] && grep -q "1 of 1 Mach-O" <<<"$out" && said env; } && ok "the script rewrites the one Mach-O (share=env)" \
  || { bad "rewrite: rc $rc"; echo "$out"; }
[ "$(stat -f %Lp "$LIB")" = "$mode" ] && ok "same mode" || bad "mode changed"
LC_ALL=C grep -qaF "$OTHER" "$LIB" && bad "the other workspace is still named" || ok "no byte names the other workspace"
/usr/bin/codesign --verify "$LIB" 2>/dev/null && ok "signed (ad hoc)" || bad "not validly signed"
[ "$(run)" = "$OWN" ] && ok "after: this job's OPENMS_DATA_PATH" || bad "after: got '$(run)'"
[ "$(env -u OPENMS_DATA_PATH "$WS/bin/main" 2>&1)" = none ] && ok "after: no share/OpenMS without OPENMS_DATA_PATH" \
  || bad "after, no env: got '$(env -u OPENMS_DATA_PATH "$WS/bin/main" 2>&1)'"

# 3. nothing to change
sum=$(shasum "$LIB")
out=$(share); rc=$?
{ [ $rc = 0 ] && grep -q "nothing to change" <<<"$out" && [ "$(shasum "$LIB")" = "$sum" ] && said env; } \
  && ok "a second run changes nothing (share=env)" || { bad "second run: rc $rc"; echo "$out"; }
build_lib "$WS" || { echo "FAIL: cannot rebuild libOpenMS"; exit 1; }
sum=$(shasum "$LIB")
out=$(share); rc=$?
{ [ $rc = 0 ] && grep -q "nothing to change" <<<"$out" && [ "$(shasum "$LIB")" = "$sum" ] && said own; } \
  && ok "an install built in this workspace is left alone (share=own)" || { bad "own: rc $rc"; echo "$out"; }

# 4. failures
"$CXX" -dynamiclib -o "$LIB" -install_name @rpath/libOpenMS.dylib "$T/lib.cc" -DINSTALL_DATA='"share/OpenMS"' -DBUILD_DATA='""' \
  || { echo "FAIL: cannot rebuild libOpenMS"; exit 1; }
out=$(share); rc=$?
{ [ $rc = 1 ] && grep -q "no compiled-in" <<<"$out" && [ ! -s "$GITHUB_OUTPUT" ]; } && ok "no compiled-in install path: fails" \
  || { bad "none: rc $rc"; echo "$out"; }
bash "$S" "$WS/openms-install" > /dev/null 2>&1; rc=$?
[ $rc = 2 ] && ok "a missing argument: usage" || bad "missing argument: rc $rc"

echo "macos_local_share_test: $passed passed, $failed failed"
[ "$failed" = 0 ]
