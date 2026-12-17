//===- lib/exchange/import_fragment.cpp -----------------------------------===//
//*  _                            _    *
//* (_)_ __ ___  _ __   ___  _ __| |_  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| *
//* | | | | | | | |_) | (_) | |  | |_  *
//* |_|_| |_| |_| .__/ \___/|_|   \__| *
//*             |_|                    *
//*   __                                      _    *
//*  / _|_ __ __ _  __ _ _ __ ___   ___ _ __ | |_  *
//* | |_| '__/ _` |/ _` | '_ ` _ \ / _ \ '_ \| __| *
//* |  _| | | (_| | (_| | | | | | |  __/ | | | |_  *
//* |_| |_|  \__,_|\__, |_| |_| |_|\___|_| |_|\__| *
//*                |___/                           *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/exchange/import_fragment.hpp"

#include <algorithm>
#include <type_traits>

namespace {

  template <typename Section>
  std::error_code validate_section_ifixups (pstore::repo::fragment const & f, Section const & s) {
    using pstore::exchange::import_ns::error;

    auto const container = s.ifixups ();
    return std::any_of (std::begin (container), std::end (container),
                        [&] (pstore::repo::internal_fixup const & ifx) {
                          return !f.has_section (ifx.section);
                        })
             ? error::internal_fixup_target_not_found
             : error::none;
  }

  template <>
  std::error_code validate_section_ifixups<pstore::repo::linked_definitions> (
    pstore::repo::fragment const &, pstore::repo::linked_definitions const &) {
    return {};
  }

} // end anonymous namespace

namespace pstore::exchange::import_ns {

  //*          _    _                            _      _     *
  //*  __ _ __| |__| |_ _ ___ ______  _ __  __ _| |_ __| |_   *
  //* / _` / _` / _` | '_/ -_|_-<_-< | '_ \/ _` |  _/ _| ' \  *
  //* \__,_\__,_\__,_|_| \___/__/__/ | .__/\__,_|\__\__|_||_| *
  //*                                |_|                      *
  //-MARK: address patch
  // ctor
  // ~~~~
  address_patch::address_patch (gsl::not_null<database *> const db,
                                extent<repo::fragment> const & ex) noexcept
          : db_{db}
          , fragment_extent_{ex} {}

  // operator()
  // ~~~~~~~~~~
  std::error_code address_patch::operator() (transaction_base * const transaction) {
    auto const compilations = index::get_index<trailer::indices::compilation> (*db_);

    auto const fragment = repo::fragment::load (*transaction, fragment_extent_);
    for (repo::linked_definitions::value_type & l :
         fragment->template at<repo::section_kind::linked_definitions> ()) {
      auto const pos = compilations->find (*db_, l.compilation);
      if (pos == compilations->end (*db_)) {
        return error::no_such_compilation;
      }
      auto const compilation = repo::compilation::load (transaction->db (), pos->second);
      static_assert (std::is_unsigned<decltype (l.index)>::value,
                     "index is not unsigned so we'll have to check for negative");
      if (l.index >= compilation->size ()) {
        return error::index_out_of_range;
      }

      l.pointer = repo::compilation::index_address (pos->second.addr, l.index);
    }
    return {};
  }

  //*   __                             _                _   _              *
  //*  / _|_ _ __ _ __ _ _ __  ___ _ _| |_   ___ ___ __| |_(_)___ _ _  ___ *
  //* |  _| '_/ _` / _` | '  \/ -_) ' \  _| (_-</ -_) _|  _| / _ \ ' \(_-< *
  //* |_| |_| \__,_\__, |_|_|_\___|_||_\__| /__/\___\__|\__|_\___/_||_/__/ *
  //*              |___/                                                   *
  //-MARK: fragment sections
  // (ctor)
  fragment_sections::fragment_sections (not_null<context *> const ctxt,
                                        not_null<transaction_base *> const transaction,
                                        not_null<string_mapping const *> const names,
                                        index::digest const & digest)
          : ctxt_{ctxt}
          , transaction_{transaction}
          , names_{names}
          , digest_{digest} {
    PSTORE_ASSERT (&transaction->db () == ctxt->db);
  }

  gsl::czstring fragment_sections::name () const noexcept {
    return "fragment sections";
  }

  std::error_code fragment_sections::begin_object (parse_stack * const) {
    return {};
  }

  std::error_code fragment_sections::key (parse_stack * const stack, std::u8string_view const s) {
    using repo::section_kind;
    auto const pos = std::ranges::find (section_kinds, s, [] (auto const & v) { return v.first; });
    if (pos == std::ranges::end (section_kinds)) {
      return error::unknown_section_name;
    }

#define X(a)                                                                                       \
  case section_kind::a: return this->create_section_importer<section_kind::a> (stack);
    switch (pos->second) {
      PSTORE_MCREPO_SECTION_KINDS
    case section_kind::last: PSTORE_ASSERT (false && "Illegal section kind"); // unreachable
    }
#undef X
    return error::unknown_section_name;
  }

  std::error_code fragment_sections::check_fragment (repo::fragment const & f) {
    std::error_code error;
    for (auto it = f.begin (), end = f.end (); it != end && !error; ++it) {
      repo::section_kind const kind = *it;
#define X(k)                                                                                       \
  case repo::section_kind::k:                                                                      \
    error = validate_section_ifixups (f, f.at<repo::section_kind::k> ());                          \
    break;
      switch (kind) {
        PSTORE_MCREPO_SECTION_KINDS
      case repo::section_kind::last:
        PSTORE_ASSERT (false); //! OCLINT(PH - don't warn about the assert macro)
        break;
      }
#undef X
    }
    return error;
  }

  std::error_code fragment_sections::end_object (parse_stack * const stack) {
    context * const ctxt = ctxt_;
    PSTORE_ASSERT (ctxt->db == &transaction_->db ());

    if (has_linked_definitions_) {
      // The dispatchers must be in section-kind order. This is the last of the kinds.
      static_assert (static_cast<std::size_t> (repo::section_kind::linked_definitions) + 1U ==
                     repo::num_section_kinds);
      auto const * const first = linked_definitions_.data ();
      dispatchers_.emplace_back (std::make_unique<repo::linked_definitions_creation_dispatcher> (
        first, first + linked_definitions_.size ()));
    }
    auto const dispatchers_begin = make_pointee_adaptor (dispatchers_.begin ());
    auto const dispatchers_end = make_pointee_adaptor (dispatchers_.end ());
    auto const fext = repo::fragment::alloc (*transaction_, dispatchers_begin, dispatchers_end);

    // Check that the fragment is legal before we go further.
    if (std::error_code const error =
          this->check_fragment (*repo::fragment::load (*ctxt->db, fext))) {
      return error;
    }
    auto const fragment_index =
      index::get_index<trailer::indices::fragment> (*ctxt->db, true /* create */);
    fragment_index->insert (*transaction_, std::make_pair (digest_, fext));

    // If this fragment has a linked-definitions section then we need to patch the
    // addresses of the referenced definitions one we've imported everything.
    if (has_linked_definitions_) {
      ctxt->patches.emplace_back (new address_patch (ctxt->db, fext));
    }
    return this->pop (stack);
  }


  //-MARK: fragment index
  // (ctor)
  fragment_index::fragment_index (not_null<context *> const ctxt,
                                  not_null<transaction_base *> const transaction,
                                  not_null<string_mapping const *> const names) noexcept
          : ctxt_{ctxt}
          , transaction_{transaction}
          , names_{names} {}

  gsl::czstring fragment_index::name () const noexcept {
    return "fragment index";
  }

  std::error_code fragment_index::begin_object (parse_stack * const) {
    return {};
  }

  std::error_code fragment_index::key (parse_stack * const stack, std::u8string_view const s) {
    if (std::optional<index::digest> const digest = uint128::from_hex_string (as_string_view (s))) {
      return this->push<fragment_sections> (this, stack, ctxt_, transaction_, names_, *digest);
    }
    return error::bad_digest;
  }

  std::error_code fragment_index::end_object (parse_stack * const stack) {
    return this->pop (stack);
  }

} // end namespace pstore::exchange::import_ns
