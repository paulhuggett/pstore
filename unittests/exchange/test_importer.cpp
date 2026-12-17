//===- unittests/exchange/test_importer.cpp -------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/exchange/import_rule.hpp"

// Standard library includes
#include <stdexcept>

// 3rd party includes
#include <gtest/gtest.h>

// Local includes
#include "empty_store.hpp"

#ifdef PSTORE_EXCEPTIONS

namespace {

  using namespace pstore::exchange::import_ns;

  class test_exception final : public std::runtime_error {
  public:
    test_exception ()
            : std::runtime_error{"test exception"} {}
  };

  /// A rule which parses an empty object and can throw once the object is complete.
  class throwing_rule final : public object_rule<0> {
  public:
    using value_type = context;

    throwing_rule (not_null<context *> const, bool const should_throw)
            : should_throw_{should_throw} {
      this->set_properties ({});
    }

    pstore::gsl::czstring name () const noexcept override { return "throwing rule"; }
    std::error_code end_object (parse_stack * const stack) override {
      auto const should_throw = should_throw_;
      if (std::error_code const erc = object_rule::end_object (stack)) {
        return erc;
      }
      if (should_throw) {
        throw test_exception{};
      }
      return {};
    }

  private:
    bool should_throw_;
  };

} // end anonymous namespace

TEST (Importer, ExceptionReachesTheCaller) {
  in_memory_store store;
  pstore::database db{store.file ()};
  db.set_vacuum_mode (pstore::database::vacuum_mode::disabled);

  context ctxt{&db};
  importer<throwing_rule> parser{&ctxt, true};
  EXPECT_THROW (parser.input (as_u8_view ("{}")), test_exception);
}

TEST (Importer, NoException) {
  in_memory_store store;
  pstore::database db{store.file ()};
  db.set_vacuum_mode (pstore::database::vacuum_mode::disabled);

  context ctxt{&db};
  importer<throwing_rule> parser{&ctxt, false};
  EXPECT_NO_THROW (parser.input (as_u8_view ("{}")).eof ());
  EXPECT_FALSE (parser.has_error ()) << "JSON error was: " << parser.last_error ().message ();
}

#endif // PSTORE_EXCEPTIONS
