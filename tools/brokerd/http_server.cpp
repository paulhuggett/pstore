//===- tools/brokerd/http_server.cpp --------------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file http_server.cpp
/// \brief An implementation of the broker's HTTP server which uses libwebsockets.

#include "http_server.hpp"

#include <utility>

#include "pstore/http_lws/lws_server.hpp"

extern pstore::romfs::romfs fs;

struct http_server::implementation {
  implementation (in_port_t const port, pstore::http_lws::channel_container c)
          : channels{std::move (c)}
          , server{fs, channels, options (port)} {}

  static pstore::http_lws::lws_server_options options (in_port_t const port) {
    pstore::http_lws::lws_server_options result;
    result.port = port;
    return result;
  }

  pstore::http_lws::channel_container const channels; // Must be first: the server refers to it.
  pstore::http_lws::lws_server server;
};

http_server::http_server (in_port_t const port, pstore::http_lws::channel_container channels)
        : impl_{std::make_unique<implementation> (port, std::move (channels))} {}

http_server::~http_server () noexcept = default;

void http_server::run (std::function<void (in_port_t)> const & notify_listening) {
  // If this fails, the reason has been logged. The broker continues without an HTTP server.
  impl_->server.run (notify_listening);
}

void http_server::stop () {
  impl_->server.stop ();
}
