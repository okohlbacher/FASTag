// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "GzipInput.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/FileNameUtils.h>
#include <OpenMS/FORMAT/FileTypes.h>

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <vector>

using namespace OpenMS;

namespace FASTag::Gzip
{
  bool isGzip(const std::string& path)
  {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    unsigned char m[2] = {0, 0};
    f.read(reinterpret_cast<char*>(m), 2);
    return f.gcount() == 2 && m[0] == 0x1F && m[1] == 0x8B;
  }

  bool hasGzSuffix(const std::string& path)
  {
    if (path.size() < 3) return false;
    const std::string t = path.substr(path.size() - 3);
    return t[0] == '.' && std::tolower(static_cast<unsigned char>(t[1])) == 'g' &&
           std::tolower(static_cast<unsigned char>(t[2])) == 'z';
  }

  std::string plainName(const std::string& path)
  {
    return hasGzSuffix(path) ? path.substr(0, path.size() - 3) : path;
  }

  namespace
  {
    bool endsWithNoCase(const std::string& s, std::string_view suffix)
    {
      if (s.size() < suffix.size()) return false;
      for (std::size_t i = 0; i < suffix.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(s[s.size() - suffix.size() + i])) != suffix[i]) return false;
      return true;
    }
  }

  Verdict classify(const std::string& path, bool is_mzpeak)
  {
    const std::string plain = plainName(path);
    const bool spectra = endsWithNoCase(plain, ".mzml") || endsWithNoCase(plain, ".mgf");
    Verdict v;
    if (FileNameUtils::hasCompressionSuffix(path))
    {
      const FileTypes::Type c = FileNameUtils::compressionType(path);
      if (c == FileTypes::ZIP && is_mzpeak) return v;  // an mzPeak archive is a zip
      if (c == FileTypes::GZ && spectra)
      {
        if (isGzip(path)) v.gzip = true;
        else
          v.refusal = "Input '" + path + "' ends in .gz but is not gzip-compressed (it does not start with "
                      "the gzip bytes 1F 8B). Name it without .gz, or compress it with gzip.";
        return v;
      }
      v.refusal = "Input '" + path + "' is " +
                  (c == FileTypes::GZ ? "gzip" : c == FileTypes::BZ2 ? "bzip2" : "zip") +
                  "-compressed; FASTag reads compressed spectra only as gzip-compressed mzML or MGF "
                  "(.mzML.gz, .mgf.gz). Decompress it first.";
      return v;
    }
    v.gzip = spectra && isGzip(path);
    return v;
  }

  struct Reader::Impl
  {
    std::string path;
    std::ifstream in;
    z_stream zs{};
    bool zs_ready = false;
    bool in_eof = false;  ///< the file has given its last byte
    bool done = false;    ///< the last member has ended
    std::vector<unsigned char> buf = std::vector<unsigned char>(std::size_t{1} << 16);

    ~Impl()
    {
      if (zs_ready) inflateEnd(&zs);
    }

    [[noreturn]] void fail(const std::string& why) const
    {
      throw Exception::BaseException(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "GzipError",
                                     "Cannot read '" + path + "': " + why + ".");
    }

    /// More compressed bytes when none are left; false at the end of the file.
    bool fill()
    {
      if (zs.avail_in > 0) return true;
      if (in_eof) return false;
      in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
      if (in.bad()) fail("the file could not be read");
      const std::streamsize got = in.gcount();
      if (got <= 0)
      {
        in_eof = true;
        return false;
      }
      zs.next_in = buf.data();
      zs.avail_in = static_cast<uInt>(got);
      return true;
    }
  };

  Reader::Reader(const std::string& path) : impl_(std::make_unique<Impl>())
  {
    impl_->path = path;
    impl_->in.open(path, std::ios::binary);
    if (!impl_->in) throw Exception::FileNotReadable(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path);
    // 16 + MAX_WBITS: a gzip header and trailer, nothing else.
    if (inflateInit2(&impl_->zs, 16 + MAX_WBITS) != Z_OK) impl_->fail("zlib could not be initialised");
    impl_->zs_ready = true;
  }

  Reader::~Reader() = default;

  std::size_t Reader::read(char* dst, std::size_t n)
  {
    Impl& s = *impl_;
    if (s.done || n == 0) return 0;
    z_stream& zs = s.zs;
    zs.next_out = reinterpret_cast<Bytef*>(dst);
    zs.avail_out = static_cast<uInt>(std::min<std::size_t>(n, std::size_t{1} << 30));
    const uInt want = zs.avail_out;
    while (zs.avail_out > 0)
    {
      if (!s.fill())
        s.fail("the gzip stream ends early: the file is truncated (an incomplete download or copy?)");
      const int rc = inflate(&zs, Z_NO_FLUSH);
      if (rc == Z_STREAM_END)
      {
        // A member ends. Another may follow (gzip -d reads them all); bytes
        // that start no member are ignored, as gzip -d and gzread ignore them.
        // Two bytes of look-ahead tell: what is left of the buffer (0 or 1
        // byte) moves to its front and the file refills the rest.
        if (zs.avail_in < 2 && !s.in_eof)
        {
          const std::size_t keep = zs.avail_in;
          if (keep == 1) s.buf[0] = *zs.next_in;
          s.in.read(reinterpret_cast<char*>(s.buf.data() + keep), static_cast<std::streamsize>(s.buf.size() - keep));
          if (s.in.bad()) s.fail("the file could not be read");
          const std::streamsize got = s.in.gcount();
          if (got <= 0) s.in_eof = true;
          zs.next_in = s.buf.data();
          zs.avail_in = static_cast<uInt>(keep + static_cast<std::size_t>(std::max<std::streamsize>(got, 0)));
        }
        if (zs.avail_in >= 2 && zs.next_in[0] == 0x1F && zs.next_in[1] == 0x8B)
        {
          if (inflateReset(&zs) != Z_OK) s.fail("zlib could not be reset");
          continue;
        }
        s.done = true;
        break;
      }
      if (rc == Z_BUF_ERROR) continue;  // no progress without more input: fill() brings it, or reports the end
      if (rc != Z_OK)
        s.fail(std::string("the gzip data are damaged (zlib: ") + (zs.msg ? zs.msg : "error " + std::to_string(rc)) + ")");
    }
    return want - zs.avail_out;
  }

  namespace
  {
    /// The uncompressed size the file's last 4 bytes state (gzip's ISIZE:
    /// that of the last member, modulo 2^32), or 0 when it is not plausible
    /// (deflate shrinks by at most about 1032:1). A size hint only: exact
    /// for a file of one member below 4 GiB, too small otherwise.
    std::size_t sizeHint(const std::string& path)
    {
      std::ifstream f(path, std::ios::binary | std::ios::ate);
      const std::streamoff n = f ? static_cast<std::streamoff>(f.tellg()) : 0;
      if (n < 18) return 0;
      unsigned char b[4] = {0, 0, 0, 0};
      f.seekg(n - 4);
      f.read(reinterpret_cast<char*>(b), 4);
      if (!f) return 0;
      const std::uint64_t isize = b[0] | (b[1] << 8) | (b[2] << 16) | (std::uint64_t{b[3]} << 24);
      return isize <= 1032 * static_cast<std::uint64_t>(n) ? static_cast<std::size_t>(isize) : 0;
    }
  }

  std::string readAll(const std::string& path)
  {
    Reader r(path);
    std::string out;
    // Sized once from the trailer: growing by doubling would hold two copies
    // at the last step, and the uncompressed text is the run's input.
    out.reserve(sizeHint(path) + 1);
    constexpr std::size_t STEP = std::size_t{1} << 20;
    for (;;)
    {
      const std::size_t have = out.size();
      if (out.capacity() == have) out.reserve(std::max(out.capacity() * 2, have + STEP));
      const std::size_t room = std::min(STEP, out.capacity() - have);
      out.resize(have + room);
      const std::size_t got = r.read(out.data() + have, room);
      out.resize(have + got);
      if (got == 0) break;
    }
    if (out.capacity() - out.size() > out.size() / 8) out.shrink_to_fit();
    return out;
  }

  std::string readUntil(const std::string& path, std::string_view stop, std::size_t max)
  {
    std::string out;
    try
    {
      Reader r(path);
      constexpr std::size_t STEP = std::size_t{1} << 16;
      while (out.size() < max)
      {
        const std::size_t have = out.size();
        out.resize(have + STEP);
        const std::size_t got = r.read(out.data() + have, STEP);
        out.resize(have + got);
        // Search the new bytes and the few before them that could start @p stop.
        const std::size_t from = have >= stop.size() ? have - stop.size() + 1 : 0;
        if (const std::size_t at = out.find(stop, from); at != std::string::npos)
        {
          out.resize(at);
          return out;
        }
        if (got == 0) break;
      }
    }
    catch (const Exception::BaseException&)
    {
    }
    if (out.size() > max) out.resize(max);
    return out;
  }
}
