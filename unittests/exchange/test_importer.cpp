//===- unittests/exchange/test_importer.cpp -------------------------------===//
//*  _                            _             *
//* (_)_ __ ___  _ __   ___  _ __| |_ ___ _ __  *
//* | | '_ ` _ \| '_ \ / _ \| '__| __/ _ \ '__| *
//* | | | | | | | |_) | (_) | |  | ||  __/ |    *
//* |_|_| |_| |_| .__/ \___/|_|   \__\___|_|    *
//*             |_|                             *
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

  /// A rule which parses an empty object and throws once the object is complete. Like the rules
  /// for definitions, fixups, and so on, it does so from a function which is noexcept.
  class throwing_rule final : public object_rule<0> {
  public:
    using value_type = context;

    explicit throwing_rule (not_null<context *> const ctxt)
            : ctxt_{ctxt} {
      this->set_properties ({});
    }

    pstore::gsl::czstring name () const noexcept override { return "throwing rule"; }
    std::error_code end_object (parse_stack * const stack) noexcept override {
      auto * const ctxt = ctxt_.get ();
      if (std::error_code const erc = object_rule::end_object (stack)) {
        return erc;
      }
      return ctxt->call_noexcept ([] () -> std::error_code { throw test_exception{}; });
    }

  private:
    not_null<context *> ctxt_;
  };

  class Importer : public testing::Test {
  public:
    Importer ()
            : db_{store_.file ()} {
      db_.set_vacuum_mode (pstore::database::vacuum_mode::disabled);
    }

  private:
    in_memory_store store_;
    pstore::database db_;

  protected:
    context ctxt_{&db_};
  };

} // end anonymous namespace

TEST_F (Importer, ExceptionReachesTheCaller) {
  importer<throwing_rule> parser{&ctxt_};
  EXPECT_THROW (parser.input (as_u8_view ("{}")), test_exception);

  // The parse has failed and the exception is not thrown a second time.
  EXPECT_TRUE (parser.has_error ());
  EXPECT_EQ (parser.last_error (), make_error_code (error::exception_thrown));
  EXPECT_NO_THROW (parser.eof ());
}

#endif // PSTORE_EXCEPTIONS
