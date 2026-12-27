// SILAC from MS1 precursor pairs (FASTAG_LABEL_FORMAT=5 with -label_out; experimental, development only).
//
// WHY THIS EXISTS: the tag-end SILAC call (format 2, removed) failed its preregistered
// held-out test (output/silac-067551/RESULT-silac-v2.md in the project folder):
// the Arg10 end mass is the dipeptide A+L less H2O (0.008 Da), so label-free
// runs read as Arg10-labelled, and a heavy share inflates when the light form
// is rare. A SILAC pair in MS1 has no such alias: two isotope envelopes of the
// same charge, eluting together (and, on a timsTOF, at the same ion mobility),
// n x 4.025107 (Lys4), 6.020129 (Arg6 or Lys6), 8.014199 (Lys8) or 10.008269 (Arg10)
// Da apart. No two residues make an MS1 mass difference.
//
// WHAT MS1 CANNOT KNOW (the 2026-12-24 redesign): a pair is a mass difference, not a
// residue, and a heavy-only run has no pair. So
//   - the 6.020129 Da shift is "Arg6 or Lys6" (13C6 on either residue; a Lys6 project
//     was called Arg6); it is named Arg6 where the y1 check (heavy R y1) or the
//     tag-end check passes, and Lys6 where at least ends_min paired spectra have
//     ends of one residue and ends_agree_min of them end in K;
//   - a label the pairs support is "present" only when the y1 check or the tag-end
//     check passes, and "unconfirmed" otherwise (neither check is a veto by being
//     silent; a failed y1 check still is one);
//   - there is no heavy-only call: the tag-end fallback, its enrichment-peak check
//     and its Arg10 alias resolver are gone.
//
// What is done (doc/DESIGN-digest.md, "Label report format 3"):
//   - Queries: the precursor (m/z, charge, retention time, 1/K0) of every MS2
//     whose precursor states a charge of at least z_min (2), with the tag ends of the spectrum
//     (K- or R-terminal, from the y or b route) as a side note.
//   - The MS1 spectra are streamed in retention-time order. For each query
//     whose window (+- rt_window) holds the scan, intensities are summed at
//     isotope positions -3..2 of 49 envelopes: the precursor's own (shift 0),
//     16 label shifts (four labels, n = 1 or 2 labelled residues, either
//     direction: the precursor may be the light or the heavy form) and 32
//     decoy shifts (each label shift -+ decoy_offset Da). A peak counts within
//     ppm of the position and, when the MS1 spectrum carries ion mobility and
//     the query has a 1/K0, within im_window of it.
//   - Per query, once its window has passed: the monoisotopic peak (the
//     stated m/z, or one or two isotopes lower when the averagine envelope says
//     so), then per shift a partner when (a) its first two isotope peaks are
//     there, (b) its first three have the precursor's shape (cosine), (c) it
//     co-elutes (Pearson over the window's scans, on the precursor's most
//     intense isotope; the precursor itself must elute as a peak in the window,
//     not as a constant background ion), (d) its monoisotopic peak is not the isotope tail of
//     the lighter form (Arg6 sits exactly on the light M+6, Lys4 near M+4): at
//     least tail_factor x the averagine tail, (e) no unexpected peak just
//     below it, and (f) no other shift within crosstalk_da (same direction)
//     has a stronger partner (Lys4 n = 2 is 0.036 Da from Lys8: one partner,
//     one shift).
//   - The call reads pairs of one labelled residue (n = 1); n = 2 is reported.
//     Arg6 next to a present Arg10 is not_assessable (pro_conversion: heavy
//     proline from Arg10 is +6.0138 Da, 0.0063 Da from Arg6).
//   - Features and pairs are de-duplicated (the same peptide fragmented more
//     than once, the light and the heavy form both fragmented). Per label:
//     pairs, decoy pairs (the mean of the two decoy shifts), the excess rate
//     (pairs - decoys) / features, the heavy intensity fraction, and how many
//     paired spectra end in the label's residue (tag ends, where there are any).
//   - Decoys sit one isotope spacing (1.00335 Da) below and above each label
//     shift: random partners crowd near whole-number mass differences (peptide
//     mass defects), so a decoy a fraction of a Da away undercounts them
//     (development sweep: 0.08 Da decoys gave label-free ratios of 1.3-3.5,
//     +-1.00335 Da 0.8-1.2 on timsTOF). A decoy partner on a real heavy form's
//     M+1 fails rule (e), so labelled runs do not inflate the decoys.
//   - The y1 ion as a third check: when a pair was found from the heavy
//     form's MS2, that spectrum shows the heavy y1 (K+8 155.127, R+10
//     185.127, ...), not the light one. A pair has one vote (its heavy-form
//     MS2 together); a pair showing both y1 ions does not vote. Where at
//     least y1_min pairs vote, at least y1_confirm_min must show the heavy
//     one. Ion-trap MS2 and MS2 of an unknown analyzer do not vote. The R+10
//     y1 is the b2 ion of A+L/I as well (6.7 ppm apart): a spectrum that
//     shows that b2's a2 ion (157.1335) gives no R+10 y1 and no R+10 end.
//     (Development: a label-free lens run, PXD045734, has R-ending pairs 10.008
//     Da apart, a chemical variant: their heavy-form MS2 show the light R y1
//     in 97 %, the heavy one in 6 %, as any MS2.)
//   - The measured mass difference (monoisotopic centroids within
//     centroid_ppm, x z) per pair; its median per label is reported. Arg6
//     whose median lies nearer 6.0138 (heavy proline, 13C5 15N1, from Arg10)
//     than 6.0201 is not_assessable pro_conversion, as is Arg6 next to a
//     present Arg10.
//   - Tag ends (they confirm, they do not veto): the heavy form of a SILAC
//     pair ends in the heavy residue. ends_check says whether, of the pairs
//     whose heavy-form MS2 have a tag ending in K or R (light or heavy), at
//     least ends_agree_min have one ending in the label's heavy residue. A
//     light end on the heavy form (a label elsewhere on the peptide, as ICPL
//     or dimethyl) counts against. A failed check is no veto.
//   - The contrast (it confirms as well): a light form cannot end in the
//     heavy residue, so the light forms' MS2 are the control. contrast_check
//     passes when at least ends_min pairs have a heavy end and that end is
//     contrast_z standard errors more frequent in the heavy forms' MS2. A
//     failed y1 check rejects a label only when no check confirms it.
//   - The 6.020129 Da shift is judged twice, as Arg6 (R+6 y1 and end) and as
//     Lys6 (K+6 y1 153.133 and end); each needs its own check to pass.
//
// Format 4 added charge inference and heavy proline set apart from Arg6; format 5
// the y1 check on high-resolution MS2 only and the 2 mDa median check (setV6(),
// setV7()).
//
// Not validated on held-out data. The call constants (Settings) were set on
// development data (PXD067551, PXD045734).
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "Digest.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace FASTag::SilacPairs
{
  /// The four SILAC label shifts: Lys4, Arg6 or Lys6, Lys8, Arg10.
  inline constexpr int NUM_LABELS = 4;
  /// Labelled residues per peptide tested: 1 or 2 of the label's residue.
  inline constexpr int MAX_N = 2;
  /// Shift kinds: the label shift and its two decoys.
  inline constexpr int NUM_KINDS = 3;
  /// Shifts per query: the precursor's own envelope, then label x n x direction x kind.
  inline constexpr int NUM_SHIFTS = 1 + NUM_LABELS * MAX_N * 2 * NUM_KINDS;
  /// Isotope positions summed per envelope: -3..2 around the stated m/z.
  inline constexpr int ISO_LO = -3, ISO_HI = 2, NUM_ISO = ISO_HI - ISO_LO + 1;
  /// 13C - 12C (Da), the isotope spacing.
  inline constexpr double C13_DELTA = 1.0033548378;

  /// One SILAC label.
  struct Label
  {
    const char* name;  ///< Lys4, "Arg6 or Lys6", Lys8, Arg10
    char residue;      ///< K or R (the 6.020129 Da shift: R, the residue its y1 and ends checks read)
    double delta;      ///< mass difference to the light residue (Da)
  };
  /// Lys4 (Label:2H(4)), Arg6 or Lys6 (Label:13C(6)), Lys8 (Label:13C(6)15N(2)), Arg10 (Label:13C(6)15N(4)).
  const std::array<Label, NUM_LABELS>& labels();

  /// Tag-end flags of a query's spectrum: a counted tag ends in this residue (y or b route).
  enum EndFlags : std::uint8_t
  {
    END_K = 1, END_K4 = 2, END_K8 = 4, END_R = 8, END_R6 = 16, END_R10 = 32, END_K6 = 64,
  };

  /// y1Flags() bit 7: the spectrum shows the a2 ion of A+L/I (157.1335), so a peak at the R+10 y1 may be that b2.
  inline constexpr std::uint8_t Y1_AL = 1u << 7;
  /// The y1 ions of K, Lys4, Lys8, R, Arg6, Arg10, Lys6 (singly charged).
  const std::array<double, 7>& y1Masses();
  /**
    @brief Which y1 ions an MS2 spectrum shows: bit i for y1Masses()[i] when a
    peak within @p ppm carries at least @p min_rel of the base peak.

    @param[in] mz Peak m/z, ascending.
    @param[in] in Intensities.
    @param[in] n Peaks.
    @param[in] ppm Tolerance.
    @param[in] min_rel Relative intensity.
    @return The flags (bits 0..6; Y1_AL instead of bit 5 when the A+L a2 ion is there).
  */
  std::uint8_t y1Flags(const double* mz, const float* in, std::size_t n, double ppm = 20.0, double min_rel = 0.05);

  /// One MS2 precursor.
  struct Query
  {
    double mz = 0;         ///< stated precursor m/z
    int z = 0;             ///< stated charge (> 0)
    double rt = 0;         ///< retention time of the MS2 (s)
    double im = -1;        ///< 1/K0 of the precursor (V s/cm2); < 0 when there is none
    std::uint8_t ends = 0; ///< EndFlags
    std::uint8_t y1 = 0;   ///< y1Flags() of the MS2
    // format 4: a precursor without a charge (z = 0) is looked up at every charge 2..z_infer_max; the candidates
    // share a group, and the MS1 envelope decides (Finder::finish()).
    std::uint32_t group = 0;   ///< > 0: one of the charge candidates of one MS2
    bool inferred = false;     ///< the charge is a candidate, not stated
    bool lowres = false;       ///< the MS2 was read in an ion trap or by an unknown analyzer (its y1 does not vote under Settings::y1_hires_only)
  };

  /// The constants. Development values (PXD067551, PXD045734); not fitted on held-out data.
  struct Settings
  {
    int z_min = 2;                ///< precursors of a lower charge are not looked up (1+ ions are mostly not peptides)
    double ppm = 10.0;            ///< m/z tolerance of a position (ppm)
    double rt_window = 18.0;      ///< half width of a query's window (s)
    double im_window = 0.03;      ///< half width in 1/K0 (V s/cm2), MS1 with ion mobility only
    double decoy_offset = C13_DELTA;  ///< decoy shifts: label shift -+ this (Da); one isotope spacing, so a decoy is as far from the isotope comb as its label shift
    double cos_min = 0.9;         ///< envelope shape: cosine of the first three peaks
    double corr_min = 0.6;        ///< co-elution: Pearson over the window's scans
    int scans_min = 3;            ///< co-elution: scans where both forms are seen
    double tail_factor = 3.0;     ///< heavy monoisotopic peak >= this x the light form's averagine tail
    double pre_max = 0.5;         ///< peak below a monoisotopic peak <= this x what an envelope one lower would give
    double peak_ratio = 3.0;      ///< the precursor elutes as a peak: apex >= this x the lower of its two window edges
    double crosstalk_da = 0.06;   ///< a partner counts for the shift within this (Da, same direction) whose partner is the strongest
    double centroid_ppm = 25.0;   ///< window of the measured positions (centroids) of the monoisotopic peaks
    std::size_t features_min = 200;  ///< features before any label is assessed
    std::size_t pairs_min = 20;      ///< pairs before a label can be present
    double decoy_ratio = 2.0;        ///< pairs >= this x decoy pairs (3.0 until the Orbitrap development check)
    double rate_min = 0.005;         ///< (pairs - decoys) / features (0.01 until the Orbitrap development check: deep runs dilute the rate)
    std::size_t ends_min = 20;       ///< pairs whose heavy-form MS2 have K or R tag ends before ends_check says pass or fail
    double ends_agree_min = 0.7;     ///< ... the share that must end in the label's heavy residue: it confirms a call, it is no veto
    double contrast_z = 5.0;         ///< the heavy end must be this many standard errors more frequent in the heavy forms' MS2 than in the light forms' (the control)
    std::size_t y1_min = 10;         ///< pairs whose heavy-form MS2 show one y1 (heavy or light) before y1 is checked
    double y1_confirm_min = 0.5;     ///< ... then this share must show the heavy y1
    // ---- format 4 (silac4, development) ----
    bool infer_charge = false;       ///< look up precursors without a charge at each charge 2..z_infer_max
    int z_infer_max = 5;
    double half_max = 0.25;          ///< a candidate charge z fails when the half-spacing position (C/(2z)) carries
                                     ///< >= this x the larger of its first two isotope peaks (the true charge is 2z or more)
    double iso1_min = 0.3, iso1_max = 3.0;  ///< ... or when its +1 isotope is outside [min, max] x the averagine
                                     ///< ratio at that charge (noise, not an isotope); of the rest the largest +1 wins
    bool split_pro = false;          ///< Arg6: pairs that look like heavy proline made from Arg10 are counted apart (pro6);
                                     ///< the median guard of format 3 stays (median of all Arg6-window pairs nearer 6.0138 Da)
    // ---- format 5 (the v6 candidate; setV6()): leads of the v5 held-out test (RESULT-silac-v5), set on development data ----
    bool y1_hires_only = false;      ///< (a) only high-resolution MS2 vote in the y1 check: an ion-trap MS2 is counted
                                     ///< apart (y1_lowres); a 20 ppm y1 test there is chance
    double shift_tol = 0;            ///< (b) > 0: an MS1-pair call needs the pairs' median measured shift within this (Da) of
                                     ///< the label's exact mass (shift_check); a chemical near-isobar a few mDa off fails it
    bool consistent_arg6_y1 = false;  ///< v7: use the same y1 resolution gate for Pro6 and Arg6, and only let retained pairs vote
    // ---- Finder's batches: how the work is split, never the result (silac3_test varies them) ----
    std::size_t batch_scans = 512;               ///< buffered MS1 scans per batch (at least 1)
    std::size_t batch_peaks = std::size_t(1) << 22;  ///< ... or buffered peaks (12 bytes each, 32 with ion mobility);
                                                     ///< checked after a scan is added, so a batch can exceed it by one scan
    std::size_t parallel_min_pairs = 2048;       ///< below this many (query, scan) pairs a batch is summed on one thread
  };

  /// Format 5: sets the v6 rules (y1_hires_only, shift_tol 0.002 Da) on top of format 4's.
  void setV6(Settings& s);
  /// V7 preserves v6 thresholds and aligns the Arg6/Pro6 y1 evidence checks.
  void setV7(Settings& s);

  /// One shift (index 1..NUM_SHIFTS-1; 0 is the precursor's own envelope).
  struct Shift
  {
    int label = -1;   ///< labels() index
    int n = 0;        ///< labelled residues (1, 2)
    int sign = 0;     ///< +1: the precursor is the light form; -1: the heavy form
    int kind = 0;     ///< 0 label shift, 1 decoy (lower), 2 decoy (upper)
    double da = 0;    ///< signed mass shift (Da)
  };
  /// The shifts for @p decoy_offset, index 0 the precursor's own (da 0).
  std::array<Shift, NUM_SHIFTS> shifts(double decoy_offset);

  /// What evaluate() finds for one shift of one query.
  struct Match
  {
    int shift = 0;            ///< shifts() index
    double light_mono = 0;    ///< monoisotopic m/z of the light form
    double heavy = 0, light = 0;  ///< summed intensity of the first three isotope peaks
    double measured = 0;      ///< measured mass difference (Da, > 0): partner minus precursor monoisotopic centroid, x z, sign removed
  };

  /// One evaluated query.
  struct Evaluated
  {
    bool feature = false;     ///< the precursor envelope was found (first two peaks) and elutes as a peak
    double mono = 0;          ///< monoisotopic m/z used
    int z = 0;
    double rt = 0, im = -1;
    std::uint8_t ends = 0;
    std::uint8_t y1 = 0;
    std::uint32_t group = 0;  ///< Query::group
    bool inferred = false;    ///< the charge was inferred (and chosen) from the MS1 envelope
    double pmax = 0, half = 0;  ///< larger of the first two isotope sums; sum at the half-spacing position
    double p0 = 0, p1 = 0;      ///< the first two isotope sums (monoisotopic, +1)
    bool lowres = false;        ///< Query::lowres
    std::size_t scans = 0;    ///< MS1 scans in its window
    std::vector<Match> matches;
  };

  /**
    @brief Summed intensities of one query over its window (the accumulators evaluate() reads).
  */
  struct Accum
  {
    std::size_t scans = 0;
    /// [shift][iso]: sum of y, sum of y^2, sum of x*y (x: the precursor's own envelope at the same iso), scans with x > 0 and y > 0.
    std::array<std::array<double, NUM_ISO>, NUM_SHIFTS> sy{}, syy{}, sxy{};
    std::array<std::array<std::uint32_t, NUM_ISO>, NUM_SHIFTS> both{};
    /// The precursor's own envelope per scan, in scan order.
    std::vector<std::array<float, NUM_ISO>> x;
    /// Charge candidates (Query::inferred): sum at the stated m/z + C/(2z).
    double half = 0;
    /// [shift][iso]: intensity and intensity x m/z within centroid_ppm (the measured position).
    std::array<std::array<double, NUM_ISO>, NUM_SHIFTS> wy{}, wmz{};
  };

  /**
    @brief The averagine isotope abundance of isotope @p k relative to the monoisotopic peak.

    @param[in] mass Neutral mass (Da).
    @param[in] k Isotope (0..24).
    @return I(k) / I(0); 0 beyond the table.
  */
  double averagineRatio(double mass, int k);

  /**
    @brief Decides one query from its accumulators (the rules in the file comment).

    @param[in] q The query.
    @param[in] a Its accumulators.
    @param[in] s Settings.
    @param[in] sh shifts(s.decoy_offset).
    @return The evaluation.
  */
  Evaluated evaluate(const Query& q, const Accum& a, const Settings& s, const std::array<Shift, NUM_SHIFTS>& sh);

  /**
    @brief Streams MS1 spectra past the queries.
  */
  class Finder
  {
  public:
    /// @param[in] queries The queries, in any order.
    Finder(std::vector<Query> queries, const Settings& s);
    ~Finder();
    Finder(const Finder&) = delete;
    Finder& operator=(const Finder&) = delete;

    /**
      @brief Adds one MS1 spectrum. Spectra come in retention-time order.

      @param[in] rt Retention time (s).
      @param[in] mz Peak m/z, ascending.
      @param[in] intensity Peak intensities.
      @param[in] im Peak 1/K0, or nullptr when the spectrum has none.
      @param[in] n Peaks.
    */
    void addMs1(double rt, const double* mz, const float* intensity, const float* im, std::size_t n);

    /// Evaluates every query still open; after this no spectrum may be added. addMs1() buffers spectra and sums them
    /// into their queries in batches (one parallel region per batch, not per spectrum); the result is the same.
    void finish();

    /// MS1 spectra added.
    std::size_t ms1() const { return ms1_; }
    /// MS1 spectra with ion mobility.
    std::size_t ms1Im() const { return ms1_im_; }
    /// Queries left out for a charge below Settings::z_min.
    std::size_t lowCharge() const { return low_charge_; }
    /// Format 4: MS2 precursors without a charge that were looked up at candidate charges.
    std::size_t chargeless() const { return chargeless_; }
    /// Queries left out without a finite retention time or m/z.
    std::size_t badRt() const { return bad_rt_; }
    /// The evaluations, in the queries' retention-time order. Complete only after finish(): before it, the queries
    /// closed in the current batch are not in it yet.
    const std::vector<Evaluated>& evaluated() const { return done_; }

  private:
    struct Open;
    struct Scan;
    /// What flush_() appends to done_, in the order addMs1() met it: a query closed in this batch (closing_) or one
    /// whose window held no MS1 (q_).
    struct Event
    {
      bool closed;
      std::size_t index;
    };
    void close_(double rt);
    /// Sums one buffered scan into one open query (the per-scan work; reads only the scan and the query).
    void accumulate_(Open& o, const Scan& sc) const;
    /// Sums the buffered scans into the queries that read them (one parallel region), then evaluates the queries
    /// closed in the batch in their order.
    void flush_();
    Settings s_;
    std::array<Shift, NUM_SHIFTS> sh_;
    std::vector<double> offsets_;  // the distinct positions (Da from the precursor), ascending
    std::array<std::array<std::size_t, NUM_ISO>, NUM_SHIFTS> position_{};  // [shift][iso]: its index in offsets_
    std::vector<Query> q_;  // sorted by rt
    std::size_t next_ = 0;
    std::vector<std::unique_ptr<Open>> open_;
    // The current batch: the MS1 scans some query reads, the queries closed since the last flush_(), and the order
    // their evaluations go to done_ in.
    std::vector<std::unique_ptr<Scan>> buf_;
    std::size_t buf_peaks_ = 0;
    std::vector<std::unique_ptr<Open>> closing_;
    std::vector<Event> events_;
    std::vector<Evaluated> done_;
    std::size_t ms1_ = 0, ms1_im_ = 0, low_charge_ = 0, bad_rt_ = 0, chargeless_ = 0;
  };

  /// The fragment evidence for one heavy residue: one vote per de-duplicated pair, from its heavy-form MS2.
  struct Residue
  {
    std::size_t ends_agree = 0, ends_other = 0;  ///< pairs with a tag ending in the heavy residue / in other K or R forms only
    std::string ends_check;         ///< pass, fail (share below Settings::ends_agree_min), few (below Settings::ends_min)
    std::size_t y1_confirm = 0, y1_contradict = 0;  ///< pairs showing the heavy y1 only / the light y1 only
    std::size_t y1_both = 0;        ///< pairs showing both y1 ions (no vote)
    std::size_t ends_light = 0;     ///< the control: pairs whose LIGHT-form MS2 have a tag ending in the heavy residue
    std::size_t y1_light = 0;       ///< the control: pairs whose LIGHT-form MS2 show the heavy y1 only
    std::string y1_check;           ///< pass, fail (confirm share below Settings::y1_confirm_min), few (below Settings::y1_min)
    double ends_z = 0;              ///< two-proportion z of the heavy end in the heavy forms' MS2 against the light forms' MS2
    std::string contrast_check;     ///< pass (ends_agree >= Settings::ends_min and ends_z >= Settings::contrast_z), fail, few
    bool confirms() const { return ends_check == "pass" || y1_check == "pass" || contrast_check == "pass"; }
  };

  /// One label of the format-3 call. Its Residue part is the label's residue (the 6.020129 Da shift: Arg6).
  struct LabelResult : Residue
  {
    Residue lys6;                   ///< the 6.020129 Da shift read as Lys6 (K+6 y1 and end); empty for the other labels
    std::string name;               ///< labels()[l].name
    std::string named;              ///< the name the run call uses: name, or for the 6.020129 Da shift Arg6, Lys6 or
                                    ///< Arg6+Lys6 (the residues whose y1 or ends check passes)
    std::size_t pairs = 0;          ///< de-duplicated label-shift pairs, one labelled residue (n = 1), both directions
    std::size_t pairs_n2 = 0;       ///< de-duplicated pairs two labelled residues apart (reported, not called)
    double decoys_n2 = 0;           ///< their decoys
    std::size_t pairs_heavy_prec = 0;  ///< of them found from the heavy form's MS2
    std::size_t pairs_light_prec = 0;  ///< of them found from the light form's MS2
    double decoys = 0;              ///< mean de-duplicated pairs of the two decoy shifts
    double rate = 0;                ///< (pairs - decoys) / features, >= 0
    std::array<double, 2> ci{0.0, 1.0};  ///< Wilson 95% interval of pairs / features
    double heavy_fraction = -1;     ///< sum heavy / sum (heavy + light) over the pairs; < 0 without pairs
    std::size_t y1_lowres = 0;      ///< heavy-form MS2 of pairs read in an ion trap or by an unknown analyzer (no vote under y1_hires_only)
    std::size_t pro6 = 0;           ///< format 4, Arg6: de-duplicated pairs set apart as heavy proline (Settings::split_pro)
    double shift_median = -1;       ///< median measured mass difference of the pairs (Da); < 0 without pairs. Arg6: of every
                                    ///< Arg6-window pair, heavy-proline pairs (pro6) included (format 3's measure; the median guard)
    double pairs_shift_median = -1; ///< format 5: the median of the pairs counted in @c pairs only (Arg6: pro6 left out; the
                                    ///< other labels: shift_median); < 0 without a measured shift. The shift check reads it
    std::string shift_check;        ///< format 5 (Settings::shift_tol > 0): pass, fail (pairs_shift_median further than shift_tol
                                    ///< from the label), "" else
    std::string call;               ///< present (the pair rule holds and the y1 or the ends check passes), unconfirmed
                                    ///< (the pair rule holds, neither check passes), not_detected, not_assessable
    std::string basis;              ///< ms1_pairs (present, unconfirmed), or "-"
    std::string reason;             ///< not_assessable: no_ms1, few_features, pro_conversion (the 6.020129 Da shift next to Arg10); else ""
  };

  /// The format-3 call.
  struct Call
  {
    std::size_t queries = 0;        ///< MS2 precursors with a charge
    std::size_t no_charge = 0;      ///< MS2 precursors without one (not queried)
    std::size_t low_charge = 0;     ///< MS2 precursors below Settings::z_min (not queried)
    std::size_t inferred = 0;       ///< format 4: features whose charge was inferred from the MS1 envelope
    int format = 3;                 ///< 3, 4 or 5 (rows: format row, run section silac3, silac4 or silac5)
    std::size_t ms1 = 0, ms1_im = 0;
    std::size_t features = 0;       ///< de-duplicated precursor envelopes found
    std::string ms1_source;         ///< where MS1 came from, or why there is none
    bool called = false;
    std::string reason;             ///< no call: no_ms1, few_features
    std::string silac;              ///< present labels (LabelResult::named) joined by "+", or "none"
    std::string unconfirmed;        ///< unconfirmed labels joined by "+", or "none"
    std::array<LabelResult, NUM_LABELS> labels;
  };

  /**
    @brief Summarises the evaluations into the call.

    @param[in] ev Finder::evaluated().
    @param[in] s Settings.
    @return The call (queries, no_charge, ms1 and ms1_source are left for the caller).
  */
  Call summarise(const std::vector<Evaluated>& ev, const Settings& s);

  /// Format 4: an Arg6 match that looks like heavy proline made from Arg10 (measured shift, Arg10 chain, R+10 y1).
  bool proLike(const Evaluated& e, const Match& m, const Shift& sf, const std::array<Shift, NUM_SHIFTS>& sh,
               const Settings& s);

  /// The call when there is no MS1 to read (@p source says why).
  Call noMs1(const std::string& source);

  /**
    @brief The rows FASTAG_LABEL_FORMAT=5 appends after the label_call rows: section ms1pair, then silac<format>.

    @param[in] c The call.
    @param[in] s Settings.
    @return The report rows.
  */
  std::vector<Digest::Row> rows(const Call& c, const Settings& s);
}
