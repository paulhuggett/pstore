//===- lib/exchange/import_uuid.cpp ---------------------------------------===//
//*  _                            _                 _     _  *
//* (_)_ __ ___  _ __   ___  _ __| |_   _   _ _   _(_) __| | *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | | | | | | | |/ _` | *
//* | | | | | | | |_) | (_) | |  | |_  | |_| | |_| | | (_| | *
//* |_|_| |_| |_| .__/ \___/|_|   \__|  \__,_|\__,_|_|\__,_| *
//*             |_|                                          *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/exchange/import_uuid.hpp"
#include "pstore/exchange/import_error.hpp"

namespace pstore::exchange::import_ns {

  std::error_code uuid_rule::string_value (parse_stack * const stack, std::u8string_view v) {
    if (std::optional<uuid> const value = uuid::from_string (as_string_view (v))) {
      *v_ = *value;
      return this->pop (stack);
    }
    return error::bad_uuid;
  }

  gsl::czstring uuid_rule::name () const noexcept {
    return "uuid";
  }

} // end namespace pstore::exchange::import_ns
