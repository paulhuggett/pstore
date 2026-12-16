#===- cmake/libwebsockets.cmake -------------------------------------------===//
#===----------------------------------------------------------------------===//
#
# Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
# See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
# information.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
#===----------------------------------------------------------------------===//
include (FetchContent)

# Fetches libwebsockets and creates the "websockets" static library target.
#
# TLS is provided by SChannel on Windows and by OpenSSL elsewhere. Set
# OPENSSL_ROOT_DIR if CMake doesn't find the desired version.
if (NOT WIN32)
  # Homebrew doesn't install OpenSSL where CMake will find it.
  if (APPLE AND NOT OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR})
    find_program (PSTORE_BREW_EXECUTABLE brew DOC "The Homebrew tool's location")
    if (PSTORE_BREW_EXECUTABLE)
      execute_process (
        COMMAND "${PSTORE_BREW_EXECUTABLE}" --prefix openssl@3
        OUTPUT_VARIABLE brew_openssl
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
      )
      if (EXISTS "${brew_openssl}/include/openssl/ssl.h")
        set (OPENSSL_ROOT_DIR "${brew_openssl}"
             CACHE PATH "The directory in which OpenSSL is installed"
        )
      endif ()
    endif ()
  endif ()

  find_package (OpenSSL)
  if (NOT OPENSSL_FOUND)
    message (
      FATAL_ERROR
        "pstore's HTTP server needs OpenSSL's headers and libraries. Install them (the package is "
        "named libssl-dev on Debian and Ubuntu, openssl-devel on Fedora, and openssl@3 in "
        "Homebrew), set OPENSSL_ROOT_DIR to their location, or set PSTORE_HTTPD_LWS to Off to "
        "build without the server."
    )
  endif ()
endif ()

# The features that we need.
set (LWS_WITH_HTTP2 Yes CACHE BOOL "Compile with server support for HTTP/2")
set (LWS_ROLE_WS Yes CACHE BOOL "Compile with support for websockets")
set (LWS_WITH_SSL Yes CACHE BOOL "Include SSL support")
set (LWS_WITH_STATIC Yes CACHE BOOL "Build the static version of the library")
set (LWS_STATIC_PIC Yes CACHE BOOL "Build the static version of the library with position-independent code")

# HTTP/3 would make GnuTLS a requirement on macOS and Linux.
set (LWS_WITH_HTTP3 No CACHE BOOL "Compile with support for HTTP/3")

# Keep the rest of the library's extensive feature set out of the build.
foreach (
  feature
  CONMON
  JPEG
  LHP
  MINIMAL_EXAMPLES
  SECURE_STREAMS
  SHARED
  SYS_ASYNC_DNS
  SYS_INFO
  SYS_SMD
  UPNG
)
  set (LWS_WITH_${feature} No CACHE BOOL "Disabled by pstore")
endforeach ()
# The library's SChannel code doesn't compile without the client which, in turn,
# needs the library's JSON parser (LEJP).
if (WIN32)
  set (lws_client Yes)
  set (lws_without_client No)
else ()
  set (lws_client No)
  set (lws_without_client Yes)
endif ()
set (LWS_WITHOUT_CLIENT ${lws_without_client} CACHE BOOL "Don't build the client part of the library")
set (LWS_WITH_LEJP ${lws_client} CACHE BOOL "Build the library's JSON parser")
set (LWS_WITHOUT_TESTAPPS Yes CACHE BOOL "Don't build the libwebsocket-test-apps")
set (DISABLE_WERROR Yes CACHE BOOL "Avoid treating compiler warnings as fatal errors")

FetchContent_Declare (
  libwebsockets
  GIT_REPOSITORY https://github.com/warmcat/libwebsockets.git
  GIT_TAG ded49e2feb7e159b0aecfd983172614516935b5f # v5.1-stable, 2026-11-25
)
FetchContent_MakeAvailable (libwebsockets)

# Treat the library's headers as system headers so that pstore's (very strict)
# warning settings are not applied to third-party code. The directory containing
# the OpenSSL headers is deliberately omitted: system directories are searched
# last, so a different version of OpenSSL could be found in (for example)
# /usr/local/include.
get_target_property (lws_include_dirs websockets INTERFACE_INCLUDE_DIRECTORIES)
set (lws_system_include_dirs)
foreach (dir IN LISTS lws_include_dirs)
  string (FIND "${dir}" "${libwebsockets_SOURCE_DIR}" in_source_dir)
  string (FIND "${dir}" "${libwebsockets_BINARY_DIR}" in_binary_dir)
  if (in_source_dir GREATER_EQUAL 0 OR in_binary_dir GREATER_EQUAL 0)
    list (APPEND lws_system_include_dirs "${dir}")
  endif ()
endforeach ()
set_target_properties (
  websockets PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES
                        "${lws_system_include_dirs}"
)
