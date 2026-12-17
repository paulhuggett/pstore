//===- include/pstore/exchange/import_generic_section.hpp -*- mode: C++ -*-===//
//*  _                            _                                _       *
//* (_)_ __ ___  _ __   ___  _ __| |_    __ _  ___ _ __   ___ _ __(_) ___  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __|  / _` |/ _ \ '_ \ / _ \ '__| |/ __| *
//* | | | | | | | |_) | (_) | |  | |_  | (_| |  __/ | | |  __/ |  | | (__  *
//* |_|_| |_| |_| .__/ \___/|_|   \__|  \__, |\___|_| |_|\___|_|  |_|\___| *
//*             |_|                     |___/                              *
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
#ifndef PSTORE_EXCHANGE_IMPORT_GENERIC_SECTION_HPP
#define PSTORE_EXCHANGE_IMPORT_GENERIC_SECTION_HPP

#include <array>
#include <iterator>
#include <limits>
#include <memory>
#include <type_traits>

#include "pstore/exchange/import_fixups.hpp"
#include "pstore/support/base64.hpp"
#include "pstore/support/aligned.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: section data
  /// A rule which decodes a base64 string into the data of a section.
  class section_data_rule final : public rule {
  public:
    using value_type = decltype (repo::section_content::data);

    explicit section_data_rule (not_null<value_type *> const data) noexcept
            : data_{data} {}

    gsl::czstring name () const noexcept override { return "section data"; }
    std::error_code string_value (parse_stack * const stack,
                                  std::u8string_view const str) override {
      data_->clear ();
      if (!from_base64 (std::begin (str), std::end (str), std::back_inserter (*data_))) {
        return error::bad_base64_data;
      }
      return this->pop (stack);
    }

  private:
    not_null<value_type *> data_;
  };

  /// Records the kind and alignment of a section in \p content.
  ///
  /// \param content  The section content to be updated.
  /// \param kind  The kind of the section.
  /// \param align  The section's alignment.
  /// \returns An error if \p align is not a power of two or is too large.
  inline std::error_code set_section_kind_and_alignment (repo::section_content * const content,
                                                         repo::section_kind const kind,
                                                         std::uint64_t const align) {
    if (!is_power_of_two (align)) {
      return error::alignment_must_be_power_of_2;
    }
    using align_type = decltype (content->align);
    static_assert (std::is_unsigned_v<align_type>, "Expected alignment to be unsigned");
    if (align > std::numeric_limits<align_type>::max ()) {
      return error::alignment_is_too_great;
    }
    content->kind = kind;
    content->align = static_cast<align_type> (align);
    return {};
  }

  //-MARK: generic section
  /// The base class of the rules which parse a generic section.
  using generic_section_object = object_rule<2, 3, section_data_rule, internal_fixups_rule,
                                             external_fixups_rule, digest_string_rule>;

  /// The state shared by the rules which parse a section whose contents are represented by
  /// repo::generic_section.
  ///
  /// \tparam OutputIterator  An output iterator to which the creation dispatcher for the new
  ///   section is written.
  template <typename OutputIterator>
  struct generic_section_state {
    using property = generic_section_object::property;

    generic_section_state (not_null<context *> const ctxt_, repo::section_kind const kind_,
                           not_null<string_mapping const *> const names,
                           not_null<repo::section_content *> const content_,
                           not_null<OutputIterator *> const out_) noexcept
            : ctxt{ctxt_}
            , kind{kind_}
            , content{content_}
            , out{out_}
            , ifixups{ctxt_, &content_->ifixups}
            , xfixups{ctxt_, names, &content_->xfixups} {}

    /// \param extra  Required properties in addition to those of a generic section.
    /// \returns The required properties of the section.
    template <std::size_t Size>
    std::array<property, Size + 1> required (std::array<property, Size> const & extra) {
      std::array<property, Size + 1> result;
      result[0] = property{u8"data", &content->data};
      std::ranges::copy (extra, std::next (std::begin (result)));
      return result;
    }
    /// \returns The optional properties of the section. The alignment may be omitted if it is 1
    ///   and the fixups if there are none.
    std::array<property, 3> optional () {
      return {property{u8"align", &align}, property{u8"ifixups", &ifixups},
              property{u8"xfixups", &xfixups}};
    }

    not_null<context *> ctxt;
    repo::section_kind kind;
    not_null<repo::section_content *> content;
    not_null<OutputIterator *> out;
    /// The 'align' key may be omitted if the alignment is 1.
    std::uint64_t align = 1U;
    internal_fixups_target ifixups;
    external_fixups_target xfixups;
  };

  /// A rule which parses a section whose contents are represented by repo::generic_section.
  ///
  /// \tparam OutputIterator  An output iterator to which the creation dispatcher for the new
  ///   section is written.
  template <typename OutputIterator>
  class generic_section final : public generic_section_object {
  public:
    using value_type = repo::section_content;

    generic_section (not_null<context *> const ctxt, repo::section_kind const kind,
                     not_null<string_mapping const *> const names,
                     not_null<repo::section_content *> const content,
                     not_null<OutputIterator *> const out)
            : state_{ctxt, kind, names, content, out} {
      this->set_properties (state_.required (std::array<property, 0>{}), state_.optional ());
    }

    gsl::czstring name () const noexcept override { return "generic section"; }
    std::error_code end_object (parse_stack * stack) noexcept override;

  private:
    generic_section_state<OutputIterator> state_;
  };

  template <typename OutputIterator>
  std::error_code generic_section<OutputIterator>::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto const state = state_;
    if (std::error_code const erc = generic_section_object::end_object (stack)) {
      return erc;
    }
    return state.ctxt->call_noexcept ([&state] () -> std::error_code {
      if (std::error_code const erc =
            set_section_kind_and_alignment (state.content, state.kind, state.align)) {
        return erc;
      }
      *state.out =
        std::make_unique<repo::section_to_creation_dispatcher<repo::generic_section>::type> (
          state.kind, state.content.get ());
      return {};
    });
  }

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_GENERIC_SECTION_HPP
