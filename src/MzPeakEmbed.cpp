// Embeds a file in an mzPeak archive; see MzPeakEmbed.h.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#include "MzPeakEmbed.h"

#include "Json.h"
#include "Sha512.h"

#ifdef FASTAG_HAVE_LIBZIP
#include <zip.h>
#endif

#include <string>

namespace FASTag::MzPeakEmbed
{
  namespace
  {
    constexpr std::string_view INDEX = "mzpeak_index.json";
    constexpr std::string_view FILES_OPEN = "{\"files\":[";
  }

  bool available()
  {
#ifdef FASTAG_HAVE_LIBZIP
    return true;
#else
    return false;
#endif
  }

  std::string indexEntry(std::string_view name, std::string_view data, std::string_view accession,
                         std::string_view term_name)
  {
    return "{\"name\":" + Json::jsonString(name) + ",\"entity_type\":\"other\",\"data_kind\":\"other\"," +
           "\"column_mapping\":[],\"parameters\":[{\"accession\":" + Json::jsonString(accession) +
           ",\"name\":" + Json::jsonString(term_name) + "}],\"checksum\":\"" + sha512Hex(data) + "\"}";
  }

  std::string addToIndex(std::string_view index, std::string_view entry, std::string_view name, std::string& error)
  {
    error.clear();
    // The index as the mzPeak writer writes it: compact, the files list first. Anything else is not
    // rewritten here (a member must never be listed twice or the JSON broken).
    if (index.compare(0, FILES_OPEN.size(), FILES_OPEN) != 0)
    {
      error = std::string(INDEX) + " does not start with " + std::string(FILES_OPEN);
      return {};
    }
    // ponytail: no JSON parse; a member of that name is refused by addMember() (zip_name_locate), and the
    // writer lists only members. A text search here would match nested "name" keys of other entries.
    (void)name;
    const bool empty = index.size() > FILES_OPEN.size() && index[FILES_OPEN.size()] == ']';
    return std::string(FILES_OPEN) + std::string(entry) + (empty ? "" : ",") +
           std::string(index.substr(FILES_OPEN.size()));
  }

  std::string addMember(const std::string& archive, const std::string& name, std::string_view data,
                        std::string_view accession, std::string_view term_name)
  {
#ifndef FASTAG_HAVE_LIBZIP
    (void)archive;
    (void)name;
    (void)data;
    (void)accession;
    (void)term_name;
    return "this build has no ZIP library (libzip)";
#else
    int err = 0;
    zip_t* z = zip_open(archive.c_str(), 0, &err);
    if (!z)
    {
      zip_error_t ze;
      zip_error_init_with_code(&ze, err);
      const std::string why = std::string("cannot open the archive: ") + zip_error_strerror(&ze);
      zip_error_fini(&ze);
      return why;
    }
    const auto fail = [&](const std::string& why) {
      const std::string all = why + (zip_get_error(z) && zip_error_code_zip(zip_get_error(z)) != ZIP_ER_OK
                                         ? std::string(" (") + zip_strerror(z) + ")"
                                         : std::string());
      zip_discard(z);  // the archive on disk stays as it was
      return all;
    };
    const zip_int64_t idx = zip_name_locate(z, std::string(INDEX).c_str(), 0);
    if (idx < 0) return fail("the archive has no " + std::string(INDEX));
    zip_stat_t st;
    zip_stat_init(&st);
    if (zip_stat_index(z, static_cast<zip_uint64_t>(idx), 0, &st) != 0 || !(st.valid & ZIP_STAT_SIZE))
      return fail("cannot read " + std::string(INDEX));
    std::string index(static_cast<std::size_t>(st.size), '\0');
    {
      zip_file_t* f = zip_fopen_index(z, static_cast<zip_uint64_t>(idx), 0);
      if (!f) return fail("cannot read " + std::string(INDEX));
      const zip_int64_t got = zip_fread(f, index.data(), st.size);
      zip_fclose(f);
      if (got < 0 || static_cast<zip_uint64_t>(got) != st.size) return fail("cannot read " + std::string(INDEX));
    }
    if (zip_name_locate(z, name.c_str(), 0) >= 0) return fail("the archive already has a member " + name);
    std::string why;
    const std::string new_index = addToIndex(index, indexEntry(name, data, accession, term_name), name, why);
    if (!why.empty()) return fail(why);
    // The member, then the index again (deleted and added, so that it stays the last member), both STORED.
    zip_source_t* ms = zip_source_buffer(z, data.data(), data.size(), 0);
    if (!ms) return fail("no memory for " + name);
    const zip_int64_t mi = zip_file_add(z, name.c_str(), ms, ZIP_FL_ENC_UTF_8);
    if (mi < 0)
    {
      zip_source_free(ms);
      return fail("cannot add " + name);
    }
    if (zip_set_file_compression(z, static_cast<zip_uint64_t>(mi), ZIP_CM_STORE, 0) != 0)
      return fail("cannot store " + name + " uncompressed");
    if (zip_delete(z, static_cast<zip_uint64_t>(idx)) != 0) return fail("cannot replace " + std::string(INDEX));
    zip_source_t* is = zip_source_buffer(z, new_index.data(), new_index.size(), 0);
    if (!is) return fail("no memory for " + std::string(INDEX));
    const zip_int64_t ii = zip_file_add(z, std::string(INDEX).c_str(), is, ZIP_FL_ENC_UTF_8);
    if (ii < 0)
    {
      zip_source_free(is);
      return fail("cannot add " + std::string(INDEX));
    }
    if (zip_set_file_compression(z, static_cast<zip_uint64_t>(ii), ZIP_CM_STORE, 0) != 0)
      return fail("cannot store " + std::string(INDEX) + " uncompressed");
    // libzip writes the new archive beside the old one and renames it over it.
    if (zip_close(z) != 0) return fail("cannot write the archive");
    return {};
#endif
  }
}
