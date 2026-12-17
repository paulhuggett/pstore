//===- include/pstore/exchange/import_bss_section.hpp -----*- mode: C++ -*-===//
//*  _                            _     _              *
//* (_)_ __ ___  _ __   ___  _ __| |_  | |__  ___ ___  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | '_ \/ __/ __| *
//* | | | | | | | |_) | (_) | |  | |_  | |_) \__ \__ \ *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |_.__/|___/___/ *
//*             |_|                                    *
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
#ifndef PSTORE_EXCHANGE_IMPORT_BSS_SECTION_HPP
#define PSTORE_EXCHANGE_IMPORT_BSS_SECTION_HPP

#include <memory>

#include "pstore/exchange/import_generic_section.hpp"
#include "pstore/mcrepo/bss_section.hpp"

namespace pstore::exchange::import_ns {

  /// A rule which parses a section whose contents are represented by repo::bss_section.
  ///
  /// \tparam OutputIterator  An output iterator to which the creation dispatcher for the new
  ///   section is written.
  template <typename OutputIterator>
  class bss_section final : public object_rule<1, 1> {
  public:
    using value_type = repo::section_content;

    bss_section (not_null<context *> const ctxt, repo::section_kind const kind,
                 not_null<string_mapping const *> const /*names*/,
                 not_null<repo::section_content *> const content,
                 not_null<OutputIterator *> const out)
            : object_rule{{{u8"size", &size_}}, {{u8"align", &align_}}}
            , ctxt_{ctxt}
            , kind_{kind}
            , content_{content}
            , out_{out} {}

    gsl::czstring name () const noexcept override { return "bss section"; }
    std::error_code end_object (parse_stack * stack) noexcept override;

  private:
    not_null<context *> ctxt_;
    repo::section_kind kind_;
    not_null<repo::section_content *> content_;
    not_null<OutputIterator *> out_;

    std::uint64_t size_ = 0U;
    /// The 'align' key may be omitted if the alignment is 1.
    std::uint64_t align_ = 1U;
  };

  template <typename OutputIterator>
  std::error_code bss_section<OutputIterator>::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto * const ctxt = ctxt_.get ();
    auto const kind = kind_;
    auto * const content = content_.get ();
    auto * const out = out_.get ();
    auto const size = size_;
    auto const align = align_;
    if (std::error_code const erc = object_rule::end_object (stack)) {
      return erc;
    }
    return ctxt->call_noexcept ([content, kind, align, size, out] () -> std::error_code {
      if (std::error_code const erc = set_section_kind_and_alignment (content, kind, align)) {
        return erc;
      }
      content->data.resize (size);
      *out =
        std::make_unique<repo::section_to_creation_dispatcher<repo::bss_section>::type> (content);
      return {};
    });
  }

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_BSS_SECTION_HPP
