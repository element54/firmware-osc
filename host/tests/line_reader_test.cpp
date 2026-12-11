// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bytes from a link, as they come, into lines.

#include <string>
#include <vector>

#include "check.hpp"
#include "osrp/line_reader.hpp"

namespace {

std::vector<std::string> read(osrp::LineReader& reader, const std::string& bytes) {
  std::vector<std::string> lines;
  reader.feed(bytes.data(), bytes.size(),
              [&](std::string_view line) { lines.emplace_back(line); });
  return lines;
}

std::string joined(const std::vector<std::string>& lines) {
  std::string text;
  for (const std::string& line : lines) text += "[" + line + "]";
  return text;
}

}  // namespace

TEST(line_reader_splits_lines_however_they_arrive) {
  osrp::LineReader reader;
  CHECK_EQ(joined(read(reader, "C1 HEL")), std::string(""));
  CHECK_EQ(joined(read(reader, "LO 1\nC2 CAPS\nC3")), std::string("[C1 HELLO 1][C2 CAPS]"));
  CHECK_EQ(joined(read(reader, " PINS\n")), std::string("[C3 PINS]"));
}

TEST(line_reader_drops_the_carriage_return) {
  osrp::LineReader reader;
  CHECK_EQ(joined(read(reader, "C1 CAPS\r\n\r\n")), std::string("[C1 CAPS][]"));
}

TEST(line_reader_takes_the_longest_line_and_drops_longer_ones_whole) {
  osrp::LineReader reader;
  const std::string longest(osrp::kMaxLine, 'x');
  CHECK_EQ(read(reader, longest + "\n").at(0), longest);
  CHECK_EQ(read(reader, longest + "\r\n").at(0), longest);
  CHECK(read(reader, longest + "x\n").empty());
  CHECK(read(reader, longest + "x\r\n").empty());
  CHECK(read(reader, std::string(1000, 'y') + "\n").empty());
  // What follows a dropped line is read again.
  CHECK_EQ(joined(read(reader, "C1 CAPS\n")), std::string("[C1 CAPS]"));
}

TEST(line_reader_forgets_a_started_line_when_cleared) {
  osrp::LineReader reader;
  read(reader, "C1 HEL");
  reader.clear();
  CHECK_EQ(joined(read(reader, "C2 CAPS\n")), std::string("[C2 CAPS]"));
  read(reader, std::string(300, 'z'));
  reader.clear();
  CHECK_EQ(joined(read(reader, "C3 PINS\n")), std::string("[C3 PINS]"));
}

TEST(line_reader_takes_one_byte_at_a_time) {
  osrp::LineReader reader;
  std::vector<std::string> lines;
  for (char c : std::string("C1 CAPS\r\nC2 PINS\n")) {
    if (reader.push(c)) lines.emplace_back(reader.line());
  }
  CHECK_EQ(joined(lines), std::string("[C1 CAPS][C2 PINS]"));
}
