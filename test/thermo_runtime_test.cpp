// .NET runtime settings for Thermo's reader (src/ThermoInput.h, tuneRuntime;
// 1.16.7, #183): the server GC only from SERVER_GC_MIN_THREADS threads on.
//
//   thermo_runtime_test          serverGcHeaps() at the thresholds
//   thermo_runtime_test <n>      tuneRuntime() at n OpenMP threads, then the
//                                environment it leaves: server GC with 4
//                                heaps from the threshold on (a build with
//                                Thermo support and OpenMP), else none set
//
// tuneRuntime() runs once per process, so each thread count is its own run
// (CMakeLists.txt adds one test per count).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
#include "ThermoInput.h"

#include <cstdlib>
#include <iostream>
#include <string>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
  }

  std::string env(const char* name)
  {
    const char* v = std::getenv(name);
    return v ? v : "";
  }

  // Empty counts as not set, for tuneRuntime() as for the runtime.
  void clear(const char* name)
  {
#ifdef _WIN32
    _putenv_s(name, "");
#else
    ::unsetenv(name);
#endif
  }
}

int main(int argc, char** argv)
{
  namespace T = FASTag::Thermo;
  static_assert(T::serverGcHeaps(1) == 0 && T::serverGcHeaps(T::SERVER_GC_MIN_THREADS - 1) == 0,
                "below the threshold: the workstation GC");
  static_assert(T::serverGcHeaps(T::SERVER_GC_MIN_THREADS) == 4 && T::serverGcHeaps(224) == 4,
                "from the threshold on: 4 server GC heaps");
  check(T::serverGcHeaps(4) == 0 && T::serverGcHeaps(8) == 0 && T::serverGcHeaps(12) == 0,
        "4, 8 and 12 threads keep the workstation GC");
  check(T::serverGcHeaps(16) == 4 && T::serverGcHeaps(32) == 4, "16 and 32 threads: 4 server GC heaps");

  if (argc > 1)
  {
    const int n = std::atoi(argv[1]);
    for (const char* v : {"DOTNET_gcServer", "COMPlus_gcServer", "DOTNET_GCHeapCount", "COMPlus_GCHeapCount",
                          "DOTNET_GCNoAffinitize", "COMPlus_GCNoAffinitize"})
      clear(v);
    bool applies = T::supported();
#ifdef _OPENMP
    omp_set_num_threads(n);
#else
    applies = false;  // one thread: never the server GC
#endif
    T::tuneRuntime();
    if (applies && n >= T::SERVER_GC_MIN_THREADS)
    {
      check(env("DOTNET_gcServer") == "1", "server GC at " + std::to_string(n) + " threads");
      check(env("DOTNET_GCHeapCount") == "4", "4 heaps at " + std::to_string(n) + " threads, got '" +
                                                  env("DOTNET_GCHeapCount") + "'");
      check(env("DOTNET_GCNoAffinitize") == "1", "GC threads not pinned at " + std::to_string(n) + " threads");
    }
    else
    {
      check(env("DOTNET_gcServer").empty() && env("DOTNET_GCHeapCount").empty() &&
                env("DOTNET_GCNoAffinitize").empty(),
            "workstation GC (nothing set) at " + std::to_string(n) + " threads");
    }
    // Tiered PGO off at any thread count (a value the user set wins).
    if (T::supported())
      check(!env("DOTNET_TieredPGO").empty() || !env("COMPlus_TieredPGO").empty(), "DOTNET_TieredPGO set");
  }

  if (failures == 0) std::cout << "thermo_runtime_test: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
