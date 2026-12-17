//===- unittests/support/test_random.cpp ----------------------------------===//
//*                      _                  *
//*  _ __ __ _ _ __   __| | ___  _ __ ___   *
//* | '__/ _` | '_ \ / _` |/ _ \| '_ ` _ \  *
//* | | | (_| | | | | (_| | (_) | | | | | | *
//* |_|  \__,_|_| |_|\__,_|\___/|_| |_| |_| *
//*                                         *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/support/random.hpp"

#include <array>
#include <limits>

// 3rd party includes
#include <gmock/gmock.h>

TEST (Random, GetWithBoundCoversWholeRange) {
  pstore::random_generator<unsigned> rng;
  constexpr auto max = 3U;
  std::array<bool, max> seen{};
  for (auto ctr = 0; ctr < 1000; ++ctr) {
    auto const v = rng.get (max);
    ASSERT_LT (v, max);
    seen[v] = true;
  }
  // The chance of a value in [0,3) not appearing in 1000 draws is negligible.
  EXPECT_THAT (seen, testing::Each (true));
}

TEST (Random, GetWithBoundOfOneIsAlwaysZero) {
  pstore::random_generator<unsigned> rng;
  for (auto ctr = 0; ctr < 100; ++ctr) {
    EXPECT_EQ (rng.get (1U), 0U);
  }
}

TEST (Random, GetWithoutBoundCanReturnMax) {
  // get() must be able to return every value of the type, including its maximum. Use a
  // small type so that the maximum turns up quickly: the chance of 65535 not appearing in
  // 4,000,000 draws is about e^-61.
  pstore::random_generator<unsigned short> rng;
  constexpr auto max = std::numeric_limits<unsigned short>::max ();
  auto found = false;
  for (auto ctr = 0; ctr < 4'000'000 && !found; ++ctr) {
    found = rng.get () == max;
  }
  EXPECT_TRUE (found);
}
