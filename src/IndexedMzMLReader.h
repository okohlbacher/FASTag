// Random access over an indexed mzML that also fills spectrum METADATA.
//
// WHY THIS EXISTS: OpenMS's OnDiscMSExperiment gives random access, but its
// per-spectrum decoder (MzMLSpectrumDecoder::domParseSpectrum) fills the
// binary arrays and native id only -- MS level, retention time and precursors
// are dropped. FASTag needs all three, so OnDiscMSExperiment::openFile has to
// be told to load metadata, and that is a SERIAL Xerces parse of the entire
// file before any tagging starts: 4.0 s of a 9.1 s run on a 1.8 GB file,
// single-threaded and immune to -threads.
//
// This reader removes it: the mzML index gives each spectrum's byte range,
// the bytes are handed to the same public domParseSpectrum for peaks, and the
// three missing fields are read from the same XML the decoder just parsed.
// Nothing is parsed twice and nothing is parsed up front.
//
// SCOPE: peaks, native id, MS level, retention time and precursors -- what
// tagging and -out_spectra consume -- plus the scan windows and a scan-level
// ion mobility (1/K0, drift time or FAIMS CV), which -digest_out reads. Run-level metadata (instrument, source
// files, software) is NOT read, so a run that needs it (-out_spectra) still
// goes through OnDiscMSExperiment.
//
// STEP 0 (1.12) adds, as OpenMS's MzMLHandler (70cebcd144) fills them:
//  - referenceableParamGroups, read once at open from the run header and
//    applied where they are referenced (to every field since 1.16, see
//    below); an element's own cvParam wins;
//  - the spectrum type, MS:1000127 centroid / MS:1000128 profile (UNKNOWN
//    when neither is given);
//  - the possible charge states of a selected ion, MS:1000633;
//  - each precursor's activation: dissociation methods (MS:1002678/1002679
//    supplemental terms as EThcD/ETciD) and activation energy MS:1000509;
//  - the first scan's filter string, MS:1000512, as the meta value
//    "filter string";
//  - the isolation window target, as the precursor meta value "isolation
//    window target m/z" whenever the selected ion moved the precursor m/z
//    away from it (0 when the window has no target, as in OpenMS).
// Not read: collision energy and the other activation meta values, product
// lists. OpenMS keeps the FIRST selected ion of a precursor only; this reader
// keeps one Precursor per selected ion, as before.
//
// Since 1.16 the fields 1.11 already read -- MS level, retention time, scan
// windows and ion mobility, selected-ion m/z, charge and intensity, the
// isolation window target and offsets -- are resolved through
// referenceableParamGroups as well, as OpenMS's MzMLHandler resolves them:
// SCIEX MS Data Converter keeps the MS level only in a group, and before
// 1.16 every spectrum of such a file read as MS1. An element's own cvParam
// still wins, so a file that keeps these fields in its elements reads as in
// 1.11. Of the step-0 fields only the possible charge states reach any
// output: the count in the "carry no precursor charge" log warning (as on
// the OnDiscMSExperiment path already). The spectrum type, activation,
// filter string and target meta value are read by no 1.11 consumer.
// indexed_mzml_test compares the fields against OpenMS.
//
// FIELD MASKS (1.12.2): parsing every step-0 field cost about 6 us per
// spectrum, +12% read time, in a tagging loop that reads only some of them.
// A read now fills the step-0 fields its caller names (Field) and no others;
// what it fills is the same as before. The tagging loop takes
// TAGGING_FIELDS, the acquisition probe PROBE_FIELDS, -ion_series auto's
// scan ACTIVATION_FIELDS; every other caller (-probe_input, -dump_spectrum,
// the serial probes, the tests) all of them. The element searches are also
// bounded to the element they belong to, so a field that is absent no
// longer costs a scan of the rest of the head.
//
// SELECTED-ION M/Z 0, THE ONE DELIBERATE DIFFERENCE FROM MzMLFile: a
// selected-ion m/z (MS:1000744) of 0, below 0 or not finite is read as no
// selected-ion m/z, so the precursor takes the isolation window target as a
// missing MS:1000744 gives it (no target meta value then). OpenMS's
// MzMLHandler keeps the 0, with the target as the meta value. mzpeak-convert
// 0.18 (mzdata) writes 0 for every Bruker precursor without a monoisotopic
// m/z; read as 0, such a spectrum yields no tags. getSpectrum() counts these
// spectra (invalidSelectedMz()); useSelectedIonTarget() does the same for a
// spectrum OpenMS read, so every input path tags them alike.
//
// INDEX OFFSETS IN WHITESPACE: an offset that points into the whitespace
// just before its <spectrum tag (ThermoRawFileParser, by a fixed run; SCIEX
// MS Data Converter, by 9 or 10 bytes) is accepted and the whitespace
// skipped, as such whitespace lies between two spectra.
//
// NO INDEX, OR A STALE ONE: the spectrum offsets are rebuilt by scanning the
// file for <spectrum> start tags, in parallel, and the file is then read the
// same way. A stale index is the common case, not an exotic one: any tool
// that patches an mzML in place (adding precursor values, say) without
// rewriting its index leaves every offset after the first edit pointing
// into the wrong bytes. Refusing such a file would cost a serial full load
// instead, which is much slower on a large run than the parallel rescan.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <OpenMS/KERNEL/MSSpectrum.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace FASTag
{
  namespace Gzip { class Index; }  // access points into a gzip file's content (src/GzipInput.h)

  /**
    @brief Random access over an indexed mzML that also fills spectrum metadata.

    Reads each spectrum's byte range from the mzML index (or from a parallel
    rescan when the index is missing or stale) and parses peaks, native id,
    MS level, retention time, precursors, scan windows and ion mobility from
    it; see the file comment for scope, the step-0 fields and the deliberate
    differences from MzMLFile.
  */
  class IndexedMzMLReader
  {
  public:
    /**
      @brief Opens @p path and reads its index.

      Reads the index, or rebuilds the offsets by scanning the file when it
      has no index or one that does not point at its spectra (see
      indexRebuilt()). Check ok(), and fall back to OnDiscMSExperiment when
      it is false (an unreadable file, or one with no spectrumList).

      The file's identity is pinned at the first open (src/FileIdentity.h):
      the index, a scan and the run header are read by the path, and every
      copy opens the path again.

      @param[in] path Path of the mzML file.
      @throw InputChanged (a FileNotReadable, src/FileIdentity.h) when
        @p path names another file, or the file changed, by the end of the
        open; nothing else.
    */
    explicit IndexedMzMLReader(const std::string& path);
    /**
      @brief Reads a gzip-compressed mzML (1.24).

      @p gz gives the decompressed content, which the reader reads exactly as
      it reads the bytes of a plain file (the file's own index points into
      it), streamed through zlib: every per-thread copy reads through a
      cursor of its own (src/GzipInput.h). When @p gz is null this is the
      constructor above.

      @param[in] path The file's path: used only in messages.
      @param[in] gz The access points into the decompressed content.
    */
    IndexedMzMLReader(const std::string& path, std::shared_ptr<const Gzip::Index> gz);
    /**
      @brief Reads the spectra at @p offsets of a gzip-compressed mzML, without its index (1.24, -probe_input).

      For a probe that reads the first spectra of a .mzML.gz only: @p offsets
      are where the first spectra start, ascending, and the end of the last
      one, as a scan finds them (scanSpectrumOffsets). Nothing past them is
      read; indexRebuilt() is false.

      @param[in] path The file's path: used only in messages.
      @param[in] gz The access points into the decompressed content (as far as the probe read).
      @param[in] offsets The spectrum offsets and the end of the last one.
    */
    IndexedMzMLReader(const std::string& path, std::shared_ptr<const Gzip::Index> gz,
                      std::vector<std::uint64_t> offsets);
    /**
      @brief A per-thread reader over the same file.

      Shares the parsed index, opens its own handle and owns its own decoder.
      Safe to call concurrently; the copies must not be used from more than
      one thread.

      @param[in] other The reader to share the index with.
      @throw InputChanged (a FileNotReadable) when the path no longer names
        the file @p other opened, unchanged: the copy would read another file at the original's
        offsets (a file renamed onto the input during the run).
    */
    IndexedMzMLReader(const IndexedMzMLReader& other);
    IndexedMzMLReader& operator=(const IndexedMzMLReader&) = delete;
    ~IndexedMzMLReader();

    /// @brief Whether the file was opened and has a spectrum index.
    /// @return true when the reader can be used.
    bool ok() const;
    /// @brief Number of spectra in the file.
    /// @return The spectrum count; 0 when not ok().
    OpenMS::Size getNrSpectra() const;
    /**
      @brief Whether the offsets came from scanning the file.

      @return true when the file's own index was missing or stale and the
        offsets came from scanning the file instead.
    */
    bool indexRebuilt() const;

    /**
      @brief Opens a gzip mzML while its index pass runs (1.24.x).

      Starts the pass (Gzip::Index::start) into @p gz and returns as soon as the
      spectrumList's count and its first spectrum are known. The reader finds the
      spectra the way scanSpectrumOffsets() does, from the text the pass has
      decompressed; a read waits only until the pass has passed its spectrum.
      getNrSpectra() is the spectrumList's count, taken on trust until the pass
      ends; then liveAgrees() tells whether every read got what the reader of the
      complete file (its index, or scanSpectrumOffsets()) would have given.

      Not ok() when the file has no spectrumList count, a count above one spectrum
      per 8 compressed bytes (more than a real file holds), or no spectrum: the caller
      then waits for the pass (gz->wait()) and opens the reader of the complete file.
      Throws what Gzip::Index::start() throws.
    */
    static std::unique_ptr<IndexedMzMLReader> openLive(const std::string& path,
                                                       std::shared_ptr<const Gzip::Index>& gz);
    /// @brief Whether the reader was opened by openLive() (and ok()).
    bool live() const;
    /**
      @brief After the pass ended: whether every read got what the reader of the
        complete file would have given (true when not live()). Waits for the pass.
    */
    bool liveAgrees() const;
    /**
      @brief Lets this reader's position hold a live pass back (see Gzip::Pace).

      @p slot (< 4096) names one reader; paceAt() then tells which spectrum it reads
      next (max() when none). The pass does not overwrite text a paced reader still
      needs while none waits for text it has not reached. Never changes what is read.
    */
    void paceFor(std::size_t slot);
    /// @brief The spectrum this reader reads next (see paceFor()).
    void paceAt(OpenMS::Size i);

    /**
      @brief The byte offset of every <spectrum> element inside the spectrumList.

      Ascending, followed by the offset of </spectrumList> as the end of the
      last one; empty when the file has no complete spectrumList. Found by
      scanning the bytes, not by trusting an index: pieces of @p chunk_bytes
      are searched in parallel (up to 16 threads, within
      omp_get_max_threads()), each reading a few bytes past its end so a tag
      split across two pieces is found by the piece it starts in.
      @p chunk_bytes changes only how the work is split, never the result;
      it is a parameter so the test can prove that.

      Known limit: a <spectrum tag inside an XML comment within the
      spectrumList would be taken for a spectrum. No mzML writer emits one;
      skip comments here if one ever does.

      @param[in] path Path of the mzML file.
      @param[in] chunk_bytes Size of the pieces searched in parallel (bytes).
      @return The offsets, or an empty vector.
    */
    static std::vector<std::uint64_t> scanSpectrumOffsets(const std::string& path,
                                                          std::size_t chunk_bytes = std::size_t{4} << 20);

    /**
      @brief The step-0 fields (see the file comment) a read fills, as a bit mask (1.12.2).

      Everything else -- peaks, native id, MS level, RT, scan windows, ion
      mobility, the 1.11 precursor fields -- is read always. A field left out
      is simply not set; every field that IS set is exactly what ALL_FIELDS
      gives. Callers pass only what they consume, so the per-spectrum parse
      costs what 1.11's did where nothing more is needed (the tagging loop,
      the acquisition probe).
    */
    enum Field : unsigned
    {
      STEP0_TYPE = 1u << 0,              ///< centroid / profile (MS:1000127/128)
      STEP0_FILTER_STRING = 1u << 1,      ///< the "filter string" meta value
      STEP0_ACTIVATION = 1u << 2,        ///< each precursor's dissociation methods
      STEP0_ACTIVATION_ENERGY = 1u << 3,  ///< each precursor's activation energy
      STEP0_POSSIBLE_CHARGES = 1u << 4,   ///< possible charge states (MS:1000633)
      STEP0_TARGET_META = 1u << 5,        ///< the "isolation window target m/z" meta value
      ALL_FIELDS = (1u << 6) - 1,        ///< every step-0 field
      /// -qc_out (1.16), not part of ALL_FIELDS: the first scan's
      /// instrumentConfigurationRef as the acquisition meta value
      /// "instrument_configuration_ref", and a stated resolving power
      /// (MS:1000800) or mass resolution (MS:1000011) of the scan or the
      /// spectrum as the meta values "mass resolving power" / "mass resolution".
      STEP0_SCAN_EXTRAS = 1u << 6,
      /// The mzQC run QC (phase 2), not part of ALL_FIELDS: the first scan's
      /// ion injection time (MS:1000927, in ms; also from a referenced
      /// param group) as the meta value "MS:1000927", and the meta value
      /// SELECTED_ION_ABSENT on a precursor whose m/z is the isolation
      /// target standing in for a missing or invalid selected-ion m/z.
      STEP0_MZQC = 1u << 7,
      /// What the tagging loop reads: the type (-pick_profile), activation
      /// and filter string (IonSeries::activationClass, -digest_out) and the
      /// possible charges (precursor hypotheses, the no-charge warning).
      TAGGING_FIELDS = STEP0_TYPE | STEP0_FILTER_STRING | STEP0_ACTIVATION | STEP0_POSSIBLE_CHARGES,
      /// What the acquisition probe reads (Acquisition::fromSpectrum).
      PROBE_FIELDS = STEP0_TARGET_META,
      /// What -ion_series auto's activation scan reads.
      ACTIVATION_FIELDS = STEP0_FILTER_STRING | STEP0_ACTIVATION,
    };

    /**
      @brief Spectrum @p i with native id, MS level, retention time and precursors.

      Retention time in SECONDS, as OpenMS wants; the step-0 fields in
      @p fields.

      PEAKS ARE DECODED FOR MS2 ONLY. Decoding is the expensive half of a
      read (a DOM parse plus zlib per spectrum) and FASTag tags MS2, so an
      MS1 comes back with its metadata and no peaks -- the same bargain the
      mzPeak reader strikes. That makes this reader unsuitable for anything
      that needs MS1 signal, which is why -out_spectra does not use it.

      @param[in] i Spectrum index.
      @param[in] fields Step-0 fields to fill (Field bit mask).
      @return The spectrum; empty when not ok() or @p i is out of range.
      @throw OpenMS::Exception::ParseError if the range cannot be read or
        the decoder rejects an MS2 spectrum (OpenMS's reader fails the same
        file; a silent empty spectrum would drop its tags).
    */
    OpenMS::MSSpectrum getSpectrum(OpenMS::Size i, unsigned fields = ALL_FIELDS);
    /**
      @brief As getSpectrum() with every field, but with peaks at any MS level.

      1.13 -check_header_charge reads the MS1 scan before an MS2.

      @param[in] i Spectrum index.
      @return The spectrum with peaks.
      @throw OpenMS::Exception::ParseError as getSpectrum().
    */
    OpenMS::MSSpectrum getSpectrumAnyLevel(OpenMS::Size i);
    /**
      @brief The intensities of spectrum @p i at any level, in peak order, as getSpectrumAnyLevel() gives them
      (bit for bit), without decoding the m/z array or parsing the metadata: -qc_out's ion current (1.18).

      Through the direct decoder; a spectrum it declines is read in full (getSpectrumAnyLevel()).

      @param[in] i Spectrum index.
      @param[out] out The intensities.
      @throw OpenMS::Exception::ParseError as getSpectrumAnyLevel().
    */
    void getIntensities(OpenMS::Size i, std::vector<float>& out);

    /**
      @brief Spectrum @p i WITHOUT peaks.

      Every metadata field getSpectrum() fills (native id, MS level,
      retention time, type, scan windows, ion mobility, filter string,
      precursors with their activation), read from the head of the element.
      Lenient: an unreadable spectrum comes back empty instead of throwing.
      For a probe over many spectra (the 1.12 acquisition check) that must
      not pay for decoding.

      @param[in] i Spectrum index.
      @param[in] fields Step-0 fields to fill (Field bit mask).
      @return The spectrum without peaks, or an empty one.
    */
    OpenMS::MSSpectrum getSpectrumMetadata(OpenMS::Size i, unsigned fields = ALL_FIELDS);
    /**
      @brief Byte range [first, second) of spectrum @p i in the file.

      As the offsets in use give it. Read only, for callers that scrape what
      the reader does not keep (1.12 -probe_input: a scan's
      instrumentConfigurationRef).

      @param[in] i Spectrum index.
      @return The byte range; {0, 0} when there is no such spectrum.
    */
    std::pair<std::uint64_t, std::uint64_t> spectrumByteRange(OpenMS::Size i) const;

    /**
      @brief The file's bytes [@p offset, @p offset + @p n), read through this
      copy's own handle: of a gzip-compressed file, its decompressed text,
      through this copy's cursor, which still holds a spectrum head it has just
      read (1.24, -probe_input).

      @param[in] offset Where to start.
      @param[in] n The most bytes to read.
      @return The bytes; empty when they could not be read whole.
    */
    std::string readBytes(std::uint64_t offset, std::size_t n);

    /**
      @brief Turns direct decoding of MS2 peaks on or off for this reader.

      MS2 peaks are decoded by MzMLDirectDecoder, and by OpenMS's
      domParseSpectrum for every spectrum it declines. On by default;
      FASTAG_OPENMS_DECODER=1 turns it off for every reader, this for one.

      @param[in] on Whether to use the direct decoder.
    */
    void setDirectDecoding(bool on);
    /// @brief MS2 spectra this reader decoded directly.
    /// @return The count.
    std::size_t directDecoded() const;
    /// @brief MS2 spectra this reader decoded through OpenMS.
    /// @return The count.
    std::size_t openmsDecoded() const;
    /**
      @brief Spectra read by getSpectrum() with an invalid selected-ion m/z.

      A selected-ion m/z of 0, below 0 or not finite (see the file comment).
      Metadata and any-level reads are not counted.

      @return The count.
    */
    std::size_t invalidSelectedMz() const;
    /**
      @brief Those invalidSelectedMz() spectra whose precursor took the isolation window target instead.

      The rest have none and yield no tags.

      @return The count.
    */
    std::size_t invalidSelectedMzFromTarget() const;
    /// Declined this many times in a row from the start, a reader stops
    /// trying the direct decoder.
    static constexpr std::size_t DIRECT_PROBE = 64;

    /**
      @brief Does this file give up MS level and precursors to the scrape?

      Reads metadata WITHOUT decoding peaks, up to the first MS2 (at most
      METADATA_PROBE spectra).

      @return true if that MS2 has a precursor, or if no MS2 comes within the
        cap but MS levels were read.
    */
    bool reportsSpectrumMetadata();
    /// Maximum number of spectra reportsSpectrumMetadata() reads.
    static constexpr OpenMS::Size METADATA_PROBE = 5000;

  private:
    OpenMS::MSSpectrum read_(OpenMS::Size i, bool want_peaks, unsigned fields, bool any_level = false);
    /// Spectrum @p i's bytes; a live reader waits for the pass. false when there is no such spectrum.
    bool range_(OpenMS::Size i, std::uint64_t& begin, std::uint64_t& end);
    /// scanSpectrumOffsets over @p gz's decompressed content when it is given, else over the file.
    static std::vector<std::uint64_t> scanOffsets_(const std::string& path,
                                                   const std::shared_ptr<const Gzip::Index>& gz,
                                                   std::size_t chunk_bytes);

    struct Impl;
    std::unique_ptr<Impl> impl_;
  };

  /**
    @brief Whether a spectrum read by OpenMS needs its isolation target as precursor m/z.

    For a spectrum read by OpenMS (OnDiscMSExperiment, MzMLFile, MzPeakFile):
    does a precursor have an m/z of 0, below 0 or not finite while its
    "isolation window target m/z" meta value is positive? That is how
    OpenMS reads a selected-ion m/z of 0 next to an isolation target.

    @param[in] spec The spectrum.
    @return true if any precursor is such a case.
  */
  bool needsSelectedIonTarget(const OpenMS::MSSpectrum& spec);
  /**
    @brief Gives each such precursor the target as its m/z.

    Also drops the meta value, as IndexedMzMLReader reads the same precursor.

    @param[in,out] spec The spectrum whose precursors are changed.
    @return true if any changed.
  */
  bool useSelectedIonTarget(OpenMS::MSSpectrum& spec);
}
