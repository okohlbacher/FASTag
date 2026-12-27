// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <OpenMS/KERNEL/MSSpectrum.h>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>

namespace FASTag
{
  /// Adapt an ordered, synchronous read(sink) to storeStreaming's pull contract.
  /// The reader stays in sink until the next pull releases its borrowed spectrum.
  class SpectrumPull
  {
  public:
    template<class Read>
    explicit SpectrumPull(Read read) : reader_([this, read] {
      std::exception_ptr failure;
      try
      {
        read([this](OpenMS::MSSpectrum& spectrum) {
          std::unique_lock<std::mutex> lock(mutex_);
          if (cancelled_) throw Cancelled{};
          current_ = &spectrum;
          changed_.notify_one();
          changed_.wait(lock, [this] { return !current_ || cancelled_; });
          if (cancelled_) throw Cancelled{};
        });
      }
      catch (...)
      {
        failure = std::current_exception();
      }
      std::lock_guard<std::mutex> lock(mutex_);
      error_ = failure;
      done_ = true;
      changed_.notify_one();
    }) {}

    ~SpectrumPull()
    {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        cancelled_ = true;
        changed_.notify_one();
      }
      reader_.join();
    }

    const OpenMS::MSSpectrum* next()
    {
      std::unique_lock<std::mutex> lock(mutex_);
      if (borrowed_)
      {
        current_ = nullptr;
        changed_.notify_one();
      }
      changed_.wait(lock, [this] { return current_ || done_; });
      if (error_) std::rethrow_exception(error_);
      borrowed_ = current_ != nullptr;
      return current_;
    }

  private:
    struct Cancelled {};
    std::mutex mutex_;
    std::condition_variable changed_;
    OpenMS::MSSpectrum* current_ = nullptr;
    bool borrowed_ = false, cancelled_ = false, done_ = false;
    std::exception_ptr error_;
    std::thread reader_; // start only after all shared state is initialized
  };
}
