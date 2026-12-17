//===- lib/exchange/import_fixups.cpp -------------------------------------===//
//*  _                            _      __ _                       *
//* (_)_ __ ___  _ __   ___  _ __| |_   / _(_)_  ___   _ _ __  ___  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | |_| \ \/ / | | | '_ \/ __| *
//* | | | | | | | |_) | (_) | |  | |_  |  _| |>  <| |_| | |_) \__ \ *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |_| |_/_/\_\\__,_| .__/|___/ *
//*             |_|                                     |_|         *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_fixups.cpp
/// \brief  Implements the rules for importing internal- and external-fixup records.
#include "pstore/exchange/import_fixups.hpp"

namespace pstore::exchange::import_ns {

  //-MARK:internal fixup
  internal_fixup::internal_fixup (not_null<internal_fixups_target const *> const target)
          : object_rule{{u8"section", &section_},
                        {u8"type", &type_},
                        {u8"offset", &offset_},
                        {u8"addend", &addend_}}
          , target_{*target} {}

  gsl::czstring internal_fixup::name () const noexcept {
    return "internal fixup";
  }

  std::error_code internal_fixup::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto const target = target_;
    auto const section = section_;
    auto const type = type_;
    auto const offset = offset_;
    auto const addend = addend_;
    if (std::error_code const erc = object_rule::end_object (stack)) {
      return erc;
    }
    // TODO: validate more values here.
    return target.ctxt->call_noexcept ([&target, section, type, offset, addend] () -> std::error_code {
      target.fixups->emplace_back (section, static_cast<repo::relocation_type> (type), offset,
                                   addend);
      return {};
    });
  }

  //-MARK:external fixup
  external_fixup::external_fixup (not_null<external_fixups_target const *> const target)
          : object_rule{{{u8"name", &name_}, {u8"type", &type_}, {u8"offset", &offset_}},
                        {{u8"is_weak", &is_weak_}, {u8"addend", &addend_}}}
          , target_{*target} {}

  gsl::czstring external_fixup::name () const noexcept {
    return "external fixup";
  }

  std::error_code external_fixup::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto const target = target_;
    auto const name_index = name_;
    auto const type = type_;
    auto const is_weak = is_weak_;
    auto const offset = offset_;
    auto const addend = addend_;
    if (std::error_code const erc = object_rule::end_object (stack)) {
      return erc;
    }
    return target.ctxt->call_noexcept ([&target, name_index, type, is_weak, offset, addend] () -> std::error_code {
      auto const name = target.names->lookup (name_index);
      if (!name) {
        return name.get_error ();
      }
      // TODO: validate some values here.
      target.fixups->emplace_back (*name, static_cast<repo::relocation_type> (type),
                                   is_weak ? repo::binding::weak : repo::binding::strong, offset,
                                   addend);
      return {};
    });
  }

} // end namespace pstore::exchange::import_ns
