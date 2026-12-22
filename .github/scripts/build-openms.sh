#!/usr/bin/env bash
# The OpenMS build recipe of ci.yml (Linux, macOS): configure, build and
# install the checked-out openms-src into openms-install. Its sha256 is part
# of the OpenMS cache key and of the prebuilt asset's name, so a changed
# recipe never reuses an install built by the old one. Runs in the conda env
# (bash -el); needs RUNNER_TEMP (the .NET SDK there), MACOS_MIN_VERSION,
# CONDA_PREFIX and GITHUB_WORKSPACE.
#
# The flags the cluster build of this commit used, minus the TOPP tools:
# FASTag links libOpenMS and OpenMS_CLI, which build without them. No GUI,
# pyOpenMS, docs or tests. The vendor readers ON (1.15.2): timsTOF (opentims)
# and Thermo (bridge, built by the SDK; DOTNET_ROOT for its build-time runs).
# mzPeak ON (the vendored library); Arrow shared, from conda.
set -euo pipefail
# VersionInfo.cpp embeds __DATE__ and __TIME__. A fixed default epoch makes
# source-built installs reproducible across runners and repeated cold builds.
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-0}"
export DOTNET_ROOT="$RUNNER_TEMP/dotnet-sdk" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
OSX_MIN=()
if [ "$RUNNER_OS" = macOS ]; then
  export MACOSX_DEPLOYMENT_TARGET="$MACOS_MIN_VERSION"
  # Relocatable rpaths (doc/CI.md "Two runners"): OpenMS's default macOS
  # install rpath holds the build tree's lib and, through
  # CMAKE_INSTALL_RPATH_USE_LINK_PATH, the build runner's conda env lib, so a
  # job on the other Studio runner loaded the BUILD runner's libxml2 (#340).
  # With only @loader_path/ the libraries find their siblings, and their
  # conda dependencies through the loading executable's own LC_RPATHs.
  # conda-forge's compiler activation also exports -Wl,-rpath,$CONDA_PREFIX/lib
  # in LDFLAGS, which the linker writes whatever CMake says (PR #342's first
  # build kept exactly that rpath): drop every -Wl,-rpath,... word here.
  ldflags="" dropped=""
  for w in ${LDFLAGS:-}; do
    case $w in -Wl,-rpath,*) dropped="$dropped $w" ;; *) ldflags="$ldflags $w" ;; esac
  done
  export LDFLAGS="${ldflags# }"
  echo "LDFLAGS for OpenMS: $LDFLAGS (dropped:${dropped:- none})"
  OSX_MIN=(-DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOS_MIN_VERSION"
           -DCMAKE_INSTALL_RPATH=@loader_path/ -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=OFF)
fi
cmake -S openms-src -B openms-build -G Ninja "${OSX_MIN[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$GITHUB_WORKSPACE/openms-install" \
  -DCMAKE_PREFIX_PATH="$CONDA_PREFIX" \
  -DOPENMS_USE_VCPKG=OFF \
  -DOPENMS_ENABLE_MZPEAK=ON \
  -DARROW_USE_STATIC=OFF \
  -DWITH_GUI=OFF -DPYOPENMS=OFF -DENABLE_DOCS=OFF -DHAS_XSERVER=OFF \
  -DWITH_OPENTIMS=ON -DWITH_THERMO_RAW=ON \
  -DDOTNET_EXECUTABLE="$RUNNER_TEMP/dotnet-sdk/dotnet" \
  -DMT_ENABLE_OPENMP=ON -DMT_REQUIRE_OPENMP=ON \
  -DBUILD_TOPP_TOOLS=OFF \
  -DINSTALL_OPENMS_EXAMPLES=OFF \
  -DBUILD_TESTING=OFF
# One job per core: some OpenMS translation units need well over a gigabyte,
# and the macOS runner has 7 GB for 3 cores.
cmake --build openms-build --parallel "$(getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu)"
cmake --install openms-build
# macOS: the install must carry no absolute LC_RPATH (see above); fails closed,
# before the OpenMS identity is recorded and the install cached.
# The file list first, so a failed find stops here instead of checking a
# partial list; a failed `file` or `otool` stops too (set -e on assignments).
if [ "$RUNNER_OS" = macOS ]; then
  bad=0 n=0 list=$(mktemp)
  find "$GITHUB_WORKSPACE/openms-install" -type f -print0 > "$list"
  while IFS= read -r -d '' f; do
    kind=$(/usr/bin/file -b "$f")
    case $kind in *Mach-O*) n=$((n + 1)) ;; *) continue ;; esac
    rp=$(/usr/bin/otool -l "$f" | awk '/LC_RPATH/{g=1;next} g&&/^ *path /{sub(/^ *path /,""); sub(/ \(offset [0-9]+\)$/,""); print; g=0}')
    abs=$(printf '%s\n' "$rp" | grep '^/' || true)
    [ -z "$abs" ] || { echo "::error::absolute LC_RPATH in $f: $abs"; bad=1; }
  done < "$list"
  rm -f "$list"
  [ "$n" -gt 0 ] || { echo "::error::no Mach-O file under openms-install"; exit 1; }
  [ "$bad" = 0 ] || exit 1
  echo "openms-install: $n Mach-O files, no absolute LC_RPATH"
fi
