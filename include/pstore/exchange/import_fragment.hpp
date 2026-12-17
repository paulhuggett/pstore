//===- include/pstore/exchange/import_fragment.hpp --------*- mode: C++ -*-===//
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
/// \file import_fragment.hpp
/// \brief Rules for importing the fragment index.

#ifndef PSTORE_EXCHANGE_IMPORT_FRAGMENT_HPP
#define PSTORE_EXCHANGE_IMPORT_FRAGMENT_HPP

#include <array>
#include <iterator>
#include <memory>
#include <type_traits>
#include <vector>

#include "pstore/exchange/import_linked_definitions_section.hpp"
#include "pstore/exchange/import_section_to_importer.hpp"
#include "pstore/mcrepo/fragment.hpp"

namespace pstore::exchange::import_ns {

  //*          _    _                            _      _     *
  //*  __ _ __| |__| |_ _ ___ ______  _ __  __ _| |_ __| |_   *
  //* / _` / _` / _` | '_/ -_|_-<_-< | '_ \/ _` |  _/ _| ' \  *
  //* \__,_\__,_\__,_|_| \___/__/__/ | .__/\__,_|\__\__|_||_| *
  //*                                |_|                      *
  class address_patch final : public patcher {
  public:
    address_patch (gsl::not_null<database *> db, extent<repo::fragment> const & ex) noexcept;
    address_patch (address_patch const &) = delete;
    address_patch (address_patch &&) = delete;

    ~address_patch () noexcept override = default;

    address_patch & operator= (address_patch const &) = delete;
    address_patch & operator= (address_patch &&) = delete;

    std::error_code operator() (transaction_base * transaction) override;

  private:
    gsl::not_null<database *> const db_;
    extent<repo::fragment> const fragment_extent_;
  };

  //*   __                             _                _   _              *
  //*  / _|_ _ __ _ __ _ _ __  ___ _ _| |_   ___ ___ __| |_(_)___ _ _  ___ *
  //* |  _| '_/ _` / _` | '  \/ -_) ' \  _| (_-</ -_) _|  _| / _ \ ' \(_-< *
  //* |_| |_| \__,_\__, |_|_|_\___|_||_\__| /__/\___\__|\__|_\___/_||_/__/ *
  //*              |___/                                                   *
  //-MARK: fragment sections
  /// A rule which parses the sections of a fragment: an object whose keys are section names.
  /// The fragment is added to the store at the end of the object.
  class fragment_sections final : public rule {
  public:
    using value_type = context;
    using dispatchers_container = std::vector<std::unique_ptr<repo::section_creation_dispatcher>>;
    /// The type of the iterator to which the creation dispatcher for each section is written.
    using output_iterator = std::back_insert_iterator<dispatchers_container>;
    using children = rule_list<generic_section<output_iterator>, bss_section<output_iterator>,
                               debug_line_section<output_iterator>, linked_definitions_rule>;

    fragment_sections (not_null<context *> ctxt, not_null<transaction_base *> transaction,
                       not_null<string_mapping const *> names, index::digest const & digest);

    gsl::czstring name () const noexcept override;
    std::error_code begin_object (parse_stack * stack) override;
    std::error_code key (parse_stack * stack, std::u8string_view s) override;
    std::error_code end_object (parse_stack * stack) override;

  private:
    template <repo::section_kind Kind>
    std::error_code create_section_importer (parse_stack * stack);

    repo::section_content * section_contents (repo::section_kind const kind) noexcept {
      return &sections_[static_cast<std::underlying_type_t<repo::section_kind>> (kind)];
    }

    /// Validates the fragment \p f.
    ///
    /// \param f  The fragment to be validated.
    /// \returns No error is the fragment was valid or an opporiate error code if the
    ///   fragment was not legal.
    static std::error_code check_fragment (repo::fragment const & f);

    not_null<context *> ctxt_;
    not_null<transaction_base *> transaction_;
    not_null<string_mapping const *> names_;
    index::digest digest_;

    /// The contents of each of the fragment's sections, indexed by section kind.
    std::array<repo::section_content, repo::num_section_kinds> sections_;
    /// The members of the fragment's linked-definitions section.
    linked_definitions_container linked_definitions_;
    bool has_linked_definitions_ = false;
    /// An object for each of the fragment's sections which will create that section in the store.
    dispatchers_container dispatchers_;
    output_iterator oit_{dispatchers_};
  };

  template <repo::section_kind Kind>
  std::error_code fragment_sections::create_section_importer (parse_stack * const stack) {
    if constexpr (Kind == repo::section_kind::linked_definitions) {
      has_linked_definitions_ = true;
      return this->push<linked_definitions_rule> (this, stack, &linked_definitions_);
    } else {
      using section_rule = section_to_importer_t<repo::enum_to_section_t<Kind>, output_iterator>;
      return this->push<section_rule> (this, stack, ctxt_, Kind, names_, section_contents (Kind),
                                        &oit_);
    }
  }

  //-MARK: fragment index
  /// A rule which parses the fragment index: an object whose keys are fragment digests.
  class fragment_index final : public rule {
  public:
    using value_type = context;
    using children = rule_list<fragment_sections>;

    fragment_index (not_null<context *> ctxt, not_null<transaction_base *> transaction,
                    not_null<string_mapping const *> names) noexcept;

    gsl::czstring name () const noexcept override;
    std::error_code begin_object (parse_stack * stack) override;
    std::error_code key (parse_stack * stack, std::u8string_view s) override;
    std::error_code end_object (parse_stack * stack) override;

  private:
    not_null<context *> ctxt_;
    not_null<transaction_base *> transaction_;
    not_null<string_mapping const *> names_;
  };

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_FRAGMENT_HPP
