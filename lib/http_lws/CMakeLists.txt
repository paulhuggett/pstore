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
    SOURCES http_date.cpp lws_server.cpp media_type.cpp
    HEADER_DIR "${PSTORE_ROOT_DIR}/include/pstore/http_lws"
    INCLUDES channel_container.hpp http_date.hpp lws_server.hpp media_type.hpp
  )
  target_link_libraries (
    pstore-http-lws PUBLIC pstore-brokerface pstore-os pstore-romfs
                           pstore-support PRIVATE websockets
  )
  add_clang_tidy_target (pstore-http-lws)
endif ()
