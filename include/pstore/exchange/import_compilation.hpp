//===- include/pstore/exchange/import_compilation.hpp -----*- mode: C++ -*-===//
//*  _                            _    *
//* (_)_ __ ___  _ __   ___  _ __| |_  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| *
//* | | | | | | | |_) | (_) | |  | |_  *
//* |_|_| |_| |_| .__/ \___/|_|   \__| *
//*             |_|                    *
//*                            _ _       _   _              *
//*   ___ ___  _ __ ___  _ __ (_) | __ _| |_(_) ___  _ __   *
//*  / __/ _ \| '_ ` _ \| '_ \| | |/ _` | __| |/ _ \| '_ \  *
//* | (_| (_) | | | | | | |_) | | | (_| | |_| | (_) | | | | *
//*  \___\___/|_| |_| |_| .__/|_|_|\__,_|\__|_|\___/|_| |_| *
//*                     |_|                                 *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_compilation.hpp
/// \brief  Importing of compilation records and their contents.

#ifndef PSTORE_EXCHANGE_IMPORT_COMPILATION_HPP
#define PSTORE_EXCHANGE_IMPORT_COMPILATION_HPP

#include <array>
#include <string_view>
#include <utility>
#include <vector>

#include "pstore/exchange/import_non_terminals.hpp"
#include "pstore/exchange/import_strings.hpp"
#include "pstore/mcrepo/compilation.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: linkage
  /// The name of each linkage and the corresponding value.
#define X(a) std::pair<std::u8string_view, repo::linkage>{u8"" #a, repo::linkage::a},
  inline constexpr std::array linkages{PSTORE_REPO_LINKAGES};
#undef X

  /// A rule which parses the name of a linkage.
  class linkage_rule final : public enum_rule<repo::linkage, linkages.size ()> {
  public:
    explicit linkage_rule (not_null<repo::linkage *> const v)
            : enum_rule{v, linkages} {}
    gsl::czstring name () const noexcept override { return "linkage"; }
  };

  //-MARK: visibility
  /// The name of each visibility and the corresponding value.
  inline constexpr std::array visibilities{
    std::pair<std::u8string_view, repo::visibility>{u8"default", repo::visibility::default_vis},
    std::pair<std::u8string_view, repo::visibility>{u8"hidden", repo::visibility::hidden_vis},
    std::pair<std::u8string_view, repo::visibility>{u8"protected",
                                                    repo::visibility::protected_vis},
  };

  /// A rule which parses the name of a visibility.
  class visibility_rule final : public enum_rule<repo::visibility, visibilities.size ()> {
  public:
    explicit visibility_rule (not_null<repo::visibility *> const v)
            : enum_rule{v, visibilities} {}
    gsl::czstring name () const noexcept override { return "visibility"; }
  };

  //-MARK: definition
  /// The destination of the definitions of a compilation.
  struct definitions_target {
    not_null<context *> ctxt;
    /// Maps from the name indices in the input to their addresses in the store.
    not_null<string_mapping const *> names;
    not_null<std::vector<repo::definition> *> definitions;
  };

  /// A rule which parses a definition and appends it to the definitions of a compilation.
  class definition final : public object_rule<3, 1, digest_rule, linkage_rule, visibility_rule> {
  public:
    using value_type = definitions_target;

    explicit definition (not_null<definitions_target const *> target);

    gsl::czstring name () const noexcept override { return "definition"; }
    std::error_code end_object (parse_stack * stack) override;

  private:
    definitions_target target_;

    index::digest digest_;
    std::uint64_t name_ = 0;
    repo::linkage linkage_ = repo::linkage::external;
    /// The visibility is optional, defaulting to "default".
    repo::visibility visibility_ = repo::visibility::default_vis;
  };

  /// A rule which parses an array of definitions.
  using definitions_rule = array_of<definition, definitions_target>;

  //-MARK: compilation
  /// A rule which parses a compilation and adds it to the store.
  class compilation final : public object_rule<2, 0, definitions_rule> {
  public:
    using value_type = repo::compilation;

    /// \param ctxt The import context.
    /// \param transaction  The transaction to which this compilation should be added.
    /// \param names  An object which maps from string indices in the JSON to the
    ///   corresponding string in the database name index.
    /// \param digest  The compilation's digest.
    compilation (not_null<context *> ctxt, not_null<transaction_base *> transaction,
                 not_null<string_mapping const *> names, index::digest const & digest);

    gsl::czstring name () const noexcept override { return "compilation"; }
    std::error_code end_object (parse_stack * stack) override;

  private:
    /// The transaction to which this compilation should be added.
    not_null<transaction_base *> transaction_;
    /// An object for converting string indices in the JSON (such as the triple string)
    /// to the corresponding string in the database name index.
    not_null<string_mapping const *> names_;
    /// The compilation digest.
    index::digest digest_;

    /// The index of the triple string.
    std::uint64_t triple_ = 0;
    std::vector<repo::definition> definitions_;
    /// Describes \ref definitions_ to the rules which parse its members.
    definitions_target definitions_target_;
  };

  //-MARK: compilations index
  /// A rule which parses the compilations index: an object whose keys are compilation digests.
  class compilations_index final : public rule {
  public:
    using value_type = context;
    using children = rule_list<compilation>;

    compilations_index (not_null<context *> ctxt, not_null<transaction_base *> transaction,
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

#endif // PSTORE_EXCHANGE_IMPORT_COMPILATION_HPP
