//===- lib/exchange/import_debug_line_header.cpp --------------------------===//
//*  _                            _         _      _                  *
//* (_)_ __ ___  _ __   ___  _ __| |_    __| | ___| |__  _   _  __ _  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __|  / _` |/ _ \ '_ \| | | |/ _` | *
//* | | | | | | | |_) | (_) | |  | |_  | (_| |  __/ |_) | |_| | (_| | *
//* |_|_| |_| |_| .__/ \___/|_|   \__|  \__,_|\___|_.__/ \__,_|\__, | *
//*             |_|                                            |___/  *
//*  _ _              _                    _            *
//* | (_)_ __   ___  | |__   ___  __ _  __| | ___ _ __  *
//* | | | '_ \ / _ \ | '_ \ / _ \/ _` |/ _` |/ _ \ '__| *
//* | | | | | |  __/ | | | |  __/ (_| | (_| |  __/ |    *
//* |_|_|_| |_|\___| |_| |_|\___|\__,_|\__,_|\___|_|    *
//*                                                     *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/exchange/import_debug_line_header.hpp"

namespace pstore::exchange::import_ns {

  // (ctor)
  debug_line_index::debug_line_index (not_null<context *> const,
                                      not_null<transaction_base *> const transaction) noexcept
          : transaction_{transaction} {}

  gsl::czstring debug_line_index::name () const noexcept {
    return "debug line index";
  }

  std::error_code debug_line_index::begin_object (parse_stack * const stack) {
    if (started_) {
      return rule::begin_object (stack);
    }
    started_ = true;
    return {};
  }

  std::error_code debug_line_index::string_value (parse_stack * const, std::u8string_view s) {
    // Decode the received string to get the raw binary.
    std::vector<std::uint8_t> data;
    if (!from_base64 (std::begin (s), std::end (s), std::back_inserter (data))) {
      return error::bad_base64_data;
    }

    // Create space for this data in the store.
    std::shared_ptr<std::uint8_t> out;
    typed_address<std::uint8_t> where;
    std::tie (out, where) = transaction_->template alloc_rw<std::uint8_t> (data.size ());

    // Copy the data to the store.
    std::copy (std::begin (data), std::end (data), out.get ());

    // Add an index entry for this data.
    auto const index = index::get_index<trailer::indices::debug_line_header> (transaction_->db ());
    index->insert (*transaction_,
                   std::make_pair (digest_, extent<std::uint8_t>{where, data.size ()}));
    return {};
  }

  std::error_code debug_line_index::key (parse_stack * const, std::u8string_view s) {
    if (std::optional<uint128> const digest = uint128::from_hex_string (as_string_view (s))) {
      digest_ = *digest;
      return {};
    }
    return error::bad_digest;
  }

  std::error_code debug_line_index::end_object (parse_stack * const stack) {
    return this->pop (stack);
  }

} // end namespace pstore::exchange::import_ns
