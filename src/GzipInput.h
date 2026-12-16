// gzip-compressed spectra input (1.24): x.mzML.gz and x.mgf.gz.
//
// A gzip stream cannot be read by index, so a compressed run is decompressed
// front to back through zlib (readAll below) into memory, held for the run;
// nothing is written to disk.
// IndexedMzMLReader or MgfReader then reads that text as it reads the plain
// file, by the file's own index (src/MemoryStream.h), so the outputs are the
// plain file's. OpenMS's XML layer, which decompresses gzip as it parses,
// loads a .mzML.gz only with -out_spectra (as a plain mzML is loaded then)
// and when IndexedMzMLReader cannot read the text. The run is named as the
// file without ".gz" (plainName), so its outputs carry the names and labels
// the plain file gives.
//
// bzip2, zip and the other compressions are not read: the run refuses them.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "MemoryStream.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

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
    @brief The whole decompressed content of the gzip file @p path, in memory.

    Memory grows by the uncompressed size and no more: the content is
    written, once, into address space reserved up front (16 times the
    compressed size, or the size the gzip trailer states when that is
    larger), whose pages are used only as they are written; the rest is
    given back. Content that shrank more than 16 times and whose trailer
    understates its size (several members, 4 GiB and more) is decompressed
    twice: measured, then read into space of that size.

    @param[in] path the gzip file
    @param[out] passes when not null: how often the file was decompressed (1 or 2)
    @return the content
    @throw OpenMS::Exception::FileNotReadable when it cannot be opened
    @throw OpenMS::Exception::BaseException as Reader::read(); when the content does not fit in memory; when the file changes between two passes
  */
  std::shared_ptr<const MemoryText> readAll(const std::string& path, int* passes = nullptr);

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
