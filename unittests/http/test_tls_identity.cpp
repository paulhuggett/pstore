//===- unittests/http/test_tls_identity.cpp -------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "pstore/http/tls_identity.hpp"

// Standard library includes
#include <filesystem>
#include <fstream>
#include <iterator>

// 3rd party
#include <gmock/gmock.h>

// pstore
#include "pstore/os/file.hpp"
#include "pstore/support/random.hpp"

namespace fs = std::filesystem;

using testing::HasSubstr;
using testing::StartsWith;

namespace {

  class TlsIdentity : public testing::Test {
  protected:
    TlsIdentity () {
      pstore::random_generator<unsigned> rng;
      root_ = fs::path{pstore::file::file_handle::get_temporary_directory ()} /
              ("pstore-tls-" + std::to_string (rng.get ()));
      // Neither the directory nor its parent exists.
      directory_ = root_ / "parent" / "identity";
    }
    void SetUp () override {
      // The temporary directory may be writable by other users. Don't use a directory that someone
      // else made and don't let them into ours.
      ASSERT_TRUE (fs::create_directory (root_)) << root_ << " already exists";
      owns_root_ = true;
      fs::permissions (root_, fs::perms::owner_all);
    }
    ~TlsIdentity () override {
      if (owns_root_) {
        std::error_code ec;
        fs::remove_all (root_, ec);
      }
    }

    static std::string contents (fs::path const & path) {
      std::ifstream is{path, std::ios::binary};
      return {std::istreambuf_iterator<char>{is}, std::istreambuf_iterator<char>{}};
    }
    pstore::http::tls_identity get (std::chrono::hours const later = std::chrono::hours{0}) const {
      return pstore::http::self_signed_identity (directory_.string (),
                                                 std::chrono::system_clock::now () + later);
    }
    fs::path certificate () const { return directory_ / "cert.pem"; }
    fs::path private_key () const { return directory_ / "key.pem"; }

    fs::path root_;
    fs::path directory_;
    bool owns_root_ = false;
  };

} // end anonymous namespace

TEST_F (TlsIdentity, Created) {
  pstore::http::tls_identity const identity = this->get ();
  EXPECT_EQ (fs::path{identity.certificate_path}, this->certificate ());
  EXPECT_EQ (fs::path{identity.private_key_path}, this->private_key ());
  EXPECT_THAT (contents (this->certificate ()), StartsWith ("-----BEGIN CERTIFICATE-----\n"));
  EXPECT_THAT (contents (this->certificate ()), HasSubstr ("\n-----END CERTIFICATE-----\n"));
  EXPECT_THAT (contents (this->private_key ()), StartsWith ("-----BEGIN EC PRIVATE KEY-----\n"));
}

#ifndef _WIN32
TEST_F (TlsIdentity, OnlyOwnerCanReadPrivateKey) {
  this->get ();
  EXPECT_EQ (fs::status (directory_).permissions (), fs::perms::owner_all);
  EXPECT_EQ (fs::status (this->private_key ()).permissions (),
             fs::perms::owner_read | fs::perms::owner_write);
}
#endif // !_WIN32

TEST_F (TlsIdentity, Reused) {
  this->get ();
  std::string const certificate = contents (this->certificate ());
  std::string const private_key = contents (this->private_key ());
  this->get (std::chrono::hours{24} * 300);
  EXPECT_EQ (contents (this->certificate ()), certificate);
  EXPECT_EQ (contents (this->private_key ()), private_key);
}

TEST_F (TlsIdentity, RenewedBeforeExpiry) {
  this->get ();
  std::string const certificate = contents (this->certificate ());
  std::string const private_key = contents (this->private_key ());
  this->get (std::chrono::hours{24} * 340);
  EXPECT_NE (contents (this->certificate ()), certificate);
  EXPECT_NE (contents (this->private_key ()), private_key);
}

TEST_F (TlsIdentity, ReplacedIfCertificateIsBad) {
  this->get ();
  std::string const private_key = contents (this->private_key ());
  std::ofstream{this->certificate (), std::ios::trunc} << "not a certificate";
  this->get ();
  EXPECT_THAT (contents (this->certificate ()), StartsWith ("-----BEGIN CERTIFICATE-----\n"));
  EXPECT_NE (contents (this->private_key ()), private_key);
}

TEST_F (TlsIdentity, ReplacedIfPrivateKeyIsMissing) {
  this->get ();
  std::string const certificate = contents (this->certificate ());
  fs::remove (this->private_key ());
  this->get ();
  EXPECT_NE (contents (this->certificate ()), certificate);
  EXPECT_TRUE (fs::exists (this->private_key ()));
}

TEST_F (TlsIdentity, ThrowsIfDirectoryCannotBeCreated) {
  std::ofstream{root_ / "parent"} << "a file where the directory should be";
  EXPECT_ANY_THROW (this->get ());
}
