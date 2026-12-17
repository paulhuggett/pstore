//===- include/pstore/exchange/import_debug_line_section.hpp *- mode: C++ -*-===//
//*  _                            _         _      _                  *
//* (_)_ __ ___  _ __   ___  _ __| |_    __| | ___| |__  _   _  __ _  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __|  / _` |/ _ \ '_ \| | | |/ _` | *
//* | | | | | | | |_) | (_) | |  | |_  | (_| |  __/ |_) | |_| | (_| | *
//* |_|_| |_| |_| .__/ \___/|_|   \__|  \__,_|\___|_.__/ \__,_|\__, | *
//*             |_|                                            |___/  *
//*  _ _                            _   _              *
//* | (_)_ __   ___   ___  ___  ___| |_(_) ___  _ __   *
//* | | | '_ \ / _ \ / __|/ _ \/ __| __| |/ _ \| '_ \  *
//* | | | | | |  __/ \__ \  __/ (__| |_| | (_) | | | | *
//* |_|_|_| |_|\___| |___/\___|\___|\__|_|\___/|_| |_| *
//*                                                    *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#ifndef PSTORE_EXCHANGE_IMPORT_DEBUG_LINE_SECTION_HPP
#define PSTORE_EXCHANGE_IMPORT_DEBUG_LINE_SECTION_HPP

#include "pstore/core/hamt_map.hpp"
#include "pstore/core/index_types.hpp"
#include "pstore/exchange/import_generic_section.hpp"
#include "pstore/mcrepo/debug_line_section.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: debug line section
  /// A rule which parses a section whose contents are represented by repo::debug_line_section.
  /// This is a generic section with the addition of the digest of its header.
  ///
  /// \tparam OutputIterator  An output iterator to which the creation dispatcher for the new
  ///   section is written.
  template <typename OutputIterator>
  class debug_line_section final : public generic_section_object {
  public:
    using value_type = repo::section_content;

    debug_line_section (not_null<context *> const ctxt, repo::section_kind const kind,
                        not_null<string_mapping const *> const names,
                        not_null<repo::section_content *> const content,
                        not_null<OutputIterator *> const out)
            : state_{ctxt, kind, names, content, out} {
      PSTORE_ASSERT (kind == repo::section_kind::debug_line);
      this->set_properties (state_.required (std::array{property{u8"header", &header_digest_}}),
                            state_.optional ());
    }

    gsl::czstring name () const noexcept override { return "debug line section"; }
    std::error_code end_object (parse_stack * stack) noexcept override;

  private:
    generic_section_state<OutputIterator> state_;
    digest_string header_digest_;
  };

  template <typename OutputIterator>
  std::error_code
  debug_line_section<OutputIterator>::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto const state = state_;
    auto const header_digest = header_digest_;
    if (std::error_code const erc = generic_section_object::end_object (stack)) {
      return erc;
    }
    return state.ctxt->call_noexcept ([&state, &header_digest] () -> std::error_code {
      std::optional<index::digest> const digest = decode_digest (header_digest);
      if (!digest) {
        return error::bad_digest;
      }
      database const & db = *state.ctxt->db;
      auto const index = index::get_index<trailer::indices::debug_line_header> (db);
      auto const pos = index->find (db, *digest);
      if (pos == index->end (db)) {
        return error::debug_line_header_digest_not_found;
      }
      if (std::error_code const erc =
            set_section_kind_and_alignment (state.content, state.kind, state.align)) {
        return erc;
      }
      *state.out = std::make_unique<repo::debug_line_section_creation_dispatcher> (
        *digest, pos->second, state.content.get ());
      return {};
    });
  }

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_DEBUG_LINE_SECTION_HPP
