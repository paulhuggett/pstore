//===- include/pstore/exchange/import_transaction.hpp -----*- mode: C++ -*-===//
//*  _                            _    *
//* (_)_ __ ___  _ __   ___  _ __| |_  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __| *
//* | | | | | | | |_) | (_) | |  | |_  *
//* |_|_| |_| |_| .__/ \___/|_|   \__| *
//*             |_|                    *
//*  _                                  _   _              *
//* | |_ _ __ __ _ _ __  ___  __ _  ___| |_(_) ___  _ __   *
//* | __| '__/ _` | '_ \/ __|/ _` |/ __| __| |/ _ \| '_ \  *
//* | |_| | | (_| | | | \__ \ (_| | (__| |_| | (_) | | | | *
//*  \__|_|  \__,_|_| |_|___/\__,_|\___|\__|_|\___/|_| |_| *
//*                                                        *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#ifndef PSTORE_EXCHANGE_IMPORT_TRANSACTION_HPP
#define PSTORE_EXCHANGE_IMPORT_TRANSACTION_HPP

#include <memory>

#include "pstore/core/transaction.hpp"
#include "pstore/exchange/import_compilation.hpp"
#include "pstore/exchange/import_debug_line_header.hpp"
#include "pstore/exchange/import_fragment.hpp"
#include "pstore/exchange/import_strings_array.hpp"

namespace pstore::exchange::import_ns {

  /// A rule which parses a transaction. The transaction is opened at the start of the object and
  /// committed at its end.
  class transaction_contents final : public rule {
  public:
    using value_type = context;
    using children = rule_list<strings_array, debug_line_index, fragment_index, compilations_index>;

    explicit transaction_contents (not_null<context *> const ctxt) noexcept
            : ctxt_{ctxt} {}

    gsl::czstring name () const noexcept override { return "transaction contents"; }
    std::error_code begin_object (parse_stack * stack) override;
    std::error_code key (parse_stack * stack, std::u8string_view s) override;
    std::error_code end_object (parse_stack * stack) override;
    void abandon (bool child_active) noexcept override;

  private:
    not_null<context *> ctxt_;
  };

  // begin object
  // ~~~~~~~~~~~~
  inline std::error_code transaction_contents::begin_object (parse_stack * const) {
    ctxt_->transaction = std::make_unique<transaction<transaction_lock>> (begin (*ctxt_->db));
    return {};
  }

  // key
  // ~~~
  inline std::error_code transaction_contents::key (parse_stack * const stack,
                                                    std::u8string_view const s) {
    transaction_base * const transaction = ctxt_->transaction.get ();
    PSTORE_ASSERT (transaction != nullptr);
    // TODO: check that "names" is the first key that we see.
    if (s == u8"names") {
      return this->push<strings_array> (this, stack, ctxt_, transaction, &ctxt_->names);
    }
    if (s == u8"paths") {
      return this->push<strings_array> (this, stack, ctxt_, transaction, &ctxt_->paths);
    }
    if (s == u8"debugline") {
      return this->push<debug_line_index> (this, stack, ctxt_, transaction);
    }
    if (s == u8"fragments") {
      return this->push<fragment_index> (this, stack, ctxt_, transaction, &ctxt_->names);
    }
    if (s == u8"compilations") {
      return this->push<compilations_index> (this, stack, ctxt_, transaction, &ctxt_->names);
    }
    return error::unknown_transaction_object_key;
  }

  // end object
  // ~~~~~~~~~~
  inline std::error_code transaction_contents::end_object (parse_stack * const stack) {
    if (auto const erc = ctxt_->apply_patches (ctxt_->transaction.get ())) {
      return erc;
    }
    ctxt_->transaction->commit ();
    ctxt_->transaction.reset ();
    return this->pop (stack);
  }

  // abandon
  // ~~~~~~~
  inline void transaction_contents::abandon (bool const) noexcept {
    // The import failed: discard the transaction.
    ctxt_->transaction.reset ();
  }

  /// A rule which parses the array of transactions.
  using transactions_rule = array_of<transaction_contents, context>;

} // end namespace pstore::exchange::import_ns

#endif // PSTORE_EXCHANGE_IMPORT_TRANSACTION_HPP
