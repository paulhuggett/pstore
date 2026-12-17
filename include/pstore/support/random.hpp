//===- include/pstore/support/random.hpp ------------------*- mode: C++ -*-===//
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
/// \file random.hpp

#ifndef PSTORE_SUPPORT_RANDOM_HPP
#define PSTORE_SUPPORT_RANDOM_HPP

#include <limits>
#include <random>

#include "pstore/support/assert.hpp"

namespace pstore {

  /// A source of uniformly distributed pseudo-random integers. The sequence is predictable
  /// to anyone who can observe enough of it, so it must not be used where values need to be
  /// unguessable.
  ///
  /// \tparam Ty  The type of the values produced. One of the integer types permitted by
  ///   std::uniform_int_distribution.
  template <typename Ty>
  class random_generator {
  public:
    random_generator ()
            : generator_ (device_ ()) {}

    /// \param max  The exclusive upper bound of the result. Must be greater than 0.
    /// \returns A value in the range [0, max).
    Ty get (Ty const max) {
      PSTORE_ASSERT (max > Ty{0});
      return std::uniform_int_distribution<Ty>{Ty{0}, static_cast<Ty> (max - 1)}(generator_);
    }
    /// \returns A value in the range [0, std::numeric_limits<Ty>::max()].
    Ty get () { return distribution_ (generator_); }

  private:
    std::random_device device_;
    std::mt19937_64 generator_;
    std::uniform_int_distribution<Ty> distribution_;
  };

} // namespace pstore

#endif // PSTORE_SUPPORT_RANDOM_HPP
