// mzPeak input for FASTag, through OpenMS's MzPeakFile.
//
// MzPeakFile reads an archive front to back: transform() hands the spectra to
// a consumer in file order, decoded in parallel batches. FASTag's tagging loop
// pulls spectra by index from many threads, so MzPeakStream runs transform()
// on a thread of its own and holds a bounded window of decoded spectra that
// the tagging threads take by index.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "Acquisition.h"

#include <OpenMS/INTERFACES/IMSDataConsumer.h>
#include <OpenMS/KERNEL/MSSpectrum.h>
#include <OpenMS/METADATA/ExperimentalSettings.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "Centroid.h"

namespace OpenMS
{
  class PeakPickerHiRes;
  class OnDiscMzPeakExperiment;
}

namespace FASTag
{
  // centroidProfileMs2 (Centroid.h): mzPeak archives converted from raw files
  // routinely carry profile MS2, and tagging profile samples instead of peaks
  // costs recall.

  /// What screenMzPeakMetadata() found.
  struct MzPeakScreen
  {
    std::vector<std::size_t> kept;          ///< the drawn spectra that @p keep accepted, ascending
    std::vector<Acquisition::Ms2Meta> ms2;  ///< with limits: what probeMzPeakMetadata() returns under them
  };

  /**
    @brief The mzPeak input of a tagging run: its spectra by index, for several threads, and the reads before the loop.

    Two readers: MzPeakStream reads the archive once, in file order, on a thread of its own, and the tagging threads
    take the spectra from it; its reads before the loop (screen(), read(), probe()) are passes of their own over the
    archive. MzPeakRandomAccess (with an OpenMS that has OnDiscMzPeakExperiment) reads each spectrum by index where it
    is needed, every OpenMP thread through a reader of its own, as the mzML index is read; its reads before the loop
    read only the spectra they need. Both give the same spectra, the same screen and the same probe.

    Use: size() and settings() (after the archive's header), start() with the spectra wanted, take() each wanted index
    exactly once from the tagging threads (OpenMP threads of one team), finish(); copy() after finish().
  */
  class MzPeakInput
  {
  public:
    virtual ~MzPeakInput() = default;
    /// @brief The number of spectra in the run.
    /// @return the count
    /// @throw OpenMS::Exception::BaseException the reader's error, if the archive cannot be opened
    virtual std::size_t size() = 0;
    /// @brief The run-level settings (valid once size() has returned).
    /// @return the settings
    virtual const OpenMS::ExperimentalSettings& settings() const = 0;
    /**
      @brief The spectra the run takes, and those it wants a copy of (MzPeakStream::start()).
      @param[in] mask per index, whether the spectrum will be taken (empty = all)
      @param[in] keep_copy indices of spectra copy() gives after finish(), whatever the mask says
      @param[in] picking what take(), copy() and read() do with profile MS2
    */
    virtual void start(std::vector<char> mask, std::set<std::size_t> keep_copy, Centroid::Policy picking) = 0;
    /**
      @brief Spectrum @p i, as the tagging loop reads it: MS1 (and MSn above 2) without peaks, profile MS2
      centroided as start() says (on the calling thread, with @p picker).
      @param[in] i the spectrum index (each wanted index once)
      @param[in,out] picker the calling thread's own peak picker
      @return the spectrum
      @throw OpenMS::Exception::BaseException the reader's error
    */
    virtual OpenMS::MSSpectrum take(std::size_t i, OpenMS::PeakPickerHiRes& picker) = 0;
    /**
      @brief A spectrum of start()'s @p keep_copy, as take() gives it (valid once finish() has returned).
      @param[in] i the spectrum index
      @return the spectrum; an empty one for an index not in @p keep_copy
      @throw OpenMS::Exception::BaseException MzPeakRandomAccess: the read's error, for a spectrum that was not taken
             (MzPeakStream read every spectrum: its error came from finish())
    */
    virtual OpenMS::MSSpectrum copy(std::size_t i) const = 0;
    /// @brief Stops the reading: waiting take()s throw. Thread-safe; for a failed tagging loop.
    virtual void abort() = 0;
    /// @brief After the loop: rethrows the reader's error, if any.
    /// @throw OpenMS::Exception::BaseException the reader's error
    virtual void finish() = 0;
    /// @brief The number of profile MS2 centroided by take().
    /// @return the count
    virtual std::size_t picked() const = 0;
    /// @brief The number of profile MS2 take() kept as profile (picking failed).
    /// @return the count
    virtual std::size_t pickFailed() const = 0;
    /**
      @brief screenMzPeakMetadata() of this archive: the drawn spectra's metadata to @p keep, and with @p limits
      the acquisition probe.
      @param[in] threads OpenMP threads for decoding (MzPeakStream)
      @param[in] draw per spectrum index, whether to screen it; its size is the run's spectrum count
      @param[in] keep called with each drawn spectrum (metadata only, concurrently by MzPeakRandomAccess); true keeps
                 its index
      @param[in] limits when not nullptr, the acquisition probe's limits
      @return what screenMzPeakMetadata() returns
      @throw OpenMS::Exception::BaseException the reader's error
    */
    virtual MzPeakScreen screen(int threads, const std::vector<char>& draw,
                                const std::function<bool(const OpenMS::MSSpectrum&)>& keep,
                                const Acquisition::ProbeLimits* limits) = 0;
    /**
      @brief readMzPeakSpectra() of this archive: the spectra at @p indices to @p sink, in their order.
      @param[in] threads OpenMP threads for decoding (MzPeakStream)
      @param[in] indices the spectrum indices, ascending
      @param[in] sink called with each spectrum, on the calling thread
      @param[in] picking what to do with profile MS2
      @throw OpenMS::Exception::BaseException the reader's error (the first in index order)
    */
    virtual void read(int threads, const std::vector<std::size_t>& indices,
                      const std::function<void(OpenMS::MSSpectrum&)>& sink, Centroid::Policy picking) = 0;
    /**
      @brief probeMzPeakMetadata() of this archive.
      @param[in] limits how many spectra and MS2 to read at most
      @param[in] threads OpenMP threads for decoding (MzPeakStream)
      @return the Ms2Meta of its first MS2, in file order
      @throw OpenMS::Exception::BaseException the reader's error
    */
    virtual std::vector<Acquisition::Ms2Meta> probe(const Acquisition::ProbeLimits& limits, int threads) = 0;
    /// @brief "stream" or "random" (FASTAG_MZPEAK_PATH's values)
    /// @return the name
    virtual const char* name() const = 0;
  };

  /**
    @brief One pass over an mzPeak archive, consumed by index from several threads.

    Use: construct (reading starts), size() and settings() (wait for the
    archive's header), start() with the spectra wanted, then take() each
    wanted index exactly once, from any thread, and finish(). Spectra are
    produced in file order; one taken out of order waits until the reader
    has reached it, so the takers should move forward through the run, as
    FASTag's monotonic chunks do. A spectrum wakes only the take() waiting
    for it. At most @p window untaken spectra are held,
    except around the first take(): before it, the reader may read ahead,
    holding more, up to an estimated @p read_ahead bytes (the constructor's);
    after it, the reader reads on only once the takers have brought what it
    held down below @p window.

    MS1 peaks are discarded unless required by the QC monitor. Profile MS2 are centroided by take(), on the
    calling thread (centroidProfileMs2()), as start()'s policy says.
  */
  class MzPeakStream : public OpenMS::Interfaces::IMSDataConsumer, public MzPeakInput
  {
  public:
    /**
      @brief Starts reading @p path, decoding with @p threads OpenMP threads.
      @param[in] path the mzPeak archive
      @param[in] threads OpenMP threads for decoding (half of them while reading ahead)
      @param[in] window the most untaken spectra held at once (at least 1)
      @param[in] read_ahead before the first take(), the reader may hold more than @p window spectra while the
                 spectra it holds come to less than this many bytes (estimated; 0: never more than @p window)
      @param[in] monitor QC monitor: decode MS1 peaks and keep those of an MS1 without a usable embedded TIC
      @param[in] calibrate with @p monitor: keep the peaks of every spectrum (reference-ion measurements, QC-only ion current)
    */
    MzPeakStream(const std::string& path, int threads, std::size_t window, std::size_t read_ahead = 0,
                 bool monitor = false, bool calibrate = false);
    /// @brief Stops the reader (if it still runs) and waits for it.
    ~MzPeakStream() override;
    MzPeakStream(const MzPeakStream&) = delete;
    MzPeakStream& operator=(const MzPeakStream&) = delete;

    /**
      @brief The number of spectra in the run.

      Waits for the archive to be opened.

      @return the number of spectra the archive announces
      @throw OpenMS::Exception::BaseException the reader's error (non-OpenMS errors as ParseError), if it failed
             before the size was known; a later error is left to take() and finish()
    */
    std::size_t size() override;
    /// @brief The run-level settings (valid once size() has returned).
    /// @return the settings
    const OpenMS::ExperimentalSettings& settings() const override { return settings_; }

    /**
      @brief Lets the reader go on past the header.

      Spectra not in @p mask are dropped as they are read. Copies of the
      spectra at @p keep_copy are kept aside for copy(), whatever the mask
      says. The default policy, picking every PROFILE MS2, is -pick_profile
      legacy (FASTag 1.11).

      @param[in] mask per index, whether the spectrum will be taken (empty = all)
      @param[in] keep_copy indices of spectra to keep a copy of (centroided as @p picking says)
      @param[in] picking what take() and the copies do with profile MS2
    */
    void start(std::vector<char> mask, std::set<std::size_t> keep_copy = {},
               Centroid::Policy picking = Centroid::Policy{true}) override;

    /**
      @brief A read-ahead budget for the constructor: 1/8 of the memory this process may use, at most 2 GiB.

      The memory is the physical memory, or less where a limit says so (on
      Linux: the memory limit of the process's cgroup or of any cgroup above
      it; SLURM_MEM_PER_NODE).

      @return the budget in bytes; 0 when the memory is not known
    */
    static std::size_t readAheadBudget();

    /// @brief The untaken spectra held now (for tests and diagnostics).
    /// @return the count
    std::size_t held() const;

    /**
      @brief Spectrum @p i, waiting until it is read. Each wanted index once.

      The first take() ends the read-ahead: from then on the reader waits
      while @p window or more spectra are held, so after a read-ahead it reads
      on only once the takers have brought the held count below @p window
      (to window - window/8, at most 256 below).
      @param[in] i the spectrum index
      @param[in,out] picker the calling thread's own peak picker (PeakPickerHiRes is not thread-safe)
      @return the spectrum, centroided as start()'s policy says
      @throw OpenMS::Exception::BaseException the reader's error
      @throw OpenMS::Exception::Precondition after abort(), or when @p i was not read or already taken
    */
    OpenMS::MSSpectrum take(std::size_t i, OpenMS::PeakPickerHiRes& picker) override;

    /**
      @brief A spectrum kept by start()'s @p keep_copy.

      Valid once finish() has returned.

      @param[in] i the spectrum index
      @return the copy; an empty spectrum if it was not read
    */
    OpenMS::MSSpectrum copy(std::size_t i) const override;

    /**
      @brief Stops reading: the reader ends early, and waiting take()s throw.

      Thread-safe; for a failed tagging loop.
    */
    void abort() override;

    /**
      @brief Waits for the reader to end; rethrows its error.
      @throw OpenMS::Exception::BaseException the reader's error
      @throw OpenMS::Exception::ParseError if the archive held fewer spectra than it announced
    */
    void finish() override;

    /// @brief The number of profile MS2 centroided by take().
    /// @return the count
    std::size_t picked() const override { return picked_.load(); }
    /// @brief The number of profile MS2 take() kept as profile (picking failed).
    /// @return the count
    std::size_t pickFailed() const override { return pick_failed_.load(); }
    /// @brief screenMzPeakMetadata() of this stream's archive (a pass of its own).
    MzPeakScreen screen(int threads, const std::vector<char>& draw, const std::function<bool(const OpenMS::MSSpectrum&)>& keep,
                        const Acquisition::ProbeLimits* limits) override;
    /// @brief readMzPeakSpectra() of this stream's archive (a pass of its own).
    void read(int threads, const std::vector<std::size_t>& indices, const std::function<void(OpenMS::MSSpectrum&)>& sink,
              Centroid::Policy picking) override;
    /// @brief probeMzPeakMetadata() of this stream's archive (a pass of its own).
    std::vector<Acquisition::Ms2Meta> probe(const Acquisition::ProbeLimits& limits, int threads) override;
    /// @brief "stream"
    const char* name() const override { return "stream"; }
    /// @brief The number of spectra the reader passed (held, or dropped by the mask); valid once finish() has returned.
    /// @return the count
    std::size_t passed() const { return next_; }

    /// Where the reader stood at three moments (FASTAG_TIMING): a moment that did not come has no time.
    struct Progress
    {
      std::optional<std::chrono::steady_clock::time_point> budget;  ///< it first waited on the read-ahead budget
      std::size_t budget_held = 0;                                  ///< spectra held then
      std::optional<std::chrono::steady_clock::time_point> first_take;  ///< the first take() came
      std::size_t first_take_produced = 0, first_take_held = 0;  ///< spectra read (by index) and held then
      std::optional<std::chrono::steady_clock::time_point> done;  ///< the reader ended
    };
    /// @brief Where the reader stood when it reached its budget, at the first take() and at its end.
    /// @return the moments so far
    Progress progress() const;

    // IMSDataConsumer, called by MzPeakFile::transform() on the reader thread.
    /**
      @brief Stores the run-level settings (IMSDataConsumer; reader thread).
      @param[in] exp the settings
    */
    void setExperimentalSettings(const OpenMS::ExperimentalSettings& exp) override;
    /**
      @brief Records the announced number of spectra and waits for start() (IMSDataConsumer; reader thread).
      @param[in] expectedSpectra the announced number of spectra
      @param[in] expectedChromatograms the announced number of chromatograms (ignored)
    */
    void setExpectedSize(OpenMS::Size expectedSpectra, OpenMS::Size expectedChromatograms) override;
    /**
      @brief Takes over the next spectrum in file order (IMSDataConsumer; reader thread).

      Unneeded MS1 peaks are cleared; a wanted spectrum is moved into the window,
      waiting while the window is full (and, before the first take(), the
      read-ahead budget spent).

      @param[in,out] s the spectrum; moved from when wanted
    */
    void consumeSpectrum(SpectrumType& s) override;
    /// @brief Ignores chromatograms (IMSDataConsumer).
    void consumeChromatogram(ChromatogramType&) override {}

  private:
    struct Aborted {};
    /// The spectra handed over, in blocks of BLOCK consecutive indices. A slot is raw storage: the reader
    /// move-constructs a spectrum into it, and the take() that claims it moves it out and destroys the shell. A
    /// block lives from the reader's first spectrum in its range until its last one is taken and the reader has
    /// left the range; then it goes back to the reader for another range. No allocation per spectrum, and no
    /// memory one thread allocated that another frees (the map node per spectrum did both).
    struct Block
    {
      struct Slot
      {
        alignas(OpenMS::MSSpectrum) unsigned char raw[sizeof(OpenMS::MSSpectrum)];
      };
      Block();
      OpenMS::MSSpectrum* at(std::size_t o) { return std::launder(reinterpret_cast<OpenMS::MSSpectrum*>(slots[o].raw)); }
      std::unique_ptr<Slot[]> slots;
      /// Per slot: k + 1 while it holds an untaken spectrum of range k, else 0. A take() claims its slot by
      /// exchanging k + 1 for 0, so a slot is taken once, and a block reused for another range is not taken from.
      std::unique_ptr<std::atomic<std::uint32_t>[]> state;
      /// The untaken spectra in it, plus 1 while the reader fills it; who brings it to 0 retires the block.
      std::atomic<std::size_t> refs{0};
    };
    static constexpr std::size_t BLOCK = 256;
    static constexpr std::size_t NO_WANT = static_cast<std::size_t>(-1);

    void run_();
    /// With mutex_ held: every waiting take() checks again (after done_ or aborted_ was set).
    void wakeTakers_();
    /// Reader thread: the spectra below @p upto are read (held or dropped); wakes the take()s waiting for them.
    void publish_(std::size_t upto);
    /// Reader thread: waits while the window and the budget are spent (spectrum @p i is next).
    void waitForRoom_(std::size_t i);
    /// Reader thread: moves @p s into the slot of index @p i.
    void stage_(std::size_t i, OpenMS::MSSpectrum& s);
    /// Reader thread: leaves the block it fills.
    void leaveBlock_();
    /// Drops a reference to block @p k (@p b); the last one retires it.
    void release_(std::size_t k, Block* b);
    /// Claims the slot of index @p i: the spectrum is there and untaken. Without a lock.
    Block* claim_(std::size_t i);
    /// Whether the slot of index @p i holds its untaken spectrum (does not claim it).
    bool ready_(std::size_t i) const;
    /// After a take(): wakes the reader once the takers made room.
    void tookOne_();
    /// Reader thread: whether it waits, with @p held spectra held (the window is spent, and before the first take()
    /// also the read-ahead budget).
    bool full_(std::size_t held) const;

    const std::string path_;
    const std::size_t window_;
    const std::size_t read_ahead_;
    /// Once the window is full, the reader waits until at most resume_ spectra are held: a take() wakes it once
    /// per window/8 spectra (at most 256), not once per spectrum, as when it resumed at window - 1.
    const std::size_t resume_;
    OpenMS::ExperimentalSettings settings_;

    mutable std::mutex mutex_;
    std::condition_variable header_cv_, space_cv_;
    /// A take() waiting for spectrum @c want, on a condition variable of its own: the spectrum wakes that take()
    /// and no other. Striped by index (i % 64), every taker waiting at the start of its 256-spectrum chunk shared
    /// one stripe and was woken 32 times per 2,048 spectra; at 64-128 threads the reader spent 9-18 ms per decode
    /// batch handing them out instead of 2 ms.
    struct Waiter
    {
      std::size_t want;             ///< the index it waits for
      std::condition_variable* cv;  ///< its condition variable, in cvs_
      bool operator>(const Waiter& o) const { return want > o.want; }
    };
    std::vector<Waiter> waiters_;  ///< a min-heap by want (mutex_)
    /// The smallest want in waiters_ (NO_WANT: none); written under mutex_, read by the reader after each spectrum
    /// without it: only when a take() waits for a spectrum the reader has passed does it take the lock.
    std::atomic<std::size_t> min_want_{NO_WANT};
    /// The takers' condition variables, one for each take() ever waiting at once; a deque, so they stay in place
    /// and the reader can notify one after it released mutex_ (mutex_).
    std::deque<std::condition_variable> cvs_;
    std::vector<std::condition_variable*> free_cvs_;  ///< of cvs_, those no take() waits on (mutex_)
    std::vector<std::condition_variable*> wake_;  ///< reader thread only: the takers its spectra satisfy
    std::atomic<bool> reader_waiting_{false};  ///< the reader waits for room (written under mutex_)
    bool have_size_ = false, started_ = false, done_ = false;
    /// Set under mutex_; atomic because consumeSpectrum() reads it without the lock for a spectrum outside the mask.
    std::atomic<bool> aborted_{false};
    std::exception_ptr error_;
    std::size_t expected_ = 0;
    std::size_t next_ = 0;      ///< reader thread only: index of the next spectrum
    bool peaks_seen_ = false;   ///< reader thread only: mzPeakPasses() counted this pass's peaks
    std::size_t produced_ = 0;  ///< the spectra below have been read, held or dropped (mutex_)
    std::atomic<std::size_t> read_{0};  ///< next_, for progress() (reader writes)
    /// Spectra staged by the reader (it alone writes it) and taken by the takers; held is the difference. Apart, so
    /// the reader's count does not share a cache line with the takers' count.
    alignas(64) std::atomic<std::size_t> staged_{0};
    alignas(64) std::atomic<std::size_t> taken_{0};
    alignas(64) std::atomic<bool> taking_{false};  ///< take() was called: the read-ahead is over
    Progress progress_;  ///< (mutex_)
    /// Block of each range of BLOCK indices while it is in use (null before and after); set up with the size.
    std::unique_ptr<std::atomic<Block*>[]> blocks_;
    std::size_t nblocks_ = 0;
    std::atomic<bool> sized_{false};  ///< blocks_ and expected_ are set (once, before the first spectrum)
    Block* cur_ = nullptr;  ///< reader thread only: the block it fills, of range cur_k_
    std::size_t cur_k_ = 0;
    std::size_t taken_seen_ = 0;    ///< reader thread only: taken_ when last read
    std::size_t staged_bytes_ = 0;  ///< reader thread only: estimated bytes staged before the first take()
    std::mutex pool_mutex_;
    std::vector<std::unique_ptr<Block>> free_blocks_;  ///< retired blocks, for the reader (pool_mutex_)
    /// Reader thread only: retired blocks beyond what the window needs, their slots freed (a read-ahead leaves many).
    /// The rest of a block lives until the stream ends: a take() of an index never staged, or staged and taken
    /// already, may still read its state through a stale pointer, and must find it there.
    std::vector<std::unique_ptr<Block>> shells_;
    std::vector<char> mask_;
    std::set<std::size_t> keep_copy_;
    bool monitor_ = false, calibrate_ = false;  ///< set by the constructor, before the reader starts
    Centroid::Policy picking_{true};  ///< set by start(), before the first spectrum
    std::map<std::size_t, OpenMS::MSSpectrum> copies_;
    std::atomic<std::size_t> picked_{0}, pick_failed_{0};
    int threads_ = 1;   ///< the decoding threads once taking (set before the reader starts)
    int decoding_ = 0;  ///< reader thread only: the decoding threads it uses now
    std::thread reader_;
  };

#ifdef FASTAG_HAVE_MZPEAK_RANDOM_ACCESS
  /**
    @brief mzPeak input read by index: each thread reads the spectra it takes through a reader of its own.

    OpenMS's OnDiscMzPeakExperiment opens the archive once (its spectrum metadata map; the rest of the metadata is
    read beside it, on a thread of its own; the constructor then reads the chromatograms, as the stream does before
    its first spectrum) and decodes a spectrum on request. take() reads its spectrum on the
    calling thread, as the mzML index is read: no producer thread and no hand-off, so the reading scales with the
    tagging threads, and a spectrum is allocated and freed on the thread that tags it. The reads before the loop read
    only the spectra they need: probe() the metadata of the run's first MS2 (up to its limits), screen() also the
    metadata of the drawn spectra, read() the spectra asked for, each in parallel. The spectra are MzPeakStream's
    (OnDiscMzPeakExperiment gives what MzPeakFile::transform() gives, here with MzPeakStream's options).

    Every thread that reads (take(), and the threads of screen(), read() and probe()) reads through a reader of its
    own, made on its first read and kept until the end (a thread-local cache finds it without a lock), so they may
    be called from any threads at once; the OpenMP threads of the tagging loop and of the reads before it are the
    same threads and share their readers. copy() reads through a reader of its own. abort() and finish() have
    nothing to stop or report: an error is thrown by the call that meets it. Only the spectra asked for are
    decoded, so damage in the peaks of spectra no call reads (outside a -subsample mask, say) goes unnoticed, as
    with an indexed mzML; the stream decodes every spectrum and fails the run on any of them (so FASTag's default
    streams a -subsample run at any thread count).
  */
  class MzPeakRandomAccess : public MzPeakInput
  {
  public:
    /**
      @brief Opens @p path (FASTag's default above 8 tagging threads without -subsample; FASTAG_MZPEAK_PATH=random
      at any count).
      @param[in] path the mzPeak archive
      @param[in] threads the OpenMP threads of screen(), read() and probe() (the tagging loop's team)
      @param[in] all_names read the metadata of every spectrum, not only of the first 64, in file order on the calling
      thread before anything else reads: then every parameter name is met in file order (meetMzPeakNamesInFileOrder())
      @throw OpenMS::Exception::BaseException when the archive cannot be opened or its chromatograms read (other
      errors as ParseError)
    */
    MzPeakRandomAccess(const std::string& path, int threads, bool all_names = false);
    ~MzPeakRandomAccess() override;
    MzPeakRandomAccess(const MzPeakRandomAccess&) = delete;
    MzPeakRandomAccess& operator=(const MzPeakRandomAccess&) = delete;

    std::size_t size() override;
    const OpenMS::ExperimentalSettings& settings() const override { return *settings_; }
    void start(std::vector<char> mask, std::set<std::size_t> keep_copy, Centroid::Policy picking) override;
    OpenMS::MSSpectrum take(std::size_t i, OpenMS::PeakPickerHiRes& picker) override;
    OpenMS::MSSpectrum copy(std::size_t i) const override;
    void abort() override {}
    void finish() override {}
    std::size_t picked() const override { return picked_.load(); }
    std::size_t pickFailed() const override { return pick_failed_.load(); }
    MzPeakScreen screen(int threads, const std::vector<char>& draw, const std::function<bool(const OpenMS::MSSpectrum&)>& keep,
                        const Acquisition::ProbeLimits* limits) override;
    void read(int threads, const std::vector<std::size_t>& indices, const std::function<void(OpenMS::MSSpectrum&)>& sink,
              Centroid::Policy picking) override;
    std::vector<Acquisition::Ms2Meta> probe(const Acquisition::ProbeLimits& limits, int threads) override;
    /// @brief "random"
    const char* name() const override { return "random"; }

  private:
    /// What a reading thread owns: its reader, and its peak picker for read() (made on first use).
    struct PerThread
    {
      std::unique_ptr<OpenMS::OnDiscMzPeakExperiment> reader;
      std::unique_ptr<OpenMS::PeakPickerHiRes> picker;
    };
    /// The calling thread's, made on its first call.
    PerThread& local_();
    /// The reader of the calling thread.
    OpenMS::OnDiscMzPeakExperiment& reader_() { return *local_().reader; }
    /// The peak picker of the calling thread (read()).
    OpenMS::PeakPickerHiRes& picker_();
    /// Counts a spectrum handed out (mzPeakPasses(): one peak pass, once a spectrum with peaks was).
    void notePeaks_(const OpenMS::MSSpectrum& s);

    const std::string path_;
    const int threads_;
    const std::uint64_t id_;  ///< unique per instance in the process: the thread-local cache's key
    std::unique_ptr<OpenMS::OnDiscMzPeakExperiment> base_;
    std::shared_ptr<const OpenMS::ExperimentalSettings> settings_;
    std::mutex locals_mutex_;
    std::map<std::thread::id, std::unique_ptr<PerThread>> locals_;  ///< each reading thread's (locals_mutex_)
    std::vector<char> keep_copy_;  ///< per index: whether copy() is asked for it
    Centroid::Policy picking_{true};
    mutable std::mutex copy_mutex_;
    mutable std::map<std::size_t, OpenMS::MSSpectrum> copies_;  ///< made by take(), else by copy() (copy_mutex_)
    mutable std::unique_ptr<OpenMS::OnDiscMzPeakExperiment> copy_reader_;  ///< copy()'s (copy_mutex_)
    mutable std::unique_ptr<OpenMS::PeakPickerHiRes> copy_picker_;         ///< copy()'s (copy_mutex_)
    std::atomic<std::size_t> picked_{0}, pick_failed_{0};
    std::atomic<bool> peaks_seen_{false};
  };
#endif

  /// @brief Whether this build can read mzPeak by index (MzPeakRandomAccess: an OpenMS with OnDiscMzPeakExperiment).
  /// @return true if so
  bool mzPeakRandomAccessSupported();

  /**
    @brief Meets the parameter names of an mzPeak archive in file order: reads its chromatograms, then the metadata
    of every spectrum from the first to the last, on the calling thread.

    OpenMS numbers a meta value's name when the process first meets it, and the mzML writer lists an element's
    parameters in that order (-out_spectra .mzML). FASTag's reads of an archive meet names on several threads at once
    (MzPeakFile's decoding threads, the reads by index), so a name that comes later in the file can be met first, and
    the order then changes from run to run. Called before any other read of the archive, this fixes it to the file's
    order, the order of a read on one thread.

    @param[in] path the mzPeak archive
    @return what keeps the archive open: a read started while it is held (MzPeakStream's) shares the archive's index,
    metadata map and spectrum extras with it (MzPeakFile shares an archive between reads that run at the same time),
    so they are read once. Null where the archive could not be opened or its chromatograms read (the read that needs
    them reports the error, as before), and in a build without OnDiscMzPeakExperiment (MzPeakRandomAccess), which
    meets no names here.
  */
  std::shared_ptr<void> meetMzPeakNamesInFileOrder(const std::string& path);

  /**
    @brief Reads the spectra at @p indices of an mzPeak archive in one pass.

    Each is handed to @p sink as read (profile MS2 centroided as @p picking
    says; the default is MzPeakStream's legacy one). MS1 spectra come without
    peaks where OpenMS can skip them (FASTAG_HAVE_SKIP_PEAKS_MS_LEVELS).

    @param[in] path the mzPeak archive
    @param[in] threads OpenMP threads for decoding
    @param[in] indices the spectrum indices, ascending
    @param[in] sink called with each spectrum read
    @param[in] picking what to do with profile MS2
    @throw OpenMS::Exception::BaseException the reader's error
    @throw OpenMS::Exception::ParseError if an index is past the run's end
  */
  void readMzPeakSpectra(const std::string& path, int threads, const std::vector<std::size_t>& indices,
                         const std::function<void(OpenMS::MSSpectrum&)>& sink,
                         Centroid::Policy picking = Centroid::Policy{true});

  /**
    @brief The acquisition probe of an mzPeak archive (1.12 item #7).

    A metadata-only read (PeakFileOptions: MS2 only, no peaks) that stops
    once the limits are reached.

    @param[in] path the mzPeak archive
    @param[in] limits how many spectra and MS2 to read at most
    @param[in] threads OpenMP threads for decoding
    @return the Ms2Meta of its first MS2, in file order
    @throw OpenMS::Exception::BaseException the reader's error
  */
  std::vector<Acquisition::Ms2Meta> probeMzPeakMetadata(const std::string& path, const Acquisition::ProbeLimits& limits,
                                                        int threads);

  /**
    @brief A metadata-only pass over every spectrum: screens a draw, and can collect the acquisition probe on the way.

    Each drawn spectrum goes to @p keep without peaks. MzPeakFile builds a
    spectrum's metadata (MS level, precursors, filter string, scan) before
    its peaks, so a predicate on them decides as on a full read
    (test/mzpeak_stream_test.cpp checks the ion-trap class). With @p limits,
    the pass also collects the Ms2Meta that probeMzPeakMetadata() returns
    under the same limits: one pass serves the acquisition check and the
    ion-trap probe's candidate screen.

    @param[in] path the mzPeak archive
    @param[in] threads OpenMP threads for decoding
    @param[in] draw per spectrum index, whether to screen it; its size is the run's spectrum count
    @param[in] keep called with each drawn spectrum (metadata only); true keeps its index
    @param[in] limits when not nullptr, the acquisition probe's limits
    @return the kept indices and, with @p limits, the probe's Ms2Meta
    @throw OpenMS::Exception::BaseException the reader's error
    @throw OpenMS::Exception::ParseError if the archive does not hold @p draw's number of spectra
  */
  MzPeakScreen screenMzPeakMetadata(const std::string& path, int threads, const std::vector<char>& draw,
                                    const std::function<bool(const OpenMS::MSSpectrum&)>& keep,
                                    const Acquisition::ProbeLimits* limits = nullptr);

  /// The MzPeakFile passes of this process (FASTAG_TIMING's FASTAG_MZPEAK line).
  struct MzPeakPasses
  {
    std::size_t opens = 0;        ///< MzPeakFile::transform() calls: each opens the archive and reads its index
    std::size_t peak_passes = 0;  ///< of those, the ones that handed out a spectrum with peaks
    std::size_t ms1_with_peaks = 0;  ///< MS1 spectra handed out with peaks (0 with an OpenMS that skips them)
  };
  /// @brief The passes counted so far, by every reader of this file.
  /// @return the counts
  MzPeakPasses mzPeakPasses();

  /**
    @brief What -probe_input reads of an mzPeak archive (1.12 G1).

    Its run-level settings, the MS level counts of its spectra, and the
    metadata (no peaks) of its first MS2, in file order.
  */
  struct MzPeakRunScan
  {
    OpenMS::ExperimentalSettings settings;  ///< the run-level settings
    std::size_t spectra = 0, ms1 = 0, ms2 = 0;  ///< spectra in all, MS1 and MS2
    std::vector<OpenMS::MSSpectrum> ms2_head;  ///< the first MS2, without peaks
  };
  /**
    @brief Scans an mzPeak archive for -probe_input in one metadata-only pass.
    @param[in] path the mzPeak archive
    @param[in] limits how many MS2 to keep metadata of
    @param[in] threads OpenMP threads for decoding
    @return the run scan
    @throw OpenMS::Exception::BaseException the reader's error
  */
  MzPeakRunScan scanMzPeakRun(const std::string& path, const Acquisition::ProbeLimits& limits, int threads);

  /**
    @brief The spectrum of an mzPeak archive whose native ID is @p native_id, and its index (1.12 G1 -dump_spectrum).

    Centroided as @p picking says (what MzPeakStream::take() hands the
    tagger). Reads in file order and stops at the first match.

    @param[in] path the mzPeak archive
    @param[in] threads OpenMP threads for decoding
    @param[in] native_id the native ID searched for
    @param[in] picking what to do with profile MS2
    @param[out] out the spectrum
    @param[out] index its index in the run
    @param[out] pick_result Centroid::apply()'s result for it
    @param[out] settings when not nullptr, the run's settings (its instrument:
      the run default of -tolerance_by_analyzer, #182)
    @return false when no spectrum has that ID
    @throw OpenMS::Exception::BaseException the reader's error
  */
  bool readMzPeakSpectrumById(const std::string& path, int threads, const std::string& native_id,
                              Centroid::Policy picking, OpenMS::MSSpectrum& out, std::size_t& index,
                              int& pick_result, OpenMS::ExperimentalSettings* settings = nullptr);
}
