# Copyright (c) 2026 Oliver Kohlbacher and contributors
# SPDX-License-Identifier: BSD-3-Clause
# $Maintainer: Oliver Kohlbacher $
# $Authors: Oliver Kohlbacher $

# 3.28: the floor .github/env/openms.yml (and so every CI and release build)
# guarantees; README, BUILDING.md and BOM.md state the same.
cmake_minimum_required(VERSION 3.28 FATAL_ERROR)
project(FASTag VERSION 1.29.1 LANGUAGES CXX)
# Policy CMP0155 (NEW from 3.28) would scan every C++23 source for module
# imports, which needs clang-scan-deps beside clang; FASTag uses no modules.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# The GUI carries that version in four more files; a bump that misses one
# fails here rather than shipping (cmake/version-guard.cmake says why).
include(cmake/version-guard.cmake)

# OpenMS 3.7 requires C++23 of every target that links it.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE AND NOT DEFINED CURL_LIBRARY)
  # Resolve curl to the macOS SDK, as OpenMS itself does.
  #
  # OpenMSConfig.cmake pulls in CURL transitively, and CMake searches frameworks
  # first on macOS, so a third-party /Library/Frameworks/libcurl.framework
  # shadows the SDK libcurl that libOpenMS.dylib actually links. The result is a
  # binary carrying an @rpath reference to a framework on no rpath, which dies at
  # startup. Note the SDK ships a .tbd stub, not a .dylib; pointing at
  # /usr/lib/libcurl.4.dylib instead leaves CURL::libcurl undefined.
  execute_process(COMMAND xcrun --show-sdk-path
                  OUTPUT_VARIABLE _sdk OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(_sdk AND EXISTS "${_sdk}/usr/lib/libcurl.tbd")
    set(CURL_LIBRARY "${_sdk}/usr/lib/libcurl.tbd" CACHE FILEPATH "curl (macOS SDK)")
    set(CURL_INCLUDE_DIR "${_sdk}/usr/include" CACHE PATH "curl headers (macOS SDK)")
  endif()
endif()

# Version is checked after the fact, not in find_package.
#
# OpenMS ships a SameMinorVersion config-version file, so find_package(OpenMS 3.7)
# would reject 3.8 outright -- a MINIMUM version cannot be expressed through
# find_package at all. Ask for any OpenMS and enforce the floor ourselves.
# 3.7 (develop) is the first with MzPeakFile and the OpenMS_CLI library.
find_package(OpenMS REQUIRED)
if(OpenMS_VERSION VERSION_LESS 3.7 OR NOT TARGET OpenMS_CLI)
  message(FATAL_ERROR "FASTag needs OpenMS >= 3.7 with OpenMS_CLI (found ${OpenMS_VERSION}).")
endif()
message(STATUS "FASTag: using OpenMS ${OpenMS_VERSION} (${OpenMS_DIR})")
# PeakFileOptions::setSkipPeaksMSLevels (OpenMS/OpenMS#11084): mzPeak input then does not convert the MS1 peaks,
# which FASTag never reads. An OpenMS without it still builds FASTag (the peaks are decoded and dropped).
include(CheckCXXSourceCompiles)
unset(FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS CACHE) # (checked on every configure: the OpenMS may have changed)
# the imported target: try_compile() takes an ALIAS (OpenMS) only from CMake 3.29
if(TARGET OpenMS::OpenMS)
  set(CMAKE_REQUIRED_LIBRARIES OpenMS::OpenMS)
else()
  set(CMAKE_REQUIRED_LIBRARIES OpenMS)
endif()
check_cxx_source_compiles("#include <OpenMS/FORMAT/OPTIONS/PeakFileOptions.h>
int main() { OpenMS::PeakFileOptions o; o.setSkipPeaksMSLevels({1}); return o.containsSkipPeaksMSLevel(1) ? 0 : 1; }"
  FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS)
# OnDiscMzPeakExperiment (an OpenMS with random access to mzPeak spectra): mzPeak input can then be read by index,
# each tagging thread through its own reader (MzPeakRandomAccess: the default above 8 tagging threads, and
# FASTAG_MZPEAK_PATH=random; FASTAG_MZPEAK_PATH=stream keeps the stream). Without it, the stream only. CI's OpenMS
# (ci.yml OPENMS_REF since 1.23.1, OpenMS/OpenMS#11233's head on 2026-12-14) has it, so CI compiles MzPeakRandomAccess
# and runs mzpeak_random_test and mzpeak_passes_test (which runs every scenario by index too); the pin of 1.22.0-1.23.0,
# efc0382897, had none.
unset(FASTAG_HAVE_MZPEAK_RANDOM_ACCESS CACHE)
check_cxx_source_compiles("#include <OpenMS/FORMAT/OnDiscMzPeakExperiment.h>
int main() { OpenMS::OnDiscMzPeakExperiment e; return e.isOpen() ? 1 : 0; }"
  FASTAG_HAVE_MZPEAK_RANDOM_ACCESS)
# An OpenMS whose MzPeakFile keeps each decoding thread's reader across batches (OpenMS 79ddabaf59): mzPeak input may
# then decode with up to 64 threads (src/FASTag.cpp, mzpeak_decode_threads). Without it MzPeakFile rebuilds every
# thread's reader for each batch, more decoding threads read slower (dax, 64 threads, pin-like OpenMS: 10.7 s with
# cap 64 against 4.4 s with 8), and FASTag keeps 8. 79ddabaf59 changed no installed header (its
# Spectra::metadata_map() is in the vendored mzPeak library, whose headers are never installed), so this checks a
# stand-in: MzPeakFile::setSpectrumIndices() (OpenMS 375426dc46). Nothing in the code ties the two; the only link is
# that 375426dc46 sits after 79ddabaf59 on the same OpenMS branch (OpenMS/OpenMS#11233, not yet in develop). An
# OpenMS with the readers but without the method keeps 8: slower at 32 threads and up, never wrong. CI's OpenMS has
# both since 1.23.1 (the pin of 1.22.0-1.23.0, efc0382897, had neither). Replace this check with a marker of
# 79ddabaf59 itself once it is upstream.
unset(FASTAG_HAVE_MZPEAK_PERSISTENT_READERS CACHE)
check_cxx_source_compiles("#include <OpenMS/FORMAT/MzPeakFile.h>
int main() { OpenMS::MzPeakFile f; f.setSpectrumIndices({0}); return f.hasSpectrumIndices() ? 0 : 1; }"
  FASTAG_HAVE_MZPEAK_PERSISTENT_READERS)
unset(FASTAG_HAVE_MZPEAK_STORE_STREAMING CACHE)
check_cxx_source_compiles("#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/METADATA/ExperimentalSettings.h>
int main() {
  OpenMS::MzPeakFile().storeStreaming({}, OpenMS::ExperimentalSettings{},
    []() -> const OpenMS::MSSpectrum* { return nullptr; });
}" FASTAG_HAVE_MZPEAK_STORE_STREAMING)
unset(CMAKE_REQUIRED_LIBRARIES)
if(FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS)
  add_compile_definitions(FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS)
else()
  message(WARNING "FASTag: this OpenMS has no PeakFileOptions::setSkipPeaksMSLevels; mzPeak input converts the MS1 peaks it drops")
endif()
if(FASTAG_HAVE_MZPEAK_RANDOM_ACCESS)
  add_compile_definitions(FASTAG_HAVE_MZPEAK_RANDOM_ACCESS)
endif()
if(FASTAG_HAVE_MZPEAK_PERSISTENT_READERS)
  add_compile_definitions(FASTAG_HAVE_MZPEAK_PERSISTENT_READERS)
  message(STATUS "FASTag: mzPeak decodes with up to 64 threads (OpenMS has MzPeakFile::setSpectrumIndices)")
else()
  message(STATUS "FASTag: mzPeak decodes with up to 8 threads (OpenMS has no MzPeakFile::setSpectrumIndices)")
endif()

# OpenMP, declared rather than inherited.
#
# The parallel loop is the tool's central performance claim, and it was working
# only because OpenMS happened to propagate the flags transitively. A clean build
# against an OpenMS that did not would compile silently -- the #pragmas become
# no-ops and the omp_* fallback stubs in FASTagTool.h return 1 -- producing a
# correct but SERIAL binary that still claims to scale. Ask explicitly, and say
# so when it is missing.
find_package(OpenMP)
if(OpenMP_CXX_FOUND)
  message(STATUS "FASTag: OpenMP ${OpenMP_CXX_VERSION} -- parallel over spectra")
else()
  message(WARNING "FASTag: no OpenMP. The build is correct but SERIAL; -threads "
                  "will have no effect and README.md's performance figures do "
                  "not apply.")
endif()

# No fused multiply-add contraction in any FASTag target, so every platform
# evaluates what the source says and all produce the same tags. Clang contracts
# a * b + c by default and GCC does whenever the target has FMA (arm64 always,
# x86-64 with -march=haswell or later); MSVC x64 does not. One rounding step is
# enough to flip a tolerance test: on PXD063151 scan=1201892,
# `precursor_mz * charge - charge * PROTON` came out 1 ulp lower on Apple
# silicon, a complement pair exactly 0.02 Da apart then passed the complement
# test, and every E-value of that spectrum moved 5-9x. It also keeps the
# deisotoper port bit-identical to OpenMS (deisotoper_test) and the digest
# reports equal to prose-auto's Python arithmetic. Before any target, so all
# of them get it.
if(NOT MSVC)
  add_compile_options(-ffp-contract=off)
endif()

# fastag_core sources. 1.12 clusters add their sources only to their own
# anchored list, in the fixed order E, A, D, F (E data types and acquisition,
# A identification and search hand-off, D organism and run chemistry, F quality
# control).
set(FASTAG_CORE_SOURCES src/FASTagger.cpp src/AveragineDeisotoper.cpp src/Digest.cpp src/DigestReport.cpp src/DigestQuality.cpp src/FastaFilter.cpp src/ProteomeIndex.cpp src/ReconIds.cpp src/ShiftSurvey.cpp src/ShiftCompose.cpp src/TagRecon.cpp src/TaxDeconv.cpp src/TaxIndex.cpp src/TaxStats.cpp)
# ---- 1.12 E: core sources ----
set(FASTAG_CORE_SOURCES_E src/Acquisition.cpp src/Centroid.cpp src/PrecursorHypotheses.cpp)
# ---- 1.12 A: core sources ----
set(FASTAG_CORE_SOURCES_A src/Shortlist.cpp src/SearchConfig.cpp)
# ---- 1.12 D: core sources ----
set(FASTAG_CORE_SOURCES_D src/SpeciesLookup.cpp src/SpeciesCall.cpp src/AlkylationCall.cpp src/AlkylationTags.cpp src/Sha256.cpp src/Sha512.cpp)
# ---- 1.12 F: core sources ----
set(FASTAG_CORE_SOURCES_F src/OutputGuard.cpp src/ReplaceFile.cpp src/CensusIds.cpp src/CensusScore.cpp
    src/ThermoInput.cpp)  # 1.16: Thermo .raw input (WITH_THERMO_RAW)
# ---- 1.13: core sources ----
set(FASTAG_CORE_SOURCES_113 src/Cleavage.cpp)
# ---- 1.16: core sources ----
# Bruker timsTOF input through OpenMS's BrukerTimsFile (WITH_OPENTIMS).
set(FASTAG_CORE_SOURCES_116 src/BrukerInput.cpp)
# 1.24: gzip-compressed spectra input (.mzML.gz, .mgf.gz), streamed through zlib (access points).
set(FASTAG_CORE_SOURCES_124 src/GzipInput.cpp src/GzipMzML.cpp)
# 1.26: which file an input path names, pinned at the first open and checked at every later one.
set(FASTAG_CORE_SOURCES_126 src/FileIdentity.cpp src/Platform.cpp)
# ---- SILAC from MS1 precursor pairs: core sources ----
# Formats 3 and 4 (1.17-1.20) were removed in 1.21; experimental SILAC (FASTAG_LABEL_FORMAT=5, development only) reads it.
set(FASTAG_CORE_SOURCES_SILAC3 src/SilacPairs.cpp)
# ---- 1.16 QC: core sources ----
set(FASTAG_CORE_SOURCES_QC src/RunQC.cpp src/QCMonitor.cpp src/MzQC.cpp src/MzQCRead.cpp)
# ---- subsumed tags and terminal anchors: core sources ----
set(FASTAG_CORE_SOURCES_TERM src/Terminus.cpp)
add_library(fastag_core STATIC ${FASTAG_CORE_SOURCES}
            ${FASTAG_CORE_SOURCES_E} ${FASTAG_CORE_SOURCES_A} ${FASTAG_CORE_SOURCES_D} ${FASTAG_CORE_SOURCES_F}
            ${FASTAG_CORE_SOURCES_113} ${FASTAG_CORE_SOURCES_116} ${FASTAG_CORE_SOURCES_SILAC3} ${FASTAG_CORE_SOURCES_QC}
            ${FASTAG_CORE_SOURCES_TERM} ${FASTAG_CORE_SOURCES_124} ${FASTAG_CORE_SOURCES_126})
target_include_directories(fastag_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
target_link_libraries(fastag_core PUBLIC OpenMS)
# The Thermo bridge OpenMS loads, linked here too so that the reader check
# (Thermo::readerMissing) asks it where it looks for its managed half.
if(TARGET OpenMS::openms_thermo_bridge)
  get_target_property(FASTAG_THERMO_BRIDGE_TYPE OpenMS::openms_thermo_bridge TYPE)
  if(FASTAG_THERMO_BRIDGE_TYPE STREQUAL "SHARED_LIBRARY")
    target_link_libraries(fastag_core PRIVATE OpenMS::openms_thermo_bridge)
    target_compile_definitions(fastag_core PRIVATE FASTAG_THERMO_BRIDGE=1)
  endif()
endif()
# Boost.Math (header-only) for the scoring tails. Named here rather than
# taken through OpenMS's target, which carries no Boost include path on
# Windows.
find_package(Boost 1.81 CONFIG REQUIRED)
target_link_libraries(fastag_core PRIVATE Boost::headers)
if(OpenMP_CXX_FOUND)
  # ProteomeIndex sorts its suffix-array buckets in parallel.
  target_link_libraries(fastag_core PRIVATE OpenMP::OpenMP_CXX)
endif()


# mzPeak in and out goes through OpenMS's MzPeakFile; an OpenMS built without
# it (OPENMS_ENABLE_MZPEAK=OFF) gives a FASTag that refuses .mzpeak.
# zlib for the direct mzML peak decoder (src/MzMLDirectDecoder.cpp); OpenMS
# links the same library.
find_package(ZLIB REQUIRED)
# zstd for the packed taxonomy index (tax_k7.ftz, src/TaxIndex.cpp). The same
# conda-forge library OpenMS links (libOpenMS already depends on it, so the
# bundles carry it); its CMake package where it has one, else a plain search.
find_package(zstd CONFIG QUIET)
if(TARGET zstd::libzstd_shared)
  set(FASTAG_ZSTD zstd::libzstd_shared)
elseif(TARGET zstd::libzstd)
  set(FASTAG_ZSTD zstd::libzstd)
else()
  find_path(FASTAG_ZSTD_INCLUDE zstd.h REQUIRED)
  find_library(FASTAG_ZSTD_LIB NAMES zstd libzstd zstd_static REQUIRED)
  add_library(fastag_zstd UNKNOWN IMPORTED)
  set_target_properties(fastag_zstd PROPERTIES IMPORTED_LOCATION "${FASTAG_ZSTD_LIB}"
                        INTERFACE_INCLUDE_DIRECTORIES "${FASTAG_ZSTD_INCLUDE}")
  set(FASTAG_ZSTD fastag_zstd)
endif()
message(STATUS "zstd for the packed taxonomy index: ${FASTAG_ZSTD}")
find_package(Threads REQUIRED)
target_link_libraries(fastag_core PRIVATE ${FASTAG_ZSTD} Threads::Threads ZLIB::ZLIB)
if(WIN32)
  # The cache folder's owner check (GetSecurityInfo, the process token).
  target_link_libraries(fastag_core PRIVATE advapi32)
endif()

# ---- 1.12 G: executable sources ----
# G1: -probe_input and -dump_spectrum, which read through the readers below.
set(FASTAG_EXE_SOURCES_G src/InputProbe.cpp)
# 1.21: the removed option names and values (data/cli/removed-options.tsv, one
# declaration for the CLI, the app and the CHANGELOG), compiled in.
set(FASTAG_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${FASTAG_GENERATED_DIR}")
add_custom_command(
  OUTPUT "${FASTAG_GENERATED_DIR}/RemovedOptionsTable.inc"
  COMMAND "${CMAKE_COMMAND}" -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/data/cli/removed-options.tsv
          -DDST=${FASTAG_GENERATED_DIR}/RemovedOptionsTable.inc -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-lines.cmake
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/cli/removed-options.tsv" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-lines.cmake"
  COMMENT "Embedding data/cli/removed-options.tsv")
add_custom_command(
  OUTPUT "${FASTAG_GENERATED_DIR}/PresetsTable.inc"
  COMMAND "${CMAKE_COMMAND}" -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/data/cli/presets.tsv
          -DDST=${FASTAG_GENERATED_DIR}/PresetsTable.inc -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-lines.cmake
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/cli/presets.tsv" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed-lines.cmake"
  COMMENT "Embedding data/cli/presets.tsv")
add_executable(FASTag src/FASTag.cpp src/FASTagOptions.cpp src/FASTagReports.cpp src/FASTagModes.cpp src/FASTagSpecies.cpp
               src/IndexedMzMLReader.cpp src/MzMLDirectDecoder.cpp src/MgfReader.cpp src/MzPeakStream.cpp
               src/AcquisitionProbe.cpp src/MzPeakEmbed.cpp src/RemovedOptions.cpp src/Presets.cpp
               "${FASTAG_GENERATED_DIR}/RemovedOptionsTable.inc" "${FASTAG_GENERATED_DIR}/PresetsTable.inc" ${FASTAG_EXE_SOURCES_G})
target_include_directories(FASTag PRIVATE "${FASTAG_GENERATED_DIR}")

# mimalloc on Windows, with redirection of the C runtime heap.
#
# The mzML read decodes each spectrum through OpenMS's MzMLSpectrumDecoder,
# which builds and frees a libxml2 document tree: about 610 small heap
# allocations per spectrum, all through UCRT malloc into the one Windows
# process heap. That heap's cost grows when several cores allocate at once
# (read time x1.12 from 1 to 2 cores on a GitHub runner, x2.0 from 1 to 12
# threads on a 12-core Ryzen); with mimalloc the growth is gone (x1.01) and a
# single thread reads 23-25% faster. The segment heap was slower. Linux and
# macOS allocators do not show the effect, so this is MSVC only. (These
# numbers predate the direct peak decoder of 1.11, which skips the libxml2
# tree for the common array layouts; spectra it declines still take the
# OpenMS path, and tagging allocates per spectrum too.)
#
# It has to be the REDIRECT variant: most of those allocations are made in
# libxml2.dll and OpenMS.dll, not in FASTag.exe, so linking mimalloc's
# malloc into the executable alone changes nothing (measured: the mimalloc
# binary with redirection switched off behaves like the plain heap).
# mimalloc.dll, loaded with the executable, has mimalloc-redirect.dll patch
# ucrtbase's malloc/free for every module of the process. Requirements
# (mimalloc's bin/readme.md): the dynamic CRT (/MD, CMake's default), the
# import of mimalloc.dll early in the executable's import table (it is the
# first library linked, and /INCLUDE:mi_version keeps the import), and both
# DLLs next to the executable -- copied there after every build, shipped
# there by .github/workflows/windows.yml. test/mimalloc_redirect_test.sh
# asserts the redirection in the build tree, the workflow in the bundle.
#
# Pinned source tarball and hash; mimalloc-redirect.dll is the prebuilt
# binary mimalloc ships in bin/ (MIT, as the rest of mimalloc). Allocation
# order does not change any result: every output is byte-identical with and
# without it (the ctest checks one run each way, threads_test and the rest
# run the redirected binary). Off: -DFASTAG_MIMALLOC=OFF at configure time,
# or MIMALLOC_DISABLE_REDIRECT=1 in the environment of a shipped binary.
include(CMakeDependentOption)
cmake_dependent_option(FASTAG_MIMALLOC
  "Windows: link mimalloc and redirect the C runtime heap of all modules to it" ON "MSVC" OFF)
if(FASTAG_MIMALLOC)
  include(FetchContent)
  set(MI_BUILD_SHARED ON)
  set(MI_BUILD_STATIC OFF)
  set(MI_BUILD_OBJECT OFF)
  set(MI_BUILD_TESTS OFF)
  set(MI_OVERRIDE ON)
  set(MI_WIN_REDIRECT ON)
  # EXCLUDE_FROM_ALL keeps mimalloc's headers, static targets and CMake
  # package out of `cmake --install`; the two DLLs FASTag needs are installed
  # below.
  FetchContent_Declare(mimalloc
    URL https://github.com/microsoft/mimalloc/archive/refs/tags/v2.2.4.tar.gz
    URL_HASH SHA256=754a98de5e2912fddbeaf24830f982b4540992f1bab4a0a8796ee118e0752bda
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(mimalloc)
  if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "ARM64")
    set(_fastag_mi_redirect "${mimalloc_SOURCE_DIR}/bin/mimalloc-redirect-arm64.dll")
  elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(_fastag_mi_redirect "${mimalloc_SOURCE_DIR}/bin/mimalloc-redirect32.dll")
  else()
    set(_fastag_mi_redirect "${mimalloc_SOURCE_DIR}/bin/mimalloc-redirect.dll")
  endif()
  if(NOT EXISTS "${_fastag_mi_redirect}")
    message(FATAL_ERROR "FASTag: ${_fastag_mi_redirect} missing from the mimalloc source")
  endif()
  # First in the link line, so first among the imported DLLs.
  target_link_libraries(FASTag PRIVATE mimalloc)
  target_link_options(FASTag PRIVATE "/INCLUDE:mi_version")
  # FASTAG_TIMING reports mi_version() and mi_is_redirected() (src/FASTag.cpp).
  target_compile_definitions(FASTag PRIVATE FASTAG_MIMALLOC=1)
  add_custom_command(TARGET FASTag POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:mimalloc>" "${_fastag_mi_redirect}" "$<TARGET_FILE_DIR:FASTag>"
    COMMENT "Copy mimalloc.dll and its redirect DLL next to FASTag.exe")
  install(FILES "$<TARGET_FILE:mimalloc>" "${_fastag_mi_redirect}" DESTINATION bin)
  # The licence text the Windows bundle's THIRD-PARTY-NOTICES.txt carries.
  configure_file("${mimalloc_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/mimalloc-LICENSE.txt" COPYONLY)
  message(STATUS "FASTag: mimalloc 2.2.4 with CRT redirection (FASTAG_MIMALLOC=ON)")
endif()

# 1.18: the mzQC file embedded in an -out_spectra mzPeak archive (src/MzPeakEmbed.h) through libzip, the
# library OpenMS's mzPeak writer uses (libOpenMS links it, so every bundle carries it already). After the
# mimalloc block: mimalloc has to stay the first import of FASTag.exe (windows.yml's redirect check).
find_package(libzip CONFIG QUIET)
if(TARGET libzip::zip)
  target_link_libraries(FASTag PRIVATE libzip::zip)
  target_compile_definitions(FASTag PRIVATE FASTAG_HAVE_LIBZIP)
  message(STATUS "libzip for embedding mzQC in mzPeak: ${libzip_DIR}")
else()
  message(STATUS "libzip not found: -out_spectra .mzpeak with -qc_out .mzQC is refused")
endif()

if(FASTAG_HAVE_MZPEAK_STORE_STREAMING)
  target_compile_definitions(FASTag PRIVATE FASTAG_HAVE_MZPEAK_STORE_STREAMING)
endif()
target_link_libraries(FASTag PRIVATE fastag_core OpenMS_CLI ZLIB::ZLIB)
# So --help reports FASTag's version instead of the OpenMS it was built against.
target_compile_definitions(FASTag PRIVATE FASTAG_VERSION="${PROJECT_VERSION}")
if(WIN32)
  # The version resource: ProductName and ProductVersion in the file's properties
  # (src/FASTag.rc.in; windows.yml checks them on every push).
  configure_file(src/FASTag.rc.in FASTag.rc @ONLY)
  target_sources(FASTag PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/FASTag.rc")
  # UTF-8 as the process code page: the MSVC CRT otherwise hands main() an
  # ANSI-code-page argv, so the GUI's UTF-16 paths lost every character
  # outside cp1252 ('?') and the rest became bytes OpenMS reads as UTF-8.
  if(MSVC)
    target_sources(FASTag PRIVATE src/FASTag.manifest)
  endif()
endif()
if(OpenMP_CXX_FOUND)
  target_link_libraries(FASTag PRIVATE OpenMP::OpenMP_CXX)
endif()
install(TARGETS FASTag RUNTIME DESTINATION bin)

# The shipped data beside the built binary, in the flat release layout the CLI
# already searches (share-FASTag-{digest,alkylation,taxonomy}), so a build-tree
# FASTag runs -digest_out, -massgap_out, the hand-off and -alkylation_out
# without FASTAG_DIGEST_DIR (cmake/stage-data.cmake: a symlink to data/; on
# Windows, where a symlink needs Developer Mode, a copy of about 16 MB). The
# taxonomy folder holds the dumps only, so -species still asks for the index,
# unless FASTAG_TAXONOMY_INDEX_DIR names a folder with the index (the release
# asset FASTag-<version>-taxonomy-k7.tar.gz, unpacked) or the index file itself:
# then share-FASTag-taxonomy is the index (and a folder's dumps) plus the rest
# of data/taxonomy (species_call.tsv), as in a release. Without it, and with
# FASTAG_TAXONOMY_INDEX_AUTO (on), every build looks for the pinned index where
# tools/fetch_taxonomy_index.py puts it (FASTAG_TAXONOMY_CACHE_DIR/<data
# release>/share-FASTag-taxonomy, one data release per manifest in
# data/taxonomy/manifests, newest first), so a one-time fetch serves every
# build tree of this machine with no variable to set. The install and the
# release packaging copy data/ themselves.
# Staged by the target fastag_stage_data, on every build (cmake --build), so an
# edit to data/ alone and a deleted share-FASTag-* folder are restaged; ctest
# stages first (the fixture fastag_staged_data). A real folder there without
# the marker .fastag-staged is the user's and is left alone.
# tools/shipped_data.py lists the files; test/shipped_data_test.py checks them.
option(FASTAG_STAGE_DATA_IN_BUILD "Link (Windows: copy) data/ beside the built FASTag" ON)
set(FASTAG_TAXONOMY_INDEX_DIR "" CACHE PATH
    "Folder with tax_k7.taxdb or tax_k7.ftz (and its dumps), or the index file itself, staged as share-FASTag-taxonomy beside the built FASTag")
if(FASTAG_TAXONOMY_INDEX_DIR AND NOT EXISTS "${FASTAG_TAXONOMY_INDEX_DIR}/tax_k7.taxdb"
   AND NOT EXISTS "${FASTAG_TAXONOMY_INDEX_DIR}/tax_k7.ftz"
   AND (IS_DIRECTORY "${FASTAG_TAXONOMY_INDEX_DIR}" OR NOT EXISTS "${FASTAG_TAXONOMY_INDEX_DIR}"))
  message(FATAL_ERROR "FASTAG_TAXONOMY_INDEX_DIR='${FASTAG_TAXONOMY_INDEX_DIR}' is neither a folder with "
                      "tax_k7.taxdb or tax_k7.ftz nor an index file (run tools/fetch_taxonomy_index.py, or unpack "
                      "FASTag-<version>-taxonomy-k7.tar.gz and name its share-FASTag-taxonomy folder)")
endif()
option(FASTAG_TAXONOMY_INDEX_AUTO
       "Without FASTAG_TAXONOMY_INDEX_DIR, stage the index tools/fetch_taxonomy_index.py fetched into FASTAG_TAXONOMY_CACHE_DIR" ON)
# The default of tools/fetch_taxonomy_index.py (fastag_cache_dir there).
if(WIN32 AND DEFINED ENV{LOCALAPPDATA})
  set(_fastag_cache_default "$ENV{LOCALAPPDATA}/fastag")
elseif(DEFINED ENV{XDG_CACHE_HOME} AND NOT "$ENV{XDG_CACHE_HOME}" STREQUAL "")
  set(_fastag_cache_default "$ENV{XDG_CACHE_HOME}/fastag")
elseif(DEFINED ENV{HOME})
  set(_fastag_cache_default "$ENV{HOME}/.cache/fastag")
else()
  set(_fastag_cache_default "")
endif()
file(TO_CMAKE_PATH "${_fastag_cache_default}" _fastag_cache_default)
set(FASTAG_TAXONOMY_CACHE_DIR "${_fastag_cache_default}" CACHE PATH
    "Where tools/fetch_taxonomy_index.py puts the taxonomy index (FASTAG_TAXONOMY_INDEX_AUTO)")
# The folders a build looks in (stage-data.cmake INDEX_SEARCH), newest data
# release first.
# Each with the manifest it must be a complete fetch of (INDEX_MANIFESTS:
# the folder's completion marker names it).
set(FASTAG_TAXONOMY_INDEX_SEARCH "")
set(FASTAG_TAXONOMY_INDEX_MANIFESTS "")
if(FASTAG_TAXONOMY_INDEX_AUTO AND NOT FASTAG_TAXONOMY_INDEX_DIR AND FASTAG_TAXONOMY_CACHE_DIR)
  file(GLOB _fastag_manifests "${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy/manifests/*.json")
  list(SORT _fastag_manifests ORDER DESCENDING)
  set(_fastag_search "")
  foreach(_m IN LISTS _fastag_manifests)
    get_filename_component(_rel "${_m}" NAME_WE)
    list(APPEND _fastag_search "${FASTAG_TAXONOMY_CACHE_DIR}/${_rel}/share-FASTag-taxonomy")
  endforeach()
  list(JOIN _fastag_search "|" FASTAG_TAXONOMY_INDEX_SEARCH)
  list(JOIN _fastag_manifests "|" FASTAG_TAXONOMY_INDEX_MANIFESTS)
endif()
# Whether FASTAG_TAXONOMY_CACHE_DIR is the default tools/fetch_taxonomy_index.py
# fills (shipped_data_test compares the two only then).
if(FASTAG_TAXONOMY_CACHE_DIR STREQUAL _fastag_cache_default)
  set(_fastag_cache_is_default default)
else()
  set(_fastag_cache_is_default custom)
endif()
if(FASTAG_STAGE_DATA_IN_BUILD)
  set(_fastag_stage_cmds "")
  foreach(_fastag_data digest alkylation taxonomy)
    if(WIN32)
      set(_fastag_copy ON)
    else()
      set(_fastag_copy OFF)
    endif()
    set(_fastag_index "")
    if(_fastag_data STREQUAL "taxonomy" AND FASTAG_TAXONOMY_INDEX_DIR)
      set(_fastag_index "-DINDEX=${FASTAG_TAXONOMY_INDEX_DIR}")
    elseif(_fastag_data STREQUAL "taxonomy" AND FASTAG_TAXONOMY_INDEX_SEARCH)
      set(_fastag_index "-DINDEX_SEARCH=${FASTAG_TAXONOMY_INDEX_SEARCH}"
                        "-DINDEX_MANIFESTS=${FASTAG_TAXONOMY_INDEX_MANIFESTS}")
    endif()
    list(APPEND _fastag_stage_cmds
      COMMAND "${CMAKE_COMMAND}" -DSRC=${CMAKE_CURRENT_SOURCE_DIR}/data/${_fastag_data}
              -DDST=$<TARGET_FILE_DIR:FASTag>/share-FASTag-${_fastag_data} -DCOPY=${_fastag_copy}
              ${_fastag_index}
              -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage-data.cmake)
  endforeach()
  # No OUTPUT, so it runs on every build: a data-only edit and a deleted
  # share-FASTag-* are restaged too. Cheap when nothing changed: a link that
  # names data/ already is kept, and a copy skips files whose time stamps match.
  add_custom_target(fastag_stage_data ALL
    ${_fastag_stage_cmds}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/stage-data.cmake
    COMMENT "Staging data/ beside FASTag"
    VERBATIM)
  add_dependencies(fastag_stage_data FASTag)
endif()

# The taxonomy -species resolves by default, at <bin>/../share/FASTag/taxonomy.
#
# Only the pruned NCBI dumps (~30 KB) are installed here -- correct for a
# SOURCE build, where downloading 430 MB behind cmake --install would be rude.
# Release tarballs are different: CI embeds the full pinned index into every
# one at tag time (see the "Embed taxonomy index" steps in the workflows), and
# the same tarball ships standalone as FASTag-<version>-taxonomy-k7.tar.gz for source
# builders. FASTag names the directory it searched when the
# index is absent, so that is a clear error, never a silent empty report.
# reference-set.tsv is the manifest; it is installed too so a user can rebuild.
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy/nodes.dmp"
              "${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy/names.dmp"
              "${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy/README.md"
              "${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy/reference-set.tsv"
              "${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy/species_call.tsv"
        DESTINATION share/FASTag/taxonomy)

add_executable(buildtaxdb src/buildtaxdb.cpp)
target_link_libraries(buildtaxdb PRIVATE fastag_core)
# The -digest_out protease models (cleavage rules over the human reference
# proteome composition) and the -massgap_out modification list, found at
# <bin>/../share/FASTag/digest (flat release layout: share-FASTag-digest).
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/digest/digest_models.tsv"
              "${CMAKE_CURRENT_SOURCE_DIR}/data/digest/massgap_mods.tsv"
              "${CMAKE_CURRENT_SOURCE_DIR}/data/digest/README.md"
              # wave 2026-12-02: the v2 PSM calibration (development, not validated); since 1.21 the base table
              # of tools/psm_anchor.py, which makes a lab's -qc_psm_calibration table from it.
              "${CMAKE_CURRENT_SOURCE_DIR}/data/digest/psm_calibration_v2.tsv"
        DESTINATION share/FASTag/digest)
# ---- 1.12 D: the -alkylation_proteome proteomes (#3g), beside the digest
# data at <bin>/../share/FASTag/alkylation (flat layout: share-FASTag-alkylation).
# 1.13 (#24): shipped (UniProt reference proteomes, reviewed entries, written by
# tools/fetch_proteomes.sh). They install only with their README (UniProt
# release, sha256, CC BY 4.0 notice) and proteomes.tsv (the manifest FASTag
# reads): a drop without them is a configure error, not an install failure.
file(GLOB FASTAG_ALKYLATION_PROTEOMES "${CMAKE_CURRENT_SOURCE_DIR}/data/alkylation/*.fasta.gz")
if(FASTAG_ALKYLATION_PROTEOMES)
  foreach(f README.md proteomes.tsv)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/data/alkylation/${f}")
      message(FATAL_ERROR "data/alkylation holds proteomes (${FASTAG_ALKYLATION_PROTEOMES}) but no ${f} "
                          "(README.md: UniProt release, sha256, licence notice; proteomes.tsv: the manifest "
                          "tools/fetch_proteomes.sh writes); add it (and the BOM.md row).")
    endif()
  endforeach()
  install(FILES ${FASTAG_ALKYLATION_PROTEOMES}
                "${CMAKE_CURRENT_SOURCE_DIR}/data/alkylation/README.md"
                "${CMAKE_CURRENT_SOURCE_DIR}/data/alkylation/proteomes.tsv"
          DESTINATION share/FASTag/alkylation)
endif()

install(TARGETS buildtaxdb RUNTIME DESTINATION bin)

option(FASTAG_BUILD_BENCH "Build the synthetic benchmark" ON)
if(FASTAG_BUILD_BENCH)
  add_executable(benchmark bench/benchmark.cpp)
  target_link_libraries(benchmark PRIVATE fastag_core)
endif()

option(FASTAG_BUILD_TESTS "Build tests" ON)
if(FASTAG_BUILD_TESTS)
  enable_testing()
  # Unit tests: test/<name>.cpp linked against fastag_core. 1.12 clusters add
  # their tests only to their own anchored list.
  set(FASTAG_UNIT_TESTS ranksum_test fastag_test fasta_filter_test tagrecon_test tagfdr_test proteome_index_test glyco_test taxindex_test taxstats_test taxdeconv_test species_evidence_test sampler_test proforma_test numformat_test peakgrid_test formats_test digest_test)
  # ---- 1.12 E: unit tests ----
  set(FASTAG_UNIT_TESTS_E cli_param_test centroid_test complement_test ion_series_test precursor_hypotheses_test)
  # ---- 1.12 A: unit tests ----
  set(FASTAG_UNIT_TESTS_A shortlist_test search_config_test)
  # ---- 1.12 D: unit tests ----
  set(FASTAG_UNIT_TESTS_D species_call_test digest_v2_test alkylation_test alkylation_tags_test)
  # ---- 1.12 F: unit tests ----
  set(FASTAG_UNIT_TESTS_F output_guard_test replace_file_test census_test census_ids_test census_score_test)
  # ---- 1.13 digqual: unit tests ----
  set(FASTAG_UNIT_TESTS_DIGQUAL digest_quality_test)
  # ---- 1.13 #18: unit tests ----
  set(FASTAG_UNIT_TESTS_B113_MSFRAGGER msfragger_config_test)
  # ---- 1.13: unit tests ----
  set(FASTAG_UNIT_TESTS_113 complement_tol_test cleavage_test)
  # ---- subsumed tags and terminal anchors: unit tests ----
  set(FASTAG_UNIT_TESTS_TERM subsume_test terminus_test)
  # ---- SILAC (MS1 pairs; FASTAG_LABEL_FORMAT=5, development only): unit tests of the library ----
  set(FASTAG_UNIT_TESTS_SILAC2 silac3_test)
  # ---- the build itself: FASTag and OpenMS link the same C++ runtime ----
  set(FASTAG_UNIT_TESTS_BUILD one_cxx_runtime_test)
  foreach(t ${FASTAG_UNIT_TESTS} ${FASTAG_UNIT_TESTS_E} ${FASTAG_UNIT_TESTS_A} ${FASTAG_UNIT_TESTS_D} ${FASTAG_UNIT_TESTS_F} ${FASTAG_UNIT_TESTS_113}
            ${FASTAG_UNIT_TESTS_B113_MSFRAGGER} ${FASTAG_UNIT_TESTS_DIGQUAL} ${FASTAG_UNIT_TESTS_TERM} ${FASTAG_UNIT_TESTS_SILAC2} ${FASTAG_UNIT_TESTS_BUILD})
    add_executable(${t} test/${t}.cpp)
    target_link_libraries(${t} PRIVATE fastag_core)
    add_test(NAME ${t} COMMAND ${t})
  endforeach()
  # complement_test includes Boost.Math itself (the reference tail); fastag_core
  # links Boost::headers PRIVATE, and OpenMS's target carries no Boost include
  # path on Windows.
  target_link_libraries(complement_test PRIVATE Boost::headers)

  # 1.16.6: exact pruning of the seed walk. FASTagger.cpp compiled again with
  # FASTAG_PRUNE_SELFTEST: every spectrum is also tagged unpruned and the two
  # tag lists must agree (the object's symbols take precedence over the
  # archive's FASTagger member, which is never pulled).
  add_executable(prune_selftest_test test/prune_selftest_test.cpp src/FASTagger.cpp)
  target_compile_definitions(prune_selftest_test PRIVATE FASTAG_PRUNE_SELFTEST)
  target_link_libraries(prune_selftest_test PRIVATE fastag_core Boost::headers)
  add_test(NAME prune_selftest_test COMMAND prune_selftest_test)

  # 1.16.7 (#183): the .NET runtime settings of Thermo's reader -- the server
  # GC only from SERVER_GC_MIN_THREADS threads on (src/ThermoInput.h). One run
  # per thread count: tuneRuntime() acts once per process.
  add_executable(thermo_runtime_test test/thermo_runtime_test.cpp)
  target_link_libraries(thermo_runtime_test PRIVATE fastag_core)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(thermo_runtime_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  add_test(NAME thermo_runtime_test COMMAND thermo_runtime_test)
  add_test(NAME thermo_runtime_test_t8 COMMAND thermo_runtime_test 8)
  add_test(NAME thermo_runtime_test_t16 COMMAND thermo_runtime_test 16)
  # The user's settings: a positive heap count asks for the server GC below
  # the threshold too (also under its legacy name; 0 does not); gcServer
  # decides either way.
  add_test(NAME thermo_runtime_test_heapcount COMMAND thermo_runtime_test 8 heapcount)
  add_test(NAME thermo_runtime_test_legacy_heapcount COMMAND thermo_runtime_test 8 legacy-heapcount)
  add_test(NAME thermo_runtime_test_ws COMMAND thermo_runtime_test 16 ws)
  add_test(NAME thermo_runtime_test_server COMMAND thermo_runtime_test 8 server)
  add_test(NAME thermo_runtime_test_server16 COMMAND thermo_runtime_test 16 server)
  add_test(NAME thermo_runtime_test_heapcount16 COMMAND thermo_runtime_test 16 heapcount)
  add_test(NAME thermo_runtime_test_heapcount0 COMMAND thermo_runtime_test 8 heapcount0)
  add_test(NAME thermo_runtime_test_ws_heapcount COMMAND thermo_runtime_test 8 ws-heapcount)

  # 1.16: the mass-shift survey (-delta_out site and name columns).
  add_executable(shift_survey_test test/shift_survey_test.cpp)
  target_link_libraries(shift_survey_test PRIVATE fastag_core)
  add_test(NAME shift_survey_test COMMAND shift_survey_test ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  # 1.21.6 (#314-#316): -delta_out compositions, isotope variants, families.
  add_executable(shift_compose_test test/shift_compose_test.cpp)
  target_link_libraries(shift_compose_test PRIVATE fastag_core)
  add_test(NAME shift_compose_test COMMAND shift_compose_test ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                                           ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  add_test(NAME delta_sites_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/delta_sites_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/delta_sites.mgf
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/delta_compose.mgf)
  set_tests_properties(delta_sites_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # F5: -recon_loc_detail, the evidence and tied sites of -recon_localize.
  add_test(NAME recon_loc_detail_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/recon_loc_detail_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/delta_sites.mgf)
  set_tests_properties(recon_loc_detail_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # F5 follow-up: pep_start when one peptide lies in several proteins (and twice in one).
  add_test(NAME recon_pep_start_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/recon_pep_start_cli_test.sh $<TARGET_FILE:FASTag>)
  set_tests_properties(recon_pep_start_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # Feedback 422372a2: -recon_proteome, a shipped proteome as the -recon_out database.
  add_test(NAME recon_proteome_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/recon_proteome_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta)
  set_tests_properties(recon_proteome_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # F2: a database above 4 GiB of text is indexed in parts; FASTAG_INDEX_PART_LIMIT
  # splits the shipped E. coli proteome the same way, outputs byte-identical.
  add_test(NAME index_parts_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/index_parts_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/alkylation)
  set_tests_properties(index_parts_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # 1.16: Bruker timsTOF input (.d, .d.zip, dia-PASEF refusal) on a trimmed
  # real run; a build without WITH_OPENTIMS checks its refusal instead.
  add_test(NAME bruker_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/bruker_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  set_tests_properties(bruker_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # ---- 1.16 QC: tests ----
  # -qc_out (src/RunQC.h): every metric on synthetic data with a known answer;
  # the CLI test runs the binary on a synthetic run run_qc_test writes and on
  # the vendored fixture (counts, resolution, charges, reporters, redundancy,
  # tag yield against the census, thread independence, other outputs unchanged).
  add_executable(qc_monitor_test test/qc_monitor_test.cpp)
  target_link_libraries(qc_monitor_test PRIVATE fastag_core)
  add_test(NAME qc_monitor_test COMMAND qc_monitor_test)
  add_executable(run_qc_test test/run_qc_test.cpp)
  target_link_libraries(run_qc_test PRIVATE fastag_core)
  add_test(NAME run_qc_test COMMAND run_qc_test)
  add_test(NAME run_qc_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/run_qc_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:run_qc_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf)
  set_tests_properties(run_qc_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # -qc_out <name>.mzQC (src/MzQC.h): the writer on hand-made rows; the CLI
  # test runs every spectrum fixture (and, with CI's ci-data, the Thermo .raw
  # and the mzPeak archive) with both names, and validates each mzQC file with
  # the pinned pymzqc through uv (FASTAG_UV), reading every value back against
  # the TSV. It skips (77) after its own checks when uv is not there; CI
  # installs uv and requires it to pass.
  add_executable(mzqc_test test/mzqc_test.cpp src/MzPeakEmbed.cpp)
  target_link_libraries(mzqc_test PRIVATE fastag_core)
  target_compile_definitions(mzqc_test PRIVATE FASTAG_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME mzqc_test COMMAND mzqc_test)
  add_test(NAME mzqc_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzqc_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/mzqc_check.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/mzqc-validator-requirements.txt
                   $<TARGET_FILE:run_qc_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/ci-data)
  set_tests_properties(mzqc_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.18 -qc_read and -qc_merge (src/MzQCRead.h): the round trip to the TSV on every fixture, the merge, the
  # refusals, and pymzqc on the merged files (test/mzqc_set_check.py). SKIPs against an OpenMS without
  # MzQCFile::load.
  add_test(NAME mzqc_read_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzqc_read_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/mzqc_set_check.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/mzqc-validator-requirements.txt
                   ${CMAKE_CURRENT_SOURCE_DIR}/ci-data)
  set_tests_properties(mzqc_read_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # 1.12 P4: the shared run report section (src/RunMeta.h) is frozen here.
  add_executable(runmeta_test test/runmeta_test.cpp)
  target_link_libraries(runmeta_test PRIVATE fastag_core)
  add_test(NAME runmeta_test COMMAND runmeta_test WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

  # Integration: tool description export against the real binary. Compares the
  # CTD's parameter set against the tool's own -write_ini output, and guards
  # --help and -write_ini against the ToolHandler registration leaking into
  # them. Skips (77) without python3 or when the binary cannot start.
  add_test(NAME write_ctd_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/write_ctd_test.sh $<TARGET_FILE:FASTag>)
  set_tests_properties(write_ctd_test PROPERTIES SKIP_RETURN_CODE 77)

  # Integration: the -stream protocol against the real binary (skips itself
  # when the OpenMS share data is unreachable).
  add_test(NAME stream_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/stream_test.sh $<TARGET_FILE:FASTag>)
  set_tests_properties(stream_test PROPERTIES SKIP_RETURN_CODE 77)

  # Integration: -tag_lengths equals the single-length runs' rows per spectrum
  # with a tag several lengths report kept from one length only, in file mode
  # on the vendored fixture (also with -fasta and -recon_out) and in -stream.
  add_test(NAME multilength_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/multilength_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta)
  set_tests_properties(multilength_test PROPERTIES SKIP_RETURN_CODE 77)
  # The same check with mawk as `awk` (Debian/Ubuntu's default awk where gawk
  # is not installed), whose evaluation order differs from gawk's and BSD awk's
  # where POSIX leaves it open; the test's awk once read every recon row as
  # mixed under mawk only.
  find_program(FASTAG_MAWK mawk)
  if(FASTAG_MAWK AND NOT WIN32)
    set(_mawk_dir ${CMAKE_CURRENT_BINARY_DIR}/test-mawk-bin)
    file(MAKE_DIRECTORY ${_mawk_dir})
    file(CREATE_LINK ${FASTAG_MAWK} ${_mawk_dir}/awk SYMBOLIC)
    add_test(NAME multilength_test_mawk
             COMMAND ${CMAKE_COMMAND} -E env "PATH=${_mawk_dir}:$ENV{PATH}"
                     bash ${CMAKE_CURRENT_SOURCE_DIR}/test/multilength_test.sh $<TARGET_FILE:FASTag>
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta)
    set_tests_properties(multilength_test_mawk PROPERTIES SKIP_RETURN_CODE 77)
  endif()

  # Integration: refused parameters and output-path collisions, NaN precursors
  # in -stream, entrapment inside the target, native IDs carrying a tab.
  add_test(NAME cli_guards_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/cli_guards_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta)
  set_tests_properties(cli_guards_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.20.1: the CLI review's G items (NaN in every double, the guarded
  # -qc_psm_calibration, ignored-option warnings, -params_out).
  add_test(NAME cli_review_fixes_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/cli_review_fixes_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(cli_review_fixes_test PROPERTIES SKIP_RETURN_CODE 77)
  # An mzML with a non-ASCII userParam name, which OpenMS refuses since
  # OpenMS/OpenMS#11046: tagged without -out_spectra; with it, exit 3 and the
  # hint to run again without it (other ParseErrors unchanged).
  add_test(NAME nonascii_userparam_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/nonascii_userparam_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/nonascii_userparam.mzML)
  set_tests_properties(nonascii_userparam_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.16.6: atomic outputs (src/OutputGuard.h): earlier outputs survive a
  # failed run, a failed commit and SIGTERM/SIGINT; no temporary file left;
  # the written configuration names the final -fasta_out.
  add_test(NAME atomic_outputs_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/atomic_outputs_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(atomic_outputs_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # The app's Cancel (#173): a stop request before, during and after the
  # commit ends the run as SIGTERM does (Windows: the FASTAG_STOP_EVENT
  # event; elsewhere SIGTERM): earlier outputs untouched or all new, never a
  # mix, nothing left behind.
  add_test(NAME stop_request_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/stop_request_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(stop_request_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # Integration: every output (tags, recon, delta, digest, label, massgap,
  # glyco, idXML) byte-identical at 1, 3 and 8 threads on the mzML path.
  add_test(NAME threads_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/threads_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   $<TARGET_FILE:ion_series_test>)
  set_tests_properties(threads_test PROPERTIES SKIP_RETURN_CODE 77)

  # Linux (glibc): the heap pad is set only where it should be (src/FASTag.cpp).
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME heap_pad_test
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/heap_pad_test.sh $<TARGET_FILE:FASTag>
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf)
    set_tests_properties(heap_pad_test PROPERTIES SKIP_RETURN_CODE 77)
  endif()

  # Windows with FASTAG_MIMALLOC: the redirection is active for the whole
  # process, MIMALLOC_DISABLE_REDIRECT=1 switches it off, and the tags are
  # the same either way.
  if(FASTAG_MIMALLOC)
    add_test(NAME mimalloc_redirect_test
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mimalloc_redirect_test.sh $<TARGET_FILE:FASTag>
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  endif()

  # The shipped digest data, for digest_test and digest_cli_test.
  target_compile_definitions(digest_test PRIVATE
                             FASTAG_DIGEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/digest")
  target_compile_definitions(digest_v2_test PRIVATE
                             FASTAG_DIGEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/digest")

  # Integration: -digest_out, -label_out and -massgap_out on the vendored
  # fixture: the existing outputs unchanged, the reports' structure, a
  # synthetic -digest_models table, FASTAG_FULL_PRECISION and the refusals.
  add_test(NAME digest_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/digest_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   # 1.12 D #3c: the species-independence check of the v2 call
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(digest_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.13 digqual: -digest_quality on the vendored fixture (1.12 rows a byte
  # prefix, recount from the tag TSV, mc_few_specific, auto with and without a
  # call, low_resolution on Da, refusals).
  add_test(NAME digest_quality_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/digest_quality_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(digest_quality_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # 1.13 (#24): the shipped -alkylation_proteome proteomes: manifest against
  # the files, every name resolved in the installed and flat layouts, refusals.
  add_test(NAME proteomes_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/proteomes_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/alkylation)
  set_tests_properties(proteomes_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # Integration: -recon_id_out in mzid, idXML and mzTab holds what -recon_out
  # holds; .mzid is empty (0 bytes) without placements; with
  # FASTAG_BASELINE_BIN all of it equals the baseline's (the pinned 1.28.0
  # release on the node gate; an older one through tools/baseline_compat.sh).
  add_test(NAME recon_ids_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/recon_ids_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta)
  set_tests_properties(recon_ids_test PROPERTIES SKIP_RETURN_CODE 77)

  # Baseline identity: every legacy output of this build equals the baseline
  # binary's on the fixtures, after date/version masking. Needs
  # FASTAG_BASELINE_BIN (on the node gate: the pinned 1.28.0 release; any
  # release from 1.11.0 at the legacy defaults, tools/baseline_compat.sh, #178);
  # SKIPs without it.
  # buildtaxdb is compared too when FASTAG_BASELINE_BUILDTAXDB is set. With
  # FASTAG_BASELINE_REQUIRED=1 nothing may skip. Byte-identical branches are
  # gated by tools/gate_job.sh (gate.sh, tools/baseline_identity_gate.sh on the
  # PXD inputs and, with GATE_JOB_BUILD, this test with the baseline required).
  add_test(NAME baseline_identity_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/baseline_identity_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(baseline_identity_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.16.5 scoring speedups: every output equal to a build without them
  # (FASTAG_SCORE_BASELINE_BIN, e.g. the 1.16.4 release), at full precision,
  # 1 and 8 threads, over the scoring paths they touch; SKIPs without it.
  add_test(NAME score_identity_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/score_identity_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb> ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(score_identity_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.21: removed option names and values (data/cli/removed-options.tsv) stop a run with exit 6 and a message
  # naming the replacement, on the command line and in an -ini file; the table, the CHANGELOG and the build agree.
  add_test(NAME removed_options_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/removed_options_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(removed_options_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.21 (C8): every -preset of data/cli/presets.tsv equals its options given one by one (every output byte for
  # byte), sets only numeric and enumerated options, yields to an option given, and -params_out repeats it.
  add_test(NAME presets_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/presets_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(presets_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.21 CI gate: the -write_ini of every minor release 1.11-1.20 and the 1.20.0 CTD load, or stop with the
  # pointing errors only; this build's own INI and CTD round-trip as -ini.
  add_test(NAME golden_ini_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/golden_ini_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(golden_ini_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.21 CI gate: every CTD difference against the pinned release is declared (removed-options.tsv or the
  # CHANGELOG); SKIPs without a baseline (FASTAG_SCORE_BASELINE_BIN).
  add_test(NAME ctd_diff_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/ctd_diff_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(ctd_diff_test PROPERTIES SKIP_RETURN_CODE 77)
  # The harness's interface rule: new options may add whole option blocks to
  # --help, --helphelp, the CTD and the INI; nothing existing may change.
  add_test(NAME baseline_iface_added_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/baseline_iface_added_test.sh
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/baseline_iface_added.py)
  set_tests_properties(baseline_iface_added_test PROPERTIES SKIP_RETURN_CODE 77)
  # score_identity_test reports, not fails on, the interface rows (tools/baseline_interface_report.sh), on stub reports
  add_test(NAME baseline_interface_report_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/baseline_interface_report_test.sh
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/baseline_interface_report.sh)
  # The node gates' appended-columns rule (/ceph gate.sh, tools/gate_new_cases.sh): 1.21.6's -delta_out and
  # -delta_counts_out pass against older refs only with the reference's columns and keys byte for byte.
  add_test(NAME gate_appended_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/gate_appended_test.sh
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/baseline_compat.sh)
  # The identity gate's -qc_out upgrade rule (tools/baseline_identity.sh qc_up): a qc_version 5 report against
  # a 6 one, with and without the optional PSM estimate rows, on reports the binary writes.
  add_test(NAME qc_up_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/qc_up_test.sh
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/baseline_identity.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  set_tests_properties(qc_up_test PROPERTIES SKIP_RETURN_CODE 77)

  # 1.12 CLI tests against the real binary, one anchored block per cluster in
  # the order E, A, D, F. A cluster adds its add_test calls only inside its
  # own block.
  # ---- 1.12 E: CLI tests ----
  # P3: the -out_spectra compatibility shim keeps the 1.11 parameter list.
  add_test(NAME out_spectra_params_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/out_spectra_params_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:cli_param_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  set_tests_properties(out_spectra_params_test PROPERTIES SKIP_RETURN_CODE 77)
  # #7: the raw-DIA classifier on the 21 synthetic cases of the plan, the
  # probe helpers, both mzML readers on the fixtures, the mzPeak probe and
  # the messages. Built with the readers it probes through.
  add_executable(acquisition_test test/acquisition_test.cpp src/AcquisitionProbe.cpp src/IndexedMzMLReader.cpp
                 src/MzMLDirectDecoder.cpp src/MgfReader.cpp src/MzPeakStream.cpp)
  target_link_libraries(acquisition_test PRIVATE fastag_core ZLIB::ZLIB)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(acquisition_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  target_compile_definitions(acquisition_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  add_test(NAME acquisition_test COMMAND acquisition_test ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  # #7: raw DIA refused (exit 11, outputs untouched) on every reader, warn
  # equal to 1.11.0, pseudo-DDA and DDA-like inputs equal to off.
  add_test(NAME acquisition_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/acquisition_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:acquisition_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(acquisition_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # #9: -pick_profile legacy/off (and the 1.14 tombstones of auto and
  # -pick_unknown_type) on the profile fixtures
  # (test/fixtures/make_profile_fixtures.py), legacy against 1.11.0.
  add_test(NAME profile_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/profile_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  set_tests_properties(profile_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # E2: the complement options at their defaults equal 1.11 (and the
  # baseline binary when FASTAG_BASELINE_BIN is set); away from them they act.
  add_test(NAME complement_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/complement_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  set_tests_properties(complement_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # -subsume_tags (on writes a subset of off's rows, none inside another, every
  # dropped one inside a written one; -stream too) and the -terminus columns.
  add_test(NAME subsume_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/subsume_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML $<TARGET_FILE:hybrid_ions_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(subsume_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.16 (-fasta_proteins): the proteins, positions and genes of each -fasta
  # hit; -out unchanged without it, orientation, entrapment, decoys last.
  add_test(NAME fasta_proteins_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/fasta_proteins_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(fasta_proteins_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.15.5 (PREREG-lowres-defaults): -tolerance_by_analyzer and the complement window under Da.
  # gaps-da: no gaps for MS2 at a Da tolerance (1.16.6; -gaps_da removed in 1.21), -gaps at ppm.
  add_test(NAME gaps_da_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/gaps_da_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  # -extension_da_stop (#151): on = the default; changes only -extension at a Da tolerance.
  add_test(NAME extension_da_stop_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/extension_da_stop_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  # -extension_ppm_stop (#151 follow-up): opt-in; changes only -extension at a ppm tolerance.
  add_test(NAME extension_ppm_stop_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/extension_ppm_stop_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  add_test(NAME tolerance_by_analyzer_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/tolerance_by_analyzer_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  # 1.13 item 15: -complement_tolerance_unit auto measures the window on the
  # run and reaches the tags exactly as that window given in Da would.
  add_test(NAME complement_tol_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/complement_tol_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  set_tests_properties(complement_tol_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # #15 phase A: activation counts and the b/y warning on derived ETD, EThcD
  # and filter-string fixtures; tags unchanged; fast reader equals OnDisc.
  # Phase B: -ion_series by|cz|auto (by == absent, auto on collisional ==
  # by, c/z rows and column, hybrid/collisional WARNs, species exclusion,
  # -stream refusal, OnDisc and threads).
  add_test(NAME ion_series_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/ion_series_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   $<TARGET_FILE:ion_series_test>
                   # census_ids_test once F11B (-census_ids) is in the tree; empty before
                   "$<$<TARGET_EXISTS:census_ids_test>:$<TARGET_FILE:census_ids_test>>")
  set_tests_properties(ion_series_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # ---- 1.13 hybrid (backlog item 10): EThcD/ETciD as b/y and c/z-dot ----
  # -ion_series auto -ion_series_hybrid both on synthetic mixed y/z runs
  # (hybrid_ions_test --write-mzml): option off == 1.12, rows of both series,
  # E-values x 2, placements, warnings, -stream refusal, threads, OnDisc,
  # species exclusion.
  add_executable(hybrid_ions_test test/hybrid_ions_test.cpp)
  target_link_libraries(hybrid_ions_test PRIVATE fastag_core)
  add_test(NAME hybrid_ions_test COMMAND hybrid_ions_test)
  add_test(NAME hybrid_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/hybrid_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   $<TARGET_FILE:hybrid_ions_test>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf)
  set_tests_properties(hybrid_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # #6: -unknown_charge, -charge_*, -isotope_error on the fixture MGF with its
  # charges stripped: defaults equal 1.11.0, the infer call, header charges
  # kept, threads, losing hypotheses add no species, refusals.
  # Four tests, one per part of the script (its header names them), so that
  # ctest -j runs them side by side: the whole script was the suite's longest
  # test by far.
  foreach(_part defaults calls threads species)
    add_test(NAME charge_cli_test_${_part}
             COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/charge_cli_test.sh $<TARGET_FILE:FASTag>
                     $<TARGET_FILE:buildtaxdb>
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf
                     ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                     ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                     ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy
                     ${_part})
    set_tests_properties(charge_cli_test_${_part} PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()
  # The packed taxonomy index (tax_k7.ftz): buildtaxdb --pack/--unpack/--verify
  # round-trip, and -species/-census write the same bytes from it as from the
  # .taxdb; a truncated one is refused.
  add_test(NAME packed_taxdb_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/packed_taxdb_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(packed_taxdb_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.13 (backlog #14): -check_header_charge on the fixture MGF and on a copy
  # whose 3+/4+ headers are given as 2+: off and warn change no output, the
  # wrong headers are found, both tags them under two charges, threads, refusals.
  add_test(NAME header_charge_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/header_charge_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(header_charge_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # ---- 1.12 A: CLI tests ----
  # #5: shortlist, reduced FASTA and engine configuration on the vendored
  # fixture: ranking, no decoys, existing outputs unchanged, threads, the
  # refusals and the protease check (in-silico chymotryptic MGF).
  target_compile_definitions(shortlist_test PRIVATE
                             FASTAG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  target_compile_definitions(search_config_test PRIVATE
                             FASTAG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  # ---- 1.13 item 20 ----
  target_compile_definitions(cleavage_test PRIVATE
                             FASTAG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  target_compile_definitions(msfragger_config_test PRIVATE
                             FASTAG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  add_test(NAME shortlist_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/shortlist_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(shortlist_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.13 item 20: protease-aware shortlist placement on the in-silico
  # chymotryptic MGF.
  add_test(NAME nontryptic_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/nontryptic_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(nontryptic_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # Sage and Comet on a generated configuration; SKIPs without
  # FASTAG_SAGE_BIN / FASTAG_COMET_BIN (the acceptance job sets them and
  # treats a skip as a failure).
  add_test(NAME search_engine_smoke_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/search_engine_smoke_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(search_engine_smoke_test PROPERTIES SKIP_RETURN_CODE 77)
  # ---- 1.13 #18: -search_engine msfragger ----
  add_test(NAME msfragger_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/msfragger_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(msfragger_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # ---- 1.12 D: CLI tests ----
  # #1: -species_call (decoy null, calls, warnings, refusals) on a toy index
  # built at test time; none equals the option absent (and FASTAG_BASELINE_BIN).
  add_test(NAME species_call_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/species_call_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(species_call_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.13 species redesign: the env-gated DEV dump changes no output and fails
  # loudly on a bad decoy index, count or path (test/species_dump_test.sh).
  add_test(NAME species_dump_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/species_dump_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy)
  set_tests_properties(species_dump_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # #10: -species_orientation both on the same toy index; exact counts against
  # an independent Python recount (tools/species_orientation_recount.py).
  add_test(NAME species_orientation_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/species_orientation_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:buildtaxdb>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/taxonomy
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/species_orientation_recount.py)
  set_tests_properties(species_orientation_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.13 #22: the tag-only alkylation call (-alkylation_out; -alkylation_tags_out
  # until 1.20) on synthetic single-Cys mzML that alkylation_tags_test writes
  # (CAM, NEM, unmodified); the tag TSV is the same with and without it; refusals.
  add_test(NAME alkylation_tags_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/alkylation_tags_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:alkylation_tags_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  set_tests_properties(alkylation_tags_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # ---- 1.12 F: CLI tests ----
  # #11 phase A: -census on the fixture, its MGF twin, census_edge.mzML (every
  # status, subsampling) and diatracer_like.mzML; existing outputs unchanged.
  add_test(NAME census_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/census_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:census_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  set_tests_properties(census_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # #11 phase B: -census_ids, with identification files census_ids_test
  # writes at test time (score-type and meta q-values, mzid, scan fallback,
  # refusals); the phase-A census columns and summary rows unchanged.
  add_test(NAME census_ids_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/census_ids_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:census_ids_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta)
  set_tests_properties(census_ids_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.13 item 7: the census triage evaluation scorer (tools/census_triage_eval.py):
  # unit tests on hand-counted tables, and a CLI test on a real -census_ids run.
  # Both skip (77) without python3 (FASTAG_PYTHON names another).
  add_test(NAME census_triage_eval_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/census_triage_eval_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/census_triage_eval.py)
  set_tests_properties(census_triage_eval_test PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME census_triage_eval_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/census_triage_eval_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:census_ids_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/census_triage_eval.py)
  set_tests_properties(census_triage_eval_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # 1.16 item 4: -census_score / -census_sorted_out / -census_ids_exact on the
  # fixture (columns, pre-filter features, order, exact-join refusals), and the
  # Python side of the score (tools/census_ident.py: label join, ranks, AUC).
  add_test(NAME census_score_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/census_score_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:census_ids_test>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(census_score_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME census_ident_tool_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/census_ident_tool_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/census_ident.py)
  set_tests_properties(census_ident_tool_test PROPERTIES SKIP_RETURN_CODE 77)
  # ---- 1.12 G: CLI tests ----
  # G1: the JSON writers, the mzML header parse and the spectrum record
  # against the tagger's preprocessing; probeInput()/dumpSpectrum() on the
  # fixtures. Built with the readers they read through.
  add_executable(input_probe_test test/input_probe_test.cpp src/InputProbe.cpp src/AcquisitionProbe.cpp
                 src/IndexedMzMLReader.cpp src/MzMLDirectDecoder.cpp src/MgfReader.cpp src/MzPeakStream.cpp)
  target_link_libraries(input_probe_test PRIVATE fastag_core ZLIB::ZLIB)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(input_probe_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  target_compile_definitions(input_probe_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  add_test(NAME input_probe_test COMMAND input_probe_test ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  # G1: -probe_input and -dump_spectrum against the real binary (JSON
  # schema, peaks equal to what the tagger tags, exit codes, no file
  # written) and the shipped digest data in the installed layouts.
  add_test(NAME gui_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/gui_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt
                   $<IF:$<BOOL:${FASTAG_STAGE_DATA_IN_BUILD}>,ON,OFF>)
  set_tests_properties(gui_cli_test PROPERTIES SKIP_RETURN_CODE 77)
  # Every data file the CLI reads (read from src/) is in data/, the cmake
  # --install tree, the build tree, the release workflows' CLI archives and
  # desktop apps, and the local macOS app bundle. Skips (77) without python3.
  add_test(NAME shipped_data_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$@\"" _
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/shipped_data_test.py ${CMAKE_CURRENT_SOURCE_DIR}
                   $<TARGET_FILE_DIR:FASTag> $<IF:$<BOOL:${FASTAG_STAGE_DATA_IN_BUILD}>,ON,OFF>
                   ${CMAKE_COMMAND} ${CMAKE_BINARY_DIR} "${FASTAG_TAXONOMY_INDEX_DIR}"
                   "${FASTAG_TAXONOMY_INDEX_SEARCH}" "${FASTAG_TAXONOMY_INDEX_MANIFESTS}"
                   ${_fastag_cache_is_default})
  # RUN_SERIAL: (g) moves share-FASTag-alkylation aside and has the build put it back.
  set_tests_properties(shipped_data_test PROPERTIES SKIP_RETURN_CODE 77 RUN_SERIAL TRUE
                       ENVIRONMENT "FASTAG_BUILD_CONFIG=$<CONFIG>")
  # Both read the data the build stages beside FASTag: stage it first, so a
  # ctest after an edit to data/ alone sees the edit.
  if(FASTAG_STAGE_DATA_IN_BUILD)
    add_test(NAME stage_data_setup
             COMMAND "${CMAKE_COMMAND}" --build "${CMAKE_BINARY_DIR}" --config "$<CONFIG>"
                     --target fastag_stage_data)
    set_tests_properties(stage_data_setup PROPERTIES FIXTURES_SETUP fastag_staged_data)
    set_tests_properties(gui_cli_test shipped_data_test PROPERTIES FIXTURES_REQUIRED fastag_staged_data)
  endif()
  # The spec-driven CLI cases (doc/TEST-SPEC.md 6.1, test/spec/matrix.yaml),
  # their fast tier and offline: every mode, output contract and refusal on
  # the in-repo fixtures in seconds. test-matrix.yml runs the full tier on
  # every platform, nightly. spec_coverage_test: every test the matrix names
  # exists, every matrix item has a table row in doc/TEST-SPEC.md, and every
  # ID the doc names is a matrix item. Skip (77) without python3.
  add_test(NAME spec_fast_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$@\"" _
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/spec/specrun.py --fastag $<TARGET_FILE:FASTag> --tier fast --offline --capability atomic
                   --work ${CMAKE_BINARY_DIR}/spec-fast)
  set_tests_properties(spec_fast_test PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME spec_coverage_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$@\"" _
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/spec/coverage.py --check)
  set_tests_properties(spec_coverage_test PROPERTIES SKIP_RETURN_CODE 77)
  # CLI-X-25: every shell test that sorts or compares lines sets LC_ALL=C
  # itself (mgf_cli_test failed under en_US.UTF-8 on node kim; CI's C.UTF-8
  # collates in byte order and cannot show it).
  add_test(NAME shell_locale_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/shell_locale_test.sh ${CMAKE_CURRENT_SOURCE_DIR})
  # CLI-X-29: operating-system branches stay where they are listed; shared
  # ones live in src/Platform.cpp.
  add_test(NAME platform_code_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/platform_code_test.sh ${CMAKE_CURRENT_SOURCE_DIR})
  # Every option FASTagOptions.cpp registers has a row in README's
  # command-line table, and no row names an unregistered one. Skips (77)
  # without python3 (FASTAG_PYTHON names another).
  add_test(NAME readme_options_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\" \"\$2\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/readme_options_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/src/FASTagOptions.cpp
                   ${CMAKE_CURRENT_SOURCE_DIR}/README.md)
  set_tests_properties(readme_options_test PROPERTIES SKIP_RETURN_CODE 77)
  # CITATION.cff and codemeta.json parse, carry their required keys and name
  # this version and its CHANGELOG date (tools/check_citation_metadata.py,
  # which the release-notes job also runs on tags). Skips (77) without
  # python3 or PyYAML.
  # .github/scripts/openms-identity.sh: one identity for one conda environment
  # wherever it lives (the Studio's build and test runners have different
  # prefixes); a changed package still changes it. Skips (77) without python3.
  add_test(NAME openms_identity_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/openms_identity_test.sh ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(openms_identity_test PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME citation_metadata_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\" \"\$2\" \"\$3\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/citation_metadata_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_citation_metadata.py
                   ${CMAKE_CURRENT_SOURCE_DIR}
                   ${PROJECT_VERSION})
  set_tests_properties(citation_metadata_test PROPERTIES SKIP_RETURN_CODE 77)
  # README, BUILDING, doc/*.md and bench/ use no option name or value of
  # data/cli/removed-options.tsv (tools/check_removed_names.py: historical files
  # and notes allowed), after a self-test that a planted hit is found. Skips (77)
  # without python3.
  add_test(NAME removed_names_docs_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; \"\$PY\" \"\$0\" --self-test && exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_removed_names.py
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(removed_names_docs_test PROPERTIES SKIP_RETURN_CODE 77)
  # Every .tsv/.csv path README.md, doc/ and acceptance/ cite is tracked, or
  # listed with a reason in test/doc_cited_tables_allow.txt (.gitignore ignores
  # *.tsv, and a cited table once lived only in its author's checkout), after a
  # self-test on planted citations. Skips (77) without python3 or outside a git
  # work tree.
  add_test(NAME doc_cited_tables_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; \"\$PY\" \"\$0\" --self-test && exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/doc_cited_tables_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR})
  set_tests_properties(doc_cited_tables_test PROPERTIES SKIP_RETURN_CODE 77)
  # The baseline harness's version masks (tools/baseline_canon.py --self-test):
  # the running version is masked, a release named in fixed text ("the default
  # since 1.21.3") is not, so a later candidate compares equal to the baseline.
  add_test(NAME baseline_canon_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" --self-test"
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/baseline_canon.py)
  set_tests_properties(baseline_canon_test PROPERTIES SKIP_RETURN_CODE 77)

  add_test(NAME gui_notices_appimage_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/gui_notices_appimage_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/gui_third_party_notices.py)
  set_tests_properties(gui_notices_appimage_test PROPERTIES SKIP_RETURN_CODE 77)

  # The macOS CLI bundle's .NET layout (tools/vendor_bundle.py
  # --gatekeeper-layout): no real "*.App" directory above a quarantined dylib.
  add_test(NAME vendor_bundle_gatekeeper_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/vendor_bundle_gatekeeper_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/vendor_bundle.py)
  set_tests_properties(vendor_bundle_gatekeeper_test PROPERTIES SKIP_RETURN_CODE 77)

  # ci.yml's step Test on macOS (.github/scripts/macos_kill_reasons.py: why macOS killed a
  # test process, and --rerun-list, the once re-run of code-signing kills) on a synthetic
  # ctest.log and crash reports: the CODESIGNING kill of 2026-12-07.
  add_test(NAME macos_kill_reasons_test
           COMMAND bash -c "PY=\${FASTAG_PYTHON:-python3}; command -v \"\$PY\" >/dev/null || exit 77; exec \"\$PY\" \"\$0\" \"\$1\""
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/macos_kill_reasons_test.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/.github/scripts/macos_kill_reasons.py)
  set_tests_properties(macos_kill_reasons_test PROPERTIES SKIP_RETURN_CODE 77)

  # ci.yml's test jobs on macOS (.github/scripts/macos-local-rpaths.sh): the audit that
  # the restored OpenMS install searches only this job's own directories (2026-12-08:
  # libOpenMS loaded libxml2 from the other Studio runner's conda environment and was
  # killed while that runner re-linked it); it fails on a foreign absolute LC_RPATH and
  # changes no file. Real Mach-O files built here; SKIP off macOS.
  add_test(NAME macos_local_rpaths_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/macos_local_rpaths_test.sh
                   ${CMAKE_CURRENT_SOURCE_DIR}/.github/scripts/macos-local-rpaths.sh
                   ${CMAKE_CXX_COMPILER})
  set_tests_properties(macos_local_rpaths_test PROPERTIES SKIP_RETURN_CODE 77)
  # And its shared data (.github/scripts/macos-local-share.sh, 2026-12-16): libOpenMS probes the
  # build workspace's compiled-in share/OpenMS before OPENMS_DATA_PATH, so the test runner read
  # the other Studio runner's; the script overwrites that workspace in the restored libraries
  # with a same-length path under /nonexistent and re-signs them. SKIP off macOS.
  add_test(NAME macos_local_share_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/macos_local_share_test.sh
                   ${CMAKE_CURRENT_SOURCE_DIR}/.github/scripts/macos-local-share.sh
                   ${CMAKE_CXX_COMPILER})
  set_tests_properties(macos_local_share_test PROPERTIES SKIP_RETURN_CODE 77)

  # mzPeak reader vs its own mzML twin. Needs a matched pair of real files, so
  # it SKIPs unless FASTAG_E2E_MZML and FASTAG_E2E_MZPEAK point at one.
  add_test(NAME mzpeak_e2e
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzpeak_e2e.sh $<TARGET_FILE:FASTag>)
  set_tests_properties(mzpeak_e2e PROPERTIES SKIP_RETURN_CODE 77)

  # mzPeak in and out on the vendored fixture, no external data: the tool
  # writes an archive from the mzML, and the tags from that archive must be
  # BYTE-IDENTICAL to the tags from the mzML, at 1 and 4 threads, across an
  # archive -> archive re-write and with subsampling. The archives are kept
  # under mzpeak-roundtrip/ for the validator below. SKIPs only when the
  # build has no mzPeak support.
  add_test(NAME mzpeak_roundtrip
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzpeak_roundtrip.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_BINARY_DIR}/mzpeak-roundtrip)
  set_tests_properties(mzpeak_roundtrip PROPERTIES SKIP_RETURN_CODE 77
                       FIXTURES_SETUP mzpeak_roundtrip_archives)

  # Every archive the round trip wrote, through mzPeakValidator in full mode.
  # A FIXTURE, not DEPENDS: DEPENDS only orders, and a failed producer would
  # still let this run on absent or stale archives. SKIPs when the validator
  # is not resolvable (MZPEAK_VALIDATE, or mzpeak-validate on PATH; see
  # test/mzpeak-validator-requirements.txt) or when the round trip skipped.
  add_test(NAME mzpeak_validate
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzpeak_validate.sh
                   ${CMAKE_CURRENT_BINARY_DIR}/mzpeak-roundtrip/validator
                   ${CMAKE_CURRENT_BINARY_DIR}/mzpeak-roundtrip)
  set_tests_properties(mzpeak_validate PROPERTIES SKIP_RETURN_CODE 77
                       FIXTURES_REQUIRED mzpeak_roundtrip_archives)

  # -tolerance_by_analyzer on with mzPeak input: an archive of the whole
  # fixture tags exactly as the mzML (ion-trap probe and window included).
  # SKIPs when the archive carries no analyzer (OpenMS without the mzPeak
  # filter string, OpenMS/OpenMS#10955, i.e. before FASTag's pin 8024a93964),
  # after checking on == off there.
  add_test(NAME mzpeak_tolerance_by_analyzer
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzpeak_tolerance_by_analyzer.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_BINARY_DIR}/mzpeak-tolerance-by-analyzer)
  set_tests_properties(mzpeak_tolerance_by_analyzer PROPERTIES SKIP_RETURN_CODE 77)

  # How often an mzPeak run reads its archive (FASTAG_TIMING's FASTAG_MZPEAK
  # line): an Orbitrap run twice with one peak pass, an ion-trap run three
  # times with two, per option, and after a failed metadata pass (test
  # hook); the tags and reports the same on every path, the export equal to
  # FASTAG_BASELINE_BIN's when given. And a truncated or damaged archive:
  # exit 3, nothing left behind.
  add_test(NAME mzpeak_passes_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzpeak_passes_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_BINARY_DIR}/mzpeak-passes)
  set_tests_properties(mzpeak_passes_test PROPERTIES SKIP_RETURN_CODE 77)

  # The mzPeak reader, spectrum by spectrum: what MzPeakStream hands out
  # (with a mask, from several threads, centroiding profile MS2) against
  # MzPeakFile::load() of the same archive, written from the fixture; an
  # abort among spectra outside the mask and one that wakes a blocked take();
  # the metadata-only screen against a full read (MS level, precursor,
  # ion-trap class; a sparse draw) and the acquisition probe.
  add_executable(mzpeak_stream_test test/mzpeak_stream_test.cpp src/MzPeakStream.cpp)
  target_link_libraries(mzpeak_stream_test PRIVATE fastag_core)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(mzpeak_stream_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  target_compile_definitions(mzpeak_stream_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  add_test(NAME mzpeak_stream_test COMMAND mzpeak_stream_test)
  set_tests_properties(mzpeak_stream_test PROPERTIES SKIP_RETURN_CODE 77)

  # mzPeak read by index (MzPeakRandomAccess, FASTAG_MZPEAK_PATH=random) against the stream, spectrum by spectrum:
  # take() from several threads with a mask, the copies, read(), the acquisition probe and the screen against the
  # stream's passes, and the errors of an unreadable or damaged archive. SKIPs without OnDiscMzPeakExperiment.
  add_executable(mzpeak_random_test test/mzpeak_random_test.cpp src/MzPeakStream.cpp)
  target_link_libraries(mzpeak_random_test PRIVATE fastag_core)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(mzpeak_random_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  target_compile_definitions(mzpeak_random_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  if(TARGET libzip::zip)  # (to add a chromatogram member to the archive)
    target_link_libraries(mzpeak_random_test PRIVATE libzip::zip)
    target_compile_definitions(mzpeak_random_test PRIVATE FASTAG_HAVE_LIBZIP)
  endif()
  add_test(NAME mzpeak_random_test COMMAND mzpeak_random_test)
  set_tests_properties(mzpeak_random_test PROPERTIES SKIP_RETURN_CODE 77)

  # The mzML fast path against OpenMS itself: the tag TSV carries neither RT
  # nor precursor charge, so only a direct field-by-field comparison proves
  # the reader's scrape right.
  add_executable(indexed_mzml_test test/indexed_mzml_test.cpp src/IndexedMzMLReader.cpp src/MzMLDirectDecoder.cpp)
  target_link_libraries(indexed_mzml_test PRIVATE fastag_core ZLIB::ZLIB)
  target_include_directories(indexed_mzml_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_definitions(indexed_mzml_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  # The offset scan is parallel in the tool; test it the same way.
  if(OpenMP_CXX_FOUND)
    target_link_libraries(indexed_mzml_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  # The fixture first, then every vendored mzML that OpenMS did not write
  # (diaTracer and ddaPASEF layouts, the #9 profile fixtures, where present),
  # compared spectrum by
  # spectrum between the direct decoder and OpenMS's.
  set(_fastag_direct_fixtures ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML)
  foreach(_f diatracer_like.mzML ddapasef_empty.mzML profile_ms2_small.mzML profile_ms2_untyped.mzML
             profile_ms2_paramgroup.mzML profile_ms2_lowres.mzML sciex_paramgroup.mzML
             wwa_dda_like.mzML)  # 1.18: MS1 with peaks, for getIntensities()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/${_f})
      list(APPEND _fastag_direct_fixtures ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/${_f})
    endif()
  endforeach()
  add_test(NAME indexed_mzml_test COMMAND indexed_mzml_test ${_fastag_direct_fixtures})
  set_tests_properties(indexed_mzml_test PROPERTIES SKIP_RETURN_CODE 77)

  # The MGF reader against OpenMS's MascotGenericFile, block by block and bit
  # for bit on the fixture, plus the block scan at every piece size, the field
  # cases where FASTag differs from OpenMS on purpose, the errors, and reading
  # from several threads.
  add_executable(mgf_reader_test test/mgf_reader_test.cpp src/MgfReader.cpp)
  target_link_libraries(mgf_reader_test PRIVATE fastag_core)
  target_include_directories(mgf_reader_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_definitions(mgf_reader_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  if(OpenMP_CXX_FOUND)
    target_link_libraries(mgf_reader_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  add_test(NAME mgf_reader_test COMMAND mgf_reader_test)

  # Integration: MGF input against the real binary. The fixture MGF (written
  # from the fixture mzML by tools/mzml_to_mgf.py) gives the mzML's TSVs once
  # the spectrum id is cut, at any thread count; -out_spectra, -usi_collection,
  # -recon_id_out, -digest_out, charge-less input, subsampling and the errors.
  add_test(NAME mgf_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mgf_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.fasta
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(mgf_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # 1.24: the gzip layer alone: names and verdicts; the access-point index,
  # cursors and streams on every layout a .gz can have (members, bgzip blocks,
  # bytes after the last member, more points than MAX_POINTS), read front to
  # back and at random offsets; truncated, damaged and changed files; a
  # Consumer that ends the pass; readUntil.
  add_executable(gzip_input_test test/gzip_input_test.cpp)
  target_link_libraries(gzip_input_test PRIVATE fastag_core ZLIB::ZLIB)
  target_include_directories(gzip_input_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  add_test(NAME gzip_input_test COMMAND gzip_input_test)

  # 1.26 (src/FileIdentity.h): a reader copy, and a gzip cursor, that would open another file than the one its
  # original opened (another file renamed onto the input, or the file written to) fails instead of reading it.
  add_executable(input_identity_test test/input_identity_test.cpp src/IndexedMzMLReader.cpp
                 src/MzMLDirectDecoder.cpp src/MgfReader.cpp)
  target_link_libraries(input_identity_test PRIVATE fastag_core ZLIB::ZLIB)
  target_include_directories(input_identity_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_definitions(input_identity_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  if(OpenMP_CXX_FOUND)
    target_link_libraries(input_identity_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  add_test(NAME input_identity_test COMMAND input_identity_test)
  add_test(NAME input_identity_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/input_identity_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/Ecoli_MS2_small.mgf
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/dia_like.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/chymo_insilico.mgf)
  set_tests_properties(input_identity_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # 1.24: .mzML.gz and .mgf.gz (gzipped at test time, also multi-member and
  # bgzip) give the plain file's outputs byte for byte, -out_spectra included;
  # a truncated or damaged .gz fails with no output; other compression
  # refused; -probe_input (whole, and stopped early) and -dump_spectrum; the
  # decoy WARN.
  add_test(NAME gz_input_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/gz_input_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest)
  set_tests_properties(gz_input_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # SCIEX MS Data Converter mzML: MS levels in param groups, the converter's
  # index, the exit when no MS2 can be read, and -census_ids_accept on the
  # run's Mascot mzid (test/sciex_cli_test.sh).
  add_test(NAME sciex_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/sciex_cli_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/sciex_paramgroup.mzML
                   ${CMAKE_CURRENT_SOURCE_DIR}/data/digest
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures/sciex_mascot.mzid)
  set_tests_properties(sciex_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # tools/mzml_to_mgf.py on the fixture mzML and on diaTracer- and
  # ddaPASEF-shaped fixtures (empty MS2), and FASTag on what it writes: the
  # mzML's tags. Skips (77) without a Python that has pyteomics
  # (FASTAG_PYTHON names one).
  add_test(NAME mzml_to_mgf_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/mzml_to_mgf_test.sh $<TARGET_FILE:FASTag>
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/mzml_to_mgf.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures)
  set_tests_properties(mzml_to_mgf_test PROPERTIES SKIP_RETURN_CODE 77)

  # The ported deisotoper against OpenMS's own, peak for peak and bit for bit,
  # on synthetic edge cases. Given an mzPeak archive as its argument it also
  # compares every spectrum of that run (not part of ctest: needs real data).
  add_executable(deisotoper_test test/deisotoper_test.cpp src/MzPeakStream.cpp)
  target_link_libraries(deisotoper_test PRIVATE fastag_core)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(deisotoper_test PRIVATE OpenMP::OpenMP_CXX)
  endif()
  target_compile_definitions(deisotoper_test PRIVATE
                             FASTAG_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/fixtures")
  add_test(NAME deisotoper_test COMMAND deisotoper_test)

  # 1.16: Thermo .raw input. thermo_parity is the stage-1 check of a .raw
  # against its reference conversion (tolerances in the source). The CLI test
  # always checks the gate (refusal, or --version notice and bad files); with
  # FASTAG_THERMO_RAW / FASTAG_THERMO_MZML set it also tags a real run and
  # runs thermo_parity, else that part is skipped (77; no RAW is vendored).
  add_executable(thermo_parity test/thermo_parity.cpp)
  target_link_libraries(thermo_parity PRIVATE fastag_core)
  add_test(NAME thermo_cli_test
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/thermo_cli_test.sh $<TARGET_FILE:FASTag>
                   $<TARGET_FILE:thermo_parity>)
  set_tests_properties(thermo_cli_test PROPERTIES SKIP_RETURN_CODE 77)

  # One short run per acquisition class, gaps and deisotoping ON.
  #
  # These are smoke tests, not quality gates -- the benchmark exits non-zero only
  # if a profile produces no tags at all. That is deliberately weak, and it is
  # still the check that would have caught `-deisotope` throwing an uncaught
  # exception at the 0.3 Da tolerance the iontrap profile uses. Every profile
  # other than iontrap passed that day.
  if(FASTAG_BUILD_BENCH)
    foreach(prof astral ddapasef iontrap)
      add_test(NAME bench_${prof}
               COMMAND benchmark synth ${prof} 150 4 1 2 100)
    endforeach()
  endif()

  # Parallel ctest (CI runs `ctest -j <cores>`): the tests are independent --
  # each writes into its own mktemp/temp_directory_path directory or its own
  # build subdirectory, the archives mzpeak_validate reads come from the
  # mzpeak_roundtrip fixture, and shipped_data_test, the one test that changes
  # the build tree, is RUN_SERIAL. A fresh CI build has no CTestCostData.txt,
  # so ctest would start tests in number order and the slowest ones, near the
  # end of the list, would finish last on their own. COST (about their serial
  # seconds on the CI runners, 1.16.4) starts them first.
  foreach(_cost charge_cli_test_species:60 charge_cli_test_threads:60 charge_cli_test_defaults:50
                charge_cli_test_calls:40 species_call_cli_test:150 species_orientation_cli_test:80
                species_dump_cli_test:55 subsume_cli_test:55 digest_cli_test:45 msfragger_cli_test:40
                threads_test:40 shortlist_cli_test:40 proteomes_cli_test:40 cli_guards_test:35
                census_ids_cli_test:35 gui_cli_test:30)
    string(REPLACE ":" ";" _cost "${_cost}")
    list(GET _cost 0 _t)
    list(GET _cost 1 _c)
    if(TEST ${_t})
      set_tests_properties(${_t} PROPERTIES COST ${_c})
    endif()
  endforeach()
  # The two tests whose point is FASTag's own threading (threads_test, and the
  # 1/3/8-thread identity of charge_cli_test's threads part) get four of
  # ctest's -j slots, so they run their -threads 8 on real cores rather than
  # beside three other tests.
  foreach(_t threads_test charge_cli_test_threads)
    if(TEST ${_t})
      set_tests_properties(${_t} PROPERTIES PROCESSORS 4)
    endif()
  endforeach()
endif()
