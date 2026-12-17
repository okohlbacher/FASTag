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
// The run is named as the file without ".gz" (plainName), so its outputs
// carry the names and labels the plain file gives. bzip2, zip and the other
// compressions are not read: the run refuses them.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <istream>
#include <limits>
#include <memory>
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
    @brief Where the decompressed content of a gzip file can be entered (access points).

    Built by one pass front to back (build()); shared, read-only, by every
    Cursor. See the file comment.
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

    const std::string& path() const { return path_; }  ///< the gzip file
    /// @brief The decompressed bytes the index reaches: the whole content, or up to a Consumer's cut.
    std::uint64_t size() const { return size_; }
    /// @brief Whether the pass read the content to its end (no Consumer cut it short).
    bool whole() const { return whole_; }
    std::uint64_t compressedSize() const { return file_size_; }  ///< the gzip file's size
    std::uint64_t span() const { return span_; }  ///< the decompressed bytes between access points
    std::size_t members() const { return members_; }  ///< gzip members read
    const std::vector<Point>& points() const { return points_; }  ///< the access points, ascending
    std::size_t windowBytes() const;  ///< memory the windows take
    /// @brief The last access point at or before decompressed offset @p out.
    const Point& pointBefore(std::uint64_t out) const;

  private:
    std::string path_;
    std::uint64_t size_ = 0;
    std::uint64_t file_size_ = 0;
    std::uint64_t span_ = FIRST_SPAN;
    std::size_t members_ = 0;
    bool whole_ = false;
    std::vector<Point> points_;
  };

  /**
    @brief Reads decompressed bytes at any offset, through an Index.

    One per reader copy (not thread-safe). Decompresses from the access point
    before the bytes, or on from where it stopped when that is closer; the
    last bytes it decompressed are kept in a ring (history()) and served
    again. Bytes just read, up to half the ring, are always still there.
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
      @return false on an error (error() says which) or when the bytes run past size()
    */
    bool read(std::uint64_t offset, char* dst, std::size_t n);
    /// @brief Why the last read() failed.
    const std::string& error() const;
    /// @brief The decompressed size the index reaches.
    std::uint64_t size() const;
    /// @brief Decompressed bytes this cursor produced (statistics).
    std::uint64_t inflated() const;
    /// @brief Times it started from an access point (statistics).
    std::uint64_t jumps() const;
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
