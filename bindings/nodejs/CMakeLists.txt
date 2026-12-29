#===- bindings/nodejs/CMakeLists.txt --------------------------------------===//
#*   ____ __  __       _        _     _     _        *
#*  / ___|  \/  | __ _| | _____| |   (_)___| |_ ___  *
#* | |   | |\/| |/ _` | |/ / _ \ |   | / __| __/ __| *
#* | |___| |  | | (_| |   <  __/ |___| \__ \ |_\__ \ *
#*  \____|_|  |_|\__,_|_|\_\___|_____|_|___/\__|___/ *
#*                                                   *
#===----------------------------------------------------------------------===//
#
# Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
# See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
# information.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
#===----------------------------------------------------------------------===//

# This is a top-level project which is configured by cmake-js
# <https://github.com/cmake-js/cmake-js>: use "npm install" or "npm run build"
# rather than running cmake directly. It builds the parts of pstore that it needs
# from the source tree in which it lives.

cmake_minimum_required (VERSION 3.15)
project (pstore-native LANGUAGES C CXX)

if (NOT CMAKE_JS_VERSION)
  message (
    FATAL_ERROR "The Node.js bindings must be built with cmake-js (npm run build)"
  )
endif ()

# cmake-js selects the static MSVC runtime library with
# CMAKE_MSVC_RUNTIME_LIBRARY. That's ignored without policy CMP0091 which isn't
# enabled by the CMake version required by pstore itself.
set (CMAKE_POLICY_DEFAULT_CMP0091 NEW)

# Add the pstore libraries and tools. EXCLUDE_FROM_ALL means that we only build
# those on which the bindings depend. There's no need for the HTTP server and
# hence for OpenSSL.
set (PSTORE_HTTPD Off CACHE BOOL "Build pstore-httpd")
add_subdirectory (
  "${CMAKE_CURRENT_SOURCE_DIR}/../.." "${CMAKE_CURRENT_BINARY_DIR}/pstore"
  EXCLUDE_FROM_ALL
)

add_library (
  pstore-native SHARED src/database.cpp src/database.hpp ${CMAKE_JS_SRC}
)
set_target_properties (
  pstore-native
  PROPERTIES CXX_STANDARD "${pstore_cxx_version}"
             CXX_STANDARD_REQUIRED Yes
             CXX_EXTENSIONS Off
             PREFIX ""
             SUFFIX ".node"
)
target_compile_definitions (
  pstore-native
  PRIVATE # Node-API version 8 is available in all supported Node.js releases.
          NAPI_VERSION=8
          # Turn any C++ exception, including those raised by pstore, into a
          # JavaScript exception.
          NODE_ADDON_API_CPP_EXCEPTIONS_ALL
)
# pstore adds the directory containing its generated config.hpp to the include path
# with directory scope, so it isn't inherited by linking with pstore-core.
get_directory_property (
  pstore_config_dir DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/../.."
  DEFINITION PSTORE_CONFIG_DIR
)
target_include_directories (pstore-native PRIVATE "${pstore_config_dir}")
target_include_directories (pstore-native SYSTEM PRIVATE ${CMAKE_JS_INC})
target_link_libraries (pstore-native PRIVATE pstore-core ${CMAKE_JS_LIB})

# The tests need a tool with which to create stores. This is pstore-write under
# another name: building the original also builds and runs the C++ unit tests.
set (write_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/write")
add_pstore_executable (
  pstore-js-write EXCLUDE_FROM_ALL
  "${write_dir}/error.cpp" "${write_dir}/main.cpp" "${write_dir}/switches.cpp"
  "${write_dir}/to_value_pair.cpp"
)
set_target_properties (
  pstore-js-write PROPERTIES RUNTIME_OUTPUT_DIRECTORY
                             "${CMAKE_CURRENT_BINARY_DIR}/bin"
)
target_include_directories (pstore-js-write PRIVATE "${pstore_config_dir}")
target_link_libraries (
  pstore-js-write PRIVATE pstore-core pstore-command-line
)

if (MSVC AND CMAKE_JS_NODELIB_DEF AND CMAKE_JS_NODELIB_TARGET)
  # Generate node.lib
  execute_process (
    COMMAND ${CMAKE_AR} /def:${CMAKE_JS_NODELIB_DEF}
            /out:${CMAKE_JS_NODELIB_TARGET} ${CMAKE_STATIC_LINKER_FLAGS}
  )
endif ()
