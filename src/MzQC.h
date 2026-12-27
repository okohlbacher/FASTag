// The run QC as mzQC 1.0.0 (-qc_out <name>.mzQC).
//
// The HUPO-PSI mzQC format (JSON schema v1.0.0, https://github.com/HUPO-PSI/mzQC
// tag v1.0.0) holds QC metrics as PSI-MS CV terms. -qc_out writes it when the
// file name ends in .mzQC (any case); any other name keeps the five-column TSV
// of RunQC, which is unchanged. The mzQC file is built from the TSV's own rows
// (RunQC::Collector::rows), so every value it holds is the TSV's.
//
// Only metrics with a PSI-MS QC term are written (PSI-MS CV 4.2.18; every
// accession, name and definition below is copied from it, and pymzqc's
// semantic validator compares each with the CV):
//
//   MS:4000059  number of MS1 spectra                 count_ms1 (UO:0000189)
//   MS:4000060  number of MS2 spectra                 count_ms2 (UO:0000189)
//   MS:4000063  MS2 known precursor charges fractions table: MS:1000041 charge
//               state, UO:0000191 fraction of the MS2 (precursor_charge_<z> /
//               count_ms2); rows 1 .. the highest charge seen, at most
//               CHARGE_TOP, whose row holds that charge or higher (the CV
//               definition)
//   MS:4000064  MS2 unknown and likely precursor charges fractions: one row,
//               charge 0 (no charge given), fraction of the MS2
//   MS:4000175  median MS2 precursor charge in all spectra (MS2 with a charge)
//   MS:4000173  mean MS2 precursor charge in all spectra   (MS2 with a charge)
//   MS:4000169  ratio of 3+ over 2+ of all MS2 known precursor charges
//
// Phase 2 (Run::facts set; the CLI sets it for every mzQC file): ID-free
// metrics from the spectra the tagging pass reads, which the TSV does not
// hold: empty MS2, run duration, distinct precursor m/z, isolation width,
// the MS2 peak density, precursor intensity, signal-to-noise and injection
// time distributions, MS2 frequency and quantile RT fraction, the MS2 TIC
// table and its area, the injection table and the MS1 cycle time (see
// phase2() in MzQC.cpp and README "Run QC as mzQC"; the statistics are
// Stats::, stated in the file's description).
//
// Tag yield, MS2 redundancy, the counts per analyser class, the resolution
// and the isobaric kit call have no term yet and stay in the TSV. The counts
// MS:4000059/60 are the run's: with subsampling (the TSV's subsampled = 1)
// they are left out, and the charge metrics, which then cover the spectra
// read, say so in the file's description. A metric whose denominator is 0 is
// left out (no MS2: no charge metric; no 2+: no ratio).
//
// metadata: one runQuality per input; label = the input name without its
// spectrum extension (the name when that is not unique); inputFiles = name
// (the base name; made unique by its parent folders when two inputs share
// one), location (a file URI of the absolute path), fileFormat (the reader's format term) and fileProperties:
// instrument model MS:1000031 and serial number MS:1000529 when the input
// states them (TSV instrument_model / instrument_serial_number not n/a),
// centroid MS:1000127 or profile MS:1000128 when every spectrum read of an
// mzML states the same one (never for MGF, whose reader assumes centroid, nor
// for vendor files, whose readers choose the representation). analysisSoftware:
// MS:1003399 quality control software, value FASTag, with version and URI
// (FASTag has no term of its own).
//
// controlledVocabularies lists the PSI-MS CV only: its release holds the UO
// units used here (UO:0000189, UO:0000191), and listing UO as well makes
// pymzqc report every unit as an ambiguous term.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "Digest.h"
#include "RunQC.h"

#include <cstdint>
#include <map>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace FASTag::MzQC
{
  /// The mzQC format version written.
  inline constexpr const char* MZQC_VERSION = "1.0.0";
  /// The PSI-MS CV release every term below is copied from.
  inline constexpr const char* PSI_MS_VERSION = "4.2.18";
  /// Its release URI.
  inline constexpr const char* PSI_MS_URI = "https://github.com/HUPO-PSI/psi-ms-CV/releases/download/v4.2.18/psi-ms.obo";
  /// FASTag's URI (analysisSoftware).
  inline constexpr const char* SOFTWARE_URI = "https://github.com/okohlbacher/FASTag";
  /// The highest row of MS:4000063: that charge or higher.
  inline constexpr int CHARGE_TOP = 6;

  /// @brief Whether @p path names an mzQC file: it ends in ".mzQC", in any case.
  /// @param[in] path The -qc_out value.
  /// @return true for an mzQC name.
  bool isMzQCPath(std::string_view path);

  /**
    @brief The file URI of an absolute path.

    POSIX "/a b/x.mzML" -> "file:///a%20b/x.mzML". Windows (@p windows: a
    backslash is a separator) "C:\d\x.mzML" -> "file:///C:/d/x.mzML" and the
    UNC path "\\server\share\x.mzML" -> "file://server/share/x.mzML"; the
    long-path prefixes \\?\ and \\?\UNC\ are dropped first. Every
    byte but the unreserved characters (RFC 3986: letters, digits, - . _ ~)
    and the separators is percent-encoded, UTF-8 byte by byte.

    @param[in] path An absolute path.
    @param[in] windows Read @p path as a Windows path.
    @return The URI.
  */
  std::string fileUri(std::string_view path, bool windows);
  /**
    @brief @p path made absolute, '/' separated: its folder as the file system
    resolves it (symlinks followed, so "link/../x" is not collapsed
    lexically), its file name as given (a symlinked input keeps its name); a
    trailing separator (a Bruker .d folder) is dropped.
    @param[in] path A path (relative to the working folder or absolute).
    @return The absolute path.
  */
  std::string absolutePath(const std::string& path);
  /// @brief fileUri() of absolutePath(@p path), read the platform's way.
  /// @param[in] path A path (relative to the working folder or absolute).
  /// @return The URI.
  std::string fileUriOf(const std::string& path);

  /**
    @brief Unique inputFile names for @p paths.

    The base name of each (the last component; a trailing separator is
    ignored, as for a Bruker .d folder). Inputs that share a base name get as
    many parent folders as make them differ ("a/x.mzML", "b/x.mzML"); the
    same path twice keeps one name.

    @param[in] paths The input paths, '/' separated (generic form).
    @return One name per path.
  */
  std::vector<std::string> inputNames(const std::vector<std::string>& paths);

  /// @brief The run label of an input name: without .mzML, .mgf, .mzpeak, .raw, .d or .d.zip (any case), and a
  /// gzip-compressed .mzML.gz or .mgf.gz (1.24) without both suffixes, as the plain file is labelled.
  /// @param[in] name The inputFile name.
  /// @return The label.
  std::string labelOf(const std::string& name);

  /// The input's format, as the reader read it.
  enum class Format
  {
    MZML,        ///< MS:1000584 mzML format
    MGF,         ///< MS:1001062 Mascot MGF format
    MZPEAK,      ///< MS:1003610 mzPeak format
    THERMO_RAW,  ///< MS:1000563 Thermo RAW format
    BRUKER_TDF,  ///< MS:1002817 Bruker TDF format
  };

  /// The spectrum representation every spectrum states.
  enum class Representation
  {
    UNKNOWN,   ///< not stated by every spectrum, or mixed
    CENTROID,  ///< MS:1000127
    PROFILE,   ///< MS:1000128
  };
  /**
    @brief The representation every valid spectrum of @p facts states.
    @param[in] facts The run's facts (RunQC::Collector::facts()).
    @return CENTROID or PROFILE when all agree; UNKNOWN when one states none, they differ, or none was read.
  */
  Representation representationOf(const std::vector<RunQC::ScanFacts>& facts);

  /// One input and its QC.
  struct Run
  {
    std::string path;    ///< the input path as given (made absolute for the location)
    std::string location;  ///< its file URI; "" = fileUriOf(path)
    Format format = Format::MZML;
    Representation representation = Representation::UNKNOWN;  ///< stated only for MZML
    std::vector<Digest::Row> rows;  ///< the TSV rows (the qc section is read)
    // Phase 2 (null: none of its metrics): the collector's per-spectrum data,
    // by input index (RunQC::Collector::facts(), ms2Extras(), nativeIds()).
    const std::vector<RunQC::ScanFacts>* facts = nullptr;
    const std::vector<RunQC::Collector::Ms2Extra>* ms2 = nullptr;
    const std::vector<std::string>* native_ids = nullptr;
    /// MS:4000225 (RunQC::Collector::selectedIonKeys()); null: left out.
    const std::vector<long long>* selected_ion_keys = nullptr;
    /// qc_version 4: the ion current (Collector::ionCurrent(), the TSV's values) and the per-spectrum
    /// peak statistics (Collector::peakStats(), for the half-TIC table); null: left out.
    const RunQC::Collector::IonCurrent* ion = nullptr;
    const std::vector<RunQC::Collector::PeakStats>* peak_stats = nullptr;
    bool full_report = false;  ///< Include the FASTag extension table in QC-only mode.
  };

  /// The statistics of the phase-2 distribution metrics (stated in the file's description).
  namespace Stats
  {
    /// @brief Q1, Q2, Q3 by nearest rank: the sorted value at rank ceil(k n / 4), k = 1..3 (always a value of @p v).
    /// @param[in] v The values (any order); empty gives {}.
    /// @return The three quartiles.
    std::vector<double> quartiles(std::vector<double> v);
    /// @brief The median: the middle value, or the mean of the two middle values; NaN when empty.
    double median(std::vector<double> v);
    /// @brief The mean; NaN when empty.
    double mean(const std::vector<double>& v);
    /// @brief The sample standard deviation (n - 1); NaN with fewer than 2 values.
    double sigma(const std::vector<double>& v);
    /**
      @brief Tukey's outliers: the values below Q1 - 1.5 IQR and above Q3 + 1.5 IQR
      (quartiles() of @p v), each list ascending, ties kept.
      @param[in] v The values.
      @return {low, high}.
    */
    std::pair<std::vector<double>, std::vector<double>> outliers(std::vector<double> v);
  }

  /// The charge metrics of one run.
  struct Charges
  {
    std::uint64_t ms2 = 0;                    ///< MS2 spectra (the fractions' denominator)
    std::map<int, std::uint64_t> counts;      ///< MS2 per precursor charge (0 = none given)
    /// MS:4000063: charges, ascending; the last positive one at CHARGE_TOP holds every higher charge.
    std::vector<int> known_charge;
    std::vector<double> known_fraction;       ///< per known_charge, of ms2
    double unknown_fraction = 0;              ///< MS:4000064, charge 0, of ms2
    std::uint64_t known = 0;                  ///< MS2 with a charge
    double median = 0, mean = 0;              ///< over the MS2 with a charge (known > 0)
    bool has_ratio = false;                   ///< counts[2] > 0
    double ratio_3_2 = 0;                     ///< counts[3] / counts[2]
  };
  /**
    @brief The charge metrics of a charge histogram.
    @param[in] counts MS2 per precursor charge (0 = none given).
    @param[in] ms2 MS2 spectra (the sum of @p counts).
    @return The metrics; ms2 0: only counts set.
  */
  Charges chargesOf(const std::map<int, std::uint64_t>& counts, std::uint64_t ms2);

  /**
    @brief The creation date: now in UTC, or SOURCE_DATE_EPOCH when set
    (reproducible builds' convention), as "YYYY-MM-DDThh:mm:ssZ".
    @return The date.
  */
  std::string creationDate();
  /// @brief @p seconds since 1970-01-01T00:00:00Z as "YYYY-MM-DDThh:mm:ssZ" (proleptic Gregorian, any year 0-9999).
  std::string utcDate(long long seconds);

  /**
    @brief The mzQC document of @p runs.
    @param[in] runs One per input.
    @param[in] version FASTag's version (analysisSoftware).
    @param[in] creation_date The creation date (creationDate()).
    @param[out] error Why nothing can be written ("" on success): no run, or
                a run without one metric (an mzQC runQuality needs one).
                Text that is not valid UTF-8 (a POSIX file name) has its bad
                bytes replaced by U+FFFD.
    @return The JSON text, ending in a newline; "" on error.
  */
  std::string document(const std::vector<Run>& runs, const std::string& version, const std::string& creation_date,
                       std::string& error);
}
