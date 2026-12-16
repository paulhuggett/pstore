//===- include/pstore/http/tls_identity.hpp ---------------*- mode: C++ -*-===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file tls_identity.hpp
/// \brief The certificate and private key with which a server identifies itself.

#ifndef PSTORE_HTTP_TLS_IDENTITY_HPP
#define PSTORE_HTTP_TLS_IDENTITY_HPP

#include <chrono>
#include <string>

namespace pstore::http {

  /// The PEM files which give a server its TLS identity. The paths are UTF-8 encoded.
  struct tls_identity {
    std::string certificate_path;
    std::string private_key_path;
  };

  /// Returns the self-signed identity for "localhost" that is kept in the given directory. The
  /// directory and identity are created if they don't exist. The identity is replaced if it can't
  /// be read or if it will soon expire.
  ///
  /// The private key is readable only by the current user. A client can trust the server by
  /// trusting the certificate file, which is named "cert.pem".
  ///
  /// May be called by several processes at the same time. Throws if the identity can't be created.
  ///
  /// \param directory  The UTF-8 encoded path of the directory containing the identity.
  /// \param now  The current time.
  /// \returns The paths of the certificate and private key.
  tls_identity self_signed_identity (
    std::string const & directory,
    std::chrono::system_clock::time_point now = std::chrono::system_clock::now ());

} // end namespace pstore::http

#endif // PSTORE_HTTP_TLS_IDENTITY_HPP
