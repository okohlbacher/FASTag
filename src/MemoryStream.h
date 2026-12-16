// Bytes held in memory for a run, and a read-only, seekable std::istream
// over them (1.24): the decompressed text of a gzip-compressed input
// (src/GzipInput.h), read by the same code that reads a file. No copy of
// the bytes is made.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <cstddef>
#include <istream>
#include <memory>
#include <streambuf>
#include <string>
#include <string_view>

namespace FASTag
{
  /**
    @brief Read-only bytes in memory, which the readers read as a file's (a
    gzip-compressed input, decompressed: Gzip::readAll()). Shared by every
    reader copy; the bytes live as long as the object.
  */
  class MemoryText
  {
  public:
    MemoryText(const MemoryText&) = delete;
    MemoryText& operator=(const MemoryText&) = delete;
    virtual ~MemoryText() = default;

    /// @brief The first byte.
    const char* data() const noexcept { return data_; }
    /// @brief The number of bytes.
    std::size_t size() const noexcept { return size_; }
    /// @brief Whether there are none.
    bool empty() const noexcept { return size_ == 0; }
    /// @brief The bytes as a view.
    std::string_view view() const noexcept { return {data_, size_}; }

    /// @brief Bytes held in a string (for tests, and text that is a string already).
    /// @param[in] s the bytes, taken over
    /// @return the text
    static std::shared_ptr<const MemoryText> of(std::string s)
    {
      struct Held final : MemoryText
      {
        explicit Held(std::string t) : s(std::move(t))
        {
          data_ = s.data();
          size_ = s.size();
        }
        std::string s;
      };
      return std::make_shared<const Held>(std::move(s));
    }

  protected:
    MemoryText() = default;
    const char* data_ = nullptr;  ///< set by the subclass that owns the bytes
    std::size_t size_ = 0;
  };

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
