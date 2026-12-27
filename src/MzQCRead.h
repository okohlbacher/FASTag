// Reading mzQC files: -qc_read and -qc_merge (1.18).
//
// Both read mzQC 1.0 files with OpenMS's reader (OpenMS::MzQCFile::load,
// OpenMS/OpenMS#11039), never with a parser of FASTag's own: the file is
// checked against the mzQC 1.0.0 schema rules there (required members, value
// shapes, table columns of one length) and refused with the reason.
//
// -qc_read <file.mzQC> (the desktop app's reader for runs that wrote their
// QC as mzQC): the one runQuality of the file as the rows of the -qc_out TSV
// (section, key, value, n, description) that the file's PSI-MS metrics give
// back exactly (runTsv()). Only those rows: tag yield, redundancy, the kit
// call, resolution and the other TSV-only rows have no PSI-MS term and are
// not in an mzQC file. What maps (the TSV key = the metric):
//   run   version, input        analysisSoftware FASTag's version, inputFile name
//   run   qc_source             "mzQC" (this report was read from an mzQC file)
//   qc    instrument_model, instrument_serial_number   fileProperties MS:1000031 / MS:1000529
//   qc    count_ms1, count_ms2  MS:4000059, MS:4000060
//   qc    precursor_charge_<z>, _share   MS:4000063 (z >= 1) and MS:4000064 (z = 0): the
//         fraction of the MS2; the count is fraction x count_ms2 (with MS:4000060,
//         and only when that product is a whole number: else the share alone);
//         negative charge states as they are. FASTag's table folds every charge
//         from 6 up into the row of 6 (MzQC::CHARGE_TOP), which the TSV lists one
//         by one: that row is given back as precursor_charge_6plus (and _share),
//         a key the TSV does not have (= the sum of its precursor_charge_<z>, z >= 6).
//         Charges with no spectrum are left out, as the TSV leaves them out.
//   qc    tic_area_ms1, tic_area_ms2, tic_area, base_peak_intensity_max
//         MS:4000029, MS:4000030, MS:4000155, MS:4000202
//   qc    run_duration, empty_ms2, cycle_time_median_ms1   MS:4000067, MS:4000100, MS:4000192
//   qc    ms2_rate              the MS2 of MS:4000107's four quarters (rate x quarter,
//         a whole number) over MS:4000067; n = those MS2. Other shapes: left out.
//   qc    injection_time_median_ms1/_ms2   the median of MS:4000105's ion injection
//         times (MS:1000927) of that MS level (MS:1000511), at float precision as
//         FASTag reads and writes them; n = their number
// A FASTag run's values are those of its -qc_out TSV, byte for byte (the
// counts and shares as the TSV writes them, other numbers in shortest
// round-trip form); test/mzqc_read_cli_test.sh checks that on every fixture.
// Not given back: peak_density_median_ms2 (the file holds its quartiles by
// nearest rank, not the median) and the half-TIC medians (the file has no MS
// level per spectrum there).
// A value OpenMS holds as OTHER (a ragged table, booleans, mixed arrays: valid
// JSON of another writer, read since #11039's review) gives no row; nothing
// reads analysisSoftware's uri (optional there).
//
// -qc_merge <a.mzQC> <b.mzQC> ... (merge()): one mzQC file with every
// runQuality of the inputs, as read, and one setQuality over all of them
// (-qc_merge_out), and/or a comparison TSV, one row per metric and one column
// per run (-qc_merge_tsv). The setQuality lists every run's inputFiles and
// FASTag as analysisSoftware; its metrics are the per-metric summaries across
// the runs of every PSI-MS (MS:) metric that is a single number in at least
// one run: the five-number summary (minimum, first quartile, median, third
// quartile, maximum; quartiles by linear interpolation between order
// statistics, R's type 7) as an n-tuple under the run metric's own accession
// and unit (and the term's definition: pymzqc requires the CV's text; the
// file's description says what the five numbers are, the TSV's n column how
// many runs each covers). The per-run values stay in the runQualities, each
// naming its inputFile. Metrics of other
// vocabularies (e.g. QC:), tables, tuples and strings are not summarised.
//
// Inputs are refused with the file and the reason when: a file is not valid
// mzQC 1.0 (OpenMS's reason), holds no runQuality, two runs name the same
// inputFile location (the same run twice; locations compared percent-decoded),
// fewer than two runs are given, or two releases of a vocabulary are listed.
// A setQuality of an input is not carried over (it is made again; a warning
// says so). mzQC requires unique labels and one location per inputFile name
// in a file: runs whose labels or inputFile names clash get the shortest
// distinct names their locations' parent folders give (as -qc_out names
// inputs, MzQC::inputNames), else (also when such a name is taken) a " [k]"
// suffix, and a warning lists them.
// The controlled vocabularies are those of the inputs; inputs that list two
// releases of one vocabulary are refused (the runs are copied with the term
// definitions of their own release, and a file names one release).
//
// Built against an OpenMS without the reader (no OpenMS/FORMAT/MzQC.h, i.e.
// before #11039), available() is false and both modes refuse with that reason.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <string>
#include <vector>

#if __has_include(<OpenMS/FORMAT/MzQC.h>)
#include <OpenMS/FORMAT/MzQC.h>
#define FASTAG_HAS_MZQC_READER 1
#else
#define FASTAG_HAS_MZQC_READER 0
#endif

namespace FASTag::MzQCRead
{
  /// @brief Whether this build reads mzQC (its OpenMS has MzQCFile::load).
  bool available();
  /// @brief Why it does not, for the refusal message.
  const char* unavailableReason();

  /// The five-number summary of @p v: minimum, Q1, median, Q3, maximum
  /// (R type 7: the quantile p at position p (n - 1) of the sorted values,
  /// linear between neighbours). Empty for no value.
  std::vector<double> fiveNumbers(std::vector<double> v);

#if FASTAG_HAS_MZQC_READER
  /**
    @brief Loads an mzQC file with OpenMS's reader.
    @param[in] path The file.
    @param[out] doc The document (unchanged on error).
    @param[out] error "" or why it cannot be read ("<path>: <reason>").
    @return true when it was read.
  */
  bool load(const std::string& path, OpenMS::MzQC& doc, std::string& error);

  /**
    @brief The -qc_out TSV rows a runQuality gives back (see the file comment), with the header line.
    @param[in] run The runQuality.
    @param[in] source The file name it was read from (said in the qc_source row).
    @return The TSV text, '\n' line ends.
  */
  std::string runTsv(const OpenMS::MzQC::Quality& run, const std::string& source);

  /// One input of merge().
  struct Input
  {
    std::string path;   ///< as given (named in messages)
    OpenMS::MzQC doc;   ///< as read
  };
  /// What merge() made.
  struct Merged
  {
    OpenMS::MzQC doc;                   ///< the runs and the set
    std::vector<std::string> warnings;  ///< renamed runs, dropped setQualities, CV versions
    std::string error;                  ///< "" or why there is nothing
  };
  /**
    @brief Every runQuality of @p inputs and one setQuality of their per-metric summaries.
    @param[in] inputs The files, in the order given.
    @param[in] version FASTag's version (analysisSoftware of the set).
    @param[in] creation_date The file's creationDate (MzQC::creationDate()).
    @return The document, or the error.
  */
  Merged merge(const std::vector<Input>& inputs, const std::string& version, const std::string& creation_date);

  /**
    @brief The comparison TSV of a merge() document: accession, name, unit, one column per run (its label),
    then n, min, q1, median, q3, max; one row per setQuality metric, in its order.
    @param[in] doc A document from merge().
    @return The TSV text; "n/a" where a run lacks the metric.
  */
  std::string compareTsv(const OpenMS::MzQC& doc);
#endif
}
