//===- tools/brokerd/switches.hpp -------------------------*- mode: C++ -*-===//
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
#ifndef SWITCHES_HPP
#define SWITCHES_HPP

#define NOMINMAX

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <tuple>

#include "pstore/command_line/tchar.hpp"

#include "http_server.hpp"

struct switches {
  std::optional<std::string> playback_path;
  std::optional<std::string> record_path;
  std::optional<std::string> pipe_path;
  unsigned num_read_threads = 2U;
  bool announce_http_port = false;
  /// Empty if the HTTP server is disabled.
  std::optional<http_server_options> http;
  std::chrono::seconds scavenge_time{0};
};

std::pair<switches, int> get_switches (int argc, pstore::command_line::tchar * argv[]);

#endif // SWITCHES_HPP
