// Dedicated reader threads for a random-access spectrum reader.
//
// WHY THIS EXISTS: with Thermo .raw input every tagging thread reads its own
// spectra through its own clone of the vendor reader, which runs in .NET and
// costs more per spectrum the more threads are inside it at once (README,
// "Reading Thermo .raw files"). ReaderPipeline (-reader_threads n) keeps that
// number small and fixed instead: R reader threads, each with its own reader,
// read the wanted spectra in index order into a bounded window; the tagging
// threads take them by index. Results do not depend on R or on the window:
// every spectrum is read by the same reader call and recorded at its own index.
// Measured in 1.17 it is not faster than the tagging threads reading for
// themselves (they are in the reader only ~10% of the time), so it is opt-in.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <OpenMS/KERNEL/MSSpectrum.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace FASTag
{
  /**
    @brief The reader threads -reader_threads 0 (auto) gives a Thermo .raw run
    with @p tagging_threads tagging threads (README, "Reading Thermo .raw files").

    None: measured on PXD000561 and PXD001945 runs (1.17), tagging threads
    that read their own spectra were as fast as or faster than any number of
    dedicated readers at 8-32 tagging threads, and up to 2.2x faster on
    Orbitrap runs at 32 (each thread is inside the reader only ~10% of the
    time, so few threads compete there at once, while dedicated readers run
    at half their stand-alone speed beside the tagging threads). Kept as a
    function so that a reader that does profit can be given a rule.
  */
  inline int autoReaderThreads(int /*tagging_threads*/)
  {
    return 0;
  }

  /**
    @brief R reader threads reading spectra 0..n-1 in index order into a window of W slots,
    taken by index from any thread.

    Spectrum i lives in slot i % W. A reader may fill it once spectrum i - W has
    been taken, so at most W read and untaken spectra are held. The takers should
    move forward through the run, as FASTag's monotonic chunks do; a take() of a
    spectrum the readers have not reached waits. Deadlock-free for any W >= 1:
    readers claim indices in increasing order, so the lowest untaken wanted
    index is always claimed or claimable and its slot is free.

    Spectra not in the mask are neither read nor taken.
  */
  class ReaderPipeline
  {
  public:
    /// Reads spectrum @p index with reader thread @p reader's own reader.
    using ReadFn = std::function<OpenMS::MSSpectrum(std::size_t reader, std::size_t index)>;

    /**
      @brief Starts @p readers threads reading.
      @param[in] n number of spectra (indices 0..n-1)
      @param[in] readers reader threads (at least 1)
      @param[in] window slots (at least 1)
      @param[in] read the read function; called from the reader threads only
      @param[in] mask per index, whether it is wanted (empty = all)
    */
    ReaderPipeline(std::size_t n, int readers, std::size_t window, ReadFn read, std::vector<char> mask = {});
    /// Stops the readers and waits for them.
    ~ReaderPipeline();
    ReaderPipeline(const ReaderPipeline&) = delete;
    ReaderPipeline& operator=(const ReaderPipeline&) = delete;

    /**
      @brief Spectrum @p i, waiting until it is read. Each wanted index exactly once.
      @throw the first reader's error, rethrown; OpenMS::Exception::Precondition after abort()
    */
    OpenMS::MSSpectrum take(std::size_t i);

    /// Stops reading; waiting take()s throw. Thread-safe.
    void abort();

    /// Waits for the readers to end and rethrows a reader's error.
    void finish();

    /// Thread-seconds the readers spent in the read function (FASTAG_TIMING).
    double readSeconds() const;
    /// Thread-seconds the readers waited for a free slot (the takers were behind).
    double spaceWaitSeconds() const;

  private:
    struct Slot
    {
      std::size_t owner = 0;   ///< the index this slot holds or may take next
      bool filled = false;
      OpenMS::MSSpectrum spectrum;
    };
    static constexpr std::size_t STRIPES = 64;

    void run_(std::size_t reader);

    const std::size_t n_, window_;
    ReadFn read_;
    const std::vector<char> mask_;
    std::vector<Slot> slots_;
    std::mutex mutex_;
    std::condition_variable space_cv_;
    std::condition_variable data_cv_[STRIPES];
    std::atomic<std::size_t> next_{0};
    std::atomic<bool> stop_{false};
    std::exception_ptr error_;  ///< first reader failure (mutex_)
    std::vector<double> read_s_, wait_s_;
    std::vector<std::thread> threads_;
    bool joined_ = false;
  };
}
