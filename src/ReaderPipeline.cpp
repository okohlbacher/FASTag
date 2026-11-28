// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "ReaderPipeline.h"

#include <OpenMS/CONCEPT/Exception.h>

#include <algorithm>
#include <chrono>
#include <numeric>
#include <utility>

namespace FASTag
{
  namespace
  {
    using Clock = std::chrono::steady_clock;
    double secs(Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); }
  }

  ReaderPipeline::ReaderPipeline(std::size_t n, int readers, std::size_t window, ReadFn read, std::vector<char> mask) :
    n_(n), window_(std::max<std::size_t>(window, 1)), read_(std::move(read)), mask_(std::move(mask)),
    slots_(window_), read_s_(static_cast<std::size_t>(std::max(readers, 1)), 0.0),
    wait_s_(static_cast<std::size_t>(std::max(readers, 1)), 0.0)
  {
    for (std::size_t j = 0; j < window_; ++j) slots_[j].owner = j;
    const std::size_t r = static_cast<std::size_t>(std::max(readers, 1));
    threads_.reserve(r);
    try
    {
      for (std::size_t t = 0; t < r; ++t) threads_.emplace_back([this, t] { run_(t); });
    }
    catch (...)
    {
      abort();
      for (std::thread& t : threads_) t.join();
      throw;
    }
  }

  ReaderPipeline::~ReaderPipeline()
  {
    if (!joined_)
    {
      abort();
      for (std::thread& t : threads_)
        if (t.joinable()) t.join();
    }
  }

  void ReaderPipeline::run_(std::size_t reader)
  {
    for (;;)
    {
      if (stop_.load(std::memory_order_relaxed)) return;
      const std::size_t i = next_.fetch_add(1, std::memory_order_relaxed);
      if (i >= n_) return;
      Slot& s = slots_[i % window_];
      {
        std::unique_lock<std::mutex> lock(mutex_);
        if (s.owner != i)
        {
          const auto a = Clock::now();
          space_cv_.wait(lock, [&] { return s.owner == i || stop_.load(std::memory_order_relaxed); });
          wait_s_[reader] += secs(a, Clock::now());
        }
        if (stop_.load(std::memory_order_relaxed)) return;
        if (!mask_.empty() && !mask_[i])
        {
          // Not wanted: never read, never taken; the slot passes on.
          s.owner = i + window_;
          lock.unlock();
          space_cv_.notify_all();
          continue;
        }
      }
      OpenMS::MSSpectrum spectrum;
      try
      {
        const auto a = Clock::now();
        spectrum = read_(reader, i);
        read_s_[reader] += secs(a, Clock::now());
      }
      catch (...)
      {
        {
          std::lock_guard<std::mutex> guard(mutex_);
          if (!error_) error_ = std::current_exception();
          stop_.store(true);
        }
        space_cv_.notify_all();
        for (std::condition_variable& cv : data_cv_) cv.notify_all();
        return;
      }
      {
        std::lock_guard<std::mutex> guard(mutex_);
        s.spectrum = std::move(spectrum);
        s.filled = true;
      }
      data_cv_[i % STRIPES].notify_all();
    }
  }

  OpenMS::MSSpectrum ReaderPipeline::take(std::size_t i)
  {
    Slot& s = slots_[i % window_];
    std::unique_lock<std::mutex> lock(mutex_);
    data_cv_[i % STRIPES].wait(lock, [&] { return (s.owner == i && s.filled) || stop_.load(std::memory_order_relaxed); });
    if (!(s.owner == i && s.filled))
    {
      if (error_) std::rethrow_exception(error_);
      throw OpenMS::Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "spectrum reading stopped");
    }
    OpenMS::MSSpectrum out = std::move(s.spectrum);
    s.spectrum = OpenMS::MSSpectrum();
    s.filled = false;
    s.owner = i + window_;
    lock.unlock();
    space_cv_.notify_all();
    return out;
  }

  void ReaderPipeline::abort()
  {
    {
      std::lock_guard<std::mutex> guard(mutex_);
      stop_.store(true);
    }
    space_cv_.notify_all();
    for (std::condition_variable& cv : data_cv_) cv.notify_all();
  }

  void ReaderPipeline::finish()
  {
    for (std::thread& t : threads_)
      if (t.joinable()) t.join();
    joined_ = true;
    if (error_) std::rethrow_exception(error_);
  }

  double ReaderPipeline::readSeconds() const { return std::accumulate(read_s_.begin(), read_s_.end(), 0.0); }
  double ReaderPipeline::spaceWaitSeconds() const { return std::accumulate(wait_s_.begin(), wait_s_.end(), 0.0); }
}
