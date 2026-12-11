// ChunkFlusher: writes text chunks to their streams from a thread of its own.
//
// The tag table's writer thread composes the rows of each spectrum, in input
// order, into chunks of a few MB and writes each full chunk to its stream.
// The write (the kernel's copy into the page cache) was about three quarters
// of that thread's time, and at 128 threads that thread alone took longer
// than the tagging loop: 0.38-0.41 s against 0.28-0.37 s on the
// 166,697-spectrum run on dax, so the run waited 0.17-0.19 s for it after
// the loop (mzPeak and mzML alike). Handed to a ChunkFlusher, a chunk is
// written while the writer composes the next one.
//
// Chunks are written in the order they were handed over, so each stream gets
// the same bytes in the same order as from direct writes. A stream that has
// chunks pending belongs to the flusher: nothing else may touch it until
// finish() has returned. A failed write leaves the stream failed, as a direct
// write would (the caller checks the stream afterwards); an exception thrown
// by a write (a stream with exceptions enabled) is rethrown by finish(), and
// the chunks after it are not written. Where no thread can be started, put()
// writes the chunk itself.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <exception>
#include <mutex>
#include <ostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace FASTag
{
  class ChunkFlusher
  {
  public:
    /**
      @brief Starts the writing thread.
      @param[in] max_pending chunks handed over and not yet being written before put() waits (at least 1)
    */
    explicit ChunkFlusher(std::size_t max_pending = 2) : max_pending_(max_pending < 1 ? 1 : max_pending)
    {
      try
      {
        thread_ = std::thread([this] { run_(); });
      }
      catch (...)
      {
        // no thread: put() writes on the caller's thread
      }
    }

    /// @brief finish(), any exception dropped (call finish() to see it).
    ~ChunkFlusher()
    {
      try
      {
        finish();
      }
      catch (...)
      {
      }
    }

    ChunkFlusher(const ChunkFlusher&) = delete;
    ChunkFlusher& operator=(const ChunkFlusher&) = delete;

    /**
      @brief Hands @p chunk over to be written to @p os after the chunks handed over before it.

      Waits while max_pending chunks are pending. @p chunk is left empty, with
      the capacity of a chunk already written (or of its own) for the next one.
      @param[in] os the stream, untouched by anyone else until finish() has returned
      @param[in,out] chunk the text; empty afterwards
    */
    void put(std::ostream& os, std::string& chunk)
    {
      if (chunk.empty()) return;
      if (!thread_.joinable())
      {
        os.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        chunk.clear();
        return;
      }
      const std::size_t cap = chunk.capacity();
      std::string next;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this] { return queue_.size() < max_pending_; });
        queue_.emplace_back(&os, std::move(chunk));
        if (!spare_.empty())
        {
          next = std::move(spare_.back());
          spare_.pop_back();
        }
      }
      cv_.notify_all();
      if (next.capacity() < cap) next.reserve(cap);
      chunk = std::move(next);
      chunk.clear();
    }

    /**
      @brief Waits until every chunk handed over is written and stops the thread.

      Afterwards put() writes on the caller's thread.
      @throw the first exception a write threw
    */
    void finish()
    {
      if (thread_.joinable())
      {
        {
          std::lock_guard<std::mutex> lock(mutex_);
          stopping_ = true;
        }
        cv_.notify_all();
        thread_.join();
      }
      if (failed_)
      {
        std::exception_ptr e = failed_;
        failed_ = nullptr;
        std::rethrow_exception(e);
      }
    }

    /// @brief Seconds the thread spent writing (read after finish()).
    double busySeconds() const { return busy_; }

  private:
    void run_()
    {
      std::unique_lock<std::mutex> lock(mutex_);
      for (;;)
      {
        cv_.wait(lock, [this] { return !queue_.empty() || stopping_; });
        if (queue_.empty()) return;  // stopping, and everything written
        std::pair<std::ostream*, std::string> item = std::move(queue_.front());
        queue_.pop_front();
        lock.unlock();
        if (!failed_)
        {
          const auto a = std::chrono::steady_clock::now();
          try
          {
            item.first->write(item.second.data(), static_cast<std::streamsize>(item.second.size()));
          }
          catch (...)
          {
            failed_ = std::current_exception();
          }
          busy_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
        }
        item.second.clear();
        lock.lock();
        spare_.push_back(std::move(item.second));
        lock.unlock();
        cv_.notify_all();  // room for put()
        lock.lock();
      }
    }

    const std::size_t max_pending_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::pair<std::ostream*, std::string>> queue_;  ///< handed over, not yet being written (mutex_)
    std::vector<std::string> spare_;                           ///< written chunks' buffers, for put() (mutex_)
    bool stopping_ = false;                                     ///< finish() was called (mutex_)
    std::exception_ptr failed_;  ///< the first exception a write threw (the thread's until it is joined)
    double busy_ = 0;            ///< the thread's until it is joined
    std::thread thread_;         ///< last: started once everything above is
  };
}
