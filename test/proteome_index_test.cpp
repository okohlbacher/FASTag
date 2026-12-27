// ProteomeIndex: locate correctness against brute force, collapse-branching
// equivalence with FastaFilter's DB-side contraction, tryptic windows against
// OpenMS's own digestion, and flank masses against AASequence.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "ProteomeIndex.h"
#include "FastaFilter.h"

#include <OpenMS/CHEMISTRY/AASequence.h>
#include <OpenMS/CHEMISTRY/ProteaseDigestion.h>
#include <OpenMS/CHEMISTRY/ResidueDB.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace FASTag;
using namespace OpenMS;

namespace
{
  int failures = 0;
  void check(bool ok, const std::string& what)
  {
    if (!ok) { std::cerr << "FAIL: " << what << "\n"; ++failures; }
  }

  std::vector<FASTAFile::FASTAEntry> entries(const std::vector<std::string>& seqs)
  {
    std::vector<FASTAFile::FASTAEntry> out;
    for (size_t i = 0; i < seqs.size(); ++i)
      out.emplace_back("P" + std::to_string(i), "test", seqs[i]);
    return out;
  }

  /// Every (protein, offset) where `pat` occurs literally in the folded seqs.
  size_t bruteCount(const std::vector<std::string>& seqs, std::string pat)
  {
    for (char& c : pat) if (c == 'I') c = 'L';
    size_t n = 0;
    for (auto s : seqs)
    {
      std::string f;
      for (char c : s) { const char x = normResidue(c); if (x) f.push_back(x); }
      for (size_t i = 0; i + pat.size() <= f.size(); ++i)
        if (f.compare(i, pat.size(), pat) == 0) ++n;
    }
    return n;
  }
}

int main()
{
  std::mt19937 rng(42);
  const char AA[] = "ACDEFGHKLMNPQRSTVWY";

  // --- 1. locate vs brute force on random proteins, no collapse rules ---
  {
    std::vector<std::string> seqs;
    for (int p = 0; p < 20; ++p)
    {
      std::string s;
      for (int i = 0; i < 200; ++i) s += AA[rng() % 19];
      seqs.push_back(s);
    }
    ProteomeIndex idx;
    idx.build(entries(seqs), {}, /*isobaric_tol=*/0);

    for (int trial = 0; trial < 200; ++trial)
    {
      const auto& s = seqs[rng() % seqs.size()];
      const size_t k = 3 + rng() % 10;
      const size_t at = rng() % (s.size() - k);
      const std::string pat = s.substr(at, k);
      std::vector<ProteomeIndex::TagOcc> occ;
      idx.locateTag(pat, /*both=*/false, occ);
      check(occ.size() == bruteCount(seqs, pat),
            "locate count mismatch for " + pat);
      for (const auto& o : occ)
        check(idx.foldedText(o.pos, o.pos + o.len) == pat, "occurrence text mismatch");
    }
    // A pattern that is absent
    std::vector<ProteomeIndex::TagOcc> occ;
    idx.locateTag("WWWWWWWWWW", false, occ);
    check(occ.size() == bruteCount(seqs, "WWWWWWWWWW"), "absent-pattern count");
    std::cout << "1. locate == brute force over 200 random patterns\n";
  }

  // --- 2. orientation: reversed occurrences carry the flag; sentinels split ---
  {
    ProteomeIndex idx;
    idx.build(entries({"AAACDEFGGG", "GGGFEDCAAA"}), {}, 0);
    std::vector<ProteomeIndex::TagOcc> occ;
    idx.locateTag("CDEF", /*both=*/true, occ);
    // forward in protein 0, reversed in protein 1
    check(occ.size() == 2, "both orientations found");
    check(std::count_if(occ.begin(), occ.end(), [](auto& o) { return o.reversed; }) == 1,
          "exactly one reversed");
    // No match spanning proteins: "GGGGGG" exists only as two 3-runs split by '#'
    occ.clear();
    idx.locateTag("GGGGGG", true, occ);
    check(occ.empty(), "no match across the sentinel");
    std::cout << "2. orientation flags + sentinel isolation\n";
  }

  // --- 3. collapse equivalence with FastaFilter: tag N vs database GG ---
  {
    const std::string seq = "ARNDCQEGGHKLMFPSTWYV";
    ProteomeIndex idx;
    idx.build(entries({seq}), {}, /*isobaric_tol=*/0.04);
    check(idx.collapseRuleCount() > 0, "rules derived");

    std::vector<ProteomeIndex::TagOcc> occ;
    idx.locateTag("QENH", true, occ);  // N spells the database's GG
    bool found = false;
    for (const auto& o : occ)
      if (!o.reversed && o.len == 5 && idx.foldedText(o.pos, o.pos + o.len) == "QEGGH")
        found = true;
    check(found, "N-for-GG collapse located with db length 5");

    // Cross-check the SEMANTICS against FastaFilter on many random tags: the
    // filter contracts DB pairs, the index expands query singles -- accepted
    // sets must agree.
    FastaFilter filt(true);
    filt.load(entries({seq}));
    filt.setMinLen(4);
    filt.deriveCollapses(0.04);
    filt.build(4, 4);
    for (int trial = 0; trial < 3000; ++trial)
    {
      std::string tag;
      for (int i = 0; i < 4; ++i) tag += AA[rng() % 19];
      std::vector<ProteomeIndex::TagOcc> o2;
      idx.locateTag(tag, true, o2);
      const bool filter_hit = filt.match(tag) != FastaFilter::Hit::NONE;
      const bool index_hit = !o2.empty();
      check(filter_hit == index_hit,
            "filter/index disagreement on " + tag);
    }
    std::cout << "3. collapse equivalence with FastaFilter over 3000 tags\n";
  }

  // --- 4. tryptic windows vs ProteaseDigestion, with missed cleavages ---
  {
    const std::string prot = "MKAAARDDDKPEEEKFFFRGGG";  // KP = no cut after that K
    for (int mc = 0; mc <= 2; ++mc)
    {
      ProteomeIndex idx;
      idx.build(entries({prot}), {}, 0);

      ProteaseDigestion dig;
      dig.setEnzyme("Trypsin");
      dig.setMissedCleavages(mc);
      std::vector<AASequence> parts;
      dig.digest(AASequence::fromString(prot), parts);
      std::set<std::string> expected;
      for (const auto& p : parts) expected.insert(p.toUnmodifiedString());

      // Union of windows over every position must reproduce the digest set.
      std::set<std::string> got;
      std::vector<ProteomeIndex::Window> w;
      for (uint32_t pos = 0; pos < prot.size(); ++pos)
      {
        w.clear();
        idx.windowsAt(pos, 1, mc, w);
        for (const auto& win : w) got.insert(idx.originalText(win.start, win.end));
      }
      check(got == expected, "window set == ProteaseDigestion at mc=" + std::to_string(mc));
    }
    std::cout << "4. windowsAt == ProteaseDigestion for mc 0..2\n";
  }

  // --- 5. flank masses vs AASequence, fixed mods folded ---
  {
    const std::string prot = "MSTVWYAARSAMPLEVGATSDGKGTANLEFDSK";
    const double cam = 57.02146;
    ProteomeIndex idx;
    idx.build(entries({prot}), {{'C', cam}}, 0);
    // window "SAMPLEVGATSDGK" starts at 9; tag "PLE" at text pos 12..15
    std::vector<ProteomeIndex::TagOcc> occ;
    idx.locateTag("PLE", false, occ);
    check(occ.size() == 1, "PLE located once");
    std::vector<ProteomeIndex::Window> w;
    idx.windowsAt(occ[0].pos, occ[0].len, 0, w);
    check(w.size() == 1, "one tryptic window at mc=0");
    const double db_n = idx.massBetween(w[0].start, occ[0].pos);
    const double db_c = idx.massBetween(occ[0].pos + occ[0].len, w[0].end);
    const double want_n = AASequence::fromString("SAM").getMonoWeight(Residue::Internal);
    const double want_c = AASequence::fromString("VGATSDGK").getMonoWeight(Residue::Internal);
    check(std::fabs(db_n - want_n) < 1e-6, "N flank mass matches AASequence");
    check(std::fabs(db_c - want_c) < 1e-6, "C flank mass matches AASequence");
    check(idx.proteinAt(occ[0].pos) == "P0", "protein accession resolves");
    std::cout << "5. flank masses match AASequence\n";
  }

  // --- 6. ambiguity residues are hard barriers ---
  {
    ProteomeIndex idx;
    idx.build(entries({"AAAKXDDDK"}), {}, 0);
    std::vector<ProteomeIndex::TagOcc> occ;
    idx.locateTag("KXD", false, occ);
    check(occ.empty(), "patterns cannot contain ambiguity residues");
    occ.clear();
    idx.locateTag("DDDK", false, occ);
    check(occ.size() == 1, "segment after X still matches");
    std::vector<ProteomeIndex::Window> w;
    idx.windowsAt(occ[0].pos, occ[0].len, 5, w);
    for (const auto& win : w)
      check(idx.foldedText(win.start, win.end).find(RESIDUE_AMBIG) == std::string::npos,
            "no window contains the barrier");
    check(!w.empty(), "windows exist within the segment");
    std::cout << "6. ambiguity barrier honored\n";
  }

  // --- 6b. protein ordinals, accessions and lengths (1.12 P2 accessors) ---
  {
    ProteomeIndex idx;
    // Second entry: a dropped non-letter ('*') and a kept ambiguity code (X).
    idx.build(entries({"MAAAK", "PEP*TXDEK", "GG"}), {}, 0);
    check(idx.proteinCount() == 3, "three proteins");
    check(idx.accession(0) == "P0" && idx.accession(1) == "P1" && idx.accession(2) == "P2",
          "accessions in database order");
    check(idx.proteinLength(0) == 5 && idx.proteinLength(1) == 8 && idx.proteinLength(2) == 2,
          "lengths count kept letters (X kept, '*' dropped)");
    std::vector<ProteomeIndex::TagOcc> occ;
    idx.locateTag("DEK", false, occ);
    check(occ.size() == 1 && idx.proteinIndexAt(occ[0].pos) == 1 && idx.proteinAt(occ[0].pos) == "P1",
          "proteinIndexAt agrees with proteinAt");
    occ.clear();
    idx.locateTag("GG", false, occ);
    check(occ.size() == 1 && idx.proteinIndexAt(occ[0].pos) == 2, "last protein's ordinal");
    check(idx.proteinIndexAt(0) == 0, "text start is protein 0");
    std::cout << "6b. protein ordinals, accessions and lengths\n";
  }

  // --- 7. derived floor sanity ---
  {
    ProteomeIndex idx;
    std::vector<std::string> seqs;
    std::string s;
    for (int i = 0; i < 100000; ++i) s += AA[rng() % 19];
    seqs.push_back(s);
    idx.build(entries(seqs), {}, 0);
    check(idx.autoMinLen() >= 5 && idx.autoMinLen() <= 7,
          "autoMinLen in a plausible range for 100k residues");
    std::cout << "7. autoMinLen = " << idx.autoMinLen() << " for 100k residues\n";
  }

  // --- 8. parallel suffix array == one serial sort; compact spelling, masses ---
  {
    // Repeats longer than SORT_DEPTH (duplicate proteins, homopolymer runs)
    // exercise the tie-by-position tail; '#' both separates and sits inside.
    std::string text;
    std::vector<std::string> prot;
    for (int p = 0; p < 400; ++p)
    {
      std::string s;
      const int len = 50 + static_cast<int>(rng() % 700);
      for (int i = 0; i < len; ++i)
      {
        const bool gap = rng() % 50 == 0;  // one draw per statement
        s += gap ? '#' : "ACDEFGHKLMNPQRSTVWY"[rng() % 19];
      }
      prot.push_back(s);
    }
    for (int p = 0; p < 400; ++p) prot.push_back(prot[rng() % prot.size()]);
    prot.push_back(std::string(300, 'A'));
    prot.push_back(std::string(150, 'L') + "K" + std::string(150, 'L'));
    for (const auto& s : prot) text += s + "#";
    std::vector<uint32_t> serial(text.size());
    for (size_t i = 0; i < serial.size(); ++i) serial[i] = static_cast<uint32_t>(i);
    std::sort(serial.begin(), serial.end(), [&text](uint32_t a, uint32_t b) {
      return ProteomeIndex::suffixLess(text.data(), text.size(), a, b);
    });
    check(ProteomeIndex::suffixArray(text) == serial, "parallel suffix array == serial sort");

    ProteomeIndex idx;
    idx.build(entries({"MkiIlLAiK"}), {}, 0);
    check(idx.originalText(0, 9) == "MKIILLAIK", "original spelling restores I");
    check(idx.foldedText(0, 9) == "MKLLLLALK", "folded spelling");

    // The mass of every prefix [0, i) is the running sum of its residues,
    // bit for bit, across the protein boundary too (sentinels and X weigh
    // nothing).
    std::string seq;
    for (int i = 0; i < 1000; ++i) seq += "ACDEFGHIKLMNPQRSTVWYX"[rng() % 21];
    idx.build(entries({seq, seq.substr(7, 300)}), {{'C', 57.021464}}, 0);
    double mass[128] = {0};
    for (const Residue* r : ResidueDB::getInstance()->getResidues("Natural19WithoutI"))
      mass[static_cast<unsigned char>(r->getOneLetterCode()[0])] = r->getMonoWeight(Residue::Internal);
    mass[static_cast<unsigned char>('C')] += 57.021464;
    const std::string folded = idx.foldedText(0, 1302);
    double run = 0.0;
    bool exact = folded.size() == 1302;
    for (size_t i = 0; i <= folded.size(); ++i)
    {
      exact = exact && idx.massBetween(0, static_cast<uint32_t>(i)) == run;
      if (i < folded.size()) run += mass[static_cast<unsigned char>(folded[i])];
    }
    check(exact, "prefix masses == running sum");
    std::cout << "8. parallel suffix array == serial over " << text.size() << " chars\n";
  }

  // --- 9. -fasta_proteins: every filter hit locates, in its orientation ---
  {
    // FastaFilter decides that a row hits; proteinHits() names where. A hit
    // the index cannot find would write '-' for a matching tag.
    const char AAI[] = "ACDEFGHIKLMNPQRSTVWY";
    std::vector<std::string> seqs;
    for (int p = 0; p < 12; ++p)
    {
      std::string s;
      for (int i = 0; i < 150; ++i) s += AAI[rng() % 20];
      seqs.push_back(s);
    }
    seqs.push_back(seqs[3]);  // a duplicate: two proteins for its tags
    const std::vector<std::pair<char, double>> fixed = {{'C', 57.021464}};
    for (const double tol : {0.0, 0.04})
    {
      ProteomeIndex idx;
      idx.build(entries(seqs), fixed, tol);
      FastaFilter filt(true);
      filt.load(entries(seqs));
      filt.setMinLen(5);
      if (tol > 0) filt.deriveCollapses(tol, fixed);
      filt.build(5, 8);
      size_t hits = 0, rev_hits = 0, lost = 0, wrong = 0;
      for (int trial = 0; trial < 4000; ++trial)
      {
        const std::string& s = seqs[rng() % seqs.size()];
        const size_t k = 5 + rng() % 4;
        std::string tag;
        if (trial % 3 == 2)
          for (size_t i = 0; i < k; ++i) tag += AAI[rng() % 20];  // mostly absent
        else
          tag = s.substr(rng() % (s.size() - k), k);
        if (trial % 2) std::reverse(tag.begin(), tag.end());
        const FastaFilter::Hit h = filt.match(tag);
        if (h == FastaFilter::Hit::NONE) continue;
        ++hits;
        const bool rev = h == FastaFilter::Hit::REVERSE;
        rev_hits += rev;
        std::vector<ProteomeIndex::ProteinHit> ph;
        idx.proteinHits(tag, rev, {}, ph);
        if (ph.empty()) { ++lost; continue; }
        std::string want;
        for (char c : tag) want += c == 'I' ? 'L' : c;
        if (rev) std::reverse(want.begin(), want.end());
        for (size_t j = 0; j < ph.size(); ++j)
        {
          const auto& x = ph[j];
          if (j && ph[j - 1].protein >= x.protein) ++wrong;  // distinct, database order
          std::string seg = idx.proteinText(x.protein).substr(x.start - 1, x.end - x.start + 1);
          for (char& c : seg) if (c == 'I') c = 'L';
          if (x.start < 1 || seg.size() < want.size() || seg.size() > 2 * want.size()) ++wrong;
          else if ((tol == 0 || seg.size() == want.size()) && seg != want) ++wrong;
        }
      }
      check(hits > 1000 && rev_hits > 300, "9. enough filter hits sampled at tol " + std::to_string(tol));
      check(lost == 0, "9. " + std::to_string(lost) + " filter hits located nothing at tol " + std::to_string(tol));
      check(wrong == 0, "9. " + std::to_string(wrong) + " protein hits at a wrong place or order");
    }
    // Orientation, first occurrence, targets before decoys, the cells.
    ProteomeIndex idx;
    auto es = entries({"MKAAACDEFGHAAACDEFGH", "WWHGFEDCWW", "PPCDEFGHPP"});
    es[0].identifier = "rev_P0";
    idx.build(es, {}, 0);
    std::vector<ProteomeIndex::ProteinHit> ph;
    idx.proteinHits("CDEFGH", false, {1, 0, 0}, ph);
    check(ph.size() == 2 && ph[0].protein == 2 && ph[1].protein == 0, "9. target before decoy, forward only");
    check(ph.size() == 2 && ph[1].start == 6 && ph[1].end == 11, "9. first occurrence, 1-based");
    idx.proteinHits("CDEFGH", true, {1, 0, 0}, ph);
    check(ph.size() == 1 && ph[0].protein == 1 && ph[0].start == 3 && ph[0].end == 8, "9. reversed only");
    idx.proteinHits("CDEFGH", false, {}, ph);
    check(ph.size() == 2 && ph[0].protein == 0, "9. database order without decoy flags");
    const std::vector<std::string> genes = {"geneA", "geneB", ""};
    check(dbProteinCells(idx, genes, ph, 3) == "rev_P0@6-11;P2@3-8\tgeneA;-\t2", "9. cells: " + dbProteinCells(idx, genes, ph, 3));
    check(dbProteinCells(idx, genes, ph, 1) == "rev_P0@6-11\tgeneA\t2", "9. cells, first n");
    check(dbProteinCells(idx, genes, {}, 3) == "-\t-\t0", "9. cells, none");
    check(fastaGeneName("Chaperonin OS=Escherichia coli OX=83333 GN=groL PE=1 SV=2") == "groL", "9. GN=");
    check(fastaGeneName("GN=abc") == "abc" && fastaGeneName("no gene here") == "" &&
          fastaGeneName("XGN=abc def") == "", "9. GN= edge cases");
    std::cout << "9. filter hits locate in their orientation; protein cells\n";
  }

  // --- 10. above 4 GiB: parts of whole proteins, 64-bit positions ---
  {
    // planParts: greedy, 1 + sum(length + 1) per part, at least one protein each.
    const std::vector<uint64_t> lens = {10, 20, 5, 40, 3};
    const auto len = [&lens](size_t i) { return lens[i]; };
    check(ProteomeIndex::planParts(5, len) == std::vector<size_t>({5}), "10. one part below the limit");
    check(ProteomeIndex::planParts(5, len, 1 + 11 + 21) == std::vector<size_t>({2, 3, 4, 5}), "10. split at the limit");
    check(ProteomeIndex::planParts(5, len, 1 + 41 + 4) == std::vector<size_t>({3, 5}), "10. split, filled to the limit");
    check(ProteomeIndex::planParts(5, len, 1) == std::vector<size_t>({1, 2, 3, 4, 5}), "10. a protein above the limit stands alone");
    check(ProteomeIndex::planParts(0, len) == std::vector<size_t>({0}), "10. no proteins: one empty part");
    // What 1.23.2 refused (a database above 4 GiB) is split; what nothing can
    // hold (one protein above 4 GiB) is refused, naming the limit.
    const uint64_t big = 3000000000ull;  // two of them: 6 G characters
    check(ProteomeIndex::planParts(2, [big](size_t) { return big; }) == std::vector<size_t>({1, 2}),
          "10. a 6 G-character database in two parts");
    std::string msg;
    try { ProteomeIndex::planParts(2, [](size_t i) { return i ? 5000000000ull : 7ull; }); }
    catch (const Exception::InvalidParameter& e) { msg = e.what(); }
    check(msg.find("FASTA entry 2") != std::string::npos && msg.find("5000000000") != std::string::npos &&
          msg.find("4294967293") != std::string::npos && msg.find("4 GiB") != std::string::npos,
          "10. one protein above 4 GiB is refused, naming the limit: " + msg);

    // Every query on a split index answers as the one-part index does, with
    // the same positions and the same masses, bit for bit (a range that runs
    // into the next part continues its sum there).
    const char AAX[] = "ACDEFGHIKLMNPQRSTVWYX";
    std::vector<std::string> seqs;
    for (int p = 0; p < 40; ++p)
    {
      std::string s;
      const int n = 20 + static_cast<int>(rng() % 180);
      for (int i = 0; i < n; ++i) s += AAX[rng() % (i % 37 == 5 ? 21 : 20)];
      seqs.push_back(s);
    }
    seqs.push_back(seqs[7]);  // a duplicate in a later part
    auto es = entries(seqs);
    es[3].identifier = "rev_P3";
    std::vector<char> decoy(es.size(), 0);
    decoy[3] = 1;
    const std::vector<std::pair<char, double>> fixed = {{'C', 57.021464}};
    size_t total = 1;
    for (const auto& s : seqs) total += s.size() + 1;
    for (const double tol : {0.0, 0.04})
    {
      ProteomeIndex one;
      one.build(es, fixed, tol);
      check(one.partCount() == 1, "10. one part by default");
      for (const uint64_t limit : {uint64_t{1}, uint64_t{total / 7}, uint64_t{total / 2}})
      {
        ProteomeIndex split;
        split.build(es, fixed, tol, limit);
        const std::string at = " (part limit " + std::to_string(limit) + ", tol " + std::to_string(tol) + ")";
        check(split.partCount() > 1, "10. split into parts" + at);
        check(split.proteinCount() == one.proteinCount() && split.residueCount() == one.residueCount() &&
              split.collapseRuleCount() == one.collapseRuleCount() && split.autoMinLen() == one.autoMinLen(),
              "10. counts" + at);
        size_t diff = 0, occs = 0, wins = 0;
        double worst = 0;
        size_t residues = 0;
        for (uint32_t i = 0; i < one.proteinCount(); ++i)
        {
          if (split.proteinText(i) != one.proteinText(i) || split.proteinLength(i) != one.proteinLength(i) ||
              split.accession(i) != one.accession(i) || split.residueCountOf(i) != one.residueCountOf(i))
            ++diff;
          residues += split.residueCountOf(i);
        }
        // residueCountOf (1.24.0, the decoy residues of the derived floor) per part.
        check(residues == split.residueCount() &&
              split.residueCountOf(static_cast<uint32_t>(split.proteinCount())) == 0,
              "10. per-protein residue counts" + at);
        for (int trial = 0; trial < 1500; ++trial)
        {
          const std::string& s = seqs[rng() % seqs.size()];
          const size_t k = 4 + rng() % 4;
          std::string tag;
          if (trial % 4 == 3) for (size_t i = 0; i < k; ++i) tag += AAX[rng() % 20];
          else if (s.size() > k) tag = s.substr(rng() % (s.size() - k), k);
          else continue;
          const bool both = trial % 2;
          std::vector<ProteomeIndex::TagOcc> a, b;
          one.locateTag(tag, both, a);
          split.locateTag(tag, both, b);
          occs += a.size();
          if (a.size() != b.size()) { ++diff; continue; }
          for (size_t j = 0; j < a.size(); ++j)
          {
            if (a[j].pos != b[j].pos || a[j].len != b[j].len || a[j].reversed != b[j].reversed) { ++diff; continue; }
            const auto pos = a[j].pos;
            const uint32_t l = a[j].len;
            if (split.proteinIndexAt(pos) != one.proteinIndexAt(pos) || split.proteinAt(pos) != one.proteinAt(pos) ||
                split.proteinOffset(pos) != one.proteinOffset(pos) ||
                split.foldedText(pos, pos + l) != one.foldedText(pos, pos + l) ||
                split.originalText(pos, pos + l) != one.originalText(pos, pos + l))
              ++diff;
            std::vector<ProteomeIndex::Window> wa, wb;
            one.windowsAt(pos, l, 2, wa);
            split.windowsAt(pos, l, 2, wb);
            const double m = one.massBetween(pos, pos + l);
            one.windowsByMass(pos, l, {0.0, m, 300.0}, {0.0, 450.0}, 120.0, wa);
            split.windowsByMass(pos, l, {0.0, m, 300.0}, {0.0, 450.0}, 120.0, wb);
            wins += wa.size();
            if (wa.size() != wb.size()) { ++diff; continue; }
            for (size_t w = 0; w < wa.size(); ++w)
            {
              if (wa[w].start != wb[w].start || wa[w].end != wb[w].end) ++diff;
              worst = std::max(worst, std::fabs(split.massBetween(wa[w].start, wa[w].end) -
                                                one.massBetween(wa[w].start, wa[w].end)));
            }
          }
          for (const bool rev : {false, true})
          {
            std::vector<ProteomeIndex::ProteinHit> ha, hb;
            one.proteinHits(tag, rev, decoy, ha);
            split.proteinHits(tag, rev, decoy, hb);
            if (ha.size() != hb.size()) { ++diff; continue; }
            for (size_t j = 0; j < ha.size(); ++j)
              if (ha[j].protein != hb[j].protein || ha[j].start != hb[j].start || ha[j].end != hb[j].end) ++diff;
          }
        }
        // Every range of up to 70 characters, across parts too, and the whole text.
        const ProteomeIndex::Pos end = static_cast<ProteomeIndex::Pos>(total - 1);
        for (ProteomeIndex::Pos a = 0; a < end; a += 1 + rng() % 5)
          for (ProteomeIndex::Pos b = a; b <= std::min(end, a + 70); b += 1 + rng() % 9)
            if (split.massBetween(a, b) != one.massBetween(a, b)) ++diff;
        worst = std::max(worst, std::fabs(split.massBetween(0, end) - one.massBetween(0, end)));
        check(split.foldedText(0, end) == one.foldedText(0, end) && split.originalText(0, end) == one.originalText(0, end),
              "10. text across parts" + at);
        check(occs > 1000 && wins > 1000, "10. enough occurrences and windows compared" + at);
        check(diff == 0, "10. " + std::to_string(diff) + " answers differ from the one-part index" + at);
        check(worst == 0.0, "10. masses bit-identical, worst difference " + std::to_string(worst) + at);
      }
    }
    std::cout << "10. a split index answers as the one-part index\n";
  }

  // --- 11. masses do not drift with the position in the text ---
  {
    // The same proteins at the start of the text and behind 2 million
    // residues of others (about 2.2e8 Da), in one part and in a later part:
    // every range inside them weighs the same, bit for bit, within 1e-9 Da of
    // a compensated sum. One running sum over the whole text (to 1.24.1) put
    // that sum's rounding into every flank (here ~1e-7 Da; at the 6.8 billion
    // characters of a target-decoy bacteria database ~1 mDa).
    const char AA[] = "ACDEFGHIKLMNPQRSTVWY";
    std::vector<std::string> mine, pad;
    for (int p = 0; p < 30; ++p)
    {
      std::string s;
      const int n = 50 + static_cast<int>(rng() % 350);
      for (int i = 0; i < n; ++i) s += AA[rng() % 20];
      mine.push_back(s);
    }
    for (int p = 0; p < 8; ++p)
    {
      std::string s(250000, 'A');
      for (char& c : s) c = AA[rng() % 20];
      pad.push_back(s);
    }
    std::vector<std::string> all = pad;
    all.insert(all.end(), mine.begin(), mine.end());
    const std::vector<std::pair<char, double>> fixed = {{'C', 57.021464}};
    double mass[128] = {0};
    for (const Residue* r : ResidueDB::getInstance()->getResidues("Natural19WithoutI"))
      mass[static_cast<unsigned char>(r->getOneLetterCode()[0])] = r->getMonoWeight(Residue::Internal);
    mass[static_cast<unsigned char>('I')] = mass[static_cast<unsigned char>('L')];
    mass[static_cast<unsigned char>('C')] += 57.021464;
    ProteomeIndex::Pos pad_text = 0;
    for (const auto& s : pad) pad_text += s.size() + 1;
    ProteomeIndex alone, late, late_split;
    alone.build(entries(mine), fixed, 0);
    late.build(entries(all), fixed, 0);
    late_split.build(entries(all), fixed, 0, 1 + pad_text);  // the padding, then the proteins
    check(late.partCount() == 1 && late_split.partCount() == 2, "11. one part and two parts");
    check(late.massBetween(0, pad_text) > 2e8, "11. the padding weighs more than 2e8 Da");
    size_t ranges = 0, differ = 0, off_bound = 0;
    double worst = 0.0;
    ProteomeIndex::Pos start = 0;  // of protein j in `alone`
    for (const auto& s : mine)
    {
      for (size_t a = 0; a < s.size(); ++a)
      {
        // Neumaier's compensated sum of the residues [a, b).
        double sum = 0.0, comp = 0.0;
        for (size_t b = a; b <= std::min(s.size(), a + 60); ++b)
        {
          if (b > a)
          {
            const double x = mass[static_cast<unsigned char>(s[b - 1])];
            const double t = sum + x;
            comp += std::fabs(sum) >= std::fabs(x) ? (sum - t) + x : (x - t) + sum;
            sum = t;
          }
          const double m = alone.massBetween(start + a, start + b);
          const double m_late = late.massBetween(pad_text + start + a, pad_text + start + b);
          const double m_split = late_split.massBetween(pad_text + start + a, pad_text + start + b);
          ++ranges;
          if (m_late != m || m_split != m) ++differ;
          const double err = std::max({std::fabs(m - (sum + comp)), std::fabs(m_late - (sum + comp)),
                                       std::fabs(m_split - (sum + comp))});
          worst = std::max(worst, err);
          if (err > 1e-9) ++off_bound;
        }
      }
      start += s.size() + 1;
    }
    check(ranges > 100000, "11. enough ranges compared");
    check(differ == 0, "11. " + std::to_string(differ) + " of " + std::to_string(ranges) +
                       " range masses differ behind 2e8 Da of other proteins");
    std::ostringstream w;
    w << worst;
    check(off_bound == 0, "11. " + std::to_string(off_bound) + " of " + std::to_string(ranges) +
                          " range masses more than 1e-9 Da off a compensated sum, worst " + w.str() + " Da");
    std::cout << "11. range masses do not depend on the position in the text (worst " << worst << " Da)\n";
  }

  if (failures == 0) std::cout << "proteome_index_test: all checks passed\n";
  return failures == 0 ? 0 : 1;
}
