// ReaderPipeline (-reader_threads): every wanted spectrum handed out exactly
// once and unchanged, whatever the number of readers, the window or the order
// in which the monotonic chunks of many takers arrive; unwanted ones never
// read; a reader's error reaches the taker; abort() releases waiting takers.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT

#include "ReaderPipeline.h"

#include <OpenMS/CONCEPT/Exception.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif
#if defined(_OPENMP) && _OPENMP >= 201511
#define FASTAG_MONOTONIC monotonic:
#else
#define FASTAG_MONOTONIC
#endif

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok) { ++failures; std::cerr << "FAIL: " << what << std::endl; }
  }

  OpenMS::MSSpectrum make(std::size_t i)
  {
    OpenMS::MSSpectrum s;
    s.setRT(static_cast<double>(i));
    s.setMSLevel(i % 7 == 0 ? 1 : 2);
    s.setNativeID("scan=" + std::to_string(i));
    for (std::size_t k = 0; k < i % 5; ++k)
    {
      OpenMS::Peak1D p;
      p.setMZ(100.0 + static_cast<double>(i) + static_cast<double>(k));
      p.setIntensity(1.0f + static_cast<float>(k));
      s.push_back(p);
    }
    return s;
  }

  bool same(const OpenMS::MSSpectrum& a, std::size_t i)
  {
    const OpenMS::MSSpectrum b = make(i);
    if (a.getRT() != b.getRT() || a.getMSLevel() != b.getMSLevel() || a.getNativeID() != b.getNativeID()
        || a.size() != b.size())
      return false;
    for (std::size_t k = 0; k < a.size(); ++k)
      if (a[k].getMZ() != b[k].getMZ() || a[k].getIntensity() != b[k].getIntensity()) return false;
    return true;
  }

  // Takes every wanted index from `takers` threads in monotonic dynamic chunks, as the loop does.
  void run(std::size_t n, int readers, std::size_t window, int takers, int chunk, bool masked)
  {
    std::vector<char> mask;
    if (masked)
    {
      mask.assign(n, 1);
      for (std::size_t i = 0; i < n; i += 3) mask[i] = 0;
    }
    std::vector<std::atomic<int>> reads(n);
    for (auto& r : reads) r.store(0);
    FASTag::ReaderPipeline pipe(n, readers, window,
                                [&](std::size_t, std::size_t i) {
                                  reads[i].fetch_add(1);
                                  return make(i);
                                },
                                mask);
    std::vector<char> ok(n, 0);
#pragma omp parallel for num_threads(takers) schedule(FASTAG_MONOTONIC dynamic, chunk)
    for (long long ii = 0; ii < static_cast<long long>(n); ++ii)
    {
      const std::size_t i = static_cast<std::size_t>(ii);
      if (!mask.empty() && !mask[i]) continue;
      ok[i] = same(pipe.take(i), i) ? 1 : 0;
    }
    pipe.finish();
    const std::string tag = "n=" + std::to_string(n) + " readers=" + std::to_string(readers) + " window=" +
                            std::to_string(window) + " takers=" + std::to_string(takers) + " chunk=" +
                            std::to_string(chunk) + (masked ? " masked" : "");
    bool all = true, once = true, unwanted = true;
    for (std::size_t i = 0; i < n; ++i)
    {
      const bool want = mask.empty() || mask[i];
      if (want && !ok[i]) all = false;
      if (want && reads[i].load() != 1) once = false;
      if (!want && reads[i].load() != 0) unwanted = false;
    }
    check(all, tag + ": every wanted spectrum taken unchanged");
    check(once, tag + ": every wanted spectrum read once");
    check(unwanted, tag + ": unwanted spectra not read");
  }
}

int main()
{
  for (int readers : {1, 2, 4})
    for (std::size_t window : {1u, 7u, 64u, 5000u})
      for (int takers : {1, 3, 8})
        for (int chunk : {1, 16, 256})
          for (bool masked : {false, true})
            run(2000, readers, window, takers, chunk, masked);
  run(0, 2, 16, 4, 16, false);

  // A reader's error reaches the taker of that spectrum (and of later ones).
  {
    FASTag::ReaderPipeline pipe(100, 2, 8, [](std::size_t, std::size_t i) {
      if (i == 40) throw std::runtime_error("bad scan 40");
      return make(i);
    });
    bool early = true;
    for (std::size_t i = 0; i < 40; ++i) early = early && same(pipe.take(i), i);
    check(early, "spectra before the failing one are handed out");
    bool threw = false;
    try { pipe.take(40); } catch (const std::runtime_error& e) { threw = std::string(e.what()) == "bad scan 40"; }
    check(threw, "the reader's error is rethrown by take()");
    threw = false;
    try { pipe.finish(); } catch (const std::runtime_error&) { threw = true; }
    check(threw, "finish() rethrows the reader's error");
  }

  // abort() releases a taker waiting for a spectrum that will not come.
  {
    std::atomic<bool> release{false};
    FASTag::ReaderPipeline pipe(10, 1, 4, [&](std::size_t, std::size_t i) {
      while (i == 5 && !release.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      return make(i);
    });
    for (std::size_t i = 0; i < 5; ++i) pipe.take(i);
    std::thread t([&] { std::this_thread::sleep_for(std::chrono::milliseconds(50)); pipe.abort(); release.store(true); });
    bool threw = false;
    try { pipe.take(5); } catch (const OpenMS::Exception::Precondition&) { threw = true; }
    t.join();
    check(threw, "abort() makes a waiting take() throw");
  }

  // Destroyed without finish() while readers wait for space: no hang.
  {
    FASTag::ReaderPipeline pipe(1000, 3, 4, [](std::size_t, std::size_t i) { return make(i); });
    pipe.take(0);
  }

  if (failures == 0) std::cout << "reader_pipeline_test: all checks passed" << std::endl;
  return failures == 0 ? 0 : 1;
}
