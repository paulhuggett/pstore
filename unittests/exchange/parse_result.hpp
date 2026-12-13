//===- unittests/exchange/parse_result.hpp ----------------*- mode: C++ -*-===//
//*                                                    _ _    *
//*  _ __   __ _ _ __ ___  ___   _ __ ___  ___ _   _| | |_  *
//* | '_ \ / _` | '__/ __|/ _ \ | '__/ _ \/ __| | | | | __| *
//* | |_) | (_| | |  \__ \  __/ | | |  __/\__ \ |_| | | |_  *
//* | .__/ \__,_|_|  |___/\___| |_|  \___||___/\__,_|_|\__| *
//* |_|                                                     *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#ifndef PSTORE_UNITTESTS_EXCHANGE_PARSE_RESULT_HPP
#define PSTORE_UNITTESTS_EXCHANGE_PARSE_RESULT_HPP

#include <string_view>
#include <system_error>
#include <utility>

#include "pstore/exchange/import_rule.hpp"

/// The outcome of parsing a complete input with an importer. An importer cannot be copied or
/// moved, so this records the parts which the tests check once parsing has finished.
class parse_result {
public:
  struct position {
    unsigned line = 0;
  };

  template <typename Importer>
  explicit parse_result (Importer const & p)
          : error_{p.last_error ()}
          , pos_{static_cast<unsigned> (p.input_pos ().line)} {}

  [[nodiscard]] bool has_error () const noexcept { return static_cast<bool> (error_); }
  [[nodiscard]] std::error_code const & last_error () const noexcept { return error_; }
  [[nodiscard]] position input_pos () const noexcept { return pos_; }

private:
  std::error_code error_;
  position pos_;
};

/// Parses \p src using an importer whose root rule is \p Rule.
///
/// \tparam Rule  The root rule.
/// \param ctxt  The import context.
/// \param src  The input to be parsed.
/// \param args  Arguments passed to the constructor of \p Rule (see importer).
/// \returns The outcome of the parse.
template <typename Rule, typename... Args>
parse_result parse_with (pstore::exchange::import_ns::context * const ctxt,
                         std::string_view const src, Args &&... args) {
  pstore::exchange::import_ns::importer<Rule> parser{ctxt, std::forward<Args> (args)...};
  parser.input (pstore::exchange::import_ns::as_u8_view (src)).eof ();
  return parse_result{parser};
}

#endif // PSTORE_UNITTESTS_EXCHANGE_PARSE_RESULT_HPP
