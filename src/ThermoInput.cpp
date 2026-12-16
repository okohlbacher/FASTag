// Thermo .raw input; see ThermoInput.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "ThermoInput.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/SYSTEM/File.h>
#include <OpenMS/config.h>

#ifdef WITH_THERMO_RAW
#include <OpenMS/FORMAT/OnDiscThermoRawExperiment.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>

#ifdef _OPENMP
#include <omp.h>
#endif

using namespace OpenMS;

namespace FASTag::Thermo
{
#ifdef WITH_THERMO_RAW
  namespace
  {
    bool isSet(const char* name)
    {
      const char* v = std::getenv(name);
      return v != nullptr && *v != '\0';
    }

    /// A runtime setting @p name ("DOTNET_x") the user set, as DOTNET_x or
    /// under its legacy name COMPlus_x (the runtime reads both).
    bool userSet(const std::string& name)
    {
      return isSet(name.c_str()) || isSet(("COMPlus_" + name.substr(7)).c_str());
    }

    /// The user's heap count asks for the server GC: DOTNET_GCHeapCount, or
    /// else COMPlus_GCHeapCount (the runtime's order), is a count it honours.
    /// 0 or a malformed value would give a heap per core instead.
    bool heapCountAsked()
    {
      for (const char* name : {"DOTNET_GCHeapCount", "COMPlus_GCHeapCount"})
        if (isSet(name)) return positiveHexCount(std::getenv(name));
      return false;
    }

    void setUnlessSet(const char* name, const std::string& value)
    {
      if (userSet(name)) return;
      // Overwrite: an empty value counts as not set (as for the runtime).
#ifdef _WIN32
      _putenv_s(name, value.c_str());
#else
      ::setenv(name, value.c_str(), 1);
#endif
    }
  }
#endif

  void tuneRuntime()
  {
#ifdef WITH_THERMO_RAW
    static std::once_flag once;
    std::call_once(once, [] {
      int threads = 1;
#ifdef _OPENMP
      threads = std::max(1, omp_get_max_threads());
#endif
      // Tiered PGO instruments the reader's hot methods with counters all
      // threads share; off, less time goes to the JIT and those counters.
      // (Tiered compilation stays on: off, it measured no faster.)
      setUnlessSet("DOTNET_TieredPGO", "0");
      // The server GC collects on several threads and pauses the reading
      // threads less often than the workstation GC, whose allocation lock
      // the reading threads contend for. Its default is a heap per logical
      // core, which costs memory for nothing here: at most 4 heaps, and its
      // GC threads not pinned to cores. It pays only from
      // SERVER_GC_MIN_THREADS threads on (ThermoInput.h): with fewer, the
      // workstation GC stays, which used less memory and CPU per run there.
      // A heap count the user set asks for the server GC (the runtime reads
      // it only there), as in 1.16.6 at any thread count above one -- a
      // positive one: 0 or a malformed value would mean a heap per core.
      const int heaps = serverGcHeaps(threads);
      const bool heaps_asked = threads > 1 && heapCountAsked();
      if ((heaps > 0 || heaps_asked) && !userSet("DOTNET_gcServer"))
      {
        setUnlessSet("DOTNET_gcServer", "1");
        char hex[16];
        std::snprintf(hex, sizeof hex, "%x", heaps > 0 ? heaps : 4);  // the runtime reads it as hex
        setUnlessSet("DOTNET_GCHeapCount", hex);   // never replaces the user's
        setUnlessSet("DOTNET_GCNoAffinitize", "1");
      }
    });
#endif
  }

  bool positiveHexCount(const char* value)
  {
    if (value == nullptr) return false;
    const char* p = value;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    if (*p == '\0') return false;
    bool nonzero = false;
    std::size_t digits = 0;
    for (; *p != '\0'; ++p, ++digits)
    {
      if (!std::isxdigit(static_cast<unsigned char>(*p))) return false;
      if (*p != '0') nonzero = true;
    }
    return nonzero && digits <= 8;  // a 32-bit count at most
  }

  bool supported()
  {
#ifdef WITH_THERMO_RAW
    return true;
#else
    return false;
#endif
  }

  bool isThermoPath(const std::string& path)
  {
    if (path.size() < 4) return false;
    std::string tail = path.substr(path.size() - 4);
    std::transform(tail.begin(), tail.end(), tail.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return tail == ".raw";
  }

  std::string layoutError(const std::string& path)
  {
    if (File::isDirectory(path))
      return "'" + path + "' is a directory, not a Thermo .raw file (a Waters .raw run is a directory; FASTag "
             "does not read it). Convert it to mzML first.";
    // Every Thermo RAW file starts with 01 A1 and "Finnigan" in UTF-16LE.
    static constexpr unsigned char HEAD[18] = {0x01, 0xA1, 'F', 0, 'i', 0, 'n', 0, 'n', 0,
                                               'i',  0,    'g', 0, 'a', 0, 'n', 0};
    unsigned char got[sizeof(HEAD)] = {};
    std::ifstream f(path, std::ios::binary);
    if (!f) return "Cannot read '" + path + "'.";
    f.read(reinterpret_cast<char*>(got), sizeof(got));
    if (f.gcount() != static_cast<std::streamsize>(sizeof(HEAD)) || !std::equal(std::begin(HEAD), std::end(HEAD), got))
      return "'" + path + "' does not start as a Thermo .raw file does (01 A1 \"Finnigan\"): it is no Thermo "
             ".raw file, or a damaged one. Convert the run to mzML first.";
    return {};
  }

  const char* copyrightNotice()
  {
    // RawFileReader distribution licence, section 3.2: verbatim.
    return "RawFileReader reading tool. Copyright \xC2\xA9 2016 by Thermo Fisher Scientific, Inc. All rights reserved.";
  }

  std::unique_ptr<IMSExperimentRandomAccess> open(const std::string& path, Representation rep)
  {
#ifdef WITH_THERMO_RAW
    tuneRuntime();  // before the first open starts the runtime
    OnDiscThermoRawExperiment::Options o;
    // Set explicitly: the reader's default is the acquired representation.
    o.centroid = rep == Representation::CENTROID;
    o.checksum = false;            // reads the whole file once more
    o.preserve_trailers = false;   // the resolving power is read without it
    o.instrument_methods = false;
    o.skip_chromatograms = true;
    o.charge_data = false;
    o.noise_data = false;
    o.all_detectors = false;
    auto r = std::make_unique<OnDiscThermoRawExperiment>();
    r->openFile(path, o);
    return r;
#else
    static_cast<void>(path);
    static_cast<void>(rep);
    throw Exception::NotImplemented(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION);
#endif
  }

  std::optional<long long> massResolvingPower(const MSSpectrum& spectrum)
  {
    if (!spectrum.metaValueExists("mass resolving power")) return std::nullopt;
    const DataValue& v = spectrum.getMetaValue("mass resolving power");
    double r = 0;
    switch (v.valueType())
    {
      case DataValue::INT_VALUE: r = static_cast<double>(static_cast<long long>(v)); break;
      case DataValue::DOUBLE_VALUE: r = static_cast<double>(v); break;
      case DataValue::STRING_VALUE:
        try { r = std::stod(v.toString()); } catch (...) { return std::nullopt; }
        break;
      default: return std::nullopt;
    }
    if (!(r > 0)) return std::nullopt;
    return static_cast<long long>(r + 0.5);
  }

  std::optional<long long> massResolvingPower(IMSExperimentRandomAccess& reader, Size index)
  {
    return massResolvingPower(reader.getSpectrumMetadata(index));
  }

  MSSpectrum ms2Metadata(IMSExperimentRandomAccess& reader, Size index)
  {
    if (reader.getSpectrumMSLevel(index) == 2) return reader.getSpectrumMetadata(index);
    MSSpectrum s;
    s.setMSLevel(reader.getSpectrumMSLevel(index));
    s.setRT(reader.getSpectrumRT(index));
    return s;
  }

  std::string runtimeHint(const std::string& error)
  {
    std::string e = error;
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool runtime = e.find("dotnet") != std::string::npos || e.find(".net") != std::string::npos
                         || e.find("hostfxr") != std::string::npos || e.find("managed") != std::string::npos
                         || e.find("runtime") != std::string::npos || e.find("bridge") != std::string::npos;
    if (!runtime) return {};
    return "Reading .raw needs a .NET 8 (or newer) runtime: the release bundles carry one (dotnet/ beside the "
           "executable); otherwise install it, or set DOTNET_ROOT to where it is; "
           "OPENMS_THERMO_MANAGED_DIR may name the directory with the bridge's managed files "
           "(ThermoWrapperManaged.dll and the Thermo CommonCore assemblies).";
  }

  void useBundledRuntime()
  {
#ifdef WITH_THERMO_RAW
    const char* set = std::getenv("DOTNET_ROOT");
    if (set != nullptr && *set != '\0') return;
    const std::string dir = File::getExecutablePath() + "dotnet";
    if (!File::isDirectory(dir)) return;
#ifdef _WIN32
    _putenv_s("DOTNET_ROOT", dir.c_str());
#else
    ::setenv("DOTNET_ROOT", dir.c_str(), 0);
#endif
#ifdef __linux__
    // The bundled runtime must not depend on the machine having libicu: the
    // reader parses no culture-specific text, so invariant globalization is
    // enough (a user's own setting still wins).
    ::setenv("DOTNET_SYSTEM_GLOBALIZATION_INVARIANT", "1", 0);
#endif
#endif
  }
}
