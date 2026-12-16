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

#ifdef _WIN32
#  define NOMINMAX
#  define WIN32_LEAN_AND_MEAN
#endif

#include "http_server.hpp"

#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <pwd.h>
#  include <unistd.h>
#endif

#include "pstore/http/lws_server.hpp"
#include "pstore/os/logging.hpp"
#include "pstore/support/utf.hpp"

extern pstore::romfs::romfs fs;

namespace {

  // identity directory
  // ~~~~~~~~~~~~~~~~~~
  /// Returns the per-user directory in which the broker keeps its self-signed certificate.
  ///
  /// \note tools/broker_ui/main.js must look for the certificate in the same place.
  std::string identity_directory () {
#ifdef _WIN32
    static constexpr auto * const name = L"LOCALAPPDATA";
    std::wstring base (std::size_t{32767}, L'\0'); // The longest possible environment variable.
    base.resize (
      ::GetEnvironmentVariableW (name, base.data (), static_cast<DWORD> (base.length ())));
    if (base.empty ()) {
      throw std::runtime_error ("LOCALAPPDATA is not set");
    }
    return pstore::utf::win32::to8 (base) + R"(\pstore\broker)";
#else
    std::string home;
    if (char const * const var = std::getenv ("HOME")) {
      home = var;
    }
    if (home.empty ()) {
      if (passwd const * const user = ::getpwuid (::geteuid ())) {
        home = user->pw_dir;
      }
    }
    if (home.empty ()) {
      throw std::runtime_error ("Could not find the user's home directory");
    }
    return home + "/.pstore/broker";
#endif
  }

  // server options
  // ~~~~~~~~~~~~~~
  pstore::http::lws_server_options server_options (http_server_options const & options) {
    pstore::http::lws_server_options result;
    result.port = options.port;
    if (options.use_tls) {
      result.tls = options.certificate
                     ? pstore::http::tls_identity{options.certificate->certificate,
                                                  options.certificate->private_key}
                     : pstore::http::self_signed_identity (identity_directory ());
      log (pstore::logger::priority::notice, "HTTPS certificate: ", result.tls->certificate_path);
    }
    return result;
  }

} // end anonymous namespace

struct http_server::implementation {
  implementation (http_server_options const & options, pstore::http::channel_container c)
          : channels{std::move (c)}
          , server{fs, channels, server_options (options)} {}

  pstore::http::channel_container const channels; // Must be first: the server refers to it.
  pstore::http::lws_server server;
};

http_server::http_server (http_server_options const & options,
                          pstore::http::channel_container channels) {
  // The broker continues without an HTTP server if there's no certificate. Don't fall back to
  // plain-text.
  try {
    impl_ = std::make_unique<implementation> (options, std::move (channels));
  } catch (std::exception const & ex) {
    log (pstore::logger::priority::error, "The HTTP server is not available: ", ex.what ());
  }
}

http_server::~http_server () noexcept = default;

void http_server::run (std::function<void (in_port_t)> const & notify_listening) {
  if (impl_ == nullptr) {
    return;
  }
  // If this fails, the reason has been logged. The broker continues without an HTTP server.
  impl_->server.run (notify_listening);
}

void http_server::stop () {
  if (impl_ != nullptr) {
    impl_->server.stop ();
  }
}
