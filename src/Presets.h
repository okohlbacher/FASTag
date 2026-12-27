// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
//
// -preset <name> (1.21, owner decision Q20): data/cli/presets.tsv, compiled
// in. The app's workflows read the same file (params.generated.json).
#pragma once

#include <string>
#include <vector>

namespace FASTag::Presets
{
  /// One row of data/cli/presets.tsv: -preset @p preset sets -@p option to @p value.
  struct Entry
  {
    std::string preset;
    std::string option;
    std::string value;  ///< a list's items space-separated
  };

  /**
    @brief The table, parsed once from the compiled-in TSV.
    @return Every row, in file order. A malformed table throws std::runtime_error.
  */
  const std::vector<Entry>& table();

  /// The presets' names, in the order of their first row.
  std::vector<std::string> names();

  /// The rows of preset @p name (none for an unknown name or "").
  std::vector<const Entry*> of(const std::string& name);
}
