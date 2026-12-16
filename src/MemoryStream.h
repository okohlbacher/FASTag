// A read-only, seekable std::istream over bytes in memory (1.24): the
// decompressed text of a gzip-compressed input (src/GzipInput.h), read by the
// same stream code that reads a file. No copy of the bytes is made.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <cstddef>
#include <istream>
#include <streambuf>

namespace FASTag
{
  /// @brief The stream buffer of MemoryStream: a get area over the bytes, seekable within them.
  class MemoryBuf : public std::streambuf
  {
  public:
    /// @brief Views @p n bytes at @p data, which must outlive the buffer.
    /// @param[in] data the bytes
    /// @param[in] n their number
    MemoryBuf(const char* data, std::size_t n)
    {
      char* p = const_cast<char*>(data);  // never written: there is no put area
      setg(p, p, p + n);
    }

  protected:
    pos_type seekoff(off_type off, std::ios_base::seekdir dir, std::ios_base::openmode which) override
    {
      if (!(which & std::ios_base::in)) return pos_type(off_type(-1));
      const off_type size = egptr() - eback();
      const off_type base = dir == std::ios_base::beg ? 0 : dir == std::ios_base::cur ? gptr() - eback() : size;
      const off_type to = base + off;
      if (to < 0 || to > size) return pos_type(off_type(-1));
      setg(eback(), eback() + to, egptr());
      return pos_type(to);
    }
    pos_type seekpos(pos_type pos, std::ios_base::openmode which) override
    {
      return seekoff(off_type(pos), std::ios_base::beg, which);
    }
  };

  /// @brief A read-only std::istream over bytes in memory, seekable as a file stream is.
  class MemoryStream : public std::istream
  {
  public:
    /// @brief Views @p n bytes at @p data, which must outlive the stream.
    /// @param[in] data the bytes
    /// @param[in] n their number
    MemoryStream(const char* data, std::size_t n) : std::istream(nullptr), buf_(data, n) { rdbuf(&buf_); }

  private:
    MemoryBuf buf_;
  };
}
