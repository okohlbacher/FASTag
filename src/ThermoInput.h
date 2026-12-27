// Thermo .raw input.
//
// WHY THIS EXISTS: FASTag reads mzML, mzPeak and MGF by itself. A Thermo run
// is read through OpenMS's OnDiscThermoRawExperiment (the openms-thermo-bridge
// around Thermo's RawFileReader, on a .NET 8 runtime), which exists only in an
// OpenMS built with WITH_THERMO_RAW=ON. This file keeps that dependency in one
// place, with what FASTag needs around it:
//
//   - open(): random access to the run without loading it, as the indexed
//     mzML path has: the scan headers are indexed once, then any spectrum is
//     decoded on request. Every tagging thread gets its own clone() (one file
//     handle each; the index is shared), as with OnDiscMSExperiment.
//   - Representation: tagging reads VENDOR-CENTROIDED spectra (Thermo's own
//     peak picking, as ThermoRawFileParser and FileHandler apply it). The
//     reader's default keeps profile scans as acquired, so open() always sets
//     the representation explicitly. PROFILE is kept for measurements that
//     need peak shapes (the run QC's resolution); FASTag does not tag it.
//   - massResolvingPower(): the resolving power the instrument states per scan
//     (trailer "Orbitrap Resolution:", else "FT Resolution:"), which OpenMS
//     keeps as the meta value "mass resolving power" (mzML MS:1000800). Read
//     from the metadata alone, no peaks decoded.
//
// Native IDs are Thermo's "controllerType=0 controllerNumber=1 scan=N", as in
// ThermoRawFileParser's and msconvert's mzML, so USIs (scan=N) and -census_ids
// joins are the same for a run read as .raw or as its mzML conversion.
//
// Licence: Thermo's RawFileReader is not under FASTag's BSD 3-Clause licence. Its distribution licence (shipped
// as share/OpenMS/LICENSES/ThermoRawFileReader-License.doc of the OpenMS
// install) asks, among other things, for copyrightNotice() in the software's
// About text; FASTag prints it with the version and in --help when the build
// reads .raw (BOM.md, "Thermo RawFileReader").
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <OpenMS/KERNEL/IMSExperimentRandomAccess.h>
#include <OpenMS/KERNEL/MSSpectrum.h>

#include <memory>
#include <optional>
#include <string>

namespace FASTag::Thermo
{
  /**
    @brief Whether this build reads Thermo .raw files (OpenMS with WITH_THERMO_RAW).

    The .NET 8 runtime and the bridge's managed files are looked for only when a
    file is opened; see open().
  */
  bool supported();

  /**
    @brief Whether @p path names a Thermo raw file: a name ending in ".raw" (any case).

    Names only; nothing is opened.
  */
  bool isThermoPath(const std::string& path);

  /**
    @brief Why @p path is not a Thermo .raw file, by its first 18 bytes alone: a
    directory (a Waters .raw run), or no Thermo RAW header (01 A1 and
    "Finnigan" in UTF-16LE). Empty when the header is there; that does not
    say the file is complete (the reader finds that out). For -probe_input
    (1.24); the run lets the reader decide.
  */
  std::string layoutError(const std::string& path);

  /**
    @brief The text RawFileReader's distribution licence (section 3.2) requires in
    the About text of software that includes it, verbatim.
  */
  const char* copyrightNotice();

  /// Which peaks open() returns.
  enum class Representation
  {
    CENTROID,  ///< Thermo's peak picking (as ThermoRawFileParser's default and FileHandler); for tagging
    PROFILE    ///< scans as acquired (profile where the instrument wrote profile); for peak-shape measurements
  };

  /**
    @brief Opens @p path for random access: the scan headers are indexed, no peaks
    are read. All MS levels are indexed (spectrum i of the run is scan header i
    in acquisition order); chromatograms, the instrument method text, the trailer
    copy and the file checksum are not read.

    The returned reader is not thread-safe: give each thread its own clone().

    @throws OpenMS::Exception::BaseException when the file cannot be opened
    (FileNotFound, ParseError: e.g. no .NET 8 runtime, or not a raw file), and
    OpenMS::Exception::NotImplemented when the build has no Thermo support.
  */
  std::unique_ptr<OpenMS::IMSExperimentRandomAccess> open(const std::string& path,
                                                          Representation rep = Representation::CENTROID);

  /**
    @brief The resolving power the instrument states for this scan ("mass resolving
    power", MS:1000800), or nothing when the scan has none (ion-trap scans, or
    input whose reader does not keep it).
  */
  std::optional<long long> massResolvingPower(const OpenMS::MSSpectrum& spectrum);

  /**
    @brief As above, for spectrum @p index of @p reader, from its metadata only
    (the scan header is read, no peaks are decoded).
  */
  std::optional<long long> massResolvingPower(OpenMS::IMSExperimentRandomAccess& reader, OpenMS::Size index);

  /**
    @brief Spectrum @p index of @p reader with the metadata the acquisition and
    activation probes read, without peaks; levels other than 2 come back with
    the MS level only (no scan header is read for them).
  */
  OpenMS::MSSpectrum ms2Metadata(OpenMS::IMSExperimentRandomAccess& reader, OpenMS::Size index);

  /**
    @brief Why this build cannot start the Thermo reader, as the message to print
    ("this build cannot read Thermo .raw files: ..."), or empty when it can as far
    as the files show: the bridge's managed files (ThermoWrapperManaged.dll and
    its runtimeconfig.json) where OpenMS and the bridge look for them, and a
    .NET 8 (or newer) runtime (hostfxr and Microsoft.NETCore.App) where the
    bridge looks for one: hostfxr in DOTNET_ROOT, else where the .NET host
    looks (DOTNET_ROOT_<ARCH>, else DOTNET_ROOT, else the install locations);
    the runtime in DOTNET_ROOT when that is a directory, else beside hostfxr.
    Starts nothing. Empty in a build without Thermo support (supported() says that).
    Call after useBundledRuntime().
  */
  std::string readerMissing();

  /**
    @brief A one-line hint for a failed open(): the .NET runtime and managed-file
    environment variables to check. Empty when the error does not look like one.
  */
  std::string runtimeHint(const std::string& error);

  /**
    @brief Points DOTNET_ROOT at the .NET runtime shipped beside the executable
    (<executable dir>/dotnet, as the release bundles carry it), unless
    DOTNET_ROOT is set already or there is no such directory. Call once, first
    thing in main(): OpenMS's Thermo bridge reads DOTNET_ROOT when it starts
    the runtime. On Linux it also sets DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
    (unless set) when it uses the bundled runtime, so the bundle needs no libicu.
    A no-op in a build without Thermo support.
  */
  void useBundledRuntime();

  /**
    @brief Runtime settings for the reader, as environment variables the .NET
    runtime reads when it starts; each only when the user has not set it
    (as DOTNET_x or under its legacy name COMPlus_x). open() calls it first,
    once per process (the runtime starts with the first open, and reads them
    then): DOTNET_TieredPGO=0, and, when OpenMP allows at least
    SERVER_GC_MIN_THREADS threads, the server GC (DOTNET_gcServer=1) with
    serverGcHeaps(threads) = 4 heaps (DOTNET_GCHeapCount) whose GC threads are not
    pinned to cores (DOTNET_GCNoAffinitize=1) -- unless DOTNET_gcServer (or
    COMPlus_gcServer) is set, which leaves the GC to the user. A heap count
    the user set (DOTNET_GCHeapCount, else COMPlus_GCHeapCount; a positive
    one, positiveHexCount()) asks, with more than one thread, for the server
    GC with that count at any thread count, as in 1.16.6. They change how fast the reader runs, never what it reads.
    A no-op in a build without Thermo support.
  */
  void tuneRuntime();

  /**
    @brief Whether @p value is a GC heap count the .NET runtime honours: a
    positive hexadecimal number of at most 8 digits, with an optional 0x
    prefix (the runtime reads DOTNET_GCHeapCount as hex). 0, an empty or a
    malformed value is not one: the runtime then takes a heap per core.
    Defined in every build, Thermo support or not.
  */
  bool positiveHexCount(const char* value);

  /**
    @brief The fewest threads at which tuneRuntime() starts the server GC
    (1.16.7, #183). Below, the workstation GC stays, as in 1.16.5. On one
    PXD001945 and one PXD000561 .raw (-census -qc_out), against the server GC
    with 4 heaps: at 4 and 8 threads the workstation GC peaked 0.33-0.58 GB
    lower and took 2-13 % less CPU, at 3-16 % more wall time; at 16 threads
    the server GC took 3-9 % less wall time for 0.28-0.54 GB more; at 32
    threads it took 6-20 % less wall time and 12-22 % less CPU.
  */
  constexpr int SERVER_GC_MIN_THREADS = 16;

  /**
    @brief The number of server GC heaps tuneRuntime() asks for at @p threads
    OpenMP threads: 4 from SERVER_GC_MIN_THREADS on, else 0 (the workstation
    GC). Defined in every build, Thermo support or not.
  */
  constexpr int serverGcHeaps(int threads)
  {
    return threads >= SERVER_GC_MIN_THREADS ? 4 : 0;
  }
}
