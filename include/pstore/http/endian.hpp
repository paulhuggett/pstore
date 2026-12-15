//===- include/pstore/http/endian.hpp ---------------------*- mode: C++ -*-===//
//*                 _ _              *
//*   ___ _ __   __| (_) __ _ _ __   *
//*  / _ \ '_ \ / _` | |/ _` | '_ \  *
//* |  __/ | | | (_| | | (_| | | | | *
//*  \___|_| |_|\__,_|_|\__,_|_| |_| *
//*                                  *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file endian.hpp
/// \brief Network/host byte swapping.

#ifndef PSTORE_HTTP_ENDIAN_HPP
#define PSTORE_HTTP_ENDIAN_HPP

#include <bit>
#include <cstdint>

#include "pstore/config/config.hpp"

#ifdef _WIN32
#  include <winsock2.h>
#else
#  include <arpa/inet.h>

#  ifdef PSTORE_HAVE_BYTESWAP_H
#    include <byteswap.h>
#  endif
#  ifdef PSTORE_HAVE_SYS_ENDIAN_H
#    include <sys/endian.h>
#  endif

#endif

namespace pstore::http {

  template <typename T>
  T network_to_host (T x) noexcept;
  template <>
  inline std::uint16_t network_to_host<std::uint16_t> (std::uint16_t const x) noexcept {
    return ntohs (x); // NOLINT
  }
  template <>
  inline std::uint32_t network_to_host<std::uint32_t> (std::uint32_t const x) noexcept {
    return ntohl (x); // NOLINT
  }
  template <>
  inline std::uint64_t network_to_host<std::uint64_t> (std::uint64_t const x) noexcept {
    if constexpr (std::endian::native == std::endian::big) {
      return x;
    } else {
#ifdef PSTORE_HAVE_BYTESWAP_H
      return bswap_64 (x);
#elif defined(PSTORE_HAVE_SYS_ENDIAN_H)
      return bswap64 (x);
#else
      return ntohll (x); // NOLINT
#endif // PSTORE_HAVE_BYTESWAP_H
    }
  }


  template <typename T>
  T host_to_network (T x) noexcept;
  template <>
  inline std::uint16_t host_to_network<std::uint16_t> (std::uint16_t const x) noexcept {
    return htons (x); // NOLINT
  }
  template <>
  inline std::uint32_t host_to_network<std::uint32_t> (std::uint32_t const x) noexcept {
    return htonl (x); // NOLINT
  }
  template <>
  inline std::uint64_t host_to_network<std::uint64_t> (std::uint64_t const x) noexcept {
    if constexpr (std::endian::native == std::endian::big) {
      return x;
    } else {
#ifdef PSTORE_HAVE_BYTESWAP_H
      return bswap_64 (x);
#elif defined(PSTORE_HAVE_SYS_ENDIAN_H)
      return bswap64 (x);
#else
      return ntohll (x); // NOLINT
#endif // PSTORE_HAVE_BYTESWAP_H
    }
  }

} // end namespace pstore::http

#endif // PSTORE_HTTP_ENDIAN_HPP
