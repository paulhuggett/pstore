#===- lib/http_lws/CMakeLists.txt -----------------------------------------===//
#===----------------------------------------------------------------------===//
#
# Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
# See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
# information.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
#===----------------------------------------------------------------------===//
# An HTTP server which is built on libwebsockets. It supports HTTP/1.1, HTTP/2, TLS, and WebSockets.
if (PSTORE_HTTPD_LWS)
  include (add_pstore)
  include (clang_tidy)
  include (libwebsockets)

  add_pstore_library (
    TARGET pstore-http-lws
    NAME http_lws
    SOURCES lws_server.cpp
    HEADER_DIR "${PSTORE_ROOT_DIR}/include/pstore/http_lws"
    INCLUDES lws_server.hpp
  )
  target_link_libraries (
    pstore-http-lws PUBLIC pstore-http pstore-romfs PRIVATE websockets
  )
  add_clang_tidy_target (pstore-http-lws)
endif ()
