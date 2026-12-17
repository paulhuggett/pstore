//===- lib/exchange/import_root.cpp ---------------------------------------===//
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
#include "pstore/exchange/import_root.hpp"

namespace pstore::exchange::import_ns {

  // (ctor)
  // ~~~~~~
  root::root (not_null<context *> const ctxt)
          // TODO: check that 'version' is the first key that we see.
          : object_rule{{u8"version", &version_}, {u8"id", &id_}, {u8"transactions", ctxt.get ()}}
          , ctxt_{ctxt} {}

  // name
  // ~~~~
  gsl::czstring root::name () const noexcept {
    return "root";
  }

  // end object
  // ~~~~~~~~~~
  std::error_code root::end_object (parse_stack * const stack) noexcept {
    // Copy the values that we need: the base class pops this rule if the object is complete.
    auto * const ctxt = ctxt_.get ();
    auto const id = id_;
    if (std::error_code const erc = object_rule::end_object (stack)) {
      return erc;
    }
    return ctxt->call_noexcept ([ctxt, &id] () -> std::error_code {
      ctxt->db->set_id (id);
      return {};
    });
  }

} // end namespace pstore::exchange::import_ns
