// SPDX-License-Identifier: MIT
//
// A serial link's state, followed once a round, and the lines it brings.

#include <string>

#include "check.hpp"
#include "osc/serial_link.hpp"

namespace {

std::string read(osc::SerialLink& link, const std::string& bytes) {
  std::string lines;
  link.lines().feed(bytes.data(), bytes.size(),
                    [&](std::string_view line) { lines += "[" + std::string(line) + "]"; });
  return lines;
}

}  // namespace

TEST(serial_link_reports_each_change_once) {
  osc::SerialLink link;
  CHECK(!link.is_open());
  CHECK(link.follow(false) == osc::LinkChange::None);
  CHECK(link.follow(true) == osc::LinkChange::Opened);
  CHECK(link.is_open());
  CHECK(link.follow(true) == osc::LinkChange::None);
  CHECK(link.follow(false) == osc::LinkChange::Closed);
  CHECK(!link.is_open());
  CHECK(link.follow(false) == osc::LinkChange::None);
  CHECK(link.follow(true) == osc::LinkChange::Opened);
}

TEST(serial_link_forgets_a_line_cut_off_when_it_opens_again) {
  osc::SerialLink link;
  link.follow(true);
  CHECK_EQ(read(link, "C1 CAPS\nC2 PI"), std::string("[C1 CAPS]"));
  // The cable is pulled in the middle of a line and plugged in again.
  link.follow(false);
  link.follow(true);
  CHECK_EQ(read(link, "C1 HELLO 1\n"), std::string("[C1 HELLO 1]"));
}

TEST(serial_link_keeps_a_line_begun_while_it_stays_open) {
  osc::SerialLink link;
  link.follow(true);
  CHECK_EQ(read(link, "C1 HEL"), std::string(""));
  link.follow(true);
  CHECK_EQ(read(link, "LO 1\n"), std::string("[C1 HELLO 1]"));
}
