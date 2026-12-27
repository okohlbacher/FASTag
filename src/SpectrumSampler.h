// Deterministic random subsampling of spectra.
//
// For a taxon call (and quick previews) a run of hundreds of thousands of
// spectra does not need every spectrum: a uniformly random subset gives the
// same lowest-common-ancestor at a fraction of the cost, and repeated draws
// with different seeds give a bootstrap distribution over the call. Selection
// is seeded so a run is exactly reproducible, and the mask is indexed by the
// spectrum's global position so downstream output order is unaffected.
//
// Copyright (c) 2026 Oliver Kohlbacher and contributors
// SPDX-License-Identifier: BSD-3-Clause
// $Maintainer: Oliver Kohlbacher $
// $Authors: Oliver Kohlbacher $
#pragma once

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

namespace FASTag
{
  /// A mask over [0, n_total): mask[i] is 1 iff spectrum i is selected, else 0.
  using SampleMask = std::vector<char>;

  /**
    @brief Selects a given number of spectrum indices uniformly at random, reproducibly.

    Select @p n_want of @p n_total indices uniformly at random without
    replacement, deterministically from @p seed. n_want >= n_total selects
    everything; n_want == 0 selects nothing.

    Partial Fisher-Yates: shuffle only the first n_want positions of an index
    array, so it is O(n_total) time and memory and draws a uniform subset (each
    n_want-subset equally likely). mt19937 keeps the draw identical across
    platforms for a given seed.

    @param[in] n_total Number of spectra to select from.
    @param[in] n_want Number of spectra to select.
    @param[in] seed Seed of the mt19937 generator.
    @return A mask of length n_total with exactly min(n_want, n_total) entries set to 1.
  */
  inline SampleMask sampleByCount(size_t n_total, size_t n_want, uint32_t seed)
  {
    SampleMask mask(n_total, 0);
    if (n_total == 0 || n_want == 0) return mask;
    if (n_want >= n_total) { std::fill(mask.begin(), mask.end(), char(1)); return mask; }

    std::vector<size_t> idx(n_total);
    std::iota(idx.begin(), idx.end(), size_t(0));
    std::mt19937 rng(seed);
    for (size_t i = 0; i < n_want; ++i)
    {
      std::uniform_int_distribution<size_t> pick(i, n_total - 1);
      std::swap(idx[i], idx[pick(rng)]);
      mask[idx[i]] = 1;
    }
    return mask;
  }

  /**
    @brief Selects a fraction of spectrum indices uniformly at random, reproducibly.

    Select a @p fraction (0..1] of @p n_total indices, rounding to nearest,
    at least one when fraction > 0 and n_total > 0. fraction <= 0 selects
    nothing; fraction >= 1 selects everything.

    @param[in] n_total Number of spectra to select from.
    @param[in] fraction Fraction of spectra to select.
    @param[in] seed Seed of the mt19937 generator (see sampleByCount()).
    @return A mask of length n_total, 1 for selected indices.
  */
  inline SampleMask sampleByFraction(size_t n_total, double fraction, uint32_t seed)
  {
    if (fraction <= 0.0 || n_total == 0) return SampleMask(n_total, 0);
    if (fraction >= 1.0) return SampleMask(n_total, char(1));
    size_t n_want = static_cast<size_t>(fraction * static_cast<double>(n_total) + 0.5);
    if (n_want == 0) n_want = 1;
    return sampleByCount(n_total, n_want, seed);
  }
}
