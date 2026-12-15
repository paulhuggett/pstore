//===- tools/brokerd/http_server.hpp --------------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file http_server.hpp
/// \brief The broker's HTTP server. If PSTORE_HTTPD_LWS is off, its implementation does nothing.

#ifndef PSTORE_BROKERD_HTTP_SERVER_HPP
#define PSTORE_BROKERD_HTTP_SERVER_HPP

#include <functional>
#include <memory>

#include "pstore/http_lws/channel_container.hpp"
#include "pstore/os/descriptor.hpp"

/// Serves the broker's web pages and channels.
class http_server {
public:
  /// \param port  The port on which to listen. If 0, the system will choose an ephemeral port.
  /// \param channels  The channels to which a WebSocket client may subscribe.
  http_server (in_port_t port, pstore::http_lws::channel_container channels);
  http_server (http_server const &) = delete;
  http_server (http_server &&) = delete;

  ~http_server () noexcept;

  http_server & operator= (http_server const &) = delete;
  http_server & operator= (http_server &&) = delete;

  /// Runs the server. Returns once stop() has been called or if the server could not be started.
  ///
  /// \param notify_listening  Called with the real port number once the server is listening.
  void run (std::function<void (in_port_t)> const & notify_listening);

  /// Asks the server to exit. May be called from any thread.
  void stop ();

private:
  struct implementation;
  std::unique_ptr<implementation> impl_;
};

#endif // PSTORE_BROKERD_HTTP_SERVER_HPP
