//===- include/pstore/exchange/import_error.hpp -----------*- mode: C++ -*-===//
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
/// \file import_error.hpp
/// \brief  Declares the errors that can be issued by the exchange import library.
#ifndef PSTORE_EXCHANGE_IMPORT_ERROR_HPP
#define PSTORE_EXCHANGE_IMPORT_ERROR_HPP

#include <system_error>

namespace pstore::exchange::import_ns {

  /// The errors which are specific to pstore's import grammar. Errors in the structure of the
  /// input (an unexpected value, an unrecognized or missing object property, an unknown
  /// enumerator) are reported by peejay's rules as peejay::rules::error values.
  enum class error : int {
    none,

    alignment_must_be_power_of_2,
    alignment_is_too_great,
    duplicate_name,
    no_such_name,
    no_such_compilation,
    no_such_fragment,

    unknown_transaction_object_key,

    bad_digest,
    bad_base64_data,
    bad_uuid,
    unknown_section_name,
    internal_fixup_target_not_found,
    index_out_of_range,
    debug_line_header_digest_not_found,

    exception_thrown,
  };


  class error_category final : public std::error_category {
  public:
    error_category () noexcept;
    char const * name () const noexcept override;
    std::string message (int error) const override;
  };

  std::error_category const & get_import_error_category () noexcept;
  std::error_code make_error_code (error e) noexcept;

} // end namespace pstore::exchange::import_ns

namespace std {

  template <>
  struct is_error_code_enum<pstore::exchange::import_ns::error> : std::true_type {};

} // end namespace std

#endif // PSTORE_EXCHANGE_IMPORT_ERROR_HPP
