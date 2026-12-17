//===- include/pstore/exchange/import_context.hpp ---------*- mode: C++ -*-===//
//*  _                            _                     _            _    *
//* (_)_ __ ___  _ __   ___  _ __| |_    ___ ___  _ __ | |_ _____  _| |_  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __|  / __/ _ \| '_ \| __/ _ \ \/ / __| *
//* | | | | | | | |_) | (_) | |  | |_  | (_| (_) | | | | ||  __/>  <| |_  *
//* |_|_| |_| |_| .__/ \___/|_|   \__|  \___\___/|_| |_|\__\___/_/\_\\__| *
//*             |_|                                                       *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file import_context.hpp
/// \brief Declares the context: the state shared by the rules which take part in an import.

#ifndef PSTORE_EXCHANGE_IMPORT_CONTEXT_HPP
#define PSTORE_EXCHANGE_IMPORT_CONTEXT_HPP

// standard library
#include <list>
#include <memory>
#include <system_error>

// pstore
#include "pstore/exchange/import_strings.hpp"
#include "pstore/support/gsl.hpp"

namespace pstore {
  class database;
  class transaction_base;

  namespace exchange::import_ns {

    class patcher {
    public:
      patcher () noexcept = default;
      patcher (patcher const & rhs) noexcept = default;
      patcher (patcher && rhs) noexcept = default;

      virtual ~patcher () noexcept = default;

      patcher & operator= (patcher const & rhs) noexcept = default;
      patcher & operator= (patcher && rhs) noexcept = default;

      virtual std::error_code operator() (transaction_base * t) = 0;
    };

    /// The state shared by the rules which take part in an import.
    struct context {
      explicit context (gsl::not_null<database *> const db_) noexcept
              : db{db_} {}
      context (context const &) = delete;
      context (context &&) = delete;

      ~context () noexcept = default;

      context & operator= (context const &) = delete;
      context & operator= (context &&) = delete;

      std::error_code apply_patches (transaction_base * const t) {
        for (auto const & patch : patches) {
          if (std::error_code const erc = (*patch) (t)) {
            return erc;
          }
        }
        // Ensure that we can't apply the patches more than once.
        patches.clear ();
        return {};
      }

      gsl::not_null<database *> const db;
      std::list<std::unique_ptr<patcher>> patches;

      /// The names which have been imported, indexed by their position in the input.
      string_mapping names;
      /// The paths which have been imported, indexed by their position in the input.
      string_mapping paths;
    };

  } // end namespace exchange::import_ns
} // end namespace pstore

#endif // PSTORE_EXCHANGE_IMPORT_CONTEXT_HPP
