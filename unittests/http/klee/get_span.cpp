//===- unittests/http/klee/get_span.cpp -----------------------------------===//
//*             _                            *
//*   __ _  ___| |_   ___ _ __   __ _ _ __   *
//*  / _` |/ _ \ __| / __| '_ \ / _` | '_ \  *
//* | (_| |  __/ |_  \__ \ |_) | (_| | | | | *
//*  \__, |\___|\__| |___/ .__/ \__,_|_| |_| *
//*  |___/               |_|                 *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

#include <klee/klee.h>

#include "pstore/http/buffered_reader.hpp"

using IO = int;
using byte_span = pstore::gsl::span<std::uint8_t>;

namespace {

  constexpr auto max_size = std::size_t{5};

  /// KLEE cannot allocate memory whose size is symbolic: it picks a single value for the size
  /// and abandons the remaining paths ("concretized symbolic size"). This function forks a path
  /// for each of the possible values of \p v so that every allocation has a concrete size.
  std::size_t concretize (std::size_t const v) {
    for (auto ctr = std::size_t{0}; ctr < max_size - 1U; ++ctr) {
      if (v == ctr) {
        return ctr;
      }
    }
    return max_size - 1U;
  }

} // end anonymous namespace

int main (int argc, char * argv[]) {

  auto refill = [] (IO io, byte_span const & sp) {
    std::memset (sp.data (), 0, sp.size ());
    return pstore::error_or_n<IO, byte_span::iterator>{std::in_place, io, sp.end ()};
  };

  std::size_t buffer_size;
  klee_make_symbolic (&buffer_size, sizeof (buffer_size), "buffer_size");
  std::size_t requested_size;
  klee_make_symbolic (&requested_size, sizeof (requested_size), "requested_size");

  klee_assume (buffer_size < max_size);
  klee_assume (requested_size < max_size);

  std::vector<std::uint8_t> v;
  v.resize (concretize (requested_size));

  auto io = IO{};
  auto br = pstore::http::make_buffered_reader<decltype (io)> (refill, concretize (buffer_size));
  br.get_span (io, pstore::gsl::make_span (v));
}
