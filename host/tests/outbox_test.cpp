// SPDX-License-Identifier: MIT
//
// What a link that sends in pieces (Bluetooth LE notifications) still has
// to send.

#include <string>

#include "check.hpp"
#include "osc/outbox.hpp"

namespace {

/// Takes everything out of `box` in pieces of at most `size` bytes, each
/// in brackets.
template <std::size_t N>
std::string drain(osc::Outbox<N>& box, std::size_t size) {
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
  osc::Outbox<64> box;
  CHECK(box.empty());
  CHECK(box.add("C1 HELLO 1\nT 5\n"));
  CHECK_EQ(box.size(), 15u);
  // A piece runs across line ends: the stream is joined again at `\n`.
  CHECK_EQ(drain(box, 6), std::string("[C1 HEL][LO 1\nT][ 5\n]"));
  CHECK(box.empty());
}

TEST(outbox_keeps_a_piece_until_it_is_dropped) {
  osc::Outbox<64> box;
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
  osc::Outbox<16> box;
  CHECK(box.add("0123456789\n"));
  // A torn line would reach the host; the whole text is dropped instead,
  // and the host asks for the events again.
  CHECK(!box.add("abcdefgh\n"));
  CHECK_EQ(box.size(), 11u);
  CHECK(box.add("abcd\n"));
  CHECK_EQ(drain(box, 64), std::string("[0123456789\nabcd\n]"));
}

TEST(outbox_wraps_around_its_end) {
  osc::Outbox<8> box;
  for (int round = 0; round < 10; ++round) {
    CHECK(box.add("abcde"));
    CHECK_EQ(drain(box, 3), std::string("[abc][de]"));
  }
  CHECK(box.add("12345678"));
  CHECK(!box.add("9"));
  CHECK_EQ(drain(box, 64), std::string("[12345678]"));
}

TEST(outbox_forgets_everything_when_cleared) {
  osc::Outbox<16> box;
  box.add("E1 IN 4 L 5\n");
  box.clear();
  CHECK(box.empty());
  char piece[4];
  CHECK_EQ(box.peek(piece, sizeof piece), 0u);
  CHECK(box.add("T 9\n"));
  CHECK_EQ(drain(box, 64), std::string("[T 9\n]"));
}

TEST(outbox_takes_nothing_empty) {
  osc::Outbox<4> box;
  CHECK(box.add(""));
  CHECK(box.empty());
  char piece[4];
  CHECK_EQ(box.peek(piece, 0), 0u);
}

TEST(whole_lines_gives_the_longest_front_of_whole_lines_within_a_size) {
  const std::string text = "R1 OK\nE1 IN 4 L 5\nT 9\n";
  CHECK_EQ(osc::whole_lines(text, 64), text.size());
  CHECK_EQ(osc::whole_lines(text, text.size()), text.size());
  // Never a torn line: the front ends at a line end.
  CHECK_EQ(osc::whole_lines(text, text.size() - 1), 18u);
  CHECK_EQ(osc::whole_lines(text, 18), 18u);
  CHECK_EQ(osc::whole_lines(text, 17), 6u);
  CHECK_EQ(osc::whole_lines(text, 6), 6u);
  // The first line longer than that: nothing.
  CHECK_EQ(osc::whole_lines(text, 5), 0u);
  CHECK_EQ(osc::whole_lines(text, 0), 0u);
  // Text after the last line end is no whole line.
  CHECK_EQ(osc::whole_lines("R1 OK\nE1 IN", 64), 6u);
  CHECK_EQ(osc::whole_lines("E1 IN", 64), 0u);
  CHECK_EQ(osc::whole_lines("", 64), 0u);
}

TEST(outbox_adds_as_many_whole_lines_as_fit) {
  osc::Outbox<16> box;
  CHECK(box.add("T 1\n"));
  // 12 bytes of room: the first two lines, and the third left out, as is
  // every line after it, so the host sees a gap only at the end.
  CHECK_EQ(box.add_lines("R1 OK\nE1 IN\nE2 IN 4 L\nE3\n"), 12u);
  CHECK_EQ(box.size(), 16u);
  CHECK_EQ(box.add_lines("T 2\n"), 0u);
  CHECK_EQ(drain(box, 64), std::string("[T 1\nR1 OK\nE1 IN\n]"));
  // Everything fits: all of it.
  CHECK_EQ(box.add_lines("E2 IN 4 L\nE3\n"), 13u);
  CHECK_EQ(drain(box, 64), std::string("[E2 IN 4 L\nE3\n]"));
  // A line longer than the outbox never goes in, nor what follows it.
  CHECK_EQ(box.add_lines("0123456789abcdefg\nT 3\n"), 0u);
  CHECK(box.empty());
  CHECK_EQ(box.add_lines(""), 0u);
}

namespace {

/// `text` cut by `next_piece` into pieces of at most `max` bytes, each in
/// brackets.
std::string pieces_of(std::string_view text, std::size_t max) {
  std::string pieces;
  char piece[64];
  while (!text.empty()) {
    const std::size_t n = osc::next_piece(text, piece, max);
    CHECK(n > 0 && n <= max);
    pieces += "[" + std::string(piece, n) + "]";
  }
  return pieces;
}

}  // namespace

TEST(next_piece_cuts_text_into_pieces_of_whole_lines) {
  CHECK_EQ(pieces_of("R1 OK\nE1 IN\nE2 IN 4 L\nE3\n", 12),
           std::string("[R1 OK\nE1 IN\n][E2 IN 4 L\n][E3\n]"));
  CHECK_EQ(pieces_of("T 1\n", 64), std::string("[T 1\n]"));
  CHECK_EQ(pieces_of("", 64), std::string(""));
}

TEST(next_piece_cuts_a_line_longer_than_a_piece_short) {
  // Only plain text can be that long (an OSRP line has at most 255 bytes
  // and its line end): its front, with a line end, and on after it.
  CHECK_EQ(pieces_of("log info: 0123456789\nT 1\n", 8), std::string("[log inf\n][T 1\n]"));
  // Text without a line end at all is ended.
  CHECK_EQ(pieces_of("abc", 8), std::string("[abc\n]"));
  CHECK_EQ(pieces_of("abcdef", 4), std::string("[abc\n]"));
}
