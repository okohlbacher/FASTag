// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <OpenMS/DATASTRUCTURES/StringUtils.h>
#include <OpenMS/KERNEL/MSSpectrum.h>
#include <cmath>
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
      const std::string text = v.toString();
      const char* begin = text.data();
      const char* const end = begin + text.size();
      if (!OpenMS::StringUtils::extractDouble(begin, end, x) || begin != end) return missing;
    }
    else if (v.valueType() == OpenMS::DataValue::DOUBLE_VALUE || v.valueType() == OpenMS::DataValue::INT_VALUE)
      x = static_cast<double>(v);
    return std::isfinite(x) && x >= 0 ? x : missing;
  }
}
