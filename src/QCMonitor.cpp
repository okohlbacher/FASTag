// SPDX-License-Identifier: BSD-3-Clause
#include "QCMonitor.h"
#include "TicDips.h"
#include "ScanTic.h"
#include <algorithm>
#include <array>
#include <numeric>
#include <filesystem>
#include <sstream>
#include <fstream>

namespace FASTag::RunQC
{
  namespace
  {
    constexpr double missing = std::numeric_limits<double>::quiet_NaN();

    double middle(std::vector<double> v)
    {
      if (v.empty()) return missing;
      auto m = v.begin() + v.size()/2;
      std::nth_element(v.begin(), m, v.end());
      return v.size()%2 ? *m : std::midpoint(*m, *std::max_element(v.begin(), m));
    }

    struct Window
    {
      size_t count = 0, tagged = 0;
      double tic = 0;
      std::vector<double> errors[2];
    };
  }

  bool Monitor::addReference(const std::string& path)
  {
    std::error_code ec;
    const auto key = std::filesystem::canonical(path, ec).string();
    if (ec || reference_starts_.count(key)) return false;
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line) || !line.starts_with("start_s\tend_s\tduration_s\tstatus\tbaseline_tic\t")) return false;
    std::vector<double> starts;
    double previous_end = 0;
    while (std::getline(in, line))
    {
      std::istringstream row(line);
      row.imbue(std::locale::classic());
      double start, end, duration;
      std::string status;
      if (!(row >> start >> end >> duration >> status) || !std::isfinite(start) || !std::isfinite(end) ||
          !std::isfinite(duration) || start < previous_end || end <= start ||
          std::abs(end-start-duration) > 1e-5 || (status != "recovered" && status != "censored")) return false;
      if (duration >= 120) starts.push_back(start);
      previous_end = end;
    }
    if (in.bad()) return false;
    reference_starts_.emplace(key, std::move(starts));
    return true;
  }

  void Monitor::observe(size_t i, const OpenMS::MSSpectrum& s, bool tagged)
  {
    const auto level = s.getMSLevel();
    if (level != 1 && level != 2) return;
    auto& scan = scans_.at(i);
    scan.tagged = tagged;
    scan.peaks_available = !s.empty();
    if (level == 1) scan.tic = embeddedTic(s);
    const double ref = refs_[level-1];
    if (!ref) return;
    // Peak lists need not be sorted. Avoid a closest-to-zero bias among candidates.
    double strongest = 0;
    for (const auto& p : s)
    {
      if (std::abs(p.getMZ() - ref) <= ref * 25e-6 &&
          p.getIntensity() > strongest && std::isfinite(p.getIntensity()))
      {
        strongest = p.getIntensity();
        scan.ppm = (p.getMZ() - ref) / ref * 1e6;
      }
    }
  }

  // mzPeak streams do not populate the legacy collector's MS1 peak stats.
  void Monitor::observeMzPeakMs1(size_t i, const OpenMS::MSSpectrum& s)
  {
    observe(i, s);
    auto& scan = scans_.at(i);
    if (std::isfinite(scan.tic)) return;  // (an empty scan without a stated TIC sums to 0, as from mzML)
    double sum = 0;
    for (const auto& peak : s)
    {
      if (!std::isfinite(peak.getIntensity())) return;
      sum += peak.getIntensity();
    }
    if (std::isfinite(sum) && sum >= 0)
    {
      scan.tic = sum;
      scan.summed = true;
    }
  }

  void Monitor::append(const std::vector<ScanFacts>& facts, const std::vector<Collector::PeakStats>& peaks,
                       std::vector<Digest::Row>& rows, std::ostream* events, double min_seconds, double trim_percent) const
  {
    auto add = [&](const std::string& key, double value, size_t n, const std::string& description) {
      rows.push_back({"monitor", key, std::isfinite(value) ? Digest::num(value) : "n/a",
                      std::to_string(n), description});
    };
    std::map<long long, Window> windows;
    std::vector<double> errors[2], gaps, intensities;
    size_t levels[2]{}, timed[2]{}, eligible[2]{};
    std::vector<std::pair<double,double>> ms1;
    size_t embedded = 0, recomputed = 0;
    std::vector<std::pair<double,bool>> tags;
    bool ordered = true;
    for (size_t i = 0; i < facts.size(); ++i)
    {
      const auto& f = facts[i];
      if (!f.valid || (f.ms_level != 1 && f.ms_level != 2)) continue;
      const auto level = f.ms_level - 1;
      ++levels[level];
      const auto& p = peaks[i];
      if (level == 1 && p.read) intensities.push_back(p.tic);
      const auto& scan = scans_[i];
      const bool high_res = f.analyzer == Analyzer::FTMS || f.analyzer == Analyzer::TOF;
      if (high_res && (p.read || scan.peaks_available)) ++eligible[level];
      if (high_res && std::isfinite(scan.ppm)) errors[level].push_back(scan.ppm);
      if (!std::isfinite(f.rt) || f.rt < 0 || f.rt >= 1e12) continue;
      ++timed[level];
      auto& w = windows[static_cast<long long>(f.rt / 60)];
      if (high_res && std::isfinite(scan.ppm)) w.errors[level].push_back(scan.ppm);
      if (level == 0)
      {
        if (!ms1.empty())
        {
          const double dt = f.rt - ms1.back().first;
          if (dt < 0) ordered = false;
          if (dt > 0) gaps.push_back(dt);
        }
        double tic = scan.tic;
        if (scan.summed) ++recomputed;
        else if (std::isfinite(tic)) ++embedded;
        else if (p.read && std::isfinite(p.tic) && p.tic >= 0)
        {
          tic = p.tic;
          ++recomputed;
        }
        ms1.emplace_back(f.rt, tic);
      }
      else
      {
        tags.emplace_back(f.rt, scan.tagged);
        ++w.count;
        w.tagged += scan.tagged;
        w.tic += p.read ? p.tic : missing;
      }
    }
    add("ms2_tic_median", middle(intensities), intensities.size(), "Median summed intensity per MS2");
    const double cycle = middle(gaps);
    const bool usable = ordered && gaps.size() >= 5 && levels[0] == timed[0];
    // Short, multimodal duty cycles often exceed 3x their median without a pause.
    const double limit = std::max(5.0, 3 * cycle);
    std::sort(gaps.begin(), gaps.end());
    add("ms1_gap_p95_s", usable ? gaps[(95*gaps.size()-1)/100] : missing, gaps.size(), "95th percentile positive MS1 interval (s)");
    add("ms1_gap_max_s", usable ? gaps.back() : missing, gaps.size(), "Longest positive MS1 interval (s)");
    add("ms1_long_cycle_count", usable ? gaps.end()-std::upper_bound(gaps.begin(), gaps.end(), 3*cycle) : missing,
        gaps.size(), "MS1 intervals above three times the median positive interval");
    add("ms1_gap_count", usable ? gaps.end()-std::upper_bound(gaps.begin(), gaps.end(), limit) : missing,
        gaps.size(), "Long MS1 cycles also exceeding five seconds");

    // A gap or unreadable scan breaks continuity. Freeze the pre-event baseline
    // during a dip so a long dropout cannot become its own reference.
    std::array<double,9> history{};
    size_t have = 0, evaluable = 0, dips[3]{}, interrupted = 0;
    double start = missing, previous = missing, base = missing, worst = 0, worst_rt = missing;
    std::vector<double> recovery;
    bool below[3]{};
    if (usable) for (const auto& [rt,tic] : ms1)
    {
      if (!std::isfinite(tic) || tic < 0 || rt - previous > limit)
      {
        if (below[1]) ++interrupted;
        std::fill_n(below, 3, false);
        have = 0;
      }
      previous = rt;
      if (!std::isfinite(tic) || tic < 0) continue;
      if (have >= history.size())
      {
        if (!below[0])
        {
          auto h = history;
          std::nth_element(h.begin(), h.begin()+4, h.end());
          base = h[4];
        }
        if (base > 0)
        {
          ++evaluable;
          const double loss = 1 - tic/base;
          if (loss > worst) { worst = loss; worst_rt = rt; }
          constexpr double thresholds[]{0.5, 0.8, 0.9};
          for (int j = 0; j < 3; ++j)
          {
            const bool low = loss >= thresholds[j];
            if (low && !below[j]) { ++dips[j]; if (j == 1) start = rt; }
            if (!low && below[j] && j == 1) recovery.push_back(rt-start);
            below[j] = low;
          }
          if (below[0]) continue;
        }
      }
      history[have++ % history.size()] = tic;
    }
    if (below[1]) ++interrupted;
    for (int j = 0; j < 3; ++j)
      add(std::array{"tic_dips_50","tic_dips_80","tic_dips_90"}[j], evaluable ? dips[j] : missing, evaluable,
          "MS1 TIC dip starts relative to preceding nine baseline scans");
    add("tic_loss_max", evaluable ? worst : missing, evaluable, "Largest fractional loss from baseline");
    add("tic_loss_rt_s", worst_rt, evaluable, "Retention time of deepest MS1 TIC loss (s)");
    add("tic_dips_80_censored", evaluable ? interrupted : missing, evaluable, "80% dips interrupted by a gap or end");
    add("tic_dips_80_total_s", evaluable ? std::accumulate(recovery.begin(), recovery.end(), 0.) : missing,
        recovery.size(), "Total completed 80% dip time (s)");
    add("tic_dips_80_longest_s", recovery.empty() ? missing : *std::max_element(recovery.begin(), recovery.end()),
        recovery.size(), "Longest completed 80% dip (s)");
    add("tic_dips_80_median_s", middle(recovery), recovery.size(), "Median time to exit the 80% dip state (s)");

    add("ms1_tic_embedded", embedded, ms1.size(), "Timed MS1 scans using recorded total ion current");
    add("ms1_tic_recomputed", recomputed, ms1.size(), "Timed MS1 scans using summed intensities");

    size_t suppressed = 0;
    double isolated_s = 0, sustained_s = 0;
    const auto report = usable ? detectDips(ms1, limit, min_seconds, trim_percent) : DipReport{};
    if (events)
      *events << "start_s\tend_s\tduration_s\tstatus\tbaseline_tic\tnadir_tic\tnadir_s\tloss_fraction\tlow_scans"
                 "\tpre_start_s\tpre_ms2\tpre_tagged\tpre_yield\tms2\ttagged\tyield\tyield_loss\tcoincident_loss\tevent_class\treference_support\treference_runs\tsuppressed\n";
    if (!std::is_sorted(tags.begin(), tags.end(), [](auto a, auto b) { return a.first < b.first; }))
      std::stable_sort(tags.begin(), tags.end(), [](auto a, auto b) { return a.first < b.first; });
    auto at = [&](double rt) {
      return std::lower_bound(tags.begin(), tags.end(), rt, [](auto a, double t) { return a.first < t; });
    };
    auto count = [](auto a, auto b) {
      return std::count_if(a, b, [](auto scan) { return scan.second; });
    };
    size_t censored = 0, comparable = 0, coincident = 0;
    double duration = 0;
    auto fmt = [](double d) { return std::isfinite(d) ? Digest::num(d) : std::string("n/a"); };
    for (const auto& e : report.events)
    {
      const auto a = at(e.reference_start), b = at(e.start), c = at(e.end);
      const auto pre = count(a,b), during = count(b,c);
      const double y0 = b == a ? missing : double(pre)/(b-a);
      const double y1 = c == b ? missing : double(during)/(c-b);
      const bool compare = b-a >= 10 && c-b >= 10 && y0 > 0;
      const double loss = compare ? 1 - y1/y0 : missing;
      comparable += compare;
      coincident += compare && loss >= 0.5;
      censored += e.censored;
      duration += e.end - e.start;
      const double seconds = e.end-e.start;
      const bool sustained = seconds >= 120;
      size_t support = 0;
      if (sustained)
      {
        for (const auto& entry : reference_starts_)
        {
          const auto& starts = entry.second;
          auto i = std::lower_bound(starts.begin(), starts.end(), e.start-30);
          if (i != starts.end() && *i <= e.start+30) ++support;
        }
      }
      const bool suppress = support >= 2 && 3*support >= 2*reference_starts_.size();
      const char* type = suppress ? "shared_transition" : sustained ? "sustained" : "isolated";
      if (suppress) ++suppressed;
      else
      {
        if (sustained) sustained_s += seconds;
        else isolated_s += seconds * (1-e.nadir/e.baseline);
      }

      if (events)
        *events << fmt(e.start) << '\t' << fmt(e.end) << '\t' << fmt(e.end-e.start) << '\t'
                << (e.censored ? "censored" : "recovered") << '\t' << fmt(e.baseline) << '\t'
                << fmt(e.nadir) << '\t' << fmt(e.nadir_rt) << '\t' << fmt(1-e.nadir/e.baseline) << '\t'
                << e.low_scans << '\t' << fmt(e.reference_start) << '\t' << b-a << '\t' << pre << '\t'
                << fmt(y0) << '\t' << c-b << '\t' << during << '\t' << fmt(y1) << '\t' << fmt(loss)
                << '\t' << (compare ? (loss >= 0.5 ? "1" : "0") : "n/a")
                << '\t' << type << '\t' << support << '\t' << reference_starts_.size() << '\t' << suppress << '\n';
    }
    add("dip_reference_runs", reference_starts_.size(), reference_starts_.size(), "Supplied same-method reference runs");
    add("dip_suppressed", report.assessed ? suppressed : missing, report.events.size(), "Sustained transitions shared by reference runs");
    const size_t retained = report.events.size() - suppressed;
    add("tic_drop_alert", report.assessed ? double(retained >= 2 || sustained_s > 0) : missing, retained,
        "At least two retained MS1 TIC drops or one lasting at least 120 seconds");
    add("dip_alerts", report.assessed ? report.events.size()-suppressed : missing, report.events.size(), "Events retained after method filtering");
    add("dip_isolated_score_s", report.assessed ? isolated_s : missing, report.assessed, "Isolated event seconds weighted by maximum fractional loss");
    add("dip_sustained_score_s", report.assessed ? sustained_s : missing, report.assessed, "Sustained event seconds after method filtering");
    add("dip_min_s", min_seconds, report.assessed, "Minimum filtered event duration (s)");
    add("dip_trim_pct", trim_percent, report.assessed, "Percentage of MS1 time excluded at each end");
    add("dip_events", report.assessed ? report.events.size() : missing, report.assessed, "Filtered 80% TIC losses, including censored");
    add("dip_rejected", report.assessed ? report.rejected : missing, report.assessed, "Too short or fewer than two low scans");
    add("dip_censored", report.assessed ? censored : missing, report.events.size(), "Events without confirmed recovery");
    add("dip_observed_s", report.assessed ? duration : missing, report.events.size(), "Observed event time including censored portions");
    add("dip_tag_loss", comparable ? coincident : missing, comparable, "Events with at least 50% relative tag yield loss");

    for (int l = 0; l < 2; ++l)
    {
      const auto key = std::string(l ? "ms2_" : "ms1_");
      add(key+"timed", timed[l], levels[l], "Scans with usable retention times");
      if (!refs_[l]) continue;
      const auto& e = errors[l];
      add(key+"ref_mz", refs_[l], levels[l], "Reference m/z, strongest peak within 25 ppm");
      add(key+"ref_hits", e.size(), eligible[l], "Candidate reference hits among readable FTMS or TOF scans");
      const double center = e.size() >= 20 ? middle(e) : missing;
      auto deviations = e;
      for (auto& d : deviations) d = std::abs(d-center);
      add(key+"ref_ppm", center, e.size(), "Median signed candidate error, minimum 20 hits");
      add(key+"ref_mad_ppm", std::isfinite(center) ? middle(deviations) : missing, e.size(), "Median absolute deviation (ppm)");
    }
    for (const auto& [minute,w] : windows)
    {
      const std::string prefix = "rt_" + std::to_string(minute*60) + "s_";
      add(prefix+"ms2", w.count, w.count, "MS2 in 60 s from indicated retention time");
      add(prefix+"tagged", w.tagged, w.count, "MS2 with best tag E <= 0.01");
      add(prefix+"yield", w.count ? double(w.tagged)/w.count : missing, w.count, "Tagged fraction");
      add(prefix+"mean_tic", w.count ? w.tic/w.count : missing, w.count, "Mean summed intensity per MS2");
      for (int l = 0; l < 2; ++l)
        if (refs_[l]) add(prefix+(l ? "ms2_ppm" : "ms1_ppm"),
                           w.errors[l].size() >= 10 ? middle(w.errors[l]) : missing, w.errors[l].size(),
                           "Median signed reference error (ppm), minimum 10 hits");
    }
  }
}
