//===- unittests/core/test_branch_cache.cpp -------------------------------===//
//*  _                          _                      _           *
//* | |__  _ __ __ _ _ __   ___| |__     ___ __ _  ___| |__   ___  *
//* | '_ \| '__/ _` | '_ \ / __| '_ \   / __/ _` |/ __| '_ \ / _ \ *
//* | |_) | | | (_| | | | | (__| | | | | (_| (_| | (__| | | |  __/ *
//* |_.__/|_|  \__,_|_| |_|\___|_| |_|  \___\__,_|\___|_| |_|\___| *
//*                                                                *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/core/branch_cache.hpp"

#include <gtest/gtest.h>

using pstore::address;
using pstore::index::details::branch_cache;

namespace {

  constexpr auto overhead = branch_cache::entry_overhead;

  // Entries are told apart by their depth field; the branch pointer is never dereferenced.
  branch_cache::entry make_entry (std::uint16_t const id) {
    return {nullptr, id, 0U};
  }

  std::optional<std::uint16_t> find_id (branch_cache & cache, std::uint64_t const addr) {
    if (auto const e = cache.find (address{addr})) {
      return e->depth;
    }
    return std::nullopt;
  }

} // end anonymous namespace

TEST (BranchCache, FindInEmpty) {
  branch_cache cache;
  EXPECT_FALSE (cache.find (address{8}).has_value ());
  EXPECT_EQ (cache.stats ().misses, 1U);
  EXPECT_EQ (cache.size (), 0U);
}

TEST (BranchCache, InsertThenFind) {
  branch_cache cache;
  cache.insert (address{8}, make_entry (1U), 100U);
  EXPECT_EQ (find_id (cache, 8U), std::optional<std::uint16_t>{1U});
  EXPECT_FALSE (find_id (cache, 16U).has_value ());
  EXPECT_EQ (cache.size (), 1U);
  EXPECT_EQ (cache.size_bytes (), 100U + overhead);
  auto const stats = cache.stats ();
  EXPECT_EQ (stats.hits, 1U);
  EXPECT_EQ (stats.misses, 1U);
  EXPECT_EQ (stats.insertions, 1U);
}

TEST (BranchCache, ReplaceExisting) {
  branch_cache cache;
  cache.insert (address{8}, make_entry (1U), 100U);
  cache.insert (address{8}, make_entry (2U), 200U);
  EXPECT_EQ (find_id (cache, 8U), std::optional<std::uint16_t>{2U});
  EXPECT_EQ (cache.size (), 1U);
  EXPECT_EQ (cache.size_bytes (), 200U + overhead);
}

TEST (BranchCache, EvictsLeastRecentlyUsed) {
  branch_cache cache{2U * (100U + overhead)};
  cache.insert (address{8}, make_entry (1U), 100U);
  cache.insert (address{16}, make_entry (2U), 100U);
  // Touch the first entry so that the second is the least recently used.
  EXPECT_TRUE (find_id (cache, 8U).has_value ());
  cache.insert (address{24}, make_entry (3U), 100U);

  EXPECT_TRUE (find_id (cache, 8U).has_value ());
  EXPECT_FALSE (find_id (cache, 16U).has_value ());
  EXPECT_TRUE (find_id (cache, 24U).has_value ());
  EXPECT_EQ (cache.stats ().evictions, 1U);
  EXPECT_LE (cache.size_bytes (), cache.capacity ());
}

TEST (BranchCache, OversizedEntryIsNotStored) {
  branch_cache cache{100U};
  cache.insert (address{8}, make_entry (1U), 100U); // 100 + overhead > 100
  EXPECT_EQ (cache.size (), 0U);
  EXPECT_EQ (cache.size_bytes (), 0U);
}

TEST (BranchCache, OversizedReplacementRemovesOldEntry) {
  branch_cache cache{200U + overhead};
  cache.insert (address{8}, make_entry (1U), 100U);
  cache.insert (address{8}, make_entry (2U), 300U);
  EXPECT_FALSE (find_id (cache, 8U).has_value ());
  EXPECT_EQ (cache.size_bytes (), 0U);
}

TEST (BranchCache, EraseFrom) {
  branch_cache cache;
  cache.insert (address{8}, make_entry (1U), 10U);
  cache.insert (address{16}, make_entry (2U), 10U);
  cache.insert (address{24}, make_entry (3U), 10U);
  cache.erase_from (address{16});
  EXPECT_TRUE (find_id (cache, 8U).has_value ());
  EXPECT_FALSE (find_id (cache, 16U).has_value ());
  EXPECT_FALSE (find_id (cache, 24U).has_value ());
  EXPECT_EQ (cache.size_bytes (), 10U + overhead);
}

TEST (BranchCache, ShrinkingCapacityEvicts) {
  branch_cache cache;
  cache.insert (address{8}, make_entry (1U), 10U);
  cache.insert (address{16}, make_entry (2U), 10U);
  cache.set_capacity (10U + overhead);
  EXPECT_EQ (cache.size (), 1U);
  EXPECT_TRUE (find_id (cache, 16U).has_value ()); // The most recently inserted survives.
}

TEST (BranchCache, ZeroCapacityDisablesCaching) {
  branch_cache cache;
  cache.set_capacity (0U);
  cache.insert (address{8}, make_entry (1U), 10U);
  EXPECT_EQ (cache.size (), 0U);
}

TEST (BranchCache, Clear) {
  branch_cache cache;
  cache.insert (address{8}, make_entry (1U), 10U);
  cache.clear ();
  EXPECT_EQ (cache.size (), 0U);
  EXPECT_EQ (cache.size_bytes (), 0U);
}
