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
/// \brief The broker's HTTP server. If PSTORE_HTTPD is off, its implementation does nothing.

#ifndef PSTORE_BROKERD_HTTP_SERVER_HPP
#define PSTORE_BROKERD_HTTP_SERVER_HPP

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "pstore/http/channel_container.hpp"
#include "pstore/os/descriptor.hpp"

struct http_server_options {
  /// The PEM files with which the server identifies itself.
  struct certificate_files {
    std::string certificate;
    std::string private_key;
  };

  /// The port on which to listen. If 0, the system will choose an ephemeral port.
  in_port_t port = 8080;
  /// If true, the server speaks only TLS (https: and wss:). Otherwise, it is plain-text.
  bool use_tls = true;
  /// If not set, a TLS server uses a self-signed certificate which is created when first needed.
  std::optional<certificate_files> certificate;
};

/// Serves the broker's web pages and channels.
class http_server {
public:
  /// \param options  Controls where and how the server listens.
  /// \param channels  The channels to which a WebSocket client may subscribe.
  http_server (http_server_options const & options, pstore::http::channel_container channels);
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
