//===- include/pstore/http_lws/lws_server.hpp -----------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file lws_server.hpp
/// \brief A prototype HTTP/1.1, HTTP/2, and WebSockets server built on libwebsockets.

#ifndef PSTORE_HTTP_LWS_LWS_SERVER_HPP
#define PSTORE_HTTP_LWS_LWS_SERVER_HPP

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "pstore/http/channel_container.hpp"
#include "pstore/romfs/romfs.hpp"

struct lws_context;

namespace pstore::http_lws {

  /// The PEM files which give a server its TLS identity.
  struct tls_identity {
    std::string certificate_path;
    std::string private_key_path;
  };

  struct lws_server_options {
    /// The port on which to listen. If 0, the system will choose an ephemeral port.
    in_port_t port = 8080;
    /// The address or name of the network interface on which to listen. An empty string listens on
    /// all of them.
    std::string interface_name = "127.0.0.1";
    /// If set, the server speaks only TLS (https: and wss:). Otherwise, it is plain-text.
    std::optional<tls_identity> tls;
  };

  //*  _                                      *
  //* | |_ __ _____  ___ ___ _ ___ _____ _ _  *
  //* | \ V  V (_-< (_-</ -_) '_\ V / -_) '_| *
  //* |_|\_/\_//__/ /__/\___|_|  \_/\___|_|   *
  //*                                         *
  /// All connections are serviced by the single thread that calls run(). Only stop() may be called
  /// from a different thread.
  class lws_server {
  public:
    /// \param file_system  The files to be served.
    /// \param channels  The channels to which a WebSocket client may subscribe. The channel named
    ///   "x" is published at the path "/x".
    /// \param options  Controls where and how the server listens.
    lws_server (romfs::romfs const & file_system, http::channel_container const & channels,
                lws_server_options options);
    lws_server (lws_server const &) = delete;
    lws_server (lws_server &&) = delete;

    ~lws_server () noexcept = default;

    lws_server & operator= (lws_server const &) = delete;
    lws_server & operator= (lws_server &&) = delete;

    /// Runs the server. Returns once stop() has been called and the WebSocket clients have been
    /// told that the server is going away.
    ///
    /// \param notify_listening  Called with the real port number once the server is listening.
    /// \returns False if the server could not be started, true otherwise.
    bool run (std::function<void (in_port_t)> const & notify_listening);

    /// Asks the server to exit. May be called from any thread, and before run().
    void stop ();

  private:
    romfs::romfs const & file_system_;
    http::channel_container const & channels_;
    lws_server_options const options_;

    std::atomic<bool> stopping_{false};
    /// Guards context_: stop() must not use a context that run() is destroying.
    std::mutex mut_;
    lws_context * context_ = nullptr;
  };

} // end namespace pstore::http_lws

#endif // PSTORE_HTTP_LWS_LWS_SERVER_HPP
