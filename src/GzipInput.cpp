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
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <limits>
#include <mutex>
#include <shared_mutex>
#include <thread>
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

      /// The file the handle reads (src/FileIdentity.h).
      FileIdentity identity() const
      {
#ifdef _WIN32
        return FileIdentity::ofHandle(h_);
#else
        return FileIdentity::ofDescriptor(fd_);
#endif
      }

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

  /****************************************************************************/
  Progress::Progress(std::uint64_t bucket) : bucket_(std::max<std::uint64_t>(1, bucket)), buckets_(new Bucket[BUCKETS]) {}

  Progress::~Progress() = default;

  void Progress::wake_(std::size_t b, std::uint64_t v) const
  {
    Bucket& k = buckets_[b];
    if (k.waiters.load() == 0 || k.first.load() > v) return;
    std::lock_guard<std::mutex> lock(k.m);
    k.first.store(std::numeric_limits<std::uint64_t>::max());  // the waiters still short register again
    k.cv.notify_all();
  }

  void Progress::advance(std::uint64_t v)
  {
    const std::uint64_t old = value_.load();
    if (v <= old) return;
    value_.store(v);
    // A waiter for w sleeps in bucket slot_((w - 1) / bucket_): those with w in (old, v].
    const std::uint64_t first = old / bucket_, last = (v - 1) / bucket_;
    if (last - first + 1 >= BUCKETS)
    {
      for (std::size_t b = 0; b < BUCKETS; ++b) wake_(b, v);
      return;
    }
    for (std::uint64_t b = first; b <= last; ++b) wake_(slot_(b), v);
  }

  void Progress::end()
  {
    ended_.store(true);
    for (std::size_t b = 0; b < BUCKETS; ++b)
    {
      std::lock_guard<std::mutex> lock(buckets_[b].m);
      buckets_[b].cv.notify_all();
    }
  }

  bool Progress::wait(std::uint64_t v) const
  {
    if (value_.load() >= v) return true;
    if (ended_.load()) return value_.load() >= v;
    Bucket& k = buckets_[slot_((v - 1) / bucket_)];
    std::unique_lock<std::mutex> lock(k.m);
    k.waiters.fetch_add(1);
    // Registered (under the lock) before the count is read: advance() either sees it or was seen.
    for (k.first.store(std::min(k.first.load(), v)); value_.load() < v && !ended_.load();
         k.first.store(std::min(k.first.load(), v)))
      k.cv.wait(lock);
    k.waiters.fetch_sub(1);
    return value_.load() >= v;
  }

  void Pace::poke()
  {
    {
      std::lock_guard<std::mutex> lock(m_);
      ++pokes_;
    }
    cv_.notify_all();
  }

  void Pace::nap(int ms)
  {
    std::unique_lock<std::mutex> lock(m_);
    const std::uint64_t seen = pokes_;
    cv_.wait_for(lock, std::chrono::milliseconds(ms), [&] { return pokes_ != seen; });
  }

  /****************************************************************************/
  struct Index::File : RawFile
  {
  };

  /// A live pass's state (start()).
  struct Index::Live
  {
    static constexpr std::size_t SLOTS = LIVE_WINDOW / LIVE_SLOT;
    static_assert(SLOTS >= 2, "the slot written and the one before it hold a point's window");
    static_assert(LIVE_SLOT >= WINDOW, "a slot holds a point's window");
    /// Not initialised: its pages are only taken as the pass writes them (a small file takes little).
    std::unique_ptr<unsigned char[]> window{new unsigned char[LIVE_WINDOW]};
    /// Slot s holds the text of generation slot_gen[s] (bytes [g * LIVE_SLOT, (g + 1) * LIVE_SLOT)); a
    /// reader copies under the shared lock, the pass takes the exclusive one to give the slot a new generation.
    std::unique_ptr<std::shared_mutex[]> slot_lock = std::make_unique<std::shared_mutex[]>(SLOTS);
    std::unique_ptr<std::uint64_t[]> slot_gen = std::make_unique<std::uint64_t[]>(SLOTS);
    Progress frontier{std::uint64_t{256} << 10};  ///< decompressed bytes so far
    Sink sink;
    Finished finished;
    Pace* pace = nullptr;
    std::atomic<bool> cancel{false};
    std::atomic<int> state{0};  ///< 0 running, 1 ended, 2 failed
    std::chrono::steady_clock::time_point ended_at;  ///< set before state leaves 0
    LiveTimes times;                                 ///< (the pass's thread; read once it ended)
    std::string error;           ///< set before state 2
    std::exception_ptr exc;      ///< set before state 2
    File file;
    std::thread thread;

    Live()
    {
      for (std::size_t s = 0; s < SLOTS; ++s) slot_gen[s] = std::numeric_limits<std::uint64_t>::max();
    }

    /// Before the pass writes generation @p g: its slot's old text goes, once the pace allows.
    void beginSlot(std::uint64_t g)
    {
      const std::size_t s = static_cast<std::size_t>(g % SLOTS);
      const std::uint64_t old = slot_gen[s];  // only this thread writes it
      if (old == g) return;                    // begun already (inflate stopped at a slot's start without output)
      if (pace && old != std::numeric_limits<std::uint64_t>::max())
      {
        const std::uint64_t old_end = (old + 1) * LIVE_SLOT;
        if (!cancel.load() && pace->waiting.load() == 0 && pace->lowWater() < old_end)
        {
          const auto a = std::chrono::steady_clock::now();
          pace->held.store(true);
          while (!cancel.load() && pace->waiting.load() == 0 && pace->lowWater() < old_end) pace->nap(20);
          pace->held.store(false);
          times.held += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
          ++times.holds;
        }
      }
      std::unique_lock<std::shared_mutex> lock(slot_lock[s]);
      slot_gen[s] = g;
    }
  };

  Index::Index() = default;

  Index::~Index()
  {
    if (!live_) return;
    live_->cancel.store(true);
    if (live_->pace) live_->pace->poke();
    if (live_->thread.joinable())
    {
      // The last owner may be the pass's own thread (its finished() callback reads the index).
      if (live_->thread.get_id() == std::this_thread::get_id()) live_->thread.detach();
      else live_->thread.join();
    }
  }

  std::uint64_t Index::size() const
  {
    if (live_) live_->frontier.wait(std::numeric_limits<std::uint64_t>::max());
    return live_ ? live_->frontier.value() : size_;
  }

  bool Index::whole() const
  {
    if (live_) live_->frontier.wait(std::numeric_limits<std::uint64_t>::max());
    return whole_ && (!live_ || live_->state.load() == 1);
  }

  std::size_t Index::members() const
  {
    if (live_) live_->frontier.wait(std::numeric_limits<std::uint64_t>::max());
    return members_;
  }

  std::uint64_t Index::available() const { return live_ ? live_->frontier.value() : size_; }

  bool Index::ended() const { return !live_ || live_->frontier.ended(); }

  Index::LiveTimes Index::liveTimes() const { return live_ && ended() ? live_->times : LiveTimes(); }

  std::chrono::steady_clock::time_point Index::endedAt() const
  {
    return live_ && ended() ? live_->ended_at : std::chrono::steady_clock::time_point();
  }

  bool Index::failed() const { return live_ && live_->state.load() == 2; }

  std::string Index::error() const { return failed() ? live_->error : std::string(); }

  bool Index::waitFor(std::uint64_t end, Pace* pace) const
  {
    if (!live_) return end <= size_;
    if (live_->frontier.value() >= end) return true;
    if (pace) pace->waiting.fetch_add(1);
    if (pace && live_->pace == pace) pace->poke();
    const bool ok = live_->frontier.wait(end);
    if (pace) pace->waiting.fetch_sub(1);
    return ok;
  }

  void Index::wait() const
  {
    if (!live_) return;
    live_->frontier.wait(std::numeric_limits<std::uint64_t>::max());
    if (live_->state.load() == 2 && live_->exc) std::rethrow_exception(live_->exc);
  }

  void Index::cancel() const
  {
    if (!live_) return;
    live_->cancel.store(true);
    if (live_->pace) live_->pace->poke();
  }

  bool Index::copyRecent(std::uint64_t offset, char* dst, std::size_t n) const
  {
    if (!live_ || n == 0) return false;
    const std::uint64_t f = live_->frontier.value();
    if (offset > f || n > f - offset || f - offset > LIVE_WINDOW) return false;
    while (n > 0)
    {
      const std::uint64_t g = offset / LIVE_SLOT;
      const std::size_t s = static_cast<std::size_t>(g % Live::SLOTS);
      const std::size_t within = static_cast<std::size_t>(offset % LIVE_SLOT);
      const std::size_t k = std::min(n, LIVE_SLOT - within);
      std::shared_lock<std::shared_mutex> lock(live_->slot_lock[s]);
      if (live_->slot_gen[s] != g) return false;
      std::memcpy(dst, live_->window.get() + s * LIVE_SLOT + within, k);
      dst += k;
      offset += k;
      n -= k;
    }
    return true;
  }

  std::size_t Index::pointCount() const
  {
    std::lock_guard<std::mutex> lock(points_m_);
    return points_.size();
  }

  std::size_t Index::windowBytes() const
  {
    std::lock_guard<std::mutex> lock(points_m_);
    std::size_t n = 0;
    for (const auto& p : points_) n += p->window.capacity();
    return n;
  }

  std::shared_ptr<const Index::Point> Index::pointBefore(std::uint64_t out) const
  {
    static const auto NONE = std::make_shared<const Point>();
    std::lock_guard<std::mutex> lock(points_m_);
    if (points_.empty()) return NONE;
    // The last point whose out is <= out.
    auto it = std::upper_bound(points_.begin(), points_.end(), out,
                               [](std::uint64_t v, const std::shared_ptr<const Point>& p) { return v < p->out; });
    return it == points_.begin() ? points_.front() : *(it - 1);
  }

  std::shared_ptr<const Index> Index::build(const std::string& path, const Consumer& consumer, std::uint64_t first_span)
  {
    auto ix = std::make_shared<Index>();
    ix->path_ = path;
    ix->span_ = std::max<std::uint64_t>(1, first_span);
    File f;
    if (!f.open(path)) throw Exception::FileNotReadable(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path);
    ix->file_size_ = f.size();
    ix->identity_ = f.identity();
    ix->pass_(f, consumer, nullptr);
    return ix;
  }

  std::shared_ptr<const Index> Index::start(const std::string& path, Sink sink, Finished finished, Pace* pace,
                                            std::uint64_t first_span)
  {
    auto ix = std::make_shared<Index>();
    ix->path_ = path;
    ix->span_ = std::max<std::uint64_t>(1, first_span);
    ix->live_ = std::make_unique<Live>();
    Live& lv = *ix->live_;
    if (!lv.file.open(path)) throw Exception::FileNotReadable(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION, path);
    ix->file_size_ = lv.file.size();
    ix->identity_ = lv.file.identity();
    lv.sink = std::move(sink);
    lv.finished = std::move(finished);
    lv.pace = pace;
    Index* raw = ix.get();
    lv.thread = std::thread([raw] {
      Live& l = *raw->live_;
      bool ok = false;
      try
      {
        raw->pass_(l.file, nullptr, &l);
        ok = true;
      }
      catch (const Exception::BaseException& e)
      {
        l.error = e.what();
        l.exc = std::current_exception();
      }
      catch (const std::exception& e)
      {
        l.error = std::string("Cannot read '") + raw->path_ + "': " + e.what() + ".";
        l.exc = std::make_exception_ptr(Exception::BaseException(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                                                 "GzipError", l.error));
      }
      l.ended_at = std::chrono::steady_clock::now();
      l.state.store(ok ? 1 : 2);
      l.frontier.end();
      // Moved out first: the callback may drop the last owner of the index, which then goes with it.
      Finished fin = std::move(l.finished);
      if (fin)
      {
        try
        {
          fin(ok);
        }
        catch (...)
        {
        }
      }
    });
    return ix;
  }

  void Index::pass_(File& f, const Consumer& consumer, Live* live)
  {
    const std::string& path = path_;
    z_stream zs{};
    // 16 + MAX_WBITS: a gzip header and trailer, the CRC and length checked.
    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) gzipError(path, "zlib could not be initialised");
    InflateGuard guard{zs};
    std::vector<unsigned char> in(std::size_t{1} << 18);
    // The output, kept for the window of the next access point: a ring of
    // the last ring_size bytes (at least deflate's window). A live pass
    // writes into its recent window (LIVE_WINDOW), a slot (LIVE_SLOT) at a
    // time; build() into a ring of its own.
    constexpr std::size_t RING = std::size_t{1} << 18;
    static_assert(RING >= WINDOW, "the ring holds a window");
    std::vector<unsigned char> own_ring;
    unsigned char* ring = nullptr;
    std::size_t ring_size = 0, step = 0;
    if (live)
    {
      ring = live->window.get();
      ring_size = LIVE_WINDOW;
      step = LIVE_SLOT;
    }
    else
    {
      own_ring.resize(RING);
      ring = own_ring.data();
      ring_size = step = RING;
    }
    std::uint64_t file_pos = 0;    // the next file byte to read
    bool in_eof = false;
    std::uint64_t total = 0;       // decompressed bytes so far
    std::uint64_t member_beg = 0;  // where the current member's text begins (its window starts empty)
    std::uint64_t last_point = 0;
    bool any_point = false;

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
      auto p = std::make_shared<Point>();
      p->out = total;
      p->in = file_pos - zs.avail_in;
      p->bits = zs.data_type & 7;
      const std::size_t dict = static_cast<std::size_t>(std::min<std::uint64_t>(WINDOW, total - member_beg));
      p->window.resize(dict);
      // The last dict bytes of output, which end at total in the ring.
      const std::size_t end = static_cast<std::size_t>(total % ring_size);
      const std::size_t first = dict <= end ? dict : end;  // the part just before end
      const std::size_t wrapped = dict - first;             // the part at the ring's end
      if (wrapped > 0) std::memcpy(p->window.data(), ring + ring_size - wrapped, wrapped);
      if (first > 0) std::memcpy(p->window.data() + wrapped, ring + end - first, first);
      last_point = total;
      any_point = true;
      std::lock_guard<std::mutex> lock(points_m_);
      points_.push_back(std::move(p));
      if (points_.size() > MAX_POINTS)
      {
        // Too many: twice the span, every point at least that far from the one kept before it.
        const std::uint64_t span = span_.load() * 2;
        span_.store(span);
        std::vector<std::shared_ptr<const Point>> kept;
        kept.reserve(points_.size() / 2 + 1);
        for (auto& q : points_)
          if (kept.empty() || q->out - kept.back()->out >= span) kept.push_back(std::move(q));
        points_ = std::move(kept);
        last_point = points_.back()->out;
      }
    };

    bool done = false;
    while (!done)
    {
      if (live && live->cancel.load()) gzipError(path, "the read was stopped");
      if (!fill(0)) gzipError(path, TRUNCATED);
      const std::size_t w = static_cast<std::size_t>(total % ring_size);
      if (live && total % step == 0) live->beginSlot(total / step);
      zs.next_out = ring + w;
      zs.avail_out = static_cast<uInt>(std::min(ring_size - w, step - static_cast<std::size_t>(total % step)));
      const uInt before = zs.avail_out;
      // Z_BLOCK: inflate stops at the end of a header and of every deflate
      // block, the places a point can be (zran.c).
      const int rc = inflate(&zs, Z_BLOCK);
      const std::size_t produced = before - zs.avail_out;
      if (produced > 0)
      {
        const std::string_view piece(reinterpret_cast<const char*>(ring + w), produced);
        if (consumer)
        {
          const std::uint64_t cut = consumer(piece, total);
          if (cut != NO_CUT)
          {
            size_ = std::min(cut, total + produced);
            members_ = members_ + 1;
            return;
          }
        }
        const std::uint64_t piece_at = total;
        total += produced;
        // Readers first, then the sink: what a sink publishes (a spectrum) is then readable.
        if (live) live->frontier.advance(total);
        if (live && live->sink)
        {
          const auto a = std::chrono::steady_clock::now();
          live->sink(piece, piece_at);
          live->times.sink += std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
        }
      }
      if (rc == Z_STREAM_END)
      {
        // A member ends. Another may follow (gzip -d reads them all); bytes
        // that start no member are ignored, as gzip -d and gzread ignore them.
        ++members_;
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
      if ((zs.data_type & 0xc0) == 0x80 && (!any_point || total - last_point >= span_.load())) add_point();
    }
    size_ = total;
    whole_ = true;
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
    std::uint64_t inflated = 0, jumps = 0, window_hits = 0;
    Pace* pace = nullptr;  ///< counts this cursor's waits for a live pass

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
      // (a live index: the point is held by the caller's shared_ptr while this reads its window)
      if (!opened)
      {
        if (!file.open(ix->path())) return fail("the gzip file could not be opened");
        // Another file renamed onto the path, or this one written to, since the pass opened it:
        // the access points would decompress it at the first file's offsets.
        if (file.size() != ix->compressedSize() ||
            (ix->identity().known && !file.identity().sameAs(ix->identity())))
          return fail("the gzip file changed after it was indexed");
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
        if (pos >= ix->available()) return true;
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
  std::uint64_t Cursor::windowHits() const { return impl_->window_hits; }
  std::size_t Cursor::history() const { return impl_->hist; }
  void Cursor::setPace(Pace* pace) { impl_->pace = pace; }

  bool Cursor::read(std::uint64_t offset, char* dst, std::size_t n)
  {
    Impl& s = *impl_;
    const Index& ix = *s.ix;
    if (ix.live())
    {
      // A live pass: wait until it reached the bytes, then take them from its recent window if it still has them.
      if (offset > std::numeric_limits<std::uint64_t>::max() - n || !ix.waitFor(offset + n, s.pace))
      {
        s.error = ix.failed() ? ix.error() : std::string("a short read (end of file)");
        return false;
      }
      if (ix.copyRecent(offset, dst, n))
      {
        ++s.window_hits;
        return true;
      }
    }
    const std::uint64_t size = ix.available();
    if (offset > size || n > size - offset)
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
        const auto p = ix.pointBefore(offset);
        if (!s.jump(*p)) return false;
        decided = true;
        continue;
      }
      if (!s.active)
      {
        const auto p = ix.pointBefore(offset);
        if (!s.jump(*p)) return false;
        decided = true;
        continue;
      }
      if (!decided)
      {
        // On from here, unless an access point lies between here and there.
        decided = true;
        const auto p = ix.pointBefore(offset);
        if (p->out > s.pos)
        {
          if (!s.jump(*p)) return false;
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
