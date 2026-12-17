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
#  include <cerrno>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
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
    /// deflate's window: the most a back-reference reaches.
    constexpr std::size_t WINDOW = std::size_t{1} << 15;

    /// A file read at explicit offsets (pread, or ReadFile with an offset), by
    /// the index pass and by each cursor through a handle of its own.
    class RawFile
    {
    public:
      RawFile() = default;
      RawFile(const RawFile&) = delete;
      RawFile& operator=(const RawFile&) = delete;
      ~RawFile()
      {
#ifdef _WIN32
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
#else
        if (fd_ >= 0) ::close(fd_);
#endif
      }

      bool open(const std::string& path)
      {
#ifdef _WIN32
        // CreateFileA, as std::ifstream opens a narrow path: under FASTag's UTF-8 code page manifest both take UTF-8.
        h_ = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h_ == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz{};
        if (!GetFileSizeEx(h_, &sz)) return false;
        size_ = static_cast<std::uint64_t>(sz.QuadPart);
        return true;
#else
        fd_ = ::open(path.c_str(), O_RDONLY);
        if (fd_ < 0) return false;
        struct stat st{};
        if (::fstat(fd_, &st) != 0 || S_ISDIR(st.st_mode)) return false;
        size_ = static_cast<std::uint64_t>(st.st_size);
        return true;
#endif
      }

      std::uint64_t size() const { return size_; }

      /// Up to @p n bytes at @p offset; the number read (0 at the end), or -1 on an error.
      long long readAt(std::uint64_t offset, unsigned char* dst, std::size_t n)
      {
        n = std::min<std::size_t>(n, std::size_t{1} << 30);
#ifdef _WIN32
        OVERLAPPED ov{};
        ov.Offset = static_cast<DWORD>(offset & 0xffffffffu);
        ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
        DWORD got = 0;
        if (!ReadFile(h_, dst, static_cast<DWORD>(n), &got, &ov))
          return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
        return static_cast<long long>(got);
#else
        while (true)
        {
          const ssize_t got = ::pread(fd_, dst, n, static_cast<off_t>(offset));
          if (got < 0 && errno == EINTR) continue;
          return got < 0 ? -1 : static_cast<long long>(got);
        }
#endif
      }

    private:
#ifdef _WIN32
      HANDLE h_ = INVALID_HANDLE_VALUE;
#else
      int fd_ = -1;
#endif
      std::uint64_t size_ = 0;
    };

    [[noreturn]] void gzipError(const std::string& path, const std::string& why)
    {
      throw Exception::BaseException(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, "GzipError",
                                     "Cannot read '" + path + "': " + why + ".");
    }

    const char* const TRUNCATED = "the gzip stream ends early: the file is truncated (an incomplete download or copy?)";

    std::string damaged(const z_stream& zs, int rc)
    {
      return std::string("the gzip data are damaged (zlib: ") + (zs.msg ? zs.msg : "error " + std::to_string(rc)) + ")";
    }

    /// Closes a zlib inflate state on every way out.
    struct InflateGuard
    {
      z_stream& zs;
      ~InflateGuard() { inflateEnd(&zs); }
    };
  }

  std::size_t Index::windowBytes() const
  {
    std::size_t n = 0;
    for (const Point& p : points_) n += p.window.capacity();
    return n;
  }

  const Index::Point& Index::pointBefore(std::uint64_t out) const
  {
    static const Point NONE;
    if (points_.empty()) return NONE;
    // The last point whose out is <= out.
    auto it = std::upper_bound(points_.begin(), points_.end(), out,
                               [](std::uint64_t v, const Point& p) { return v < p.out; });
    return it == points_.begin() ? points_.front() : *(it - 1);
  }

  std::shared_ptr<const Index> Index::build(const std::string& path, const Consumer& consumer, std::uint64_t first_span)
  {
    auto ix = std::make_shared<Index>();
    ix->path_ = path;
    ix->span_ = std::max<std::uint64_t>(1, first_span);
    RawFile f;
    if (!f.open(path)) throw Exception::FileNotReadable(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path);
    ix->file_size_ = f.size();

    z_stream zs{};
    // 16 + MAX_WBITS: a gzip header and trailer, the CRC and length checked.
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) gzipError(path, "zlib could not be initialised");
    InflateGuard guard{zs};
    std::vector<unsigned char> in(std::size_t{1} << 18);
    // The output, kept only for the window of the next access point: a ring
    // of the last RING bytes (at least deflate's window).
    constexpr std::size_t RING = std::size_t{1} << 18;
    static_assert(RING >= WINDOW, "the ring holds a window");
    std::vector<unsigned char> ring(RING);
    std::uint64_t file_pos = 0;    // the next file byte to read
    bool in_eof = false;
    std::uint64_t total = 0;       // decompressed bytes so far
    std::uint64_t member_beg = 0;  // where the current member's text begins (its window starts empty)
    std::uint64_t last_point = 0;

    // More input when none is left; false at the end of the file.
    const auto fill = [&](std::size_t keep) -> bool {
      if (zs.avail_in > keep) return true;
      if (in_eof) return zs.avail_in > 0;
      // What is left (fewer than keep + 1 bytes) moves to the front.
      const std::size_t have = zs.avail_in;
      if (have > 0) std::memmove(in.data(), zs.next_in, have);
      const long long got = f.readAt(file_pos, in.data() + have, in.size() - have);
      if (got < 0) gzipError(path, "the file could not be read");
      if (got == 0) in_eof = true;
      file_pos += static_cast<std::uint64_t>(std::max(0LL, got));
      zs.next_in = in.data();
      zs.avail_in = static_cast<uInt>(have + static_cast<std::size_t>(std::max(0LL, got)));
      return zs.avail_in > keep;
    };
    const auto add_point = [&]() {
      Point p;
      p.out = total;
      p.in = file_pos - zs.avail_in;
      p.bits = zs.data_type & 7;
      const std::size_t dict = static_cast<std::size_t>(std::min<std::uint64_t>(WINDOW, total - member_beg));
      p.window.resize(dict);
      // The last dict bytes of output, which end at total in the ring.
      const std::size_t end = static_cast<std::size_t>(total % RING);
      const std::size_t first = dict <= end ? dict : end;  // the part just before end
      const std::size_t wrapped = dict - first;             // the part at the ring's end
      if (wrapped > 0) std::memcpy(p.window.data(), ring.data() + RING - wrapped, wrapped);
      if (first > 0) std::memcpy(p.window.data() + wrapped, ring.data() + end - first, first);
      ix->points_.push_back(std::move(p));
      last_point = total;
      if (ix->points_.size() > MAX_POINTS)
      {
        // Too many: twice the span, every point at least that far from the one kept before it.
        ix->span_ *= 2;
        std::vector<Point> kept;
        kept.reserve(ix->points_.size() / 2 + 1);
        for (Point& q : ix->points_)
          if (kept.empty() || q.out - kept.back().out >= ix->span_) kept.push_back(std::move(q));
        ix->points_ = std::move(kept);
        last_point = ix->points_.back().out;
      }
    };

    bool done = false;
    while (!done)
    {
      if (!fill(0)) gzipError(path, TRUNCATED);
      const std::size_t w = static_cast<std::size_t>(total % RING);
      zs.next_out = ring.data() + w;
      zs.avail_out = static_cast<uInt>(RING - w);
      const uInt before = zs.avail_out;
      // Z_BLOCK: inflate stops at the end of a header and of every deflate
      // block, the places a point can be (zran.c).
      const int rc = inflate(&zs, Z_BLOCK);
      const std::size_t produced = before - zs.avail_out;
      if (produced > 0)
      {
        if (consumer)
        {
          const std::uint64_t cut =
              consumer(std::string_view(reinterpret_cast<const char*>(ring.data() + w), produced), total);
          if (cut != NO_CUT)
          {
            ix->size_ = std::min(cut, total + produced);
            ix->members_ = ix->members_ + 1;
            return ix;
          }
        }
        total += produced;
      }
      if (rc == Z_STREAM_END)
      {
        // A member ends. Another may follow (gzip -d reads them all); bytes
        // that start no member are ignored, as gzip -d and gzread ignore them.
        ++ix->members_;
        fill(1);
        if (zs.avail_in >= 2 && zs.next_in[0] == 0x1F && zs.next_in[1] == 0x8B)
        {
          if (inflateReset(&zs) != Z_OK) gzipError(path, "zlib could not be reset");
          member_beg = total;
          continue;
        }
        done = true;
        break;
      }
      if (rc == Z_BUF_ERROR) continue;  // no progress without more input: fill() brings it, or reports the end
      if (rc != Z_OK) gzipError(path, damaged(zs, rc));
      // At the end of a header or of a block that is not the member's last.
      if ((zs.data_type & 0xc0) == 0x80 && (ix->points_.empty() || total - last_point >= ix->span_)) add_point();
    }
    ix->size_ = total;
    ix->whole_ = true;
    return ix;
  }

  /****************************************************************************/
  namespace
  {
    /// The bytes of Cursor::HISTORY rings in use in the process (at most Cursor::HISTORY_BUDGET).
    std::atomic<std::size_t> large_rings{0};
  }

  struct Cursor::Impl
  {
    std::shared_ptr<const Index> ix;
    RawFile file;
    bool opened = false;
    z_stream zs{};
    bool zs_ready = false;
    std::vector<unsigned char> in = std::vector<unsigned char>(std::size_t{1} << 15);
    std::uint64_t in_pos = 0;  ///< the file offset of the next byte to load
    std::vector<char> ring;    ///< the last hist bytes decompressed (made on first use)
    std::size_t hist = 0;      ///< the ring's size: HISTORY or HISTORY_SMALL; 0 before it is made
    std::uint64_t pos = 0;     ///< the decompressed offset of the next byte the stream gives
    std::uint64_t have = 0;    ///< bytes before pos held in the ring
    bool active = false;       ///< zs is decompressing at pos
    std::string error;
    std::uint64_t inflated = 0, jumps = 0;

    ~Impl()
    {
      if (zs_ready) inflateEnd(&zs);
      if (hist == HISTORY) large_rings.fetch_sub(HISTORY, std::memory_order_relaxed);
    }

    /// The ring: HISTORY bytes while the large rings in use stay within HISTORY_BUDGET, else HISTORY_SMALL.
    void makeRing()
    {
      hist = HISTORY_SMALL;
      std::size_t used = large_rings.load(std::memory_order_relaxed);
      while (used + HISTORY <= HISTORY_BUDGET)
        if (large_rings.compare_exchange_weak(used, used + HISTORY, std::memory_order_relaxed))
        {
          hist = HISTORY;
          break;
        }
      ring.resize(hist);
    }

    bool fail(const std::string& why)
    {
      error = why;
      active = false;  // the next read starts from an access point
      return false;
    }

    /// More compressed bytes when none are left; false at the end of the file or on an error.
    bool load()
    {
      if (zs.avail_in > 0) return true;
      const long long got = file.readAt(in_pos, in.data(), in.size());
      if (got < 0) return fail("a read error in the gzip file");
      if (got == 0) return fail(TRUNCATED);
      in_pos += static_cast<std::uint64_t>(got);
      zs.next_in = in.data();
      zs.avail_in = static_cast<uInt>(got);
      return true;
    }

    /// Starts decompressing at access point @p p.
    bool jump(const Index::Point& p)
    {
      if (!opened)
      {
        if (!file.open(ix->path())) return fail("the gzip file could not be opened");
        if (file.size() != ix->compressedSize()) return fail("the gzip file changed after it was indexed");
        opened = true;
      }
      if (ring.empty()) makeRing();
      if (!zs_ready)
      {
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) return fail("zlib could not be initialised");
        zs_ready = true;
      }
      else if (inflateReset2(&zs, -MAX_WBITS) != Z_OK) return fail("zlib could not be reset");
      zs.avail_in = 0;
      zs.next_in = in.data();
      in_pos = p.in;
      if (p.bits > 0)
      {
        unsigned char b = 0;
        if (file.readAt(p.in - 1, &b, 1) != 1) return fail("a read error in the gzip file");
        if (inflatePrime(&zs, p.bits, b >> (8 - p.bits)) != Z_OK) return fail("zlib could not be primed");
      }
      if (!p.window.empty() &&
          inflateSetDictionary(&zs, p.window.data(), static_cast<uInt>(p.window.size())) != Z_OK)
        return fail("zlib took no window");
      // The window is the text just before the point: history to serve.
      const std::size_t dict = p.window.size();
      for (std::size_t j = 0; j < dict; ++j)
        ring[static_cast<std::size_t>((p.out - dict + j) % hist)] = static_cast<char>(p.window[j]);
      pos = p.out;
      have = dict;
      active = true;
      ++jumps;
      return true;
    }

    /// Skips @p k compressed bytes (a member's trailer).
    bool skip(std::size_t k)
    {
      while (k > 0)
      {
        if (!load()) return false;
        const std::size_t s = std::min<std::size_t>(k, zs.avail_in);
        zs.next_in += s;
        zs.avail_in -= static_cast<uInt>(s);
        k -= s;
      }
      return true;
    }

    /// Decompresses the next bytes into the ring: at most half of it, so
    /// the bytes a read of up to half the ring just took are still held.
    bool produce()
    {
      if (!load()) return false;
      const std::size_t w = static_cast<std::size_t>(pos % hist);
      zs.next_out = reinterpret_cast<Bytef*>(ring.data() + w);
      zs.avail_out = static_cast<uInt>(std::min(hist - w, hist / 2));
      const uInt before = zs.avail_out;
      const int rc = inflate(&zs, Z_NO_FLUSH);
      const std::size_t produced = before - zs.avail_out;
      pos += produced;
      have = std::min<std::uint64_t>(hist, have + produced);
      inflated += produced;
      if (rc == Z_STREAM_END)
      {
        // A member's deflate data end (the pass found more text after them,
        // or the reader would not ask): its trailer, then the next member's
        // header, which gzip mode reads and Z_BLOCK stops after.
        if (pos >= ix->size()) return true;
        if (!skip(8)) return false;
        if (inflateReset2(&zs, 16 + MAX_WBITS) != Z_OK) return fail("zlib could not be reset");
        char discard[64];
        int hr = Z_OK;
        do
        {
          if (!load()) return false;
          zs.next_out = reinterpret_cast<Bytef*>(discard);
          zs.avail_out = sizeof discard;
          hr = inflate(&zs, Z_BLOCK);
        } while ((hr == Z_OK || hr == Z_BUF_ERROR) && (zs.data_type & 0x80) == 0);
        if (hr != Z_OK && hr != Z_BUF_ERROR) return fail(damaged(zs, hr));
        if (inflateReset2(&zs, -MAX_WBITS) != Z_OK) return fail("zlib could not be reset");
        return true;
      }
      if (rc == Z_BUF_ERROR || rc == Z_OK) return true;  // more input next time (load reports its end)
      return fail(damaged(zs, rc));
    }
  };

  Cursor::Cursor(std::shared_ptr<const Index> index) : impl_(std::make_unique<Impl>())
  {
    impl_->ix = std::move(index);
  }

  Cursor::~Cursor() = default;

  const std::string& Cursor::error() const { return impl_->error; }
  std::uint64_t Cursor::size() const { return impl_->ix->size(); }
  std::uint64_t Cursor::inflated() const { return impl_->inflated; }
  std::uint64_t Cursor::jumps() const { return impl_->jumps; }
  std::size_t Cursor::history() const { return impl_->hist; }

  bool Cursor::read(std::uint64_t offset, char* dst, std::size_t n)
  {
    Impl& s = *impl_;
    if (offset > s.ix->size() || n > s.ix->size() - offset)
    {
      s.error = "a short read (end of file)";
      return false;
    }
    bool decided = false;  // forward or from a point: chosen once per read
    while (n > 0)
    {
      if (s.active && offset < s.pos)
      {
        if (s.pos - offset <= s.have)
        {
          // Held in the ring: copied, in up to two pieces.
          const std::size_t k = static_cast<std::size_t>(std::min<std::uint64_t>(n, s.pos - offset));
          const std::size_t r = static_cast<std::size_t>(offset % s.hist);
          const std::size_t a = std::min(k, s.hist - r);
          std::memcpy(dst, s.ring.data() + r, a);
          if (k > a) std::memcpy(dst + a, s.ring.data(), k - a);
          dst += k;
          offset += k;
          n -= k;
          continue;
        }
        if (!s.jump(s.ix->pointBefore(offset))) return false;
        decided = true;
        continue;
      }
      if (!s.active)
      {
        if (!s.jump(s.ix->pointBefore(offset))) return false;
        decided = true;
        continue;
      }
      if (!decided)
      {
        // On from here, unless an access point lies between here and there.
        decided = true;
        const Index::Point& p = s.ix->pointBefore(offset);
        if (p.out > s.pos)
        {
          if (!s.jump(p)) return false;
          continue;
        }
      }
      if (!s.produce()) return false;
    }
    return true;
  }

  /****************************************************************************/
  StreamBuf::StreamBuf(std::shared_ptr<const Index> index) : cursor_(std::move(index)), buf_(std::size_t{1} << 15)
  {
    setg(buf_.data(), buf_.data(), buf_.data());
  }

  StreamBuf::int_type StreamBuf::underflow()
  {
    if (gptr() < egptr()) return traits_type::to_int_type(*gptr());
    const std::uint64_t size = cursor_.size();
    if (next_ >= size) return traits_type::eof();
    const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(buf_.size(), size - next_));
    if (!cursor_.read(next_, buf_.data(), n))
    {
      failed_ = true;
      return traits_type::eof();
    }
    setg(buf_.data(), buf_.data(), buf_.data() + n);
    next_ += n;
    return traits_type::to_int_type(*gptr());
  }

  std::streamsize StreamBuf::xsgetn(char* s, std::streamsize n)
  {
    std::streamsize total = 0;
    while (total < n)
    {
      const std::streamsize avail = egptr() - gptr();
      if (avail > 0)
      {
        const std::streamsize k = std::min(avail, n - total);
        std::memcpy(s + total, gptr(), static_cast<std::size_t>(k));
        gbump(static_cast<int>(k));
        total += k;
        continue;
      }
      const std::uint64_t rest = static_cast<std::uint64_t>(n - total);
      if (rest >= buf_.size())
      {
        // A large read goes straight to the caller's memory.
        const std::uint64_t size = cursor_.size();
        if (next_ >= size) break;
        const std::size_t k = static_cast<std::size_t>(std::min<std::uint64_t>(rest, size - next_));
        if (!cursor_.read(next_, s + total, k))
        {
          failed_ = true;
          break;
        }
        next_ += k;
        total += static_cast<std::streamsize>(k);
        setg(buf_.data(), buf_.data(), buf_.data());
        continue;
      }
      if (traits_type::eq_int_type(underflow(), traits_type::eof())) break;
    }
    return total;
  }

  StreamBuf::pos_type StreamBuf::seekoff(off_type off, std::ios_base::seekdir dir, std::ios_base::openmode which)
  {
    if (!(which & std::ios_base::in)) return pos_type(off_type(-1));
    const auto size = static_cast<off_type>(cursor_.size());
    const auto next = static_cast<off_type>(next_);
    const off_type cur = next - (egptr() - gptr());
    const off_type base = dir == std::ios_base::beg ? 0 : dir == std::ios_base::cur ? cur : size;
    const off_type to = base + off;
    if (to < 0 || to > size) return pos_type(off_type(-1));
    const off_type buf_start = next - (egptr() - eback());
    if (to >= buf_start && to <= next) setg(eback(), eback() + (to - buf_start), egptr());
    else
    {
      setg(buf_.data(), buf_.data(), buf_.data());
      next_ = static_cast<std::uint64_t>(to);
    }
    return pos_type(to);
  }

  StreamBuf::pos_type StreamBuf::seekpos(pos_type pos, std::ios_base::openmode which)
  {
    return seekoff(off_type(pos), std::ios_base::beg, which);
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
