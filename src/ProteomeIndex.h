// A per-run, in-memory locate index over a whole proteome: where does this
// tag occur, and what are the database flanking masses of a tryptic window
// around that occurrence? The substrate TagRecon needs to run at proteome
// scale (FastaFilter answers only "does this k-mer exist"; reconciliation
// needs positions, proteins and flank masses).
//
// One suffix array over the concatenated, I/L-folded proteome with '#'
// sentinels between proteins, plus prefix-mass checkpoints and per-segment
// tryptic cleavage boundaries: ~6.5 bytes per residue, 4 of them the suffix
// array. Human reference proteome: ~75 MB, ~1.4 s to build on one thread --
// cheap enough to rebuild per run, so nothing is persisted and there is no
// cache-invalidation surface.
//
// A suffix array holds 32-bit positions, so one holds at most 4 GiB of text
// (UINT32_MAX characters, proteins and their '#' sentinels). A larger
// database is split into parts of whole consecutive proteins, each with its
// own suffix array; ProteomeIndex addresses the concatenation with 64-bit
// positions. A database that fits is one part, built and queried exactly as
// before the split existed. Measured on Linux (F2, 2026-12-16), whole runs
// with the database as read: 8.4-9.0 bytes per text character at the peak
// (3.39 G characters: 30.3 GB, 28.2 GiB, in one part; 6.79 G: 60.8 GB,
// 56.6 GiB, in two). The
// prefix masses are one double running sum over the whole text, so their
// resolution falls with the text before a position: at 6.8 G characters
// (about 7.5e11 Da) a flank mass is good to about 1 mDa.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include "ResidueFold.h"

#include <OpenMS/FORMAT/FASTAFile.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace FASTag
{
  /**
    @brief One part of a ProteomeIndex: whole consecutive proteins whose text
    fits 32-bit positions.

    One suffix array over the concatenated, I/L-folded proteins with '#'
    sentinels between them, plus prefix-mass checkpoints and per-segment
    tryptic cleavage boundaries (see the file comment). Positions and protein
    ordinals are the part's own; ProteomeIndex maps them to the database's.
    Below the 4 GiB limit the database is one part, so this is the whole index.
  */
  class ProteomeIndexPart
  {
  public:
    /// One occurrence in this part's text (see ProteomeIndex::TagOcc).
    struct TagOcc
    {
      uint32_t pos;      ///< text position of the first matched database char
      uint16_t len;      ///< matched DATABASE length
      bool     reversed; ///< matched the reversed tag (b-ion reading)
    };
    /// One window [start, end) in this part's text (see ProteomeIndex::Window).
    struct Window
    {
      uint32_t start, end;  ///< text positions, half-open
    };

    /// The most text characters a part holds: 1 plus each protein's
    /// sequence length plus one, what build() checks (4 GiB less one).
    static constexpr uint64_t TEXT_LIMIT = 0xFFFFFFFFu;  // UINT32_MAX

    /// Prefix-mass checkpoint spacing. A lookup re-adds at most this many
    /// residue masses, in the order the build summed them, so every prefix is
    /// bit-identical to a full per-position array at 1/32 of its memory.
    static constexpr size_t PREFIX_STRIDE = 32;

    /**
      @brief The running residue-mass sum where one part ends and the next
      begins, so that the parts' prefix masses are those of one index over
      the whole text, bit for bit.
    */
    struct MassCarry
    {
      double grid = 0.0;         ///< the sum at the last whole-text multiple of PREFIX_STRIDE
      std::vector<double> tail;  ///< the masses summed after it, in order (fewer than PREFIX_STRIDE)
    };

    /**
      @brief Builds the part from entries [@p first, @p last); see ProteomeIndex::build.

      @param[in,out] carry The running sum where the text before this part
        ends (default: none, the part starts the text); left where this
        part ends.
      @throw OpenMS::Exception::InvalidValue when the entries exceed TEXT_LIMIT.
    */
    void build(const OpenMS::FASTAFile::FASTAEntry* first, const OpenMS::FASTAFile::FASTAEntry* last,
               const std::vector<std::pair<char, double>>& fixed_mods, double isobaric_tol,
               MassCarry* carry = nullptr);

    /// @brief Occurrences of @p tag in this part; see ProteomeIndex::locateTag.
    void locateTag(const std::string& tag, bool both, std::vector<TagOcc>& out) const;
    /// @brief See ProteomeIndex::windowsAt (part positions).
    void windowsAt(uint32_t pos, uint32_t len, int missed_cleavages, std::vector<Window>& out) const;
    /// @brief See ProteomeIndex::windowsByMass (part positions).
    void windowsByMass(uint32_t pos, uint32_t len, const std::vector<double>& want_n,
                       const std::vector<double>& want_c, double tol, std::vector<Window>& out) const;
    /// @brief See ProteomeIndex::proteinText (part ordinal).
    std::string proteinText(uint32_t i) const;
    /// @brief See ProteomeIndex::massBetween (part positions).
    double massBetween(uint32_t from, uint32_t to) const
    {
      return prefixMass_(to) - prefixMass_(from);
    }
    /// @brief Residue mass of the whole text before part position @p i.
    double prefixMass(uint32_t i) const { return prefixMass_(i); }
    /// @brief Part ordinal of the protein covering @p pos; proteinCount() before the first.
    uint32_t proteinIndexAt(uint32_t pos) const;
    /// @brief Accession of part protein @p i.
    const std::string& accession(uint32_t i) const { return acc_[i]; }
    /// @brief See ProteomeIndex::proteinLength (part ordinal).
    uint32_t proteinLength(uint32_t i) const
    {
      const size_t end = i + 1 < starts_.size() ? starts_[i + 1] : text_.size();
      return static_cast<uint32_t>(end - starts_[i] - 1);  // less the '#' sentinel
    }
    /// @brief See ProteomeIndex::proteinOffset (part positions).
    uint32_t proteinOffset(uint32_t pos) const;
    /// @brief See ProteomeIndex::originalText (part positions).
    std::string originalText(uint32_t from, uint32_t to) const;
    /// @brief See ProteomeIndex::foldedText (part positions).
    std::string foldedText(uint32_t from, uint32_t to) const
    {
      return text_.substr(from, to - from);
    }
    /// @brief Residues indexed (ambiguity residues and sentinels excluded).
    size_t residueCount() const { return residues_; }
    /// @brief See ProteomeIndex::residueCountOf (part ordinal).
    size_t residueCountOf(uint32_t i) const;
    /// @brief Proteins in this part.
    size_t proteinCount() const { return starts_.size(); }
    /// @brief Collapse rules derived at build().
    size_t collapseRuleCount() const { return rules_.size(); }
    /// @brief Characters of text (proteins and their '#' sentinels).
    size_t textSize() const { return text_.size(); }

    /// See ProteomeIndex::SORT_DEPTH.
    static constexpr size_t SORT_DEPTH = 64;
    /// @brief See ProteomeIndex::suffixLess.
    static bool suffixLess(const char* t, size_t n, uint32_t a, uint32_t b)
    {
      const size_t la = n - a, lb = n - b;
      const size_t l = std::min(std::min(la, lb), SORT_DEPTH);
      const int c = std::memcmp(t + a, t + b, l);
      if (c) return c < 0;
      if (l == SORT_DEPTH) return a < b;
      return la < lb;
    }
    /// @brief See ProteomeIndex::suffixArray.
    static std::vector<uint32_t> suffixArray(const std::string& text);

  private:
    struct Range { uint32_t lo, hi; };  ///< half-open SA interval

    /// Residue mass of the whole text before text_[i]. Checkpoints sit on the
    /// whole text's multiples of PREFIX_STRIDE: a part that starts lead_
    /// characters past one keeps those characters' masses (lead_mass_) and
    /// counts in virtual positions v = lead_ + i. The first part has
    /// lead_ = 0, so below 4 GiB this is the one-index sum.
    double prefixMass_(size_t i) const
    {
      const size_t v = i + lead_;
      double m = ckpt_[v / PREFIX_STRIDE];
      size_t k = v - v % PREFIX_STRIDE;
      for (; k < lead_ && k < v; ++k) m += lead_mass_[k];
      for (; k < v; ++k) m += mass_[static_cast<unsigned char>(text_[k - lead_])];
      return m;
    }

    char charAt_(size_t p) const { return p < text_.size() ? text_[p] : '\0'; }
    Range refine_(Range r, uint32_t depth, char c) const;
    void descend_(const std::string& tag, size_t i, Range r, uint32_t depth,
                 bool reversed, size_t& budget, std::vector<TagOcc>& out) const;

    std::string text_;              ///< folded, '#'-separated, trailing '#'
    std::vector<bool> is_i_;        ///< per text position: database spelled I (text_ has L)
    std::vector<uint32_t> sa_;      ///< suffix array over text_
    double mass_[128] = {};         ///< residue mass by char; 0 for '#'
    /// ckpt_[j] = residue mass of the whole text before virtual position
    /// j*PREFIX_STRIDE (text_[0..j*PREFIX_STRIDE) in the first part).
    std::vector<double> ckpt_;
    size_t lead_ = 0;                          ///< characters before this part since the last checkpoint
    double lead_mass_[PREFIX_STRIDE] = {};     ///< their masses
    std::vector<uint32_t> starts_;  ///< text start of each protein (sorted)
    std::vector<std::string> acc_;  ///< accession per protein
    /// Cleavage boundaries as (text position, segment id): segment start,
    /// after-K/R-not-before-P sites, segment end -- where a segment is a
    /// maximal run free of sentinels and ambiguity residues.
    std::vector<std::pair<uint32_t, uint32_t>> bounds_;
    std::vector<CollapseRule> rules_;
    size_t residues_ = 0;
  };

  /**
    @brief A per-run, in-memory locate index over a whole proteome.

    One suffix array over the concatenated, I/L-folded proteome with '#'
    sentinels between proteins, plus prefix-mass checkpoints and per-segment
    tryptic cleavage boundaries (see the file comment). Above 4 GiB of text
    the proteome is split into parts (ProteomeIndexPart) of whole proteins;
    positions here are the concatenation's, 64-bit.
  */
  class ProteomeIndex
  {
  public:
    /// A text position: proteins in database order, each followed by '#'.
    using Pos = uint64_t;

    /**
      @brief One occurrence of a (possibly collapse-respelled) tag in the text.
    */
    struct TagOcc
    {
      Pos      pos;      ///< text position of the first matched database char
      uint16_t len;      ///< matched DATABASE length (>= tag length when a
                         ///< collapse rule spelled one tag residue as two)
      bool     reversed; ///< matched the reversed tag (b-ion reading)
    };

    /**
      @brief One tryptic window [start, end) in text coordinates containing an
      occurrence, honoring missed cleavages.
    */
    struct Window
    {
      Pos start, end;  ///< text positions, half-open
    };

    /**
      @brief Builds the index; every query is const and thread-safe afterwards.

      Replaces any previous content.

      @param[in] entries The database entries, in database order.
      @param[in] fixed_mods (residue, delta mass in Da); shift residue masses in
        the prefix-mass array (database peptides carry fixed mods, so database
        flanks must too). Variable mods are deliberately absent -- they are
        what reconciliation discovers as mass gaps.
      @param[in] isobaric_tol > 0 derives collapse rules at that tolerance
        (Da; shared derivation with FastaFilter), letting a tag spelling N
        match a database spelling GG. 0 disables collapse branching.
      @param[in] part_limit The most text characters one part holds (1 plus
        each protein's length plus one); consecutive proteins share a part up
        to it, and a protein longer than it gets a part of its own. Capped at
        ProteomeIndexPart::TEXT_LIMIT, the default. Lower only to test the
        split on small databases (FASTAG_INDEX_PART_LIMIT): every answer,
        masses included, is the same however the text is split (locateTag
        and proteinHits: while one index would not exhaust its refinement
        budget, see locateTag).
      @throw OpenMS::Exception::InvalidParameter when one protein alone
        exceeds the 4 GiB part limit, or the database holds 2^32 - 1 or more
        proteins.
    */
    void build(const std::vector<OpenMS::FASTAFile::FASTAEntry>& entries,
               const std::vector<std::pair<char, double>>& fixed_mods,
               double isobaric_tol, uint64_t part_limit = ProteomeIndexPart::TEXT_LIMIT);

    /**
      @brief How build() splits @p count proteins into parts.

      Greedy in database order: a part takes proteins while 1 plus the sum of
      (length + 1) stays within @p part_limit (capped at
      ProteomeIndexPart::TEXT_LIMIT), and at least one.

      @param[in] count Number of proteins.
      @param[in] length Sequence length (FASTA characters) of protein i.
      @param[in] part_limit The most text characters per part.
      @return One past the last protein of each part; {0} for no proteins.
      @throw OpenMS::Exception::InvalidParameter when one protein alone
        exceeds ProteomeIndexPart::TEXT_LIMIT, or @p count is 2^32 - 1 or more.
    */
    static std::vector<size_t> planParts(size_t count, const std::function<uint64_t(size_t)>& length,
                                         uint64_t part_limit = ProteomeIndexPart::TEXT_LIMIT);

    /**
      @brief All occurrences of @p tag.

      Collapse rules are applied query-side. Deduplicated on (pos, len,
      reversed); sorted by them. Each part has its own refinement budget, so
      a split index returns what one index over the whole text returns as
      long as that index would not exhaust the budget; where it would (only a
      pathological rule set), the split can return more.

      @param[in] tag Base residues, N->C, unfolded ok.
      @param[in] both Also search the reversed tag.
      @param[in,out] out The occurrences are appended.
    */
    void locateTag(const std::string& tag, bool both, std::vector<TagOcc>& out) const;

    /**
      @brief One protein a tag occurs in, at its first occurrence (-fasta_proteins).
    */
    struct ProteinHit
    {
      uint32_t protein;  ///< protein ordinal (database order)
      uint32_t start;    ///< 1-based residue position of the first matched database residue
      uint32_t end;      ///< 1-based residue position of the last (start + TagOcc::len - 1)
    };

    /**
      @brief The distinct proteins @p tag occurs in, in one orientation.

      locateTag() with the occurrences of the other orientation dropped: an
      -fasta row whose filter hit was fwd lists only forward occurrences,
      a rev row only reversed ones. Each protein appears once, at its first
      occurrence; target proteins come before decoys, each group in
      database order.

      @param[in] tag Base residues, N->C, unfolded ok.
      @param[in] reversed The orientation (true: the reversed tag).
      @param[in] decoy Per protein ordinal, nonzero for a decoy entry; may be
        empty (no decoys).
      @param[out] out The proteins (replaced).
    */
    void proteinHits(const std::string& tag, bool reversed, const std::vector<char>& decoy,
                     std::vector<ProteinHit>& out) const;

    /**
      @brief Tryptic windows containing [pos, pos+len).

      Windows never span a sentinel or an ambiguity residue: both are hard
      cleavage barriers (a window beside an X is still usable; one
      containing it never forms).

      @param[in] pos Text position of the occurrence.
      @param[in] len Its length.
      @param[in] missed_cleavages Maximum number of internal cleavage sites.
      @param[in,out] out The windows are appended.
    */
    void windowsAt(Pos pos, uint32_t len, int missed_cleavages,
                   std::vector<Window>& out) const;

    /**
      @brief Windows by mass instead of by cleavage site (1.13 item 20).

      Every window [s, e) around [pos, pos+len) whose N-side mass (text
      [s, pos)) is within @p tol of one of @p want_n and whose C-side mass
      (text [pos+len, e)) is within @p tol of one of @p want_c, inside one
      sentinel- and ambiguity-free segment. A candidate set for tryPlace,
      which judges each flank at its own tolerance; ascending (start, end),
      no duplicates.

      @param[in] pos Text position of the occurrence.
      @param[in] len Its length.
      @param[in] want_n Wanted N-side masses (Da).
      @param[in] want_c Wanted C-side masses (Da).
      @param[in] tol Mass tolerance (Da).
      @param[in,out] out The windows are appended.
    */
    void windowsByMass(Pos pos, uint32_t len, const std::vector<double>& want_n,
                       const std::vector<double>& want_c, double tol, std::vector<Window>& out) const;

    /**
      @brief The database sequence of protein @p i as the index keeps it.

      Original spelling, ambiguity residues as 'X', so text position
      starts + k is residue k (proteinOffset's coordinates).

      @param[in] i Protein ordinal (database order).
      @return The sequence.
    */
    std::string proteinText(uint32_t i) const;

    /**
      @brief Sum of (fixed-mod-adjusted) residue masses over text [from, to).

      @param[in] from First text position.
      @param[in] to One past the last text position.
      @return The mass (Da).
    */
    double massBetween(Pos from, Pos to) const;

    /**
      @brief Accession of the protein covering text position @p pos.

      @param[in] pos Text position.
      @return The accession; empty when no protein covers @p pos.
    */
    const std::string& proteinAt(Pos pos) const;
    /**
      @brief Ordinal (0-based, database order) of the protein covering text position @p pos.

      @param[in] pos Text position.
      @return The ordinal; proteinCount() for a position before the first
        protein, which build() never produces.
    */
    uint32_t proteinIndexAt(Pos pos) const;
    /// @brief Accession of protein @p i.
    /// @param[in] i Protein ordinal (database order, i < proteinCount()).
    /// @return The accession.
    const std::string& accession(uint32_t i) const
    {
      const size_t k = partOfProtein_(i);
      return parts_[k].accession(i - first_protein_[k]);
    }
    /**
      @brief Residues the index keeps of protein @p i.

      The letters of its database sequence; ambiguity residues count, dropped
      non-letters do not.

      @param[in] i Protein ordinal (database order).
      @return The length.
    */
    uint32_t proteinLength(uint32_t i) const
    {
      const size_t k = partOfProtein_(i);
      return parts_[k].proteinLength(i - first_protein_[k]);
    }
    /**
      @brief 0-based residue position of text position @p pos in its protein.

      Known limit: counts the letters the index keeps, so a non-letter inside
      a database sequence (a mid-protein '*') shifts the positions after it.

      @param[in] pos Text position.
      @return The residue position.
    */
    uint32_t proteinOffset(Pos pos) const;

    /**
      @brief Original (unfolded, as-in-database) spelling of text [from, to).

      @param[in] from First text position.
      @param[in] to One past the last text position.
      @return The spelling.
    */
    std::string originalText(Pos from, Pos to) const;
    /**
      @brief Folded spelling of text [from, to) (what matching ran on).

      @param[in] from First text position.
      @param[in] to One past the last text position.
      @return The spelling.
    */
    std::string foldedText(Pos from, Pos to) const;

    /// @brief Number of residues indexed.
    /// @return The count.
    size_t residueCount() const { return residues_; }
    /**
      @brief The residues of protein @p i that residueCount() counts (ambiguity residues not).
      @param[in] i Protein ordinal (database order).
      @return The count; 0 for an ordinal out of range.
    */
    size_t residueCountOf(uint32_t i) const;
    /// @brief Number of proteins indexed.
    /// @return The count.
    size_t proteinCount() const { return proteins_; }
    /// @brief Number of collapse rules derived at build().
    /// @return The count.
    size_t collapseRuleCount() const { return parts_.empty() ? 0 : parts_.front().collapseRuleCount(); }
    /// @brief Number of parts (1 below the 4 GiB limit; 0 before build()).
    /// @return The count.
    size_t partCount() const { return parts_.size(); }

    /// @brief autoMinFilterLen() over this text, both orientations.
    /// @return The minimum filter length.
    int autoMinLen() const;

    /// Suffix order: the first SORT_DEPTH chars, ties broken by position -- a
    /// strict total order, so every correct sort yields the same array.
    /// SORT_DEPTH must exceed the longest pattern locate can ask about (a
    /// 25-residue tag collapse-respelled pair by pair is 50 database chars);
    /// past it the order is by position, which is fine BECAUSE locate refines
    /// character by character and never compares past the pattern.
    static constexpr size_t SORT_DEPTH = ProteomeIndexPart::SORT_DEPTH;
    /**
      @brief Suffix order of suffixes @p a and @p b of text @p t (see SORT_DEPTH).

      @param[in] t The text.
      @param[in] n Length of the text.
      @param[in] a Start of the first suffix.
      @param[in] b Start of the second suffix.
      @return true when suffix @p a sorts before suffix @p b.
    */
    static bool suffixLess(const char* t, size_t n, uint32_t a, uint32_t b)
    {
      return ProteomeIndexPart::suffixLess(t, n, a, b);
    }
    /**
      @brief Suffix array of @p text under suffixLess.

      Sorted in parallel over three-character buckets.

      @param[in] text The text ('#' and 'A'..'Z' only, at most 4 GiB).
      @return The suffix array.
    */
    static std::vector<uint32_t> suffixArray(const std::string& text)
    {
      return ProteomeIndexPart::suffixArray(text);
    }

  private:
    /// The part holding text position @p pos (the last part for the text's end).
    size_t partOf_(Pos pos) const
    {
      if (parts_.size() < 2) return 0;
      return static_cast<size_t>(std::upper_bound(first_pos_.begin(), first_pos_.end(), pos) -
                                 first_pos_.begin()) - 1;
    }
    /// The part holding protein ordinal @p i.
    size_t partOfProtein_(uint32_t i) const
    {
      if (parts_.size() < 2) return 0;
      return static_cast<size_t>(std::upper_bound(first_protein_.begin(), first_protein_.end(), i) -
                                 first_protein_.begin()) - 1;
    }

    std::vector<ProteomeIndexPart> parts_;  ///< in database order
    std::vector<Pos> first_pos_;            ///< text position of each part's first character
    std::vector<uint32_t> first_protein_;   ///< ordinal of each part's first protein
    size_t residues_ = 0;                   ///< over all parts
    size_t proteins_ = 0;                   ///< over all parts
  };
  /**
    @brief The gene name of a UniProt-style FASTA description (its GN= value).

    @param[in] description The FASTA description (the header after the identifier).
    @return The value after "GN=" up to the next whitespace; empty when there is none.
  */
  std::string fastaGeneName(const std::string& description);

  /**
    @brief The three -fasta_proteins cells of one -out row, tab-separated.

    db_proteins: the first @p n proteins as "identifier@start-end",
    ';'-separated; db_genes: their gene names (@p genes, per protein ordinal),
    ';'-separated, '-' for one without; db_protein_count: the number of
    distinct proteins. No proteins gives "-", "-", "0".

    @param[in] idx The index @p hits come from.
    @param[in] genes Gene name per protein ordinal of @p idx (empty: none).
    @param[in] hits The proteins (ProteomeIndex::proteinHits()).
    @param[in] n How many to name (>= 1).
    @return "db_proteins<TAB>db_genes<TAB>db_protein_count".
  */
  std::string dbProteinCells(const ProteomeIndex& idx, const std::vector<std::string>& genes,
                             const std::vector<ProteomeIndex::ProteinHit>& hits, size_t n);
}
