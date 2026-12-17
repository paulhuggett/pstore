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

#include <cstdint>
#include <memory>

#include "pstore/exchange/import_rule.hpp"
#include "pstore/mcrepo/linked_definitions_section.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: linked definition
  /// A rule which parses a member of a linked-definitions section.
  class linked_definition final : public object_rule<2, 0, digest_string_rule> {
  public:
    using value_type = repo::linked_definitions::value_type;

    linked_definition (not_null<context *> const ctxt, not_null<value_type *> const value)
            : object_rule{{u8"compilation", &compilation_}, {u8"index", &index_}}
            , ctxt_{ctxt}
            , value_{value} {}

    gsl::czstring name () const noexcept override { return "linked definition"; }
    std::error_code end_object (parse_stack * const stack) noexcept override {
      // Copy the values that we need: the base class pops this rule if the object is complete.
      auto * const ctxt = ctxt_.get ();
      auto * const value = value_.get ();
      auto const compilation_digest = compilation_;
      auto const index = index_;
      if (std::error_code const erc = object_rule::end_object (stack)) {
        return erc;
      }
      return ctxt->call_noexcept ([value, &compilation_digest, index] () -> std::error_code {
        auto const compilation = decode_digest (compilation_digest);
        if (!compilation) {
          return error::bad_digest;
        }
        // The address of the definition is patched once the compilation has been imported.
        *value = value_type (*compilation, index, typed_address<repo::definition>::make (index));
        return {};
      });
    }

  private:
    not_null<context *> ctxt_;
    not_null<value_type *> value_;

    digest_string compilation_;
    std::uint32_t index_ = 0U;
  };


  //-MARK: linked definitions section
  /// A rule which parses a linked-definitions section: an array of linked definitions.
  ///
  /// This is peejay's homogeneous_array_rule<> with the addition of the creation dispatcher
  /// for the section, which is written to \p OutputIterator at the end of the array.
  template <typename OutputIterator>
  class linked_definitions_section final : public rule {
  public:
    using value_type = linked_definitions_container;
    using children = rule_list<linked_definition>;

    linked_definitions_section (not_null<context *> const ctxt,
                                not_null<linked_definitions_container *> const ld,
                                not_null<OutputIterator *> const out) noexcept
            : ctxt_{ctxt}
            , ld_{ld}
            , out_{out} {}

    gsl::czstring name () const noexcept override { return "linked definitions section"; }

    std::error_code begin_array (parse_stack * const) override {
      ld_->clear ();
      return {};
    }
    std::error_code element (parse_stack * const stack) override {
      auto const erc = this->push<linked_definition> (this, stack, ctxt_, &ld_->emplace_back ());
      if (erc) {
        ld_->pop_back ();
      }
      return erc;
    }
    void abandon (bool const child_active) noexcept override {
      // Remove the element whose value was being parsed.
      if (child_active) {
        ld_->pop_back ();
      }
    }
    std::error_code end_array (parse_stack * const stack) override {
      auto const * const data = ld_->data ();
      *out_ = std::make_unique<repo::linked_definitions_creation_dispatcher> (
        data, data + ld_->size ());
      return this->pop (stack);
    }

  private:
    not_null<context *> ctxt_;
    not_null<linked_definitions_container *> ld_;
    not_null<OutputIterator *> out_;
  };

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_LINKED_DEFINITIONS_SECTION_HPP
