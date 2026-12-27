// SHA-512 (FIPS 180-4), for the checksum the mzPeak index records for each
// archive member (the mzQC file FASTag embeds in an -out_spectra mzPeak,
// 1.18). OpenMS's mzPeak library has one but does not export it.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace FASTag
{
  /// @brief Incremental SHA-512 (FIPS 180-4) of one message: update(), then hexDigest() once.
  class Sha512
  {
  public:
    Sha512();
    /// @brief Appends @p n bytes at @p data.
    void update(const void* data, std::size_t n);
    /// @brief Finishes the hash: 128 lowercase hex digits; the object is spent afterwards.
    std::string hexDigest();

  private:
    void block_(const unsigned char* p);
    std::array<std::uint64_t, 8> h_;
    std::array<unsigned char, 128> buf_{};
    std::size_t fill_ = 0;
    std::uint64_t bytes_ = 0;
  };

  /// @brief The SHA-512 of @p data as 128 lowercase hex digits.
  std::string sha512Hex(std::string_view data);
}
