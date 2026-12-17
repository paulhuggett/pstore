//===- lib/http/tls_identity.cpp ------------------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file tls_identity.cpp
/// \brief The certificate and private key with which a server identifies itself.

#ifdef _WIN32
#  define NOMINMAX
#  define WIN32_LEAN_AND_MEAN
#endif

#include "pstore/http/tls_identity.hpp"

// Standard library includes
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string_view>

#ifndef _WIN32
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

// 3rd party
#include <libwebsockets.h>

// pstore
#include "pstore/os/file.hpp"
#include "pstore/support/base64.hpp"
#include "pstore/support/error.hpp"

namespace fs = std::filesystem;

namespace {

  using days = std::chrono::duration<int, std::ratio<86400>>;

  /// How long a new certificate lasts.
  constexpr auto validity = days{365};
  /// A certificate that has less than this time remaining is replaced.
  constexpr auto renew_before = days{30};

  fs::path from_utf8 (std::string const & str) {
    return {std::u8string{std::begin (str), std::end (str)}};
  }
  std::string to_utf8 (fs::path const & path) {
    std::u8string const str = path.u8string ();
    return {std::begin (str), std::end (str)};
  }

  enum class access { owner, everyone };

  /// Writes a new file. Fails if the file already exists.
  void write_new_file (fs::path const & path, std::string const & contents, access const who) {
#ifdef _WIN32
    // The user's local application data isn't accessible to other (unprivileged) users.
    (void) who;
#else
    // The file must never be readable by others, even when it's empty, so set its permissions as
    // it's created.
    mode_t const mode =
      who == access::owner ? S_IRUSR | S_IWUSR : S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH;
    int const fd = ::open (path.c_str (), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode); // NOLINT
    if (fd < 0) {
      raise (pstore::errno_erc{errno}, "Could not create " + to_utf8 (path));
    }
    ::close (fd);
#endif
    std::ofstream os{path, std::ios::binary | std::ios::trunc};
    os << contents;
    os.close ();
    if (!os) {
      throw std::runtime_error ("Could not write " + to_utf8 (path));
    }
  }

  std::string to_pem (std::string_view const label, std::uint8_t const * const der,
                      std::size_t const length) {
    std::string base64;
    pstore::to_base64 (der, der + length, std::back_inserter (base64));

    std::string result = "-----BEGIN " + std::string{label} + "-----\n";
    constexpr auto line_length = std::size_t{64};
    for (auto pos = std::size_t{0}; pos < base64.length (); pos += line_length) {
      result += base64.substr (pos, line_length) + '\n';
    }
    return result + "-----END " + std::string{label} + "-----\n";
  }

  /// Returns true if the certificate can be read and won't soon expire.
  bool is_current (fs::path const & certificate, std::chrono::system_clock::time_point const now) {
    std::ifstream is{certificate, std::ios::binary};
    std::string const pem{std::istreambuf_iterator<char>{is}, std::istreambuf_iterator<char>{}};
    if (!is || pem.empty ()) {
      return false;
    }

    lws_x509_cert * cert = nullptr;
    if (lws_x509_create (&cert) != 0) {
      return false;
    }
    auto const destroy = [] (lws_x509_cert * c) { lws_x509_destroy (&c); };
    std::unique_ptr<lws_x509_cert, decltype (destroy)> const owner{cert, destroy};
    // The length must include the terminating null character.
    if (lws_x509_parse_from_pem (cert, pem.c_str (), pem.length () + 1) != 0) {
      return false;
    }
    auto const get_time = [cert] (lws_tls_cert_info const type) {
      lws_tls_cert_info_results result{};
      return lws_x509_info (cert, type, &result, 0) == 0
               ? std::optional{std::chrono::system_clock::from_time_t (result.time)}
               : std::nullopt;
    };
    auto const from = get_time (LWS_TLS_CERT_INFO_VALIDITY_FROM);
    auto const to = get_time (LWS_TLS_CERT_INFO_VALIDITY_TO);
    return from && to && *from <= now && now + renew_before < *to;
  }

  /// Creates a new identity, replacing any that already exists.
  void create (fs::path const & certificate, fs::path const & private_key) {
    lws_x509_cert_gen_info info{};
    info.san = "localhost";
    info.curve_name = "P-256";
    info.is_server = 1;
    info.validity_days = validity.count ();

    std::uint8_t * cert_der = nullptr;
    auto cert_length = std::size_t{0};
    std::uint8_t * key_der = nullptr;
    auto key_length = std::size_t{0};
    if (lws_x509_create_cert (nullptr, &cert_der, &cert_length, &key_der, &key_length, &info) !=
        0) {
      throw std::runtime_error ("Could not create a TLS certificate");
    }
    auto const release = [] (std::uint8_t * const p) { std::free (p); }; // NOLINT
    std::unique_ptr<std::uint8_t, decltype (release)> const cert_owner{cert_der, release};
    std::unique_ptr<std::uint8_t, decltype (release)> const key_owner{key_der, release};

    // The certificate is the first to be removed and the last to appear. If we're interrupted, it
    // will be missing and we'll start again next time: there's never a certificate with the wrong
    // key.
    fs::path incomplete = certificate;
    incomplete += ".new";
    fs::remove (certificate);
    fs::remove (private_key);
    fs::remove (incomplete);
    write_new_file (private_key, to_pem ("EC PRIVATE KEY", key_der, key_length), access::owner);
    write_new_file (incomplete, to_pem ("CERTIFICATE", cert_der, cert_length), access::everyone);
    fs::rename (incomplete, certificate);
  }

} // end anonymous namespace

namespace pstore::http {

  tls_identity self_signed_identity (std::string const & directory,
                                     std::chrono::system_clock::time_point const now) {
    fs::path const dir = from_utf8 (directory);
    if (fs::create_directories (dir)) {
      fs::permissions (dir, fs::perms::owner_all);
    }
    fs::path const certificate = dir / "cert.pem";
    fs::path const private_key = dir / "key.pem";

    // Only one process at a time may check or create the files.
    file::file_handle lock_file{to_utf8 (dir / "lock")};
    lock_file.open (file::file_handle::create_mode::open_always,
                    file::file_handle::writable_mode::read_write);
    file::range_lock file_lock{&lock_file, 0U /*offset*/, 1U /*size*/,
                               file::file_base::lock_kind::exclusive_write};
    std::scoped_lock<file::range_lock> const lock{file_lock};

    if (!fs::exists (private_key) || !is_current (certificate, now)) {
      create (certificate, private_key);
    }
    return {to_utf8 (certificate), to_utf8 (private_key)};
  }

} // end namespace pstore::http
