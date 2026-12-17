//===- include/pstore/exchange/import_fixups.hpp ----------*- mode: C++ -*-===//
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
/// \file import_fixups.hpp
/// \brief  Declares the rules for importing internal- and external-fixup records.
#ifndef PSTORE_EXCHANGE_IMPORT_FIXUPS_HPP
#define PSTORE_EXCHANGE_IMPORT_FIXUPS_HPP

// standard library
#include <array>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "pstore/exchange/import_non_terminals.hpp"
#include "pstore/exchange/import_strings.hpp"
#include "pstore/mcrepo/generic_section.hpp"

namespace pstore::exchange::import_ns {

  //-MARK: section kind
  /// The name of each section kind and the corresponding value.
#define X(a) std::pair<std::u8string_view, repo::section_kind>{u8"" #a, repo::section_kind::a},
  inline constexpr std::array section_kinds{PSTORE_MCREPO_SECTION_KINDS};
#undef X
  static_assert (section_kinds.size () == repo::num_section_kinds);

  /// A rule which parses the name of a section kind.
  class section_kind_rule final
          : public enum_rule<repo::section_kind, section_kinds.size ()> {
  public:
    explicit section_kind_rule (not_null<repo::section_kind *> const kind)
            : enum_rule{kind, section_kinds} {}
    gsl::czstring name () const noexcept override { return "section kind"; }
  };


  //-MARK:internal fixup
  /// The members of an internal fixup. repo::internal_fixup has no default constructor so each is
  /// constructed from one of these once all of its members are known.
  struct internal_fixup_draft {
    // TODO: validate more values here.
    explicit operator repo::internal_fixup () const noexcept {
      return {section, static_cast<repo::relocation_type> (type), offset, addend};
    }

    repo::section_kind section = repo::section_kind::last;
    std::uint64_t type = 0;
    std::uint64_t offset = 0;
    std::int64_t addend = 0;
  };

  /// A rule which parses an internal fixup.
  class internal_fixup final : public object_rule<4, 0, section_kind_rule> {
  public:
    using value_type = internal_fixup_draft;

    explicit internal_fixup (not_null<internal_fixup_draft *> const f)
            : object_rule{{u8"section", &f->section},
                          {u8"type", &f->type},
                          {u8"offset", &f->offset},
                          {u8"addend", &f->addend}} {}

    gsl::czstring name () const noexcept override;
  };

  /// A rule which parses an array of internal fixups.
  using internal_fixups_rule =
    array_rule<std::vector<repo::internal_fixup>, internal_fixup, internal_fixup_draft>;


  //-MARK:external fixup
  /// The destination of the external fixups of a section.
  struct external_fixups_target {
    /// Maps from the name indices in the input to their addresses in the store.
    not_null<string_mapping const *> names;
    not_null<std::vector<repo::external_fixup> *> fixups;
  };

  /// A rule which parses an external fixup and appends it to a section's external fixups.
  class external_fixup final : public object_rule<3, 2> {
  public:
    using value_type = external_fixups_target;

    explicit external_fixup (not_null<external_fixups_target const *> target);

    gsl::czstring name () const noexcept override;
    std::error_code end_object (parse_stack * stack) override;

  private:
    external_fixups_target target_;

    std::uint64_t name_ = 0;
    std::uint64_t type_ = 0;
    /// Defaults to false if not present in the input.
    bool is_weak_ = false;
    std::uint64_t offset_ = 0;
    /// Defaults to 0 if not present in the input.
    std::int64_t addend_ = 0;
  };

  /// A rule which parses an array of external fixups.
  using external_fixups_rule = array_of<external_fixup, external_fixups_target>;

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_FIXUPS_HPP
