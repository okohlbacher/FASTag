// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "MzPeakStream.h"
#include "ScanTic.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/FORMAT/OPTIONS/PeakFileOptions.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>
#ifdef FASTAG_HAVE_MZPEAK_RANDOM_ACCESS
#include <OpenMS/FORMAT/OnDiscMzPeakExperiment.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <utility>

#ifdef _OPENMP
#include <omp.h>
#endif

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <unistd.h>
#endif

using namespace OpenMS;

namespace FASTag
{
  namespace
  {
    void setThreads(int threads)
    {
#ifdef _OPENMP
      // The OpenMP thread count is per thread: a new thread starts from the
      // process default, not from what the caller set.
      omp_set_num_threads(std::max(1, threads));
#else
      static_cast<void>(threads);
#endif
    }

    /// mzPeakPasses(): an open is counted before every MzPeakFile::transform() of this file, a peak pass when a pass
    /// hands its consumer the first spectrum with peaks (what MzPeakFile decoded, not what the caller asked for).
    std::atomic<std::size_t> g_opens{0}, g_peak_passes{0}, g_ms1_with_peaks{0};
    void countOpen()
    {
      ++g_opens;
    }
    /// @p seen: the consumer's flag, false at the start of its pass. Also counts the MS1 spectra OpenMS handed out
    /// with peaks (none where it can skip them, see peakReader()).
    void notePeaks(bool& seen, const MSSpectrum& s)
    {
      if (s.empty()) return;
      if (s.getMSLevel() == 1) ++g_ms1_with_peaks;
      if (seen) return;
      seen = true;
      ++g_peak_passes;
    }

    /// The MzPeakFile of a pass that reads peaks. FASTag reads the peaks of MS2 only (the stream drops the others,
    /// readMzPeakSpectra()'s callers ask for MS2), so the MS1 spectra come without them: they keep their place in the
    /// run, and OpenMS does not decode or copy their peaks (it still reads the Parquet row groups they share with
    /// MS2). MS3 and above are still decoded and dropped (few and small).
    /// @p ms1_peaks: the QC monitor reads the MS1 peaks too (TIC fallback, reference ion).
    MzPeakFile peakReader(bool ms1_peaks = false)
    {
      MzPeakFile f;
#ifdef FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS
      if (!ms1_peaks) f.getOptions().setSkipPeaksMSLevels({1});
#else
      static_cast<void>(ms1_peaks);
#endif
      return f;
    }

    /// The memory a held spectrum costs, estimated: its peaks and data arrays, its precursors, and 1 KiB for the slot
    /// (the map node, the MSSpectrum and its metadata; 752 B per held centroided MS2 were measured on top of its
    /// peaks). Only the read-ahead is bounded by it.
    std::size_t heldBytes(const MSSpectrum& s)
    {
      std::size_t b = 1024 + s.size() * sizeof(Peak1D) + s.getPrecursors().size() * sizeof(Precursor);
      for (const auto& a : s.getFloatDataArrays()) b += a.size() * sizeof(float);
      for (const auto& a : s.getIntegerDataArrays()) b += a.size() * sizeof(Int);
      for (const auto& a : s.getStringDataArrays()) b += a.size() * sizeof(std::string);
      return b;
    }

#ifdef __linux__
    /// The lowest memory limit of the cgroup of this process and of every cgroup above it (v2 memory.max, v1
    /// memory.limit_in_bytes), 0 when none is set or visible. A batch scheduler often limits the job, a cgroup above
    /// the task's.
    std::uint64_t cgroupMemoryLimit()
    {
      std::ifstream in("/proc/self/cgroup");
      std::string line;
      std::uint64_t lowest = 0;
      while (std::getline(in, line))
      {
        // <id>:<controllers>:<path>; v2 has no controllers
        const std::size_t a = line.find(':');
        const std::size_t b = a == std::string::npos ? a : line.find(':', a + 1);
        if (b == std::string::npos) continue;
        const std::string controllers = "," + line.substr(a + 1, b - a - 1) + ",";
        std::string root, file;
        if (controllers == ",,") root = "/sys/fs/cgroup", file = "memory.max";
        else if (controllers.find(",memory,") != std::string::npos)
          root = "/sys/fs/cgroup/memory", file = "memory.limit_in_bytes";
        else continue;
        for (std::string dir = line.substr(b + 1);;)
        {
          std::ifstream f(root + dir + "/" + file);
          std::string v;
          // "max" and v1's near-2^63 are no limit
          const std::uint64_t limit = f >> v ? std::strtoull(v.c_str(), nullptr, 10) : 0;
          if (limit > 0 && limit < (std::uint64_t(1) << 62) && (lowest == 0 || limit < lowest)) lowest = limit;
          const std::size_t slash = dir.rfind('/');
          if (dir.empty() || slash == std::string::npos) break;
          dir.erase(slash);
        }
      }
      return lowest;
    }
#endif

    /// The memory this process may use: the physical memory, or a lower limit; 0 when not known.
    std::uint64_t memoryLimit()
    {
      std::uint64_t mem = 0;
#ifdef _WIN32
      MEMORYSTATUSEX m;
      m.dwLength = sizeof(m);
      if (GlobalMemoryStatusEx(&m)) mem = m.ullTotalPhys;
#else
      const long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGESIZE);
      if (pages > 0 && page > 0) mem = static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(page);
#endif
      const auto lower = [&mem](std::uint64_t limit) {
        if (limit > 0 && (mem == 0 || limit < mem)) mem = limit;
      };
#ifdef __linux__
      lower(cgroupMemoryLimit());
#endif
      if (const char* slurm = std::getenv("SLURM_MEM_PER_NODE")) lower(std::strtoull(slurm, nullptr, 10) << 20);
      return mem;
    }

    /// An OpenMS exception for anything else the reader throws.
    [[noreturn]] void rethrowAsOpenMS(const std::exception_ptr& e, const std::string& path)
    {
      try
      {
        std::rethrow_exception(e);
      }
      catch (const Exception::BaseException&)
      {
        throw;
      }
      catch (const std::exception& x)
      {
        throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path,
                                    std::string("mzPeak read failed: ") + x.what());
      }
    }
  }

  MzPeakStream::Block::Block()
    : slots(new Slot[BLOCK]), state(new std::atomic<std::uint32_t>[BLOCK])
  {
    for (std::size_t o = 0; o < BLOCK; ++o) state[o].store(0, std::memory_order_relaxed);
  }

  MzPeakStream::MzPeakStream(const std::string& path, int threads, std::size_t window, std::size_t read_ahead,
                             bool monitor, bool calibrate)
    : path_(path), window_(std::max<std::size_t>(1, window)), read_ahead_(read_ahead),
      resume_(window_ - std::clamp<std::size_t>(window_ / 8, 1, 256))
  {
    monitor_ = monitor;
    calibrate_ = monitor && calibrate;
    threads_ = std::max(1, threads);
    reader_ = std::thread([this] { run_(); });
  }

  MzPeakStream::~MzPeakStream()
  {
    abort();
    if (reader_.joinable()) reader_.join();
    // The blocks still in use, with the spectra no take() claimed (after an abort or a failed loop).
    for (std::size_t k = 0; k < nblocks_; ++k)
    {
      Block* b = blocks_[k].load(std::memory_order_acquire);
      if (!b) continue;
      for (std::size_t o = 0; o < BLOCK; ++o)
        if (b->state[o].load(std::memory_order_relaxed) != 0) b->at(o)->~MSSpectrum();
      delete b;
    }
  }

  void MzPeakStream::run_()
  {
    // Reading ahead, half the threads: the acquisition check decodes the
    // same archive meanwhile (FASTag), and the two passes share a critical
    // section for every reader they set up and the allocator. With all of
    // them, the check took 1.1 s longer on a 166,697-spectrum point archive
    // (3.2 instead of 2.1 s at 8 decoding threads), more than the read-ahead
    // saved; with half, 0.3-0.5 s, and the reader still reads most of the
    // run before the loop starts.
    decoding_ = read_ahead_ > 0 ? std::max(1, threads_ / 2) : threads_;
    setThreads(decoding_);
    std::exception_ptr error;
    try
    {
      countOpen();
      peakReader(monitor_).transform(path_, this);
    }
    catch (const Aborted&)
    {
    }
    catch (...)
    {
      error = std::current_exception();
    }
    try
    {
      leaveBlock_();
    }
    catch (...)  // (the retired-block list could not grow: reported, not std::terminate on the reader thread)
    {
      if (!error) error = std::current_exception();
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!error && !aborted_ && next_ != expected_)
      {
        try
        {
          throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path_,
                                      "mzPeak run announced " + std::to_string(expected_) + " spectra but held "
                                          + std::to_string(next_));
        }
        catch (...)
        {
          error = std::current_exception();
        }
      }
      error_ = error;
      produced_ = std::max(produced_, next_);
      done_ = true;
      progress_.done = std::chrono::steady_clock::now();
      wakeTakers_();
    }
    header_cv_.notify_all();
  }

  void MzPeakStream::wakeTakers_()
  {
    // Under mutex_: a take() frees its condition variable only after it
    // reacquired the lock, so none is reused before its notify.
    for (const Waiter& w : waiters_) w.cv->notify_one();
    waiters_.clear();
    min_want_.store(NO_WANT, std::memory_order_seq_cst);
  }

  void MzPeakStream::setExperimentalSettings(const ExperimentalSettings& exp)
  {
    settings_ = exp;
  }

  void MzPeakStream::setExpectedSize(Size expectedSpectra, Size /*expectedChromatograms*/)
  {
    std::unique_lock<std::mutex> lock(mutex_);
    expected_ = expectedSpectra;
    // Built whole before it is published: if the allocation fails, the destructor sees no table (nblocks_ 0).
    const std::size_t nblocks = (expected_ + BLOCK - 1) / BLOCK;
    std::unique_ptr<std::atomic<Block*>[]> table(new std::atomic<Block*>[nblocks]);
    for (std::size_t k = 0; k < nblocks; ++k) table[k].store(nullptr, std::memory_order_relaxed);
    blocks_ = std::move(table);
    nblocks_ = nblocks;
    sized_.store(true, std::memory_order_release);
    have_size_ = true;
    header_cv_.notify_all();
    // No spectrum before start(): it says which ones to keep.
    header_cv_.wait(lock, [this] { return started_ || aborted_; });
    if (aborted_) throw Aborted();
  }

  std::size_t MzPeakStream::size()
  {
    std::unique_lock<std::mutex> lock(mutex_);
    header_cv_.wait(lock, [this] { return have_size_ || done_; });
    // Once the size is known, a later read error is take()'s and finish()'s
    // to report: started at the open, the reader may fail before the caller
    // asks again, and the caller's checks in between come first.
    if (error_ && !have_size_) rethrowAsOpenMS(error_, path_);
    return expected_;
  }

  std::size_t MzPeakStream::readAheadBudget()
  {
    // 1/8: the read-ahead comes on top of what the run needs anyway (2.6-2.9 GB
    // at 16-128 threads on a 166,697-spectrum point archive, where reading all
    // of it ahead adds about 1 GB), and a cluster job's limit is often tight.
    // 2 GiB holds such a run whole (centroided MS2 cost about 6.6 KB each, MS1
    // without peaks about 1 KB), and still 87,000 profile MS2 of 24 KB.
    constexpr std::uint64_t CAP = std::uint64_t(2) << 30;
    return static_cast<std::size_t>(std::min(CAP, memoryLimit() / 8));
  }

  std::size_t MzPeakStream::held() const
  {
    // taken_ first: every spectrum counted in it was staged before, so the difference never goes below 0
    const std::size_t taken = taken_.load(std::memory_order_seq_cst);
    return staged_.load(std::memory_order_seq_cst) - taken;
  }

  MzPeakStream::Progress MzPeakStream::progress() const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    return progress_;
  }

  void MzPeakStream::start(std::vector<char> mask, std::set<std::size_t> keep_copy, Centroid::Policy picking)
  {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      mask_ = std::move(mask);
      keep_copy_ = std::move(keep_copy);
      picking_ = picking;
      started_ = true;
    }
    header_cv_.notify_all();
  }

  bool MzPeakStream::full_(std::size_t held) const
  {
    // Until the first take() (FASTag: until its tagging loop starts, after the acquisition check's own pass over
    // the archive), the window alone would stop the reader for seconds with nobody taking.
    return held >= window_ && (taking_.load(std::memory_order_relaxed) || staged_bytes_ >= read_ahead_);
  }

  void MzPeakStream::publish_(std::size_t upto)
  {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      produced_ = std::max(produced_, upto);
      while (!waiters_.empty() && waiters_.front().want < produced_)
      {
        wake_.push_back(waiters_.front().cv);
        std::pop_heap(waiters_.begin(), waiters_.end(), std::greater<>());
        waiters_.pop_back();
      }
      min_want_.store(waiters_.empty() ? NO_WANT : waiters_.front().want, std::memory_order_seq_cst);
    }
    // Outside the lock, so the woken take() does not block on it at once. A
    // condition variable reused meanwhile by another take() (this one's
    // returned first, on a spurious wake-up) costs that one a spurious wake-up.
    for (std::condition_variable* cv : wake_) cv->notify_one();
    wake_.clear();
  }

  void MzPeakStream::waitForRoom_(std::size_t i)
  {
    // What the takers took, as the reader last read it: the held count it gives is at least the true one, so
    // the shared counters are read only when that count says the reader may have to wait.
    const std::size_t staged = staged_.load(std::memory_order_relaxed);
    if (!full_(staged - taken_seen_) && !aborted_) return;
    taken_seen_ = taken_.load(std::memory_order_acquire);
    if (!full_(staged - taken_seen_) && !aborted_) return;
    publish_(i);
    std::unique_lock<std::mutex> lock(mutex_);
    if (!taking_.load(std::memory_order_relaxed) && !progress_.budget)
    {
      progress_.budget = std::chrono::steady_clock::now();
      progress_.budget_held = staged - taken_seen_;
    }
    // The flag is set again before every sleep: a take() clears it when it wakes the reader, and a wake-up that
    // finds no room yet must not leave the reader asleep with the flag down. seq_cst with tookOne_(): either a
    // take() sees the reader waiting, or the reader sees the take().
    const auto room = [&] { return aborted_ || staged - taken_.load(std::memory_order_seq_cst) <= resume_; };
    for (;;)
    {
      reader_waiting_.store(true, std::memory_order_seq_cst);
      if (room()) break;
      space_cv_.wait(lock);
    }
    reader_waiting_.store(false, std::memory_order_relaxed);
    if (aborted_) throw Aborted();
    taken_seen_ = taken_.load(std::memory_order_acquire);
  }

  void MzPeakStream::stage_(std::size_t i, MSSpectrum& s)
  {
    const std::size_t k = i / BLOCK, o = i % BLOCK;
    if (!cur_ || cur_k_ != k)
    {
      leaveBlock_();
      // A block retired by the takers, else a shell, else a new one; the slots of free blocks beyond what the
      // window needs are freed here, by the thread that allocated them.
      std::size_t first_shell = shells_.size();
      {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        if (!free_blocks_.empty())
        {
          cur_ = free_blocks_.back().release();
          free_blocks_.pop_back();
        }
        const std::size_t keep = window_ / BLOCK + 8;
        while (free_blocks_.size() > keep)
        {
          shells_.push_back(std::move(free_blocks_.back()));
          free_blocks_.pop_back();
        }
      }
      for (std::size_t s = first_shell; s < shells_.size(); ++s) shells_[s]->slots.reset();
      if (!cur_ && !shells_.empty())
      {
        cur_ = shells_.back().release();
        shells_.pop_back();
      }
      if (!cur_) cur_ = new Block();
      if (!cur_->slots) cur_->slots.reset(new Block::Slot[BLOCK]);
      cur_k_ = k;
      cur_->refs.store(1, std::memory_order_relaxed);
      blocks_[k].store(cur_, std::memory_order_seq_cst);  // (seq_cst: ordered before the state stores, see ready_())
    }
    if (read_ahead_ > 0 && !taking_.load(std::memory_order_relaxed)) staged_bytes_ += heldBytes(s);
    new (cur_->slots[o].raw) MSSpectrum(std::move(s));
    cur_->refs.fetch_add(1, std::memory_order_relaxed);
    staged_.store(staged_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);  // the reader alone writes it
    // The spectrum is there (release); seq_cst with take()'s wait: either the take() sees it, or the reader sees
    // the take() waiting (min_want_, consumeSpectrum()).
    cur_->state[o].store(static_cast<std::uint32_t>(k + 1), std::memory_order_seq_cst);
  }

  void MzPeakStream::leaveBlock_()
  {
    if (!cur_) return;
    Block* b = cur_;
    cur_ = nullptr;
    release_(cur_k_, b);
  }

  void MzPeakStream::release_(std::size_t k, Block* b)
  {
    if (b->refs.fetch_sub(1, std::memory_order_acq_rel) != 1) return;
    blocks_[k].store(nullptr, std::memory_order_release);
    std::lock_guard<std::mutex> lock(pool_mutex_);
    free_blocks_.emplace_back(b);  // (if the list cannot grow, b leaks: a stale take() may still read it, see blocks_)
  }

  MzPeakStream::Block* MzPeakStream::claim_(std::size_t i)
  {
    if (!sized_.load(std::memory_order_acquire) || i >= expected_) return nullptr;
    const std::size_t k = i / BLOCK;
    Block* b = blocks_[k].load(std::memory_order_acquire);
    if (!b) return nullptr;
    std::uint32_t full = static_cast<std::uint32_t>(k + 1);
    return b->state[i % BLOCK].compare_exchange_strong(full, 0, std::memory_order_acq_rel) ? b : nullptr;
  }

  bool MzPeakStream::ready_(std::size_t i) const
  {
    if (!sized_.load(std::memory_order_acquire) || i >= expected_) return false;
    const std::size_t k = i / BLOCK;
    const Block* b = blocks_[k].load(std::memory_order_seq_cst);
    return b && b->state[i % BLOCK].load(std::memory_order_seq_cst) == static_cast<std::uint32_t>(k + 1);
  }

  void MzPeakStream::tookOne_()
  {
    // seq_cst with waitForRoom_(): either the reader sees this take(), or this take() sees the reader waiting
    const std::size_t taken = taken_.fetch_add(1, std::memory_order_seq_cst) + 1;
    if (!reader_waiting_.load(std::memory_order_seq_cst)) return;
    // The reader waits: what it staged stands still. Checked again under the lock, against the count then (the
    // reader may have woken and gone back to sleep in between).
    if (staged_.load(std::memory_order_acquire) - taken > resume_) return;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!reader_waiting_.load(std::memory_order_relaxed)) return;
    if (staged_.load(std::memory_order_relaxed) - taken_.load(std::memory_order_seq_cst) > resume_) return;
    reader_waiting_.store(false, std::memory_order_relaxed);
    space_cv_.notify_one();
  }

  void MzPeakStream::consumeSpectrum(SpectrumType& s)
  {
    // First: a spectrum outside the mask takes no lock below, so without this
    // an abort() would wait until the reader reached the next spectrum in
    // the mask, or the end of the run.
    if (aborted_) throw Aborted();
    notePeaks(peaks_seen_, s);
    const std::size_t i = next_++;
    // (the block table holds the spectra the run announced; an archive that hands out more is damaged)
    if (!sized_.load(std::memory_order_relaxed) || i >= expected_)
      throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path_,
                                  "mzPeak run announced " + std::to_string(expected_) + " spectra but held more");
    read_.store(next_, std::memory_order_relaxed);
    // Other peaks than the MS2's are read only for the QC monitor (peakReader()), and held only where it needs them:
    // of an MS1 without a usable TIC, or with calibrate_ of every level (QC-only sums the MS3's ion current too).
    const bool need_peaks = monitor_ && (calibrate_ || (s.getMSLevel() == 1 && !std::isfinite(RunQC::embeddedTic(s))));
    if (s.getMSLevel() != 2 && !need_peaks)
    {
      s.clear(false);
      s.shrink_to_fit();
    }
    if (keep_copy_.count(i))
    {
      static thread_local PeakPickerHiRes picker;
      MSSpectrum c = s;
      Centroid::apply(c, picker, picking_);
      copies_.emplace(i, std::move(c));
    }
    if (mask_.empty() || (i < mask_.size() && mask_[i]))
    {
      waitForRoom_(i);
      stage_(i, s);
    }
    // A take() waits for a spectrum the reader has passed: wake it. Otherwise no lock per spectrum: a take()
    // finds a spectrum by its slot.
    if (min_want_.load(std::memory_order_seq_cst) < next_) publish_(next_);
    // All threads again once taking, from the next decode batch on
    // (MzPeakFile decodes a batch with the calling thread's OpenMP threads).
    if (decoding_ != threads_ && taking_.load(std::memory_order_relaxed)) setThreads(decoding_ = threads_);
  }

  MSSpectrum MzPeakStream::take(std::size_t i, PeakPickerHiRes& picker)
  {
    // The read-ahead ends with the first take().
    if (!taking_.load(std::memory_order_acquire))
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!taking_.load(std::memory_order_relaxed))
      {
        progress_.first_take = std::chrono::steady_clock::now();
        progress_.first_take_produced = read_.load(std::memory_order_relaxed);
        progress_.first_take_held = held();
        taking_.store(true, std::memory_order_seq_cst);
      }
    }
    Block* b = claim_(i);
    if (!b)
    {
      std::unique_lock<std::mutex> lock(mutex_);
      while (!(b = claim_(i)))
      {
        if (produced_ > i || done_ || aborted_)
        {
          if (error_) rethrowAsOpenMS(error_, path_);
          if (aborted_) throw Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "mzPeak read stopped");
          throw Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                        "mzPeak spectrum " + std::to_string(i) + " not read, or taken twice");
        }
        std::condition_variable* cv = nullptr;
        if (free_cvs_.empty()) cv = &cvs_.emplace_back();
        else
        {
          cv = free_cvs_.back();
          free_cvs_.pop_back();
        }
        waiters_.push_back({i, cv});
        std::push_heap(waiters_.begin(), waiters_.end(), std::greater<>());
        // seq_cst with stage_(): the reader then sees this wait, or the predicate sees the spectrum
        min_want_.store(waiters_.front().want, std::memory_order_seq_cst);
        cv->wait(lock, [this, i] { return ready_(i) || produced_ > i || done_ || aborted_; });
        // Out of waiters_ once the reader passed i (publish_()) or ended (wakeTakers_()); woken by the spectrum
        // before that, the entry goes at the reader's next publish_(), which a stale wake-up of cv costs nothing.
        free_cvs_.push_back(cv);
      }
    }
    MSSpectrum* slot = b->at(i % BLOCK);
    MSSpectrum s(std::move(*slot));
    slot->~MSSpectrum();
    release_(i / BLOCK, b);
    tookOne_();
    const int r = Centroid::apply(s, picker, picking_);
    if (r > 0) ++picked_;
    else if (r < 0) ++pick_failed_;
    return s;
  }

  MSSpectrum MzPeakStream::copy(std::size_t i) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = copies_.find(i);
    return it == copies_.end() ? MSSpectrum() : it->second;
  }

  void MzPeakStream::abort()
  {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (done_ || aborted_) return;
      aborted_ = true;
      wakeTakers_();
    }
    header_cv_.notify_all();
    space_cv_.notify_all();
  }

  void MzPeakStream::finish()
  {
    if (reader_.joinable()) reader_.join();
    std::lock_guard<std::mutex> lock(mutex_);
    if (error_) rethrowAsOpenMS(error_, path_);
  }

  /****************************************************************************/
  namespace
  {
    /// Hands the spectra at the wanted indices to a sink, in file order.
    class Picking : public Interfaces::IMSDataConsumer
    {
    public:
      Picking(const std::vector<std::size_t>& indices, const std::function<void(MSSpectrum&)>& sink,
              Centroid::Policy picking)
        : indices_(indices), sink_(sink), picking_(picking)
      {
      }
      void setExperimentalSettings(const ExperimentalSettings&) override {}
      void setExpectedSize(Size, Size) override {}
      void consumeSpectrum(SpectrumType& s) override
      {
        notePeaks(peaks_seen_, s);
        const std::size_t i = next_++;
        if (k_ >= indices_.size() || indices_[k_] != i) return;
        ++k_;
        Centroid::apply(s, picker_, picking_);
        sink_(s);
      }
      void consumeChromatogram(ChromatogramType&) override {}
      std::size_t found() const { return k_; }

    private:
      const std::vector<std::size_t>& indices_;
      const std::function<void(MSSpectrum&)>& sink_;
      const Centroid::Policy picking_;
      PeakPickerHiRes picker_;
      std::size_t next_ = 0, k_ = 0;
      bool peaks_seen_ = false;
    };
  }

  void readMzPeakSpectra(const std::string& path, int threads, const std::vector<std::size_t>& indices,
                         const std::function<void(MSSpectrum&)>& sink, Centroid::Policy picking)
  {
    Picking consumer(indices, sink, picking);
#ifdef _OPENMP
    const int before = omp_get_max_threads();
#endif
    setThreads(threads);
    try
    {
      countOpen();
      peakReader().transform(path, &consumer);
    }
    catch (...)
    {
#ifdef _OPENMP
      omp_set_num_threads(before);
#endif
      rethrowAsOpenMS(std::current_exception(), path);
    }
#ifdef _OPENMP
    omp_set_num_threads(before);
#endif
    if (consumer.found() != indices.size())
    {
      throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path,
                                  "mzPeak run ended before spectrum " + std::to_string(indices[consumer.found()]));
    }
  }

  /****************************************************************************/
  namespace
  {
    /// Collects Ms2Meta until the limits are reached, then stops the read.
    class AcquisitionProbe : public Interfaces::IMSDataConsumer
    {
    public:
      struct Stop {};
      explicit AcquisitionProbe(const Acquisition::ProbeLimits& limits) : limits_(limits) {}
      void setExperimentalSettings(const ExperimentalSettings&) override {}
      void setExpectedSize(Size, Size) override {}
      void consumeSpectrum(SpectrumType& s) override
      {
        if (seen_ >= limits_.max_spectra || out.size() >= limits_.max_ms2) throw Stop();
        notePeaks(peaks_seen_, s);
        ++seen_;
        if (auto m = Acquisition::fromSpectrum(s)) out.push_back(*m);
      }
      void consumeChromatogram(ChromatogramType&) override {}
      std::vector<Acquisition::Ms2Meta> out;

    private:
      const Acquisition::ProbeLimits limits_;
      std::size_t seen_ = 0;
      bool peaks_seen_ = false;
    };
  }

  std::vector<Acquisition::Ms2Meta> probeMzPeakMetadata(const std::string& path, const Acquisition::ProbeLimits& limits,
                                                        int threads)
  {
    AcquisitionProbe probe(limits);
    if (limits.max_ms2 == 0 || limits.max_spectra == 0) return {};
#ifdef _OPENMP
    const int before = omp_get_max_threads();
#endif
    setThreads(threads);
    MzPeakFile f;
    PeakFileOptions opt = f.getOptions();
    opt.setMSLevels({2});
    opt.setFillData(false);
    f.setOptions(opt);
    try
    {
      countOpen();
      f.transform(path, &probe);
    }
    catch (const AcquisitionProbe::Stop&)
    {
    }
    catch (...)
    {
#ifdef _OPENMP
      omp_set_num_threads(before);
#endif
      rethrowAsOpenMS(std::current_exception(), path);
    }
#ifdef _OPENMP
    omp_set_num_threads(before);
#endif
    return std::move(probe.out);
  }

  /****************************************************************************/
  namespace
  {
    /// The drawn spectra to a predicate, and the acquisition probe's MS2 under its limits.
    class MetadataScreen : public Interfaces::IMSDataConsumer
    {
    public:
      MetadataScreen(const std::vector<char>& draw, const std::function<bool(const MSSpectrum&)>& keep,
                     const Acquisition::ProbeLimits* limits)
        : draw_(draw), keep_(keep), limits_(limits)
      {
      }
      void setExperimentalSettings(const ExperimentalSettings&) override {}
      void setExpectedSize(Size n, Size) override { expected = n; }
      void consumeSpectrum(SpectrumType& s) override
      {
        notePeaks(peaks_seen_, s);
        const std::size_t i = seen++;
        // AcquisitionProbe reads the MS2 only (MzPeakFile keeps a spectrum
        // whose level is 2, the one getMSLevel() gives) and stops at the
        // first MS2 past its limits: collecting while under them gives the
        // same MS2.
        if (limits_ && s.getMSLevel() == 2 && ms2_seen_ < limits_->max_spectra && out.ms2.size() < limits_->max_ms2)
        {
          ++ms2_seen_;
          if (auto m = Acquisition::fromSpectrum(s)) out.ms2.push_back(*m);
        }
        if (i < draw_.size() && draw_[i] && keep_(s)) out.kept.push_back(i);
      }
      void consumeChromatogram(ChromatogramType&) override {}
      MzPeakScreen out;
      std::size_t expected = 0, seen = 0;

    private:
      const std::vector<char>& draw_;
      const std::function<bool(const MSSpectrum&)>& keep_;
      const Acquisition::ProbeLimits* const limits_;
      std::size_t ms2_seen_ = 0;
      bool peaks_seen_ = false;
    };
  }

  MzPeakScreen screenMzPeakMetadata(const std::string& path, int threads, const std::vector<char>& draw,
                                    const std::function<bool(const MSSpectrum&)>& keep,
                                    const Acquisition::ProbeLimits* limits)
  {
    MetadataScreen screen(draw, keep, limits);
#ifdef _OPENMP
    const int before = omp_get_max_threads();
#endif
    setThreads(threads);
    MzPeakFile f;
    PeakFileOptions opt = f.getOptions();
    opt.setFillData(false);
    f.setOptions(opt);
    try
    {
      countOpen();
      f.transform(path, &screen);
    }
    catch (...)
    {
#ifdef _OPENMP
      omp_set_num_threads(before);
#endif
      rethrowAsOpenMS(std::current_exception(), path);
    }
#ifdef _OPENMP
    omp_set_num_threads(before);
#endif
    // The draw is by index: a run of another length would screen other spectra.
    if (screen.expected != draw.size() || screen.seen != draw.size())
    {
      throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path,
                                  "mzPeak metadata pass: " + std::to_string(screen.seen) + " of "
                                      + std::to_string(screen.expected) + " spectra read, " + std::to_string(draw.size())
                                      + " expected");
    }
    return std::move(screen.out);
  }

  MzPeakPasses mzPeakPasses()
  {
    return {g_opens.load(), g_peak_passes.load(), g_ms1_with_peaks.load()};
  }

  /****************************************************************************/
  namespace
  {
    /// -probe_input: settings, MS levels, the first MS2 heads.
    class RunScan : public Interfaces::IMSDataConsumer
    {
    public:
      explicit RunScan(const Acquisition::ProbeLimits& limits) : limits_(limits) {}
      void setExperimentalSettings(const ExperimentalSettings& exp) override { out.settings = exp; }
      void setExpectedSize(Size, Size) override {}
      void consumeSpectrum(SpectrumType& s) override
      {
        notePeaks(peaks_seen_, s);
        const std::size_t i = out.spectra++;
        if (s.getMSLevel() == 1) ++out.ms1;
        if (s.getMSLevel() != 2) return;
        ++out.ms2;
        if (i < limits_.max_spectra && out.ms2_head.size() < limits_.max_ms2)
        {
          MSSpectrum h = s;
          h.clear(false);
          out.ms2_head.push_back(std::move(h));
        }
      }
      void consumeChromatogram(ChromatogramType&) override {}
      MzPeakRunScan out;

    private:
      const Acquisition::ProbeLimits limits_;
      bool peaks_seen_ = false;
    };

    /// -dump_spectrum: the first spectrum with one native ID, then stop.
    class ById : public Interfaces::IMSDataConsumer
    {
    public:
      struct Stop {};
      ById(const std::string& id, Centroid::Policy picking) : id_(id), picking_(picking) {}
      void setExperimentalSettings(const ExperimentalSettings& exp) override { settings = exp; }
      void setExpectedSize(Size, Size) override {}
      void consumeSpectrum(SpectrumType& s) override
      {
        notePeaks(peaks_seen_, s);
        const std::size_t i = next_++;
        if (s.getNativeID() != id_) return;
        pick_result = Centroid::apply(s, picker_, picking_);
        found = s;
        index = i;
        hit = true;
        throw Stop();
      }
      void consumeChromatogram(ChromatogramType&) override {}
      MSSpectrum found;
      ExperimentalSettings settings;
      std::size_t index = 0;
      int pick_result = 0;
      bool hit = false;

    private:
      const std::string id_;
      const Centroid::Policy picking_;
      PeakPickerHiRes picker_;
      std::size_t next_ = 0;
      bool peaks_seen_ = false;
    };
  }

  MzPeakRunScan scanMzPeakRun(const std::string& path, const Acquisition::ProbeLimits& limits, int threads)
  {
    RunScan scan(limits);
#ifdef _OPENMP
    const int before = omp_get_max_threads();
#endif
    setThreads(threads);
    MzPeakFile f;
    PeakFileOptions opt = f.getOptions();
    opt.setFillData(false);
    f.setOptions(opt);
    try
    {
      countOpen();
      f.transform(path, &scan);
    }
    catch (...)
    {
#ifdef _OPENMP
      omp_set_num_threads(before);
#endif
      rethrowAsOpenMS(std::current_exception(), path);
    }
#ifdef _OPENMP
    omp_set_num_threads(before);
#endif
    return std::move(scan.out);
  }

  bool readMzPeakSpectrumById(const std::string& path, int threads, const std::string& native_id,
                              Centroid::Policy picking, MSSpectrum& out, std::size_t& index,
                              int& pick_result, ExperimentalSettings* settings)
  {
    ById consumer(native_id, picking);
#ifdef _OPENMP
    const int before = omp_get_max_threads();
#endif
    setThreads(threads);
    try
    {
      countOpen();
      MzPeakFile().transform(path, &consumer);
    }
    catch (const ById::Stop&)
    {
    }
    catch (...)
    {
#ifdef _OPENMP
      omp_set_num_threads(before);
#endif
      rethrowAsOpenMS(std::current_exception(), path);
    }
#ifdef _OPENMP
    omp_set_num_threads(before);
#endif
    if (!consumer.hit) return false;
    out = std::move(consumer.found);
    index = consumer.index;
    pick_result = consumer.pick_result;
    if (settings) *settings = std::move(consumer.settings);
    return true;
  }

  /****************************************************************************/
  // MzPeakStream's reads before the loop: passes of their own over its archive.
  MzPeakScreen MzPeakStream::screen(int threads, const std::vector<char>& draw,
                                    const std::function<bool(const MSSpectrum&)>& keep,
                                    const Acquisition::ProbeLimits* limits)
  {
    return screenMzPeakMetadata(path_, threads, draw, keep, limits);
  }

  void MzPeakStream::read(int threads, const std::vector<std::size_t>& indices,
                          const std::function<void(MSSpectrum&)>& sink, Centroid::Policy picking)
  {
    readMzPeakSpectra(path_, threads, indices, sink, picking);
  }

  std::vector<Acquisition::Ms2Meta> MzPeakStream::probe(const Acquisition::ProbeLimits& limits, int threads)
  {
    return probeMzPeakMetadata(path_, limits, threads);
  }

  bool mzPeakRandomAccessSupported()
  {
#ifdef FASTAG_HAVE_MZPEAK_RANDOM_ACCESS
    return true;
#else
    return false;
#endif
  }

#ifdef FASTAG_HAVE_MZPEAK_RANDOM_ACCESS
  /****************************************************************************/
  namespace
  {
    /// MzPeakRandomAccess instances made so far: each one's id_ (never 0, the empty cache's).
    std::atomic<std::uint64_t> g_random_access_ids{0};

    /// @p body(k) for k in [0, @p n) on a team of @p team threads, in dynamic chunks of @p chunk; the exception of
    /// each k is kept in @p failed (an exception must not leave the region).
    template <typename Body>
    void forEachIndex(std::size_t n, int team, int chunk, std::vector<std::exception_ptr>& failed, Body&& body)
    {
      failed.assign(n, nullptr);
      static_cast<void>(team);   // used by the pragma only
      static_cast<void>(chunk);  // used by the pragma only
#pragma omp parallel for num_threads(team) schedule(dynamic, chunk)
      for (std::ptrdiff_t k = 0; k < static_cast<std::ptrdiff_t>(n); ++k)
      {
        try
        {
          body(static_cast<std::size_t>(k));
        }
        catch (...)
        {
          failed[static_cast<std::size_t>(k)] = std::current_exception();
        }
      }
    }
  }

  namespace
  {
    /// Reads the metadata of the first @p n spectra of @p reader in file order, on this thread: the process meets
    /// their parameter names in that order. A read that fails ends it; the call that needs that spectrum reports it.
    void metadataInFileOrder(OnDiscMzPeakExperiment& reader, std::size_t n)
    {
      for (std::size_t i = 0; i < n; ++i)
      {
        try
        {
          static_cast<void>(reader.getSpectrumMetadata(i));
        }
        catch (...)
        {
          return;
        }
      }
    }
  }

  std::shared_ptr<void> meetMzPeakNamesInFileOrder(const std::string& path)
  {
    // As MzPeakRandomAccess opens an archive: the chromatograms first (every read meets their names before the
    // spectra's), then the spectra.
    auto held = std::make_shared<OnDiscMzPeakExperiment>();
    try
    {
      countOpen();
      held->openFile(path, PeakFileOptions());
      static_cast<void>(held->getNrChromatograms());
    }
    catch (...)
    {
      return nullptr;
    }
    metadataInFileOrder(*held, held->getNrSpectra());
    return held;
  }

  MzPeakRandomAccess::MzPeakRandomAccess(const std::string& path, int threads, bool all_names)
    : path_(path), threads_(std::max(1, threads)), id_(++g_random_access_ids),
      base_(std::make_unique<OnDiscMzPeakExperiment>())
  {
    // MzPeakStream's options (peakReader()): the MS1 come without peaks.
    PeakFileOptions opt;
#ifdef FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS
    opt.setSkipPeaksMSLevels({1});
#endif
    try
    {
      countOpen();
      base_->openFile(path, opt);
      // The chromatograms, read now as the stream reads them (MzPeakFile::transform(), before any spectrum): FASTag
      // uses none, but one it cannot read fails the run here, before any output is opened (exit 3, as streamed), and
      // their parameter names are met before the spectra's, as streamed. OnDiscMzPeakExperiment keeps them in what
      // its copies share (one read, held once), so the per-thread readers, copies of base_, stay as light as before.
      static_cast<void>(base_->getNrChromatograms());
    }
    catch (...)
    {
      rethrowAsOpenMS(std::current_exception(), path);
    }
    settings_ = base_->getExperimentalSettings();
    if (!settings_) settings_ = std::make_shared<const ExperimentalSettings>();
    // OpenMS writes a spectrum's parameters (-out_spectra .mzML) in the order in which the process first met their
    // names (CHANGELOG 1.23.0). The stream meets them in file order from the first spectrum on, where its decoding
    // threads and the metadata pass start; the first reads here would be probe()'s, which read MS2 only, on several
    // threads, and so met an MS2's own parameters first (1.22.0's order). An archive whose MS2 carry a parameter the
    // MS1 lack ahead of one they share (mzpeak-convert, Thermo trailer extras) then wrote its spectra's parameters in
    // another order by index than streamed. So the metadata of the first spectra is read here first, on this thread,
    // in file order: 64, the first decode chunk of a stream with up to 8 decoding threads. A read that fails is left
    // to the call that needs the spectrum, which reports it as before. A name first met after them is met by whichever
    // parallel read meets it first, so with @p all_names (-out_spectra .mzML) every spectrum's metadata is read here.
    metadataInFileOrder(reader_(), all_names ? size() : std::min<std::size_t>(size(), 64));
  }

  MzPeakRandomAccess::~MzPeakRandomAccess() = default;

  std::size_t MzPeakRandomAccess::size()
  {
    return base_->getNrSpectra();
  }

  void MzPeakRandomAccess::start(std::vector<char> /*mask*/, std::set<std::size_t> keep_copy, Centroid::Policy picking)
  {
    // (the mask needs nothing here: take() reads what it is asked for)
    keep_copy_.assign(size(), 0);
    for (const std::size_t i : keep_copy)
      if (i < keep_copy_.size()) keep_copy_[i] = 1;
    picking_ = picking;
  }

  MzPeakRandomAccess::PerThread& MzPeakRandomAccess::local_()
  {
    // The last instance this thread read from, without a lock; else this instance's entry for the thread (made on
    // its first read; a thread id reused by a new thread takes over its dead predecessor's, which no one uses).
    struct Cache
    {
      std::uint64_t id = 0;
      PerThread* local = nullptr;
    };
    thread_local Cache cache;
    if (cache.id == id_) return *cache.local;
    std::lock_guard<std::mutex> lock(locals_mutex_);
    std::unique_ptr<PerThread>& p = locals_[std::this_thread::get_id()];
    if (!p)
    {
      auto made = std::make_unique<PerThread>();
      made->reader = std::make_unique<OnDiscMzPeakExperiment>(*base_);
      p = std::move(made);
    }
    cache = {id_, p.get()};
    return *p;
  }

  PeakPickerHiRes& MzPeakRandomAccess::picker_()
  {
    PerThread& p = local_();
    if (!p.picker) p.picker = std::make_unique<PeakPickerHiRes>();
    return *p.picker;
  }

  void MzPeakRandomAccess::notePeaks_(const MSSpectrum& s)
  {
    if (s.empty()) return;
    if (s.getMSLevel() == 1) ++g_ms1_with_peaks;
    if (!peaks_seen_.load(std::memory_order_relaxed) && !peaks_seen_.exchange(true)) ++g_peak_passes;
  }

  MSSpectrum MzPeakRandomAccess::take(std::size_t i, PeakPickerHiRes& picker)
  {
    // What MzPeakStream hands out: the spectrum as the stream's MzPeakFile pass decodes it (consumeSpectrum()), MS1
    // and MSn above 2 without peaks, then centroided as take() centroids.
    MSSpectrum s = reader_().getSpectrum(i);
    notePeaks_(s);
    if (s.getMSLevel() != 2)
    {
      s.clear(false);
      s.shrink_to_fit();
    }
    const int r = Centroid::apply(s, picker, picking_);
    if (r > 0) ++picked_;
    else if (r < 0) ++pick_failed_;
    // The tolerance probe's copy (MzPeakStream copies the spectrum it holds and centroids the copy the same way)
    if (i < keep_copy_.size() && keep_copy_[i])
    {
      std::lock_guard<std::mutex> lock(copy_mutex_);
      copies_.emplace(i, s);
    }
    return s;
  }

  MSSpectrum MzPeakRandomAccess::copy(std::size_t i) const
  {
    std::lock_guard<std::mutex> lock(copy_mutex_);
    if (i >= keep_copy_.size() || !keep_copy_[i]) return MSSpectrum();
    const auto it = copies_.find(i);
    if (it != copies_.end()) return it->second;
    // Not taken (outside the mask): read now, as take() would have. A read that fails throws, as take() does: the
    // stream reads every spectrum, so a spectrum it cannot read fails its run before anything asks for a copy.
    try
    {
      if (!copy_reader_) copy_reader_ = std::make_unique<OnDiscMzPeakExperiment>(*base_);
      if (!copy_picker_) copy_picker_ = std::make_unique<PeakPickerHiRes>();
      MSSpectrum s = copy_reader_->getSpectrum(i);
      if (s.getMSLevel() != 2)
      {
        s.clear(false);
        s.shrink_to_fit();
      }
      Centroid::apply(s, *copy_picker_, picking_);
      return copies_.emplace(i, std::move(s)).first->second;
    }
    catch (...)
    {
      rethrowAsOpenMS(std::current_exception(), path_);
    }
  }

  std::vector<Acquisition::Ms2Meta> MzPeakRandomAccess::probe(const Acquisition::ProbeLimits& limits, int /*threads*/)
  {
    // probeMzPeakMetadata()'s result: it reads the MS2 only, in file order, and stops before the MS2 that would be
    // past max_spectra of them or once it collected max_ms2. Read here in rounds of at least the MS2 still wanted
    // (each gives at most one), in parallel, and taken in order: a round never reads past where that pass stops but
    // for the minimum round at its end. A read that fails is rethrown where the pass would have met it.
    std::vector<Acquisition::Ms2Meta> out;
    if (limits.max_ms2 == 0 || limits.max_spectra == 0) return out;
    const std::size_t n = size();
    const std::size_t min_round = static_cast<std::size_t>(threads_) * 16;
    std::size_t i = 0, ms2_seen = 0;
    std::vector<std::size_t> idx;
    std::vector<std::optional<Acquisition::Ms2Meta>> got;
    std::vector<std::exception_ptr> failed;
    while (i < n && ms2_seen < limits.max_spectra && out.size() < limits.max_ms2)
    {
      const std::size_t want =
          std::min(limits.max_spectra - ms2_seen, std::max(limits.max_ms2 - out.size(), min_round));
      idx.clear();
      // (the MS level as MzPeakFile selects by it: a spectrum without one is MS1)
      for (; i < n && idx.size() < want; ++i)
        if (base_->getSpectrumMSLevel(i) == 2) idx.push_back(i);
      ms2_seen += idx.size();
      got.assign(idx.size(), std::nullopt);
      forEachIndex(idx.size(), threads_, 8, failed,
                   [&](std::size_t k) { got[k] = Acquisition::fromSpectrum(reader_().getSpectrumMetadata(idx[k])); });
      for (std::size_t k = 0; k < idx.size() && out.size() < limits.max_ms2; ++k)
      {
        if (failed[k]) rethrowAsOpenMS(failed[k], path_);
        if (got[k]) out.push_back(*got[k]);
      }
    }
    return out;
  }

  MzPeakScreen MzPeakRandomAccess::screen(int threads, const std::vector<char>& draw,
                                          const std::function<bool(const MSSpectrum&)>& keep,
                                          const Acquisition::ProbeLimits* limits)
  {
    MzPeakScreen out;
    const std::size_t n = size();
    // The draw is by index: a run of another length would screen other spectra.
    if (draw.size() != n)
    {
      throw Exception::ParseError(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path_,
                                  "mzPeak metadata pass: " + std::to_string(n) + " of " + std::to_string(n)
                                      + " spectra read, " + std::to_string(draw.size()) + " expected");
    }
    if (limits) out.ms2 = probe(*limits, threads);
    std::vector<std::size_t> idx;
    for (std::size_t i = 0; i < n; ++i)
      if (draw[i]) idx.push_back(i);
    std::vector<char> kept(idx.size(), 0);
    std::vector<std::exception_ptr> failed;
    forEachIndex(idx.size(), threads_, 8, failed,
                 [&](std::size_t k) { kept[k] = keep(reader_().getSpectrumMetadata(idx[k])) ? 1 : 0; });
    for (std::size_t k = 0; k < idx.size(); ++k)
    {
      if (failed[k]) rethrowAsOpenMS(failed[k], path_);
      if (kept[k]) out.kept.push_back(idx[k]);
    }
    return out;
  }

  void MzPeakRandomAccess::read(int /*threads*/, const std::vector<std::size_t>& indices,
                                const std::function<void(MSSpectrum&)>& sink, Centroid::Policy picking)
  {
    // readMzPeakSpectra(): each spectrum as its pass decodes it, centroided, to the sink in order. In rounds, so at
    // most a round of spectra is held at once.
    const std::size_t round = static_cast<std::size_t>(threads_) * 64;
    std::vector<MSSpectrum> got;
    std::vector<std::exception_ptr> failed;
    for (std::size_t a = 0; a < indices.size(); a += round)
    {
      const std::size_t m = std::min(round, indices.size() - a);
      got.assign(m, MSSpectrum());
      forEachIndex(m, threads_, 1, failed, [&](std::size_t k) {
        MSSpectrum s = reader_().getSpectrum(indices[a + k]);
        notePeaks_(s);
        Centroid::apply(s, picker_(), picking);
        got[k] = std::move(s);
      });
      for (std::size_t k = 0; k < m; ++k)
      {
        if (failed[k]) rethrowAsOpenMS(failed[k], path_);
        sink(got[k]);
        got[k] = MSSpectrum();
      }
    }
  }
#else
  std::shared_ptr<void> meetMzPeakNamesInFileOrder(const std::string& /*path*/)
  {
    return nullptr;  // (no OnDiscMzPeakExperiment: the names are met as the reads meet them)
  }
#endif
}
