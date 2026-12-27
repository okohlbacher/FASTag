// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
//
// --------------------------------------------------------------------------
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
// --------------------------------------------------------------------------

// TOPPFASTag: the GUI modes -probe_input, -dump_spectrum and -qc_read, and -qc_merge.

#include "FASTagTool.h"
#include "MzQCRead.h"

#include <fstream>

#if FASTAG_HAS_MZQC_READER
#include <OpenMS/FORMAT/MzQCFile.h>
#endif

using namespace OpenMS;

TOPPFASTag::ExitCodes TOPPFASTag::probeExit_(FASTag::Probe::Status s) const
{
  using S = FASTag::Probe::Status;
  switch (s)
  {
    case S::OK: return EXECUTION_OK;
    case S::UNSUPPORTED: return ILLEGAL_PARAMETERS;
    case S::NOT_READABLE: return INPUT_FILE_NOT_READABLE;
    case S::EMPTY: return INPUT_FILE_EMPTY;
    case S::CORRUPT: break;
  }
  return INPUT_FILE_CORRUPT;
}

bool TOPPFASTag::writeGuiStream_(const std::string& jsonl)
{
  if (!stream_data_) return false;
  const bool ok = std::fwrite(jsonl.data(), 1, jsonl.size(), stream_data_) == jsonl.size();
  return std::fflush(stream_data_) == 0 && ok;
}

TOPPFASTag::ExitCodes TOPPFASTag::probeInputMode_()
{
  namespace P = FASTag::Probe;
  P::ProbeOptions opt;
  opt.probe_spectra = static_cast<std::size_t>(getIntOption_("acquisition_probe_spectra"));
  opt.mzpeak_threads = std::min(std::max(1, omp_get_max_threads()), 8);
  FASTag::Centroid::parseMode(getStringOption_("pick_profile"), opt.pick_mode);
  opt.acquisition_check = getStringOption_("acquisition_check");
  opt.fasta = getStringOption_("fasta");
  for (const std::string& a : getStringList_("shortlist_decoy_affix"))
    if (!a.empty()) opt.decoy_affixes.push_back(a);
  opt.version = FASTAG_VERSION;
  const std::string file = getStringOption_("probe_input");
  // Vendor input (1.24, the contract the desktop app reads): the probe reads
  // mzML, mzPeak and MGF only. A Thermo .raw or a Bruker .d / .d.zip that
  // this build can read is not probed: exit 0 with a probe record whose
  // "status" is "not_probed", with the "reason", and the end record. The run
  // reads the file, and its reports give what the probe would have. A build
  // that cannot read the format exits 6 (ILLEGAL_PARAMETERS) with a message
  // that starts "this build cannot read". What the name promises is checked
  // by the layout alone, as the run would find it: a .raw must start with
  // the Thermo RAW header (a Waters .raw directory does not), a .d or .d.zip
  // must hold an analysis.tdf (an Agilent .d does not); otherwise exit 3
  // (INPUT_FILE_CORRUPT) with the run's reason. A build whose Thermo reader
  // lacks its managed files or a .NET runtime cannot read .raw either (exit 6,
  // the message the run gives; Thermo::readerMissing). Whether the file is
  // complete is found out by the run, not here.
  const bool bruker = FASTag::Bruker::isBrukerPath(file), thermo = !bruker && FASTag::Thermo::isThermoPath(file);
  if (bruker || thermo)
  {
    if (bruker && !FASTag::Bruker::supported())
    {
      OPENMS_LOG_ERROR << "this build cannot read Bruker timsTOF runs (.d, .d.zip): the OpenMS it uses was built "
                          "without WITH_OPENTIMS. Convert the run to mzML or mzPeak first." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    if (thermo && !FASTag::Thermo::supported())
    {
      OPENMS_LOG_ERROR << "this build cannot read Thermo .raw files: the OpenMS it uses was built without "
                          "WITH_THERMO_RAW. Convert the file to mzML first (ThermoRawFileParser)." << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    if (const std::string missing = thermo ? FASTag::Thermo::readerMissing() : std::string(); !missing.empty())
    {
      OPENMS_LOG_ERROR << missing << std::endl;
      return ILLEGAL_PARAMETERS;
    }
    const std::string bad = thermo ? FASTag::Thermo::layoutError(file) : FASTag::Bruker::layoutError(file);
    if (!bad.empty())
    {
      OPENMS_LOG_ERROR << "-probe_input: " << bad << std::endl;  // as the other probe failures
      return INPUT_FILE_CORRUPT;
    }
    // Its spectra are not read: the run reads them.
    const std::string reason =
        std::string("-probe_input does not read ") + (thermo ? "Thermo .raw files" : "Bruker timsTOF runs") +
        "; this build reads them when it tags them (-in), and the run's reports give the instrument, the "
        "spectra and the acquisition check.";
    std::string jsonl = P::JsonObject("probe")
                            .integer("format", P::FORMAT)
                            .str("version", opt.version)
                            .str("input", file)
                            .str("file_format", thermo ? "Thermo RAW" : "Bruker TDF")
                            .str("status", "not_probed")
                            .str("reason", reason)
                            .line();
    if (!opt.fasta.empty()) jsonl += P::fastaRecord(opt.fasta, opt.decoy_affixes);  // as for any input
    jsonl += P::JsonObject("end").line();
    if (!writeGuiStream_(jsonl))
    {
      OPENMS_LOG_ERROR << "-probe_input: cannot write to stdout." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    return EXECUTION_OK;
  }
  const P::ProbeOutput r = P::probeInput(file, opt);
  if (r.status != P::Status::OK)
  {
    OPENMS_LOG_ERROR << "-probe_input: " << r.error << std::endl;
    return probeExit_(r.status);
  }
  if (!writeGuiStream_(r.jsonl))
  {
    OPENMS_LOG_ERROR << "-probe_input: cannot write to stdout." << std::endl;
    return CANNOT_WRITE_OUTPUT_FILE;
  }
  return EXECUTION_OK;
}

TOPPFASTag::ExitCodes TOPPFASTag::dumpSpectrumMode_(const std::string& in, const FASTag::Param& p)
{
  namespace P = FASTag::Probe;
  if (FASTag::Bruker::isBrukerPath(in))
  {
    OPENMS_LOG_ERROR << "-dump_spectrum does not read Bruker timsTOF runs (.d, .d.zip) yet; convert the "
                        "run to mzML first." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (FASTag::Thermo::isThermoPath(in))
  {
    OPENMS_LOG_ERROR << "-dump_spectrum does not read Thermo .raw files yet; convert the run to mzML "
                        "first." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!getStringOption_("out").empty())
    OPENMS_LOG_WARN << "-dump_spectrum writes no file; -out and every other output are ignored." << std::endl;
  // The dump prepares the peaks at the 1.11 precursor rule: the header m/z,
  // its charge or else 2. Options that tag a spectrum at other precursor
  // hypotheses (1.12 #6: -unknown_charge, -isotope_error) would make those
  // peaks and that charge not the ones tagged, so the dump refuses them
  // until it follows the selected hypothesis. They are looked up by name:
  // in a build without #6 they are not registered and nothing is refused.
  for (const char* name : {"unknown_charge", "precursor_isotope_errors"})
  {
    if (!registeredNonDefault_(name)) continue;
    OPENMS_LOG_ERROR << "-dump_spectrum prepares the peaks at the given precursor and its charge (or 2+) "
                        "only and does not follow -" << name << " yet; leave -unknown_charge and "
                        "-precursor_isotope_errors at their defaults." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  // 1.13: both tags a flagged spectrum at another charge than its header's as well.
  if (registeredNonDefault_("check_header_charge") && getStringOption_("check_header_charge") == "both")
  {
    OPENMS_LOG_ERROR << "-dump_spectrum prepares the peaks at the given precursor and its charge only and does "
                        "not follow -check_header_charge both yet; leave it off or at warn." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  P::DumpOptions opt;
  FASTag::Centroid::parseMode(getStringOption_("pick_profile"), opt.pick_mode);
  opt.mzpeak_threads = std::min(std::max(1, omp_get_max_threads()), 8);
  opt.param = p;
  opt.ion_mode = FASTag::IonSeries::modeFromString(getStringOption_("ion_series"));
  opt.hybrid_both = opt.ion_mode == FASTag::IonSeries::Mode::AUTO && getStringOption_("ion_series_hybrid") == "both";
  if (!getFlag_("uniform_tolerance")) opt.itms_tol = getDoubleOption_("fragment_tolerance_itms");
  const std::string id = getStringOption_("dump_spectrum");
  const P::DumpOutput r = P::dumpSpectrum(in, id, opt);
  if (r.status != P::Status::OK)
  {
    OPENMS_LOG_ERROR << "-dump_spectrum: " << r.error << std::endl;
    return probeExit_(r.status);
  }
  if (!r.found)
  {
    OPENMS_LOG_ERROR << "-dump_spectrum: no spectrum of '" << in << "' has the native ID '" << id << "'."
                     << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!writeGuiStream_(r.jsonl))
  {
    OPENMS_LOG_ERROR << "-dump_spectrum: cannot write to stdout." << std::endl;
    return CANNOT_WRITE_OUTPUT_FILE;
  }
  return EXECUTION_OK;
}

// ---- 1.18: reading mzQC (src/MzQCRead.h) ----

TOPPFASTag::ExitCodes TOPPFASTag::qcReadMode_()
{
  namespace R = FASTag::MzQCRead;
  const std::string file = getStringOption_("qc_read");
  if (!R::available())
  {
    OPENMS_LOG_ERROR << "-qc_read: " << R::unavailableReason() << "." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
#if FASTAG_HAS_MZQC_READER
  OpenMS::MzQC doc;
  std::string error;
  if (!R::load(file, doc, error))
  {
    OPENMS_LOG_ERROR << "-qc_read: " << error << std::endl;
    return INPUT_FILE_CORRUPT;
  }
  if (doc.run_qualities.size() != 1)
  {
    OPENMS_LOG_ERROR << "-qc_read: " << file << " holds " << doc.run_qualities.size()
                     << " runQualities; -qc_read reads the file of one run (-qc_merge compares several)." << std::endl;
    return INCOMPATIBLE_INPUT_DATA;
  }
  if (!writeGuiStream_(R::runTsv(doc.run_qualities.front(), File::basename(file))))
  {
    OPENMS_LOG_ERROR << "-qc_read: cannot write to stdout." << std::endl;
    return CANNOT_WRITE_OUTPUT_FILE;
  }
  return EXECUTION_OK;
#else
  return ILLEGAL_PARAMETERS;
#endif
}

TOPPFASTag::ExitCodes TOPPFASTag::qcMergeMode_()
{
  namespace R = FASTag::MzQCRead;
  const StringList files = getStringList_("qc_merge");
  const std::string out = getStringOption_("qc_merge_out");
  const std::string tsv = getStringOption_("qc_merge_tsv");
  if (out.empty() && tsv.empty())
  {
    OPENMS_LOG_ERROR << "-qc_merge needs -qc_merge_out (an mzQC file) or -qc_merge_tsv (a comparison table), or both."
                     << std::endl;
    return ILLEGAL_PARAMETERS;
  }
  if (!R::available())
  {
    OPENMS_LOG_ERROR << "-qc_merge: " << R::unavailableReason() << "." << std::endl;
    return ILLEGAL_PARAMETERS;
  }
#if FASTAG_HAS_MZQC_READER
  {
    // No output may be an input, or the other output, by any name.
    FASTag::PathGuard guard;
    for (const std::string& f : files) guard.input("qc_merge", f);
    guard.output("qc_merge_out", out);
    guard.output("qc_merge_tsv", tsv);
    const std::string clash = guard.check();
    if (!clash.empty())
    {
      OPENMS_LOG_ERROR << clash << std::endl;
      return ILLEGAL_PARAMETERS;
    }
  }
  std::vector<R::Input> inputs;
  for (const std::string& f : files)
  {
    R::Input in;
    in.path = f;
    std::string error;
    if (!R::load(f, in.doc, error))
    {
      OPENMS_LOG_ERROR << "-qc_merge: " << error << std::endl;
      return INPUT_FILE_CORRUPT;
    }
    inputs.push_back(std::move(in));
  }
  const R::Merged m = R::merge(inputs, FASTAG_VERSION, FASTag::MzQC::creationDate());
  if (!m.error.empty())
  {
    OPENMS_LOG_ERROR << "-qc_merge: " << m.error << "." << std::endl;
    return INCOMPATIBLE_INPUT_DATA;
  }
  for (const std::string& w : m.warnings) OPENMS_LOG_WARN << "-qc_merge: " << w << "." << std::endl;
  // Both under temporary names, renamed into place when the run succeeds (FASTag::Outputs).
  if (!out.empty())
  {
    const std::string staged = FASTag::Outputs::stage(out);
    if (staged.empty())
    {
      OPENMS_LOG_ERROR << "-qc_merge_out: cannot write beside " << out << "." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
    try
    {
      OpenMS::MzQCFile().store(staged, m.doc);
    }
    catch (const std::exception& e)
    {
      OPENMS_LOG_ERROR << "-qc_merge_out: " << out << ": " << e.what() << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
  }
  if (!tsv.empty())
  {
    const std::string text = R::compareTsv(m.doc);
    std::ofstream o(FASTag::Outputs::stage(tsv).c_str(), std::ios::binary);
    o << text;
    o.close();
    if (!o)
    {
      OPENMS_LOG_ERROR << "-qc_merge_tsv: cannot write " << tsv << "." << std::endl;
      return CANNOT_WRITE_OUTPUT_FILE;
    }
  }
  std::size_t n_files = files.size();
  OPENMS_LOG_INFO << "-qc_merge: " << m.doc.run_qualities.size() << " runs from " << n_files << " mzQC files, "
                  << (m.doc.set_qualities.empty() ? 0 : m.doc.set_qualities.front().quality_metrics.size())
                  << " metrics summarised." << std::endl;
  return EXECUTION_OK;
#else
  return ILLEGAL_PARAMETERS;
#endif
}
