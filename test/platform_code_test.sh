#!/usr/bin/env bash
# Usage: platform_code_test.sh SOURCE_DIR
#
# CLI-X-29: platform code does not spread. No source has more operating-system
# or compiler branches than listed here, and a source not listed has none. Put
# what several sources need into src/Platform.cpp, or use OpenMS (PathUtils,
# File, StringUtils). Lower a number when a branch goes; raise one only for
# code that cannot be shared.
set -u
export LC_ALL=C
SRC=${1:?source dir}
GUARD='^[[:space:]]*#[[:space:]]*(if|ifdef|ifndef|elif|elifdef|elifndef)[[:space:](].*(_WIN32|_WIN64|_MSC_VER|__MINGW|__APPLE__|__linux__|__unix__|__GLIBC__|_LIBCPP_VERSION|__GLIBCXX__)'

allowed()
{
  case $1 in
    FASTag.cpp) echo 5 ;;
    FASTagTool.h) echo 3 ;;
    FileIdentity.cpp) echo 5 ;;
    FileIdentity.h) echo 1 ;;
    IndexedMzMLReader.cpp) echo 1 ;;
    MzPeakStream.cpp) echo 4 ;;
    MzQC.cpp) echo 2 ;;
    OutputGuard.cpp) echo 28 ;;
    OutputGuard.h) echo 2 ;;
    Platform.cpp) echo 2 ;;
    ReplaceFile.cpp) echo 2 ;;
    Sha256.cpp) echo 2 ;;
    TaxIndex.cpp) echo 17 ;;
    TaxIndex.h) echo 1 ;;
    ThermoInput.cpp) echo 3 ;;
    buildtaxdb.cpp) echo 3 ;;
    *) echo 0 ;;
  esac
}

fail=0 total=0
for f in "$SRC"/src/*.cpp "$SRC"/src/*.h; do
  name=${f##*/}
  n=$(grep -cE "$GUARD" "$f")
  max=$(allowed "$name")
  total=$((total + n))
  if [ "$n" -gt "$max" ]; then
    echo "FAIL: src/$name has $n platform branches, $max allowed:"
    grep -nE "$GUARD" "$f"
    fail=1
  fi
  # Locale and number parsing per platform: OpenMS::StringUtils has it.
  if grep -nE 'xlocale\.h|strto[df]_l|_create_locale' "$f"; then
    echo "FAIL: src/$name parses numbers per platform; use OpenMS::StringUtils"
    fail=1
  fi
done
[ "$total" -gt 0 ] || { echo "FAIL: no platform branch found in $SRC/src: the pattern or the folder is wrong"; fail=1; }
[ $fail = 0 ] && echo "ok: $total platform branches in src"
exit $fail
