//===- include/pstore/http_lws/channel_container.hpp ----------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file channel_container.hpp
/// \brief Defines the collection of channels to which an HTTP server's WebSocket clients may
/// subscribe.

#ifndef PSTORE_HTTP_LWS_CHANNEL_CONTAINER_HPP
#define PSTORE_HTTP_LWS_CHANNEL_CONTAINER_HPP

#include <string>
#include <tuple>
#include <unordered_map>

#include "pstore/brokerface/pubsub.hpp"
#include "pstore/os/signal_cv.hpp"
#include "pstore/support/gsl.hpp"

namespace pstore::http_lws {

  using channel_container_entry =
    std::tuple<gsl::not_null<brokerface::channel<descriptor_condition_variable> *>,
               gsl::not_null<descriptor_condition_variable *>>;
  using channel_container = std::unordered_map<std::string, channel_container_entry>;

} // end namespace pstore::http_lws

#endif // PSTORE_HTTP_LWS_CHANNEL_CONTAINER_HPP
