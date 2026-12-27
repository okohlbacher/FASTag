// MzPeakStream against MzPeakFile::load(), spectrum by spectrum.
//
// The tag TSV ranks intensities and reads one precursor, so byte-identical
// tags do not prove the reader hands out the right spectra. This writes the
// fixture (plus one synthetic profile MS2) as an archive, loads it with
// MzPeakFile as the reference, and takes every spectrum from MzPeakStream the
// way the tagging loop does: from several threads in monotonic chunks, with a
// subsampling mask and a window small enough to make the reader wait. It also
// checks the copies kept for the tolerance probe, readMzPeakSpectra(), the
// error of an unreadable archive, a read error after the size is known (C2:
// finish() reports it, size() does not) and abort(): a take() after it throws, one
// blocked in take() when it comes returns (D2), and the reader stops also
// while it passes spectra outside the mask (E).
// And it checks the metadata-only pass FASTag screens the ion-trap probe's
// candidates and collects the acquisition probe with
// (screenMzPeakMetadata()): spectrum by spectrum, the MS level, the
// precursor and the ion-trap class it gives equal those of a full read, and
// its acquisition probe equals probeMzPeakMetadata()'s (F).
// The read-ahead (G): before the first take(), the reader holds more than
// the window, up to its byte budget and no further; the first take() brings
// the window back, and abort() stops a reader waiting on the budget; with
// a mask, only the spectra in it are held, and the probe's copies are kept.
// The hand-off (H): a spectrum wakes the take() that waits for it, also when
// the takers wait out of order and before the reader starts, and the reader,
// which resumes only once the takers made room for several spectra, never
// waits for a taker that waits for it, also with many takers in chunks of
// one through a small window (H2b); abort() and a read error wake every
// take() still waiting (H3, H4).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "MzPeakStream.h"
#include "SpectrumPull.h"
#include "RunQC.h"
#include "SpectrumSampler.h"
#include "ScanTic.h"

#include <OpenMS/CONCEPT/Exception.h>
#include <OpenMS/FORMAT/MzMLFile.h>
#include <OpenMS/FORMAT/MzPeakFile.h>
#include <OpenMS/KERNEL/MSExperiment.h>
#include <OpenMS/PROCESSING/CENTROIDING/PeakPickerHiRes.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif
// As in FASTag.cpp: chunks in index order (MSVC's OpenMP 2.0 has no modifier,
// and its dynamic schedule is monotonic anyway).
#if defined(_OPENMP) && _OPENMP >= 201511
#define FASTAG_MONOTONIC monotonic:
#else
#define FASTAG_MONOTONIC
#endif

using namespace OpenMS;
namespace fs = std::filesystem;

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

  /// Overwrites 4 KiB in the middle of the stored (uncompressed) member
  /// spectra_peaks.parquet of ZIP archive @p path, found through the central
  /// directory. False when the member is missing or compressed.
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

  /// What MzPeakStream promises for spectrum @p ref: MS1 without peaks,
  /// profile MS2 centroided.
  MSSpectrum expected(const MSSpectrum& ref, PeakPickerHiRes& picker)
  {
    MSSpectrum e = ref;
    if (e.getMSLevel() != 2) e.clear(false);
    FASTag::centroidProfileMs2(e, picker);
    return e;
  }

  void compare(const MSSpectrum& got, const MSSpectrum& want, const std::string& what)
  {
    check(got.getNativeID() == want.getNativeID(), what + ": native id '" + got.getNativeID() + "'");
    check(got.getMSLevel() == want.getMSLevel(), what + ": MS level");
    check(got.getRT() == want.getRT(), what + ": RT");
    check(got.getType() == want.getType(), what + ": spectrum type");
    check(got.size() == want.size(), what + ": " + std::to_string(got.size()) + " peaks, want " +
                                         std::to_string(want.size()));
    bool same = got.size() == want.size();
    for (Size i = 0; same && i < got.size(); ++i)
      same = got[i].getMZ() == want[i].getMZ() && got[i].getIntensity() == want[i].getIntensity();
    check(same, what + ": peaks differ");
    check(got.getPrecursors().size() == want.getPrecursors().size(), what + ": precursor count");
    if (!got.getPrecursors().empty() && !want.getPrecursors().empty())
    {
      check(got.getPrecursors().front().getMZ() == want.getPrecursors().front().getMZ(), what + ": precursor m/z");
      check(got.getPrecursors().front().getCharge() == want.getPrecursors().front().getCharge(),
            what + ": precursor charge");
    }
  }
}

int main()
{
  // Exercise the export hand-off independently of the installed writer API.
  {
    struct ReadError {};
    FASTag::SpectrumPull source([](auto sink) {
      MSSpectrum sp;
      sp.setRT(1);
      sink(sp);
      sp.setRT(2);
      sink(sp);
      throw ReadError{};
    });
    check(source.next()->getRT() == 1, "first borrowed spectrum");
    check(source.next()->getRT() == 2, "second borrowed spectrum");
    try
    {
      source.next();
      check(false, "reader failure must reach writer");
    }
    catch (const ReadError&) {}
  }
  {
    struct WriteError {};
    bool exited = false;
    try
    {
      FASTag::SpectrumPull source([&](auto sink) {
        MSSpectrum sp;
        try
        {
          sink(sp);
          check(false, "cancelled sink must stop the read");
        }
        catch (...)
        {
          exited = true;
          throw;
        }
      });
      source.next();
      throw WriteError{};
    }
    catch (const WriteError&) {}
    check(exited, "writer failure cancels and joins the blocked reader");
  }
  {
    FASTag::SpectrumPull empty([](auto) {});
    check(!empty.next(), "empty reader ends immediately");
  }
  if (!MzPeakFile::isSupported())
  {
    std::cerr << "SKIP: this OpenMS has no mzPeak support\n";
    return 77;
  }
  const fs::path dir = fs::temp_directory_path() / ("fastag-mzpeak-stream-" + std::to_string(std::random_device()()));
  fs::create_directories(dir);
  const std::string archive = (dir / "fixture.mzpeak").string();
  PeakMap ref;
  try
  {
    PeakMap exp;
    MzMLFile().load(std::string(FASTAG_TEST_DATA) + "/Ecoli_MS2_small.mzML", exp);
    // Ion trap MS2 marked centroid; one profile MS2 in the middle exercises
    // the centroiding.
    std::vector<MSSpectrum> spectra(exp.begin(), exp.end());
    spectra.insert(spectra.begin() + static_cast<long>(spectra.size() / 2), profileMs2());
    for (MSSpectrum& s : spectra) s.getFloatDataArrays().clear();
    MSSpectrum survey;
    survey.setMSLevel(1);
    survey.setRT(4322.);
    survey.setNativeID("scan=999999");
    survey.setType(SpectrumSettings::SpectrumType::CENTROID);
    survey.push_back(Peak1D(500., 42.f));
    spectra.push_back(survey);
    exp.setSpectra(std::move(spectra));
    MzPeakFile().store(archive, exp);
    MzPeakFile().load(archive, ref);
  }
  catch (const Exception::BaseException& e)
  {
    std::cerr << "FAIL: cannot write or load the archive: " << e.what() << "\n";
    return 1;
  }
  const Size n = ref.size();
  check(n > 100, "archive holds the fixture (" + std::to_string(n) + " spectra)");

  PeakPickerHiRes picker;
  std::vector<MSSpectrum> want(n);
  Size profile_at = n;
  for (Size i = 0; i < n; ++i)
  {
    want[i] = expected(ref[i], picker);
    if (ref[i].getType() == SpectrumSettings::SpectrumType::PROFILE) profile_at = i;
  }
  check(profile_at < n, "the profile MS2 survived the round trip");
  check(profile_at < n && want[profile_at].getType() == SpectrumSettings::SpectrumType::CENTROID
            && want[profile_at].size() == 4,
        "the profile MS2 centroids to its four peaks");

  // A. Every third spectrum masked out, a window of 5, 4 threads.
  {
    std::vector<char> mask(n, 1);
    for (Size i = 0; i < n; i += 3) mask[i] = 0;
    const std::set<std::size_t> probe = {0, 1, 2, profile_at, n - 1};
    FASTag::MzPeakStream stream(archive, 2, 5);
    check(stream.size() == n, "size() is the spectrum count");
    stream.start(mask, probe);
    const int threads = 4;
    std::vector<std::unique_ptr<PeakPickerHiRes>> pickers(threads);
    for (auto& p : pickers) p = std::make_unique<PeakPickerHiRes>();
#pragma omp parallel for num_threads(threads) schedule(FASTAG_MONOTONIC dynamic, 4)
    for (long i = 0; i < static_cast<long>(n); ++i)
    {
      if (!mask[static_cast<Size>(i)]) continue;
#ifdef _OPENMP
      PeakPickerHiRes& p = *pickers[static_cast<size_t>(omp_get_thread_num())];
#else
      PeakPickerHiRes& p = *pickers[0];
#endif
      try
      {
        compare(stream.take(static_cast<std::size_t>(i), p), want[static_cast<Size>(i)],
                "spectrum " + std::to_string(i));
      }
      catch (const Exception::BaseException& e)
      {
        check(false, std::string("take(") + std::to_string(i) + "): " + e.what());
      }
    }
    stream.finish();
    check(stream.picked() == (mask[profile_at] ? 1u : 0u), "picked() counts the taken profile MS2");
    for (const std::size_t i : probe) compare(stream.copy(i), want[i], "copy " + std::to_string(i));
    check(stream.copy(3).empty() && stream.copy(3).getNativeID().empty(), "no copy outside the probe set");
  }

  // The QC path keeps the peak array when the archive lacks a usable TIC.
  {
    FASTag::MzPeakStream stream(archive, 2, 5, 0, /*monitor=*/true);
    check(stream.size() == n, "QC stream size");
    stream.start({}, {}, FASTag::Centroid::Policy{true});
    for (Size i = 0; i < n; ++i)
    {
      const auto scan = stream.take(i, picker);
      if (i == n-1)
      {
        const double tic = FASTag::RunQC::embeddedTic(scan);
        check(scan.getMSLevel() == 1 && (std::isfinite(tic) ? tic == 42 :
              scan.size() == 1 && scan[0].getIntensity() == 42), "MS1 TIC or fallback peaks");
      }
    }
    stream.finish();
  }
  // B. readMzPeakSpectra: a subset, in order.
  {
    const std::vector<std::size_t> idx = {1, 4, profile_at, n - 2};
    std::vector<MSSpectrum> got;
    FASTag::readMzPeakSpectra(archive, 3, idx, [&got](MSSpectrum& s) { got.push_back(s); });
    check(got.size() == idx.size(), "readMzPeakSpectra hands out every index");
    for (Size k = 0; k < std::min(got.size(), idx.size()); ++k)
    {
      MSSpectrum w = ref[idx[k]];
      FASTag::centroidProfileMs2(w, picker);
      compare(got[k], w, "readMzPeakSpectra " + std::to_string(idx[k]));
    }
    bool threw = false;
    try
    {
      FASTag::readMzPeakSpectra(archive, 1, {n + 5}, [](MSSpectrum&) {});
    }
    catch (const Exception::BaseException&)
    {
      threw = true;
    }
    check(threw, "readMzPeakSpectra past the end throws");
  }

  // C. An unreadable archive: size() throws, it does not hang or report 0.
  {
    const std::string bad = (dir / "bad.mzpeak").string();
    { std::ofstream(bad) << "not an archive"; }
    bool threw = false;
    try
    {
      FASTag::MzPeakStream stream(bad, 1, 8);
      static_cast<void>(stream.size());
    }
    catch (const Exception::BaseException&)
    {
      threw = true;
    }
    check(threw, "an unreadable archive throws from size()");
  }

  // C2. A read error after the size is known (the peak member damaged in its
  // middle, as test/mzpeak_passes_test.sh damages it): finish() reports it,
  // size() does not. FASTag starts the stream at the open and asks size()
  // again later; a size() that rethrew would let a decode error pre-empt the
  // acquisition check (exit 3 instead of 11 on a raw-DIA run). Asked after
  // finish(), when the error is certainly set, so not timing-dependent.
  {
    const std::string damaged = (dir / "damaged.mzpeak").string();
    fs::copy_file(archive, damaged, fs::copy_options::overwrite_existing);
    const bool ok = damagePeakMember(damaged);
    check(ok, "the fixture archive's peak member is stored and could be damaged");
    if (ok)
    {
      FASTag::MzPeakStream stream(damaged, 1, 8);
      std::size_t first = 0;
      try
      {
        first = stream.size();
      }
      catch (const Exception::BaseException& e)
      {
        check(false, std::string("damaged peaks: size() before start() threw: ") + e.what());
      }
      check(first == n, "damaged peaks: size() is the spectrum count");
      // Every spectrum outside the mask: the reader holds none and runs on
      // into the damaged peaks without a taker.
      stream.start(std::vector<char>(n, 0), {});
      bool threw = false;
      try
      {
        stream.finish();
      }
      catch (const Exception::BaseException&)
      {
        threw = true;
      }
      check(threw, "damaged peaks: finish() reports the read error");
      try
      {
        check(stream.size() == n, "damaged peaks: size() after the error is still the spectrum count");
      }
      catch (const Exception::BaseException& e)
      {
        check(false, std::string("damaged peaks: size() after the read error threw: ") + e.what());
      }
    }
  }

  // D. abort(): a waiting take() throws, and the reader stops.
  {
    FASTag::MzPeakStream stream(archive, 1, 2);
    static_cast<void>(stream.size());
    stream.start({});
    PeakPickerHiRes p;
    static_cast<void>(stream.take(0, p));
    stream.abort();
    bool threw = false;
    try
    {
      static_cast<void>(stream.take(n - 1, p));
    }
    catch (const Exception::BaseException&)
    {
      threw = true;
    }
    check(threw, "take() after abort() throws");
    stream.finish();
  }

  // D2. abort() wakes a taker blocked in take(): before start() the reader
  // waits at the header, so take(0) blocks until the abort. Bounded: a lost
  // wake-up fails the check instead of hanging the test.
  {
    FASTag::MzPeakStream stream(archive, 1, 2);
    static_cast<void>(stream.size());
    auto taker = std::async(std::launch::async, [&stream] {
      PeakPickerHiRes p;
      try
      {
        static_cast<void>(stream.take(0, p));
      }
      catch (const Exception::BaseException&)
      {
        return true;
      }
      return false;
    });
    // Give the taker time to block; if it is late, it takes after the abort (D).
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    stream.abort();
    if (taker.wait_for(std::chrono::seconds(30)) != std::future_status::ready)
    {
      std::cerr << "FAIL: a take() blocked when abort() came did not return within 30 s\n";
      std::_Exit(1);
    }
    check(taker.get(), "a take() blocked when abort() came throws");
    stream.finish();
  }

  // E. abort() while the reader passes spectra outside the mask: it stops at
  // the next spectrum, not at the end of the run. A spectrum outside the mask
  // takes no lock, so the reader used to check for an abort only at the next
  // spectrum in the mask (FASTag starts the stream at the open, and a refusal
  // before the loop aborts it).
  {
    // E1. The consumer, called as MzPeakFile calls it, after an abort: a
    // spectrum outside the mask ends the read (the reader thread is gone,
    // aborted while it waited for start()).
    FASTag::MzPeakStream stream(archive, 1, 4);
    static_cast<void>(stream.size());
    stream.abort();
    stream.finish();
    stream.start(std::vector<char>(n, 0));
    MSSpectrum s = ref[1];
    bool threw = false;
    try
    {
      stream.consumeSpectrum(s);
    }
    catch (...)
    {
      threw = true;
    }
    check(threw, "after abort(), a spectrum outside the mask ends the read");
    check(stream.passed() == 0, "after abort(), no spectrum is passed (" + std::to_string(stream.passed()) + ")");

    // E2. End to end, on a run of many decode batches (MzPeakFile decodes
    // 2,048 spectra at a time): only spectrum 0 is in the mask. Once it is
    // taken, the reader passes the rest of the run outside the mask; abort()
    // and finish() right after must return (bounded, not a hang). How far
    // the reader got is timing (it may even reach the end first), so it is
    // reported, not checked: E1 is the precise guard of the abort check.
    const std::string big = (dir / "big.mzpeak").string();
    const Size nb = 16 * 2048 + 1;
    try
    {
      PeakMap exp;
      std::vector<MSSpectrum> spectra(nb);
      for (Size i = 0; i < nb; ++i)
      {
        MSSpectrum& t = spectra[i];
        t.setMSLevel(2);
        t.setRT(static_cast<double>(i));
        t.setNativeID("index=" + std::to_string(i));
        Precursor p;
        p.setMZ(500.0 + static_cast<double>(i % 100));
        p.setCharge(2);
        t.getPrecursors().push_back(p);
        for (const double mz : {200.1, 300.2, 400.3, 500.4}) t.push_back(Peak1D(mz, 100.0f));
      }
      exp.setSpectra(std::move(spectra));
      MzPeakFile().store(big, exp);
    }
    catch (const Exception::BaseException& e)
    {
      check(false, std::string("cannot write the many-batch archive: ") + e.what());
    }
    try
    {
      FASTag::MzPeakStream bigs(big, 1, 1);
      check(bigs.size() == nb, "the many-batch archive holds its spectra");
      std::vector<char> mask(nb, 0);
      mask[0] = 1;
      bigs.start(mask);
      PeakPickerHiRes p;
      static_cast<void>(bigs.take(0, p));
      auto stop = std::async(std::launch::async, [&bigs] {
        bigs.abort();
        bigs.finish();
      });
      if (stop.wait_for(std::chrono::seconds(120)) != std::future_status::ready)
      {
        std::cerr << "FAIL: abort() and finish() did not return within 120 s\n";
        std::_Exit(1);
      }
      stop.get();
      std::cout << "E2: the reader passed " << bigs.passed() << " of " << nb << " spectra before it stopped\n";
    }
    catch (const Exception::BaseException& e)
    {
      check(false, std::string("the many-batch archive: ") + e.what());
    }
  }

  // F. The metadata-only pass (screenMzPeakMetadata) against a full read, for
  // every spectrum: MS level, precursor present, ion-trap class. FASTag
  // decodes the ion-trap probe's candidates with peaks only when this pass
  // classes them ion trap, so an OpenMS whose MzPeakFile set any of these
  // only on the peak decode would drop candidates silently; this fails then.
  // On the archive above (MS2 with an ion-trap filter string, the synthetic
  // profile MS2 without one: classed by the run's Orbitrap) and on a mixed
  // one: ion-trap, FTMS and no filter string, MS1 between, one MS2 without
  // a precursor. With limits, the same pass collects exactly the acquisition
  // probe's MS2 (probeMzPeakMetadata()), whose limits count MS2 only.
  {
    const std::string mixed = (dir / "mixed.mzpeak").string();
    try
    {
      PeakMap exp;
      MzMLFile().load(std::string(FASTAG_TEST_DATA) + "/Ecoli_MS2_small.mzML", exp);
      std::vector<MSSpectrum> spectra;
      Size k = 0;
      for (MSSpectrum s : exp)
      {
        s.getFloatDataArrays().clear();
        if (k % 10 == 0)
        {
          MSSpectrum ms1;
          ms1.setMSLevel(1);
          ms1.setRT(s.getRT() - 0.5);
          ms1.setNativeID("ms1=" + std::to_string(k));
          ms1.push_back(Peak1D(600.0, 1e4f));
          spectra.push_back(ms1);
        }
        if (k % 3 == 1) s.setMetaValue("filter string", "FTMS + c NSI d Full ms2 500.00@hcd30.00 [100.00-1500.00]");
        else if (k % 3 == 2) s.removeMetaValue("filter string");
        if (k == 7) s.getPrecursors().clear();
        spectra.push_back(s);
        ++k;
      }
      exp.setSpectra(std::move(spectra));
      MzPeakFile().store(mixed, exp);
    }
    catch (const Exception::BaseException& e)
    {
      check(false, std::string("cannot write the mixed archive: ") + e.what());
    }
    for (const std::string& path : {archive, mixed})
    {
      const std::string name = fs::path(path).filename().string();
      PeakMap full;
      try
      {
        MzPeakFile().load(path, full);
      }
      catch (const Exception::BaseException& e)
      {
        check(false, name + ": " + e.what());
        continue;
      }
      const Size m = full.size();
      // The run's analyser map as FASTag builds it for mzPeak (Probe::analyzerMap without an mzML head).
      FASTag::RunQC::InstrumentMap map;
      map.run_default = FASTag::RunQC::lastAnalyzerOf(full.getInstrument());
      struct Head
      {
        std::string id;
        int level = 0;
        bool precursor = false, itms = false;
      };
      const auto head = [&map](const MSSpectrum& s) {
        return Head{s.getNativeID(), static_cast<int>(s.getMSLevel()), !s.getPrecursors().empty(),
                    FASTag::RunQC::isIonTrap(s, map)};
      };
      std::vector<Head> meta, read;
      std::vector<std::size_t> all(m);
      std::iota(all.begin(), all.end(), std::size_t{0});
      FASTag::MzPeakScreen sc;
      try
      {
        sc = FASTag::screenMzPeakMetadata(path, 2, std::vector<char>(m, 1), [&](const MSSpectrum& s) {
          meta.push_back(head(s));
          return true;
        });
        FASTag::readMzPeakSpectra(path, 2, all, [&](MSSpectrum& s) { read.push_back(head(s)); });
      }
      catch (const Exception::BaseException& e)
      {
        check(false, name + ": " + e.what());
      }
      check(sc.kept == all, name + ": the screen hands every drawn spectrum to its predicate, in order");
      check(meta.size() == m && read.size() == m, name + ": both passes read every spectrum");
      Size itms = 0, ms1 = 0, no_precursor = 0;
      for (Size i = 0; i < std::min({m, meta.size(), read.size()}); ++i)
      {
        const std::string what = name + " spectrum " + std::to_string(i) + " '" + read[i].id + "'";
        check(meta[i].id == read[i].id, what + ": native id");
        check(meta[i].level == read[i].level, what + ": MS level");
        check(meta[i].precursor == read[i].precursor, what + ": precursor present");
        check(meta[i].itms == read[i].itms, what + ": ion-trap class");
        itms += read[i].level == 2 && read[i].itms;
        ms1 += read[i].level == 1;
        no_precursor += read[i].level == 2 && !read[i].precursor;
      }
      const Size ms2 = m - ms1;
      check(itms > 0 && itms < ms2, name + ": both classes present (" + std::to_string(itms) + " of " +
                                       std::to_string(ms2) + " MS2 ion trap)");
      if (path == mixed) check(ms1 > 0 && no_precursor == 1, "mixed: MS1 and one MS2 without a precursor present");

      // A sparse draw and a predicate that rejects drawn spectra (as FASTag's
      // ion-trap screen: MS2, a precursor, ion trap): kept is exactly the
      // drawn spectra the predicate accepts, by index.
      if (read.size() == m)
      {
        const FASTag::SampleMask draw = FASTag::sampleByCount(m, m / 3, 7);
        std::vector<std::size_t> want;
        for (Size i = 0; i < m; ++i)
          if (draw[i] && read[i].level == 2 && read[i].precursor && read[i].itms) want.push_back(i);
        try
        {
          const FASTag::MzPeakScreen sparse = FASTag::screenMzPeakMetadata(path, 2, draw, [&](const MSSpectrum& s) {
            return s.getMSLevel() == 2 && !s.getPrecursors().empty() && FASTag::RunQC::isIonTrap(s, map);
          });
          const Size drawn = static_cast<Size>(std::count(draw.begin(), draw.end(), char(1)));
          // (on the mixed archive: on the fixture every drawn spectrum may be ion trap)
          check(!want.empty() && (path != mixed || want.size() < drawn),
                name + ": the sparse draw has kept and rejected spectra (" + std::to_string(want.size()) + " of " +
                    std::to_string(drawn) + ")");
          check(sparse.kept == want, name + ": sparse draw, kept " + std::to_string(sparse.kept.size()) +
                                         " spectra, want the " + std::to_string(want.size()) +
                                         " drawn ion-trap MS2 with a precursor");
        }
        catch (const Exception::BaseException& e)
        {
          check(false, name + " sparse draw: " + e.what());
        }
      }

      // The acquisition probe, under limits that stop it by MS2 count, by
      // spectra count, and not at all.
      for (const FASTag::Acquisition::ProbeLimits lim :
           {FASTag::Acquisition::ProbeLimits{50, 500}, FASTag::Acquisition::ProbeLimits{4000, 30},
            FASTag::Acquisition::ProbeLimits{4000, 40000}})
      {
        const std::string what = name + " probe " + std::to_string(lim.max_ms2) + "/" + std::to_string(lim.max_spectra);
        try
        {
          const FASTag::MzPeakScreen one = FASTag::screenMzPeakMetadata(
              path, 2, std::vector<char>(m, 0), [](const MSSpectrum&) { return true; }, &lim);
          const std::vector<FASTag::Acquisition::Ms2Meta> want = FASTag::probeMzPeakMetadata(path, lim, 2);
          check(one.kept.empty(), what + ": nothing drawn, nothing kept");
          check(!want.empty() && one.ms2.size() == want.size(),
                what + ": " + std::to_string(one.ms2.size()) + " MS2, the probe " + std::to_string(want.size()));
          bool same = one.ms2.size() == want.size();
          for (Size i = 0; same && i < want.size(); ++i)
          {
            const auto& a = one.ms2[i];
            const auto& b = want[i];
            same = a.x == b.x && a.target == b.target && a.lower == b.lower && a.upper == b.upper &&
                   a.charge == b.charge && a.im == b.im && a.provenance == b.provenance;
          }
          check(same, what + ": the same MS2 metadata, in order");
        }
        catch (const Exception::BaseException& e)
        {
          check(false, what + ": " + e.what());
        }
      }
    }
    // A draw of another length than the run is an error, not a silent shift.
    bool threw = false;
    try
    {
      static_cast<void>(FASTag::screenMzPeakMetadata(archive, 1, std::vector<char>(n + 1, 1),
                                                     [](const MSSpectrum&) { return true; }));
    }
    catch (const Exception::ParseError&)
    {
      threw = true;
    }
    check(threw, "a draw longer than the run throws ParseError");
  }

  // E. MS1 spectra keep their place in the run, without peaks; with an OpenMS that can skip them
  // (PeakFileOptions::setSkipPeaksMSLevels) OpenMS hands out none of their peaks, to the stream or to readMzPeakSpectra.
  {
    PeakMap mixed;
    for (Size i = 0; i < 8; ++i)
    {
      MSSpectrum s = ref[i];
      if (i % 2 == 0)
      {
        s.setMSLevel(1);
        s.setPrecursors({});
      }
      check(!s.empty(), "MS1 archive: spectrum " + std::to_string(i) + " has peaks");
      mixed.addSpectrum(s);
    }
    const std::string ms1 = (dir / "ms1.mzpeak").string();
    MzPeakFile().store(ms1, mixed);
    // per pass, the MS1 spectra OpenMS handed out with peaks: none where it skips them, else all four
#ifdef FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS
    const std::size_t ms1_decoded = 0;
#else
    const std::size_t ms1_decoded = 4;
#endif
    std::size_t before = FASTag::mzPeakPasses().ms1_with_peaks;
    {
      FASTag::MzPeakStream stream(ms1, 2, 3);
      check(stream.size() == mixed.size(), "MS1 archive: size() counts the MS1 spectra");
      stream.start({}, {});
      PeakPickerHiRes p;
      for (Size i = 0; i < mixed.size(); ++i)
      {
        const MSSpectrum got = stream.take(i, p);
        check(got.getMSLevel() == mixed[i].getMSLevel(), "MS1 archive: spectrum " + std::to_string(i) + " MS level");
        check(got.getMSLevel() == 2 ? got.size() == mixed[i].size() : got.empty(),
              "MS1 archive: spectrum " + std::to_string(i) + ": MS2 with peaks, MS1 without");
      }
      stream.finish();
    }
    std::size_t decoded = FASTag::mzPeakPasses().ms1_with_peaks - before;
    check(decoded == ms1_decoded, "MS1 archive: the stream got " + std::to_string(decoded) + " MS1 with peaks");
    before = FASTag::mzPeakPasses().ms1_with_peaks;
    std::vector<MSSpectrum> got;
    FASTag::readMzPeakSpectra(ms1, 2, {1, 3, 5, 7}, [&got](MSSpectrum& s) { got.push_back(s); });
    check(got.size() == 4, "MS1 archive: readMzPeakSpectra hands out the MS2");
    for (Size k = 0; k < got.size(); ++k)
    {
      check(got[k].getNativeID() == mixed[2 * k + 1].getNativeID() && got[k].size() == mixed[2 * k + 1].size(),
            "MS1 archive: MS2 " + std::to_string(k) + " read whole, in place");
    }
    decoded = FASTag::mzPeakPasses().ms1_with_peaks - before;
    check(decoded == ms1_decoded, "MS1 archive: readMzPeakSpectra got " + std::to_string(decoded) + " MS1 with peaks");
  }

  // G. The read-ahead. FASTag starts the stream at the open, and its loop
  // takes the first spectrum only after the acquisition check's own pass
  // over the archive: bounded by the window alone, the reader waited
  // through it.
  {
    // How many spectra the stream holds once its reader stops: polled until
    // the count has not moved for 0.5 s (bounded; 0 or 1 counts as not yet
    // started, a reader at its budget holds more).
    const auto settled = [](const FASTag::MzPeakStream& s) {
      std::size_t last = s.held(), still = 0;
      for (int k = 0; k < 3000 && (last <= 1 || still < 25); ++k)
      {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const std::size_t now = s.held();
        still = now == last ? still + 1 : 0;
        last = now;
      }
      return last;
    };
    // G1. With a budget the run fits in, the reader holds every spectrum
    // before the first take(), though the window is 2; then the takers get
    // them all, right. Without a budget, the window holds.
    {
      FASTag::MzPeakStream stream(archive, 2, 2, std::size_t(1) << 30);
      static_cast<void>(stream.size());
      stream.start({}, {});
      const std::size_t held = settled(stream);
      check(held == n, "read-ahead: " + std::to_string(held) + " of " + std::to_string(n) +
                           " spectra held before the first take(), window 2");
      std::vector<std::unique_ptr<PeakPickerHiRes>> pickers(4);
      for (auto& p : pickers) p = std::make_unique<PeakPickerHiRes>();
#pragma omp parallel for num_threads(4) schedule(FASTAG_MONOTONIC dynamic, 4)
      for (long i = 0; i < static_cast<long>(n); ++i)
      {
#ifdef _OPENMP
        PeakPickerHiRes& p = *pickers[static_cast<size_t>(omp_get_thread_num())];
#else
        PeakPickerHiRes& p = *pickers[0];
#endif
        try
        {
          compare(stream.take(static_cast<std::size_t>(i), p), want[static_cast<Size>(i)],
                  "read-ahead spectrum " + std::to_string(i));
        }
        catch (const Exception::BaseException& e)
        {
          check(false, std::string("read-ahead take(") + std::to_string(i) + "): " + e.what());
        }
      }
      stream.finish();
    }
    {
      FASTag::MzPeakStream stream(archive, 2, 2);
      static_cast<void>(stream.size());
      stream.start({}, {});
      const std::size_t held = settled(stream);
      check(held == 2, "no read-ahead: the window holds " + std::to_string(held) + " spectra, want 2");
      stream.abort();
      stream.finish();
    }

    // G2. A budget smaller than the run (the many-batch archive of E2, its
    // spectra about 1.5 KB each by heldBytes()): the reader stops at it; the
    // first take() ends the read-ahead, and the reader goes on within the
    // window (1) to the end of the run.
    const std::string big = (dir / "big.mzpeak").string();
    const Size nb = 16 * 2048 + 1;
    constexpr std::size_t budget = 64 * 1024;
    try
    {
      FASTag::MzPeakStream stream(big, 2, 1, budget);
      check(stream.size() == nb, "budget: the many-batch archive holds its spectra");
      stream.start({}, {});
      const std::size_t held = settled(stream);
      // each spectrum counts at least 1 KiB, so at most budget / 1 KiB + 1 are held
      check(held > 1 && held <= budget / 1024 + 1,
            "budget: " + std::to_string(held) + " spectra held before the first take(), want 2-65");
      PeakPickerHiRes p;
      Size right = 0;
      for (Size i = 0; i < nb; ++i) right += stream.take(i, p).getNativeID() == "index=" + std::to_string(i);
      check(right == nb, "budget: " + std::to_string(right) + " of " + std::to_string(nb) + " spectra taken right");
      check(stream.held() == 0, "budget: nothing held at the end");
      stream.finish();
    }
    catch (const Exception::BaseException& e)
    {
      check(false, std::string("budget: ") + e.what());
    }

    // G3. abort() while the reader waits on the budget (bounded, not a hang).
    try
    {
      FASTag::MzPeakStream stream(big, 2, 1, budget);
      static_cast<void>(stream.size());
      stream.start({}, {});
      const std::size_t held = settled(stream);
      check(held > 1 && held < nb, "budget abort: the reader waits on the budget (" + std::to_string(held) + " held)");
      auto stop = std::async(std::launch::async, [&stream] {
        stream.abort();
        stream.finish();
      });
      if (stop.wait_for(std::chrono::seconds(120)) != std::future_status::ready)
      {
        std::cerr << "FAIL: abort() of a reader waiting on its budget did not return within 120 s\n";
        std::_Exit(1);
      }
      stop.get();
    }
    catch (const Exception::BaseException& e)
    {
      check(false, std::string("budget abort: ") + e.what());
    }
    // G4. The read-ahead as FASTag starts it, with a subsampling mask and the
    // tolerance probe's copies: only the spectra in the mask are held, the
    // copies are kept, and the takers get every spectrum in the mask, right.
    {
      std::vector<char> mask(n, 0);
      Size in_mask = 0;
      for (Size i = 0; i < n; ++i)
      {
        mask[i] = i % 3 != 0;
        in_mask += mask[i] ? 1 : 0;
      }
      const std::set<std::size_t> probe = {1, 3, profile_at};
      FASTag::MzPeakStream stream(archive, 2, 2, std::size_t(1) << 30);
      static_cast<void>(stream.size());
      stream.start(mask, probe);
      const std::size_t held = settled(stream);
      check(held == in_mask, "read-ahead with a mask: " + std::to_string(held) + " spectra held, want the " +
                                 std::to_string(in_mask) + " in the mask");
      for (const std::size_t i : probe)
        if (i < n) compare(stream.copy(i), want[i], "read-ahead copy " + std::to_string(i));
      PeakPickerHiRes p;
      for (Size i = 0; i < n; ++i)
        if (mask[i]) compare(stream.take(i, p), want[i], "read-ahead with a mask, spectrum " + std::to_string(i));
      check(stream.held() == 0, "read-ahead with a mask: nothing held at the end");
      stream.finish();
    }
    check(FASTag::MzPeakStream::readAheadBudget() > 0 &&
              FASTag::MzPeakStream::readAheadBudget() <= (std::size_t(2) << 30),
          "readAheadBudget() is known and at most 2 GiB (" + std::to_string(FASTag::MzPeakStream::readAheadBudget()) +
              ")");
  }

  // H. The hand-off. Bounded: a lost wake-up fails instead of hanging.
  {
    const auto bounded = [](const char* what, auto&& f) {
      auto run = std::async(std::launch::async, f);
      if (run.wait_for(std::chrono::seconds(300)) != std::future_status::ready)
      {
        std::cerr << "FAIL: " << what << ": a take() was not woken within 300 s\n";
        std::_Exit(1);
      }
      run.get();
    };
    // H1. 8 takers, each taking every 8th spectrum from the end of the run
    // backwards, all blocked before start(): each wait is for another index,
    // and the latest wants are woken first in no order the reader knows.
    bounded("out of order", [&] {
      FASTag::MzPeakStream stream(archive, 2, n);
      static_cast<void>(stream.size());
      constexpr int T = 8;
      std::vector<std::future<Size>> takers;
      for (int t = 0; t < T; ++t)
        takers.push_back(std::async(std::launch::async, [&, t] {
          PeakPickerHiRes p;
          Size right = 0;
          for (long i = static_cast<long>(n) - 1 - t; i >= 0; i -= T)
          {
            try
            {
              const MSSpectrum got = stream.take(static_cast<std::size_t>(i), p);
              compare(got, want[static_cast<Size>(i)], "out of order " + std::to_string(i));
              right += got.getNativeID() == want[static_cast<Size>(i)].getNativeID();
            }
            catch (const Exception::BaseException& e)
            {
              check(false, "out of order take(" + std::to_string(i) + "): " + e.what());
            }
          }
          return right;
        }));
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      stream.start({}, {});
      Size right = 0;
      for (auto& f : takers) right += f.get();
      check(right == n, "out of order: " + std::to_string(right) + " of " + std::to_string(n) + " spectra taken right");
      stream.finish();
    });
    // H2. Many takers in monotonic chunks (as FASTag's loop) through a window
    // smaller than their chunks together, on the many-batch archive: the
    // reader waits for room again and again, and every spectrum arrives.
    bounded("small window", [&] {
      const std::string big = (dir / "big.mzpeak").string();
      const Size nb = 16 * 2048 + 1;
      FASTag::MzPeakStream stream(big, 2, 300);
      check(stream.size() == nb, "small window: the many-batch archive holds its spectra");
      stream.start({}, {});
      constexpr int T = 16;
      std::vector<std::unique_ptr<PeakPickerHiRes>> pickers(T);
      for (auto& p : pickers) p = std::make_unique<PeakPickerHiRes>();
      Size right = 0;
#pragma omp parallel for num_threads(T) schedule(FASTAG_MONOTONIC dynamic, 64) reduction(+ : right)
      for (long i = 0; i < static_cast<long>(nb); ++i)
      {
#ifdef _OPENMP
        PeakPickerHiRes& p = *pickers[static_cast<size_t>(omp_get_thread_num())];
#else
        PeakPickerHiRes& p = *pickers[0];
#endif
        try
        {
          right += stream.take(static_cast<std::size_t>(i), p).getNativeID() == "index=" + std::to_string(i);
        }
        catch (const Exception::BaseException& e)
        {
          check(false, "small window take(" + std::to_string(i) + "): " + e.what());
        }
      }
      check(right == nb, "small window: " + std::to_string(right) + " of " + std::to_string(nb) + " taken right");
      stream.finish();
    });
    // H2b. The same with 32 takers in chunks of 1 through a window of 33:
    // the reader waits for room again and again (until 29 are held), and
    // the take() that brings the count there wakes it; a lost wake-up hangs
    // (bounded). Three rounds.
    bounded("32 takers, window 33", [&] {
      const std::string big = (dir / "big.mzpeak").string();
      const Size nb = 16 * 2048 + 1;
      for (int round = 0; round < 3; ++round)
      {
        FASTag::MzPeakStream stream(big, 2, 33);
        static_cast<void>(stream.size());
        stream.start({}, {});
        constexpr int T = 32;
        std::vector<std::unique_ptr<PeakPickerHiRes>> pickers(T);
        for (auto& p : pickers) p = std::make_unique<PeakPickerHiRes>();
        Size right = 0;
#pragma omp parallel for num_threads(T) schedule(FASTAG_MONOTONIC dynamic, 1) reduction(+ : right)
        for (long i = 0; i < static_cast<long>(nb); ++i)
        {
#ifdef _OPENMP
          PeakPickerHiRes& p = *pickers[static_cast<size_t>(omp_get_thread_num())];
#else
          PeakPickerHiRes& p = *pickers[0];
#endif
          try
          {
            right += stream.take(static_cast<std::size_t>(i), p).getNativeID() == "index=" + std::to_string(i);
          }
          catch (const Exception::BaseException& e)
          {
            check(false, "32 takers, window 33: take(" + std::to_string(i) + "): " + e.what());
          }
        }
        check(right == nb, "32 takers, window 33: " + std::to_string(right) + " of " + std::to_string(nb) + " taken right");
        check(stream.held() == 0, "32 takers, window 33: nothing held at the end");
        stream.finish();
      }
    });
    // H3. abort() while the reader waits for room (one spectrum taken, the
    // window full) and four takers wait, out of order, for spectra the
    // reader has not reached: every one of them throws, and finish() returns.
    bounded("abort with waiting takers", [&] {
      const std::string big = (dir / "big.mzpeak").string();
      const Size nb = 16 * 2048 + 1;
      FASTag::MzPeakStream stream(big, 2, 8);
      check(stream.size() == nb, "abort with waiting takers: the many-batch archive holds its spectra");
      stream.start({}, {});
      PeakPickerHiRes p;
      static_cast<void>(stream.take(0, p));
      for (int k = 0; k < 500 && stream.held() < 8; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(20));
      check(stream.held() == 8,
            "abort with waiting takers: the reader fills the window (" + std::to_string(stream.held()) + " held)");
      std::vector<std::future<bool>> takers;
      for (const Size i : {nb - 1, Size(5000), nb / 2, Size(20000)})
        takers.push_back(std::async(std::launch::async, [&stream, i] {
          PeakPickerHiRes q;
          try
          {
            static_cast<void>(stream.take(i, q));
          }
          catch (const Exception::BaseException&)
          {
            return true;
          }
          return false;
        }));
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      stream.abort();
      for (auto& t : takers) check(t.get(), "abort with waiting takers: a take() blocked when abort() came throws");
      stream.finish();
    });
    // H4. A read error wakes the takers that wait for spectra the reader
    // never reaches (the peak member damaged as in C2; the window holds the
    // run, so the reader never waits for room): each returns its spectrum,
    // right, or throws, and the last one throws.
    {
      const std::string damaged = (dir / "damaged-takers.mzpeak").string();
      fs::copy_file(archive, damaged, fs::copy_options::overwrite_existing);
      if (damagePeakMember(damaged))
        bounded("read error with waiting takers", [&] {
          FASTag::MzPeakStream stream(damaged, 1, n);
          static_cast<void>(stream.size());
          std::vector<std::future<bool>> takers;
          const std::vector<Size> wants = {n - 1, n - 2, n / 2 + 1, 0};
          for (const Size i : wants)
            takers.push_back(std::async(std::launch::async, [&, i] {
              PeakPickerHiRes q;
              try
              {
                compare(stream.take(i, q), want[i], "read error with waiting takers, spectrum " + std::to_string(i));
              }
              catch (const Exception::BaseException&)
              {
                return true;
              }
              return false;
            }));
          std::this_thread::sleep_for(std::chrono::milliseconds(200));
          stream.start({}, {});
          check(takers[0].get(), "read error with waiting takers: the take() of the last spectrum throws");
          for (std::size_t k = 1; k < takers.size(); ++k) static_cast<void>(takers[k].get());
          bool threw = false;
          try
          {
            stream.finish();
          }
          catch (const Exception::BaseException&)
          {
            threw = true;
          }
          check(threw, "read error with waiting takers: finish() reports the read error");
        });
    }
  }

  std::error_code ec;
  fs::remove_all(dir, ec);
  if (failures > 0)
  {
    std::cerr << "mzpeak_stream_test: " << failures << " checks FAILED\n";
    return 1;
  }
  std::cout << "mzpeak_stream_test: all checks passed (" << n << " spectra)\n";
  return 0;
}
