#===- unittests/http_lws/CMakeLists.txt ----------------------------------===//
#===----------------------------------------------------------------------===//
#
# Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
# See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
# information.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
#===----------------------------------------------------------------------===//
if (PSTORE_HTTPD_LWS)
  add_pstore_unit_test (pstore-http-lws-unit-tests test_media_type.cpp)
  target_link_libraries (pstore-http-lws-unit-tests PUBLIC pstore-http-lws)
endif ()
