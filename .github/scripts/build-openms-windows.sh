#!/usr/bin/env bash
# The OpenMS build recipe of windows.yml (MSVC): the source patch, configure,
# build and install of the checked-out openms-src into openms-install. Its
# sha256 is part of the OpenMS cache key and the prebuilt asset's name (see
# build-openms.sh). Runs in the conda env (bash -el) after msvc-dev-cmd.
set -euo pipefail
# VersionInfo.cpp embeds __DATE__ and __TIME__. SOURCE_DATE_EPOCH does not
# cover MSVC, so replace that expression with a deterministic string literal.
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-0}"
grep -q 'static const std::string result = std::string(__DATE__) + ", " + __TIME__;' openms-src/src/openms/source/CONCEPT/VersionInfo.cpp
sed -i 's/static const std::string result = std::string(__DATE__) + ", " + __TIME__;/static const std::string result = "Jan_01_1970, 00:00:00";/' openms-src/src/openms/source/CONCEPT/VersionInfo.cpp
# libOpenMS turns MSVC's unused-parameter/-variable warnings into errors, and
# LPWrapper.cpp includes the HiGHS headers OpenMS fetches, which have unused
# parameters (C4100 in Highs.h). Warnings only: they stay warnings here.
grep -q '"/we4100"' openms-src/src/openms/CMakeLists.txt
sed -i -e 's#"/we4100"#"/w14100"#' -e 's#"/we4189"#"/w14189"#' openms-src/src/openms/CMakeLists.txt
DN="${RUNNER_TEMP//\\//}/dotnet-sdk"
export DOTNET_ROOT="$DN" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
# conda's Windows packages live under Library/. Forward slashes: CMake treats
# a backslash in a quoted path as an escape. Not LIB: that is MSVC's library
# search path, and overwriting it leaves link.exe without kernel32.lib.
CLIB="${CONDA_PREFIX//\\//}/Library"
WS="${GITHUB_WORKSPACE//\\//}"
# Git's /usr/bin/link shadows MSVC's link.exe in this login shell.
CLDIR=$(dirname "$(which cl)"); export PATH="$CLDIR:$PATH"
# The flags of ci.yml's OpenMS build, with the conda prefix spelled out for
# Windows. LibXml2 is named directly: CMake's FindLibXml2 does not find
# conda-forge's Windows layout on its own.
cmake -S openms-src -B openms-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl \
  -DCMAKE_INSTALL_PREFIX="$WS/openms-install" \
  -DCMAKE_PREFIX_PATH="$CLIB" \
  -DLIBXML2_INCLUDE_DIR="$CLIB/include/libxml2" \
  -DLIBXML2_LIBRARY="$CLIB/lib/libxml2.lib" \
  -DOPENMS_USE_VCPKG=OFF \
  -DOPENMS_ENABLE_MZPEAK=ON \
  -DARROW_USE_STATIC=OFF \
  -DWITH_GUI=OFF -DPYOPENMS=OFF -DENABLE_DOCS=OFF -DHAS_XSERVER=OFF \
  -DWITH_OPENTIMS=ON -DWITH_THERMO_RAW=ON \
  -DDOTNET_EXECUTABLE="$DN/dotnet.exe" \
  -DMT_ENABLE_OPENMP=ON -DMT_REQUIRE_OPENMP=ON \
  -DBUILD_TOPP_TOOLS=OFF \
  -DINSTALL_OPENMS_EXAMPLES=OFF \
  -DBUILD_TESTING=OFF
cmake --build openms-build --parallel
cmake --install openms-build
