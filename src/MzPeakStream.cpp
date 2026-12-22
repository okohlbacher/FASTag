// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "MzPeakStream.h"
#include "ScanTic.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/FORMAT/OPTIONS/PeakFileOptions.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>

#include <algorithm>
#include <utility>

#ifdef _OPENMP
#include <omp.h>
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

  MzPeakStream::MzPeakStream(const std::string& path, int threads, std::size_t window)
    : path_(path), window_(std::max<std::size_t>(1, window))
  {
    reader_ = std::thread([this, threads] { run_(threads); });
  }

  MzPeakStream::~MzPeakStream()
  {
    abort();
    if (reader_.joinable()) reader_.join();
  }

  void MzPeakStream::run_(int threads)
  {
    setThreads(threads);
    std::exception_ptr error;
    try
    {
      MzPeakFile().transform(path_, this);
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
    }
    header_cv_.notify_all();
    for (auto& cv : data_cv_) cv.notify_all();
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
    if (error_) rethrowAsOpenMS(error_, path_);
    return expected_;
  }

  void MzPeakStream::start(std::vector<char> mask, std::set<std::size_t> keep_copy, Centroid::Policy picking, bool monitor, bool calibrate)
  {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      mask_ = std::move(mask);
      keep_copy_ = std::move(keep_copy);
      picking_ = picking;
      monitor_ = monitor;
      calibrate_ = calibrate;
      slots_.reserve(window_);
      started_ = true;
    }
    header_cv_.notify_all();
  }

  void MzPeakStream::consumeSpectrum(SpectrumType& s)
  {
    const std::size_t i = next_++;
    const bool need_ms1 = monitor_ && s.getMSLevel() == 1 &&
                          (calibrate_ || !std::isfinite(RunQC::embeddedTic(s)));
    if (s.getMSLevel() != 2 && !need_ms1)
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
    bool wake = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      space_cv_.wait(lock, [this] { return held_ < window_ || aborted_; });
      if (aborted_) throw Aborted();
      slots_.emplace(i, std::move(s));
      ++held_;
      produced_ = i + 1;
      wake = waiting_[i % STRIPES] > 0;
    }
    if (wake) data_cv_[i % STRIPES].notify_all();
  }

  MSSpectrum MzPeakStream::take(std::size_t i, PeakPickerHiRes& picker)
  {
    MSSpectrum s;
    bool space = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      if (produced_ <= i && !done_ && !aborted_)
      {
        const std::size_t stripe = i % STRIPES;
        ++waiting_[stripe];
        data_cv_[stripe].wait(lock, [this, i] { return produced_ > i || done_ || aborted_; });
        --waiting_[stripe];
      }
      const auto it = slots_.find(i);
      if (it == slots_.end())
      {
        if (error_) rethrowAsOpenMS(error_, path_);
        if (aborted_) throw Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "mzPeak read stopped");
        throw Exception::Precondition(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                      "mzPeak spectrum " + std::to_string(i) + " not read, or taken twice");
      }
      s = std::move(it->second);
      slots_.erase(it);
      space = held_-- == window_;
    }
    if (space) space_cv_.notify_one();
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
    }
    header_cv_.notify_all();
    for (auto& cv : data_cv_) cv.notify_all();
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
      MzPeakFile().transform(path, &consumer);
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
        ++seen_;
        if (auto m = Acquisition::fromSpectrum(s)) out.push_back(*m);
      }
      void consumeChromatogram(ChromatogramType&) override {}
      std::vector<Acquisition::Ms2Meta> out;

    private:
      const Acquisition::ProbeLimits limits_;
      std::size_t seen_ = 0;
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
    /// -probe_input: settings, MS levels, the first MS2 heads.
    class RunScan : public Interfaces::IMSDataConsumer
    {
    public:
      explicit RunScan(const Acquisition::ProbeLimits& limits) : limits_(limits) {}
      void setExperimentalSettings(const ExperimentalSettings& exp) override { out.settings = exp; }
      void setExpectedSize(Size, Size) override {}
      void consumeSpectrum(SpectrumType& s) override
      {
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
