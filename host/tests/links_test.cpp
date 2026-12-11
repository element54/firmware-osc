// SPDX-License-Identifier: GPL-3.0-or-later
//
// Several links to the device (e.g. USB and TCP), a host on one at a time.

#include <string>

#include "check.hpp"
#include "osrp/device.hpp"
#include "osrp/fakes.hpp"
#include "osrp/links.hpp"

namespace {

constexpr osrp::Links::Link kUsb = 1;
constexpr osrp::Links::Link kTcp = 2;

std::string command(uint32_t number, std::vector<std::string> fields) {
  return osrp::Line{osrp::Kind::Command, number, std::move(fields)}.encode();
}

struct Board {
  osrp::fakes::FakeHardware hardware;
  osrp::Device device{{"0.1.0", "test", "7C1F0A93D2E4", 1}, {}, hardware, nullptr};
  osrp::Links links{device};
  osrp::Micros now = 1'000'000;

  Board() { device.begin(now); }

  /// Whether `line` from `link` was answered.
  bool answered(osrp::Links::Link link, const std::string& line) {
    links.receive(link, line, now);
    return !device.take_output().empty();
  }
};

}  // namespace

TEST(links_a_line_on_an_idle_link_takes_it) {
  Board board;
  CHECK_EQ(int(board.links.active()), int(osrp::Links::kNone));
  CHECK(board.answered(kUsb, command(1, {"CAPS"})));
  CHECK_EQ(int(board.links.active()), int(kUsb));
}

TEST(links_only_hello_takes_over_from_another_link) {
  Board board;
  board.answered(kUsb, command(1, {"HELLO", "1"}));
  CHECK(!board.answered(kTcp, command(1, {"CAPS"})));
  CHECK_EQ(int(board.links.active()), int(kUsb));
  // A HELLO with a broken checksum is noise.
  std::string broken = command(1, {"HELLO", "1"});
  broken.back() = broken.back() == '0' ? '1' : '0';
  CHECK(!board.answered(kTcp, broken));
  CHECK_EQ(int(board.links.active()), int(kUsb));
  CHECK(board.answered(kTcp, command(1, {"HELLO", "1"}) + "\r"));
  CHECK_EQ(int(board.links.active()), int(kTcp));
  CHECK(board.answered(kTcp, command(2, {"CAPS"})));
}

TEST(links_a_new_connection_takes_over_and_its_end_frees_the_device) {
  Board board;
  board.answered(kUsb, command(1, {"HELLO", "1"}));
  board.links.opened(kTcp, board.now);
  CHECK_EQ(int(board.links.active()), int(kTcp));
  // The link that lost the host going away changes nothing.
  board.links.closed(kUsb, board.now);
  CHECK_EQ(int(board.links.active()), int(kTcp));
  board.links.closed(kTcp, board.now);
  CHECK_EQ(int(board.links.active()), int(osrp::Links::kNone));
  CHECK(board.answered(kUsb, command(1, {"HELLO", "1"})));
  CHECK_EQ(int(board.links.active()), int(kUsb));
}

TEST(links_the_device_speaks_only_while_a_link_is_active) {
  Board board;
  board.device.log("info", "nobody listens");
  CHECK(board.device.take_output().empty());
  board.links.opened(kTcp, board.now);
  board.device.log("info", "the host hears this");
  CHECK(!board.device.take_output().empty());
  board.links.closed(kTcp, board.now);
  board.device.log("info", "nobody listens");
  CHECK(board.device.take_output().empty());
}
