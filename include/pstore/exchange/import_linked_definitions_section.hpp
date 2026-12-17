//===- include/pstore/exchange/import_linked_definitions_section.hpp *- mode: C++ -*-===//
//*  _                            _     _ _       _            _  *
//* (_)_ __ ___  _ __   ___  _ __| |_  | (_)_ __ | | _____  __| | *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | | | '_ \| |/ / _ \/ _` | *
//* | | | | | | | |_) | (_) | |  | |_  | | | | | |   <  __/ (_| | *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |_|_|_| |_|_|\_\___|\__,_| *
//*             |_|                                               *
//*      _       __ _       _ _   _                  *
//*   __| | ___ / _(_)_ __ (_) |_(_) ___  _ __  ___  *
//*  / _` |/ _ \ |_| | '_ \| | __| |/ _ \| '_ \/ __| *
//* | (_| |  __/  _| | | | | | |_| | (_) | | | \__ \ *
//*  \__,_|\___|_| |_|_| |_|_|\__|_|\___/|_| |_|___/ *
//*                                                  *
//*                _   _              *
//*  ___  ___  ___| |_(_) ___  _ __   *
//* / __|/ _ \/ __| __| |/ _ \| '_ \  *
//* \__ \  __/ (__| |_| | (_) | | | | *
//* |___/\___|\___|\__|_|\___/|_| |_| *
//*                                   *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#ifndef PSTORE_EXCHANGE_IMPORT_LINKED_DEFINITIONS_SECTION_HPP
#define PSTORE_EXCHANGE_IMPORT_LINKED_DEFINITIONS_SECTION_HPP

#include <vector>

#include "pstore/exchange/import_rule.hpp"
#include "pstore/mcrepo/linked_definitions_section.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: linked definition
  /// A rule which parses a member of a linked-definitions section.
  class linked_definition final : public object_rule<2, 0, digest_rule> {
  public:
    using value_type = repo::linked_definitions::value_type;

    explicit linked_definition (not_null<value_type *> const value)
            : object_rule{{u8"compilation", &value->compilation}, {u8"index", &value->index}}
            , value_{value} {}

    gsl::czstring name () const noexcept override { return "linked definition"; }
    std::error_code end_object (parse_stack * const stack) override {
      // The address of the definition is patched once the compilation has been imported.
      value_->pointer = typed_address<repo::definition>::make (value_->index);
      return object_rule::end_object (stack);
    }

  private:
    not_null<value_type *> value_;
  };

  //-MARK: linked definitions section
  using linked_definitions_container = std::vector<repo::linked_definitions::value_type>;
  /// A rule which parses a linked-definitions section: an array of linked definitions.
  using linked_definitions_rule = array_rule<linked_definitions_container, linked_definition>;

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_LINKED_DEFINITIONS_SECTION_HPP
