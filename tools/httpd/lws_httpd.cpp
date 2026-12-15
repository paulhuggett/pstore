//===- tools/httpd/lws_httpd.cpp ------------------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file lws_httpd.cpp
/// \brief The entry point for pstore-httpd when it is built with libwebsockets.

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <iostream>
#include <mutex>
#include <thread>

#include "pstore/command_line/command_line.hpp"
#include "pstore/command_line/tchar.hpp"
#include "pstore/http_lws/lws_server.hpp"
#include "pstore/os/logging.hpp"
#include "pstore/os/signal_cv.hpp"
#include "pstore/os/signal_helpers.hpp"
#include "pstore/os/thread.hpp"
#include "pstore/os/wsa_startup.hpp"
#include "pstore/romfs/romfs.hpp"

extern pstore::romfs::romfs fs;

using namespace pstore::command_line;
using namespace std::string_view_literals;

namespace {

  pstore::signal_cv quit_cv;

  void on_signal (int const signo) {
    pstore::errno_saver const saver;
    quit_cv.notify_all (signo);
  }

  /// Publishes the number of seconds for which the program has been running, like the broker.
  class uptime {
  public:
    uptime ()
            : thread_{[this] () { this->thread_entry (); }} {}
    uptime (uptime const &) = delete;
    uptime (uptime &&) = delete;

    ~uptime () noexcept {
      {
        std::scoped_lock<std::mutex> const lock{mut_};
        done_ = true;
      }
      done_cv_.notify_all ();
      thread_.join ();
    }

    uptime & operator= (uptime const &) = delete;
    uptime & operator= (uptime &&) = delete;

    pstore::http::channel_container_entry entry () { return {&channel_, &channel_cv_}; }

  private:
    void thread_entry () {
      pstore::threads::set_name ("uptime");
      auto until = std::chrono::steady_clock::now ();
      auto seconds = 0U;
      std::unique_lock<std::mutex> lock{mut_};
      while (!done_cv_.wait_until (lock, until += std::chrono::seconds{1},
                                   [this] () { return done_; })) {
        ++seconds;
        channel_.publish ("{ \"uptime\": " + std::to_string (seconds) + " }");
      }
    }

    pstore::descriptor_condition_variable channel_cv_;
    pstore::brokerface::channel<pstore::descriptor_condition_variable> channel_{&channel_cv_};

    std::mutex mut_;
    std::condition_variable done_cv_;
    bool done_ = false;
    std::thread thread_; // Must be last: the thread uses the other members.
  };

} // end anonymous namespace

#ifdef _WIN32
int _tmain (int argc, TCHAR * argv[]) {
#else
int main (int argc, char * argv[]) {
#endif
  int exit_code = EXIT_SUCCESS;

#ifdef _WIN32
  pstore::wsa_startup startup;
  if (!startup.started ()) {
    std::cerr << "WSAStartup() failed\n";
    return EXIT_FAILURE;
  }
#else
  signal (SIGPIPE, SIG_IGN);
#endif // _WIN32

  PSTORE_TRY {
    argument_parser args;
    auto & http_port = args.add<opt<in_port_t>> (
      "port"sv, desc ("The port number on which the server will listen"), init (in_port_t{8080}));
    args.add<alias> ("p"sv, aliasopt (http_port));
    auto & interface_name = args.add<string_opt> (
      "interface"sv,
      desc ("The address or name of the network interface on which to listen, or 'any'"),
      init ("127.0.0.1"));
    auto & certificate =
      args.add<string_opt> ("tls-cert"sv, desc ("The path of a PEM certificate. Enables TLS."));
    auto & private_key = args.add<string_opt> (
      "tls-key"sv, desc ("The path of the PEM private key for the TLS certificate"));

    args.parse_args (argc, argv,
                     "pstore httpd: A basic HTTP/WS server for testing libwebsockets.\n");

    pstore::http_lws::lws_server_options options;
    options.port = http_port.get ();
    options.interface_name = interface_name.get () == "any" ? std::string{} : interface_name.get ();
    if (certificate.get ().empty () != private_key.get ().empty ()) {
      error_stream << PSTORE_NATIVE_TEXT ("--tls-cert and --tls-key must be used together\n");
      return EXIT_FAILURE;
    }
    if (!certificate.get ().empty ()) {
      options.tls = pstore::http_lws::tls_identity{certificate.get (), private_key.get ()};
    }

    static constexpr auto ident = "main";
    pstore::threads::set_name (ident);
    pstore::create_log_stream (ident);

    pstore::register_signal_handler (SIGINT, on_signal);
    pstore::register_signal_handler (SIGTERM, on_signal);

    uptime ticker;
    pstore::http::channel_container const channels{{"uptime", ticker.entry ()}};
    pstore::http_lws::lws_server server{fs, channels, options};

    auto ok = false;
    std::thread server_thread{[&server, &ok] () {
      static constexpr auto * const name = "http";
      pstore::threads::set_name (name);
      pstore::create_log_stream (name);
      PSTORE_TRY {
        ok = server.run ([] (in_port_t const port) {
          out_stream << PSTORE_NATIVE_TEXT ("Listening on port ") << port << std::endl;
        });
      }
      // clang-format off
      PSTORE_CATCH (std::exception const & ex, { // clang-format on
        log (pstore::logger::priority::error, "Error: ", ex.what ());
      })
      // If the server failed, then the main thread has nothing to wait for.
      quit_cv.notify_all (0);
    }};

    quit_cv.wait ();
    server.stop ();
    server_thread.join ();
    if (!ok) {
      error_stream << PSTORE_NATIVE_TEXT ("The server failed: see the log for details.\n");
      exit_code = EXIT_FAILURE;
    }
  }
  // clang-format off
  PSTORE_CATCH (std::exception const & ex, { // clang-format on
    error_stream << PSTORE_NATIVE_TEXT ("Error: ") << pstore::utf::to_native_string (ex.what ())
                 << PSTORE_NATIVE_TEXT ('\n');
    exit_code = EXIT_FAILURE;
  })
  // clang-format off
  PSTORE_CATCH (..., { // clang-format on
    error_stream << PSTORE_NATIVE_TEXT ("Unknown exception.\n");
    exit_code = EXIT_FAILURE;
  })
  // clang-format on
  return exit_code;
}
