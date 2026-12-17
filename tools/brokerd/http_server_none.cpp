//===- tools/brokerd/http_server_none.cpp ---------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file http_server.cpp
/// \file http_server_none.cpp
/// \brief Stands in for the broker's HTTP server if pstore was built without one.

#include "http_server.hpp"

#include "pstore/os/logging.hpp"

struct http_server::implementation {};

http_server::http_server (http_server_options const & /*options*/,
                          pstore::http::channel_container /*channels*/) {}

http_server::~http_server () noexcept = default;

void http_server::run (std::function<void (in_port_t)> const & /*notify_listening*/) {
  log (pstore::logger::priority::notice, "This broker was built without an HTTP server");
}

void http_server::stop () {
  // There's nothing to stop.
}
