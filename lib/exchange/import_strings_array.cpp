//===- lib/exchange/import_strings_array.cpp ------------------------------===//
//*  _                            _         _        _                  *
//* (_)_ __ ___  _ __   ___  _ __| |_   ___| |_ _ __(_)_ __   __ _ ___  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| / __| __| '__| | '_ \ / _` / __| *
//* | | | | | | | |_) | (_) | |  | |_  \__ \ |_| |  | | | | | (_| \__ \ *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |___/\__|_|  |_|_| |_|\__, |___/ *
//*             |_|                                          |___/      *
//*                              *
//*   __ _ _ __ _ __ __ _ _   _  *
//*  / _` | '__| '__/ _` | | | | *
//* | (_| | |  | | | (_| | |_| | *
//*  \__,_|_|  |_|  \__,_|\__, | *
//*                       |___/  *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/exchange/import_strings_array.hpp"

namespace pstore::exchange::import_ns {

  // (ctor)
  strings_array::strings_array (not_null<context *> const,
                                not_null<transaction_base *> const transaction,
                                not_null<string_mapping *> const strings) noexcept
          : transaction_{transaction}
          , strings_{strings} {}

  gsl::czstring strings_array::name () const noexcept {
    return "strings array";
  }

  std::error_code strings_array::begin_array (parse_stack * const stack) {
    if (started_) {
      return rule::begin_array (stack);
    }
    started_ = true;
    return {};
  }

  std::error_code strings_array::string_value (parse_stack * const, std::u8string_view str) {
    return strings_->add_string (transaction_.get (), str);
  }

  std::error_code strings_array::end_array (parse_stack * const stack) {
    strings_->flush (transaction_);
    return this->pop (stack);
  }

} // end namespace pstore::exchange::import_ns
