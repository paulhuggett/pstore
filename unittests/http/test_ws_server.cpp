//===- unittests/http/test_ws_server.cpp ----------------------------------===//
//*                                               *
//* __      _____   ___  ___ _ ____   _____ _ __  *
//* \ \ /\ / / __| / __|/ _ \ '__\ \ / / _ \ '__| *
//*  \ V  V /\__ \ \__ \  __/ |   \ V /  __/ |    *
//*   \_/\_/ |___/ |___/\___|_|    \_/ \___|_|    *
//*                                               *
//===----------------------------------------------------------------------===//
//
// Part of the pstore project, under the Apache License v2.0 with LLVM Exceptions.
// See https://github.com/paulhuggett/pstore/blob/master/LICENSE.txt for license
// information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
#ifdef _WIN32
#  define NOMINMAX
#  define WIN32_LEAN_AND_MEAN
#endif

#include "pstore/http/ws_server.hpp"

// 3rd party includes
#include <gmock/gmock.h>
// pstore includes
#include "pstore/http/block_for_input.hpp"
// local includes
#include "buffered_reader_mocks.hpp"

using testing::_;
using testing::Invoke;

using pstore::http::make_buffered_reader;


namespace pstore {
  namespace http {

    /// A specialization of block_for_input() which always returns a result indicating that
    /// data is available on the input socket.
    template <typename Reader>
    inputs_ready block_for_input (Reader const &, int, pipe_descriptor const *) {
      return {true, false};
    }

  } // end namespace http
} // end namespace pstore


TEST (WsServer, NothingFromClient) {
  // Define what the client will send to the server (just EOF).
  refiller r;
  EXPECT_CALL (r, fill (_, _)).WillRepeatedly (Invoke (eof ()));

  // Record the server's response.
  std::vector<std::uint8_t> output;
  auto sender = [&output] (int io, pstore::gsl::span<std::uint8_t const> const & s) {
    std::copy (s.begin (), s.end (), std::back_inserter (output));
    return pstore::error_or<int>{std::in_place, io + 1};
  };

  auto io = 0;
  auto br = make_buffered_reader<decltype (io)> (r.refill_function ());
  ws_server_loop (br, sender, io, "", pstore::http::channel_container{});

  // A close frame with error 0x3ee (1006: abnormal closure).
  EXPECT_THAT (output, ::testing::ElementsAre (std::uint8_t{0x88}, std::uint8_t{0x02},
                                               std::uint8_t{0x03}, std::uint8_t{0xee}));
}

struct frame_and_mask {
  pstore::http::frame_fixed_layout frame;
  std::array<std::uint8_t, 4> mask;
};

TEST (WsServer, Ping) {
  using namespace pstore::gsl;

  std::vector<std::uint8_t> send_frames;
  {
    pstore::http::frame_fixed_layout sf1{};
    sf1.set_mask (true);
    sf1.set_opcode (static_cast<std::uint16_t> (pstore::http::opcode::ping));
    sf1.set_fin (true);
    sf1 = pstore::http::host_to_network (sf1);
    auto const sf1_span = as_bytes (make_span (&sf1, 1));
    std::copy (std::begin (sf1_span), std::end (sf1_span), std::back_inserter (send_frames));
    // 4 mask bytes (all 0)
    std::generate_n (std::back_inserter (send_frames), 4, [] () { return std::uint8_t{0}; });
  }
  {
    pstore::http::frame_fixed_layout sf2{};
    sf2.set_mask (true);
    sf2.set_opcode (static_cast<std::uint16_t> (pstore::http::opcode::close));
    sf2.set_fin (true);
    sf2 = pstore::http::host_to_network (sf2);
    auto const sf2_span = as_bytes (make_span (&sf2, 1));
    std::copy (std::begin (sf2_span), std::end (sf2_span), std::back_inserter (send_frames));
    // 4 mask bytes (all 0)
    std::generate_n (std::back_inserter (send_frames), 4, [] () { return std::uint8_t{0}; });
  }


  std::vector<std::uint8_t> expected_frames;
  {
    pstore::http::frame_fixed_layout xf1{};
    xf1.set_mask (false);
    xf1.set_opcode (static_cast<std::uint16_t> (pstore::http::opcode::pong));
    xf1.set_fin (true);
    xf1 = pstore::http::host_to_network (xf1);
    auto const xf1_span = as_bytes (make_span (&xf1, 1));
    std::copy (std::begin (xf1_span), std::end (xf1_span), std::back_inserter (expected_frames));
  }
  {
    pstore::http::frame_fixed_layout xf2{};
    xf2.set_payload_length (
      std::uint16_t{sizeof (std::uint16_t)}); // payload is the close status code.
    xf2.set_mask (false);
    xf2.set_opcode (static_cast<std::uint16_t> (pstore::http::opcode::close));
    xf2.set_fin (true);
    xf2 = pstore::http::host_to_network (xf2);
    auto const xf2_span = as_writeable_bytes (make_span (&xf2, 1));
    std::copy (std::begin (xf2_span), std::end (xf2_span), std::back_inserter (expected_frames));
    auto const close_code = pstore::http::host_to_network (
      static_cast<std::uint16_t> (pstore::http::close_status_code::normal));
    auto const close_span = as_bytes (make_span (&close_code, 1));
    std::copy (std::begin (close_span), std::end (close_span),
               std::back_inserter (expected_frames));
  }


  // Define what the client will send to the server (the contents of send_frames above).
  refiller r;
  EXPECT_CALL (r, fill (_, _)).WillRepeatedly (Invoke (eof ()));
  EXPECT_CALL (r, fill (0, _)).WillOnce (Invoke (yield_bytes (as_bytes (make_span (send_frames)))));
  auto io = 0;
  auto br = make_buffered_reader<decltype (io)> (r.refill_function ());

  // Record the server's response.
  std::vector<std::uint8_t> output;
  auto sender = [&output] (int io2, pstore::gsl::span<std::uint8_t const> const & s) {
    std::copy (s.begin (), s.end (), std::back_inserter (output));
    return pstore::error_or<int>{std::in_place, io2 + 1};
  };


  ws_server_loop (br, sender, io, std::string{} /*uri*/, pstore::http::channel_container{});

  EXPECT_THAT (pstore::gsl::make_span (output),
               ::testing::ContainerEq (make_span (expected_frames)));
}

namespace {

  bool is_valid_utf8 (std::initializer_list<std::uint8_t> const bytes) {
    return pstore::http::is_valid_utf8 (std::begin (bytes), std::end (bytes));
  }

} // end anonymous namespace

TEST (WsServer, IsValidUtf8Empty) {
  EXPECT_TRUE (is_valid_utf8 ({}));
}
TEST (WsServer, IsValidUtf8Ascii) {
  EXPECT_TRUE (is_valid_utf8 ({0x48, 0x69}));
}
TEST (WsServer, IsValidUtf8MultiByte) {
  // U+00E9 LATIN SMALL LETTER E WITH ACUTE, U+20AC EURO SIGN, U+1F600 GRINNING FACE
  EXPECT_TRUE (is_valid_utf8 ({0xC3, 0xA9, 0xE2, 0x82, 0xAC, 0xF0, 0x9F, 0x98, 0x80}));
}
TEST (WsServer, IsValidUtf8BadByte) {
  EXPECT_FALSE (is_valid_utf8 ({0x41, 0xFF}));
}
TEST (WsServer, IsValidUtf8TruncatedSequenceFollowedByAscii) {
  // The start of a three-byte sequence is cut short by 'A'. The decoder produces two code
  // points for 'A': a replacement character and then 'A' itself.
  EXPECT_FALSE (is_valid_utf8 ({0xE2, 0x82, 0x41}));
}
