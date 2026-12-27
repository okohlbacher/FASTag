// The peaks and native id of one mzML <spectrum> element, decoded without
// building an XML tree.
//
// WHY THIS EXISTS: OpenMS's MzMLSpectrumDecoder::domParseSpectrum builds a
// libxml2 document per spectrum (hundreds of node and string allocations),
// copies each base64 text into a new string, and inflates every zlib array
// through a fresh inflate state (a 32 KB window allocated and freed per
// array). That is most of FASTag's read cost, and on Windows the allocations
// also contend between threads. This decoder reads the same bytes with a
// small scanner and keeps its base64, inflate and output buffers between
// calls, so a reader that decodes many spectra allocates nothing large after
// the first ones (the returned spectrum's peak vector aside).
//
// SCOPE: exactly what domParseSpectrum fills for the spectra FASTag reads:
// the <spectrum> id and the peaks of one "m/z array" and one "intensity
// array", 32- or 64-bit float, uncompressed, zlib, or MS-Numpress (linear,
// pic, slof; with or without zlib; decoded by OpenMS's own MSNumpress
// functions), and any further array that is a non-standard one named by its
// value (MS:1000786, e.g. the "Ion Mobility" array of timsTOF conversions)
// of the same encodings, which becomes the float data array OpenMS builds.
// decode() returns false, and leaves the spectrum untouched, for ANYTHING
// else -- zstd, integer or string arrays, further arrays named by another
// term (CV ion mobility arrays, ...), a Numpress array without a float type,
// unknown or unit-carrying cvParams, userParams or other elements among the arrays,
// param group refs, CDATA, entities in the values it uses, malformed base64,
// a broken zlib or Numpress stream, a decoded length that differs from
// defaultArrayLength (for Numpress arrays too, where OpenMS itself does not
// compare), or a failed allocation -- and the caller uses
// domParseSpectrum, which then also prints or throws whatever OpenMS prints
// or throws for that input.
//
// WELL-FORMEDNESS: OpenMS parses the element with libxml2 in non-recovering
// mode and throws on any fatal error before the root ends, so the run fails.
// To fail the same way, decode() checks the WHOLE element, the metadata it
// does not use included, and declines (so OpenMS throws) on: start and end
// tags that do not match, attributes without whitespace between them or
// given twice, '<' or an unknown entity or character reference in text or
// values, "]]>" in text, invalid UTF-8 or characters XML does not allow, and
// a binaryDataArrayList that is not closed before </spectrum>. Valid XML it
// does not handle (comments among the arrays, namespace prefixes, processing
// instructions) is declined too, and OpenMS reads it as before.
//
// The accepted subset is the one where both paths give the same spectrum
// bit for bit; indexed_mzml_test checks that spectrum by spectrum, malformed
// spectra and an inflated defaultArrayLength included.
//
// MEMORY: defaultArrayLength is the file's claim and sizes nothing up
// front: the first inflate buffer follows the compressed size and grows by
// doubling, and inflating stops (declined) once the output passes the
// claimed length (for Numpress, the most bytes that many values can take).
//
// One instance per thread: the buffers are reused, not shared.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <OpenMS/KERNEL/MSSpectrum.h>

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace FASTag
{
  /**
    @brief Decodes the peaks and native id of one mzML <spectrum> element without building an XML tree.

    Accepts only the subset described in the file comment, where the result
    equals OpenMS's MzMLSpectrumDecoder::domParseSpectrum bit for bit; the
    caller falls back to domParseSpectrum otherwise. Buffers are reused
    between calls; use one instance per thread.
  */
  class MzMLDirectDecoder
  {
  public:
    /// @brief Creates a decoder with empty reusable buffers.
    MzMLDirectDecoder();
    /// @brief Releases the reusable buffers.
    ~MzMLDirectDecoder();
    MzMLDirectDecoder(const MzMLDirectDecoder&) = delete;
    MzMLDirectDecoder& operator=(const MzMLDirectDecoder&) = delete;

    /**
      @brief Decodes one <spectrum> element into a spectrum, as domParseSpectrum does.

      Bytes after the element's end tag are ignored.

      @param[in] xml Text starting with the <spectrum> element.
      @param[in,out] spec Receives the peaks (appended), the native id and any
        float data array; unchanged when false is returned.
      @return False when the element is outside the supported subset (see the
        file comment); true otherwise.
    */
    bool decode(std::string_view xml, OpenMS::MSSpectrum& spec);

    /**
      @brief Whether the direct decoder is disabled by the environment.

      Every spectrum then goes through OpenMS, for comparison runs.

      @return True when FASTAG_OPENMS_DECODER is set (to anything but "0").
    */
    static bool disabledByEnvironment();

    /**
      @brief The intensities alone of one <spectrum> element, as decode() would give them (-qc_out's ion
      current, 1.18): the same checks of the element, its arrays and encodings, but the m/z array and any
      further array are not decoded (most of an MS1's bytes in a profile run).

      Accepts exactly the elements decode() accepts, except that a damaged m/z or further array is not
      noticed (decode() declines it, and OpenMS would refuse the spectrum).

      @param[in] xml Text starting with the <spectrum> element.
      @param[out] out The intensities, in peak order, as Peak1D stores them (float); unchanged when false.
      @return False when the element is outside the supported subset.
    */
    bool intensities(std::string_view xml, std::vector<float>& out);

  private:
    bool decode_(std::string_view xml, OpenMS::MSSpectrum& spec, std::vector<float>* only_intensities = nullptr);
    struct Impl;
    std::unique_ptr<Impl> impl_;
  };
}
