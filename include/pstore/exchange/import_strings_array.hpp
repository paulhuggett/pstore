//===- include/pstore/exchange/import_strings_array.hpp ---*- mode: C++ -*-===//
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
#ifndef PSTORE_EXCHANGE_IMPORT_STRINGS_ARRAY_HPP
#define PSTORE_EXCHANGE_IMPORT_STRINGS_ARRAY_HPP

#include "pstore/exchange/import_rule.hpp"
#include "pstore/exchange/import_strings.hpp"

namespace pstore::exchange::import_ns {

  /// A rule which parses an array of strings, adding each of them to a string_mapping.
  class strings_array final : public rule {
  public:
    using value_type = string_mapping;

    strings_array (not_null<context *> ctxt, not_null<transaction_base *> transaction,
                   not_null<string_mapping *> strings) noexcept;

    gsl::czstring name () const noexcept override;
    std::error_code begin_array (parse_stack * stack) override;
    std::error_code string_value (parse_stack * stack, std::u8string_view str) override;
    std::error_code end_array (parse_stack * stack) override;

  private:
    not_null<transaction_base *> transaction_;
    not_null<string_mapping *> strings_;
    /// True once the array has started: a nested array is an error.
    bool started_ = false;
  };

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_STRINGS_ARRAY_HPP
