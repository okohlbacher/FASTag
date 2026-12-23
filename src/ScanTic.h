// SPDX-License-Identifier: MIT
#pragma once
#include <OpenMS/KERNEL/MSSpectrum.h>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

namespace FASTag::RunQC
{
  // OpenMS exposes MS:1000285 under its CV name for both mzML and mzPeak.
  inline double embeddedTic(const OpenMS::MSSpectrum& s)
  {
    constexpr double missing = std::numeric_limits<double>::quiet_NaN();
    if (!s.metaValueExists("total ion current")) return missing;
    const auto& v = s.getMetaValue("total ion current");
    double x = missing;
    if (v.valueType() == OpenMS::DataValue::STRING_VALUE)
    {
      // strtod, not from_chars: libc++ deletes the floating-point overload.
      const std::string text = v.toString();
      char* end = nullptr;
      x = std::strtod(text.c_str(), &end);
      if (text.empty() || end != text.c_str() + text.size()) return missing;
    }
    else if (v.valueType() == OpenMS::DataValue::DOUBLE_VALUE || v.valueType() == OpenMS::DataValue::INT_VALUE)
      x = static_cast<double>(v);
    return std::isfinite(x) && x >= 0 ? x : missing;
  }
}
