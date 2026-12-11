// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a link that sends in pieces (Bluetooth LE notifications) still has
// to send.

#include <string>

#include "check.hpp"
#include "osrp/outbox.hpp"

namespace {

/// Takes everything out of `box` in pieces of at most `size` bytes, each
/// in brackets.
template <std::size_t N>
std::string drain(osrp::Outbox<N>& box, std::size_t size) {
  std::string pieces;
  char piece[64];
  for (;;) {
    const std::size_t n = box.peek(piece, size);
    if (n == 0) return pieces;
    pieces += "[" + std::string(piece, n) + "]";
    box.drop(n);
  }
}

}  // namespace

TEST(outbox_gives_pieces_of_at_most_the_size_asked) {
  osrp::Outbox<64> box;
  CHECK(box.empty());
  CHECK(box.add("C1 HELLO 1\nT 5\n"));
  CHECK_EQ(box.size(), 15u);
  // A piece runs across line ends: the stream is joined again at `\n`.
  CHECK_EQ(drain(box, 6), std::string("[C1 HEL][LO 1\nT][ 5\n]"));
  CHECK(box.empty());
}

TEST(outbox_keeps_a_piece_until_it_is_dropped) {
  osrp::Outbox<64> box;
  box.add("R1 OK\n");
  char piece[8];
  CHECK_EQ(box.peek(piece, 4), 4u);
  // Not sent (no room in the stack): the same piece again.
  CHECK_EQ(box.peek(piece, 4), 4u);
  CHECK_EQ(std::string(piece, 4), std::string("R1 O"));
  box.drop(4);
  CHECK_EQ(box.peek(piece, 8), 2u);
  CHECK_EQ(std::string(piece, 2), std::string("K\n"));
}

TEST(outbox_drops_text_that_does_not_fit_whole) {
  osrp::Outbox<16> box;
  CHECK(box.add("0123456789\n"));
  // A torn line would reach the host; the whole text is dropped instead,
  // and the host asks for the events again.
  CHECK(!box.add("abcdefgh\n"));
  CHECK_EQ(box.size(), 11u);
  CHECK(box.add("abcd\n"));
  CHECK_EQ(drain(box, 64), std::string("[0123456789\nabcd\n]"));
}

TEST(outbox_wraps_around_its_end) {
  osrp::Outbox<8> box;
  for (int round = 0; round < 10; ++round) {
    CHECK(box.add("abcde"));
    CHECK_EQ(drain(box, 3), std::string("[abc][de]"));
  }
  CHECK(box.add("12345678"));
  CHECK(!box.add("9"));
  CHECK_EQ(drain(box, 64), std::string("[12345678]"));
}

TEST(outbox_forgets_everything_when_cleared) {
  osrp::Outbox<16> box;
  box.add("E1 IN 4 L 5\n");
  box.clear();
  CHECK(box.empty());
  char piece[4];
  CHECK_EQ(box.peek(piece, sizeof piece), 0u);
  CHECK(box.add("T 9\n"));
  CHECK_EQ(drain(box, 64), std::string("[T 9\n]"));
}

TEST(outbox_takes_nothing_empty) {
  osrp::Outbox<4> box;
  CHECK(box.add(""));
  CHECK(box.empty());
  char piece[4];
  CHECK_EQ(box.peek(piece, 0), 0u);
}
