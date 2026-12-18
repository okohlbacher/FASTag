#!/usr/bin/env bash
# macos-local-share.sh DIR WORKSPACE
#
# The restored OpenMS install DIR (<WORKSPACE>/openms-install) reads its shared
# data (share/OpenMS) from this job's own directories only.
#
# libOpenMS carries the build machine's paths compiled in and probes them
# BEFORE the environment variable OPENMS_DATA_PATH, which OpenMS takes only as
# the last resort (File::getOpenMSDataPath at the pin cabcbfec42: the install
# path <build workspace>/openms-install/share/OpenMS, then the source tree's
# <build workspace>/openms-src/share/OpenMS, then next to the executable, then
# the variable). The macOS install is built on the Studio's runner mac-studio;
# the test runner mac-studio-test is the same macOS user. Whenever a mac-studio
# job had restored OpenMS, this job's FASTag took share/OpenMS from THAT
# workspace, and a run failed when that job's hook emptied it mid-test (ci.yml
# 49922126003, presets_cli_test: "the file '/MAPPING/ms-mapping.xml' could not
# be found. OpenMS searched its shared-data directory '/Users/oliver/gh-runners/
# FASTag.noindex/.../openms-install/share/OpenMS' (via OPENMS_INSTALL_DATA_PATH
# (compiled-in install))"). Setting OPENMS_DATA_PATH cannot fix that.
#
# The build workspace is the install's own compiled-in <W>/<DIR's name>/share/OpenMS
# minus that suffix. When W is not WORKSPACE, every occurrence of W in a Mach-O
# file under DIR is overwritten in place by a path of the same length under
# /nonexistent (no user can create it on macOS): the install, source, build and
# doc paths of OpenMS. Lengths and offsets stay (OpenMS reads some of these
# strings with a compiled-in length). A changed file is re-signed ad hoc (arm64
# runs nothing unsigned) and verified; afterwards no Mach-O under DIR may name
# W. OpenMS's only share/OpenMS is then OPENMS_DATA_PATH, this job's: the step
# output share=env (share=own: OpenMS was built in WORKSPACE), on which ci.yml
# checks that FASTag cannot start without it. Paths of the build runner's
# conda headers stay: they are __FILE__ texts that nothing opens.
#
# As #340's rpath rewrite: test jobs only, after the OpenMS identity was
# recorded and the cache saved (both see the pinned bytes). The real fix is a
# prebuild whose compiled-in paths exist nowhere (at the next OpenMS pin).
# Tools: Apple's /usr/bin/perl and /usr/bin/codesign (the conda environment
# ships sigtool's codesign); SHARE_CODESIGN overrides it (tests).
set -euo pipefail

[ $# = 2 ] || { echo "usage: macos-local-share.sh DIR WORKSPACE" >&2; exit 2; }
dir=${1%/} ws=${2%/}
[ -d "$dir" ] || { echo "::error::macos-local-share: no directory $dir"; exit 1; }
[ -d "$ws" ] || { echo "::error::macos-local-share: no directory $ws"; exit 1; }
PERL=/usr/bin/perl CS=${SHARE_CODESIGN:-/usr/bin/codesign} OUT=${GITHUB_OUTPUT:-/dev/null}
for t in "$PERL" "$CS"; do [ -x "$t" ] || { echo "::error::macos-local-share: no $t"; exit 1; }; done

is_macho() {  # thin or fat Mach-O magic
  case "$(od -An -tx1 -N4 "$1" | tr -d ' \n')" in
    cffaedfe|feedfacf|cefaedfe|feedface|cafebabe|bebafeca|cafebabf|bfbafeca) return 0 ;;
  esac
  return 1
}

flist=$(mktemp)
trap 'rm -f "$flist"' EXIT
find "$dir" -type f -print0 > "$flist" || { echo "::error::find failed under $dir"; exit 1; }
machos=()
while IFS= read -r -d '' f; do is_macho "$f" && machos+=("$f"); done < "$flist"
[ ${#machos[@]} -gt 0 ] || { echo "::error::macos-local-share: no Mach-O file under $dir"; exit 1; }

# The compiled-in install data path: a NUL-terminated string ending in /<name of DIR>/share/OpenMS.
suffix="/$(basename "$dir")/share/OpenMS"
found=$(SUF="$suffix" "$PERL" -0 -ne 'chomp; print "$1\n" if m{^(/[\x20-\x7e]+)\Q$ENV{SUF}\E\z}' "${machos[@]}" | sort -u)
[ -n "$found" ] || { echo "::error::macos-local-share: no compiled-in ...$suffix in the Mach-O files under $dir (OpenMS changed its data path lookup? check before dropping this step)"; exit 1; }
[ "$(printf '%s\n' "$found" | wc -l | tr -d ' ')" = 1 ] || { echo "::error::macos-local-share: more than one build workspace compiled in:"; printf '%s\n' "$found"; exit 1; }
W=$found
own=$(cd "$ws" && pwd -P)
if [ "$W" = "$ws" ] || [ "$W" = "$own" ]; then
  echo "share=own" >> "$OUT"; echo "macos-local-share: OpenMS was built in this workspace ($W): nothing to change"; exit 0
fi
case "$W/" in /nonexistent/*) echo "share=env" >> "$OUT"; echo "macos-local-share: $W exists nowhere: nothing to change"; exit 0 ;; esac
[ ${#W} -ge 12 ] || { echo "::error::macos-local-share: $W is shorter than /nonexistent"; exit 1; }
R=$(N=${#W} "$PERL" -e 'print substr("/nonexistent/" . ("_" x $ENV{N}), 0, $ENV{N})')

changed=0
for f in "${machos[@]}"; do
  LC_ALL=C grep -qaF -- "$W" "$f" || continue
  size=$(wc -c < "$f")
  # -i writes a new file (a new vnode): a loaded or cached image is never patched in place.
  W="$W" R="$R" "$PERL" -0777 -pi -e 's/\Q$ENV{W}\E/$ENV{R}/g' "$f"
  [ "$(wc -c < "$f")" = "$size" ] || { echo "::error::macos-local-share: $f changed its size"; exit 1; }
  "$CS" --force --sign - "$f"
  "$CS" --verify "$f"
  changed=$((changed + 1))
  echo "${f#"$dir"/}: $W -> $R"
  echo "- \`${f#"$dir"/}\`: \`$W\` -> \`$R\`" >> "${GITHUB_STEP_SUMMARY:-/dev/null}"
done
for f in "${machos[@]}"; do
  ! LC_ALL=C grep -qaF -- "$W" "$f" || { echo "::error::macos-local-share: $f still names $W"; exit 1; }
done
echo "share=env" >> "$OUT"
echo "macos-local-share: $changed of ${#machos[@]} Mach-O file(s) under $dir named the build workspace $W; none does now"
