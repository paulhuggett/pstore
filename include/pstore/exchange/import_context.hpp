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
#include <array>
#include <exception>
#include <list>
#include <memory>
#include <system_error>
#include <vector>

// pstore
#include "pstore/exchange/import_error.hpp"
#include "pstore/exchange/import_strings.hpp"
#include "pstore/mcrepo/compilation.hpp"
#include "pstore/mcrepo/linked_definitions_section.hpp"
#include "pstore/mcrepo/generic_section.hpp"
#include "pstore/support/gsl.hpp"
#include "pstore/support/portab.hpp"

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

    using linked_definitions_container = std::vector<repo::linked_definitions::value_type>;

    /// The parts of a fragment which are collected while its sections are imported.
    struct fragment_contents {
      using dispatchers_container = std::vector<std::unique_ptr<repo::section_creation_dispatcher>>;

      /// Discards the contents of the previous fragment.
      void clear () noexcept {
        for (auto & c : sections) {
          c = repo::section_content{};
        }
        linked_definitions.clear ();
        dispatchers.clear ();
      }

      /// The contents of each of the fragment's sections, indexed by section kind.
      std::array<repo::section_content, repo::num_section_kinds> sections;
      /// The members of the fragment's linked-definitions section.
      linked_definitions_container linked_definitions;
      /// An object for each of the fragment's sections which will create that section in the
      /// store.
      dispatchers_container dispatchers;
    };

    /// The state shared by the rules which take part in an import.
    ///
    /// The rules are held in place on peejay's parse stack and are discarded without their
    /// destructors being run, so they must be trivially destructible. Any state which needs an
    /// owner (the open transaction, the string tables, and the contents of the compilation or
    /// fragment being imported) is kept here instead. The grammar is not recursive, so there is
    /// at most one of each of these at a time.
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

      /// Calls \p f, which returns a std::error_code, on behalf of a function which must not
      /// throw (such as an override of peejay::rules::object_rule<>::end_object()). If \p f
      /// throws, the exception is kept so that it can be rethrown by rethrow_exception() once
      /// control has returned from the parser.
      ///
      /// \param f  The function to be called.
      /// \returns The result of \p f or error::exception_thrown if it threw an exception.
      template <typename Function>
      std::error_code call_noexcept (Function && f) noexcept {
        PSTORE_TRY { return std::forward<Function> (f) (); }
        // clang-format off
        PSTORE_CATCH (..., { // clang-format on
          exception = std::current_exception ();
          return error::exception_thrown;
        })
      }

      /// Rethrows an exception kept by call_noexcept(), if there is one.
      void rethrow_exception () {
        if (exception) {
          std::exception_ptr const ex = std::move (exception);
          exception = nullptr;
          std::rethrow_exception (ex);
        }
      }

      gsl::not_null<database *> const db;
      std::list<std::unique_ptr<patcher>> patches;

      /// The names which have been imported, indexed by their position in the input.
      string_mapping names;
      /// The paths which have been imported, indexed by their position in the input.
      string_mapping paths;
      /// The transaction which is being imported.
      std::unique_ptr<transaction_base> transaction;
      /// The definitions of the compilation which is being imported.
      std::vector<repo::definition> definitions;
      /// The contents of the fragment which is being imported.
      fragment_contents fragment;

      /// An exception thrown by a function passed to call_noexcept().
      std::exception_ptr exception;
    };

  } // end namespace exchange::import_ns
} // end namespace pstore

#endif // PSTORE_EXCHANGE_IMPORT_CONTEXT_HPP
