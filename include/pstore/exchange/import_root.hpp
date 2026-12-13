//===- include/pstore/exchange/import_root.hpp ------------*- mode: C++ -*-===//
//*  _                            _                     _    *
//* (_)_ __ ___  _ __   ___  _ __| |_   _ __ ___   ___ | |_  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| | '__/ _ \ / _ \| __| *
//* | | | | | | | |_) | (_) | |  | |_  | | | (_) | (_) | |_  *
//* |_|_| |_| |_| .__/ \___/|_|   \__| |_|  \___/ \___/ \__| *
//*             |_|                                          *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_root.hpp
/// \brief Defines the root class which forms the initial rule for parsing pstore exchange files.

#ifndef PSTORE_EXCHANGE_IMPORT_ROOT_HPP
#define PSTORE_EXCHANGE_IMPORT_ROOT_HPP

#include "pstore/core/uuid.hpp"
#include "pstore/exchange/import_transaction.hpp"
#include "pstore/exchange/import_uuid.hpp"

namespace pstore::exchange::import_ns {

  /// The rule which parses the top-level object of a pstore exchange file.
  class root final : public object_rule<3, 0, uuid_rule, transactions_rule> {
  public:
    using value_type = context;

    explicit root (not_null<context *> ctxt);

    gsl::czstring name () const noexcept override;
    std::error_code end_object (parse_stack * stack) noexcept override;

  private:
    not_null<context *> ctxt_;
    std::uint64_t version_ = 0;
    uuid id_;
  };

  /// An importer which reads a complete pstore exchange file.
  using root_importer = importer<root>;

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_ROOT_HPP
