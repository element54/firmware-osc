// SPDX-License-Identifier: GPL-3.0-or-later
//
// osc::KeepRule: when a new firmware image on trial is kept.

#include <string>
#include <vector>

#include "check.hpp"
#include "osc/device.hpp"
#include "osc/fakes.hpp"
#include "osc/keep.hpp"

using osc::Micros;
using osc::Transport;

namespace {

constexpr Micros kSecond = 1'000'000;

/// A device with one output, a host on serial (1) and one on TCP (2).
struct Trial {
  osc::fakes::FakeHardware hardware;
  osc::fakes::MemoryStorage storage;
  osc::Device device{osc::Identity{"0.2.0", "test", "7C1F0A93D2E4", 1},
                     {{5, "GPIO5", true, true, true, true}},
                     hardware,
                     storage};
  osc::KeepRule rule;
  Micros now = kSecond;
  uint32_t next = 1;

  Trial() {
    device.begin(now);
    device.opened(1, Transport::Serial, now);
    device.opened(2, Transport::Tcp, now);
  }

  void say(osc::ConnId conn, const std::string& words) {
    device.receive(conn, "C" + std::to_string(next++) + " " + words, now);
    device.take_output(1);
    device.take_output(2);
  }

  /// Lets `span` pass in steps of 100 ms, the host on `conn` sending PING
  /// every 500 ms if `talking`; `true` if the rule kept the image by then.
  bool pass(Micros span, osc::ConnId conn = 1, bool talking = true) {
    const Micros end = now + span;
    Micros last_ping = now;
    while (now < end) {
      now += 100'000;
      if (talking && now - last_ping >= 500'000) {
        last_ping = now;
        say(conn, "PING");
      }
      device.poll(now);
      device.take_output(1);
      device.take_output(2);
      if (rule.update(device, now)) return true;
    }
    return false;
  }

  void configure(osc::ConnId conn) {
    say(conn, "CFG BEGIN");
    say(conn, "CFG OUT 5 init=L safe=L");
    say(conn, "CFG WATCHDOG " + std::to_string(osc::Device::kMinWatchdogMs));
    say(conn, "CFG END");
  }
};

}  // namespace

TEST(keep_rule_not_without_a_session) {
  Trial t;
  CHECK(!t.pass(60 * kSecond, 1, false));
  // INFO is no session.
  t.say(1, "INFO");
  CHECK(!t.pass(60 * kSecond, 1, false));
  CHECK(!t.rule.kept());
}

TEST(keep_rule_not_at_hello_but_after_30_s_held) {
  Trial t;
  t.say(1, "HELLO 1");
  CHECK(!t.rule.update(t.device, t.now));
  CHECK(!t.pass(29 * kSecond));
  CHECK(t.pass(2 * kSecond));
  CHECK(t.rule.kept());
  // Kept stays kept.
  CHECK(t.rule.update(t.device, t.now + 100 * kSecond));
}

TEST(keep_rule_starts_again_after_a_break) {
  Trial t;
  t.say(1, "HELLO 1");
  CHECK(!t.pass(20 * kSecond));
  // The host falls silent: no longer held.
  CHECK(!t.pass(3 * kSecond, 1, false));
  CHECK(!t.pass(20 * kSecond));
  CHECK(t.pass(11 * kSecond));
}

TEST(keep_rule_starts_again_after_a_watchdog_strike) {
  Trial t;
  t.say(1, "HELLO 1");
  t.configure(1);
  t.say(1, "OUT 5=H");  // Outputs live: the watchdog watches.
  CHECK(!t.pass(10 * kSecond));
  // A gap 0.1 s past the watchdog (the least, 1.5 s): it strikes, though
  // the host is still in touch (2 s) when it speaks again.
  const uint32_t before = t.device.watchdog_strikes();
  const Micros gap = static_cast<Micros>(osc::Device::kMinWatchdogMs) * 1000 + 100'000;
  static_assert(osc::Device::kMinWatchdogMs * 1000 + 100'000 < osc::Device::kInTouchFor,
                "still in touch after the gap");
  CHECK(!t.pass(gap, 1, false));
  CHECK_EQ(t.device.watchdog_strikes(), before + 1);
  t.say(1, "PING");
  CHECK(!t.pass(25 * kSecond));
  CHECK(t.pass(6 * kSecond));
}

TEST(keep_rule_not_at_a_bye_soon_after_hello) {
  Trial t;
  t.say(2, "HELLO 1");
  CHECK(!t.pass(5 * kSecond, 2));
  t.say(2, "BYE");
  CHECK_EQ(t.device.byes(), uint32_t(1));
  CHECK(!t.rule.update(t.device, t.now));
  CHECK(!t.pass(60 * kSecond, 2, false));
}

TEST(keep_rule_at_a_bye) {
  Trial t;
  t.say(2, "HELLO 1");
  CHECK(!t.pass(11 * kSecond, 2));
  CHECK_EQ(t.device.byes(), uint32_t(0));
  t.say(2, "BYE");
  CHECK_EQ(t.device.byes(), uint32_t(1));
  CHECK(t.rule.update(t.device, t.now));
}

TEST(keep_rule_not_for_a_connection_that_closes) {
  Trial t;
  t.say(2, "HELLO 1");
  CHECK(!t.pass(5 * kSecond, 2));
  t.device.closed(2, t.now);
  CHECK(!t.pass(60 * kSecond, 2, false));
}

TEST(keep_rule_ignores_what_came_before_it_looked) {
  Trial t;
  t.say(1, "HELLO 1");
  t.say(1, "BYE");
  CHECK(!t.rule.update(t.device, t.now));
  t.say(1, "HELLO 1");
  CHECK(!t.pass(11 * kSecond));
  t.say(1, "BYE");
  CHECK(t.rule.update(t.device, t.now));
}

TEST(keep_rule_not_for_a_session_held_without_its_host) {
  // A session outlives its connection for up to 60 s (section 4.1), but
  // only a host in touch shows that the firmware works.
  Trial t;
  t.say(2, "HELLO 1");
  CHECK(!t.pass(5 * kSecond, 2));
  t.device.closed(2, t.now);
  CHECK(t.device.held());
  CHECK(!t.pass(50 * kSecond, 2, false));
  CHECK(t.device.held());
}

TEST(keep_rule_not_for_a_host_that_only_asks_info) {
  // INFO keeps no session going: a program polling a serial port the
  // host left shows nothing.
  Trial t;
  t.say(1, "HELLO 1");
  CHECK(!t.pass(kSecond));
  for (int i = 0; i < 70; ++i) {
    t.say(1, "INFO");
    CHECK(!t.pass(kSecond, 1, false));
  }
  CHECK(!t.device.held());  // Expired 60 s after the last PING.
}

TEST(keep_rule_keeps_within_60_s_of_a_line_every_second) {
  // Section 8: a device keeps a firmware at the latest once a session with
  // a line that counts at least every second and no watchdog strike has
  // gone on 60 s on one connection.
  Trial t;
  t.say(1, "HELLO 1");
  t.configure(1);
  t.say(1, "OUT 5=H");
  bool kept = false;
  for (int second = 0; second < 60 && !kept; ++second) {
    t.now += kSecond;
    t.say(1, "PING");
    t.device.poll(t.now);
    kept = t.rule.update(t.device, t.now);
  }
  CHECK(kept);
  CHECK_EQ(t.device.watchdog_strikes(), uint32_t(0));
}
