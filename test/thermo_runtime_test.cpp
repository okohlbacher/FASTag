// .NET runtime settings for Thermo's reader (src/ThermoInput.h, tuneRuntime;
// 1.16.7, #183): the server GC only from SERVER_GC_MIN_THREADS threads on.
//
//   thermo_runtime_test          serverGcHeaps() at the thresholds,
//                                positiveHexCount() on heap-count values
//   thermo_runtime_test <n> [mode]
//                                tuneRuntime() at n OpenMP threads, then the
//                                environment it leaves. Without Thermo
//                                support nothing changes; with it,
//                                DOTNET_TieredPGO=0 always, and the GC
//                                settings below (without OpenMP: one thread).
//                                mode, the user's setting beforehand:
//     (none)                     nothing: the server GC with 4 heaps from the
//                                threshold on, else no GC setting
//     heapcount                  DOTNET_GCHeapCount=2: the server GC with the
//                                user's 2 heaps at any n > 1
//     legacy-heapcount           COMPlus_GCHeapCount=2: the same, the count
//                                left to the legacy name
//     heapcount0                 DOTNET_GCHeapCount=0 (a heap per core to the
//                                runtime): no request; the default rule
//     ws                         COMPlus_gcServer=0: no GC setting, at any n
//     ws-heapcount               COMPlus_gcServer=0 and DOTNET_GCHeapCount=2:
//                                the user's workstation GC wins
//     server                     DOTNET_gcServer=1: no other GC setting
//
// tuneRuntime() runs once per process, so each case is its own run
// (CMakeLists.txt adds one test per case).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "ThermoInput.h"

#include <algorithm>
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

  void set(const char* name, const char* value)
  {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    ::setenv(name, value, 1);
#endif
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
  for (const char* v : {"1", "2", "a", "0x2", "0X10", "002", "ffffffff"})
    check(T::positiveHexCount(v), std::string("a heap count: '") + v + "'");
  for (const char* v : {"", "0", "00", "0x", "0x0", "-2", "2 ", " 2", "abc!", "two", "1ffffffff"})
    check(!T::positiveHexCount(v), std::string("not a heap count: '") + v + "'");
  check(!T::positiveHexCount(nullptr), "not a heap count: null");

  if (argc > 1)
  {
    const int n = std::atoi(argv[1]);
    const std::string mode = argc > 2 ? argv[2] : "";
    for (const char* v : {"DOTNET_gcServer", "COMPlus_gcServer", "DOTNET_GCHeapCount", "COMPlus_GCHeapCount",
                          "DOTNET_GCNoAffinitize", "COMPlus_GCNoAffinitize", "DOTNET_TieredPGO", "COMPlus_TieredPGO"})
      clear(v);
    if (mode == "heapcount") set("DOTNET_GCHeapCount", "2");
    else if (mode == "legacy-heapcount") set("COMPlus_GCHeapCount", "2");
    else if (mode == "heapcount0") set("DOTNET_GCHeapCount", "0");
    else if (mode == "ws") set("COMPlus_gcServer", "0");
    else if (mode == "ws-heapcount") { set("COMPlus_gcServer", "0"); set("DOTNET_GCHeapCount", "2"); }
    else if (mode == "server") set("DOTNET_gcServer", "1");
    else if (!mode.empty()) { std::cerr << "unknown mode " << mode << "\n"; return 2; }
    int threads = 1;  // what tuneRuntime() sees
#ifdef _OPENMP
    omp_set_num_threads(n);
    threads = std::max(1, omp_get_max_threads());  // read back, as tuneRuntime() reads it
#endif  // without OpenMP: one thread
    T::tuneRuntime();
    const std::string at = " at " + std::to_string(n) + " threads" + (mode.empty() ? "" : " (" + mode + ")");
    const auto expect = [&](const char* name, const std::string& want) {
      check(env(name) == want, std::string(name) + " '" + env(name) + "', expected '" + want + "'" + at);
    };
    const bool heap_mode = mode == "heapcount" || mode == "legacy-heapcount";  // a count that asks
    const bool ws_mode = mode == "ws" || mode == "ws-heapcount";
    // The user's own settings stay as they were, in every build.
    expect("COMPlus_gcServer", ws_mode ? "0" : "");
    expect("COMPlus_GCHeapCount", mode == "legacy-heapcount" ? "2" : "");
    const std::string user_count =
        mode == "heapcount" || mode == "ws-heapcount" ? "2" : (mode == "heapcount0" ? "0" : "");
    if (!T::supported())
    {
      // No Thermo support: tuneRuntime() is a no-op.
      expect("DOTNET_gcServer", mode == "server" ? "1" : "");
      expect("DOTNET_GCHeapCount", user_count);
      expect("DOTNET_GCNoAffinitize", "");
      expect("DOTNET_TieredPGO", "");
    }
    else
    {
      expect("DOTNET_TieredPGO", "0");
      // Whether FASTag starts the server GC itself.
      const bool fastag_server = !ws_mode && mode != "server" &&
                                 (threads >= T::SERVER_GC_MIN_THREADS || (heap_mode && threads > 1));
      expect("DOTNET_gcServer", mode == "server" || fastag_server ? "1" : "");
      // The user's count stands; FASTag's 4 only where the user gave none.
      expect("DOTNET_GCHeapCount",
             !user_count.empty() ? user_count : (fastag_server && mode != "legacy-heapcount" ? "4" : ""));
      expect("DOTNET_GCNoAffinitize", fastag_server ? "1" : "");
    }
  }

  if (failures == 0) std::cout << "thermo_runtime_test: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
