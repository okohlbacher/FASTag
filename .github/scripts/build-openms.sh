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
export DOTNET_ROOT="$RUNNER_TEMP/dotnet-sdk" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
OSX_MIN=()
if [ "$RUNNER_OS" = macOS ]; then
  export MACOSX_DEPLOYMENT_TARGET="$MACOS_MIN_VERSION"
  OSX_MIN=(-DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOS_MIN_VERSION")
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
