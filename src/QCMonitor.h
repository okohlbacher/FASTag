// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "RunQC.h"
#include <limits>
#include <map>
#include <ostream>
#include <vector>

namespace FASTag::RunQC
{
  /// One writer per input index during tagging. Reduce in acquisition order after merge.
  class Monitor
  {
  public:
    Monitor(size_t n, double ms1, double ms2) : scans_(n), refs_{ms1, ms2} {}
    bool addReference(const std::string& path);
    void observe(size_t i, const OpenMS::MSSpectrum& s, bool tagged = false);
    void observeMzPeakMs1(size_t i, const OpenMS::MSSpectrum& s);
    void append(const std::vector<ScanFacts>& facts, const std::vector<Collector::PeakStats>& peaks,
                std::vector<Digest::Row>& rows, std::ostream* events = nullptr,
                double min_seconds = 2., double trim_percent = 5.) const;
  private:
    struct Scan
    {
      double ppm = std::numeric_limits<double>::quiet_NaN();
      double tic = std::numeric_limits<double>::quiet_NaN();
      bool summed = false;
      bool peaks_available = false;
      bool tagged = false;
    };
    std::map<std::string, std::vector<double>> reference_starts_;
    std::vector<Scan> scans_;
    double refs_[2];
  };
}
