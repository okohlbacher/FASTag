// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: MIT
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $

#include "TaxIndex.h"
#include "Sha256.h"

#include <zstd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <atomic>
#include <cmath>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <random>
#include <fstream>
#include <new>
#include <thread>

#ifdef _WIN32
#  include <windows.h>
#  include <aclapi.h>
#  include <sddl.h>
#else
#  include <fcntl.h>
#  include <sys/file.h>
#  include <sys/mman.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

namespace FASTag
{
  namespace
  {
    /// The folded alphabet, exactly 19 letters: the 20 standard residues with I
    /// folded onto L. Anything else (X/B/J/O/U/Z, digits, '*') is ambiguous and
    /// would match spuriously, so it has no code and kills the k-mer.
    constexpr char ALPHABET[] = "ACDEFGHKLMNPQRSTVWY";
    constexpr int RADIX = 19;

    const int8_t* codeTable()
    {
      // Function-local static: C++11 guarantees thread-safe one-time
      // initialization, which matters because a v2 load never touches this
      // table, so the FIRST lookups happen straight from the OpenMP loop.
      static const std::array<int8_t, 256> table = [] {
        std::array<int8_t, 256> t;
        t.fill(-1);
        for (int i = 0; i < RADIX; ++i) t[static_cast<uint8_t>(ALPHABET[i])] = static_cast<int8_t>(i);
        t[static_cast<uint8_t>('I')] = t[static_cast<uint8_t>('L')];  // I folds onto L
        return t;
      }();
      return table.data();
    }

    inline uint64_t rdKey(const uint8_t* p, int width)
    {
      uint64_t v = 0;
      for (int i = width - 1; i >= 0; --i) v = (v << 8) | p[i];
      return v;
    }
    inline void wrKey(uint8_t* p, int width, uint64_t v)
    {
      for (int i = 0; i < width; ++i) { p[i] = static_cast<uint8_t>(v & 0xFF); v >>= 8; }
    }
    inline size_t align8(size_t n) { return (n + 7u) & ~static_cast<size_t>(7); }

    template <class T> void wr(std::ostream& o, T v)
    { o.write(reinterpret_cast<const char*>(&v), sizeof v); }
    template <class T> bool rd(std::istream& i, T& v)
    { return static_cast<bool>(i.read(reinterpret_cast<char*>(&v), sizeof v)); }
  }

  int TaxIndex::keyBytes(int k)
  {
    // k is capped at MAX_K, where 19^k still fits in uint64 with room to spare.
    // Beyond that the code overflows (silent collisions) and the width formula
    // truncates -- both corrupt the index. buildtaxdb enforces the same cap.
    if (k < 1) return 1;
    if (k > MAX_K) k = MAX_K;
    uint64_t max = 1;
    for (int i = 0; i < k; ++i) max *= RADIX;   // 19^MAX_K << 2^64
    int b = 1;
    while (b < 8 && ((max - 1) >> (8 * b)) != 0) ++b;
    return b;
  }

  uint64_t TaxIndex::encode(const char* s, int k)
  {
    const int8_t* t = codeTable();
    uint64_t v = 0;
    for (int i = 0; i < k; ++i)
    {
      const int8_t c = t[static_cast<uint8_t>(s[i])];
      if (c < 0) return UINT64_MAX;
      v = v * RADIX + static_cast<uint64_t>(c);
    }
    return v;
  }

  std::string TaxIndex::fold(const std::string& s)
  {
    std::string out = s;
    for (char& c : out) if (c == 'I') c = 'L';
    return out;
  }

  TaxIndex::~TaxIndex() { reset_(); }

  uint32_t TaxIndex::postingAt_(uint32_t p) const
  {
    return static_cast<uint32_t>(
        rdKey(post_ + static_cast<size_t>(p) * static_cast<size_t>(tax_bytes_), tax_bytes_));
  }

  void TaxIndex::reset_()
  {
    if (map_base_ != nullptr)
    {
#ifdef _WIN32
      UnmapViewOfFile(map_base_);
      if (map_handle_ != nullptr) CloseHandle(static_cast<HANDLE>(map_handle_));
      if (file_handle_ != nullptr) CloseHandle(static_cast<HANDLE>(file_handle_));
      map_handle_ = nullptr; file_handle_ = nullptr;
#else
      munmap(map_base_, map_len_);
      if (map_fd_ >= 0) ::close(map_fd_);
      map_fd_ = -1;
#endif
      map_base_ = nullptr;
      map_len_ = 0;
    }
    image_ = nullptr; image_len_ = 0; heap_.reset(); packed_sha256_.clear(); cache_path_.clear(); load_note_.clear();
    keys_ = nullptr; post_ = nullptr; offsets_ = nullptr; taxa_ = nullptr; taxpost_ = nullptr;
    n_kmers_ = 0; n_taxa_ = 0; key_bytes_ = 0; tax_bytes_ = 0; k_ = 0;
    index_.clear(); postings_.clear(); legacy_ = false;
  }

  void TaxIndex::build(const std::vector<OpenMS::FASTAFile::FASTAEntry>& entries,
                       const std::vector<uint32_t>& taxids, int k)
  {
    reset_();
    k_ = k;
    legacy_ = true;   // build fills the maps; save() packs them into the v2 image
    if (k < 1 || k > MAX_K) { k_ = 0; return; }

    for (size_t e = 0; e < entries.size(); ++e)
    {
      const uint32_t tax = e < taxids.size() ? taxids[e] : 0;
      if (tax == 0) continue;
      const std::string seq = fold(entries[e].sequence);
      for (size_t i = 0; i + static_cast<size_t>(k) <= seq.size(); ++i)
      {
        if (encode(seq.data() + i, k) == UINT64_MAX) continue;

        std::vector<uint32_t>& set = index_[seq.substr(i, static_cast<size_t>(k))];
        // Keep the set sorted and unique; postings count the FIRST time a taxon
        // is added to a k-mer, so they measure breadth, not abundance.
        auto it = std::lower_bound(set.begin(), set.end(), tax);
        if (it == set.end() || *it != tax)
        {
          set.insert(it, tax);
          ++postings_[tax];
        }
      }
    }
  }

  uint64_t TaxIndex::nKmers() const
  {
    return legacy_ ? static_cast<uint64_t>(index_.size()) : n_kmers_;
  }

  std::vector<uint32_t> TaxIndex::taxa() const
  {
    if (!legacy_ && taxa_ != nullptr) return std::vector<uint32_t>(taxa_, taxa_ + n_taxa_);
    std::vector<uint32_t> out;
    out.reserve(postings_.size());
    for (const auto& kv : postings_) out.push_back(kv.first);
    std::sort(out.begin(), out.end());
    return out;
  }

  std::vector<uint64_t> TaxIndex::pairwiseOverlap() const
  {
    const std::vector<uint32_t> tx = taxa();
    const size_t n = tx.size();
    std::vector<uint64_t> m(n * n, 0);
    if (n == 0) return m;

    // One shared accumulator over both storage paths: collect the taxon INDICES
    // of one k-mer, then bump every ordered pair. Indices, not taxids, so the
    // inner loop is an array write and never a map lookup.
    std::vector<uint32_t> ids;
    auto bump = [&]() {
      for (size_t a = 0; a < ids.size(); ++a)
        for (size_t b = 0; b < ids.size(); ++b)
          ++m[static_cast<size_t>(ids[a]) * n + ids[b]];
    };

    if (!legacy_ && keys_ != nullptr)
    {
      for (uint64_t i = 0; i < n_kmers_; ++i)
      {
        ids.clear();
        for (uint32_t p = offsets_[i]; p < offsets_[i + 1]; ++p)
        {
          const uint32_t idx = postingAt_(p);
          if (idx < n_taxa_) ids.push_back(idx);
        }
        bump();
      }
      return m;
    }

    // In-memory path: postings are taxids, so map each to its index once.
    for (const auto& kv : index_)
    {
      ids.clear();
      for (uint32_t t : kv.second)
      {
        auto it = std::lower_bound(tx.begin(), tx.end(), t);
        if (it != tx.end() && *it == t) ids.push_back(static_cast<uint32_t>(it - tx.begin()));
      }
      bump();
    }
    return m;
  }

  std::vector<uint64_t> TaxIndex::groupOverlap(const std::vector<int>& group_of, std::size_t n_groups) const
  {
    std::vector<uint64_t> m(n_groups * n_groups, 0);
    const std::vector<uint32_t> tx = taxa();
    const size_t n = tx.size();
    if (n == 0 || n_groups == 0 || group_of.size() < n) return m;

    // The distinct groups of one k-mer (taxon sets are small, so a linear
    // dedup beats a set), then every ordered pair of them once.
    std::vector<uint32_t> gs;
    auto add = [&](size_t idx) {
      const int g = group_of[idx];
      if (g < 0 || static_cast<std::size_t>(g) >= n_groups) return;
      const uint32_t u = static_cast<uint32_t>(g);
      if (std::find(gs.begin(), gs.end(), u) == gs.end()) gs.push_back(u);
    };
    auto bump = [&]() {
      for (size_t a = 0; a < gs.size(); ++a)
        for (size_t b = 0; b < gs.size(); ++b)
          ++m[static_cast<size_t>(gs[a]) * n_groups + gs[b]];
    };

    if (!legacy_ && keys_ != nullptr)
    {
      for (uint64_t i = 0; i < n_kmers_; ++i)
      {
        gs.clear();
        for (uint32_t p = offsets_[i]; p < offsets_[i + 1]; ++p)
        {
          const uint32_t idx = postingAt_(p);
          if (idx < n_taxa_) add(idx);
        }
        bump();
      }
      return m;
    }

    for (const auto& kv : index_)
    {
      gs.clear();
      for (uint32_t t : kv.second)
      {
        auto it = std::lower_bound(tx.begin(), tx.end(), t);
        if (it != tx.end() && *it == t) add(static_cast<size_t>(it - tx.begin()));
      }
      bump();
    }
    return m;
  }

  uint64_t TaxIndex::postings(uint32_t taxid) const
  {
    if (!legacy_ && taxa_ != nullptr)
    {
      const uint32_t* e = taxa_ + n_taxa_;
      const uint32_t* it = std::lower_bound(taxa_, e, taxid);
      if (it == e || *it != taxid) return 0;
      return taxpost_[it - taxa_];
    }
    auto it = postings_.find(taxid);
    return it == postings_.end() ? 0 : it->second;
  }

  void TaxIndex::lookup(const std::string& kmer, std::vector<uint32_t>& out) const
  {
    out.clear();
    if (k_ <= 0 || static_cast<int>(kmer.size()) != k_) return;

    if (legacy_)
    {
      // fold() here too: the mapped path folds I->L via encode(), so an
      // I-containing query must behave the same before a save/load round-trip.
      auto it = index_.find(fold(kmer));
      if (it != index_.end()) out = it->second;
      return;
    }
    if (keys_ == nullptr || n_kmers_ == 0) return;

    const uint64_t want = encode(kmer.data(), k_);
    if (want == UINT64_MAX) return;

    // Binary search the packed, sorted key array in place -- no deserialization.
    uint64_t lo = 0, hi = n_kmers_;
    while (lo < hi)
    {
      const uint64_t mid = lo + (hi - lo) / 2;
      const uint64_t got = rdKey(keys_ + mid * static_cast<size_t>(key_bytes_), key_bytes_);
      if (got < want) { lo = mid + 1; continue; }
      if (got > want) { hi = mid; continue; }

      const uint32_t b = offsets_[mid], e = offsets_[mid + 1];
      out.reserve(e - b);
      for (uint32_t p = b; p < e; ++p)
      {
        const uint32_t idx = postingAt_(p);
        if (idx < n_taxa_) out.push_back(taxa_[idx]);
      }
      return;
    }
  }

  // --- Serialization -------------------------------------------------------
  //
  // v2 ("FTX2"), little-endian, every section 8-byte aligned so the mapped
  // image is usable in place:
  //
  //   0  magic "FTX2" | 4 u32 version=2 | 8 u32 k | 12 u32 n_taxa
  //   16 u64 n_kmers  | 24 u64 n_postings | 32 u8 key_bytes | 33 u8 tax_bytes
  //   34 u8 reserved[6]
  //   40 u32 taxa[n_taxa]             ascending
  //      u64 taxon_postings[n_taxa]   STORED, not recomputed: scanning the whole
  //                                   postings array on every load is exactly the
  //                                   cost mapping the file exists to avoid
  //      keys[n_kmers * key_bytes]    base-19 codes, ascending
  //      u32 offsets[n_kmers + 1]     into postings
  //      postings[n_post * tax_bytes] INDICES into taxa[], ascending per k-mer
  bool TaxIndex::save(const std::string& path, std::string* err) const
  {
    if (k_ < 1 || k_ > MAX_K)
    { if (err) *err = "refusing to save an index with no valid k"; return false; }
    const std::vector<uint32_t> tx = taxa();
    if (tx.empty())
    { if (err) *err = "refusing to save an empty index"; return false; }
    const uint32_t n_taxa = static_cast<uint32_t>(tx.size());
    const int kb = keyBytes(k_);
    // Width follows the largest INDEX stored (n_taxa-1), not the count:
    // 256 taxa still index 0..255, one byte.
    const uint32_t max_idx = n_taxa - 1;
    const int tb = max_idx <= 0xFFu ? 1 : (max_idx <= 0xFFFFu ? 2 : 4);

    std::vector<std::pair<uint64_t, std::vector<uint32_t>>> rows;
    if (legacy_)
    {
      rows.reserve(index_.size());
      for (const auto& kv : index_)
      {
        const uint64_t code = encode(kv.first.data(), k_);
        if (code == UINT64_MAX) continue;
        std::vector<uint32_t> idx;
        idx.reserve(kv.second.size());
        for (uint32_t t : kv.second)
        {
          auto it = std::lower_bound(tx.begin(), tx.end(), t);
          if (it != tx.end() && *it == t) idx.push_back(static_cast<uint32_t>(it - tx.begin()));
        }
        rows.emplace_back(code, std::move(idx));
      }
      std::sort(rows.begin(), rows.end(),
                [](const std::pair<uint64_t, std::vector<uint32_t>>& a,
                   const std::pair<uint64_t, std::vector<uint32_t>>& b) { return a.first < b.first; });
    }
    else
    {
      // Re-saving an already-mapped index: its keys are already sorted.
      rows.reserve(static_cast<size_t>(n_kmers_));
      for (uint64_t i = 0; i < n_kmers_; ++i)
      {
        std::vector<uint32_t> idx;
        for (uint32_t p = offsets_[i]; p < offsets_[i + 1]; ++p) idx.push_back(postingAt_(p));
        rows.emplace_back(rdKey(keys_ + i * static_cast<size_t>(key_bytes_), key_bytes_), std::move(idx));
      }
    }

    uint64_t n_post = 0;
    for (const auto& r : rows) n_post += r.second.size();
    if (n_post > 0xFFFFFFFFull)
    { if (err) *err = "index has too many postings for the 32-bit offset format"; return false; }
    std::vector<uint64_t> tpost(n_taxa, 0);
    for (const auto& r : rows) for (uint32_t i : r.second) if (i < n_taxa) ++tpost[i];

    std::ofstream o(path, std::ios::binary);
    if (!o) { if (err) *err = "cannot open " + path + " for writing"; return false; }

    o.write("FTX2", 4);
    wr<uint32_t>(o, 2);
    wr<uint32_t>(o, static_cast<uint32_t>(k_));
    wr<uint32_t>(o, n_taxa);
    wr<uint64_t>(o, static_cast<uint64_t>(rows.size()));
    wr<uint64_t>(o, n_post);
    wr<uint8_t>(o, static_cast<uint8_t>(kb));
    wr<uint8_t>(o, static_cast<uint8_t>(tb));
    for (int i = 0; i < 6; ++i) wr<uint8_t>(o, 0);

    // Track the position ourselves: a failed stream returns tellp()==-1, which
    // as size_t is SIZE_MAX and would spin the pad loop forever.
    size_t pos = 40;
    auto put = [&](const void* d, size_t n) { o.write(static_cast<const char*>(d), static_cast<std::streamsize>(n)); pos += n; };
    auto pad = [&]() { while ((pos % 8u) != 0 && o) { char z = 0; o.write(&z, 1); ++pos; } };

    for (uint32_t t : tx) put(&t, 4);
    pad();
    for (uint64_t v : tpost) put(&v, 8);
    pad();

    std::vector<uint8_t> kbuf(static_cast<size_t>(kb));
    for (const auto& r : rows) { wrKey(kbuf.data(), kb, r.first); put(kbuf.data(), static_cast<size_t>(kb)); }
    pad();

    uint32_t run = 0;
    for (const auto& r : rows) { put(&run, 4); run += static_cast<uint32_t>(r.second.size()); }
    put(&run, 4);
    pad();

    std::vector<uint8_t> pbuf(static_cast<size_t>(tb));
    for (const auto& r : rows)
      for (uint32_t i : r.second) { wrKey(pbuf.data(), tb, i); put(pbuf.data(), static_cast<size_t>(tb)); }

    o.flush();
    return static_cast<bool>(o);
  }

  bool TaxIndex::load(const std::string& path, std::string* err)
  {
    reset_();

    char magic[4] = {0, 0, 0, 0};
    {
      std::ifstream probe(path, std::ios::binary);
      if (!probe) { if (err) *err = "cannot open " + path; return false; }
      probe.read(magic, 4);
    }

    // ---- v1: parse into the in-memory maps ----------------------------------
    if (std::memcmp(magic, "FTXI", 4) == 0)
    {
      std::ifstream i(path, std::ios::binary);
      i.seekg(4);
      uint32_t ver = 0, k = 0; uint64_t n = 0;
      if (!rd(i, ver) || ver != 1) { if (err) *err = "unsupported index version"; return false; }
      if (!rd(i, k) || !rd(i, n)) { if (err) *err = "truncated index header"; return false; }
      // Every entry takes at least 5 bytes (key length, set length), so a
      // count the file cannot hold is a corrupt header, not an allocation.
      std::error_code fec;
      const uint64_t fbytes = std::filesystem::file_size(std::filesystem::path(path), fec);
      if (fec || n > (fbytes > 20 ? (fbytes - 20) / 5 : 0)) { if (err) *err = "index header is malformed (entry count)"; return false; }
      k_ = static_cast<int>(k);
      legacy_ = true;
      index_.reserve(static_cast<size_t>(n));
      for (uint64_t e = 0; e < n; ++e)
      {
        uint8_t klen = 0;
        if (!rd(i, klen)) { if (err) *err = "truncated index"; return false; }
        std::string key(klen, '\0');
        if (!i.read(&key[0], klen)) { if (err) *err = "truncated index key"; return false; }
        uint32_t setlen = 0;
        if (!rd(i, setlen)) { if (err) *err = "truncated index set length"; return false; }
        const std::streamoff at = i.tellg();
        if (at < 0 || static_cast<uint64_t>(setlen) * 4 > fbytes - static_cast<uint64_t>(at))
        { if (err) *err = "truncated index set"; return false; }   // before allocating it
        std::vector<uint32_t> set(setlen);
        for (uint32_t s = 0; s < setlen; ++s)
          if (!rd(i, set[s])) { if (err) *err = "truncated index set"; return false; }
        for (uint32_t t : set) ++postings_[t];
        index_.emplace(std::move(key), std::move(set));
      }
      return true;
    }

    if (std::memcmp(magic, "FTZ1", 4) == 0) return loadPacked_(path, err);
    if (std::memcmp(magic, "FTX2", 4) != 0)
    { if (err) *err = "not a FASTag taxonomy index"; return false; }
    return mapV2_(std::filesystem::path(path), err);
  }

  // ---- v2: map it and point into the image ---------------------------------
  bool TaxIndex::mapV2_(const std::filesystem::path& path, std::string* err)
  {
#ifdef _WIN32
    HANDLE fh = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (fh == INVALID_HANDLE_VALUE) { if (err) *err = "cannot open " + path.string(); return false; }
    return mapOpened_(reinterpret_cast<std::intptr_t>(fh), path.string(), err);
#else
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) { if (err) *err = "cannot open " + path.string(); return false; }
    return mapOpened_(static_cast<std::intptr_t>(fd), path.string(), err);
#endif
  }

  // Maps a file already opened for reading (a POSIX descriptor or a Windows
  // HANDLE), taking ownership of it: the cache maps exactly the descriptor it
  // checked, not whatever the path names a moment later.
  bool TaxIndex::mapOpened_(std::intptr_t handle, const std::string& shown, std::string* err)
  {
#ifdef _WIN32
    HANDLE fh = reinterpret_cast<HANDLE>(handle);
    LARGE_INTEGER sz;
    if (GetFileSizeEx(fh, &sz) == 0)
    { CloseHandle(fh); if (err) *err = "cannot size " + shown; return false; }
    HANDLE mh = CreateFileMappingW(fh, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (mh == nullptr)
    { CloseHandle(fh); if (err) *err = "cannot map " + shown; return false; }
    void* base = MapViewOfFile(mh, FILE_MAP_READ, 0, 0, 0);
    if (base == nullptr)
    { CloseHandle(mh); CloseHandle(fh); if (err) *err = "cannot map " + shown; return false; }
    file_handle_ = fh;
    map_handle_ = mh;
    map_len_ = static_cast<size_t>(sz.QuadPart);
#else
    const int fd = static_cast<int>(handle);
    struct stat st;
    if (fstat(fd, &st) != 0) { ::close(fd); if (err) *err = "cannot size " + shown; return false; }
    void* base = mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    if (base == MAP_FAILED) { ::close(fd); if (err) *err = "cannot map " + shown; return false; }
    map_fd_ = fd;
    map_len_ = static_cast<size_t>(st.st_size);
#endif
    map_base_ = base;
    image_ = static_cast<const uint8_t*>(base);
    image_len_ = map_len_;
    return bindImage_(err);
  }

  bool TaxIndex::bindImage_(std::string* err)
  {
    if (image_len_ < 40) { reset_(); if (err) *err = "index is truncated"; return false; }
    const uint8_t* p = image_;
    auto u32at = [p](size_t o) { uint32_t v; std::memcpy(&v, p + o, 4); return v; };
    auto u64at = [p](size_t o) { uint64_t v; std::memcpy(&v, p + o, 8); return v; };

    // Re-check the magic in the MAPPED bytes, not just the earlier probe read:
    // the file could have been replaced between the two opens.
    if (std::memcmp(p, "FTX2", 4) != 0) { reset_(); if (err) *err = "not a FASTag taxonomy index"; return false; }
    if (u32at(4) != 2) { reset_(); if (err) *err = "unsupported index version"; return false; }
    k_ = static_cast<int>(u32at(8));
    n_taxa_ = u32at(12);
    n_kmers_ = u64at(16);
    const uint64_t n_post = u64at(24);
    key_bytes_ = p[32];
    tax_bytes_ = p[33];

    if (key_bytes_ <= 0 || key_bytes_ > 8 || tax_bytes_ <= 0 || tax_bytes_ > 4
        || k_ <= 0 || k_ > MAX_K
        || key_bytes_ != keyBytes(k_)
        || n_kmers_ == 0 || n_taxa_ == 0)
    { reset_(); if (err) *err = "index header is malformed"; return false; }

    // Every section is bounds-checked BEFORE its pointer is formed, with
    // subtraction rather than addition so attacker-controlled counts cannot wrap
    // a 64-bit offset past the end and back inside the mapping. This matters in
    // practice, not just against a hostile file: the ~1 GB index is a downloaded
    // asset, so a truncated or partial download is a realistic corruption.
    // `avail` is what remains after `off`; a section of `count` elements of
    // `size` bytes fits iff count <= avail/size.
    size_t off = 40;
    auto fits = [&](uint64_t count, size_t size) -> bool {
      if (off > image_len_) return false;
      const size_t avail = image_len_ - off;
      return size == 0 || count <= avail / size;
    };
    auto bump = [&](uint64_t count, size_t size) { off = align8(off + static_cast<size_t>(count) * size); };

    if (!fits(n_taxa_, 4)) { reset_(); if (err) *err = "index is truncated (taxa)"; return false; }
    taxa_ = reinterpret_cast<const uint32_t*>(p + off);
    bump(n_taxa_, 4);
    if (!fits(n_taxa_, 8)) { reset_(); if (err) *err = "index is truncated (taxpost)"; return false; }
    taxpost_ = reinterpret_cast<const uint64_t*>(p + off);
    bump(n_taxa_, 8);
    if (!fits(n_kmers_, static_cast<size_t>(key_bytes_))) { reset_(); if (err) *err = "index is truncated (keys)"; return false; }
    keys_ = p + off;
    bump(n_kmers_, static_cast<size_t>(key_bytes_));
    if (!fits(n_kmers_ + 1, 4)) { reset_(); if (err) *err = "index is truncated (offsets)"; return false; }
    offsets_ = reinterpret_cast<const uint32_t*>(p + off);
    bump(n_kmers_ + 1, 4);
    if (!fits(n_post, static_cast<size_t>(tax_bytes_))) { reset_(); if (err) *err = "index is truncated (postings)"; return false; }
    post_ = p + off;

    // The offsets array must be a valid CSR structure, or lookup() would read
    // arbitrary bytes of the postings section (or far past it). Checked once here
    // so the hot path can trust it.
    if (offsets_[0] != 0 || offsets_[n_kmers_] != n_post)
    { reset_(); if (err) *err = "index offsets are malformed"; return false; }
    for (uint64_t i = 1; i <= n_kmers_; ++i)
      if (offsets_[i] < offsets_[i - 1])
      { reset_(); if (err) *err = "index offsets are not monotonic"; return false; }

    legacy_ = false;
    return true;
  }

  // --- Packed form ("FTZ1") ---------------------------------------------------
  //
  // Little-endian. Bytes 0..39 mirror the v2 header field for field (only the
  // magic and the version differ), so a header peek reads k at offset 8 from
  // either:
  //
  //   0  magic "FTZ1" | 4 u32 version=1 | 8 u32 k | 12 u32 n_taxa
  //   16 u64 n_kmers  | 24 u64 n_postings | 32 u8 key_bytes | 33 u8 tax_bytes
  //   34 u8 reserved[6]
  //   40 u64 image_bytes                 the length of the v2 image it decodes to
  //   48 u64 head_bytes                  the image's header + taxa + taxon_postings, padded
  //   56 u8  image_sha256[32]            of the decoded image (buildtaxdb --verify)
  //   88 u32 n_sections=4 | 92 u32 zstd level (informational)
  //   96 {u64 compressed, u64 raw}[4]
  //   160 the sections, each one zstd frame with a content checksum:
  //       0 head      the image's first head_bytes bytes, verbatim
  //       1 keys      key deltas (the first from 0), escape-coded at key_bytes
  //       2 sizes     postings per k-mer (offset deltas), escape-coded at 4 bytes
  //       3 postings  verbatim
  //
  // Escape code: a value below 255 is one byte; any other is 0xFF followed by
  // the value in the stated width. 99.9% of the k=7 deltas and every set size
  // take one byte, and zstd's entropy stage does the rest.
  namespace
  {
    constexpr size_t FTZ_HEADER = 160;
    constexpr int FTZ_SECTIONS = 4;
    constexpr size_t ESC_CHUNK = size_t(1) << 20;

    /// The v2 image's section offsets for the given header counts, or false
    /// when they cannot describe an image (sizes that overflow, or a postings
    /// count the 32-bit offsets cannot address).
    struct Layout { size_t head = 0, keys = 0, offs = 0, post = 0, end = 0; };
    bool layoutOf(uint32_t n_taxa, uint64_t n_kmers, uint64_t n_post, int kb, int tb, Layout& L)
    {
      if (n_kmers == 0 || n_kmers > 0xFFFFFFFFull || n_post > 0xFFFFFFFFull) return false;
      if (kb < 1 || kb > 8 || tb < 1 || tb > 4) return false;
      L.head = align8(align8(40 + size_t(4) * n_taxa) + size_t(8) * n_taxa);
      L.keys = L.head;
      L.offs = align8(L.keys + size_t(n_kmers) * size_t(kb));
      L.post = align8(L.offs + size_t(4) * (size_t(n_kmers) + 1));
      L.end = L.post + size_t(n_post) * size_t(tb);
      return true;
    }

    inline void putEsc(std::string& out, uint64_t v, int width)
    {
      if (v < 255) { out.push_back(static_cast<char>(v)); return; }
      out.push_back(static_cast<char>(0xFF));
      for (int i = 0; i < width; ++i) { out.push_back(static_cast<char>(v & 0xFF)); v >>= 8; }
    }

    /// A read-only mapping of a whole file, released on destruction. The
    /// compressed sections are read through it rather than copied to the heap:
    /// clean file-backed pages, not another 200 MB of anonymous memory.
    struct ReadMap
    {
      const uint8_t* p = nullptr;
      size_t n = 0;
#ifdef _WIN32
      HANDLE fh = INVALID_HANDLE_VALUE, mh = nullptr;
#else
      int fd = -1;
#endif
      ReadMap() = default;
      ReadMap(const ReadMap&) = delete;
      ReadMap& operator=(const ReadMap&) = delete;
      ~ReadMap()
      {
#ifdef _WIN32
        if (p != nullptr) UnmapViewOfFile(p);
        if (mh != nullptr) CloseHandle(mh);
        if (fh != INVALID_HANDLE_VALUE) CloseHandle(fh);
#else
        if (p != nullptr) munmap(const_cast<uint8_t*>(p), n);
        if (fd >= 0) ::close(fd);
#endif
      }
      bool open(const std::filesystem::path& path)
      {
#ifdef _WIN32
        fh = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (fh == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz;
        if (GetFileSizeEx(fh, &sz) == 0 || sz.QuadPart <= 0) return false;
        mh = CreateFileMappingW(fh, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (mh == nullptr) return false;
        void* b = MapViewOfFile(mh, FILE_MAP_READ, 0, 0, 0);
        if (b == nullptr) return false;
        p = static_cast<const uint8_t*>(b);
        n = static_cast<size_t>(sz.QuadPart);
#else
        fd = ::open(path.c_str(), O_RDONLY);
        if (fd < 0) return false;
        struct stat st;
        if (fstat(fd, &st) != 0 || st.st_size <= 0) return false;
        void* b = mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
        if (b == MAP_FAILED) return false;
        p = static_cast<const uint8_t*>(b);
        n = static_cast<size_t>(st.st_size);
#endif
        return true;
      }
    };

    struct DCtxFree { void operator()(ZSTD_DCtx* d) const { ZSTD_freeDCtx(d); } };
    struct CCtxFree { void operator()(ZSTD_CCtx* c) const { ZSTD_freeCCtx(c); } };

    /// Decompresses the single zstd frame [src, src+n) of @p raw bytes and
    /// hands each of its @p count escape-coded values to @p f, in order,
    /// streaming through a 1 MB buffer. @p f returns false to stop (a value
    /// out of range). False with @p err on a corrupt, short or long stream.
    template <class F>
    bool decodeEsc(const uint8_t* src, size_t n, uint64_t raw, int width, uint64_t count, F&& f, std::string& err)
    {
      std::unique_ptr<ZSTD_DCtx, DCtxFree> d(ZSTD_createDCtx());
      if (!d) { err = "out of memory"; return false; }
      std::vector<uint8_t> buf(ESC_CHUNK + 16);
      size_t have = 0;
      uint64_t produced = 0, got = 0;
      ZSTD_inBuffer in{src, n, 0};
      for (;;)
      {
        ZSTD_outBuffer out{buf.data() + have, buf.size() - have, 0};
        const size_t ret = ZSTD_decompressStream(d.get(), &out, &in);
        if (ZSTD_isError(ret)) { err = ZSTD_getErrorName(ret); return false; }
        have += out.pos;
        produced += out.pos;
        size_t i = 0;
        while (i < have)
        {
          uint64_t v = buf[i];
          size_t step = 1;
          if (v == 0xFF)
          {
            if (have - i < size_t(1) + size_t(width)) break;   // the rest comes with the next chunk
            v = rdKey(buf.data() + i + 1, width);
            step += size_t(width);
          }
          if (got == count) { err = "more values than the header says"; return false; }
          if (!f(v)) { err = "value out of range"; return false; }
          ++got;
          i += step;
        }
        std::memmove(buf.data(), buf.data() + i, have - i);
        have -= i;
        if (ret == 0) break;                                   // frame decoded and flushed
        if (in.pos == in.size && out.pos == 0) { err = "truncated"; return false; }
      }
      if (have != 0 || in.pos != in.size) { err = "trailing bytes"; return false; }
      if (got != count || produced != raw) { err = "fewer values than the header says"; return false; }
      return true;
    }

    /// One-shot decompression of a frame of exactly @p raw bytes into @p dst.
    bool decodeRaw(const uint8_t* src, size_t n, uint8_t* dst, uint64_t raw, std::string& err)
    {
      const unsigned long long fcs = ZSTD_getFrameContentSize(src, n);
      if (fcs != raw) { err = "frame size does not match the header"; return false; }
      const size_t got = ZSTD_decompress(dst, static_cast<size_t>(raw), src, n);
      if (ZSTD_isError(got)) { err = ZSTD_getErrorName(got); return false; }
      if (got != raw) { err = "short frame"; return false; }
      return true;
    }

    std::string toHex(const uint8_t* d, size_t n)
    {
      static const char* hx = "0123456789abcdef";
      std::string s(2 * n, '0');
      for (size_t i = 0; i < n; ++i) { s[2 * i] = hx[d[i] >> 4]; s[2 * i + 1] = hx[d[i] & 15]; }
      return s;
    }
    bool fromHex(const std::string& s, uint8_t* d, size_t n)
    {
      if (s.size() != 2 * n) return false;
      auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
      };
      for (size_t i = 0; i < n; ++i)
      {
        const int a = nib(s[2 * i]), b = nib(s[2 * i + 1]);
        if (a < 0 || b < 0) return false;
        d[i] = static_cast<uint8_t>(a * 16 + b);
      }
      return true;
    }
  }

  namespace
  {
    /// The 160-byte header and the file length agree (magic, version, four
    /// sections that add up to the length): a packed index that is not
    /// obviously truncated. The full check is load()'s.
    bool packedLooksWhole(const std::filesystem::path& p)
    {
      std::error_code ec;
      const uint64_t n = std::filesystem::file_size(p, ec);
      if (ec || n < FTZ_HEADER) return false;
      std::ifstream f(p, std::ios::binary);
      uint8_t h[FTZ_HEADER];
      if (!f.read(reinterpret_cast<char*>(h), FTZ_HEADER)) return false;
      uint32_t ver = 0, ns = 0;
      std::memcpy(&ver, h + 4, 4);
      std::memcpy(&ns, h + 88, 4);
      if (std::memcmp(h, "FTZ1", 4) != 0 || ver != 1 || ns != FTZ_SECTIONS) return false;
      uint64_t total = FTZ_HEADER;
      for (int i = 0; i < FTZ_SECTIONS; ++i)
      {
        uint64_t c = 0;
        std::memcpy(&c, h + 96 + 16 * i, 8);
        if (c > n) return false;
        total += c;
      }
      return total == n;
    }
  }

  namespace
  {
    /// A v2 file's 40-byte header describes exactly its length (a v1 file:
    /// its magic and version): an index that is not obviously truncated.
    bool rawLooksWhole(const std::filesystem::path& p)
    {
      std::error_code ec;
      const uint64_t n = std::filesystem::file_size(p, ec);
      if (ec || n < 16) return false;
      std::ifstream f(p, std::ios::binary);
      uint8_t h[40] = {};
      if (!f.read(reinterpret_cast<char*>(h), n >= 40 ? 40 : 16)) return false;
      uint32_t ver = 0, k = 0, n_taxa = 0;
      std::memcpy(&ver, h + 4, 4);
      if (std::memcmp(h, "FTXI", 4) == 0) return ver == 1;
      if (std::memcmp(h, "FTX2", 4) != 0 || ver != 2 || n < 40) return false;
      std::memcpy(&k, h + 8, 4);
      std::memcpy(&n_taxa, h + 12, 4);
      uint64_t nk = 0, np = 0;
      std::memcpy(&nk, h + 16, 8);
      std::memcpy(&np, h + 24, 8);
      Layout L;
      return k >= 1 && k <= static_cast<uint32_t>(TaxIndex::MAX_K) && h[32] == TaxIndex::keyBytes(static_cast<int>(k))
             && layoutOf(n_taxa, nk, np, h[32], h[33], L) && L.end == n;
    }
  }

  std::string TaxIndex::findInDir(const std::string& dir, std::string* ignored)
  {
    namespace fs = std::filesystem;
    if (ignored) ignored->clear();
    std::error_code ec;
    const fs::path raw = fs::path(dir) / BUNDLED_NAME, ftz = fs::path(dir) / BUNDLED_PACKED_NAME;
    const bool has_raw = fs::is_regular_file(raw, ec) && fs::file_size(raw, ec) > 0 && !ec;
    const bool has_ftz = fs::is_regular_file(ftz, ec) && fs::file_size(ftz, ec) > 0 && !ec;
    // The packed index is what a release bundle ships (pinned); a .taxdb
    // beside it is a leftover (an older install extracted over) and must not
    // shadow it, truncated or not. A .ftz that is not whole leaves the .taxdb.
    // Only a file that passes the cheap header/length check counts: an
    // interrupted copy in one folder must not shadow a working index in the
    // next one (taxonomyDir_ looks at several).
    if (has_ftz && packedLooksWhole(ftz))
    {
      if (has_raw && ignored) *ignored = dir + "/" + BUNDLED_NAME;
      return dir + "/" + BUNDLED_PACKED_NAME;
    }
    if (has_raw && rawLooksWhole(raw))
    {
      if (has_ftz && ignored) *ignored = dir + "/" + BUNDLED_PACKED_NAME;
      return dir + "/" + BUNDLED_NAME;
    }
    return std::string();
  }

  bool TaxIndex::saveImage(const std::string& path, std::string* err) const
  {
    if (image_ == nullptr || image_len_ == 0)
    { if (err) *err = "no v2 image to write (save() an in-memory index instead)"; return false; }
    std::ofstream o(path, std::ios::binary);
    if (!o) { if (err) *err = "cannot open " + path + " for writing"; return false; }
    o.write(reinterpret_cast<const char*>(image_), static_cast<std::streamsize>(image_len_));
    o.flush();
    if (!o) { if (err) *err = "write failed: " + path; return false; }
    return true;
  }

  bool TaxIndex::savePacked(const std::string& path, int level, std::string* err) const
  {
    if (legacy_ || image_ == nullptr || keys_ == nullptr)
    { if (err) *err = "only a loaded v2 index can be packed (save() it, then load() it)"; return false; }
    if (level < 1 || level > ZSTD_maxCLevel())
    { if (err) *err = "zstd level out of range"; return false; }
    const uint64_t n_post = offsets_[n_kmers_];
    Layout L;
    if (!layoutOf(n_taxa_, n_kmers_, n_post, key_bytes_, tax_bytes_, L) || L.end != image_len_)
    { if (err) *err = "the image is not in the canonical v2 layout (save() it again)"; return false; }
    // The decoder writes zeros into the alignment gaps, so they must be zeros
    // here, or the round trip would not be byte for byte.
    auto zeros = [this](size_t a, size_t b) {
      for (size_t i = a; i < b; ++i) if (image_[i] != 0) return false;
      return true;
    };
    if (!zeros(L.keys + size_t(n_kmers_) * size_t(key_bytes_), L.offs)
        || !zeros(L.offs + size_t(4) * (size_t(n_kmers_) + 1), L.post))
    { if (err) *err = "the image has non-zero padding (save() it again)"; return false; }

    // The four section inputs.
    std::string keys_esc, sizes_esc;
    keys_esc.reserve(static_cast<size_t>(n_kmers_) + 1024);
    sizes_esc.reserve(static_cast<size_t>(n_kmers_) + 1024);
    uint64_t prev = 0;
    for (uint64_t i = 0; i < n_kmers_; ++i)
    {
      const uint64_t key = rdKey(keys_ + i * static_cast<size_t>(key_bytes_), key_bytes_);
      putEsc(keys_esc, key - prev, key_bytes_);   // keys ascend: never negative
      prev = key;
      putEsc(sizes_esc, uint64_t(offsets_[i + 1]) - offsets_[i], 4);
    }
    struct Sec { const void* src; size_t n; std::string out; std::string err; };
    Sec sec[FTZ_SECTIONS] = {
      {image_, L.head, {}, {}},
      {keys_esc.data(), keys_esc.size(), {}, {}},
      {sizes_esc.data(), sizes_esc.size(), {}, {}},
      {image_ + L.post, image_len_ - L.post, {}, {}},
    };
    // One thread per section, each compressing single-threaded: the output is
    // a function of the input and the level only (no worker-count dependence).
    auto compress = [level](Sec& s) {
      try {
      std::unique_ptr<ZSTD_CCtx, CCtxFree> c(ZSTD_createCCtx());
      if (!c) { s.err = "out of memory"; return; }
      ZSTD_CCtx_setParameter(c.get(), ZSTD_c_compressionLevel, level);
      ZSTD_CCtx_setParameter(c.get(), ZSTD_c_checksumFlag, 1);
      ZSTD_CCtx_setParameter(c.get(), ZSTD_c_contentSizeFlag, 1);
      s.out.resize(ZSTD_compressBound(s.n));
      const size_t r = ZSTD_compress2(c.get(), &s.out[0], s.out.size(), s.src, s.n);
      if (ZSTD_isError(r)) { s.err = ZSTD_getErrorName(r); return; }
      s.out.resize(r);
      } catch (const std::exception& ex) { s.err = ex.what(); }
    };
    {
      // A thread that cannot be started compresses on this one instead:
      // never a joinable thread destroyed during unwinding (std::terminate).
      std::thread th[FTZ_SECTIONS];
      for (int i = 1; i < FTZ_SECTIONS; ++i)
      {
        try { th[i] = std::thread(compress, std::ref(sec[i])); } catch (const std::exception&) {}
      }
      compress(sec[0]);
      for (int i = 1; i < FTZ_SECTIONS; ++i)
      {
        if (th[i].joinable()) th[i].join();
        else compress(sec[i]);
      }
    }
    for (const Sec& s : sec)
      if (!s.err.empty()) { if (err) *err = "zstd: " + s.err; return false; }

    Sha256 h;
    h.update(image_, image_len_);
    uint8_t digest[32];
    if (!fromHex(h.hexDigest(), digest, 32)) { if (err) *err = "sha256 failed"; return false; }

    std::string hdr(FTZ_HEADER, '\0');
    std::memcpy(&hdr[0], image_, 40);           // the v2 header fields, as they are
    std::memcpy(&hdr[0], "FTZ1", 4);
    const uint32_t ver = 1;
    std::memcpy(&hdr[4], &ver, 4);
    const uint64_t ib = image_len_, hb = L.head;
    std::memcpy(&hdr[40], &ib, 8);
    std::memcpy(&hdr[48], &hb, 8);
    std::memcpy(&hdr[56], digest, 32);
    const uint32_t ns = FTZ_SECTIONS, lv = static_cast<uint32_t>(level);
    std::memcpy(&hdr[88], &ns, 4);
    std::memcpy(&hdr[92], &lv, 4);
    for (int i = 0; i < FTZ_SECTIONS; ++i)
    {
      const uint64_t c = sec[i].out.size(), r = sec[i].n;
      std::memcpy(&hdr[96 + 16 * i], &c, 8);
      std::memcpy(&hdr[96 + 16 * i + 8], &r, 8);
    }
    std::ofstream o(path, std::ios::binary);
    if (!o) { if (err) *err = "cannot open " + path + " for writing"; return false; }
    o.write(hdr.data(), static_cast<std::streamsize>(hdr.size()));
    for (const Sec& s : sec) o.write(s.out.data(), static_cast<std::streamsize>(s.out.size()));
    o.flush();
    if (!o) { if (err) *err = "write failed: " + path; return false; }
    return true;
  }

  // --- Loading a packed index: the cache, else in memory -----------------------
  //
  // Every load of a .ftz that decodes it checks the decoded image against the
  // sha256 its header records; a mismatch is a corrupt or forged file and
  // fails the load (frame checksums alone would let a crafted file through).
  //
  // The decoded image is written ONCE into a per-user cache folder and mapped
  // from there, so a run costs what a mapped .taxdb costs (file-backed,
  // evictable, shared between processes). The cached file is named by the
  // image sha256, so another index unpacks afresh. The folder must be private:
  // created 0700, a directory (no symlink) owned by this user and not
  // writable by group or others (Windows: owned by this user or the token's
  // default owner, no reparse point); its files are created 0600 and opened
  // without following symlinks, and each must be a regular file owned by this
  // user. A folder or file that fails this is not used: the image is decoded
  // in memory instead, with a note the caller logs.
  //
  // Creation is atomic and happens once: under an exclusive lock on
  // tax_k7-<sha>.lock (taken without blocking, retried for a bounded time),
  // the image is decoded, hashed, written to a temp file of this process
  // (O_EXCL), flushed (fsync), read back and compared with the hashed bytes,
  // and renamed into place. Concurrent first runs wait for that one unpack and
  // map its file; where locks are not available, or the wait times out, a run
  // decodes in memory rather than writing a second copy. A failed write keeps
  // the already verified buffer in memory instead of decoding again.
  //
  // Later runs do not hash the 1.1 GB again: a stamp (<file>.ok: device,
  // inode or file ID, size, modification time, taken from the descriptor that
  // is then mapped) written after the hash matched marks the file verified.
  // A file without a matching stamp is hashed before use, and a mismatch
  // unpacks it again. RESIDUAL, accepted for a private folder: a change in
  // place that keeps the inode, the size and the modification time (bit rot,
  // or this user restoring the time after an edit) is not detected; the
  // structural checks of every mapped index still run.
  //
  // After a successful unpack, temp files older than an hour and the cached
  // images of other index versions are removed from the (private) folder.
  namespace
  {
    namespace fs = std::filesystem;

    // A shipped index is 1.1 GB; anything declaring more than this is not one
    // (and would be an allocation, not a load).
    constexpr uint64_t MAX_IMAGE_BYTES = uint64_t(4) << 30;

    struct Ftz
    {
      Layout L;
      uint64_t comp[FTZ_SECTIONS] = {}, raw[FTZ_SECTIONS] = {};
      const uint8_t* src[FTZ_SECTIONS] = {};
      const uint8_t* h = nullptr;
      uint64_t n_kmers = 0, n_post = 0;
      int kb = 0;
      std::string sha;
    };

    /// One zstd frame exactly, with a content checksum and the stated size:
    /// what savePacked() writes, and nothing else (no skippable or extra
    /// frames, no frame without a checksum).
    bool oneCheckedFrame(const uint8_t* src, uint64_t n, uint64_t raw, std::string& err)
    {
      static const uint8_t MAGIC[4] = {0x28, 0xB5, 0x2F, 0xFD};   // 0xFD2FB528, little-endian
      if (n < 9 || std::memcmp(src, MAGIC, 4) != 0) { err = "not a zstd frame"; return false; }
      if ((src[4] & 0x04) == 0) { err = "zstd frame without a content checksum"; return false; }
      const size_t fsz = ZSTD_findFrameCompressedSize(src, static_cast<size_t>(n));
      if (ZSTD_isError(fsz) || fsz != n) { err = "not exactly one zstd frame"; return false; }
      if (ZSTD_getFrameContentSize(src, static_cast<size_t>(n)) != raw) { err = "frame size does not match the header"; return false; }
      return true;
    }

    bool parseFtz(const ReadMap& m, Ftz& z, std::string& err)
    {
      const uint64_t flen = m.n;
      if (flen < FTZ_HEADER) { err = "packed index is truncated (header)"; return false; }
      const uint8_t* h = m.p;
      auto u32at = [h](size_t o) { uint32_t v; std::memcpy(&v, h + o, 4); return v; };
      auto u64at = [h](size_t o) { uint64_t v; std::memcpy(&v, h + o, 8); return v; };
      if (std::memcmp(h, "FTZ1", 4) != 0) { err = "not a FASTag taxonomy index"; return false; }
      if (u32at(4) != 1) { err = "unsupported packed index version"; return false; }
      if (u32at(88) != FTZ_SECTIONS) { err = "packed index header is malformed (sections)"; return false; }
      const uint32_t n_taxa = u32at(12);
      z.n_kmers = u64at(16);
      z.n_post = u64at(24);
      z.kb = h[32];
      const int tb = h[33];
      const int k = static_cast<int>(u32at(8));
      if (k < 1 || k > TaxIndex::MAX_K || z.kb != TaxIndex::keyBytes(k) || n_taxa == 0 || n_taxa > (1u << 24)
          || !layoutOf(n_taxa, z.n_kmers, z.n_post, z.kb, tb, z.L)
          || u64at(40) != z.L.end || u64at(48) != z.L.head)
      { err = "packed index header is malformed"; return false; }
      if (z.L.end > MAX_IMAGE_BYTES)
      { err = "packed index declares a " + std::to_string(z.L.end) + "-byte image, more than the 4 GiB limit"; return false; }
      uint64_t total = FTZ_HEADER;
      for (int i = 0; i < FTZ_SECTIONS; ++i)
      {
        z.comp[i] = u64at(96 + 16 * i);
        z.raw[i] = u64at(96 + 16 * i + 8);
        if (z.comp[i] > flen) { err = "packed index header is malformed (section size)"; return false; }
        total += z.comp[i];
      }
      if (total != flen) { err = "packed index is truncated or has trailing bytes"; return false; }
      // Exact for the verbatim sections; at most one escape per value for the
      // escape-coded ones.
      if (z.raw[0] != z.L.head || z.raw[3] != z.L.end - z.L.post
          || z.raw[1] < z.n_kmers || z.raw[1] > z.n_kmers * uint64_t(1 + z.kb)
          || z.raw[2] < z.n_kmers || z.raw[2] > z.n_kmers * 5)
      { err = "packed index header is malformed (section size)"; return false; }
      size_t o = FTZ_HEADER;
      static const char* names[FTZ_SECTIONS] = {"head", "keys", "sizes", "postings"};
      for (int i = 0; i < FTZ_SECTIONS; ++i)
      {
        z.src[i] = m.p + o;
        std::string fe;
        if (!oneCheckedFrame(z.src[i], z.comp[i], z.raw[i], fe))
        { err = std::string("packed index section ") + names[i] + ": " + fe; return false; }
        o += static_cast<size_t>(z.comp[i]);
      }
      z.h = h;
      z.sha = toHex(h + 56, 32);
      return true;
    }

    std::string hashOf(const uint8_t* p, size_t n)
    {
      Sha256 h;
      h.update(p, n);
      return h.hexDigest();
    }

    /// Decodes @p z into @p img (z.L.end bytes, every one of them written) and
    /// checks the result against the recorded sha256.
    bool decodeFtz(const Ftz& z, uint8_t* img, std::string& err)
    {
      const Layout& L = z.L;
      const int kb = z.kb;
      const uint64_t n_kmers = z.n_kmers, n_post = z.n_post;
      std::memset(img + L.keys + size_t(n_kmers) * size_t(kb), 0, L.offs - (L.keys + size_t(n_kmers) * size_t(kb)));
      std::memset(img + L.offs + size_t(4) * (size_t(n_kmers) + 1), 0, L.post - (L.offs + size_t(4) * (size_t(n_kmers) + 1)));
      std::string e[FTZ_SECTIONS];
      const uint64_t max_key = kb >= 8 ? UINT64_MAX : (uint64_t(1) << (8 * kb)) - 1;
      auto keys = [&]() {
        try {
        uint8_t* dst = img + L.keys;
        uint64_t prev = 0, i = 0;
        decodeEsc(z.src[1], static_cast<size_t>(z.comp[1]), z.raw[1], kb, n_kmers,
                  [&](uint64_t v) {
                    if (v > max_key - prev) return false;
                    prev += v;
                    wrKey(dst + (i++) * static_cast<size_t>(kb), kb, prev);
                    return true;
                  }, e[1]);
        } catch (const std::exception& ex) { e[1] = ex.what(); }   // never out of a thread
      };
      auto sizes = [&]() {
        try {
        uint32_t* off = reinterpret_cast<uint32_t*>(img + L.offs);
        uint64_t run = 0, i = 0;
        off[0] = 0;
        decodeEsc(z.src[2], static_cast<size_t>(z.comp[2]), z.raw[2], 4, n_kmers,
                  [&](uint64_t v) {
                    if (v > n_post - run) return false;
                    run += v;
                    off[++i] = static_cast<uint32_t>(run);
                    return true;
                  }, e[2]);
        if (e[2].empty() && run != n_post) e[2] = "postings do not add up";
        } catch (const std::exception& ex) { e[2] = ex.what(); }
      };
      // Two helper threads where they can be had; a thread that cannot be
      // started runs its part here instead (never std::terminate).
      std::thread t1, t2;
      try { t1 = std::thread(keys); } catch (const std::exception&) {}
      try { t2 = std::thread(sizes); } catch (const std::exception&) {}
      decodeRaw(z.src[3], static_cast<size_t>(z.comp[3]), img + L.post, z.raw[3], e[3]);
      decodeRaw(z.src[0], static_cast<size_t>(z.comp[0]), img, z.raw[0], e[0]);
      if (t1.joinable()) t1.join(); else keys();
      if (t2.joinable()) t2.join(); else sizes();
      static const char* names[FTZ_SECTIONS] = {"head", "keys", "sizes", "postings"};
      for (int i = 0; i < FTZ_SECTIONS; ++i)
        if (!e[i].empty()) { err = std::string("packed index section ") + names[i] + ": " + e[i]; return false; }
      // The decoded v2 header must say what the packed header says.
      if (std::memcmp(img + 8, z.h + 8, 32) != 0) { err = "packed index header does not match its image"; return false; }
      if (hashOf(img, static_cast<size_t>(L.end)) != z.sha)
      { err = "the decoded image does not hash to the sha256 its header records (corrupt or forged .ftz)"; return false; }
      return true;
    }

    /// An environment variable as a path ("" when unset or empty).
    fs::path envPath(const char* name)
    {
#ifdef _WIN32
      std::wstring w(name, name + std::strlen(name));
      const wchar_t* v = _wgetenv(w.c_str());
      return (v != nullptr && *v != L'\0') ? fs::path(v) : fs::path();
#else
      const char* v = std::getenv(name);
      return (v != nullptr && *v != '\0') ? fs::path(v) : fs::path();
#endif
    }

    // ---- privacy and identity of cache folders and files ---------------------
#ifdef _WIN32
    /// The owner of @p h is this user (or the token's default owner, which an
    /// elevated administrator's files get).
    bool ownedByMe(HANDLE h)
    {
      PSID owner = nullptr;
      PSECURITY_DESCRIPTOR sd = nullptr;
      if (GetSecurityInfo(h, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &owner, nullptr, nullptr, nullptr, &sd) != ERROR_SUCCESS)
        return false;
      bool same = false;
      HANDLE tok = nullptr;
      if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok))
      {
        for (TOKEN_INFORMATION_CLASS c : {TokenUser, TokenOwner})
        {
          DWORD n = 0;
          GetTokenInformation(tok, c, nullptr, 0, &n);
          std::vector<unsigned char> buf(n == 0 ? 1 : n);
          if (n != 0 && GetTokenInformation(tok, c, buf.data(), n, &n))
          {
            PSID sid = c == TokenUser ? reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid
                                      : reinterpret_cast<TOKEN_OWNER*>(buf.data())->Owner;
            if (EqualSid(owner, sid)) same = true;
          }
        }
        CloseHandle(tok);
      }
      LocalFree(sd);
      return same;
    }

    /// The token user's SID as a string ("S-1-5-21-..."), "" on failure.
    std::wstring tokenUserSid()
    {
      std::wstring out;
      HANDLE tok = nullptr;
      if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return out;
      DWORD n = 0;
      GetTokenInformation(tok, TokenUser, nullptr, 0, &n);
      std::vector<unsigned char> buf(n == 0 ? 1 : n);
      LPWSTR str = nullptr;
      if (n != 0 && GetTokenInformation(tok, TokenUser, buf.data(), n, &n)
          && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &str))
      {
        out = str;
        LocalFree(str);
      }
      CloseHandle(tok);
      return out;
    }

    /// A protected DACL (no inheritance from the parent): full control for
    /// this user, SYSTEM and Administrators only, inherited by every file
    /// created in the folder.
    struct ProtectedSA
    {
      PSECURITY_DESCRIPTOR sd = nullptr;
      SECURITY_ATTRIBUTES sa{};
      bool make()
      {
        const std::wstring me = tokenUserSid();
        if (me.empty()) return false;
        const std::wstring sddl = L"D:P(A;OICI;FA;;;" + me + L")(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &sd, nullptr)) return false;
        sa.nLength = sizeof sa;
        sa.lpSecurityDescriptor = sd;
        sa.bInheritHandle = FALSE;
        return true;
      }
      ~ProtectedSA() { if (sd != nullptr) LocalFree(sd); }
    };

    /// The DACL of @p h grants write, modify or delete to no one but its
    /// owner, this user, SYSTEM, Administrators, CREATOR OWNER and OWNER
    /// RIGHTS (a null DACL grants everyone everything).
    bool daclPrivate(HANDLE h, std::string& why)
    {
      PACL dacl = nullptr;
      PSID owner = nullptr;
      PSECURITY_DESCRIPTOR sd = nullptr;
      if (GetSecurityInfo(h, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | OWNER_SECURITY_INFORMATION, &owner, nullptr, &dacl,
                          nullptr, &sd) != ERROR_SUCCESS)
      { why = "cannot read its access list"; return false; }
      bool ok = dacl != nullptr;
      if (!ok) why = "it has no access list (everyone may write)";
      std::vector<std::vector<unsigned char>> allowed;
      auto wk = [&allowed](WELL_KNOWN_SID_TYPE t) {
        std::vector<unsigned char> b(SECURITY_MAX_SID_SIZE);
        DWORD n = static_cast<DWORD>(b.size());
        if (CreateWellKnownSid(t, nullptr, b.data(), &n)) allowed.push_back(b);
      };
      wk(WinLocalSystemSid);
      wk(WinBuiltinAdministratorsSid);
      wk(WinCreatorOwnerSid);
      wk(WinCreatorOwnerRightsSid);
      HANDLE tok = nullptr;
      if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok))
      {
        DWORD n = 0;
        GetTokenInformation(tok, TokenUser, nullptr, 0, &n);
        std::vector<unsigned char> b(n == 0 ? 1 : n);
        if (n != 0 && GetTokenInformation(tok, TokenUser, b.data(), n, &n))
        {
          PSID u = reinterpret_cast<TOKEN_USER*>(b.data())->User.Sid;
          allowed.emplace_back(static_cast<unsigned char*>(u), static_cast<unsigned char*>(u) + GetLengthSid(u));
        }
        CloseHandle(tok);
      }
      const DWORD WRITE_MASK = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES | FILE_DELETE_CHILD
                               | DELETE | WRITE_DAC | WRITE_OWNER | GENERIC_WRITE | GENERIC_ALL;
      ACL_SIZE_INFORMATION info{};
      if (ok && !GetAclInformation(dacl, &info, sizeof info, AclSizeInformation)) { ok = false; why = "cannot read its access list"; }
      for (DWORD i = 0; ok && i < info.AceCount; ++i)
      {
        void* ace = nullptr;
        if (!GetAce(dacl, i, &ace)) { ok = false; why = "cannot read its access list"; break; }
        const ACE_HEADER* hd = static_cast<const ACE_HEADER*>(ace);
        if (hd->AceType == ACCESS_ALLOWED_ACE_TYPE)
        {
          const ACCESS_ALLOWED_ACE* a = static_cast<const ACCESS_ALLOWED_ACE*>(ace);
          if ((a->Mask & WRITE_MASK) == 0) continue;
          PSID sid = const_cast<DWORD*>(&a->SidStart);
          bool mine = owner != nullptr && EqualSid(sid, owner);
          for (auto& b : allowed) mine = mine || EqualSid(sid, reinterpret_cast<PSID>(b.data()));
          if (!mine)
          {
            LPWSTR str = nullptr;
            std::string who = "another account";
            if (ConvertSidToStringSidW(sid, &str))
            {
              std::wstring w(str);
              who = std::string(w.begin(), w.end());
              LocalFree(str);
            }
            why = "its access list lets " + who + " write to it";
            ok = false;
          }
        }
        else if (hd->AceType == ACCESS_ALLOWED_OBJECT_ACE_TYPE || hd->AceType == ACCESS_ALLOWED_CALLBACK_ACE_TYPE
                 || hd->AceType == ACCESS_ALLOWED_CALLBACK_OBJECT_ACE_TYPE || hd->AceType == ACCESS_ALLOWED_COMPOUND_ACE_TYPE)
        { ok = false; why = "its access list has a conditional or object grant"; }
      }
      LocalFree(sd);
      return ok;
    }
#endif

    /// @p d exists (or is created, 0700) and is a private folder.
    bool privateDir(const fs::path& d, std::string& why)
    {
      std::error_code ec;
      fs::create_directories(d.parent_path(), ec);
#ifdef _WIN32
      // Created with a protected DACL (this user, SYSTEM, Administrators);
      // an existing folder is checked for any other account that may write.
      ProtectedSA psa;
      if (!psa.make()) { why = "cannot build a private access list"; return false; }
      if (!CreateDirectoryW(d.c_str(), &psa.sa) && GetLastError() != ERROR_ALREADY_EXISTS)
      { why = "cannot create " + d.string(); return false; }
      HANDLE h = CreateFileW(d.c_str(), READ_CONTROL | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
      if (h == INVALID_HANDLE_VALUE) { why = "cannot open " + d.string(); return false; }
      BY_HANDLE_FILE_INFORMATION fi;
      bool ok = GetFileInformationByHandle(h, &fi) && (fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                && !(fi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && ownedByMe(h);
      if (!ok) why = d.string() + " is not a private folder (a directory owned by you, no link)";
      std::string acl;
      if (ok && !daclPrivate(h, acl)) { ok = false; why = d.string() + " is not a private folder: " + acl; }
      CloseHandle(h);
      return ok;
#else
      if (::mkdir(d.c_str(), 0700) != 0 && errno != EEXIST)
      { why = "cannot create " + d.string() + ": " + std::strerror(errno); return false; }
      struct stat st;
      if (lstat(d.c_str(), &st) != 0) { why = "cannot stat " + d.string(); return false; }
      if (!S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022) != 0)
      { why = d.string() + " is not a private folder (a directory owned by you, not a link, not writable by group or others)"; return false; }
      if ((st.st_mode & 077) != 0) ::chmod(d.c_str(), 0700);   // tighten what we own
      if (::access(d.c_str(), W_OK) != 0) { why = d.string() + " is not writable"; return false; }
      return true;
#endif
    }

    /// A cache file opened for reading without following links, checked
    /// (regular, owned by this user, not writable by others) and identified
    /// by its stamp. ok() false: absent; bad: present but not usable.
    struct OpenedFile
    {
      std::intptr_t h = -1;
      bool bad = false;
      uint64_t size = 0;
      std::string stamp;
#ifdef _WIN32
      bool ok() const { return h != reinterpret_cast<std::intptr_t>(INVALID_HANDLE_VALUE) && h != -1; }
      ~OpenedFile() { if (ok()) CloseHandle(reinterpret_cast<HANDLE>(h)); }
#else
      bool ok() const { return h >= 0; }
      ~OpenedFile() { if (ok()) ::close(static_cast<int>(h)); }
#endif
      std::intptr_t release() { std::intptr_t r = h; h = -1; return r; }
      OpenedFile() = default;
      OpenedFile(const OpenedFile&) = delete;
      OpenedFile& operator=(const OpenedFile&) = delete;
    };

    void openChecked(const fs::path& p, OpenedFile& f)
    {
#ifdef _WIN32
      HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
      if (h == INVALID_HANDLE_VALUE)
      {
        const DWORD e = GetLastError();
        f.bad = !(e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND);
        return;
      }
      f.h = reinterpret_cast<std::intptr_t>(h);
      BY_HANDLE_FILE_INFORMATION fi;
      std::string acl;
      if (!GetFileInformationByHandle(h, &fi) || (fi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
          || !ownedByMe(h) || !daclPrivate(h, acl))
      { f.bad = true; return; }
      f.size = (uint64_t(fi.nFileSizeHigh) << 32) | fi.nFileSizeLow;
      f.stamp = std::to_string(fi.dwVolumeSerialNumber) + " " + std::to_string((uint64_t(fi.nFileIndexHigh) << 32) | fi.nFileIndexLow)
                + " " + std::to_string(f.size) + " "
                + std::to_string((uint64_t(fi.ftLastWriteTime.dwHighDateTime) << 32) | fi.ftLastWriteTime.dwLowDateTime) + "\n";
#else
      const int fd = ::open(p.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
      if (fd < 0) { f.bad = errno != ENOENT; return; }
      f.h = fd;
      struct stat st;
      if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 022) != 0)
      { f.bad = true; return; }
      f.size = static_cast<uint64_t>(st.st_size);
#  ifdef __APPLE__
      const long long ns = static_cast<long long>(st.st_mtimespec.tv_sec) * 1000000000LL + st.st_mtimespec.tv_nsec;
#  else
      const long long ns = static_cast<long long>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
#  endif
      f.stamp = std::to_string(static_cast<unsigned long long>(st.st_dev)) + " " + std::to_string(static_cast<unsigned long long>(st.st_ino))
                + " " + std::to_string(f.size) + " " + std::to_string(ns) + "\n";
#endif
    }

    fs::path stampPath(const fs::path& p) { fs::path s = p; s += ".ok"; return s; }

    /// The stamp file's content, read without following links; "" when absent or not ours.
    std::string readStamp(const fs::path& p)
    {
      OpenedFile f;
      openChecked(stampPath(p), f);
      if (!f.ok() || f.bad || f.size > 256) return std::string();
      std::string s(static_cast<size_t>(f.size), '\0');
#ifdef _WIN32
      DWORD got = 0;
      if (!ReadFile(reinterpret_cast<HANDLE>(f.h), &s[0], static_cast<DWORD>(s.size()), &got, nullptr) || got != s.size()) return std::string();
#else
      if (::read(static_cast<int>(f.h), &s[0], s.size()) != static_cast<ssize_t>(s.size())) return std::string();
#endif
      return s;
    }

    /// Unique per process and call, in the folder of @p p.
    fs::path tempBeside(const fs::path& p, const char* tag)
    {
      static std::atomic<unsigned> seq{0};
#ifdef _WIN32
      const unsigned long pid = GetCurrentProcessId();
#else
      const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
      std::random_device rd;
      fs::path t = p;
      t += std::string(".") + tag + "-" + std::to_string(pid) + "-" + std::to_string(seq++) + "-" + std::to_string(rd());
      return t;
    }

    /// Replaces @p to by @p from atomically (an existing @p to included).
    bool replaceFile(const fs::path& from, const fs::path& to)
    {
#ifdef _WIN32
      return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
      return std::rename(from.c_str(), to.c_str()) == 0;
#endif
    }

    /// Writes @p n bytes to the NEW file @p p (0600, no link followed) and
    /// flushes them to the disk. @p created tells whether @p p is this call's
    /// (so that only its creator ever removes it).
    bool writeDurable(const fs::path& p, const uint8_t* d, size_t n, bool& created, std::string& err)
    {
      created = false;
#ifdef _WIN32
      HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      if (h == INVALID_HANDLE_VALUE) { err = "cannot create " + p.string(); return false; }
      created = true;
      size_t done = 0;
      bool ok = true;
      while (ok && done < n)
      {
        const DWORD want = static_cast<DWORD>((std::min)(n - done, size_t(1) << 30));
        DWORD got = 0;
        ok = WriteFile(h, d + done, want, &got, nullptr) && got == want;
        done += got;
      }
      ok = ok && FlushFileBuffers(h);
      CloseHandle(h);
      if (!ok) err = "cannot write " + p.string() + " (disk full?)";
      return ok;
#else
      const int fd = ::open(p.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
      if (fd < 0) { err = "cannot create " + p.string() + ": " + std::strerror(errno); return false; }
      created = true;
      size_t done = 0;
      while (done < n)
      {
        const ssize_t w = ::write(fd, d + done, (std::min)(n - done, size_t(1) << 30));
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { err = "cannot write " + p.string() + ": " + std::strerror(errno); ::close(fd); return false; }
        done += static_cast<size_t>(w);
      }
      if (::fsync(fd) != 0) { err = "cannot sync " + p.string() + ": " + std::strerror(errno); ::close(fd); return false; }
      ::close(fd);
      return true;
#endif
    }

    void writeStamp(const fs::path& p, const std::string& stamp)
    {
      const fs::path t = tempBeside(stampPath(p), "tmp");
      bool created = false;
      std::string e;
      std::error_code ec;
      if (writeDurable(t, reinterpret_cast<const uint8_t*>(stamp.data()), stamp.size(), created, e) && replaceFile(t, stampPath(p)))
        return;
      if (created) fs::remove(t, ec);
    }

    /// An exclusive lock on a lock file, taken without blocking.
    struct FileLock
    {
      enum State { HELD, BUSY, UNAVAILABLE };
#ifdef _WIN32
      HANDLE h = INVALID_HANDLE_VALUE;
      explicit FileLock(const fs::path& p)
      {
        h = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
      }
      State tryLock()
      {
        if (h == INVALID_HANDLE_VALUE) return UNAVAILABLE;
        OVERLAPPED ov{};
        if (LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) { held = true; return HELD; }
        return GetLastError() == ERROR_LOCK_VIOLATION ? BUSY : UNAVAILABLE;
      }
      ~FileLock()
      {
        if (h == INVALID_HANDLE_VALUE) return;
        if (held) { OVERLAPPED ov{}; UnlockFileEx(h, 0, 1, 0, &ov); }
        CloseHandle(h);
      }
#else
      int fd = -1;
      explicit FileLock(const fs::path& p) { fd = ::open(p.c_str(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600); }
      State tryLock()
      {
        if (fd < 0) return UNAVAILABLE;
        if (flock(fd, LOCK_EX | LOCK_NB) == 0) { held = true; return HELD; }
        return errno == EWOULDBLOCK ? BUSY : UNAVAILABLE;
      }
      ~FileLock() { if (fd >= 0) ::close(fd); }   // closing releases the lock
#endif
      bool held = false;
      FileLock(const FileLock&) = delete;
      FileLock& operator=(const FileLock&) = delete;
    };

    /// Seconds to wait for another run's unpack (FASTAG_TAXDB_CACHE_WAIT, default 300).
    double cacheWait()
    {
      const char* v = std::getenv("FASTAG_TAXDB_CACHE_WAIT");
      if (v == nullptr || *v == '\0') return 300.0;
      char* end = nullptr;
      const double d = std::strtod(v, &end);
      // Finite and at most an hour: "inf" or a typo never waits forever.
      if (end == v || !std::isfinite(d) || d < 0) return 300.0;
      return d > 3600.0 ? 3600.0 : d;
    }

    /// In the private folder @p dir: temp files older than an hour and the
    /// images (and stamps) of index versions other than @p keep.
    void cleanCache(const fs::path& dir, const std::string& keep)
    {
      std::error_code ec;
      const auto now = fs::file_time_type::clock::now();
      for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
      {
        const std::string n = it->path().filename().string();
        if (n.rfind("tax_k7-", 0) != 0) continue;
        std::error_code e2;
        if (!it->is_regular_file(e2) || it->is_symlink(e2)) continue;
        if (n.find(".tmp-") != std::string::npos)
        {
          const auto t = fs::last_write_time(it->path(), e2);
          if (!e2 && now - t > std::chrono::hours(1)) fs::remove(it->path(), e2);
          continue;
        }
        const bool image = n.size() > 6 && n.compare(n.size() - 6, 6, ".taxdb") == 0;
        const bool stamp = n.size() > 9 && n.compare(n.size() - 9, 9, ".taxdb.ok") == 0;
        if ((image || stamp) && n.find(keep) == std::string::npos) fs::remove(it->path(), e2);
      }
    }
  }

  std::filesystem::path TaxIndex::packedCacheDir(std::string* why)
  {
    const fs::path env = envPath("FASTAG_TAXDB_CACHE");
    if (!env.empty())
    {
      const std::string v = env.string();
      if (v == "off" || v == "0" || v == "none")
      { if (why) *why = "FASTAG_TAXDB_CACHE=" + v; return fs::path(); }
      return env;
    }
    const char* app = "de.openms.fastag";   // the desktop app's identifier (tauri.conf.json)
#ifdef _WIN32
    const fs::path base = envPath("LOCALAPPDATA");
    if (base.empty()) { if (why) *why = "LOCALAPPDATA is not set"; return fs::path(); }
    return base / app / "taxdb";
#elif defined(__APPLE__)
    const fs::path home = envPath("HOME");
    if (home.empty()) { if (why) *why = "HOME is not set"; return fs::path(); }
    return home / "Library" / "Caches" / app / "taxdb";
#else
    fs::path base = envPath("XDG_CACHE_HOME");
    if (base.empty() || !base.is_absolute())
    {
      const fs::path home = envPath("HOME");
      if (home.empty()) { if (why) *why = "neither XDG_CACHE_HOME nor HOME is set"; return fs::path(); }
      base = home / ".cache";
    }
    return base / app / "taxdb";
#endif
  }

  bool TaxIndex::useCached_(const std::filesystem::path& file, const std::string& sha, const uint8_t* ftz_header,
                            uint64_t bytes, bool* stale)
  {
    *stale = false;
    OpenedFile f;
    openChecked(file, f);
    if (!f.ok() && !f.bad) return false;                 // not there
    if (f.bad || f.size != bytes) { *stale = true; return false; }
    const std::string stamp = f.stamp;
    const bool stamped = readStamp(file) == stamp;      // the stamp of THIS descriptor
    std::string e;
    if (!mapOpened_(f.release(), file.string(), &e)) { *stale = true; reset_(); return false; }
    if (std::memcmp(image_ + 8, ftz_header + 8, 32) != 0) { *stale = true; reset_(); return false; }
    if (!stamped)
    {
      // Unverified (no stamp, or another file than the stamp describes):
      // hash it before first use.
      if (hashOf(image_, image_len_) != sha) { *stale = true; reset_(); return false; }
      writeStamp(file, stamp);
    }
    packed_sha256_ = sha;
    cache_path_ = file.string();
    return true;
  }

  bool TaxIndex::loadPacked_(const std::string& path, std::string* err)
  {
    auto fail = [&](const std::string& why) { reset_(); if (err) *err = why; return false; };
    ReadMap m;
    if (!m.open(fs::path(path))) return fail("cannot open " + path);
    Ftz z;
    std::string e;
    if (!parseFtz(m, z, e)) return fail(e);

    // The image, decoded and verified at most once per load.
    std::unique_ptr<uint64_t[]> buf;
    auto decoded = [&]() -> bool {
      if (buf) return true;
      buf.reset(new (std::nothrow) uint64_t[(z.L.end + 7) / 8]);
      if (!buf) { e = "out of memory for the " + std::to_string(z.L.end) + "-byte index image"; return false; }
      uint8_t* img = reinterpret_cast<uint8_t*>(buf.get());
      std::memset(img + z.L.end, 0, (z.L.end + 7) / 8 * 8 - z.L.end);
      if (!decodeFtz(z, img, e)) { buf.reset(); return false; }
      return true;
    };

    std::string why;
    const fs::path dir = use_cache_ ? packedCacheDir(&why) : fs::path();
    if (!use_cache_) why.clear();
    if (!dir.empty() && privateDir(dir, why))
    {
      const auto t0 = std::chrono::steady_clock::now();
      const fs::path file = dir / ("tax_k7-" + z.sha + ".taxdb");
      bool stale = false;
      if (useCached_(file, z.sha, z.h, z.L.end, &stale))
      {
        load_note_ = "taxonomy index: " + path + " unpacked in the cache, " + file.string();
        return true;
      }
      FileLock lock(dir / ("tax_k7-" + z.sha + ".lock"));
      const auto deadline = t0 + std::chrono::duration<double>(cacheWait());
      for (;;)
      {
        const FileLock::State st = lock.tryLock();
        if (st == FileLock::HELD) break;
        if (st == FileLock::UNAVAILABLE) { why = "no file lock in " + dir.string(); break; }
        // Another run holds the lock: it is unpacking. Its file may be there.
        if (useCached_(file, z.sha, z.h, z.L.end, &stale))
        {
          load_note_ = "taxonomy index: " + path + " unpacked in the cache by another run, " + file.string();
          return true;
        }
        if (std::chrono::steady_clock::now() > deadline)
        {
          char secs[32];
          std::snprintf(secs, sizeof secs, "%.0f", cacheWait());
          why = std::string("another run's unpack into ") + dir.string() + " did not finish in " + secs + " s";
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
      }
      if (lock.held)
      {
        // It may have been unpacked while this run waited.
        if (useCached_(file, z.sha, z.h, z.L.end, &stale))
        {
          load_note_ = "taxonomy index: " + path + " unpacked in the cache by another run, " + file.string();
          return true;
        }
        std::error_code ec;
        if (stale) { fs::remove(file, ec); fs::remove(stampPath(file), ec); }
        if (!decoded()) return fail(e);
        const uint8_t* img = reinterpret_cast<const uint8_t*>(buf.get());
        const fs::path tmp = tempBeside(file, "tmp");
        bool created = false, ok = false;
        if (writeDurable(tmp, img, static_cast<size_t>(z.L.end), created, why))
        {
          // The file as written must be the verified bytes.
          bool same = false;
          {
            ReadMap back;
            same = back.open(tmp) && back.n == z.L.end && std::memcmp(back.p, img, back.n) == 0;
          }
          if (!same) why = "the unpacked " + tmp.string() + " does not read back as written";
          else if (!replaceFile(tmp, file)) why = "cannot rename into " + file.string();
          else
          {
            created = false;   // it is the cache file now
            OpenedFile f;
            openChecked(file, f);
            if (f.ok() && !f.bad) { writeStamp(file, f.stamp); ok = true; }   // verified above
            else why = "cannot reopen " + file.string();
          }
        }
        if (created) fs::remove(tmp, ec);   // only this run's own temp file
        if (ok && useCached_(file, z.sha, z.h, z.L.end, &stale))
        {
          cleanCache(dir, z.sha);
          char secs[32];
          std::snprintf(secs, sizeof secs, "%.1f", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
          load_note_ = "taxonomy index: unpacked " + path + " into the cache, " + file.string() + " (" + secs
                       + " s, once; later runs map it)";
          return true;
        }
        if (ok) why = "cannot map the unpacked " + file.string();
      }
    }

    // ---- in memory: the verified image as anonymous memory -----------------
    if (!decoded()) return fail(e);
    heap_ = std::move(buf);
    image_ = reinterpret_cast<const uint8_t*>(heap_.get());
    image_len_ = z.L.end;
    if (!bindImage_(err)) return false;   // the same checks as a mapped .taxdb
    packed_sha256_ = z.sha;
    if (use_cache_)
      load_note_ = "taxonomy index: no cache for " + path + " (" + (why.empty() ? "unknown reason" : why)
                   + "); decoded in memory, 1.1 GB per run (set FASTAG_TAXDB_CACHE to a private, writable folder)";
    return true;
  }
}
