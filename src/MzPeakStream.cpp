// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "MzPeakStream.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/FORMAT/OPTIONS/PeakFileOptions.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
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
    MzPeakFile peakReader()
    {
      MzPeakFile f;
#ifdef FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS
      f.getOptions().setSkipPeaksMSLevels({1});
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

  MzPeakStream::MzPeakStream(const std::string& path, int threads, std::size_t window, std::size_t read_ahead)
    : path_(path), window_(std::max<std::size_t>(1, window)), read_ahead_(read_ahead),
      resume_(window_ - std::clamp<std::size_t>(window_ / 8, 1, 256))
  {
    threads_ = std::max(1, threads);
    reader_ = std::thread([this] { run_(); });
  }

  MzPeakStream::~MzPeakStream()
  {
    abort();
    if (reader_.joinable()) reader_.join();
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
      peakReader().transform(path_, this);
    }
    catch (const Aborted&)
    {
    }
    catch (...)
    {
      error = std::current_exception();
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
  }

  void MzPeakStream::setExperimentalSettings(const ExperimentalSettings& exp)
  {
    settings_ = exp;
  }

  void MzPeakStream::setExpectedSize(Size expectedSpectra, Size /*expectedChromatograms*/)
  {
    std::unique_lock<std::mutex> lock(mutex_);
    expected_ = expectedSpectra;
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
    std::lock_guard<std::mutex> lock(mutex_);
    return held_;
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
      slots_.reserve(window_);
      started_ = true;
    }
    header_cv_.notify_all();
  }

  void MzPeakStream::consumeSpectrum(SpectrumType& s)
  {
    // First: a spectrum outside the mask takes no lock below, so without this
    // an abort() would wait until the reader reached the next spectrum in
    // the mask, or the end of the run.
    if (aborted_) throw Aborted();
    notePeaks(peaks_seen_, s);
    const std::size_t i = next_++;
    // MS1 peaks are never read (OpenMS skips them where it can, peakReader()); holding them would only cost memory.
    if (s.getMSLevel() != 2)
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
    if (!mask_.empty() && (i >= mask_.size() || !mask_[i])) return;
    bool taking = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      // Until the first take() (FASTag: until its tagging loop starts, after
      // the acquisition check's own pass over the archive), the window alone
      // would stop the reader for seconds with nobody taking.
      if (held_ >= window_ && (taking_ || held_bytes_ >= read_ahead_) && !aborted_)
      {
        if (!taking_ && !progress_.budget)
        {
          progress_.budget = std::chrono::steady_clock::now();
          progress_.budget_held = held_;
        }
        reader_waiting_ = true;
        space_cv_.wait(lock, [this] { return held_ <= resume_ || aborted_; });
        reader_waiting_ = false;
      }
      if (aborted_) throw Aborted();
      taking = taking_;
      if (!taking_) held_bytes_ += heldBytes(s);
      slots_.emplace(i, std::move(s));
      ++held_;
      produced_ = i + 1;
      while (!waiters_.empty() && waiters_.front().want < produced_)
      {
        wake_.push_back(waiters_.front().cv);
        std::pop_heap(waiters_.begin(), waiters_.end(), std::greater<>());
        waiters_.pop_back();
      }
    }
    // Outside the lock, so the woken take() does not block on it at once. A
    // condition variable reused meanwhile by another take() (this one's
    // returned first, on a spurious wake-up) costs that one a spurious wake-up.
    for (std::condition_variable* cv : wake_) cv->notify_one();
    wake_.clear();
    // All threads again once taking, from the next decode batch on
    // (MzPeakFile decodes a batch with the calling thread's OpenMP threads).
    if (taking && decoding_ != threads_) setThreads(decoding_ = threads_);
  }

  MSSpectrum MzPeakStream::take(std::size_t i, PeakPickerHiRes& picker)
  {
    // The slot leaves the map under the lock and is freed after it.
    decltype(slots_)::node_type slot;
    bool wake_reader = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      // The read-ahead ends: held_ only falls from here, and the reader
      // resumes once it is below the window again.
      if (!taking_)
      {
        progress_.first_take = std::chrono::steady_clock::now();
        progress_.first_take_produced = produced_;
        progress_.first_take_held = held_;
      }
      taking_ = true;
      if (produced_ <= i && !done_ && !aborted_)
      {
        std::condition_variable* cv = nullptr;
        if (free_cvs_.empty()) cv = &cvs_.emplace_back();
        else
        {
          cv = free_cvs_.back();
          free_cvs_.pop_back();
        }
        waiters_.push_back({i, cv});
        std::push_heap(waiters_.begin(), waiters_.end(), std::greater<>());
        cv->wait(lock, [this, i] { return produced_ > i || done_ || aborted_; });
        // Out of waiters_ now: the reader removed it on producing i, wakeTakers_() on done_ or aborted_.
        free_cvs_.push_back(cv);
      }
      const auto it = slots_.find(i);
      if (it == slots_.end())
      {
        if (error_) rethrowAsOpenMS(error_, path_);
        if (aborted_) throw Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "mzPeak read stopped");
        throw Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                      "mzPeak spectrum " + std::to_string(i) + " not read, or taken twice");
      }
      slot = slots_.extract(it);
      --held_;
      if (reader_waiting_ && held_ <= resume_)
      {
        reader_waiting_ = false;
        wake_reader = true;
      }
    }
    if (wake_reader) space_cv_.notify_one();
    MSSpectrum s = std::move(slot.mapped());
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
}
