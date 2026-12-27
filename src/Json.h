// Hand-written JSON: the string and number encoders FASTag's JSON outputs
// share (-probe_input and -dump_spectrum in InputProbe, the mzQC run QC in
// MzQC). FASTag has no JSON library; these two are all its writers need.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "NumFormat.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace FASTag::Json
{
  /**
    @brief Encodes @p s as a JSON string literal.

    Quotes, backslash and control bytes are escaped; other bytes are copied as
    they are (FASTag's readers hand over text that is valid UTF-8 or sanitised).

    @param[in] s the text to encode
    @return the quoted, escaped JSON string
  */
  inline std::string jsonString(std::string_view s)
  {
    std::string o;
    o.reserve(s.size() + 2);
    o += '"';
    for (const char ch : s)
    {
      const unsigned char c = static_cast<unsigned char>(ch);
      switch (c)
      {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
          if (c < 0x20 || c == 0x7f)
          {
            char u[8];
            std::snprintf(u, sizeof u, "\\u%04x", c);
            o += u;
          }
          else o += ch;
      }
    }
    o += '"';
    return o;
  }

  /**
    @brief Appends @p v to @p buf as a JSON number in shortest round-trip form.

    Appends null when @p v is not finite, and 0 for both +0 and -0.

    @param[in,out] buf the buffer appended to
    @param[in] v the value
  */
  inline void appendJsonNumber(std::string& buf, double v)
  {
    if (!std::isfinite(v)) { buf += "null"; return; }
    if (v == 0) { buf += '0'; return; }  // also -0, which JSON spells 0 here
    appendShortest(buf, v);
  }

  /**
    @brief Appends @p v to @p buf as a JSON number in shortest round-trip form (float precision).

    Appends null when @p v is not finite, and 0 for both +0 and -0.

    @param[in,out] buf the buffer appended to
    @param[in] v the value
  */
  inline void appendJsonNumber(std::string& buf, float v)
  {
    if (!std::isfinite(v)) { buf += "null"; return; }
    if (v == 0) { buf += '0'; return; }
    char num[32];
    buf.append(num, std::to_chars(num, num + sizeof num, v).ptr);
  }
}
