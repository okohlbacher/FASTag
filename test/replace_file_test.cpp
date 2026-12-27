// replaceFileAtomic (src/ReplaceFile.h): a new name, an existing target
// replaced, a missing source refused (the target intact). Windows: the target
// replaced while a reader holds it open with FILE_SHARE_DELETE (POSIX-
// semantics rename; the reader keeps the old bytes), while a reader without
// it (a C runtime stream) holds it for 300 ms (the bounded retry), and with a
// mapped target, where either outcome is allowed but never a damaged file.
// Then 4 threads x 50 replaces of one target while 2 threads hash it as
// buildtaxdb --pack does: no replace fails, the target is always one whole
// version.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "ReplaceFile.h"
#include "Sha256.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using FASTag::replaceFileAtomic;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok)
    {
      ++failures;
      std::cerr << "FAIL: " << what << "\n";
    }
  }
  void put(const fs::path& p, const std::string& text)
  {
    std::ofstream f(p, std::ios::binary);
    f << text;
  }
  std::string slurp(const fs::path& p)
  {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
  }
#ifdef _WIN32
  std::string readHandle(HANDLE h)
  {
    std::string s(64, '\0');
    DWORD got = 0;
    SetFilePointer(h, 0, nullptr, FILE_BEGIN);
    if (!ReadFile(h, &s[0], static_cast<DWORD>(s.size()), &got, nullptr)) return "<read error>";
    s.resize(got);
    return s;
  }
#endif
}

int main()
{
  const fs::path dir = fs::temp_directory_path() / ("replace_file_test-" + std::to_string(
#ifdef _WIN32
                                                        GetCurrentProcessId()
#else
                                                        ::getpid()
#endif
                                                            ));
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  const fs::path a = dir / "a.tmp", t = dir / "t.out";

  // A new name, then an existing target.
  put(a, "one");
  check(replaceFileAtomic(a, t), "rename to a new name");
  check(!fs::exists(a) && slurp(t) == "one", "new name: source gone, target has the bytes");
  put(a, "two");
  check(replaceFileAtomic(a, t, true), "replace an existing target");
  check(!fs::exists(a) && slurp(t) == "two", "replace: source gone, target has the new bytes");
  check(!replaceFileAtomic(dir / "missing", t), "a missing source is refused");
  check(slurp(t) == "two", "a refused replace leaves the target intact");

#ifdef _WIN32
  // A reader with FILE_SHARE_DELETE: replaced at once, the reader keeps the old file.
  {
    HANDLE r = CreateFileW(t.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    check(r != INVALID_HANDLE_VALUE, "open the target with FILE_SHARE_DELETE");
    put(a, "three");
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = replaceFileAtomic(a, t);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    check(ok, "replace while a FILE_SHARE_DELETE reader holds the target (error " + std::to_string(GetLastError()) + ")");
    std::cout << "replace_file_test: FILE_SHARE_DELETE reader open: " << (ok ? "replaced" : "refused") << " in " << ms << " ms\n";
    check(slurp(t) == "three", "the target has the new bytes");
    if (r != INVALID_HANDLE_VALUE)
    {
      check(readHandle(r) == "two", "the open reader still reads the old bytes");
      CloseHandle(r);
    }
  }
  // A reader without FILE_SHARE_DELETE (a C runtime stream), closed after 300 ms: the retry waits it out.
  {
    put(a, "four");
    HANDLE r = CreateFileW(t.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    check(r != INVALID_HANDLE_VALUE, "open the target without FILE_SHARE_DELETE");
    std::thread closer([r] {
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      if (r != INVALID_HANDLE_VALUE) CloseHandle(r);
    });
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = replaceFileAtomic(a, t);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    closer.join();
    check(ok, "replace once a reader without FILE_SHARE_DELETE closes within the retry window");
    std::cout << "replace_file_test: reader without FILE_SHARE_DELETE for 300 ms: " << (ok ? "replaced" : "refused") << " after "
              << ms << " ms\n";
    check(slurp(t) == "four", "the target has the new bytes after the retry");
  }
  // A mapped target (FILE_SHARE_DELETE): replaced or refused, never damaged.
  {
    HANDLE r = CreateFileW(t.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE m = r == INVALID_HANDLE_VALUE ? nullptr : CreateFileMappingW(r, nullptr, PAGE_READONLY, 0, 0, nullptr);
    const void* v = m == nullptr ? nullptr : MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    check(v != nullptr, "map the target");
    put(a, "five");
    const bool ok = replaceFileAtomic(a, t);
    const DWORD e = ok ? 0 : GetLastError();
    std::cout << "replace_file_test: mapped target: " << (ok ? "replaced" : "refused, error " + std::to_string(e)) << "\n";
    check(ok ? slurp(t) == "five" && !fs::exists(a) : slurp(t) == "four" && slurp(a) == "five",
          "a mapped target is either replaced or left intact with the source in place");
    if (v != nullptr) check(std::string(static_cast<const char*>(v), 4) == "four", "the mapping still shows the old bytes");
    if (v != nullptr) UnmapViewOfFile(v);
    if (m != nullptr) CloseHandle(m);
    if (r != INVALID_HANDLE_VALUE) CloseHandle(r);
    if (!ok) check(replaceFileAtomic(a, t) && slurp(t) == "five", "replaced once unmapped");
  }
#endif

  // Concurrent writers and hashing readers, as two buildtaxdb --pack of one output.
  {
    const std::string v1(100000, 'x'), v2(100000, 'y');
    put(t, v1);
    const std::string h1 = FASTag::sha256File(t.string());
    put(dir / "v2", v2);
    const std::string h2 = FASTag::sha256File((dir / "v2").string());
    check(h1.size() == 64 && h2.size() == 64 && h1 != h2, "the two versions hash");
    std::atomic<int> failed{0}, torn{0}, missing{0}, whole{0};
    std::atomic<bool> stop{false};
    std::vector<std::thread> ts;
    for (int r = 0; r < 2; ++r)
      ts.emplace_back([&] {
        while (!stop)
        {
          const std::string h = FASTag::sha256File(t.string());
          if (h.empty()) ++missing;
          else if (h != h1 && h != h2) ++torn;
          else ++whole;
        }
      });
    std::vector<std::thread> ws;
    for (int w = 0; w < 4; ++w)
      ws.emplace_back([&, w] {
        for (int i = 0; i < 50; ++i)
        {
          const fs::path s = dir / ("w" + std::to_string(w) + "-" + std::to_string(i));
          put(s, (i + w) % 2 ? v1 : v2);
          if (!replaceFileAtomic(s, t)) ++failed;
        }
      });
    for (auto& w : ws) w.join();
    stop = true;
    for (auto& r : ts) r.join();
    check(failed == 0, std::to_string(failed.load()) + " of 200 concurrent replaces failed");
    check(torn == 0, std::to_string(torn.load()) + " reads saw neither whole version");
    check(whole > 0, "the readers read the target");
    std::cout << "replace_file_test: 200 concurrent replaces, " << whole.load() << " whole reads, " << missing.load()
              << " opens refused\n";
#ifndef _WIN32
    check(missing == 0, std::to_string(missing.load()) + " reads found no target (rename(2) never leaves the name empty)");
#endif
    const std::string last = FASTag::sha256File(t.string());
    check(last == h1 || last == h2, "the target is one whole version at the end");
  }

  fs::remove_all(dir, ec);
  if (failures == 0) std::cout << "replace_file_test: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
