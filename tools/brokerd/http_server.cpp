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
/// \brief An implementation of the broker's HTTP server which uses the pstore-http library.

#include "http_server.hpp"

#include <optional>
#include <utility>

#include "pstore/http/quit.hpp"
#include "pstore/http/server.hpp"
#include "pstore/http/server_status.hpp"

extern pstore::romfs::romfs fs;

struct http_server::implementation {
  implementation (in_port_t const port, pstore::http::channel_container c)
          : channels{std::move (c)}
          , status{std::in_place, port} {}

  pstore::http::channel_container const channels;
  std::optional<pstore::http::server_status> status;
};

http_server::http_server (in_port_t const port, pstore::http::channel_container channels)
        : impl_{std::make_unique<implementation> (port, std::move (channels))} {}

http_server::~http_server () noexcept = default;

void http_server::run (std::function<void (in_port_t)> const & notify_listening) {
  pstore::http::server (fs, &*impl_->status, impl_->channels, notify_listening);
}

void http_server::stop () {
  pstore::http::quit (&impl_->status);
}
