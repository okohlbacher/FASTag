// Embeds a file in an mzPeak archive FASTag has just written (1.18): the mzQC
// run QC of -qc_out <name>.mzQC inside the -out_spectra <name>.mzpeak of the
// same run.
//
// Per output/mzqc/PROPOSAL-mzQC.md ("Embedding the mzQC in an mzPeak
// archive") and the mzPeak specification 0.9 (container.md): the member sits
// at the archive root, STORED (uncompressed, as every member), and is listed
// in mzpeak_index.json with entity_type "other", data_kind "other", its
// SHA-512 checksum and a parameters list naming its format (MS:1003160 mzQC
// format). The index is rewritten and stays the last member. Readers resolve
// members through the index, and a reader that does not know "other"
// members ignores them, so the spectra read the same.
//
// Only an archive FASTag wrote in this run is changed (still in its staging
// folder, before the run's commit renames it into place); an input is never
// modified.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <string>
#include <string_view>

namespace FASTag::MzPeakEmbed
{
  /// @brief Whether this build can embed (it links libzip).
  bool available();

  /**
    @brief The index entry of a member: {"name": ..., "entity_type": "other", "data_kind": "other",
    "column_mapping": [], "parameters": [{"accession": ..., "name": ...}], "checksum": <SHA-512 hex>}.
  */
  std::string indexEntry(std::string_view name, std::string_view data, std::string_view accession,
                         std::string_view term_name);

  /**
    @brief @p index (an mzpeak_index.json text) with @p entry first in its "files" list.
    @param[out] error Why it cannot be done ("" on success): the text does not open with {"files":[.
                (A member of that name already in the archive is refused by addMember().)
  */
  std::string addToIndex(std::string_view index, std::string_view entry, std::string_view name, std::string& error);

  /**
    @brief Adds @p data as member @p name to the mzPeak archive @p archive and lists it in its index.
    @param[in] archive A ZIP mzPeak archive (a file, not an unpacked directory).
    @param[in] name The member name (at the root).
    @param[in] data Its bytes.
    @param[in] accession, term_name The format term for the index entry's parameters.
    @return "" on success, else why it failed (the archive may then be incomplete: the caller fails the run).
  */
  std::string addMember(const std::string& archive, const std::string& name, std::string_view data,
                        std::string_view accession, std::string_view term_name);
}
