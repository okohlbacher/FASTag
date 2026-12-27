// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace FASTag::RunQC
{
  struct Dip
  {
    double start, end, baseline, nadir, nadir_rt, reference_start;
    size_t low_scans;
    bool censored;
  };

  struct DipReport
  {
    std::vector<Dip> events;
    size_t assessed = 0, rejected = 0;
  };

  // Times are ordered. After an interruption re-establish baseline and tag reference.
  inline DipReport detectDips(const std::vector<std::pair<double,double>>& ms1,
                              double gap, double min_seconds, double trim_percent)
  {
    DipReport result;
    if (ms1.empty()) return result;
    const double trim = (ms1.back().first - ms1.front().first) * (trim_percent / 100);
    const double left = ms1.front().first + trim, right = ms1.back().first - trim;
    std::array<double,9> history{};
    size_t n = 0;
    double baseline = 0, prev = left, since = left, recovery = 0;
    bool active = false, recovering = false;
    Dip event{};
    auto finish = [&](double end, bool censored) {
      event.end = end;
      event.censored = censored;
      if (event.low_scans >= 2 && end > event.start && end - event.start >= min_seconds)
        result.events.push_back(event);
      else ++result.rejected;
      since = end;
      active = recovering = false;
    };
    for (const auto& [rt,tic] : ms1)
    {
      if (rt < left) continue;
      if (rt > right) break;
      const bool valid = std::isfinite(tic) && tic >= 0;
      if (!valid || rt - prev > gap)
      {
        if (active) finish(prev, true);
        baseline = 0;
        n = 0;
        since = rt;
      }
      const double dt = rt - prev;
      prev = rt;
      if (!valid) continue;
      if (baseline > 0) ++result.assessed;
      if (!active && baseline > 0 && tic <= baseline * 0.2)
      {
        event = {rt, rt, baseline, tic, rt, std::max(since, rt-60.), 0, false};
        active = true;
      }
      if (active)
      {
        if (tic <= baseline * 0.2) ++event.low_scans;
        if (tic < event.nadir) { event.nadir = tic; event.nadir_rt = rt; }
        // Confirm recovery on a second consecutive scan. Backdate to the first.
        if (tic < baseline * 0.5) { recovering = false; continue; }
        if (!recovering) { recovering = true; recovery = rt; continue; }
        finish(recovery, false);
      }
      // Smooth a rolling median with a five-second time constant. Freeze during a dip.
      history[n++ % history.size()] = tic;
      if (n >= history.size())
      {
        auto h = history;
        std::nth_element(h.begin(), h.begin()+4, h.end());
        baseline = baseline > 0 ? baseline + (h[4]-baseline)*(-std::expm1(-dt/5.)) : h[4];
      }
    }
    if (active) finish(prev, true);
    return result;
  }
}
