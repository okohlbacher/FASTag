// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "Presets.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace FASTag::Presets
{
  namespace
  {
    // data/cli/presets.tsv, one string literal per line (cmake/embed-lines.cmake).
    const char* const TSV_LINES[] = {
#include "PresetsTable.inc"
    };

    std::vector<Entry> parse()
    {
      std::vector<Entry> rows;
      bool header = false;
      for (const char* l : TSV_LINES)
      {
        std::string line(l);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (!header)
        {
          if (line != "preset\toption\tvalue") throw std::runtime_error("presets.tsv: unexpected header: " + line);
          header = true;
          continue;
        }
        std::vector<std::string> c;
        std::string cell;
        std::istringstream in(line);
        while (std::getline(in, cell, '\t')) c.push_back(cell);
        if (c.size() != 3 || c[0].empty() || c[1].empty() || c[2].empty())
          throw std::runtime_error("presets.tsv: not 3 cells: " + line);
        rows.push_back({c[0], c[1], c[2]});
      }
      if (!header) throw std::runtime_error("presets.tsv: no header");
      return rows;
    }
  } // namespace

  const std::vector<Entry>& table()
  {
    static const std::vector<Entry> rows = parse();
    return rows;
  }

  std::vector<std::string> names()
  {
    std::vector<std::string> out;
    for (const Entry& e : table())
      if (std::find(out.begin(), out.end(), e.preset) == out.end()) out.push_back(e.preset);
    return out;
  }

  std::vector<const Entry*> of(const std::string& name)
  {
    std::vector<const Entry*> out;
    for (const Entry& e : table())
      if (e.preset == name) out.push_back(&e);
    return out;
  }
}
