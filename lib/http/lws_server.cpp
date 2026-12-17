//===- lib/http/lws_server.cpp --------------------------------------------===//
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file lws_server.cpp
/// \brief An HTTP/1.1, HTTP/2, and WebSockets server built on libwebsockets.
///
/// libwebsockets runs everything on one thread: its functions must not be called from any other,
/// with the exception of lws_cancel_service(). pstore's channels are published from arbitrary
/// threads, so each has a "channel_relay" which subscribes to the channel and passes its messages
/// to the server's thread.

#ifdef _WIN32
#  define NOMINMAX
#  define WIN32_LEAN_AND_MEAN
#endif

#include "pstore/http/lws_server.hpp"

// Standard library includes
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

// 3rd party
#include <libwebsockets.h>

// pstore
#include "pstore/core/file_header.hpp"
#include "pstore/http/http_date.hpp"
#include "pstore/http/media_type.hpp"
#include "pstore/os/logging.hpp"
#include "pstore/os/thread.hpp"
#include "pstore/support/scope_guard.hpp"
#include "pstore/support/utf.hpp"

using namespace std::string_view_literals;

namespace {

  using priority = pstore::logger::priority;

  /// The most data passed to a single lws_write() call. This must not exceed the HTTP/2 maximum
  /// frame size (16 KiB).
  constexpr auto max_write = std::size_t{4096};
  /// The largest message that a WebSocket client may send.
  constexpr auto max_received_message = std::size_t{64} * 1024;
  /// The number of messages that may be waiting for a WebSocket client. A client that can't keep up
  /// is disconnected rather than being allowed to consume an unbounded amount of memory.
  constexpr auto max_queued_messages = std::size_t{256};
  /// The time allowed for WebSocket clients to be told that the server is going away.
  constexpr auto shutdown_grace = std::chrono::seconds{1};

  //*                                  *
  //*  _ __  ___ ______ __ _ __ _ ___  *
  //* | '  \/ -_|_-<_-</ _` / _` / -_) *
  //* |_|_|_\___/__/__/\__,_\__, \___| *
  //*                       |___/      *
  struct message {
    std::string payload;
    bool binary = false;
  };
  /// Messages are immutable so that they can be shared by all of a channel's subscribers.
  using message_ptr = std::shared_ptr<message const>;

  //*                       _                                   _           *
  //* __ __ _____   ___ ___| |_    __ ___ _ _  _ _  ___ __| |_(_)___ _ _   *
  //* \ V  V (_-<  (_-</ _ \ | /  / _/ _ \ ' \| ' \/ -_) _|  _| / _ \ ' \  *
  //*  \_/\_//__/  /__/\___/_\_\  \__\___/_||_|_||_\___\__|\__|_\___/_||_| *
  //*                                                                      *
  struct ws_session {
    /// The name of the channel to which the client is subscribed.
    std::string channel;
    /// Messages to be sent to the client. The first may have been partially sent.
    std::deque<message_ptr> outgoing;
    /// The number of bytes of the first outgoing message that have been sent.
    std::size_t sent = 0;
    /// The incoming message.
    message incoming;
    /// If set, the reason that we're going to close the connection.
    std::optional<lws_close_status> closing;
  };

  /// The part of an HTTP response body that is yet to be sent.
  struct http_response {
    std::string body;
    std::size_t sent = 0;
  };

  //*     _                       _            _           *
  //*  __| |_  __ _ _ _  _ _  ___| |  _ _ ___| |__ _ _  _  *
  //* / _| ' \/ _` | ' \| ' \/ -_) | | '_/ -_) / _` | || | *
  //* \__|_||_\__,_|_||_|_||_\___|_| |_| \___|_\__,_|\_, | *
  //*                                                |__/  *
  /// Moves messages from a channel, on which any thread may publish, to the server's thread.
  class channel_relay {
  public:
    channel_relay (pstore::http::channel_container_entry const & channel, std::string name,
                   std::function<void ()> wake)
            : name_{std::move (name)}
            , wake_{std::move (wake)}
            , subscription_{std::get<0> (channel)->new_subscriber ()}
            , thread_{[this] () { this->thread_entry (); }} {}
    channel_relay (channel_relay const &) = delete;
    channel_relay (channel_relay &&) = delete;

    ~channel_relay () noexcept {
      subscription_->cancel ();
      thread_.join ();
    }

    channel_relay & operator= (channel_relay const &) = delete;
    channel_relay & operator= (channel_relay &&) = delete;

    [[nodiscard]] std::string const & name () const noexcept { return name_; }

    /// Returns the messages that have been published since the last call.
    std::vector<message_ptr> take () {
      std::scoped_lock<std::mutex> const lock{mut_};
      return std::exchange (messages_, {});
    }

  private:
    void thread_entry ();

    std::string const name_;
    std::function<void ()> const wake_;
    std::unique_ptr<pstore::brokerface::subscriber<pstore::descriptor_condition_variable>> const
      subscription_;
    std::mutex mut_;
    std::vector<message_ptr> messages_;
    std::thread thread_; // Must be last: the thread uses the other members.
  };

  // PSTORE_HTTPD requires exceptions so there's no need for PSTORE_TRY (which defeats
  // clang-format here).
  void channel_relay::thread_entry () {
    try {
      auto const ident = "relay." + name_;
      pstore::threads::set_name (ident.c_str ());
      pstore::create_log_stream (ident);

      while (std::optional<std::string> text = subscription_->listen ()) {
        {
          std::scoped_lock<std::mutex> const lock{mut_};
          messages_.push_back (std::make_shared<message const> (message{std::move (*text)}));
        }
        wake_ ();
      }
    } catch (std::exception const & ex) {
      log (priority::error, "Channel relay error: ", ex.what ());
    }
  }

  //*  _                _                                _   _           *
  //* | |_  ___ __ _ __| |___ _ _   ____  _ _ __  _ __  ___ _ _| |_     *
  //* | ' \/ -_) _` / _` / -_) '_| (_-< || | '_ \| '_ \/ _ \ '_|  _|    *
  //* |_||_\___\__,_\__,_\___|_|   /__/\_,_| .__/| .__/\___/_|  \__|    *
  //*                                      |_|   |_|                    *
  /// Returns the value of a request header or nullopt if it's missing or unreasonably long.
  std::optional<std::string> get_header (lws * const wsi, lws_token_indexes const token) {
    if (lws_hdr_total_length (wsi, token) <= 0) {
      return std::nullopt;
    }
    std::array<char, 512> buffer{{'\0'}};
    int const length = lws_hdr_copy (wsi, buffer.data (), static_cast<int> (buffer.size ()), token);
    if (length <= 0) {
      return std::nullopt;
    }
    return std::string{buffer.data (), static_cast<std::string::size_type> (length)};
  }

  bool equal_ignoring_case (std::string_view const a, std::string_view const b) {
    return std::equal (std::begin (a), std::end (a), std::begin (b), std::end (b),
                       [] (char const x, char const y) {
                         return std::tolower (static_cast<unsigned char> (x)) ==
                                std::tolower (static_cast<unsigned char> (y));
                       });
  }

  /// Browsers don't apply the same-origin policy to WebSockets: without this check any web page
  /// that the user visits could connect to the server and read its channels. Clients that aren't
  /// browsers don't send an Origin header.
  bool is_same_origin (lws * const wsi) {
    if (lws_hdr_total_length (wsi, WSI_TOKEN_ORIGIN) <= 0) {
      return true;
    }
    std::optional<std::string> const origin = get_header (wsi, WSI_TOKEN_ORIGIN);
    std::optional<std::string> host = get_header (wsi, WSI_TOKEN_HTTP_COLON_AUTHORITY);
    if (!host) {
      host = get_header (wsi, WSI_TOKEN_HOST);
    }
    if (!origin || !host) {
      return false;
    }
    constexpr auto separator = "://"sv;
    auto const pos = origin->find (separator);
    return pos != std::string::npos &&
           equal_ignoring_case (std::string_view{*origin}.substr (pos + separator.length ()),
                                *host);
  }

  /// Returns the name of the channel requested by a WebSocket client.
  std::string requested_channel (lws * const wsi) {
    char * uri = nullptr;
    auto length = 0;
    if (lws_http_get_uri_and_method (wsi, &uri, &length) < 0 || uri == nullptr || length < 1) {
      return {};
    }
    // Drop the leading slash.
    return {uri + 1, static_cast<std::string::size_type> (length - 1)};
  }

  void log_lws (int const level, char const * const line) {
    auto p = priority::info;
    if (level & LLL_ERR) {
      p = priority::error;
    } else if (level & LLL_WARN) {
      p = priority::warning;
    }
    std::string_view text{line};
    while (!text.empty () && text.back () == '\n') {
      text.remove_suffix (1);
    }
    log (p, "lws: ", std::string{text});
  }

#ifdef _WIN32
  /// Returns the contents of a file or an empty string if it can't be read. The path is UTF-8
  /// encoded.
  std::string read_file (std::string const & path) {
    std::ifstream is{pstore::utf::win32::to16 (path), std::ios::binary};
    std::string result{std::istreambuf_iterator<char>{is}, std::istreambuf_iterator<char>{}};
    if (!is || result.empty ()) {
      log (priority::error, "Could not read ", path);
      return {};
    }
    return result;
  }
#endif // _WIN32

  //*                  _           *
  //*  ___ ___ _ ___ _(_)__ ___    *
  //* (_-</ -_) '_\ V / / _/ -_)   *
  //* /__/\___|_|  \_/|_\__\___|   *
  //*                              *
  /// Handles libwebsockets' callbacks. Every member is called on the server's thread.
  class service {
  public:
    service (pstore::romfs::romfs const & file_system,
             pstore::http::channel_container const & channels, std::atomic<bool> const & stopping)
            : file_system_{file_system}
            , channels_{channels}
            , stopping_{stopping} {}

    void add_relay (std::unique_ptr<channel_relay> relay) { relays_.push_back (std::move (relay)); }
    /// Stops all of the threads that could wake the server.
    void clear_relays () noexcept { relays_.clear (); }

    [[nodiscard]] bool has_ws_clients () const noexcept { return !ws_sessions_.empty (); }

    static int callback (lws * wsi, lws_callback_reasons reason, void * user, void * in,
                         std::size_t len);

  private:
    int dispatch (lws * wsi, lws_callback_reasons reason, void const * in, std::size_t len);

    // HTTP
    int http_request (lws * wsi, std::string path);
    int http_writeable (lws * wsi);
    /// Sends a response's headers and arranges for the body to follow.
    int respond (lws * wsi, unsigned status, char const * media_type, std::string body,
                 std::time_t last_modified = 0);
    int respond_with_error (lws * wsi, unsigned status, std::string_view text) {
      return this->respond (wsi, status, "text/plain", std::string{text} + '\n');
    }
    static int complete (lws * wsi) { return lws_http_transaction_completed (wsi) ? -1 : 0; }

    // WebSockets
    /// Returns the HTTP status with which a WebSocket request should be refused or 0 to accept it.
    unsigned ws_refusal (lws * wsi) const;
    void ws_receive (lws * wsi, std::string_view data);
    int ws_writeable (lws * wsi);
    void ws_enqueue (lws * wsi, ws_session & session, message_ptr const & m);
    static void ws_close (lws * wsi, ws_session & session, lws_close_status reason);

    /// Called when another thread has woken the server.
    void woken ();

    pstore::romfs::romfs const & file_system_;
    pstore::http::channel_container const & channels_;
    std::atomic<bool> const & stopping_;
    std::time_t const start_time_ =
      std::chrono::system_clock::to_time_t (std::chrono::system_clock::now ());

    std::vector<std::unique_ptr<channel_relay>> relays_;
    std::unordered_map<lws *, http_response> responses_;
    std::unordered_map<lws *, ws_session> ws_sessions_;
  };

  // callback
  // ~~~~~~~~
  int service::callback (lws * const wsi, lws_callback_reasons const reason, void * const /*user*/,
                         void * const in, std::size_t const len) {
    auto * const self = static_cast<service *> (lws_context_user (lws_get_context (wsi)));
    if (self == nullptr) {
      return 0;
    }
    // Exceptions must not be allowed to propagate through libwebsockets' C code.
    PSTORE_TRY {
      return self->dispatch (wsi, reason, in, len);
    }
    // clang-format off
    PSTORE_CATCH (std::exception const & ex, { // clang-format on
      log (priority::error, "Error: ", ex.what ());
    })
    // clang-format off
    PSTORE_CATCH (..., { // clang-format on
      log (priority::error, "Unknown exception");
    })
    return -1; // Close the connection.
  }

  // dispatch
  // ~~~~~~~~
  int service::dispatch (lws * const wsi, lws_callback_reasons const reason, void const * const in,
                         std::size_t const len) {
    switch (reason) {
    case LWS_CALLBACK_HTTP:
      return this->http_request (wsi, std::string{static_cast<char const *> (in), len});
    case LWS_CALLBACK_HTTP_WRITEABLE: return this->http_writeable (wsi);

    case LWS_CALLBACK_HTTP_CONFIRM_UPGRADE:
      // HTTP/1.1 only. We may send a response to explain why the request was refused.
      if (in != nullptr && equal_ignoring_case (static_cast<char const *> (in), "websocket")) {
        if (unsigned const status = this->ws_refusal (wsi)) {
          return lws_return_http_status (wsi, status, nullptr) ? -1 : 1;
        }
      }
      return 0;
    case LWS_CALLBACK_FILTER_PROTOCOL_CONNECTION:
      // The last chance to refuse a connection and the only one for HTTP/2.
      return this->ws_refusal (wsi) != 0 ? -1 : 0;
    case LWS_CALLBACK_ESTABLISHED: {
      auto & session = ws_sessions_[wsi];
      session.channel = requested_channel (wsi);
      log (priority::info, "WebSocket client subscribed to ", session.channel);
      return 0;
    }
    case LWS_CALLBACK_RECEIVE:
      this->ws_receive (wsi, std::string_view{static_cast<char const *> (in), len});
      return 0;
    case LWS_CALLBACK_SERVER_WRITEABLE: return this->ws_writeable (wsi);
    case LWS_CALLBACK_CLOSED: ws_sessions_.erase (wsi); return 0;

    case LWS_CALLBACK_EVENT_WAIT_CANCELLED: this->woken (); return 0;

    case LWS_CALLBACK_CLOSED_HTTP: responses_.erase (wsi); return 0;
    case LWS_CALLBACK_WSI_DESTROY:
      responses_.erase (wsi);
      ws_sessions_.erase (wsi);
      return 0;
    default: return 0;
    }
  }

  // http request
  // ~~~~~~~~~~~~
  int service::http_request (lws * const wsi, std::string path) {
    char * uri = nullptr;
    auto uri_length = 0;
    int const method = lws_http_get_uri_and_method (wsi, &uri, &uri_length);
    if (method != LWSHUMETH_GET && method != LWSHUMETH_HEAD) {
      return this->respond_with_error (wsi, HTTP_STATUS_METHOD_NOT_ALLOWED, "Method not allowed");
    }

    if (path == "/cmd/version") {
      std::ostringstream os;
      os << R"({ "version": ")" << pstore::header::major_version << '.'
         << pstore::header::minor_version << "\" }";
      return this->respond (wsi, HTTP_STATUS_OK, "application/json", os.str (), start_time_);
    }

    if (path.empty () || path.back () == '/') {
      path += "index.html";
    }
    auto const file = file_system_.open (path);
    if (!file) {
      return this->respond_with_error (wsi, HTTP_STATUS_NOT_FOUND, "Not found");
    }
    pstore::romfs::stat const details = file->stat ();
    std::string body;
    body.resize (details.size);
    if (details.size > 0) {
      body.resize (file->read (body.data (), sizeof (char), body.size ()));
    }
    return this->respond (wsi, HTTP_STATUS_OK, pstore::http::media_type_from_filename (path),
                          std::move (body), details.mtime);
  }

  // respond
  // ~~~~~~~
  int service::respond (lws * const wsi, unsigned const status, char const * const media_type,
                        std::string body, std::time_t const last_modified) {
    std::array<unsigned char, LWS_PRE + 2048> buffer{};
    auto * const start = buffer.data () + LWS_PRE;
    auto * p = start;
    auto * const end = buffer.data () + buffer.size () - 1;

    auto const add = [&] (char const * const name, std::string const & value) {
      return lws_add_http_header_by_name (wsi, reinterpret_cast<unsigned char const *> (name),
                                          reinterpret_cast<unsigned char const *> (value.data ()),
                                          static_cast<int> (value.length ()), &p, end) == 0;
    };

    if (lws_add_http_common_headers (wsi, status, media_type, body.length (), &p, end) != 0 ||
        !add ("date:", pstore::http::http_date (std::chrono::system_clock::now ())) ||
        (last_modified != 0 && !add ("last-modified:", pstore::http::http_date (last_modified))) ||
        (status == HTTP_STATUS_METHOD_NOT_ALLOWED && !add ("allow:", "GET, HEAD"))) {
      return -1;
    }

    char * uri = nullptr;
    auto uri_length = 0;
    bool const headers_only =
      body.empty () || lws_http_get_uri_and_method (wsi, &uri, &uri_length) == LWSHUMETH_HEAD;
    int const flags = headers_only
                        ? static_cast<int> (LWS_WRITE_HTTP_HEADERS) | LWS_WRITE_H2_STREAM_END
                        : static_cast<int> (LWS_WRITE_HTTP_HEADERS);
    if (lws_finalize_write_http_header_flags (wsi, start, &p, end,
                                              static_cast<lws_write_protocol> (flags)) != 0) {
      return -1;
    }
    if (headers_only) {
      return complete (wsi);
    }

    responses_.insert_or_assign (wsi, http_response{std::move (body)});
    lws_callback_on_writable (wsi);
    return 0;
  }

  // http writeable
  // ~~~~~~~~~~~~~~
  int service::http_writeable (lws * const wsi) {
    auto const pos = responses_.find (wsi);
    if (pos == std::end (responses_)) {
      return 0;
    }
    http_response & response = pos->second;

    auto size = std::min (response.body.length () - response.sent, max_write);
    if (auto const allowance = lws_get_peer_write_allowance (wsi); allowance == 0) {
      // Wait for the client to extend the HTTP/2 flow-control window.
      lws_callback_on_writable (wsi);
      return 0;
    } else if (allowance > 0) {
      size = std::min (size, static_cast<std::size_t> (allowance));
    }

    std::array<unsigned char, LWS_PRE + max_write> buffer;
    std::memcpy (buffer.data () + LWS_PRE, response.body.data () + response.sent, size);
    bool const last = response.sent + size == response.body.length ();
    if (lws_write (wsi, buffer.data () + LWS_PRE, size,
                   last ? LWS_WRITE_HTTP_FINAL : LWS_WRITE_HTTP) < static_cast<int> (size)) {
      return -1;
    }
    response.sent += size;
    if (last) {
      responses_.erase (pos);
      return complete (wsi);
    }
    lws_callback_on_writable (wsi);
    return 0;
  }

  // ws refusal
  // ~~~~~~~~~~
  unsigned service::ws_refusal (lws * const wsi) const {
    if (stopping_) {
      return HTTP_STATUS_SERVICE_UNAVAILABLE;
    }
    if (!is_same_origin (wsi)) {
      log (priority::warning, "Refused a cross-origin WebSocket request");
      return HTTP_STATUS_FORBIDDEN;
    }
    if (std::string const channel = requested_channel (wsi); !channels_.contains (channel)) {
      log (priority::warning, "No channel named: ", channel);
      return HTTP_STATUS_NOT_FOUND;
    }
    return 0;
  }

  // ws receive
  // ~~~~~~~~~~
  /// Like the original server, we simply echo the client's messages.
  void service::ws_receive (lws * const wsi, std::string_view const data) {
    auto const pos = ws_sessions_.find (wsi);
    if (pos == std::end (ws_sessions_) || pos->second.closing) {
      return;
    }
    ws_session & session = pos->second;
    message & incoming = session.incoming;
    if (lws_is_first_fragment (wsi)) {
      incoming = message{{}, lws_frame_is_binary (wsi) != 0};
    }
    if (data.length () > max_received_message - incoming.payload.length ()) {
      ws_close (wsi, session, LWS_CLOSE_STATUS_MESSAGE_TOO_LARGE);
      return;
    }
    incoming.payload += data;
    if (lws_is_final_fragment (wsi)) {
      this->ws_enqueue (wsi, session,
                        std::make_shared<message const> (std::exchange (incoming, {})));
    }
  }

  // ws enqueue
  // ~~~~~~~~~~
  void service::ws_enqueue (lws * const wsi, ws_session & session, message_ptr const & m) {
    if (session.closing) {
      return;
    }
    if (session.outgoing.size () >= max_queued_messages) {
      log (priority::warning, "Disconnecting a WebSocket client that isn't keeping up");
      // The client isn't reading so there's no point in trying to send a close frame.
      session.closing = LWS_CLOSE_STATUS_POLICY_VIOLATION;
      lws_set_timeout (wsi, PENDING_TIMEOUT_USER_OK, LWS_TO_KILL_ASYNC);
      return;
    }
    session.outgoing.push_back (m);
    lws_callback_on_writable (wsi);
  }

  // ws close
  // ~~~~~~~~
  void service::ws_close (lws * const wsi, ws_session & session, lws_close_status const reason) {
    if (!session.closing) {
      session.closing = reason;
      lws_callback_on_writable (wsi);
    }
  }

  // ws writeable
  // ~~~~~~~~~~~~
  int service::ws_writeable (lws * const wsi) {
    auto const pos = ws_sessions_.find (wsi);
    if (pos == std::end (ws_sessions_)) {
      return 0;
    }
    ws_session & session = pos->second;
    // Don't close the connection in the middle of a message.
    if (session.closing && session.sent == 0) {
      lws_close_reason (wsi, *session.closing, nullptr, 0);
      return -1;
    }
    if (session.outgoing.empty ()) {
      return 0;
    }

    message const & m = *session.outgoing.front ();
    auto size = std::min (m.payload.length () - session.sent, max_write);
    if (auto const allowance = lws_get_peer_write_allowance (wsi); allowance >= 0) {
      // The window must also have space for the WebSocket frame's header.
      constexpr auto max_frame_header = 10;
      if (allowance <= max_frame_header) {
        lws_callback_on_writable (wsi);
        return 0;
      }
      size = std::min (size, static_cast<std::size_t> (allowance - max_frame_header));
    }

    // lws_write() overwrites the LWS_PRE bytes that precede the data. Use a copy because messages
    // are shared between clients.
    std::array<unsigned char, LWS_PRE + max_write> buffer;
    std::memcpy (buffer.data () + LWS_PRE, m.payload.data () + session.sent, size);
    bool const first = session.sent == 0;
    bool const last = session.sent + size == m.payload.length ();
    int const flags =
      lws_write_ws_flags (m.binary ? LWS_WRITE_BINARY : LWS_WRITE_TEXT, first, last);
    if (lws_write (wsi, buffer.data () + LWS_PRE, size, static_cast<lws_write_protocol> (flags)) <
        static_cast<int> (size)) {
      return -1;
    }
    session.sent += size;
    if (last) {
      session.outgoing.pop_front ();
      session.sent = 0;
    }
    if (!session.outgoing.empty () || session.closing) {
      lws_callback_on_writable (wsi);
    }
    return 0;
  }

  // woken
  // ~~~~~
  void service::woken () {
    for (auto const & relay : relays_) {
      for (message_ptr const & m : relay->take ()) {
        for (auto & [wsi, session] : ws_sessions_) {
          if (session.channel == relay->name ()) {
            this->ws_enqueue (wsi, session, m);
          }
        }
      }
    }
    if (stopping_) {
      for (auto & [wsi, session] : ws_sessions_) {
        ws_close (wsi, session, LWS_CLOSE_STATUS_GOINGAWAY);
      }
    }
  }

} // end anonymous namespace

namespace pstore::http {

  // (ctor)
  // ~~~~~~
  lws_server::lws_server (romfs::romfs const & file_system,
                          http::channel_container const & channels, lws_server_options options)
          : file_system_{file_system}
          , channels_{channels}
          , options_{std::move (options)} {}

  // stop
  // ~~~~
  void lws_server::stop () {
    stopping_ = true;
    std::scoped_lock<std::mutex> const lock{mut_};
    if (context_ != nullptr) {
      lws_cancel_service (context_);
    }
  }

  // run
  // ~~~
  bool lws_server::run (std::function<void (in_port_t)> const & notify_listening) {
    lws_set_log_level (LLL_ERR | LLL_WARN | LLL_NOTICE, log_lws);

    service svc{file_system_, channels_, stopping_};

    // The first protocol is used for HTTP and for WebSocket clients that don't ask for a
    // sub-protocol.
    std::array<lws_protocols, 2> protocols{};
    protocols[0].name = "pstore";
    protocols[0].callback = service::callback;
    protocols[0].rx_buffer_size = max_write;

    // Ping WebSocket clients that have been silent for a while and drop those that don't reply.
    lws_retry_bo_t idle_policy{};
    idle_policy.secs_since_valid_ping = 30;
    idle_policy.secs_since_valid_hangup = 40;

    lws_context_creation_info info{};
    info.port = options_.port;
    info.iface = options_.interface_name.empty () ? nullptr : options_.interface_name.c_str ();
    info.protocols = protocols.data ();
    info.user = &svc;
    info.server_string = "pstore-http";
    info.retry_and_idle_policy = &idle_policy;
    info.options = LWS_SERVER_OPTION_EXPLICIT_VHOSTS | LWS_SERVER_OPTION_VALIDATE_UTF8;
#ifdef _WIN32
    // These must outlive the context.
    std::string certificate;
    std::string private_key;
#endif
    if (options_.tls) {
      info.options |= LWS_SERVER_OPTION_DO_SSL_GLOBAL_INIT;
#ifdef _WIN32
      // libwebsockets opens these files with fopen() which doesn't understand UTF-8 paths.
      certificate = read_file (options_.tls->certificate_path);
      private_key = read_file (options_.tls->private_key_path);
      if (certificate.empty () || private_key.empty ()) {
        return false;
      }
      // The lengths include the terminating null character.
      info.server_ssl_cert_mem = certificate.c_str ();
      info.server_ssl_cert_mem_len = static_cast<unsigned> (certificate.length () + 1);
      info.server_ssl_private_key_mem = private_key.c_str ();
      info.server_ssl_private_key_mem_len = static_cast<unsigned> (private_key.length () + 1);
#else
      info.ssl_cert_filepath = options_.tls->certificate_path.c_str ();
      info.ssl_private_key_filepath = options_.tls->private_key_path.c_str ();
#endif
    }

    std::unique_ptr<lws_context, decltype (&lws_context_destroy)> const context{
      lws_create_context (&info), &lws_context_destroy};
    if (!context) {
      log (priority::error, "Could not create the libwebsockets context");
      return false;
    }
    lws_vhost * const vhost = lws_create_vhost (context.get (), &info);
    if (vhost == nullptr) {
      log (priority::error, "Could not listen on port ", options_.port);
      return false;
    }
    int const port = lws_get_vhost_listen_port (vhost);
    if (port <= 0) {
      log (priority::error, "Could not listen on port ", options_.port);
      return false;
    }

    {
      std::scoped_lock<std::mutex> const lock{mut_};
      context_ = context.get ();
    }
    // On exit, ensure that no other thread can use the context before it is destroyed.
    scope_exit const release_context{[this, &svc] () {
      svc.clear_relays ();
      std::scoped_lock<std::mutex> const lock{mut_};
      context_ = nullptr;
    }};
    for (auto const & [name, channel] : channels_) {
      svc.add_relay (std::make_unique<channel_relay> (
        channel, name, [&context] () { lws_cancel_service (context.get ()); }));
    }

    notify_listening (static_cast<in_port_t> (port));

    auto ok = true;
    while (ok && !stopping_) {
      ok = lws_service (context.get (), 0) >= 0;
    }

    // Tell the WebSocket clients that we're going but don't wait for long.
    lws_cancel_service (context.get ());
    auto const deadline = std::chrono::steady_clock::now () + shutdown_grace;
    lws_sorted_usec_list_t wake_at_deadline{};
    lws_sul_schedule (
      context.get (), 0, &wake_at_deadline, [] (lws_sorted_usec_list_t *) {},
      std::chrono::microseconds{shutdown_grace}.count ());
    while (ok && svc.has_ws_clients () && std::chrono::steady_clock::now () < deadline) {
      ok = lws_service (context.get (), 0) >= 0;
    }
    lws_sul_cancel (&wake_at_deadline);
    return ok;
  }

} // end namespace pstore::http
