//===- lib/exchange/import_compilation.cpp --------------------------------===//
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
#include "pstore/exchange/import_compilation.hpp"

#include "pstore/core/hamt_map.hpp"
#include "pstore/core/index_types.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: definition
  definition::definition (not_null<definitions_target const *> const target)
          : object_rule{{{u8"digest", &digest_}, {u8"name", &name_}, {u8"linkage", &linkage_}},
                        {{u8"visibility", &visibility_}}}
          , target_{*target} {}

  std::error_code definition::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto const target = target_;
    auto const digest_str = digest_;
    auto const name_index = name_;
    auto const linkage = linkage_;
    auto const visibility = visibility_;
    if (std::error_code const erc = object_rule::end_object (stack)) {
      return erc;
    }
    return target.ctxt->call_noexcept ([&target, &digest_str, name_index, linkage, visibility] () -> std::error_code {
      auto const digest = decode_digest (digest_str);
      if (!digest) {
        return error::bad_digest;
      }
      database & db = *target.ctxt->db;
      auto const fragments = index::get_index<trailer::indices::fragment> (db);
      auto const fpos = fragments->find (db, *digest);
      if (fpos == fragments->end (db)) {
        return error::no_such_fragment;
      }
      auto const name = target.names->lookup (name_index);
      if (!name) {
        return name.get_error ();
      }
      target.definitions->emplace_back (*digest, fpos->second, *name, linkage, visibility);
      return {};
    });
  }

  //-MARK: compilation
  compilation::compilation (not_null<context *> const ctxt,
                            not_null<transaction_base *> const transaction,
                            not_null<string_mapping const *> const names,
                            index::digest const & digest)
          : object_rule{{u8"triple", &triple_}, {u8"definitions", &definitions_}}
          , ctxt_{ctxt}
          , transaction_{transaction}
          , names_{names}
          , digest_{digest}
          , definitions_{ctxt, names, &ctxt->definitions} {
    ctxt->definitions.clear ();
  }

  std::error_code compilation::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto * const ctxt = ctxt_.get ();
    auto * const transaction = transaction_.get ();
    auto const * const names = names_.get ();
    auto const digest = digest_;
    auto const triple_index = triple_;
    if (std::error_code const erc = object_rule::end_object (stack)) {
      return erc;
    }
    return ctxt->call_noexcept ([ctxt, transaction, names, &digest, triple_index] () -> std::error_code {
      auto const triple = names->lookup (triple_index);
      if (!triple) {
        return triple.get_error ();
      }
      // Create the compilation record in the store.
      auto const & definitions = ctxt->definitions;
      extent<repo::compilation> const compilation_extent = repo::compilation::alloc (
        *transaction, *triple, std::begin (definitions), std::end (definitions));

      // Insert this compilation into the compilations index.
      auto const compilations =
        index::get_index<trailer::indices::compilation> (transaction->db ());
      compilations->insert (*transaction, std::make_pair (digest, compilation_extent));
      return {};
    });
  }

  //-MARK: compilations index
  compilations_index::compilations_index (not_null<context *> const ctxt,
                                          not_null<transaction_base *> const transaction,
                                          not_null<string_mapping const *> const names) noexcept
          : ctxt_{ctxt}
          , transaction_{transaction}
          , names_{names} {}

  gsl::czstring compilations_index::name () const noexcept {
    return "compilations index";
  }

  std::error_code compilations_index::begin_object (parse_stack * const) {
    return {};
  }

  std::error_code compilations_index::key (parse_stack * const stack, std::u8string_view const s) {
    if (std::optional<index::digest> const digest = uint128::from_hex_string (as_string_view (s))) {
      return this->push<compilation> (this, stack, ctxt_, transaction_, names_, *digest);
    }
    return error::bad_digest;
  }

  std::error_code compilations_index::end_object (parse_stack * const stack) {
    return this->pop (stack);
  }

} // end namespace pstore::exchange::import_ns
