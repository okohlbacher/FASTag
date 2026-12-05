// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
//
// 1.21: the values of the merged options -complement_window and -subsample
// (output/cli-review PROPOSAL C3, C4). Each replaces options whose values
// the old names held apart; the parsers here are the only reading of them.
#pragma once

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace FASTag::Cli
{
  /// -complement_window: the complement partner's window.
  struct ComplementWindow
  {
    enum class Kind
    {
      CONTEXT,   ///< empty: the context default (0.02 Da; auto at a Da fragment tolerance; per analyser)
      AUTO,      ///< auto[:<x>Da]: measured on the run; <x> (default 0.02) when too few pairs and as its floor
      DA,        ///< <x>Da: a fixed window
      FRAGMENT   ///< <k>fragment: k x (fragment tolerance at the peak + at the partner)
    };
    Kind kind = Kind::CONTEXT;
    double da = 0.02;      ///< Da window (DA), or auto's fallback and floor (AUTO)
    double factor = 0.5;   ///< k (FRAGMENT)
    bool da_given = false; ///< AUTO: <x> was written (auto:<x>Da)
  };

  namespace Detail
  {
    /// A finite positive number filling all of @p s; false otherwise.
    inline bool positive(std::string_view s, double& v)
    {
      if (s.empty() || s.size() > 64) return false;
      const std::string t(s);
      if (t.find_first_not_of("0123456789.eE+-") != std::string::npos) return false;
      char* end = nullptr;
      errno = 0;
      v = std::strtod(t.c_str(), &end);
      return errno == 0 && end == t.c_str() + t.size() && std::isfinite(v) && v > 0.0;
    }
  }

  /**
    @brief Parses a -complement_window value.
    @param[in] s "", "auto", "auto:<x>Da", "<x>Da" or "<k>fragment" (<x>, <k> finite and above 0)
    @param[out] w the window
    @return false (w unchanged) for anything else
  */
  inline bool parseComplementWindow(std::string_view s, ComplementWindow& w)
  {
    ComplementWindow r;
    const auto ends = [](std::string_view a, std::string_view b) {
      return a.size() > b.size() && a.substr(a.size() - b.size()) == b;
    };
    if (s.empty()) { w = r; return true; }
    if (s == "auto") { r.kind = ComplementWindow::Kind::AUTO; w = r; return true; }
    if (s.substr(0, 5) == "auto:")
    {
      const std::string_view v = s.substr(5);
      if (!ends(v, "Da") || !Detail::positive(v.substr(0, v.size() - 2), r.da)) return false;
      r.kind = ComplementWindow::Kind::AUTO;
      r.da_given = true;
      w = r;
      return true;
    }
    if (ends(s, "fragment"))
    {
      if (!Detail::positive(s.substr(0, s.size() - 8), r.factor)) return false;
      r.kind = ComplementWindow::Kind::FRAGMENT;
      w = r;
      return true;
    }
    if (ends(s, "Da"))
    {
      if (!Detail::positive(s.substr(0, s.size() - 2), r.da)) return false;
      r.kind = ComplementWindow::Kind::DA;
      w = r;
      return true;
    }
    return false;
  }

  /// -subsample: which share of the input spectra is tagged.
  struct Subsample
  {
    std::size_t count = 0;  ///< <n>: this many spectra (0 = not by count)
    double fraction = 0.0;  ///< <N>%: N / 100 of them (0 = not by fraction)
  };

  /**
    @brief Parses a -subsample value.
    @param[in] s "" or "0" (every spectrum), "<n>" (a whole number of spectra, at least 1) or "<N>%"
      (0 < N <= 100; "100%" is every spectrum)
    @param[out] out the selection
    @return false (out unchanged) for anything else
  */
  inline bool parseSubsample(std::string_view s, Subsample& out)
  {
    Subsample r;
    if (s.empty() || s == "0") { out = r; return true; }
    if (s.back() == '%')
    {
      double n = 0.0;
      if (!Detail::positive(s.substr(0, s.size() - 1), n) || n > 100.0) return false;
      r.fraction = n / 100.0;
      out = r;
      return true;
    }
    if (s.find_first_not_of("0123456789") != std::string_view::npos || s.size() > 18) return false;
    r.count = static_cast<std::size_t>(std::strtoull(std::string(s).c_str(), nullptr, 10));
    if (r.count == 0) return false;
    out = r;
    return true;
  }
}
