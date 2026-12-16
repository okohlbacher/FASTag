// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "GzipInput.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/FileNameUtils.h>
#include <OpenMS/FORMAT/FileTypes.h>

#include <zlib.h>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <sys/mman.h>
#  include <unistd.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <new>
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
        // A file that cannot be opened is read as gzip, and the reader says it cannot be read.
        std::ifstream f(path, std::ios::binary);
        if (!f || isGzip(path)) v.gzip = true;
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
    /// The file's size, and the uncompressed size its last 4 bytes state
    /// (gzip's ISIZE: that of the last member, modulo 2^32) when that can be
    /// the size of mzML or MGF text: not below the compressed size (text
    /// shrinks) nor above 1032 times it (deflate's limit); 0 otherwise. The
    /// stated size is exact for a file of one member below 4 GiB; too small
    /// for several members (bgzip ends with an empty one) and for 4 GiB and
    /// more; any value when bytes that are no gzip member follow the last.
    std::uint64_t sizeHint(const std::string& path, std::uint64_t& file_size)
    {
      file_size = 0;
      std::ifstream f(path, std::ios::binary | std::ios::ate);
      const std::streamoff n = f ? static_cast<std::streamoff>(f.tellg()) : 0;
      if (n <= 0) return 0;
      file_size = static_cast<std::uint64_t>(n);
      if (n < 18) return 0;
      unsigned char b[4] = {0, 0, 0, 0};
      f.seekg(n - 4);
      f.read(reinterpret_cast<char*>(b), 4);
      if (!f) return 0;
      const std::uint64_t isize = b[0] | (b[1] << 8) | (b[2] << 16) | (std::uint64_t{b[3]} << 24);
      return isize >= file_size && isize <= 1032 * file_size ? isize : 0;
    }

    constexpr std::size_t STEP = std::size_t{1} << 20;  ///< bytes per read into the buffer

    /**
      Address space reserved up front, whose pages are used only as they are
      written: a buffer that never moves, so it fills to the decompressed
      size without a second copy, and whose memory goes back to the system
      the moment it is released (munmap, VirtualFree). A freed malloc block
      is not given back at once everywhere: macOS's allocator keeps large
      ones resident for reuse.
    */
    class Pages
    {
    public:
      /// Reserves @p cap bytes (at least 1) of address space; std::bad_alloc when it cannot.
      explicit Pages(std::size_t cap) : cap_(std::max<std::size_t>(cap, 1))
      {
#ifdef _WIN32
        base_ = static_cast<char*>(VirtualAlloc(nullptr, cap_, MEM_RESERVE, PAGE_NOACCESS));
        if (base_ == nullptr) throw std::bad_alloc();
#else
        void* p = mmap(nullptr, cap_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | NORESERVE, -1, 0);
        if (p == MAP_FAILED) throw std::bad_alloc();
        base_ = static_cast<char*>(p);
#endif
      }
      ~Pages()
      {
#ifdef _WIN32
        VirtualFree(base_, 0, MEM_RELEASE);
#else
        munmap(base_, cap_);
#endif
      }
      Pages(const Pages&) = delete;
      Pages& operator=(const Pages&) = delete;

      char* data() const { return base_; }
      std::size_t capacity() const { return cap_; }

      /// Makes the first @p n bytes writable: committed on Windows, 16 MiB at
      /// a time; elsewhere a page is there when it is first written.
      void use(std::size_t n)
      {
#ifdef _WIN32
        if (n <= committed_) return;
        constexpr std::size_t COMMIT = std::size_t{16} << 20;
        const std::size_t to = std::min(cap_, (n + COMMIT - 1) / COMMIT * COMMIT);
        if (VirtualAlloc(base_ + committed_, to - committed_, MEM_COMMIT, PAGE_READWRITE) == nullptr)
          throw std::bad_alloc();
        committed_ = to;
#else
        static_cast<void>(n);
#endif
      }

      /// Gives back the address space after the first @p n bytes (POSIX; on
      /// Windows the pages after them were never committed).
      void trim(std::size_t n)
      {
#ifndef _WIN32
        const auto page = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
        const std::size_t keep = (std::max<std::size_t>(n, 1) + page - 1) / page * page;
        if (keep < cap_ && munmap(base_ + keep, cap_ - keep) == 0) cap_ = keep;
#else
        static_cast<void>(n);
#endif
      }

    private:
#ifndef _WIN32
#  ifdef MAP_NORESERVE
      static constexpr int NORESERVE = MAP_NORESERVE;  // Linux: no swap is set aside for pages never written
#  else
      static constexpr int NORESERVE = 0;
#  endif
#endif
      char* base_ = nullptr;
      std::size_t cap_ = 0;
#ifdef _WIN32
      std::size_t committed_ = 0;
#endif
    };

    /// The decompressed text, in its pages.
    class PagedText final : public MemoryText
    {
    public:
      PagedText(std::unique_ptr<Pages> pages, std::size_t n) : pages_(std::move(pages))
      {
        data_ = pages_->data();
        size_ = n;
      }

    private:
      std::unique_ptr<Pages> pages_;
    };

    /// Reads @p r into @p p from its start, a STEP at a time; @p have the bytes
    /// read. False when the space ran out before the stream ended.
    bool readInto(Reader& r, Pages& p, std::size_t& have)
    {
      have = 0;
      while (have < p.capacity())
      {
        const std::size_t room = std::min(STEP, p.capacity() - have);
        p.use(have + room);
        const std::size_t got = r.read(p.data() + have, room);
        if (got == 0) return true;
        have += got;
      }
      return false;
    }

    /// Decompresses what is left of @p r without keeping it; the number of bytes.
    std::uint64_t measureRest(Reader& r)
    {
      std::vector<char> sink(STEP);
      std::uint64_t n = 0;
      for (std::size_t got; (got = r.read(sink.data(), sink.size())) > 0;) n += got;
      return n;
    }

    /// The content does not fit in memory: @p bytes of it, or more when @p more.
    [[noreturn]] void tooLarge(const std::string& path, std::uint64_t bytes, bool more = false)
    {
      throw Exception::BaseException(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "GzipError",
                                     "Cannot read '" + path + "': its " + std::to_string(bytes) +
                                         (more ? " or more" : "") +
                                         " bytes, decompressed, do not fit in memory. Decompress it first.");
    }
  }

  std::shared_ptr<const MemoryText> readAll(const std::string& path, int* passes)
  {
    // The text is held for the whole run, so it is decompressed once into
    // one buffer that does not move (Pages): memory grows by the
    // uncompressed size and no more. A buffer grown by doubling would hold
    // the old and the new copy at each step, up to three times the size.
    // The space reserved is 16 times the compressed size (mzML and MGF
    // shrink 2 to 6 times under gzip), or the size the trailer states when
    // that is larger; pages are used only as they are written. Text that
    // shrank more than that and whose trailer understates it (several
    // members, 4 GiB and more) is measured to its end and read again into
    // space of that size: twice the decompression, the first space given
    // back before the second is used.
    if (passes) *passes = 1;
    std::uint64_t file_size = 0;
    const std::uint64_t hint = sizeHint(path, file_size);
    constexpr std::uint64_t RATIO = 16;
    const std::uint64_t want = std::max(hint, RATIO * file_size) + 1;  // + 1: the end is seen without overflow
    std::uint64_t total = 0;
    {
      Reader r(path);
      std::unique_ptr<Pages> pages;
      // The space wanted, or, when the system does not give that much
      // address space (a limit on it), the size the trailer states.
      for (const std::uint64_t cap : {want, hint > 0 && hint + 1 < want ? hint + 1 : 0})
      {
        if (cap == 0 || cap > std::numeric_limits<std::size_t>::max()) continue;
        try
        {
          pages = std::make_unique<Pages>(static_cast<std::size_t>(cap));
          break;
        }
        catch (const std::bad_alloc&)
        {
          // neither: measured below
        }
      }
      std::size_t have = 0;
      try
      {
        if (pages && readInto(r, *pages, have))
        {
          pages->trim(have);
          return std::make_shared<const PagedText>(std::move(pages), have);
        }
      }
      catch (const std::bad_alloc&)
      {
        tooLarge(path, have, true);  // Windows: the pages written so far could not be committed
      }
      total = have + measureRest(r);
    }  // the first space is given back here, before the second is taken
    if (passes) *passes = 2;
    if (total >= std::numeric_limits<std::size_t>::max()) tooLarge(path, total);
    std::unique_ptr<Pages> pages;
    try
    {
      pages = std::make_unique<Pages>(static_cast<std::size_t>(total) + 1);
    }
    catch (const std::bad_alloc&)
    {
      tooLarge(path, total);
    }
    Reader r(path);
    std::size_t have = 0;
    try
    {
      if (!readInto(r, *pages, have) || have != total)
        throw Exception::BaseException(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "GzipError",
                                       "Cannot read '" + path + "': the file changed while it was read.");
    }
    catch (const std::bad_alloc&)
    {
      tooLarge(path, total);
    }
    pages->trim(have);
    return std::make_shared<const PagedText>(std::move(pages), have);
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
