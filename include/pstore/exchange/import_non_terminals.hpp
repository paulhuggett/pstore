//===- include/pstore/exchange/import_non_terminals.hpp ---*- mode: C++ -*-===//
//*  _                            _                        *
//* (_)_ __ ___  _ __   ___  _ __| |_   _ __   ___  _ __   *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | '_ \ / _ \| '_ \  *
//* | | | | | | | |_) | (_) | |  | |_  | | | | (_) | | | | *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |_| |_|\___/|_| |_| *
//*             |_|                                        *
//*  _                      _             _      *
//* | |_ ___ _ __ _ __ ___ (_)_ __   __ _| |___  *
//* | __/ _ \ '__| '_ ` _ \| | '_ \ / _` | / __| *
//* | ||  __/ |  | | | | | | | | | | (_| | \__ \ *
//*  \__\___|_|  |_| |_| |_|_|_| |_|\__,_|_|___/ *
//*                                              *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_non_terminals.hpp
/// \brief Declares array_of: a rule which parses an array, pushing another rule for each of its
/// members.

#ifndef PSTORE_EXCHANGE_IMPORT_NON_TERMINALS_HPP
#define PSTORE_EXCHANGE_IMPORT_NON_TERMINALS_HPP

#include "pstore/exchange/import_rule.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: array of
  /// A rule which parses an array, pushing an instance of \p Element for each of its members.
  ///
  /// peejay's homogeneous_array_rule<> appends a default-constructed element to a container
  /// for each member of an array. The types into which pstore imports its arrays (definitions
  /// and fixups, for example) have no default constructor, and other arrays (transactions) are
  /// processed as they are read rather than stored. Here, each instance of \p Element is instead
  /// given \p Target, the object which describes where its result should go.
  ///
  /// \tparam Element  The rule which parses each member of the array. It is constructed from a
  ///   pointer to \p Target.
  /// \tparam Target  The object which is passed to each instance of \p Element.
  template <typename Element, typename Target>
  class array_of final : public rule {
  public:
    using value_type = Target;
    using children = rule_list<Element>;

    explicit constexpr array_of (not_null<Target *> const target) noexcept
            : target_{target} {}

    [[nodiscard]] gsl::czstring name () const noexcept override { return "array"; }

    std::error_code begin_array (parse_stack * const) override { return {}; }
    std::error_code element (parse_stack * const stack) override {
      return this->push<Element> (this, stack, target_.get ());
    }
    std::error_code end_array (parse_stack * const stack) override { return this->pop (stack); }

  private:
    not_null<Target *> target_;
  };

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_NON_TERMINALS_HPP
