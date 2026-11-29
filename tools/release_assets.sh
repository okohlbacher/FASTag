#!/usr/bin/env bash
# The version in release file names, for ci.yml and windows.yml.
#
#   release_assets.sh version [TAG]
#       Prints the version the release files carry (1.15.0, no leading v):
#       TAG without its v when TAG is given (a v* tag build or windows.yml's
#       release_tag), else project(FASTag VERSION ...) in CMakeLists.txt (a
#       dry run or a branch build). A TAG that disagrees with CMakeLists.txt
#       is an error: the files would be named after a version they are not.
#
#   release_assets.sh check VERSION [NAME ...]
#       Fails when a release asset name does not carry VERSION. Names come
#       from the arguments, or one per line on stdin when none are given.
#       Accepted: FASTag-VERSION-<variant>.<ext> and Debian's
#       fastag-gui_VERSION_<arch>.deb.
#
#   release_assets.sh expected VERSION [unix|windows|all]
#       Prints the release's files, one per line: the fixed set every
#       release carries (14 from ci.yml, 2 from windows.yml, 16 in all; the
#       AppImages included -- they are release gates since 1.16.5). The
#       candidate manifests, the promotion and the publisher all require
#       exactly this set.
set -euo pipefail

here=$(cd "$(dirname "$0")/.." && pwd)

cmake_version() {
  sed -n 's/^project(FASTag VERSION \([0-9.]*\).*/\1/p' "$here/CMakeLists.txt"
}

case "${1:-}" in
  version)
    want=$(cmake_version)
    [ -n "$want" ] || { echo "::error::no project(FASTag VERSION ...) in CMakeLists.txt" >&2; exit 1; }
    tag="${2:-}"
    if [ -n "$tag" ]; then
      [[ "$tag" == v* ]] || { echo "::error::tag '$tag' does not start with v" >&2; exit 1; }
      [ "${tag#v}" = "$want" ] || {
        echo "::error::tag $tag does not match CMakeLists.txt version $want" >&2; exit 1; }
    fi
    echo "$want"
    ;;
  check)
    v="${2:-}"
    [ -n "$v" ] || { echo "usage: $0 check VERSION [NAME ...]" >&2; exit 2; }
    shift 2
    if [ $# -eq 0 ]; then
      names=()
      while IFS= read -r n; do [ -n "$n" ] && names+=("$n"); done
    else
      names=("$@")
    fi
    [ ${#names[@]} -gt 0 ] || { echo "::error::no asset names to check" >&2; exit 1; }
    bad=0
    for n in "${names[@]}"; do
      case "$n" in
        "FASTag-$v-"?*|"fastag-gui_${v}_"?*.deb) echo "ok       $n" ;;
        *) echo "::error::release asset '$n' does not carry version $v (want FASTag-$v-<variant>.<ext>)"; bad=1 ;;
      esac
    done
    exit $bad
    ;;
  expected)
    v="${2:-}"; which="${3:-all}"
    [[ "$v" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "usage: $0 expected VERSION [unix|windows|all]" >&2; exit 2; }
    unix() {
      for a in linux-x64.tar.gz linux-arm64.tar.gz macos-arm64.dmg gui-macos-arm64.dmg \
               gui-linux-x64.tar.gz gui-linux-arm64.tar.gz gui-linux-x64.AppImage gui-linux-arm64.AppImage \
               taxonomy-k7.tar.gz taxonomy-k7.tar.gz.sha256 taxonomy-k7.tar.xz taxonomy-k7.tar.xz.sha256; do
        echo "FASTag-$v-$a"
      done
      echo "fastag-gui_${v}_amd64.deb"; echo "fastag-gui_${v}_arm64.deb"
    }
    windows() { echo "FASTag-$v-windows-x64.zip"; echo "FASTag-$v-gui-windows-x64-setup.exe"; }
    case "$which" in
      unix) unix ;; windows) windows ;; all) unix; windows ;;
      *) echo "usage: $0 expected VERSION [unix|windows|all]" >&2; exit 2 ;;
    esac | LC_ALL=C sort
    ;;
  *)
    echo "usage: $0 version [TAG] | check VERSION [NAME ...] | expected VERSION [unix|windows|all]" >&2
    exit 2
    ;;
esac
