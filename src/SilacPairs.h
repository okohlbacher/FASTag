// SILAC from MS1 precursor pairs (-label_format 3; experimental, off by default).
//
// WHY THIS EXISTS: the tag-end SILAC call (format 2) failed its preregistered
// held-out test (output/silac-067551/RESULT-silac-v2.md in the project folder):
// the Arg10 end mass is the dipeptide A+L less H2O (0.008 Da), so label-free
// runs read as Arg10-labelled, and a heavy share inflates when the light form
// is rare. A SILAC pair in MS1 has no such alias: two isotope envelopes of the
// same charge, eluting together (and, on a timsTOF, at the same ion mobility),
// n x 4.025107 (Lys4), 6.020129 (Arg6), 8.014199 (Lys8) or 10.008269 (Arg10)
// Da apart. No two residues make an MS1 mass difference.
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
//     185.127, ...), not the light one. Where at least y1_min such spectra show
//     exactly one of the two, at least y1_confirm_min must show the heavy one.
//     (Development: a label-free lens run, PXD045734, has R-ending pairs 10.008
//     Da apart, a chemical variant: their heavy-form MS2 show the light R y1
//     in 97 %, the heavy one in 6 %, as any MS2.)
//   - The measured mass difference (monoisotopic centroids within
//     centroid_ppm, x z) per pair; its median per label is reported. Arg6
//     whose median lies nearer 6.0138 (heavy proline, 13C5 15N1, from Arg10)
//     than 6.0201 is not_assessable pro_conversion, as is Arg6 next to a
//     present Arg10.
//   - Tag ends (reported, not part of the call): a SILAC pair of one labelled
//     residue sits on a peptide ending in that residue; ends_check says
//     whether at least ends_agree_min of the paired spectra with tag ends of
//     one residue end in the label's. Dropped from the call after the Orbitrap
//     development check (PXD046238 LM05805, a used v2 run): true Arg6 and
//     Arg10 pairs had 0.43-0.45 R ends there (heavy MS2 with R+10 ends do not
//     vote, R+10 being A+L as well; other tags of a spectrum vote too).
//
// Format 4 (-label_format 4) adds charge inference, heavy proline set apart
// from Arg6, and an MS1 check of the heavy-only (tag-end) call: the v4 held-out
// test (PREREG-silac-v4) saw that path call Lys8 on two runs whose search
// named no label. A tag-end call now needs, among the de-duplicated features
// whose MS2 has a tag ending in the label's heavy residue (K+4, R+6, K+8,
// R+10), at least he_min with a light partner one label shift lower (pairs >=
// decoy_ratio x the decoy-shift partners), or with an enrichment peak: a
// 13C/15N/2H label at 98-99 % atom purity leaves one label atom light in 5-10 %
// of the heavy form, a co-eluting peak one isotope spacing below the
// monoisotopic one (enr_min..enr_max of it) that an unlabelled peptide does
// not have; on at least enr_share_min of the heavy-end features measured, and
// at least decoy_ratio x the features with such a peak two spacings below.
//
// Not validated on held-out data. The call constants (Settings) were set on
// development data (PXD067551, PXD045734); a preregistered test decides
// whether anything here becomes a default.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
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
  /// The four SILAC labels: Lys4, Arg6, Lys8, Arg10.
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
    const char* name;  ///< Lys4, Arg6, Lys8, Arg10
    char residue;      ///< K or R
    double delta;      ///< mass difference to the light residue (Da)
  };
  /// Lys4 (Label:2H(4)), Arg6 (Label:13C(6)), Lys8 (Label:13C(6)15N(2)), Arg10 (Label:13C(6)15N(4)).
  const std::array<Label, NUM_LABELS>& labels();

  /// Tag-end flags of a query's spectrum.
  enum EndFlags : std::uint8_t
  {
    END_K = 1,  ///< a counted tag of the spectrum ends in K, Lys4 or Lys8 (y or b route)
    END_R = 2,  ///< ... in R or Arg6 (Arg10 is left out: its end mass is A+L as well)
  };

  /// The y1 ions of K, Lys4, Lys8, R, Arg6, Arg10 (singly charged).
  const std::array<double, 6>& y1Masses();
  /**
    @brief Which y1 ions an MS2 spectrum shows: bit i for y1Masses()[i] when a
    peak within @p ppm carries at least @p min_rel of the base peak.

    @param[in] mz Peak m/z, ascending.
    @param[in] in Intensities.
    @param[in] n Peaks.
    @param[in] ppm Tolerance.
    @param[in] min_rel Relative intensity.
    @return The flags (bits 0..5).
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
    std::uint8_t heavy = 0;    ///< format 4: bit l when a counted tag of the spectrum ends in labels()[l]'s heavy residue
    bool lowres = false;       ///< format 5: the MS2 was read in an ion trap (its y1 does not vote under Settings::y1_hires_only)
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
    std::size_t ends_min = 20;       ///< paired spectra with tag ends of one residue before ends_check says pass or fail
    double ends_agree_min = 0.7;     ///< ... the share that must end in the label's residue; reported only, not part of the call
    std::size_t y1_min = 10;         ///< heavy-form MS2 of pairs with one y1 (heavy or light) before y1 is checked
    double y1_confirm_min = 0.5;     ///< ... then this share must show the heavy y1
    double ends_share_min = 0.8;     ///< heavy-only by tag ends: format-2 share
    double ends_ci_low_min = 0.5;    ///< ... and its Wilson lower bound
    bool keep_candidates = false;    ///< development: keep every candidate shift's measures (dump())
    // ---- format 4 (silac4, development) ----
    bool infer_charge = false;       ///< look up precursors without a charge at each charge 2..z_infer_max
    int z_infer_max = 5;
    double half_max = 0.25;          ///< a candidate charge z fails when the half-spacing position (C/(2z)) carries
                                     ///< >= this x the larger of its first two isotope peaks (the true charge is 2z or more)
    double iso1_min = 0.3, iso1_max = 3.0;  ///< ... or when its +1 isotope is outside [min, max] x the averagine
                                     ///< ratio at that charge (noise, not an isotope); of the rest the largest +1 wins
    bool split_pro = false;          ///< Arg6: pairs that look like heavy proline made from Arg10 are counted apart (pro6);
                                     ///< the median guard of format 3 stays (median of all Arg6-window pairs nearer 6.0138 Da)
    // ---- format 4 (silac5 track): the MS1 check of the heavy-only tag-end call ----
    bool heavy_ms1 = false;          ///< a tag-end (heavy-only) call needs MS1 support from the precursors of its heavy-end spectra
    double enr_min = 0.03;           ///< enrichment peak: the precursor's M-1 isotope >= this x its monoisotopic peak ...
    double enr_max = 0.3;            ///< ... and <= this (a larger one is another envelope)
    double enr_share_min = 0.2;      ///< ... on at least this share of the heavy-end features measured (development: heavy
                                     ///< forms of pairs 0.44, label-free Orbitrap features 0.06; M-2, the decoy, undercounts
                                     ///< the background: co-eluting envelopes reach M-1 more often than M-2)
    std::size_t he_min = 20;         ///< heavy-end features with support (light partners or enrichment peaks) before the check passes
    // ---- format 5 (the v6 candidate; setV6()): leads of the v5 held-out test (RESULT-silac-v5), set on development data ----
    bool y1_hires_only = false;      ///< (a) only high-resolution MS2 vote in the y1 check: an ion-trap MS2 is counted
                                     ///< apart (y1_lowres); a 20 ppm y1 test there is chance
    bool y1_both_confirms = false;   ///< (a) a heavy-form MS2 that shows the heavy and the light y1 confirms (a co-isolated
                                     ///< light peptide adds the light y1; v5 left such MS2 out and saw true Orbitrap HCD pairs fail)
    double shift_tol = 0;            ///< (b) > 0: an MS1-pair call needs the pairs' median measured shift within this (Da) of
                                     ///< the label's exact mass (shift_check); a chemical near-isobar a few mDa off fails it
    bool consistent_arg6_y1 = false;  ///< v7: use the same y1 resolution gate for Pro6 and Arg6, and only let retained pairs vote
  };

  /// Format 5: sets the v6 rules (y1_hires_only, y1_both_confirms, shift_tol 0.002 Da) on top of format 4's.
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

  /// The measures of one candidate shift (development dump only).
  struct Candidate
  {
    int shift = 0;
    float cos = 0, corr = 0;  ///< envelope cosine, co-elution Pearson
    std::uint32_t both = 0;   ///< scans with both forms
    float tail = 0;           ///< heavy monoisotopic peak / the light form's averagine tail there (1e9 when the tail is 0)
    float pre_heavy = 0, pre_light = 0;  ///< peak below the monoisotopic peak / what an envelope one lower would put there
    float peak = 0;           ///< the precursor's apex / the lower of its window edges
    float heavy = 0, light = 0;
    bool match = false;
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
    std::uint8_t heavy = 0;     ///< Query::heavy
    bool lowres = false;        ///< Query::lowres
    /// The precursor's own envelope one (enr) and two (enr2, the decoy) isotope spacings below its monoisotopic
    /// peak, relative to that peak, and their co-elution with it (Pearson over the window's scans, scans with both).
    /// A label made of 13C, 15N or 2H at 98-99 % atom purity puts 5-10 % of the heavy form one spacing lower
    /// (one light atom of 6-10); an unlabelled peptide has nothing there. enr < 0: not measured.
    double enr = -1, enr_corr = 0, enr2 = -1, enr2_corr = 0;
    std::uint32_t enr_both = 0, enr2_both = 0;
    std::size_t scans = 0;    ///< MS1 scans in its window
    std::vector<Match> matches;
    std::vector<Candidate> candidates;  ///< Settings::keep_candidates only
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

    /// Evaluates every query still open; after this no spectrum may be added.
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
    /// The evaluations, in the queries' retention-time order (after finish()).
    const std::vector<Evaluated>& evaluated() const { return done_; }

  private:
    struct Open;
    void close_(double rt);
    Settings s_;
    std::array<Shift, NUM_SHIFTS> sh_;
    std::vector<Query> q_;  // sorted by rt
    std::size_t next_ = 0;
    std::vector<std::unique_ptr<Open>> open_;
    std::vector<Evaluated> done_;
    std::size_t ms1_ = 0, ms1_im_ = 0, low_charge_ = 0, bad_rt_ = 0, chargeless_ = 0;
  };

  /// One label of the format-3 call.
  struct LabelResult
  {
    std::string name;
    std::size_t pairs = 0;          ///< de-duplicated label-shift pairs, one labelled residue (n = 1), both directions
    std::size_t pairs_n2 = 0;       ///< de-duplicated pairs two labelled residues apart (reported, not called)
    double decoys_n2 = 0;           ///< their decoys
    std::size_t pairs_heavy_prec = 0;  ///< of them found from the heavy form's MS2
    double decoys = 0;              ///< mean de-duplicated pairs of the two decoy shifts
    double rate = 0;                ///< (pairs - decoys) / features, >= 0
    std::array<double, 2> ci{0.0, 1.0};  ///< Wilson 95% interval of pairs / features
    double heavy_fraction = -1;     ///< sum heavy / sum (heavy + light) over the pairs; < 0 without pairs
    std::size_t ends_agree = 0, ends_other = 0;  ///< paired spectra with tag ends of the label's residue only / of the other only
    std::string ends_check;         ///< pass, fail (share below Settings::ends_agree_min), few (below Settings::ends_min)
    std::size_t y1_confirm = 0, y1_contradict = 0;  ///< heavy-form MS2 of pairs showing the heavy y1 only / the light y1 only
    std::string y1_check;           ///< pass, fail (confirm share below Settings::y1_confirm_min), few (below Settings::y1_min)
    std::size_t y1_both = 0;        ///< format 5: heavy-form MS2 of pairs showing both y1 ions (confirming under y1_both_confirms)
    std::size_t y1_lowres = 0;      ///< format 5: heavy-form MS2 of pairs read in an ion trap (not counted under y1_hires_only)
    std::size_t pro6 = 0;           ///< format 4, Arg6: de-duplicated pairs set apart as heavy proline (Settings::split_pro)
    double shift_median = -1;       ///< median measured mass difference of the pairs (Da); < 0 without pairs. Arg6: of every
                                    ///< Arg6-window pair, heavy-proline pairs (pro6) included (format 3's measure; the median guard)
    double pairs_shift_median = -1; ///< format 5: the median of the pairs counted in @c pairs only (Arg6: pro6 left out; the
                                    ///< other labels: shift_median); < 0 without a measured shift. The shift check reads it
    std::string shift_check;        ///< format 5 (Settings::shift_tol > 0): pass, fail (pairs_shift_median further than shift_tol
                                    ///< from the label), "" else
    // format 4, the MS1 check of a heavy-only (tag-end) call: de-duplicated features whose MS2 has a tag ending in
    // the label's heavy residue, and how many of them show MS1 support.
    std::size_t he_features = 0;    ///< heavy-end features
    std::size_t he_pairs = 0;       ///< ... with a light partner (label shift, one residue, the precursor the heavy form)
    double he_pair_decoys = 0;      ///< ... with a partner at the decoy shifts (mean of the two)
    std::size_t he_enr_n = 0;       ///< ... where the enrichment peak and its decoy could be measured
    std::size_t he_enr = 0;         ///< ... with an enrichment peak one spacing below the monoisotopic peak
    std::size_t he_enr_decoys = 0;  ///< ... with a peak of that kind two spacings below (the decoy)
    std::string ms1_check;          ///< pass, fail, few (format 4 heavy_ms1 only; else "")
    bool ends_unsupported = false;  ///< format 4: the tag ends alone would call it heavy only; the MS1 check did not pass
    std::string call;               ///< present, not_detected, not_assessable
    std::string basis;              ///< ms1_pairs, tag_ends (heavy only), or "-"
    std::string reason;             ///< not_assessable: no_ms1, few_features, pro_conversion (Arg6 next to Arg10); else ""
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
    std::string silac;              ///< present labels joined by "+", or "none"
    std::array<LabelResult, NUM_LABELS> labels;
  };

  /**
    @brief Summarises the evaluations into the call.

    @param[in] ev Finder::evaluated().
    @param[in] s Settings.
    @param[in] ends The format-2 call (its per-label tag-end shares, for heavy-only runs); may be nullptr.
    @return The call (queries, no_charge, ms1 and ms1_source are left for the caller).
  */
  Call summarise(const std::vector<Evaluated>& ev, const Settings& s, const Digest::Silac2Call* ends);

  /// Format 4: an Arg6 match that looks like heavy proline made from Arg10 (measured shift, Arg10 chain, R+10 y1).
  bool proLike(const Evaluated& e, const Match& m, const Shift& sf, const std::array<Shift, NUM_SHIFTS>& sh,
               const Settings& s);

  /// The call when there is no MS1 to read (@p source says why).
  Call noMs1(const std::string& source);

  /**
    @brief The rows -label_format 3 appends after the format-2 rows: section ms1pair, then silac3.

    @param[in] c The call.
    @param[in] s Settings.
    @return The report rows.
  */
  std::vector<Digest::Row> rows(const Call& c, const Settings& s);

  /**
    @brief Development dump: one TSV row per query and matched shift (FASTAG_SILAC3_DUMP).

    @param[in] path File to write.
    @param[in] ev The evaluations.
    @param[in] s Settings.
    @return false when the file cannot be written.
  */
  bool dump(const std::string& path, const std::vector<Evaluated>& ev, const Settings& s);

  /**
    @brief Development dump: one TSV row per evaluated feature, before de-duplication (FASTAG_SILAC4_FEATURES): its tag
    ends, heavy ends, enrichment measures (format 4 only; -1 otherwise) and label-shift partners.

    @param[in] path File to write.
    @param[in] ev The evaluations.
    @param[in] s Settings.
    @return false when the file cannot be written.
  */
  bool dumpFeatures(const std::string& path, const std::vector<Evaluated>& ev, const Settings& s);
}
