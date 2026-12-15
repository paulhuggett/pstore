//===- include/pstore/support/bit_count.hpp ---------------*- mode: C++ -*-===//
//*  _     _ _                           _    *
//* | |__ (_) |_    ___ ___  _   _ _ __ | |_  *
//* | '_ \| | __|  / __/ _ \| | | | '_ \| __| *
//* | |_) | | |_  | (_| (_) | |_| | | | | |_  *
//* |_.__/|_|\__|  \___\___/ \__,_|_| |_|\__| *
//*                                           *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file bit_count.hpp
/// \brief Implements portable functions for bit twiddling operations including counting leading and
/// trailing zero bits as well as population count.

#ifndef PSTORE_SUPPORT_BIT_COUNT_HPP
#define PSTORE_SUPPORT_BIT_COUNT_HPP

#include <bit>
#include <concepts>

#include "pstore/support/assert.hpp"
#include "pstore/support/uint128.hpp"

namespace pstore::bit_count {

  //*         _        *
  //*   ___  | |  ____ *
  //*  / __| | | |_  / *
  //* | (__  | |  / /  *
  //*  \___| |_| /___| *
  //*                  *
  ///@{
  /// Count the number of contiguous zero bits starting from the MSB.
  /// It is undefined behavior if x is 0.
  template <std::unsigned_integral T>
  constexpr unsigned clz (T const x) noexcept {
    PSTORE_ASSERT (x != 0U);
    return static_cast<unsigned> (std::countl_zero (x));
  }
  constexpr unsigned clz (uint128 const x) noexcept {
    return x.high () != 0U ? clz (x.high ()) : 64U + clz (x.low ());
  }
  ///@}

  //*         _          *
  //*   ___  | |_   ____ *
  //*  / __| | __| |_  / *
  //* | (__  | |_   / /  *
  //*  \___|  \__| /___| *
  //*                    *
  ///@{
  /// Count the number of contiguous zero bits starting from the LSB.
  /// It is undefined behavior if x is 0.
  template <std::unsigned_integral T>
  constexpr unsigned ctz (T const x) noexcept {
    PSTORE_ASSERT (x != 0U);
    return static_cast<unsigned> (std::countr_zero (x));
  }
  constexpr unsigned ctz (uint128 const x) noexcept {
    PSTORE_ASSERT (x != 0U);
    return x.low () == 0U ? 64U + ctz (x.high ()) : ctz (x.low ());
  }
  ///@}

  //*                                           _    *
  //*  _ __   ___  _ __     ___  ___  _  _ _ _ | |_  *
  //* | '_ \ / _ \| '_ \   / __|/ _ \| || | ' \|  _| *
  //* | .__/ \___/| .__/   \__|\___/ \_,_|_||_|\__| *
  //* |_|         |_|                               *
  ///@{
  /// Count the number of set bits in a value.
  template <std::unsigned_integral T>
  constexpr unsigned pop_count (T const x) noexcept {
    return static_cast<unsigned> (std::popcount (x));
  }
  constexpr unsigned pop_count (uint128 const x) noexcept {
    return pop_count (x.high ()) + pop_count (x.low ());
  }
  ///@}

} // namespace pstore::bit_count

#endif // PSTORE_SUPPORT_BIT_COUNT_HPP
