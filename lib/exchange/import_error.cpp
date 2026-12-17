//===- lib/exchange/import_error.cpp --------------------------------------===//
//*  _                            _                               *
//* (_)_ __ ___  _ __   ___  _ __| |_    ___ _ __ _ __ ___  _ __  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __|  / _ \ '__| '__/ _ \| '__| *
//* | | | | | | | |_) | (_) | |  | |_  |  __/ |  | | | (_) | |    *
//* |_|_| |_| |_| .__/ \___/|_|   \__|  \___|_|  |_|  \___/|_|    *
//*             |_|                                               *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_error.cpp
/// \brief Implements the error type for the exchange import library.
#include "pstore/exchange/import_error.hpp"

#include <string>

namespace {

  std::error_category const & get_error_category () noexcept {
    static pstore::exchange::import_ns::error_category const cat;
    return cat;
  }

} // end anonymous namespace

namespace pstore::exchange::import_ns {

  error_category::error_category () noexcept = default;

  char const * error_category::name () const noexcept {
    return "pstore import category";
  }

  std::string error_category::message (int const err) const {
    auto const * result = "unknown import error_category error";
    switch (static_cast<error> (err)) {
    case error::none: result = "none"; break;

    case error::alignment_must_be_power_of_2: result = "alignment must be a power of 2"; break;
    case error::alignment_is_too_great:
      result = "alignment value is too large to be represented";
      break;
    case error::duplicate_name: result = "duplicate name"; break;
    case error::no_such_name: result = "no such name"; break;
    case error::no_such_compilation: result = "no such compilation"; break;
    case error::no_such_fragment: result = "no such fragment"; break;

    case error::unknown_transaction_object_key:
      result = "unrecognized transaction object key";
      break;

    case error::bad_digest: result = "bad digest"; break;
    case error::bad_base64_data: result = "bad Base64 data"; break;
    case error::bad_uuid: result = "bad UUID"; break;
    case error::unknown_section_name: result = "unknown section name"; break;
    case error::internal_fixup_target_not_found:
      result = "the target section of a fragment's internal fixup was not present";
      break;
    case error::index_out_of_range: result = "index out of range"; break;
    case error::debug_line_header_digest_not_found:
      result = "debug line header digest was not found";
      break;

    case error::exception_thrown: result = "an exception was thrown"; break;
    }
    return result;
  }

  std::error_code make_error_code (error const e) noexcept {
    static_assert (std::is_same_v<std::underlying_type_t<error>, int>,
                   "The underlying type of import error must be int");
    return {static_cast<int> (e), get_error_category ()};
  }

} // end namespace pstore::exchange::import_ns
