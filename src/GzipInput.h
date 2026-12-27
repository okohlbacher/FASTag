// gzip-compressed spectra input (1.24): x.mzML.gz and x.mgf.gz.
//
// STREAMED, NEVER HELD. A gzip file is decompressed through zlib into small
// buffers; neither the whole decompressed text nor a temporary uncompressed
// file is ever made. A gzip stream cannot be entered in the middle, so the
// run first decompresses the file front to back once (Index::build): that
// pass checks every member (CRC and length: a truncated or damaged file fails
// here, before any output is opened) and keeps an ACCESS POINT about every
// span() decompressed bytes -- the compressed position, and the 32 KiB of
// text before it, all a deflate stream needs to go on from there (the method
// of zlib's examples/zran.c). At most MAX_POINTS points are kept (64 MiB of
// windows; the span doubles when a file needs more).
//
// Each reader copy then reads through a Cursor of its own: from the access
// point before the bytes it wants, or on from where it stopped when that is
// closer, decompressing into a ring of the last bytes it read (so a short
// step back is served from there). The readers (IndexedMzMLReader,
// MgfReader, the OpenMS-style mzML reader of src/GzipMzML.h) read the
// decompressed bytes at the offsets a plain file has, by the same code, so
// every output is the plain file's.
//
// Memory: the windows (at most 64 MiB), plus per reader copy a ring, zlib's
// state with its 32 KiB window and a 32 KiB read buffer (a Stream adds a
// 32 KiB buffer). A ring is 1 MiB (Cursor::HISTORY) while the 1 MiB rings in
// use stay within Cursor::HISTORY_BUDGET (32 MiB) in the process, else
// 64 KiB (Cursor::HISTORY_SMALL): the rings take at most 32 MiB plus 64 KiB
// per copy, whatever -threads is. The tagging loop reads forward and gains
// nothing from a larger ring; the MS1 reads of -check_header_charge step back
// up to a MiB and are served from a large one.
//
// -probe_input stops early instead (Index::build with a Consumer): the pass
// ends once the probe has the heads it needs, and the index reaches that far.
//
// LIVE PASS (1.24.x, Index::start). The pass runs on a thread of its own
// while the readers read: a Cursor waits until the pass has decompressed the
// bytes it wants (available()), then copies them from the pass's RECENT
// WINDOW (the last LIVE_WINDOW bytes it decompressed, in slots of LIVE_SLOT)
// when they are still there, and otherwise decompresses them itself from an
// access point, as above. So a reader just behind the pass decompresses
// nothing twice. A Sink sees the text as it comes (the mzML reader finds the
// spectra in it, IndexedMzMLReader::openLive). A Pace may hold the pass back
// while the slot it would overwrite holds text the readers still need, so a
// pass faster than the readers does not run away from them. The checks are
// the same as build()'s; a truncated or damaged file fails the pass, and every
// read that waits for bytes it did not reach then fails with its message.
// Memory: the window (LIVE_WINDOW) on top of the above.
//
// The run is named as the file without ".gz" (plainName), so its outputs
// carry the names and labels the plain file gives. bzip2, zip and the other
// compressions are not read: the run refuses them.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "FileIdentity.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <istream>
#include <limits>
#include <memory>
#include <mutex>
#include <streambuf>
#include <string>
#include <string_view>
#include <vector>

namespace FASTag::Gzip
{
  /**
    @brief Tells whether the file at @p path starts with the gzip magic bytes (1F 8B).
    @param[in] path the file
    @return true for gzip; false otherwise, and when the file cannot be read or is a directory
  */
  bool isGzip(const std::string& path);

  /**
    @brief Tells whether @p path ends in ".gz" (any letter case).
    @param[in] path the file name or path
    @return true when it does
  */
  bool hasGzSuffix(const std::string& path);

  /**
    @brief @p path without a final ".gz" (any letter case): the name a compressed run takes.
    @param[in] path the file name or path
    @return @p path less ".gz"; @p path itself when it has no such suffix
  */
  std::string plainName(const std::string& path);

  /**
    @brief What the compression of a spectra file means for the run and -probe_input.
  */
  struct Verdict
  {
    bool gzip = false;     ///< an mzML or MGF that is gzip-compressed: read through zlib
    std::string refusal;   ///< when not empty, the input is refused with this message (exit ILLEGAL_PARAMETERS)
  };

  /**
    @brief Decides how the spectra file @p path is read, as far as its compression goes.

    For a file that is neither a Bruker run (.d, .d.zip) nor a Thermo .raw
    (the caller has ruled those out):
    - .mzML.gz, .mgf.gz (any letter case): gzip, when the file starts with
      the gzip magic bytes or cannot be opened (the reader then says so);
      otherwise refused (named .gz, but not gzip);
    - a .zip that is an mzPeak archive (@p is_mzpeak): read as mzPeak, not as
      compressed (an mzPeak archive is a zip), as before 1.24;
    - every other .gz, .bz2 or .zip (x.mzpeak.gz, x.mzML.bz2, x.mgf.zip):
      refused, "decompress it first";
    - an .mzML or .mgf without a compression suffix whose content is gzip
      (written by gzip -c under the plain name): gzip;
    - anything else: no verdict (gzip false, no refusal).

    @param[in] path the spectra file
    @param[in] is_mzpeak whether the run reads @p path as an mzPeak archive (by name or content)
    @return the verdict
  */
  Verdict classify(const std::string& path, bool is_mzpeak);

  /**
    @brief Reads a gzip file front to back, decompressed.

    Every member of a multi-member file is read, as gzip -d reads them;
    bytes after the last member that do not start another one are ignored,
    as gzip -d and zlib's gzread ignore them. A stream that ends inside a
    member (a truncated file) and damaged data (a bad CRC, an invalid code)
    are errors.
  */
  class Reader
  {
  public:
    /**
      @brief Opens @p path.
      @param[in] path the gzip file
      @throw OpenMS::Exception::FileNotReadable when it cannot be opened
    */
    explicit Reader(const std::string& path);
    ~Reader();
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    /**
      @brief Up to @p n decompressed bytes into @p dst.
      @param[out] dst where the bytes go
      @param[in] n the most bytes to give
      @return the bytes given; 0 only at the end of the data
      @throw OpenMS::Exception::BaseException for a truncated stream or damaged data; what() names the file and says which
    */
    std::size_t read(char* dst, std::size_t n);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
  };

  /**
    @brief A count that only grows, and the waits for it (1.24.x): the bytes a live pass has
      decompressed, the spectra a scan of them has found.

    One thread advances it; any number wait. A waiter sleeps on one of BUCKETS condition
    variables, chosen by the value it waits for (bucket() values to a bucket), so an advance
    wakes only the waiters it may satisfy, not every one.
  */
  class Progress
  {
  public:
    /// @brief A count of 0, not ended; @p bucket values share a condition variable.
    explicit Progress(std::uint64_t bucket);
    ~Progress();
    Progress(const Progress&) = delete;
    Progress& operator=(const Progress&) = delete;

    /// @brief The count.
    std::uint64_t value() const { return value_.load(); }
    /// @brief Whether end() was called: the count grows no more.
    bool ended() const { return ended_.load(); }
    /// @brief Raises the count to @p v (never lowers it) and wakes the waiters it reaches. One thread only.
    void advance(std::uint64_t v);
    /// @brief The count grows no more: every waiter wakes.
    void end();
    /**
      @brief Waits until the count reaches @p v or the count ended.
      @param[in] v the count to wait for
      @return whether the count reached @p v
    */
    bool wait(std::uint64_t v) const;

  private:
    static constexpr std::size_t BUCKETS = 256;  // slot_() takes the top 8 bits
    struct Bucket
    {
      std::mutex m;
      std::condition_variable cv;
      std::atomic<int> waiters{0};
      /// The smallest count a waiter here waits for (max() when none): the bucket is woken only once the
      /// count reaches it, so a waiter far ahead costs the advancing thread nothing.
      std::atomic<std::uint64_t> first{std::numeric_limits<std::uint64_t>::max()};
    };
    void wake_(std::size_t b, std::uint64_t v) const;
    /// The bucket of value group @p b: hashed (Fibonacci), so waits at a regular stride (the first spectra of
    /// chunks) do not all share a few buckets.
    static std::size_t slot_(std::uint64_t b) { return static_cast<std::size_t>((b * 0x9E3779B97F4A7C15ULL) >> 56); }
    std::uint64_t bucket_;
    std::atomic<std::uint64_t> value_{0};
    std::atomic<bool> ended_{false};
    std::unique_ptr<Bucket[]> buckets_;
  };

  /**
    @brief Holds a live pass back while the readers still need the text it would overwrite (1.24.x).

    The pass asks lowWater() before it overwrites a slot of its recent window: the first
    decompressed offset a reader is still to read from that window (max() when none). It
    overwrites the slot only once that lies past the slot, or once a reader the pace counts
    waits for bytes the pass has not reached (then holding back would only stall that
    reader), or the pass is cancelled. Readers just behind the pass then copy their bytes from
    the window instead of decompressing them again. The pace never changes what is read.
  */
  class Pace
  {
  public:
    virtual ~Pace() = default;
    /// @brief The first decompressed offset the readers still want from the window; max() when none.
    virtual std::uint64_t lowWater() const = 0;
    /// @brief Readers the pace counts that wait for bytes the pass has not reached.
    std::atomic<int> waiting{0};
    /// @brief True while the pass is held back (poke() it when lowWater() moves on).
    std::atomic<bool> held{false};
    /// @brief Wakes a pass held back (call when lowWater() moved on).
    void poke();
    /// @brief Waits up to @p ms milliseconds for poke() (the pass's side).
    void nap(int ms);

  private:
    std::mutex m_;
    std::condition_variable cv_;
    std::uint64_t pokes_ = 0;
  };

  /**
    @brief Where the decompressed content of a gzip file can be entered (access points).

    Built by one pass front to back (build()), or by a live pass that runs while it is read
    (start()); shared by every Cursor. See the file comment.
  */
  class Index
  {
  public:
    /// One access point: decompression can start at @c out from here.
    struct Point
    {
      std::uint64_t out = 0;  ///< the decompressed offset
      std::uint64_t in = 0;   ///< the compressed offset of the first byte not yet used
      int bits = 0;           ///< unused bits of the byte before @c in (0-7)
      std::vector<unsigned char> window;  ///< the text before @c out (up to 32 KiB; empty at a member's start)
    };

    /// The first access point span, in decompressed bytes; it doubles when a file needs more than MAX_POINTS.
    static constexpr std::uint64_t FIRST_SPAN = std::uint64_t{1} << 20;
    /// At most this many access points are kept (64 MiB of windows).
    static constexpr std::size_t MAX_POINTS = 2048;
    /// A Consumer's answer that does not stop the pass.
    static constexpr std::uint64_t NO_CUT = std::numeric_limits<std::uint64_t>::max();
    /**
      @brief Sees the decompressed content of a pass, a piece at a time, in order.

      @p piece starts at decompressed offset @p at. Return NO_CUT to go on, or
      an offset in [@p at, @p at + piece.size()] to end the content there (the
      pass stops; the index reaches that offset).
    */
    using Consumer = std::function<std::uint64_t(std::string_view piece, std::uint64_t at)>;

    /**
      @brief Decompresses the gzip file @p path front to back and keeps its access points.

      Every member is read and checked (CRC, length), as Reader reads them.

      @param[in] path the gzip file
      @param[in] consumer when given, sees the content and may end the pass early (see Consumer)
      @param[in] first_span the first span (tests use a small one to reach MAX_POINTS)
      @return the index
      @throw OpenMS::Exception::FileNotReadable when the file cannot be opened
      @throw OpenMS::Exception::BaseException as Reader::read() for a truncated or damaged stream (only the part
        the pass reads is checked when @p consumer ends it early)
    */
    static std::shared_ptr<const Index> build(const std::string& path, const Consumer& consumer = nullptr,
                                              std::uint64_t first_span = FIRST_SPAN);

    /// @brief Sees the text of a live pass, a piece at a time, in order, on the pass's thread (see start()).
    using Sink = std::function<void(std::string_view piece, std::uint64_t at)>;
    /// @brief Called once on the pass's thread when a live pass ends: @p ok false when it failed or was cancelled.
    using Finished = std::function<void(bool ok)>;
    /// The recent window of a live pass: the last LIVE_WINDOW decompressed bytes, in slots of LIVE_SLOT.
    static constexpr std::size_t LIVE_SLOT = std::size_t{1} << 20;
    static constexpr std::size_t LIVE_WINDOW = std::size_t{32} << 20;

    /**
      @brief Starts the pass of build() on a thread of its own and returns at once (1.24.x).

      The index grows as the pass goes: points, available(), the recent window. Cursors wait
      for the bytes they want (see the file comment). size(), whole() and members() wait
      for the end of the pass.

      @param[in] path the gzip file
      @param[in] sink when given, sees the text as it comes (on the pass's thread)
      @param[in] finished when given, called on the pass's thread once it ended (the readers' last checks).
        It runs after the end is published: wait(), size() and the other waits for the end may return
        before it has run or while it runs; wait for what it sets instead
      @param[in] pace when given, may hold the pass back (see Pace); must outlive the pass
      @param[in] first_span the first span (tests)
      @return the index
      @throw OpenMS::Exception::FileNotReadable when the file cannot be opened (before the thread starts)
    */
    static std::shared_ptr<const Index> start(const std::string& path, Sink sink = nullptr, Finished finished = nullptr,
                                              Pace* pace = nullptr, std::uint64_t first_span = FIRST_SPAN);

    Index();
    ~Index();
    Index(const Index&) = delete;
    Index& operator=(const Index&) = delete;

    const std::string& path() const { return path_; }  ///< the gzip file
    /// @brief The decompressed bytes the index reaches: the whole content, or up to a Consumer's cut. A live
    ///   index: waits for the end of its pass (then what it reached; on a failure, what it reached before it).
    std::uint64_t size() const;
    /// @brief Whether the pass read the content to its end (no Consumer cut it short, no failure). Waits as size().
    bool whole() const;
    std::uint64_t compressedSize() const { return file_size_; }  ///< the gzip file's size
    /// @brief The gzip file the pass opened (src/FileIdentity.h): a cursor that opens another fails to read.
    const FileIdentity& identity() const { return identity_; }
    std::uint64_t span() const { return span_.load(); }  ///< the decompressed bytes between access points
    std::size_t members() const;  ///< gzip members read (waits as size())
    std::size_t pointCount() const;  ///< the access points kept so far
    std::size_t windowBytes() const;  ///< memory the windows take
    /// @brief The last access point at or before decompressed offset @p out (one exists once any byte is available).
    std::shared_ptr<const Point> pointBefore(std::uint64_t out) const;

    /// @brief Whether start() made it.
    bool live() const { return live_ != nullptr; }
    /// @brief Decompressed bytes available now: size() for a built index, what the live pass has reached so far.
    std::uint64_t available() const;
    /// @brief Whether the pass has ended (always for a built index).
    bool ended() const;
    /// @brief When a live pass ended (FASTAG_TIMING); the epoch while it runs and for a built index.
    std::chrono::steady_clock::time_point endedAt() const;
    /// @brief Where a live pass's time went (FASTAG_TIMING): held back by the pace, in the sink.
    struct LiveTimes
    {
      double held = 0, sink = 0;  ///< seconds
      std::uint64_t holds = 0;    ///< times it was held back
    };
    /// @brief Once a live pass ended (zero before, and for a built index).
    LiveTimes liveTimes() const;
    /// @brief Whether the live pass failed (a truncated or damaged file, a read error) or was cancelled.
    bool failed() const;
    /// @brief Why the live pass failed: its exception's what(); empty otherwise.
    std::string error() const;
    /**
      @brief Waits until @p end bytes are available or the pass ended.
      @param[in] end the decompressed offset to wait for
      @param[in] pace counts the wait in @p pace->waiting while it lasts, when given
      @return whether available() reached @p end
    */
    bool waitFor(std::uint64_t end, Pace* pace = nullptr) const;
    /**
      @brief Waits for the end of the pass and rethrows its failure, as build() would have thrown it.
      @throw OpenMS::Exception::FileNotReadable, OpenMS::Exception::BaseException as build()
    */
    void wait() const;
    /// @brief Stops a live pass: it fails, as does every read that waits for bytes it did not reach.
    void cancel() const;
    /**
      @brief Copies @p n bytes at @p offset from the live pass's recent window, when it holds them all.
      @return false when they are not all there (not yet decompressed, or already overwritten): read them
        through a Cursor instead
    */
    bool copyRecent(std::uint64_t offset, char* dst, std::size_t n) const;

  private:
    struct Live;
    struct File;
    /// The pass: build()'s on the caller's thread (@p live null), start()'s on its own.
    void pass_(File& f, const Consumer& consumer, Live* live);

    std::string path_;
    std::uint64_t size_ = 0;
    std::uint64_t file_size_ = 0;
    FileIdentity identity_;
    std::atomic<std::uint64_t> span_{FIRST_SPAN};
    std::size_t members_ = 0;
    bool whole_ = false;
    mutable std::mutex points_m_;  ///< guards points_ while a live pass adds to it
    std::vector<std::shared_ptr<const Point>> points_;
    std::unique_ptr<Live> live_;
  };

  /**
    @brief Reads decompressed bytes at any offset, through an Index.

    One per reader copy (not thread-safe). Decompresses from the access point
    before the bytes, or on from where it stopped when that is closer; the
    last bytes it decompressed are kept in a ring (history()) and served
    again. Bytes just read, up to half the ring, are always still there.
    Over a live index (Index::start) a read first waits until the pass has
    reached its bytes, then copies them from the pass's recent window when
    they are still there (windowHits()).
  */
  class Cursor
  {
  public:
    /// The ring of a cursor made while the large rings in use stay within HISTORY_BUDGET.
    static constexpr std::size_t HISTORY = std::size_t{1} << 20;
    /// The ring of a cursor made when they would not.
    static constexpr std::size_t HISTORY_SMALL = std::size_t{1} << 16;
    /// The most memory the HISTORY rings of all cursors in the process take together.
    static constexpr std::size_t HISTORY_BUDGET = std::size_t{32} << 20;

    /**
      @brief A cursor over @p index's file, opened on its first read.
      @param[in] index the access points
    */
    explicit Cursor(std::shared_ptr<const Index> index);
    ~Cursor();
    Cursor(const Cursor&) = delete;
    Cursor& operator=(const Cursor&) = delete;

    /**
      @brief Exactly @p n decompressed bytes at @p offset into @p dst.
      @param[in] offset the decompressed offset
      @param[out] dst where the bytes go
      @param[in] n the number of bytes
      @return false on an error (error() says which; over a live index whose pass failed, its message) or
        when the bytes run past size()
    */
    bool read(std::uint64_t offset, char* dst, std::size_t n);
    /// @brief Counts this cursor's waits for a live pass in @p pace->waiting (see Pace); null: not counted.
    void setPace(Pace* pace);
    /// @brief Why the last read() failed.
    const std::string& error() const;
    /// @brief The decompressed size the index reaches.
    std::uint64_t size() const;
    /// @brief Decompressed bytes this cursor produced (statistics).
    std::uint64_t inflated() const;
    /// @brief Times it started from an access point (statistics).
    std::uint64_t jumps() const;
    /// @brief Reads served from a live pass's recent window (statistics).
    std::uint64_t windowHits() const;
    /// @brief The size of its ring: HISTORY or HISTORY_SMALL, taken on the first read; 0 before.
    std::size_t history() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
  };

  /// @brief The stream buffer of Stream: a seekable get area over a Cursor.
  class StreamBuf : public std::streambuf
  {
  public:
    /// @brief Reads @p index through a cursor of its own.
    explicit StreamBuf(std::shared_ptr<const Index> index);
    /// @brief Whether a read failed (an error, not the end).
    bool failed() const { return failed_; }

  protected:
    int_type underflow() override;
    std::streamsize xsgetn(char* s, std::streamsize n) override;
    pos_type seekoff(off_type off, std::ios_base::seekdir dir, std::ios_base::openmode which) override;
    pos_type seekpos(pos_type pos, std::ios_base::openmode which) override;

  private:
    Cursor cursor_;
    std::vector<char> buf_;
    std::uint64_t next_ = 0;  ///< the decompressed offset of the byte after egptr()
    bool failed_ = false;
  };

  /// @brief A read-only, seekable std::istream over the decompressed content of a gzip file (an Index).
  class Stream : public std::istream
  {
  public:
    /// @brief Reads @p index through a cursor of its own.
    explicit Stream(std::shared_ptr<const Index> index) : std::istream(nullptr), buf_(std::move(index)) { rdbuf(&buf_); }

  private:
    StreamBuf buf_;
  };

  /**
    @brief The decompressed content of @p path before the first @p stop, read no further than that.

    At most @p max bytes. For a file header (an mzML's head before its
    spectrumList). Never throws: an unreadable file gives "", a damaged one
    what was read before the damage.

    @param[in] path the gzip file
    @param[in] stop the text to stop at (not included)
    @param[in] max the most bytes to return
    @return the bytes before @p stop, or the first @p max bytes when it does not come
  */
  std::string readUntil(const std::string& path, std::string_view stop, std::size_t max);
}
