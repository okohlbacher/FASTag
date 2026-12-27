// MzPeakRandomAccess against MzPeakStream, spectrum by spectrum.
//
// FASTag reads mzPeak input by index (MzPeakRandomAccess, FASTAG_MZPEAK_PATH=random) or as a stream
// (MzPeakStream); the tags must not depend on which. This writes the fixture as an archive with MS1, MS2, an MS3
// and a profile MS2 among them, and checks, against the stream and its passes over the archive:
//   A. take() from several OpenMP threads in monotonic chunks with a mask (every field: MSSpectrum::operator==),
//      picked(), the tolerance probe's copies (taken, and outside the mask) and the run settings;
//   B. read() against readMzPeakSpectra() (a subset with an MS1, the profile MS2 and the MS3; rounds);
//   C. probe() against probeMzPeakMetadata() under limits that stop it by MS2 count, by spectra count and not at all;
//   D. screen() against screenMzPeakMetadata(): a sparse draw with an ion-trap predicate, with and without limits;
//   E. errors: an unreadable archive throws from the constructor, and so does one whose chromatogram member cannot
//      be read (as the stream fails); a damaged peak member throws from take(), read() and copy() of a spectrum not
//      taken (an OpenMS exception), the metadata-only reads still work; an index past the end throws;
//   F. take() and copy() from plain std::threads at once (no OpenMP team), one thread alternating between two
//      instances, against take() on one thread.
// With the argument "threads" only F runs: the ThreadSanitizer run, free of the OpenMP runtime (which TSan cannot
// see into, so its barriers would show as races).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "MzPeakStream.h"
#include "RunQC.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/MzMLFile.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/KERNEL/MSExperiment.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif
#ifdef FASTAG_HAVE_LIBZIP
#include <zip.h>
#endif
#if defined(_OPENMP) && _OPENMP >= 201511
#define FASTAG_MONOTONIC monotonic:
#else
#define FASTAG_MONOTONIC
#endif

using namespace OpenMS;
namespace fs = std::filesystem;

#ifndef FASTAG_HAVE_MZPEAK_RANDOM_ACCESS
int main()
{
  std::cerr << "SKIP: this OpenMS has no OnDiscMzPeakExperiment (no mzPeak random access)\n";
  return 77;
}
#else

namespace
{
  int failures = 0;
  std::mutex check_mutex;
  void check(bool ok, const std::string& what)
  {
    if (ok) return;
    std::lock_guard<std::mutex> lock(check_mutex);
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }

  int threadNum()
  {
#ifdef _OPENMP
    return omp_get_thread_num();
#else
    return 0;
#endif
  }

  /// Overwrites 4 KiB in the middle of the stored member spectra_peaks.parquet (as mzpeak_stream_test).
  bool damagePeakMember(const std::string& path)
  {
    std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
    if (!f) return false;
    std::vector<unsigned char> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const auto u16 = [&buf](std::size_t at) { return static_cast<std::size_t>(buf[at] | (buf[at + 1] << 8)); };
    const auto u32 = [&buf, &u16](std::size_t at) { return u16(at) | (u16(at + 2) << 16); };
    const std::string want = "spectra_peaks.parquet";
    for (std::size_t at = 0; at + 46 <= buf.size(); ++at)
    {
      if (buf[at] != 'P' || buf[at + 1] != 'K' || buf[at + 2] != 1 || buf[at + 3] != 2) continue;
      const std::size_t name_len = u16(at + 28);
      if (at + 46 + name_len > buf.size()
          || std::string(buf.begin() + static_cast<long>(at + 46), buf.begin() + static_cast<long>(at + 46 + name_len))
                 != want)
        continue;
      if (u16(at + 10) != 0) return false;  // compressed
      const std::size_t size = u32(at + 20);
      const std::size_t local = u32(at + 42);
      if (local + 30 > buf.size()) return false;
      const std::size_t start = local + 30 + u16(local + 26) + u16(local + 28);
      const std::size_t len = std::min<std::size_t>(4096, size / 4);
      if (len == 0 || start + size > buf.size()) return false;
      f.clear();
      f.seekp(static_cast<std::streamoff>(start + size / 2 - len / 2));
      const std::string junk(len, static_cast<char>(0xa5));
      f.write(junk.data(), static_cast<std::streamsize>(len));
      return static_cast<bool>(f);
    }
    return false;
  }

#ifdef FASTAG_HAVE_LIBZIP
  /// Adds to the archive @p path a stored member chromatograms_data.parquet, listed in its index as the run's
  /// chromatogram data, that holds 4 KiB of 0xa5 instead of Parquet (OpenMS's writer stores no chromatograms, so the
  /// fixture has none). "" on success, else why not.
  std::string addUnreadableChromatograms(const std::string& path)
  {
    int err = 0;
    zip_t* z = zip_open(path.c_str(), 0, &err);
    if (!z) return "cannot open the archive";
    const auto fail = [z](const std::string& why) {
      zip_discard(z);
      return why;
    };
    const zip_int64_t idx = zip_name_locate(z, "mzpeak_index.json", 0);
    zip_stat_t st;
    zip_stat_init(&st);
    if (idx < 0 || zip_stat_index(z, static_cast<zip_uint64_t>(idx), 0, &st) != 0) return fail("no index");
    std::string index(static_cast<std::size_t>(st.size), '\0');
    zip_file_t* f = zip_fopen_index(z, static_cast<zip_uint64_t>(idx), 0);
    const zip_int64_t got = f ? zip_fread(f, index.data(), st.size) : -1;
    if (f) zip_fclose(f);
    const std::string open = "{\"files\":[";
    if (got != static_cast<zip_int64_t>(st.size) || index.compare(0, open.size(), open) != 0)
      return fail("index not read");
    index.insert(open.size(), "{\"name\":\"chromatograms_data.parquet\",\"entity_type\":\"chromatogram\","
                              "\"data_kind\":\"data_arrays\",\"column_mapping\":[],\"parameters\":[]},");
    static const std::string junk(4096, static_cast<char>(0xa5));
    zip_source_t* ms = zip_source_buffer(z, junk.data(), junk.size(), 0);
    const zip_int64_t mi = ms ? zip_file_add(z, "chromatograms_data.parquet", ms, 0) : -1;
    if (mi < 0 || zip_set_file_compression(z, static_cast<zip_uint64_t>(mi), ZIP_CM_STORE, 0) != 0)
      return fail("member not added");
    zip_source_t* is = zip_source_buffer(z, index.data(), index.size(), 0);
    if (!is || zip_file_replace(z, static_cast<zip_uint64_t>(idx), is, 0) != 0
        || zip_set_file_compression(z, static_cast<zip_uint64_t>(idx), ZIP_CM_STORE, 0) != 0)
      return fail("index not replaced");
    return zip_close(z) == 0 ? "" : fail("archive not written");
  }
#endif

  /// A profile MS2: Gaussian peaks sampled every 0.002 Th.
  MSSpectrum profileMs2()
  {
    MSSpectrum s;
    s.setMSLevel(2);
    s.setRT(4321.5);
    s.setNativeID("synthetic=profile");
    s.setType(SpectrumSettings::SpectrumType::PROFILE);
    Precursor p;
    p.setMZ(612.3);
    p.setCharge(2);
    s.getPrecursors().push_back(p);
    for (const double centre : {201.1, 333.2, 480.25, 701.4})
      for (int k = -15; k <= 15; ++k)
      {
        const double mz = centre + k * 0.002;
        s.push_back(Peak1D(mz, static_cast<float>(1e5 * std::exp(-0.5 * (k / 5.0) * (k / 5.0)))));
      }
    return s;
  }

  /// Equal in every field (MSSpectrum::operator==), with the first difference named.
  void same(const MSSpectrum& got, const MSSpectrum& want, const std::string& what)
  {
    if (got == want) return;
    std::string why = "differs";
    if (got.getNativeID() != want.getNativeID()) why = "native id '" + got.getNativeID() + "'";
    else if (got.getMSLevel() != want.getMSLevel()) why = "MS level";
    else if (got.size() != want.size())
      why = std::to_string(got.size()) + " peaks, want " + std::to_string(want.size());
    else if (!(got.getPrecursors() == want.getPrecursors())) why = "precursors";
    else if (got.getType() != want.getType()) why = "spectrum type";
    else
    {
      MetaInfoInterface a = got, b = want;
      if (!(a == b)) why = "meta values";
    }
    check(false, what + ": " + why);
  }

  bool sameMeta(const std::vector<FASTag::Acquisition::Ms2Meta>& a, const std::vector<FASTag::Acquisition::Ms2Meta>& b)
  {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
      if (!(a[i].x == b[i].x && a[i].target == b[i].target && a[i].lower == b[i].lower && a[i].upper == b[i].upper
            && a[i].charge == b[i].charge && a[i].im == b[i].im && a[i].provenance == b[i].provenance))
        return false;
    return true;
  }
}

int main(int argc, char** argv)
{
  const bool only_threads = argc > 1 && std::string(argv[1]) == "threads";
  if (!MzPeakFile::isSupported())
  {
    std::cerr << "SKIP: this OpenMS has no mzPeak support\n";
    return 77;
  }
  const fs::path dir = fs::temp_directory_path() / ("fastag-mzpeak-random-" + std::to_string(std::random_device()()));
  fs::create_directories(dir);
  const std::string archive = (dir / "fixture.mzpeak").string();
  Size n = 0, profile_at = 0, ms3_at = 0;
  try
  {
    PeakMap exp;
    MzMLFile().load(std::string(FASTAG_TEST_DATA) + "/Ecoli_MS2_small.mzML", exp);
    std::vector<MSSpectrum> spectra(exp.begin(), exp.end());
    // An MS1 every 10 spectra (with peaks: the readers drop them), an MS3, and a profile MS2 in the middle.
    for (Size i = 0; i < spectra.size(); i += 10)
    {
      spectra[i].setMSLevel(1);
      spectra[i].setPrecursors({});
    }
    ms3_at = 7;
    spectra[ms3_at].setMSLevel(3);
    profile_at = spectra.size() / 2 + 1;
    spectra.insert(spectra.begin() + static_cast<long>(profile_at), profileMs2());
    for (MSSpectrum& s : spectra) s.getFloatDataArrays().clear();
    exp.setSpectra(std::move(spectra));
    MzPeakFile().store(archive, exp);
    n = exp.size();
  }
  catch (const Exception::BaseException& e)
  {
    std::cerr << "FAIL: cannot write the archive: " << e.what() << "\n";
    return 1;
  }
  check(n > 100, "archive holds the fixture (" + std::to_string(n) + " spectra)");
  const int threads = 4;
  const auto done = [&]() {
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (failures > 0)
    {
      std::cerr << failures << " check(s) failed\n";
      return 1;
    }
    std::cout << "mzpeak_random_test: all checks passed (" << n << " spectra" << (only_threads ? ", F only" : "")
              << ")\n";
    return 0;
  };

  // F. take() and copy() from six std::threads at once; thread 0 alternates with a second instance.
  try
  {
    std::vector<MSSpectrum> ref(n);
    {
      FASTag::MzPeakRandomAccess one(archive, 1);
      one.start({}, {}, FASTag::Centroid::Policy{true});
      PeakPickerHiRes p;
      for (Size i = 0; i < n; ++i) ref[i] = one.take(i, p);
    }
    const std::set<std::size_t> copies = {0, 1, profile_at, n - 1};
    FASTag::MzPeakRandomAccess ra(archive, 1), other(archive, 1);
    ra.start({}, copies, FASTag::Centroid::Policy{true});
    other.start({}, {}, FASTag::Centroid::Policy{true});
    const std::size_t k = 6;
    std::vector<std::thread> team;
    for (std::size_t t = 0; t < k; ++t)
      team.emplace_back([&, t] {
        PeakPickerHiRes p;
        try
        {
          for (Size i = t; i < n; i += k)
          {
            same(ra.take(i, p), ref[i], "F: take(" + std::to_string(i) + ")");
            if (t == 0) same(other.take(i, p), ref[i], "F: the other instance's take(" + std::to_string(i) + ")");
          }
          for (const std::size_t i : copies) same(ra.copy(i), ref[i], "F: copy(" + std::to_string(i) + ")");
        }
        catch (const Exception::BaseException& e)
        {
          check(false, std::string("F: ") + e.what());
        }
      });
    for (std::thread& th : team) th.join();
    check(ra.picked() == 1, "F: picked() counts the profile MS2 once");
    check(other.picked() == (profile_at % k == 0 ? 1u : 0u), "F: the other instance counts its own");
  }
  catch (const Exception::BaseException& e)
  {
    check(false, std::string("F: ") + e.what());
  }
  if (only_threads) return done();

  // The reference: every spectrum as the stream hands it out (one thread, no mask), its copies, its settings.
  std::vector<MSSpectrum> want(n);
  const std::set<std::size_t> probe = {0, 1, 2, 3, ms3_at, profile_at, n - 1};
  std::vector<MSSpectrum> want_copy(n);
  ExperimentalSettings want_settings;
  try
  {
    FASTag::MzPeakStream stream(archive, 2, 16);
    check(stream.size() == n, "stream size()");
    stream.start({}, probe);
    PeakPickerHiRes p;
    for (Size i = 0; i < n; ++i) want[i] = stream.take(i, p);
    stream.finish();
    for (const std::size_t i : probe) want_copy[i] = stream.copy(i);
    want_settings = stream.settings();
    check(stream.picked() == 1, "the stream centroided the profile MS2");
  }
  catch (const Exception::BaseException& e)
  {
    std::cerr << "FAIL: the stream: " << e.what() << "\n";
    return 1;
  }
  check(want[profile_at].getType() == SpectrumSettings::SpectrumType::CENTROID && want[profile_at].size() == 4,
        "the profile MS2 centroids to its four peaks");
  check(want[0].getMSLevel() == 1 && want[0].empty(), "an MS1 comes without peaks");
  check(want[ms3_at].getMSLevel() == 3 && want[ms3_at].empty(), "the MS3 comes without peaks");

  // A. take() on 4 threads, every third spectrum masked out; the copies; the settings.
  try
  {
    std::vector<char> mask(n, 1);
    for (Size i = 2; i < n; i += 3) mask[i] = 0;
    FASTag::MzPeakRandomAccess ra(archive, threads);
    check(std::string(ra.name()) == "random", "name() is random");
    check(ra.size() == n, "size() is the spectrum count");
    check(ra.settings() == want_settings, "the run settings equal the stream's");
    ra.start(mask, probe, FASTag::Centroid::Policy{true});
    std::vector<std::unique_ptr<PeakPickerHiRes>> pickers(threads);
    for (auto& p : pickers) p = std::make_unique<PeakPickerHiRes>();
#pragma omp parallel for num_threads(threads) schedule(FASTAG_MONOTONIC dynamic, 4)
    for (long i = 0; i < static_cast<long>(n); ++i)
    {
      if (!mask[static_cast<Size>(i)]) continue;
      try
      {
        same(ra.take(static_cast<std::size_t>(i), *pickers[static_cast<std::size_t>(threadNum())]),
             want[static_cast<Size>(i)], "take(" + std::to_string(i) + ")");
      }
      catch (const Exception::BaseException& e)
      {
        check(false, "take(" + std::to_string(i) + "): " + e.what());
      }
    }
    ra.finish();
    check(ra.picked() == (mask[profile_at] ? 1u : 0u), "picked() counts the taken profile MS2");
    for (const std::size_t i : probe) same(ra.copy(i), want_copy[i], "copy(" + std::to_string(i) + ")");
    check(!mask[2] && ra.copy(2) == want_copy[2], "a copy outside the mask is read on request");
    check(ra.copy(5).empty() && ra.copy(5).getNativeID().empty(), "no copy outside the probe set");
  }
  catch (const Exception::BaseException& e)
  {
    check(false, std::string("A: ") + e.what());
  }

  // B. read() against readMzPeakSpectra(), on one thread and on four (rounds of 64 x threads: a long list).
  try
  {
    std::vector<std::size_t> idx = {0, 1, 4, ms3_at, profile_at, n - 2};
    for (std::size_t i = 10; i < n; i += 2) idx.push_back(i);
    std::sort(idx.begin(), idx.end());
    idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
    std::vector<MSSpectrum> ref;
    FASTag::readMzPeakSpectra(archive, 2, idx, [&ref](MSSpectrum& s) { ref.push_back(s); });
    for (const int t : {1, threads})
    {
      FASTag::MzPeakRandomAccess ra(archive, t);
      std::vector<MSSpectrum> got;
      ra.read(t, idx, [&got](MSSpectrum& s) { got.push_back(s); }, FASTag::Centroid::Policy{true});
      check(got.size() == idx.size() && ref.size() == idx.size(), "read() hands out every index");
      for (Size k = 0; k < std::min(got.size(), ref.size()); ++k)
        same(got[k], ref[k], "read() " + std::to_string(t) + " threads, spectrum " + std::to_string(idx[k]));
      bool threw = false;
      try
      {
        ra.read(t, {n + 5}, [](MSSpectrum&) {}, FASTag::Centroid::Policy{true});
      }
      catch (const Exception::BaseException&)
      {
        threw = true;
      }
      check(threw, "read() past the end throws");
    }
  }
  catch (const Exception::BaseException& e)
  {
    check(false, std::string("B: ") + e.what());
  }

  // C. probe() against probeMzPeakMetadata(): stopped by MS2 count, by spectra count, not at all.
  for (const FASTag::Acquisition::ProbeLimits lim :
       {FASTag::Acquisition::ProbeLimits{5, 500}, FASTag::Acquisition::ProbeLimits{50, 500},
        FASTag::Acquisition::ProbeLimits{4000, 30}, FASTag::Acquisition::ProbeLimits{4000, 40000},
        FASTag::Acquisition::ProbeLimits{0, 40000}})
  {
    const std::string what = "probe " + std::to_string(lim.max_ms2) + "/" + std::to_string(lim.max_spectra);
    try
    {
      const auto ref = FASTag::probeMzPeakMetadata(archive, lim, 2);
      for (const int t : {1, threads})
      {
        FASTag::MzPeakRandomAccess ra(archive, t);
        const auto got = ra.probe(lim, t);
        check(sameMeta(got, ref), what + ", " + std::to_string(t) + " threads: " + std::to_string(got.size()) +
                                      " MS2, the pass " + std::to_string(ref.size()));
      }
    }
    catch (const Exception::BaseException& e)
    {
      check(false, what + ": " + e.what());
    }
  }

  // D. screen() against screenMzPeakMetadata(): a sparse draw, an ion-trap predicate, with and without limits.
  try
  {
    FASTag::RunQC::InstrumentMap imap;
    const auto keep = [&imap](const MSSpectrum& s) {
      return s.getMSLevel() == 2 && !s.getPrecursors().empty() && FASTag::RunQC::isIonTrap(s, imap);
    };
    std::vector<char> draw(n, 0);
    for (Size i = 0; i < n; i += 3) draw[i] = 1;
    draw[profile_at] = draw[ms3_at] = 1;
    const FASTag::Acquisition::ProbeLimits lim{40, 400};
    for (const FASTag::Acquisition::ProbeLimits* l : {static_cast<const FASTag::Acquisition::ProbeLimits*>(nullptr), &lim})
    {
      const FASTag::MzPeakScreen ref = FASTag::screenMzPeakMetadata(archive, 2, draw, keep, l);
      FASTag::MzPeakRandomAccess ra(archive, threads);
      const FASTag::MzPeakScreen got = ra.screen(threads, draw, keep, l);
      const std::string what = std::string("screen ") + (l ? "with" : "without") + " limits";
      check(!ref.kept.empty() && got.kept == ref.kept,
            what + ": kept " + std::to_string(got.kept.size()) + ", the pass " + std::to_string(ref.kept.size()));
      check(sameMeta(got.ms2, ref.ms2) && (l == nullptr) == ref.ms2.empty(), what + ": the acquisition probe");
    }
    bool threw = false;
    try
    {
      FASTag::MzPeakRandomAccess ra(archive, 1);
      static_cast<void>(ra.screen(1, std::vector<char>(n + 1, 1), keep, nullptr));
    }
    catch (const Exception::ParseError&)
    {
      threw = true;
    }
    check(threw, "screen(): a draw longer than the run throws ParseError");
  }
  catch (const Exception::BaseException& e)
  {
    check(false, std::string("D: ") + e.what());
  }

  // E. Errors.
  {
    const std::string bad = (dir / "bad.mzpeak").string();
    { std::ofstream(bad) << "not an archive"; }
    bool threw = false;
    try
    {
      FASTag::MzPeakRandomAccess ra(bad, 1);
    }
    catch (const Exception::BaseException&)
    {
      threw = true;
    }
    check(threw, "an unreadable archive throws from the constructor");

    // A chromatogram member that cannot be read: the stream reads the chromatograms before any spectrum and fails, so
    // the constructor reads them too and throws (a run exits 3 either way, before any output is opened).
#ifdef FASTAG_HAVE_LIBZIP
    const std::string chrom = (dir / "chromatograms.mzpeak").string();
    fs::copy_file(archive, chrom);
    const std::string why = addUnreadableChromatograms(chrom);
    check(why.empty(), "could not add a chromatogram member: " + why);
    const auto throwsChromatograms = [](const auto& open) {
      try
      {
        open();
      }
      catch (const Exception::BaseException& e)
      {
        return std::string(e.what()).find("chromatograms") != std::string::npos;
      }
      return false;
    };
    if (why.empty())
    {
      check(throwsChromatograms([&] { FASTag::MzPeakRandomAccess ra(chrom, threads); }),
            "an unreadable chromatogram member throws from the constructor");
      check(throwsChromatograms([&] { static_cast<void>(FASTag::MzPeakStream(chrom, 2, 16).size()); }),
            "an unreadable chromatogram member fails the stream");
    }
#else
    std::cerr << "note: no libzip; the chromatogram member case is skipped\n";
#endif

    const std::string damaged = (dir / "damaged.mzpeak").string();
    fs::copy_file(archive, damaged);
    if (!damagePeakMember(damaged))
      check(false, "could not damage the peak member");
    else
    {
      // Every spectrum with peaks: at least one read fails with an OpenMS exception, and none crashes.
      std::size_t failed = 0;
      try
      {
        FASTag::MzPeakRandomAccess ra(damaged, threads);
        ra.start({}, {}, FASTag::Centroid::Policy{true});
        PeakPickerHiRes p;
        for (Size i = 0; i < n; ++i)
        {
          try
          {
            static_cast<void>(ra.take(i, p));
          }
          catch (const Exception::BaseException&)
          {
            ++failed;
          }
        }
        check(failed > 0, "a damaged peak member fails take()");
        std::vector<std::size_t> all(n);
        for (Size i = 0; i < n; ++i) all[i] = i;
        bool read_threw = false;
        try
        {
          ra.read(threads, all, [](MSSpectrum&) {}, FASTag::Centroid::Policy{true});
        }
        catch (const Exception::BaseException&)
        {
          read_threw = true;
        }
        check(read_threw, "a damaged peak member fails read()");
        // copy() of spectra the loop did not take reads them then, and fails where take() did (it returned an empty
        // spectrum, and a run whose tolerance probe met the damage outside its -subsample mask exited 0)
        {
          FASTag::MzPeakRandomAccess rc(damaged, 1);
          std::set<std::size_t> every;
          for (Size i = 0; i < n; ++i) every.insert(i);
          rc.start(std::vector<char>(n, 0), every, FASTag::Centroid::Policy{true});
          rc.finish();
          std::size_t copy_failed = 0;
          for (Size i = 0; i < n; ++i)
          {
            try
            {
              static_cast<void>(rc.copy(i));
            }
            catch (const Exception::BaseException&)
            {
              ++copy_failed;
            }
          }
          check(copy_failed > 0 && copy_failed == failed,
                "a damaged peak member fails copy() of a spectrum not taken where it fails take(): " +
                    std::to_string(copy_failed) + " and " + std::to_string(failed));
        }
        // the metadata stays readable: the probe and the screen
        const FASTag::Acquisition::ProbeLimits lim{4000, 40000};
        check(sameMeta(ra.probe(lim, threads), FASTag::probeMzPeakMetadata(archive, lim, 1)),
              "the probe of a damaged peak member reads the metadata");
      }
      catch (const Exception::BaseException& e)
      {
        check(false, std::string("damaged archive: ") + e.what());
      }
    }
    threw = false;
    try
    {
      FASTag::MzPeakRandomAccess ra(archive, 1);
      PeakPickerHiRes p;
      static_cast<void>(ra.take(n, p));
    }
    catch (const Exception::BaseException&)
    {
      threw = true;
    }
    check(threw, "take() past the end throws");
  }

  return done();
}
#endif
