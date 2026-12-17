// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "ProteomeIndex.h"

#include "FastaFilter.h"  // MAX_FILTER_LEN, autoMinFilterLen

#include <OpenMS/CHEMISTRY/Residue.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <tuple>

using namespace OpenMS;

namespace FASTag
{
  namespace
  {
    // Interval-refinement steps per locateTag call. Generous: real tags spend
    // one step per character plus one per viable collapse branch, and dead
    // branches die on their first absent character. Only a pathological rule
    // set could approach it. Exhaustion silently returns the PARTIAL result
    // -- nobody logs it (a per-tag log in the hot loop would be spam), and
    // the forward and reversed searches share the one budget.
    constexpr size_t LOCATE_BUDGET = 10000;
  }

  void ProteomeIndexPart::build(const FASTAFile::FASTAEntry* first, const FASTAFile::FASTAEntry* last,
                                const std::vector<std::pair<char, double>>& fixed_mods,
                                double isobaric_tol, MassCarry* carry)
  {
    // Rebuildable: a second build() must fully replace the first.
    text_.clear(); is_i_.clear(); sa_.clear(); ckpt_.clear();
    starts_.clear(); acc_.clear(); bounds_.clear(); rules_.clear();
    residues_ = 0;

    // Residue masses with fixed mods folded in.
    std::fill(std::begin(mass_), std::end(mass_), 0.0);
    for (const Residue* r : ResidueDB::getInstance()->getResidues("Natural19WithoutI"))
    {
      const char c = r->getOneLetterCode()[0];
      mass_[static_cast<unsigned char>(c)] = r->getMonoWeight(Residue::Internal);
    }
    for (const auto& m : fixed_mods)
      if (m.first >= 0) mass_[static_cast<unsigned char>(m.first)] += m.second;

    if (isobaric_tol > 0) rules_ = deriveCollapseRules(isobaric_tol, fixed_mods);

    // Concatenate: folded text for matching, one '#' after every protein (also
    // a hard barrier -- locate can never match across it because '#' is never
    // a pattern character). Folding changes only I (to L) in a letter's
    // uppercase spelling, so one bit per position restores the original.
    size_t total = 1;
    for (const auto* e = first; e != last; ++e) total += e->sequence.size() + 1;
    // ProteomeIndex::planParts keeps every part within the limit; this guards
    // the 32-bit positions against any other caller.
    if (total > TEXT_LIMIT)
      throw Exception::InvalidValue(__FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
                                    "Index part exceeds its limit of " + std::to_string(TEXT_LIMIT) +
                                    " characters (4 GiB).",
                                    std::to_string(total));
    text_.reserve(total);
    is_i_.assign(total, false);
    for (const auto* ep = first; ep != last; ++ep)
    {
      const auto& e = *ep;
      starts_.push_back(static_cast<uint32_t>(text_.size()));
      acc_.push_back(e.identifier);
      for (char c : e.sequence)
      {
        const char n = normResidue(c);
        if (!n) continue;  // non-letters are dropped, matching FastaFilter
        if (c == 'I' || c == 'i') is_i_[text_.size()] = true;
        text_.push_back(n);
        if (n != RESIDUE_AMBIG) ++residues_;
      }
      text_.push_back(RESIDUE_AMBIG);
    }
    is_i_.resize(text_.size());

    // Prefix-mass checkpoints; sentinels and ambiguity residues contribute 0.
    // Double is mandatory: float's 24-bit mantissa is ~0.25 Da at a titin-scale
    // cumulative prefix, which would destroy ppm flank checks. One running sum
    // over the whole text, exactly what prefixMass_() re-adds from. A later
    // part (above 4 GiB) resumes the sum at the last checkpoint before it
    // and re-adds the masses since, in the same order, so its checkpoints
    // are those one index over the whole text would hold.
    const size_t n = text_.size();
    lead_ = carry ? carry->tail.size() : 0;
    for (size_t k = 0; k < lead_; ++k) lead_mass_[k] = carry->tail[k];
    const size_t nv = lead_ + n;  // virtual positions: the lead, then text_
    const auto massv = [this](size_t v) {
      return v < lead_ ? lead_mass_[v] : mass_[static_cast<unsigned char>(text_[v - lead_])];
    };
    ckpt_.resize(nv / PREFIX_STRIDE + 1);
    double run = carry ? carry->grid : 0.0;
    for (size_t v = 0; v < nv; ++v)
    {
      if (v % PREFIX_STRIDE == 0) ckpt_[v / PREFIX_STRIDE] = run;
      run += massv(v);
    }
    if (nv % PREFIX_STRIDE == 0) ckpt_[nv / PREFIX_STRIDE] = run;
    if (carry)
    {
      carry->grid = ckpt_[nv / PREFIX_STRIDE];
      carry->tail.clear();
      for (size_t v = nv - nv % PREFIX_STRIDE; v < nv; ++v) carry->tail.push_back(massv(v));
    }

    // Cleavage boundaries per '#'-free segment: segment start, every
    // after-K/R-not-before-P position, segment end. OpenMS 'Trypsin'
    // semantics exactly (cuts after K or R except before P) -- cross-checked
    // against ProteaseDigestion in the unit test.
    uint32_t seg = 0;
    size_t i = 0;
    while (i < n)
    {
      if (text_[i] == RESIDUE_AMBIG) { ++i; continue; }
      const size_t seg_start = i;
      while (i < n && text_[i] != RESIDUE_AMBIG) ++i;
      const size_t seg_end = i;
      bounds_.emplace_back(static_cast<uint32_t>(seg_start), seg);
      for (size_t p = seg_start; p + 1 < seg_end; ++p)
        if ((text_[p] == 'K' || text_[p] == 'R') && text_[p + 1] != 'P')
          bounds_.emplace_back(static_cast<uint32_t>(p + 1), seg);
      bounds_.emplace_back(static_cast<uint32_t>(seg_end), seg);
      ++seg;
    }

    sa_ = suffixArray(text_);
  }

  std::vector<uint32_t> ProteomeIndexPart::suffixArray(const std::string& text)
  {
    // Counting-sort the suffixes into buckets by their first three characters
    // -- suffixLess's own leading key -- then sort each bucket on its own.
    // Bucket order is suffix order, so the concatenation is the array one
    // serial sort of the whole text produces (suffixLess is a total order),
    // whatever the thread count. Three characters, not two: a proteome's
    // biggest two-character bucket (LL) holds ~2.5% of all suffixes, which
    // alone would hold the sort to ~40x. Rank keeps the order: past the text
    // end (a shorter suffix) < '#' < 'A' .. 'Z'.
    constexpr size_t RANKS = 28, BUCKETS = RANKS * RANKS * RANKS, CHUNKS = 64;
    const char* t = text.data();
    const size_t n = text.size();
    const auto rank = [t, n](size_t p) -> size_t {
      return p >= n ? 0 : t[p] == RESIDUE_AMBIG ? 1 : static_cast<size_t>(t[p] - 'A') + 2;
    };
    const auto key = [&](size_t s) { return (rank(s) * RANKS + rank(s + 1)) * RANKS + rank(s + 2); };
    const auto chunkStart = [n](long long c) { return n * static_cast<size_t>(c) / CHUNKS; };
    // A small text sorts faster than a thread team wakes up.
    [[maybe_unused]] const bool par = n >= (size_t{1} << 16);  // read only by omp if()

    // Per-chunk bucket counts, then exclusive offsets bucket-major, chunk-minor,
    // so each chunk scatters its positions into a slot range of its own.
    std::vector<uint32_t> at(CHUNKS * BUCKETS, 0);
#pragma omp parallel for schedule(static) if(par)
    for (long long c = 0; c < static_cast<long long>(CHUNKS); ++c)
      for (size_t s = chunkStart(c); s < chunkStart(c + 1); ++s) ++at[c * BUCKETS + key(s)];
    std::vector<uint32_t> lo(BUCKETS + 1);
    uint32_t sum = 0;
    for (size_t b = 0; b < BUCKETS; ++b)
    {
      lo[b] = sum;
      for (size_t c = 0; c < CHUNKS; ++c)
      {
        const uint32_t k = at[c * BUCKETS + b];
        at[c * BUCKETS + b] = sum;
        sum += k;
      }
    }
    lo[BUCKETS] = sum;

    std::vector<uint32_t> sa(n);
#pragma omp parallel for schedule(static) if(par)
    for (long long c = 0; c < static_cast<long long>(CHUNKS); ++c)
      for (size_t s = chunkStart(c); s < chunkStart(c + 1); ++s)
        sa[at[c * BUCKETS + key(s)]++] = static_cast<uint32_t>(s);

    // Biggest buckets first, so the last one to start is a small one.
    std::vector<uint32_t> order(BUCKETS);
    for (size_t b = 0; b < BUCKETS; ++b) order[b] = static_cast<uint32_t>(b);
    std::sort(order.begin(), order.end(), [&lo](uint32_t x, uint32_t y) {
      return lo[x + 1] - lo[x] > lo[y + 1] - lo[y];
    });
#pragma omp parallel for schedule(dynamic, 1) if(par)
    for (long long i = 0; i < static_cast<long long>(BUCKETS); ++i)
    {
      const uint32_t b = order[i];
      std::sort(sa.begin() + lo[b], sa.begin() + lo[b + 1],
                [t, n](uint32_t x, uint32_t y) { return suffixLess(t, n, x, y); });
    }
    return sa;
  }

  ProteomeIndexPart::Range ProteomeIndexPart::refine_(Range r, uint32_t depth, char c) const
  {
    // Within sa_[r.lo, r.hi) every suffix shares the first `depth` chars, so
    // the block is ordered by the char AT depth (valid to SORT_DEPTH); narrow
    // to the sub-block whose next char is c.
    const uint32_t* base = sa_.data();
    const auto lo = std::lower_bound(base + r.lo, base + r.hi, c,
        [this, depth](uint32_t s, char ch) { return charAt_(s + depth) < ch; });
    const auto hi = std::upper_bound(lo, base + r.hi, c,
        [this, depth](char ch, uint32_t s) { return ch < charAt_(s + depth); });
    return {static_cast<uint32_t>(lo - base), static_cast<uint32_t>(hi - base)};
  }

  void ProteomeIndexPart::descend_(const std::string& tag, size_t i, Range r, uint32_t depth,
                                  bool reversed, size_t& budget, std::vector<TagOcc>& out) const
  {
    if (r.lo >= r.hi || budget == 0) return;
    if (i == tag.size())
    {
      for (uint32_t s = r.lo; s < r.hi; ++s)
        out.push_back({sa_[s], static_cast<uint16_t>(depth), reversed});
      return;
    }
    const char c = tag[i];
    --budget;
    descend_(tag, i + 1, refine_(r, depth, c), depth + 1, reversed, budget, out);
    // Collapse branch: this tag residue may be spelled as a two-residue pair
    // in the database (query-side inversion of FastaFilter's DB-side
    // contraction; coverage-equivalent, established in the unit test).
    for (const CollapseRule& rule : rules_)
    {
      if (rule.one != c) continue;
      if (budget == 0) return;
      --budget;
      const Range ra = refine_(r, depth, rule.a);
      if (ra.lo >= ra.hi) continue;
      descend_(tag, i + 1, refine_(ra, depth + 1, rule.b), depth + 2, reversed, budget, out);
    }
  }

  void ProteomeIndexPart::locateTag(const std::string& tag_in, bool both,
                                    std::vector<TagOcc>& out) const
  {
    // The SA comparator sorts to SORT_DEPTH chars and ties BY POSITION past
    // it, so refine_() is only valid to that depth. A collapse branch spends
    // up to two database chars per tag residue -- gate on the worst case, or
    // an over-long public-API query would binary-search position-ordered
    // blocks and silently miss occurrences. (TagReconciler's MAX_FILTER_LEN
    // gate keeps in-pipeline queries far inside this.)
    if (tag_in.size() * 2 > SORT_DEPTH) return;
    std::string tag;
    tag.reserve(tag_in.size());
    for (char c : tag_in)
    {
      const char f = normResidue(c);
      if (!f || f == RESIDUE_AMBIG) return;  // a tag never carries these
      tag.push_back(f);
    }
    if (tag.empty()) return;

    const size_t before = out.size();
    size_t budget = LOCATE_BUDGET;
    const Range all{0, static_cast<uint32_t>(sa_.size())};
    descend_(tag, 0, all, 0, /*reversed=*/false, budget, out);
    if (both)
    {
      std::string rev(tag.rbegin(), tag.rend());
      if (rev != tag) descend_(rev, 0, all, 0, /*reversed=*/true, budget, out);
    }
    // Dedup: a palindromic pattern or two collapse spellings can land on the
    // same (pos, len, reversed).
    std::sort(out.begin() + before, out.end(), [](const TagOcc& x, const TagOcc& y) {
      return std::tie(x.pos, x.len, x.reversed) < std::tie(y.pos, y.len, y.reversed);
    });
    out.erase(std::unique(out.begin() + before, out.end(),
                          [](const TagOcc& x, const TagOcc& y) {
                            return x.pos == y.pos && x.len == y.len && x.reversed == y.reversed;
                          }),
              out.end());
  }

  void ProteomeIndex::proteinHits(const std::string& tag, bool reversed, const std::vector<char>& decoy,
                                  std::vector<ProteinHit>& out) const
  {
    out.clear();
    std::vector<TagOcc> occ;
    locateTag(tag, reversed, occ);  // sorted by position: proteins come in database order
    for (const TagOcc& o : occ)
    {
      if (o.reversed != reversed) continue;
      const uint32_t i = proteinIndexAt(o.pos);
      if (i >= proteins_) continue;
      if (!out.empty() && out.back().protein == i) continue;  // its first occurrence is kept
      const uint32_t start = proteinOffset(o.pos) + 1;
      out.push_back({i, start, start + o.len - 1u});
    }
    if (!decoy.empty())
      std::stable_partition(out.begin(), out.end(), [&decoy](const ProteinHit& h) {
        return h.protein >= decoy.size() || !decoy[h.protein];
      });
  }

  std::string fastaGeneName(const std::string& description)
  {
    for (size_t p = description.find("GN="); p != std::string::npos; p = description.find("GN=", p + 1))
    {
      if (p > 0 && !std::isspace(static_cast<unsigned char>(description[p - 1]))) continue;
      size_t e = p + 3;
      while (e < description.size() && !std::isspace(static_cast<unsigned char>(description[e]))) ++e;
      return description.substr(p + 3, e - p - 3);
    }
    return std::string();
  }

  std::string dbProteinCells(const ProteomeIndex& idx, const std::vector<std::string>& genes,
                             const std::vector<ProteomeIndex::ProteinHit>& hits, size_t n)
  {
    if (hits.empty()) return "-\t-\t0";
    std::string prot, gene;
    const size_t k = std::min(n, hits.size());
    for (size_t j = 0; j < k; ++j)
    {
      const ProteomeIndex::ProteinHit& h = hits[j];
      if (j) { prot += ';'; gene += ';'; }
      prot += idx.accession(h.protein);
      prot += '@';
      prot += std::to_string(h.start);
      prot += '-';
      prot += std::to_string(h.end);
      const std::string* g = h.protein < genes.size() ? &genes[h.protein] : nullptr;
      gene += (g && !g->empty()) ? *g : std::string("-");
    }
    return prot + '\t' + gene + '\t' + std::to_string(hits.size());
  }

  void ProteomeIndexPart::windowsAt(uint32_t pos, uint32_t len, int missed_cleavages,
                                    std::vector<Window>& out) const
  {
    // Boundaries at/left of pos and at/right of pos+len, same segment, with
    // the internal-site count = (index distance - 1) capped at MC.
    const auto cmp = [](const std::pair<uint32_t, uint32_t>& b, uint32_t p) {
      return b.first < p;
    };
    if (bounds_.empty()) return;  // a database of only ambiguity residues
    auto it = std::lower_bound(bounds_.begin(), bounds_.end(), pos, cmp);
    // it = first boundary >= pos; the start candidates walk left from here.
    if (it == bounds_.begin() && it->first > pos) return;  // before any segment
    auto sit = (it != bounds_.end() && it->first == pos) ? it : std::prev(it);
    const uint32_t seg = sit->second;

    auto eit = std::lower_bound(bounds_.begin(), bounds_.end(), pos + len, cmp);
    if (eit == bounds_.end() || eit->second != seg) return;  // spans a barrier

    const long si = sit - bounds_.begin();
    const long ei = eit - bounds_.begin();
    for (long s = si; s >= 0 && si - s <= missed_cleavages; --s)
    {
      if (bounds_[s].second != seg) break;
      for (long e = ei; e < static_cast<long>(bounds_.size()) && e - ei <= missed_cleavages; ++e)
      {
        if (bounds_[e].second != seg) break;
        // internal cleavage sites strictly inside (s, e)
        if ((e - s - 1) > missed_cleavages) continue;
        if (bounds_[e].first <= bounds_[s].first) continue;
        out.push_back({bounds_[s].first, bounds_[e].first});
      }
    }
  }

  void ProteomeIndexPart::windowsByMass(uint32_t pos, uint32_t len, const std::vector<double>& want_n,
                                        const std::vector<double>& want_c, double tol,
                                        std::vector<Window>& out) const
  {
    if (want_n.empty() || want_c.empty() || pos + len > text_.size()) return;
    for (uint32_t k = pos; k < pos + len; ++k)
      if (text_[k] == RESIDUE_AMBIG) return;
    const auto max_of = [](const std::vector<double>& v) {
      double m = v.front();
      for (double x : v) m = std::max(m, x);
      return m;
    };
    const auto hit = [tol](const std::vector<double>& v, double m) {
      for (double x : v)
        if (std::fabs(m - x) <= tol) return true;
      return false;
    };
    // Starts: walk left from pos while the N-side mass can still reach a
    // wanted one; the segment ends at a sentinel or an ambiguity residue.
    std::vector<uint32_t> starts, ends;
    const double lim_n = max_of(want_n) + tol, lim_c = max_of(want_c) + tol;
    double m = 0.0;
    for (uint32_t s = pos;; --s)
    {
      if (s < pos) m += mass_[static_cast<unsigned char>(text_[s])];
      if (m > lim_n) break;
      if (hit(want_n, m)) starts.push_back(s);
      if (s == 0 || text_[s - 1] == RESIDUE_AMBIG) break;
    }
    m = 0.0;
    for (uint32_t e = pos + len; e <= text_.size(); ++e)
    {
      if (e > pos + len) m += mass_[static_cast<unsigned char>(text_[e - 1])];
      if (m > lim_c) break;
      if (hit(want_c, m)) ends.push_back(e);
      if (e == text_.size() || text_[e] == RESIDUE_AMBIG) break;
    }
    std::reverse(starts.begin(), starts.end());
    for (uint32_t s : starts)
      for (uint32_t e : ends)
        if (e > s) out.push_back({s, e});
  }

  std::string ProteomeIndexPart::proteinText(uint32_t i) const
  {
    const uint32_t from = starts_[i];
    std::string s = originalText(from, from + proteinLength(i));
    for (char& c : s)
      if (c == RESIDUE_AMBIG) c = 'X';
    return s;
  }

  std::string ProteomeIndexPart::originalText(uint32_t from, uint32_t to) const
  {
    std::string s = text_.substr(from, to - from);
    for (size_t k = 0; k < s.size(); ++k)
      if (is_i_[from + k]) s[k] = 'I';
    return s;
  }

  uint32_t ProteomeIndexPart::proteinIndexAt(uint32_t pos) const
  {
    const size_t i = static_cast<size_t>(
        std::upper_bound(starts_.begin(), starts_.end(), pos) - starts_.begin());
    return static_cast<uint32_t>(i > 0 ? i - 1 : starts_.size());
  }

  const std::string& ProteomeIndex::proteinAt(Pos pos) const
  {
    static const std::string none;
    const uint32_t i = proteinIndexAt(pos);
    return i < proteins_ ? accession(i) : none;
  }

  uint32_t ProteomeIndexPart::proteinOffset(uint32_t pos) const
  {
    const size_t i = static_cast<size_t>(
        std::upper_bound(starts_.begin(), starts_.end(), pos) - starts_.begin());
    return i > 0 ? pos - starts_[i - 1] : pos;
  }

  size_t ProteomeIndexPart::residueCountOf(uint32_t i) const
  {
    if (i >= starts_.size()) return 0;
    const size_t end = i + 1 < starts_.size() ? starts_[i + 1] : text_.size();
    return static_cast<size_t>(std::count_if(text_.begin() + starts_[i], text_.begin() + static_cast<std::ptrdiff_t>(end),
                                             [](char c) { return c != RESIDUE_AMBIG; }));
  }

  int ProteomeIndex::autoMinLen() const { return autoMinFilterLen(residues_, true); }

  std::vector<size_t> ProteomeIndex::planParts(size_t count, const std::function<uint64_t(size_t)>& length,
                                               uint64_t part_limit)
  {
    const uint64_t cap = ProteomeIndexPart::TEXT_LIMIT;
    // Protein ordinals are 32-bit, and proteinIndexAt() answers proteinCount()
    // for "none".
    if (count >= cap)
      throw Exception::InvalidParameter(
          __FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
          "The database holds " + std::to_string(count) + " proteins; the index holds at most " +
          std::to_string(cap - 1) + ".");
    const uint64_t limit = std::min(part_limit, cap);
    std::vector<size_t> ends;
    uint64_t total = 1;  // what ProteomeIndexPart::build() counts
    for (size_t i = 0; i < count; ++i)
    {
      const uint64_t add = length(i) + 1;
      if (1 + add > cap)
        throw Exception::InvalidParameter(
            __FILE__, __LINE__, OPENMS_PRETTY_FUNCTION,
            "FASTA entry " + std::to_string(i + 1) + " has a sequence of " + std::to_string(add - 1) +
            " characters; the index holds at most " + std::to_string(cap - 2) +
            " per protein (4 GiB of text).");
      if (i > 0 && total + add > limit)
      {
        ends.push_back(i);
        total = 1;
      }
      total += add;
    }
    ends.push_back(count);
    return ends;
  }

  void ProteomeIndex::build(const std::vector<FASTAFile::FASTAEntry>& entries,
                            const std::vector<std::pair<char, double>>& fixed_mods,
                            double isobaric_tol, uint64_t part_limit)
  {
    // Rebuildable: a second build() must fully replace the first.
    parts_.clear(); first_pos_.clear(); first_protein_.clear();
    residues_ = 0; proteins_ = 0;
    const std::vector<size_t> ends =
        planParts(entries.size(), [&entries](size_t i) { return static_cast<uint64_t>(entries[i].sequence.size()); },
                  part_limit);
    parts_.resize(ends.size());
    Pos pos = 0;
    size_t from = 0;
    ProteomeIndexPart::MassCarry carry;
    for (size_t k = 0; k < ends.size(); ++k)
    {
      parts_[k].build(entries.data() + from, entries.data() + ends[k], fixed_mods, isobaric_tol, &carry);
      first_pos_.push_back(pos);
      first_protein_.push_back(static_cast<uint32_t>(from));
      pos += parts_[k].textSize();
      residues_ += parts_[k].residueCount();
      proteins_ += parts_[k].proteinCount();
      from = ends[k];
    }
  }

  void ProteomeIndex::locateTag(const std::string& tag, bool both, std::vector<TagOcc>& out) const
  {
    // Each part sorts and deduplicates its own occurrences, and the parts are
    // in text order, so their concatenation is sorted. Each part has its own
    // LOCATE_BUDGET. A branch alive in a part is alive in the whole text, so
    // no part spends more than one index over the whole text would; while
    // that index would not exhaust the budget, the parts return exactly its
    // occurrences. Where it would (a pathological rule set), it returns a
    // partial result and the split can return more. One part: no difference.
    thread_local std::vector<ProteomeIndexPart::TagOcc> occ;  // no allocation per call
    for (size_t k = 0; k < parts_.size(); ++k)
    {
      occ.clear();
      parts_[k].locateTag(tag, both, occ);
      for (const auto& o : occ) out.push_back({first_pos_[k] + o.pos, o.len, o.reversed});
    }
  }

  void ProteomeIndex::windowsAt(Pos pos, uint32_t len, int missed_cleavages, std::vector<Window>& out) const
  {
    if (parts_.empty()) return;
    // An occurrence never spans a '#' and so never two parts.
    const size_t k = partOf_(pos);
    const Pos off = first_pos_[k];
    if (pos - off + len > parts_[k].textSize()) return;
    thread_local std::vector<ProteomeIndexPart::Window> w;
    w.clear();
    parts_[k].windowsAt(static_cast<uint32_t>(pos - off), len, missed_cleavages, w);
    for (const auto& x : w) out.push_back({off + x.start, off + x.end});
  }

  void ProteomeIndex::windowsByMass(Pos pos, uint32_t len, const std::vector<double>& want_n,
                                    const std::vector<double>& want_c, double tol, std::vector<Window>& out) const
  {
    if (parts_.empty()) return;
    const size_t k = partOf_(pos);
    const Pos off = first_pos_[k];
    if (pos - off + len > parts_[k].textSize()) return;
    thread_local std::vector<ProteomeIndexPart::Window> w;
    w.clear();
    parts_[k].windowsByMass(static_cast<uint32_t>(pos - off), len, want_n, want_c, tol, w);
    for (const auto& x : w) out.push_back({off + x.start, off + x.end});
  }

  std::string ProteomeIndex::proteinText(uint32_t i) const
  {
    const size_t k = partOfProtein_(i);
    return parts_[k].proteinText(i - first_protein_[k]);
  }

  double ProteomeIndex::massBetween(Pos from, Pos to) const
  {
    // One part (every database below 4 GiB): the part's own difference of
    // prefix masses. Parts continue one running sum (MassCarry), so with
    // several the prefixes are still the whole text's, bit for bit; a
    // position where two parts meet has the same prefix in both.
    if (parts_.size() == 1)
      return parts_[0].massBetween(static_cast<uint32_t>(from), static_cast<uint32_t>(to));
    if (parts_.empty()) return 0.0;
    const auto prefix = [this](Pos g) {
      const size_t k = partOf_(g);
      return parts_[k].prefixMass(static_cast<uint32_t>(g - first_pos_[k]));
    };
    return prefix(to) - prefix(from);
  }

  uint32_t ProteomeIndex::proteinIndexAt(Pos pos) const
  {
    if (parts_.empty()) return 0;
    const size_t k = partOf_(pos);
    const ProteomeIndexPart& p = parts_[k];
    const uint32_t i = p.proteinIndexAt(static_cast<uint32_t>(std::min<Pos>(pos - first_pos_[k], ProteomeIndexPart::TEXT_LIMIT)));
    return i < p.proteinCount() ? first_protein_[k] + i : static_cast<uint32_t>(proteins_);
  }

  uint32_t ProteomeIndex::proteinOffset(Pos pos) const
  {
    if (parts_.empty()) return static_cast<uint32_t>(pos);
    const size_t k = partOf_(pos);
    return parts_[k].proteinOffset(static_cast<uint32_t>(pos - first_pos_[k]));
  }

  std::string ProteomeIndex::originalText(Pos from, Pos to) const
  {
    if (parts_.size() == 1) return parts_[0].originalText(static_cast<uint32_t>(from), static_cast<uint32_t>(to));
    std::string s;
    for (size_t k = partOf_(from); k < parts_.size() && first_pos_[k] < to; ++k)
    {
      const Pos off = first_pos_[k], end = off + parts_[k].textSize();
      const Pos a = std::max(from, off), b = std::min(to, end);
      if (a < b) s += parts_[k].originalText(static_cast<uint32_t>(a - off), static_cast<uint32_t>(b - off));
    }
    return s;
  }

  std::string ProteomeIndex::foldedText(Pos from, Pos to) const
  {
    if (parts_.size() == 1) return parts_[0].foldedText(static_cast<uint32_t>(from), static_cast<uint32_t>(to));
    std::string s;
    for (size_t k = partOf_(from); k < parts_.size() && first_pos_[k] < to; ++k)
    {
      const Pos off = first_pos_[k], end = off + parts_[k].textSize();
      const Pos a = std::max(from, off), b = std::min(to, end);
      if (a < b) s += parts_[k].foldedText(static_cast<uint32_t>(a - off), static_cast<uint32_t>(b - off));
    }
    return s;
  }

  size_t ProteomeIndex::residueCountOf(uint32_t i) const
  {
    if (i >= proteins_) return 0;
    const size_t k = partOfProtein_(i);
    return parts_[k].residueCountOf(i - first_protein_[k]);
  }
}
