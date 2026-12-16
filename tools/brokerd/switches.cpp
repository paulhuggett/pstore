//===- tools/brokerd/switches.cpp -----------------------------------------===//
//*               _ _       _                *
//*  _____      _(_) |_ ___| |__   ___  ___  *
//* / __\ \ /\ / / | __/ __| '_ \ / _ \/ __| *
//* \__ \\ V  V /| | || (__| | | |  __/\__ \ *
//* |___/ \_/\_/ |_|\__\___|_| |_|\___||___/ *
//*                                          *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#include "switches.hpp"

#include <iostream>
#include <vector>

#include "pstore/command_line/command_line.hpp"
#include "pstore/support/utf.hpp"

using namespace pstore::command_line;
using namespace std::string_view_literals;

namespace {

  std::optional<std::string> path_option (string_opt const & path) {
    if (path.get_num_occurrences () == 0U) {
      return std::nullopt;
    }
    return path.get ();
  }

} // end anonymous namespace


std::pair<switches, int> get_switches (int const argc, tchar * argv[]) {
  argument_parser args;
  auto & record_path =
    args.add<string_opt> ("record"sv, desc{"Record received messages in the named output file"});
  args.add<alias> ("r"sv, desc{"Alias for --record"}, aliasopt{record_path});

  auto & playback_path =
    args.add<string_opt> ("playback"sv, desc{"Play back messages from the named file"});
  args.add<alias> ("p"sv, aliasopt{playback_path});

  auto & pipe_path = args.add<string_opt> (
    "pipe-path"sv, desc{"Overrides the path of the FIFO from which commands will be read"},
    meta{"path"});

  auto & num_read_threads =
    args.add<unsigned_opt> ("read-threads"sv, desc{"The number of pipe reading threads"}, init{2U});

  auto & http_port = args.add<opt<std::uint16_t>> (
    "http-port"sv, desc{"The port on which to listen for HTTPS connections"}, init{in_port_t{8080}},
    meta{"port"});
  auto & disable_http =
    args.add<bool_opt> ("disable-http"sv, desc{"Disable the HTTP server"}, init{false});
  auto & disable_tls = args.add<bool_opt> (
    "disable-tls"sv, desc{"Serve plain-text HTTP rather than HTTPS"}, init{false});
  auto & tls_cert = args.add<string_opt> (
    "tls-cert"sv,
    desc{"The path of the HTTP server's PEM certificate. By default, the broker creates its own"},
    meta{"path"});
  auto & tls_key = args.add<string_opt> (
    "tls-key"sv, desc{"The path of the PEM private key for the certificate"}, meta{"path"});

  auto & announce_http_port =
    args.add<bool_opt> (name{"announce-http-port"sv},
                        desc{"Display a message when the HTTP server is available"}, init{false});

  auto & scavenge_time =
    args.add<unsigned_opt> (name ("scavenge-time"sv),
                            desc{"The time in seconds that a message will spend in the command "
                                 "queue before being removed by the scavenger"},
                            init{4U * 60U * 60U});

  args.parse_args (argc, argv, "pstore broker agent");

  switches result;
  result.playback_path = path_option (playback_path);
  result.record_path = path_option (record_path);
  result.pipe_path = path_option (pipe_path);
  result.num_read_threads = num_read_threads.get ();
  result.announce_http_port = announce_http_port.get ();
  if (tls_cert.get ().empty () != tls_key.get ().empty ()) {
    error_stream << PSTORE_NATIVE_TEXT ("--tls-cert and --tls-key must be used together\n");
    return {std::move (result), EXIT_FAILURE};
  }
  if (disable_tls && !tls_cert.get ().empty ()) {
    error_stream << PSTORE_NATIVE_TEXT ("--disable-tls and --tls-cert can't be used together\n");
    return {std::move (result), EXIT_FAILURE};
  }
  if (!disable_http) {
    auto & http = result.http.emplace ();
    http.port = http_port.get ();
    http.use_tls = !disable_tls;
    if (!tls_cert.get ().empty ()) {
      http.certificate = http_server_options::certificate_files{tls_cert.get (), tls_key.get ()};
    }
  }
  result.scavenge_time = std::chrono::seconds{scavenge_time.get ()};
  return {std::move (result), EXIT_SUCCESS};
}
