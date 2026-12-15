// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's side of OSRP where the session vectors (session_test.cpp)
// do not reach: what the ports see of it (connections, requests, settings
// they declare, the key) and the canonical form of a configuration.

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "osc/device.hpp"
#include "osc/fakes.hpp"
#include "osc/sha256.hpp"
#include "text.hpp"

namespace osc {
struct DeviceTestAccess {
  /// The last event sequence number given.
  static uint32_t last_event(const Device& device) { return device.last_seq_; }
  /// As if the device had given `last` events, all acknowledged.
  static void numbered_up_to(Device& device, uint32_t last) {
    device.last_seq_ = last;
    device.acked_ = last;
    device.sent_upto_ = last;
    device.highest_sent_ = last;
    device.buffer_.clear();
  }
};
}  // namespace osc

using osc::ConnId;
using osc::Micros;
using osc::Transport;

namespace {

using osc::fakes::FakeHardware;
using osc::fakes::MemoryStorage;

constexpr Micros kSecond = 1'000'000;
constexpr uint32_t kMaxWatchdogMs = osc::Device::kMaxWatchdogMs;
constexpr const char* kUid = "7C1F0A93D2E4";

std::vector<osc::PinInfo> pins() {
  std::vector<osc::PinInfo> all;
  for (uint8_t id : {4, 5, 6, 7}) {
    all.push_back({id, "GPIO" + std::to_string(id), true, true, true, true});
  }
  all.push_back({46, "GPIO46", true, false, false, false});
  return all;
}

osc::Setting brightness() {
  osc::Setting s;
  s.key = "brightness";
  s.type = osc::Setting::Type::Int;
  s.min = 0;
  s.max = 100;
  s.step = 10;
  s.initial = "60";
  s.label = "LED brightness";
  return s;
}

/// A port's settings handler that remembers what it was told.
struct Port : osc::SettingsPort {
  std::string refusal;
  std::vector<std::string> changed_keys;
  std::map<std::string, std::string> seen;
  std::string refuse(const std::map<std::string, std::string>& after) override {
    seen = after;
    return refusal;
  }
  void changed(const std::string& key) override { changed_keys.push_back(key); }
};

/// A device on a fake board, with connections opened as asked.
struct Bench {
  FakeHardware hardware;
  MemoryStorage storage;
  osc::Features features;
  std::unique_ptr<osc::Device> device;
  Micros now = kSecond;
  uint32_t next = 1;

  explicit Bench(osc::Features with = {}) : features(std::move(with)) { power_on(); }

  void power_on() {
    device = std::make_unique<osc::Device>(osc::Identity{"0.1.0", "test", kUid, 0x5D21A7F0}, pins(),
                                           hardware, storage, features);
    device->begin(now);
  }

  /// Sends `line` on `conn` (a command number added) and returns the
  /// lines that come back there, as read, without ticks and log lines.
  std::vector<osc::Line> say(ConnId conn, const std::string& words) {
    device->receive(conn, "C" + std::to_string(next++) + " " + words, now);
    return lines(conn);
  }

  /// The final line of the response, its fields joined.
  std::string ask(ConnId conn, const std::string& words) {
    std::string last = "(nothing)";
    for (const osc::Line& line : say(conn, words)) {
      if (line.kind != osc::Kind::Response) continue;
      last.clear();
      for (const std::string& field : line.fields) last += (last.empty() ? "" : " ") + field;
    }
    return last;
  }

  std::vector<osc::Line> lines(ConnId conn, bool all = false) {
    const std::string text = device->take_output(conn);
    std::vector<osc::Line> result;
    std::size_t start = 0;
    while (start < text.size()) {
      const std::size_t end = text.find('\n', start);
      osc::Line line;
      CHECK(osc::Line::parse(text.substr(start, end - start), line) == osc::LineError::None);
      CHECK(line.has_checksum);
      if (all || (line.kind != osc::Kind::Tick && line.kind != osc::Kind::Log)) result.push_back(line);
      start = end + 1;
    }
    return result;
  }

  /// Every byte sent on `conn`, as text.
  std::string raw(ConnId conn) { return device->take_output(conn); }

  std::string proof(const std::string& nonce_hex, const std::string& action) {
    uint8_t key[32];
    for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(i);
    osc::HmacSha256 mac(key, sizeof key);
    std::vector<uint8_t> nonce(nonce_hex.size() / 2);
    osc::text::parse_hex(nonce_hex, nonce.data(), nonce.size());
    mac.add(nonce.data(), nonce.size());
    mac.add(kUid);
    mac.add("\n");
    mac.add(action);
    const osc::Digest digest = mac.finish();
    return osc::text::hex(digest.data(), digest.size());
  }

  /// Sets the key 00…1F over `conn` (a serial link) and asks for a nonce.
  std::string nonce(ConnId conn) {
    if (!device->has_key()) {
      CHECK_EQ(ask(conn, "KEY set 000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F"),
               std::string("OK"));
    }
    const std::string answer = ask(conn, "AUTH hmac");
    return answer.substr(answer.find("nonce=") + 6);
  }
};

}  // namespace

TEST(cfg_is_the_sha256_of_the_canonical_form) {
  osc::Features features;
  features.persist = true;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  // The example of section 4.3.
  bench.ask(1, "CFG BEGIN");
  bench.ask(1, "CFG OUT 5 init=H safe=L");
  bench.ask(1, "CFG IN 46 debounce=20000");
  bench.ask(1, "CFG IN 4 pull=up debounce=500");
  bench.ask(1, "CFG WATCHDOG 2000");
  CHECK_EQ(bench.ask(1, "CFG END save=1"), std::string("OK cfg=024A23FEB0AF9C01"));
  CHECK_EQ(bench.device->cfg(), std::string("024A23FEB0AF9C01"));
  // Stored in its canonical form.
  CHECK_EQ(bench.storage.values["cfg"],
           std::string("IN 4 pull=up debounce=500\nIN 46 debounce=20000\nOUT 5 init=H safe=L\n"));
  // pull=none is the default; an empty configuration is the SHA-256 of
  // no bytes, CFG CLEAR none at all.
  bench.ask(1, "CFG BEGIN");
  bench.ask(1, "CFG IN 4 pull=none");
  const std::string with_none = bench.ask(1, "CFG END");
  bench.ask(1, "CFG BEGIN");
  bench.ask(1, "CFG IN 4");
  CHECK_EQ(bench.ask(1, "CFG END"), with_none);
  bench.ask(1, "CFG BEGIN");
  CHECK_EQ(bench.ask(1, "CFG END"), std::string("OK cfg=E3B0C44298FC1C14"));
  CHECK_EQ(bench.ask(1, "CFG CLEAR"), std::string("OK"));
  CHECK_EQ(bench.device->cfg(), std::string("none"));
  CHECK(bench.storage.values.count("cfg") == 0);
}

/// The session id of a HELLO's response.
std::string session_of(const std::string& answer) {
  const std::size_t at = answer.find("session=");
  return at == std::string::npos ? std::string() : answer.substr(at + 8, 16);
}

TEST(only_a_resume_moves_the_session_to_another_connection) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  device.opened(2, Transport::Tcp, bench.now);
  device.opened(3, Transport::Ble, bench.now);
  CHECK(!device.active().has_value());
  CHECK(!device.holder().has_value());
  CHECK(!device.holder_conn().has_value());
  // Anything but HELLO and INFO is dropped while not active.
  CHECK(bench.say(2, "PING").empty());
  CHECK_EQ(bench.say(2, "INFO").size(), std::size_t(1));
  std::string id = session_of(bench.ask(2, "HELLO 1"));
  CHECK(device.holder() == Transport::Tcp);
  // No takeover: a HELLO elsewhere is refused and changes nothing.
  CHECK_EQ(bench.ask(1, "HELLO 1"), std::string("ERR held"));
  CHECK(device.active() == ConnId{2});
  CHECK(device.take_ended().empty());
  // A resume over serial moves the session: the TCP connection is ended.
  id = session_of(bench.ask(1, "HELLO 1 resume=" + id));
  CHECK(device.holder() == Transport::Serial);
  CHECK(device.holder_conn() == ConnId{1});
  CHECK(device.take_ended() == std::vector<ConnId>{2});
  CHECK(bench.say(2, "INFO").empty());  // Gone for the device.
  // A resume over Bluetooth LE: the serial link stays open, not active.
  CHECK(bench.ask(3, "HELLO 1 resume=" + id).rfind("OK ", 0) == 0);
  CHECK(device.take_ended().empty());
  CHECK(device.holder() == Transport::Ble);
  CHECK_EQ(bench.say(1, "INFO").size(), std::size_t(1));
  // BYE ends the session.
  CHECK_EQ(bench.ask(3, "BYE"), std::string("OK"));
  CHECK(!device.holder().has_value());
  CHECK(!device.held());
}

TEST(the_holder_outlives_a_broken_connection_until_the_session_ends) {
  // The radios stay as the session wants them while its host may resume.
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Tcp, bench.now);
  bench.ask(1, "HELLO 1");
  device.closed(1, bench.now);
  CHECK(!device.active().has_value());
  CHECK(device.held());
  CHECK(device.holder() == Transport::Tcp);
  // Its number too, so that a port can tell what the session ran over.
  CHECK(device.holder_conn() == ConnId{1});
  device.poll(bench.now + osc::Device::kSessionFor - 1);
  CHECK(device.holder() == Transport::Tcp);
  device.poll(bench.now + osc::Device::kSessionFor);
  CHECK(!device.held());
  CHECK(!device.holder().has_value());
  CHECK(!device.holder_conn().has_value());
}

TEST(the_oldest_inactive_connection_makes_room) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(7, Transport::Tcp, bench.now);
  device.opened(8, Transport::Tcp, bench.now);
  device.opened(9, Transport::Ble, bench.now);
  CHECK(device.oldest_inactive(Transport::Tcp) == ConnId{7});
  bench.ask(7, "HELLO 1");
  CHECK(device.oldest_inactive(Transport::Tcp) == ConnId{8});
  CHECK(device.oldest_inactive(Transport::Ble) == ConnId{9});
  CHECK(!device.oldest_inactive(Transport::Serial).has_value());
  device.closed(8, bench.now);
  CHECK(!device.oldest_inactive(Transport::Tcp).has_value());
}

TEST(a_connection_is_closed_only_when_there_are_more_than_kept) {
  Bench bench;
  osc::Device& device = *bench.device;
  CHECK_EQ(device.count(Transport::Tcp), std::size_t{0});
  device.opened(7, Transport::Tcp, bench.now);
  device.opened(8, Transport::Tcp, bench.now);
  device.opened(9, Transport::Ble, bench.now);
  CHECK_EQ(device.count(Transport::Tcp), std::size_t{2});
  CHECK_EQ(device.count(Transport::Ble), std::size_t{1});
  CHECK_EQ(device.count(Transport::Serial), std::size_t{0});
  CHECK(!device.to_close(Transport::Tcp, 2).has_value());
  CHECK(device.to_close(Transport::Tcp, 1) == ConnId{7});
  bench.ask(7, "HELLO 1");
  // The active connection stays.
  CHECK(device.to_close(Transport::Tcp, 1) == ConnId{8});
  CHECK(!device.to_close(Transport::Ble, 1).has_value());
  device.closed(8, bench.now);
  CHECK_EQ(device.count(Transport::Tcp), std::size_t{1});
  CHECK(!device.to_close(Transport::Tcp, 0).has_value());
}

TEST(a_host_is_in_touch_for_2_s_after_its_last_line_that_counts) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Tcp, bench.now);
  device.opened(2, Transport::Tcp, bench.now);
  CHECK(!device.in_touch(bench.now));
  bench.ask(1, "HELLO 1");
  CHECK(device.in_touch(bench.now + 2 * kSecond - 1));
  CHECK(!device.in_touch(bench.now + 2 * kSecond));
  // INFO, also on the active connection, and a refused HELLO count for
  // nothing.
  bench.now += kSecond;
  bench.ask(1, "INFO");
  bench.ask(1, "HELLO 2");
  bench.ask(2, "HELLO 1");
  CHECK(!device.in_touch(bench.now + kSecond));
  bench.ask(1, "PING");
  CHECK(device.in_touch(bench.now + kSecond));
  // Without its connection the session is held, but nobody is in touch.
  device.closed(1, bench.now);
  CHECK(device.held());
  CHECK(!device.in_touch(bench.now));
}

TEST(ticks_and_log_lines_go_only_to_the_active_connection) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  device.opened(2, Transport::Tcp, bench.now);
  device.poll(bench.now + kSecond);
  device.log("info", "hello");
  CHECK(bench.raw(1).empty());
  CHECK(bench.raw(2).empty());
  bench.ask(2, "HELLO 1");
  bench.now += kSecond;
  device.poll(bench.now);
  device.edges_lost(3, bench.now);
  const auto lines = bench.lines(2, true);
  CHECK(lines.size() == 2);
  CHECK(lines[0].kind == osc::Kind::Tick);
  CHECK(lines[1].kind == osc::Kind::Log);
  CHECK_EQ(lines[1].fields[1], std::string("3 input edges lost"));
  CHECK(bench.raw(1).empty());
}

TEST(lines_of_an_unknown_connection_are_dropped) {
  Bench bench;
  bench.device->receive(5, "C1 INFO", bench.now);
  CHECK(bench.raw(5).empty());
}

TEST(settings_a_port_declares_are_listed_checked_and_kept) {
  Port port;
  osc::Features features;
  features.settings = {brightness()};
  osc::Setting greeting;
  greeting.key = "greeting";
  greeting.type = osc::Setting::Type::Text;
  greeting.max = 16;
  greeting.label = "Greeting";
  greeting.restart = true;
  features.settings.push_back(greeting);
  features.settings_port = &port;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  // No auth=1 setting: no AUTH.
  CHECK(bench.ask(1, "HELLO 1").find("auth=") == std::string::npos);
  CHECK_EQ(bench.ask(1, "AUTH hmac"), std::string("ERR unsupported"));
  CHECK_EQ(*bench.device->setting("brightness"), std::string("60"));
  // The port refuses a combination: nothing changes.
  port.refusal = "too bright for a greeting";
  bench.ask(1, "SET BEGIN");
  bench.ask(1, "SET brightness=90");
  const auto refused = bench.say(1, "SET END");
  CHECK_EQ(refused.back().fields[1], std::string("bad_args"));
  CHECK_EQ(refused.back().fields[2], std::string("too bright for a greeting"));
  CHECK_EQ(port.seen["brightness"], std::string("90"));
  CHECK_EQ(*bench.device->setting("brightness"), std::string("60"));
  // Taken: one in force at once, the port told; one waits for a restart.
  port.refusal.clear();
  bench.ask(1, "SET BEGIN");
  bench.ask(1, "SET brightness=90");
  bench.ask(1, "SET greeting=\"Hi there\"");
  CHECK_EQ(bench.ask(1, "SET END"), std::string("OK restart=1"));
  CHECK(port.changed_keys == std::vector<std::string>{"brightness"});
  CHECK_EQ(*bench.device->setting("brightness"), std::string("90"));
  CHECK_EQ(*bench.device->setting("greeting"), std::string(""));
  CHECK(bench.device->setting("volume") == nullptr);
  // After a restart both are in force.
  bench.power_on();
  CHECK_EQ(*bench.device->setting("brightness"), std::string("90"));
  CHECK_EQ(*bench.device->setting("greeting"), std::string("Hi there"));
}

TEST(settings_changed_at_the_device_are_events_and_stored) {
  Port port;
  osc::Features features;
  features.settings = {brightness()};
  features.settings_port = &port;
  Bench bench(features);
  CHECK(!bench.device->change({{"brightness", "55"}}, bench.now));
  CHECK(!bench.device->change({{"volume", "1"}}, bench.now));
  CHECK(bench.device->change({{"brightness", "50"}}, bench.now));
  CHECK(port.changed_keys == std::vector<std::string>{"brightness"});
  CHECK_EQ(osc::DeviceTestAccess::last_event(*bench.device), uint32_t{1});
  // The port refuses a combination: nothing changes, and it says why.
  port.refusal = "too dark";
  std::string why;
  CHECK(!bench.device->change({{"brightness", "0"}}, bench.now, &why));
  CHECK_EQ(why, std::string("too dark"));
  CHECK_EQ(port.seen["brightness"], std::string("0"));
  CHECK_EQ(*bench.device->setting("brightness"), std::string("50"));
  CHECK_EQ(osc::DeviceTestAccess::last_event(*bench.device), uint32_t{1});
  bench.power_on();
  CHECK_EQ(*bench.device->setting("brightness"), std::string("50"));
}

TEST(radio_settings_port_refuses_a_short_wifi_password) {
  osc::RadioSettingsPort port;
  osc::Features features;
  features.settings = osc::radio_settings(true, true);
  features.settings_port = &port;
  Bench bench(features);
  std::string why;
  CHECK(!bench.device->change({{"wifi_ssid", "Track"}, {"wifi_password", "1234567"}},
                              bench.now, &why));
  CHECK_EQ(why, osc::refuse_radio_settings({{"wifi_password", "1234567"}}));
  CHECK_EQ(*bench.device->setting("wifi_ssid"), std::string(""));
  why.clear();
  CHECK(bench.device->change({{"wifi_ssid", "Track"}, {"wifi_password", "12345678"}},
                             bench.now, &why));
  CHECK(why.empty());
  CHECK(port.refuse({{"wifi_password", ""}}).empty());
  CHECK(!port.refuse({{"wifi_password", "short"}}).empty());
}

TEST(reset_settings_puts_every_setting_back_to_its_default) {
  osc::RadioSettingsPort port;
  osc::Features features;
  features.settings = osc::radio_settings(true, true);
  features.settings_port = &port;
  Bench bench(features);
  CHECK(bench.device->change(
      {{"radios", "ble"}, {"wifi_ssid", "Track"}, {"wifi_password", "12345678"}}, bench.now));
  CHECK(bench.device->reset_settings(bench.now));
  // Stored, and in force after a restart.
  bench.power_on();
  for (const osc::Setting& setting : features.settings) {
    CHECK_EQ(*bench.device->setting(setting.key), setting.initial);
  }
  // Already the defaults: nothing to do.
  CHECK(bench.device->reset_settings(bench.now));
  // A device without settings has nothing to reset.
  Bench plain;
  CHECK(plain.device->reset_settings(plain.now));
}

TEST(volatile_settings_say_so_and_never_wait_for_a_restart) {
  osc::Features features;
  osc::Setting s = brightness();
  s.restart = true;
  features.settings = {s};
  features.settings_volatile = true;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  const auto caps = bench.say(1, "CAPS");
  CHECK_EQ(caps[1].fields.size(), std::size_t(3));
  CHECK_EQ(caps[1].fields[2], std::string("volatile=1"));
  const auto listed = bench.say(1, "SETTINGS");
  for (const std::string& field : listed[0].fields) CHECK(field != "restart=1");
  bench.ask(1, "SET BEGIN");
  bench.ask(1, "SET brightness=10");
  CHECK_EQ(bench.ask(1, "SET END"), std::string("OK"));
  CHECK(bench.storage.values.count("settings") == 0);
}

TEST(settings_a_device_may_not_offer_are_left_out) {
  osc::Features features;
  osc::Setting bad_key = brightness();
  bad_key.key = "Brightness";
  osc::Setting too_long;
  too_long.key = "long";
  too_long.type = osc::Setting::Type::Text;
  too_long.max = 65;
  too_long.label = "Long";
  osc::Setting wrong_initial = brightness();
  wrong_initial.key = "wrong";
  wrong_initial.initial = "55";
  // A line that does not fit loses its help first.
  osc::Setting wordy;
  wordy.key = "wordy";
  wordy.type = osc::Setting::Type::Text;
  wordy.max = 64;
  wordy.label = std::string(48, 'L');
  wordy.help = std::string(96, 'H');
  features.settings = {bad_key, too_long, wrong_initial, brightness(), brightness(), wordy};
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  const auto listed = bench.say(1, "SETTINGS");
  CHECK_EQ(listed.size(), std::size_t(3));
  CHECK_EQ(listed[0].fields[1], std::string("brightness"));
  CHECK_EQ(listed[1].fields[1], std::string("wordy"));
  for (const std::string& field : listed[1].fields) CHECK(field.rfind("help=", 0) != 0);
}

TEST(a_secret_never_leaves_the_device) {
  osc::Features features;
  features.settings = osc::radio_settings(true, true);
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  const std::string nonce = bench.nonce(1);
  bench.ask(1, "SET BEGIN");
  bench.ask(1, "SET wifi_password=hunter2hunter2");
  CHECK_EQ(bench.ask(1, "SET END proof=" +
                            bench.proof(nonce, "SET\nwifi_password=hunter2hunter2\n")),
           std::string("OK restart=1"));
  bench.say(1, "SETTINGS");
  bench.device->log("info", "a log line");
  bench.device->poll(bench.now + kSecond);
  bench.ask(1, "SETTINGS wifi_password");
  CHECK(bench.raw(1).find("hunter2") == std::string::npos);
  bench.power_on();
  CHECK_EQ(*bench.device->setting("wifi_password"), std::string("hunter2hunter2"));
}

TEST(radio_settings_are_osc_s_own) {
  const auto both = osc::radio_settings(true, true);
  CHECK_EQ(both.size(), std::size_t(3));
  CHECK_EQ(both[0].key, std::string("radios"));
  CHECK_EQ(both[0].initial, std::string("wifi,ble"));
  for (const osc::Setting& s : both) {
    CHECK(s.auth);
    CHECK(s.restart);
    CHECK(osc::setting_valid(s));
    CHECK(osc::setting_fits(s));
  }
  CHECK_EQ(osc::radio_settings(false, true).size(), std::size_t(1));
  CHECK_EQ(osc::radio_settings(false, true)[0].initial, std::string("ble"));
  CHECK(osc::radio_settings(false, false).empty());
  CHECK(osc::refuse_radio_settings({{"wifi_password", ""}}).empty());
  CHECK(osc::refuse_radio_settings({{"wifi_password", "12345678"}}).empty());
  CHECK(!osc::refuse_radio_settings({{"wifi_password", "1234567"}}).empty());
}

TEST(restart_update_and_bootloader_are_asked_of_the_port_after_the_response) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  osc::Features features;
  features.settings = {brightness()};
  features.updater = &updater;
  features.bootloader = true;
  Bench bench(features);
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  CHECK(device.take_request() == osc::Request::None);
  const auto caps = bench.say(1, "CAPS");
  CHECK_EQ(caps[1].fields[1], std::string("update"));
  CHECK_EQ(caps[1].fields[2], std::string("max=4096"));
  CHECK_EQ(caps[2].fields[1], std::string("bootloader"));
  CHECK_EQ(caps[3].fields[1], std::string("settings"));
  CHECK_EQ(bench.ask(1, "RESTART"), std::string("OK"));
  CHECK(device.take_request() == osc::Request::Restart);
  CHECK(device.take_request() == osc::Request::None);
  CHECK_EQ(bench.ask(1, "BOOTLOADER"), std::string("ERR auth_required"));
  const std::string nonce = bench.nonce(1);
  CHECK_EQ(bench.ask(1, "BOOTLOADER proof=" + bench.proof(nonce, "BOOTLOADER\n")), std::string("OK"));
  CHECK(device.take_request() == osc::Request::Bootloader);
  // An image of three bytes: "abc".
  const std::string sha = "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD";
  const std::string next = bench.nonce(1);
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=3 sha256=" + sha + " proof=" +
                            bench.proof(next, "UPDATE " + sha + "\n")),
           std::string("OK chunk=128"));
  CHECK_EQ(bench.ask(1, "UPDATE DATA 0 YWJj"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "UPDATE END"), std::string("OK"));
  CHECK(device.take_request() == osc::Request::None);
  CHECK_EQ(bench.ask(1, "UPDATE APPLY"), std::string("OK"));
  CHECK(updater.activated);
  CHECK(device.take_request() == osc::Request::Apply);
}

TEST(a_key_is_set_over_serial_only_and_cleared_at_the_device) {
  osc::Features features;
  features.bootloader = true;
  Bench bench(features);
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Tcp, bench.now);
  device.opened(2, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  const std::string key = "KEY set 000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F";
  CHECK_EQ(bench.ask(1, key), std::string("ERR insecure_link"));
  bench.ask(1, "BYE");
  bench.ask(2, "HELLO 1");
  CHECK_EQ(bench.ask(2, key), std::string("OK"));
  CHECK(device.has_key());
  CHECK_EQ(bench.storage.values["key"],
           std::string("000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F"));
  bench.power_on();
  CHECK(bench.device->has_key());
  CHECK(bench.device->clear_key());
  CHECK(!bench.device->has_key());
  CHECK(bench.storage.values.count("key") == 0);
}

TEST(a_session_id_is_random_and_shown_only_to_its_hello) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  const std::string first = session_of(bench.ask(1, "HELLO 1"));
  const std::string resumed = session_of(bench.ask(1, "HELLO 1 resume=" + first));
  bench.ask(1, "BYE");
  const std::string second = session_of(bench.ask(1, "HELLO 1 colour=red"));
  CHECK(first.size() == 16 && resumed.size() == 16 && second.size() == 16);
  CHECK(first != resumed && first != second && resumed != second);
  CHECK(bench.ask(1, "INFO").find("session") == std::string::npos);
}

// ---------------------------------------------------------------------------
// Found by review: lines that feed nothing, limits, ordering, number wrap,
// unknown fields, the order of errors, long checks done in steps.

namespace {

std::vector<std::string> texts(const std::vector<osc::Line>& lines) {
  std::vector<std::string> result;
  for (const osc::Line& line : lines) {
    std::string text = line.kind == osc::Kind::Event ? "E" + std::to_string(line.number)
                                                     : "R" + std::to_string(line.number);
    for (const std::string& field : line.fields) text += " " + field;
    result.push_back(text);
  }
  return result;
}

/// A bench with a host on serial link 1, a session started, and `lines`
/// configured.
void configure(Bench& bench, const std::vector<std::string>& lines) {
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  bench.ask(1, "CFG BEGIN");
  for (const std::string& line : lines) CHECK_EQ(bench.ask(1, "CFG " + line), std::string("OK"));
  CHECK(bench.ask(1, "CFG END").rfind("OK", 0) == 0);
}

std::string base64(const std::vector<uint8_t>& bytes) {
  static const char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string text;
  for (std::size_t i = 0; i < bytes.size(); i += 3) {
    const uint32_t group = static_cast<uint32_t>(bytes[i]) << 16 |
                           (i + 1 < bytes.size() ? static_cast<uint32_t>(bytes[i + 1]) << 8 : 0) |
                           (i + 2 < bytes.size() ? bytes[i + 2] : 0);
    text.push_back(kDigits[group >> 18 & 63]);
    text.push_back(kDigits[group >> 12 & 63]);
    text.push_back(i + 1 < bytes.size() ? kDigits[group >> 6 & 63] : '=');
    text.push_back(i + 2 < bytes.size() ? kDigits[group & 63] : '=');
  }
  return text;
}

}  // namespace

TEST(lines_of_the_device_s_own_kinds_feed_neither_watchdog_nor_held) {
  // A terminal echoing the device's lines back is no host.
  Bench bench;
  configure(bench, {"OUT 5 init=L safe=L"});
  CHECK_EQ(bench.ask(1, "OUT 5=H"), std::string("OK"));
  for (int i = 0; i < 4; ++i) {
    bench.now += kSecond;
    for (const char* echo : {"T 5", "R1 OK", "E1 IN 4 L 1", "L info \"x\""}) {
      bench.device->receive(1, echo, bench.now);
    }
    bench.device->poll(bench.now);
  }
  CHECK(bench.device->in_safe_state());
  CHECK(!bench.device->in_touch(bench.now));
  // Acknowledgements are the host's: they feed it.
  Bench acked;
  configure(acked, {"OUT 5 init=L safe=L"});
  acked.ask(1, "OUT 5=H");
  for (int i = 0; i < 4; ++i) {
    acked.now += kSecond;
    acked.device->receive(1, "A1", acked.now);
    acked.device->poll(acked.now);
  }
  CHECK(!acked.device->in_safe_state());
}

TEST(a_configuration_takes_a_limited_number_of_links) {
  Bench bench;
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  bench.ask(1, "CFG BEGIN");
  bench.ask(1, "CFG IN 4");
  bench.ask(1, "CFG OUT 5");
  for (std::size_t i = 0; i < osc::Device::kMaxLinks; ++i) {
    CHECK_EQ(bench.ask(1, "CFG LINK 4 5 when=L set=L"), std::string("OK"));
  }
  CHECK_EQ(bench.ask(1, "CFG LINK 4 5 when=L set=L"), std::string("ERR too_long"));
  CHECK_EQ(bench.ask(1, "CFG END"), std::string("ERR too_long"));
}

TEST(changes_at_the_same_instant_go_by_pin_and_after_events_sent_again) {
  Bench bench;
  configure(bench, {"IN 4", "IN 5"});
  bench.ask(1, "START from=1");
  bench.now += 10;
  bench.device->edge(5, osc::Level::Low, bench.now);
  bench.device->edge(4, osc::Level::Low, bench.now);
  bench.device->poll(bench.now);
  CHECK(texts(bench.lines(1)) == (std::vector<std::string>{"E1 IN 4 L 1000010", "E2 IN 5 L 1000010"}));
  bench.device->receive(1, "A2", bench.now);
  // E3 waits a second; a change then comes after it is sent again.
  bench.device->edge(4, osc::Level::High, bench.now);
  bench.device->poll(bench.now);
  CHECK_EQ(bench.lines(1).size(), std::size_t(1));
  bench.now += kSecond;
  bench.device->receive(1, "C90 PING", bench.now);
  bench.lines(1);
  bench.device->edge(5, osc::Level::High, bench.now);
  bench.device->poll(bench.now);
  CHECK(texts(bench.lines(1)) ==
        (std::vector<std::string>{"E3 IN 4 H 1000010", "E4 IN 5 H 2000010"}));
}

TEST(a_short_pulse_delivered_before_poll_is_reported_whole) {
  // Both edges reach the core before it looks: the change before the
  // second edge was due already. Changes waiting go by when they were due.
  Bench bench;
  configure(bench, {"IN 4", "IN 5 debounce=500"});
  bench.ask(1, "START from=1");
  bench.device->edge(4, osc::Level::Low, bench.now + 100);
  bench.device->edge(4, osc::Level::High, bench.now + 3100);
  bench.device->edge(5, osc::Level::Low, bench.now + 200);
  bench.device->edge(5, osc::Level::High, bench.now + 1200);
  bench.now += 4000;
  bench.device->poll(bench.now);
  CHECK(texts(bench.lines(1)) ==
        (std::vector<std::string>{"E1 IN 4 L 1000100", "E2 IN 5 L 1000200", "E3 IN 5 H 1001200",
                                  "E4 IN 4 H 1003100"}));
}

TEST(no_event_is_numbered_past_the_last_number) {
  Bench bench;
  configure(bench, {"IN 4", "OUT 5", "LINK 4 5 when=L set=L"});
  bench.ask(1, "START from=1");
  osc::DeviceTestAccess::numbered_up_to(*bench.device, 0xFFFFFFFEu);
  bench.device->edge(4, osc::Level::Low, bench.now);
  bench.device->poll(bench.now);
  // The IN takes the last number; its LINK is dropped and counted.
  CHECK(texts(bench.lines(1)) == (std::vector<std::string>{"E4294967295 IN 4 L 1000000"}));
  CHECK_EQ(osc::DeviceTestAccess::last_event(*bench.device), 0xFFFFFFFFu);
  CHECK(bench.device->take_request() == osc::Request::Restart);
  bench.device->receive(1, "A4294967295", bench.now);
  bench.device->edge(4, osc::Level::High, bench.now + 1);
  bench.device->poll(bench.now + 1);
  CHECK(bench.lines(1).empty());
  CHECK_EQ(osc::DeviceTestAccess::last_event(*bench.device), 0xFFFFFFFFu);
}

TEST(unknown_fields_after_the_arguments_are_ignored) {
  osc::Features features;
  features.persist = true;
  features.settings = {brightness()};
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  CHECK_EQ(bench.ask(1, "SET BEGIN future=1"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "SET brightness=80 future=1"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "SET END future=1"), std::string("OK"));
  CHECK_EQ(bench.say(1, "SETTINGS brightness future=1").size(), std::size_t(2));
  CHECK_EQ(bench.ask(1, "NAME \"Basement\" future=1"), std::string("OK"));
  CHECK_EQ(bench.device->name(), std::string("Basement"));
  // Arguments are never ignored.
  CHECK_EQ(bench.ask(1, "NAME Basement Track"), std::string("ERR bad_args"));
  CHECK_EQ(bench.ask(1, "SETTINGS brightness demo"), std::string("ERR bad_args"));
}

TEST(cfg_end_storing_without_persist_is_unsupported_before_all_else) {
  Bench bench;
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  CHECK_EQ(bench.ask(1, "CFG END save=1"), std::string("ERR unsupported"));
  CHECK_EQ(bench.ask(1, "CFG END"), std::string("ERR not_configured"));
}

TEST(a_large_image_is_checked_in_steps_with_ticks_between) {
  osc::fakes::MemoryUpdater updater(1 << 20, 128);
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  std::vector<uint8_t> image(64 * 1024);
  for (std::size_t i = 0; i < image.size(); ++i) image[i] = static_cast<uint8_t>(i * 7);
  osc::Sha256 sha;
  sha.add(image.data(), image.size());
  const osc::Digest digest = sha.finish();
  const std::string hex = osc::text::hex(digest.data(), digest.size());
  const std::string nonce = bench.nonce(1);
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=65536 sha256=" + hex + " proof=" +
                            bench.proof(nonce, "UPDATE " + hex + "\n")),
           std::string("OK chunk=128"));
  for (std::size_t offset = 0; offset < image.size(); offset += 128) {
    const std::vector<uint8_t> block(image.begin() + static_cast<std::ptrdiff_t>(offset),
                                     image.begin() + static_cast<std::ptrdiff_t>(offset + 128));
    bench.ask(1, "UPDATE DATA " + std::to_string(offset) + " " + base64(block));
  }
  for (const char* step : {"END", "APPLY"}) {
    const uint32_t number = bench.next;
    CHECK(bench.say(1, std::string("UPDATE ") + step).empty());
    // The same number again while it works is dropped.
    bench.device->receive(1, "C" + std::to_string(number) + " UPDATE " + step, bench.now);
    CHECK(bench.lines(1).empty());
    // Other UPDATE commands wait for it: busy. (They take numbers of their
    // own, which the test skips when it looks for the answer.)
    CHECK_EQ(bench.ask(1, "UPDATE DATA 0 " + base64(std::vector<uint8_t>(128, 0))), std::string("ERR busy"));
    CHECK_EQ(bench.ask(1, "UPDATE END"), std::string("ERR busy"));
    int polls = 0;
    std::vector<osc::Line> answer;
    while (answer.empty() && polls < 100) {
      bench.now += osc::Device::kTickEvery;
      bench.device->poll(bench.now);
      bool ticked = false;
      for (const osc::Line& line : bench.lines(1, true)) {
        if (line.kind == osc::Kind::Tick) ticked = true;
        if (line.kind == osc::Kind::Response) answer.push_back(line);
      }
      if (!ticked && answer.empty()) {
        CHECK(ticked || !answer.empty());
        break;
      }
      ++polls;
    }
    CHECK(polls > 1);
    CHECK_EQ(answer.size(), std::size_t(1));
    if (answer.size() != 1) return;
    CHECK_EQ(answer[0].number, number);
    CHECK_EQ(answer[0].fields[0], std::string("OK"));
    // Sent again after its answer, it is answered again, not carried out
    // again (APPLY again would be not_configured).
    bench.device->receive(1, "C" + std::to_string(number) + " UPDATE " + step, bench.now);
    const auto again = bench.lines(1);
    CHECK_EQ(again.size(), std::size_t(1));
    if (again.size() == 1) CHECK_EQ(again[0].fields[0], std::string("OK"));
  }
  CHECK(updater.activated);
  CHECK(bench.device->take_request() == osc::Request::Apply);
}


namespace {

/// A bench with a 64 KiB image sent and proved, so that `UPDATE END`
/// takes more than one poll to check it.
struct ImageBench {
  osc::fakes::MemoryUpdater updater{1 << 20, 128};
  Bench bench{with(updater)};
  std::string session;

  static osc::Features with(osc::fakes::MemoryUpdater& updater) {
    osc::Features features;
    features.updater = &updater;
    return features;
  }

  ImageBench() {
    bench.device->opened(1, Transport::Serial, bench.now);
    const std::string hello = bench.ask(1, "HELLO 1");
    const std::size_t at = hello.find("session=") + 8;
    session = hello.substr(at, hello.find(' ', at) - at);
    std::vector<uint8_t> image(64 * 1024);
    for (std::size_t i = 0; i < image.size(); ++i) image[i] = static_cast<uint8_t>(i * 7);
    osc::Sha256 sha;
    sha.add(image.data(), image.size());
    const osc::Digest digest = sha.finish();
    const std::string hex = osc::text::hex(digest.data(), digest.size());
    const std::string nonce = bench.nonce(1);
    CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=65536 sha256=" + hex + " proof=" +
                              bench.proof(nonce, "UPDATE " + hex + "\n")),
             std::string("OK chunk=128"));
    for (std::size_t offset = 0; offset < image.size(); offset += 128) {
      const std::vector<uint8_t> block(image.begin() + static_cast<std::ptrdiff_t>(offset),
                                       image.begin() + static_cast<std::ptrdiff_t>(offset + 128));
      bench.ask(1, "UPDATE DATA " + std::to_string(offset) + " " + base64(block));
    }
  }

  /// Polls until a response comes on connection 1 or 100 polls passed.
  std::vector<osc::Line> responses() {
    std::vector<osc::Line> answer;
    for (int polls = 0; answer.empty() && polls < 100; ++polls) {
      bench.now += osc::Device::kTickEvery;
      bench.device->poll(bench.now);
      for (const osc::Line& line : bench.lines(1)) {
        if (line.kind == osc::Kind::Response) answer.push_back(line);
      }
    }
    return answer;
  }
};

}  // namespace

TEST(other_commands_are_answered_while_an_image_is_checked) {
  ImageBench image;
  Bench& bench = image.bench;
  const uint32_t end = bench.next;
  CHECK(bench.say(1, "UPDATE END").empty());
  // Answered at once, before END (section 8).
  const std::string ping = bench.ask(1, "PING");
  CHECK_EQ(ping.substr(0, 3), std::string("OK "));
  const auto answer = image.responses();
  CHECK_EQ(answer.size(), std::size_t(1));
  if (answer.size() != 1) return;
  CHECK_EQ(answer[0].number, end);
  // END is the last command once answered: sent again, its own lines come
  // again, not a PING's made afresh.
  bench.device->receive(1, "C" + std::to_string(end) + " UPDATE END", bench.now);
  const auto again = bench.lines(1);
  CHECK_EQ(again.size(), std::size_t(1));
  if (again.size() == 1) {
    CHECK_EQ(again[0].number, end);
    CHECK_EQ(again[0].fields.size(), std::size_t(1));
    CHECK_EQ(again[0].fields[0], std::string("OK"));
  }
}

TEST(a_command_before_end_stays_the_last_until_end_is_answered) {
  ImageBench image;
  Bench& bench = image.bench;
  const uint32_t ping = bench.next;
  const std::string first = bench.ask(1, "PING");
  CHECK_EQ(first.substr(0, 3), std::string("OK "));
  CHECK(bench.say(1, "UPDATE END").empty());
  // The PING sent again meanwhile is answered afresh, as a PING.
  bench.now += 1000;
  bench.device->receive(1, "C" + std::to_string(ping) + " PING", bench.now);
  const auto again = bench.lines(1);
  CHECK_EQ(again.size(), std::size_t(1));
  if (again.size() == 1) {
    CHECK_EQ(again[0].number, ping);
    CHECK_EQ(again[0].fields.size(), std::size_t(2));
    if (again[0].fields.size() == 2) CHECK_EQ(again[0].fields[1], std::to_string(bench.now));
  }
}

TEST(whatever_drops_an_update_drops_it_during_the_check_without_an_answer) {
  for (const std::string how : {"BYE", "HELLO", "resumed elsewhere", "closed"}) {
    ImageBench image;
    Bench& bench = image.bench;
    CHECK(bench.say(1, "UPDATE END").empty());
    if (how == "BYE") {
      CHECK_EQ(bench.ask(1, "BYE"), std::string("OK"));
    } else if (how == "HELLO") {
      // A valid HELLO begins the connection afresh.
      CHECK_EQ(bench.ask(1, "HELLO 1 resume=" + image.session).substr(0, 3), std::string("OK "));
    } else if (how == "resumed elsewhere") {
      bench.device->opened(2, Transport::Serial, bench.now);
      CHECK_EQ(bench.ask(2, "HELLO 1 resume=" + image.session).substr(0, 3), std::string("OK "));
    } else {
      bench.device->closed(1, bench.now);
    }
    CHECK(image.updater.image.empty());
    if (how != "closed") CHECK(image.responses().empty());
    CHECK(!image.updater.activated);
  }
}
TEST(a_hello_counts_as_sent_again_only_right_after_itself) {
  Bench bench;
  bench.device->opened(1, Transport::Serial, bench.now);
  auto conn = [](const std::string& answer) {
    const std::size_t at = answer.find("conn=");
    return answer.substr(at + 5, answer.find(' ', at) - at - 5);
  };
  auto hello = [&](const char* line) {
    bench.device->receive(1, line, bench.now);
    const auto lines = bench.lines(1);
    std::string text;
    for (const std::string& field : lines.back().fields) text += field + " ";
    return text;
  };
  const std::string first = hello("C1 HELLO 1");
  CHECK_EQ(conn(first), std::string("1"));
  CHECK_EQ(conn(hello("C1 HELLO 1")), std::string("1"));
  // INFO and a refused HELLO are no lines that count: still sent again.
  bench.device->receive(1, "C2 INFO", bench.now);
  CHECK_EQ(conn(hello("C1 HELLO 1")), std::string("1"));
  CHECK_EQ(hello("C3 HELLO 2").rfind("ERR unsupported", 0), std::size_t(0));
  CHECK_EQ(conn(hello("C1 HELLO 1")), std::string("1"));
  // An acknowledgement counts: the same line is new, and refused.
  bench.device->receive(1, "A1", bench.now);
  CHECK_EQ(hello("C1 HELLO 1").rfind("ERR held", 0), std::size_t(0));
  CHECK_EQ(hello("C1 HELLO 1").rfind("ERR held", 0), std::size_t(0));
  // A resume sent again after a negative acknowledgement is new: the id
  // it came with is kept no longer, and it is refused.
  const std::string resume = "C4 HELLO 1 resume=" + session_of(first);
  CHECK_EQ(conn(hello(resume.c_str())), std::string("2"));
  CHECK_EQ(conn(hello(resume.c_str())), std::string("2"));
  bench.device->receive(1, "N1", bench.now);
  CHECK_EQ(hello(resume.c_str()).rfind("ERR no_session", 0), std::size_t(0));
}

TEST(start_acknowledges_every_event_before_its_number) {
  Bench bench;
  configure(bench, {"IN 4"});
  for (int i = 0; i < 3; ++i) {
    bench.now += 10;
    bench.device->edge(4, i % 2 == 0 ? osc::Level::Low : osc::Level::High, bench.now);
    bench.device->poll(bench.now);
  }
  bench.ask(1, "HELLO 1");
  CHECK(texts(bench.say(1, "START from=3")).back() == "E3 IN 4 L 1000030");
  // A new session from 1 starts at the first not acknowledged: E3.
  bench.ask(1, "HELLO 1 x=1");
  const auto again = texts(bench.say(1, "START from=1"));
  CHECK(again.size() == 3);
  CHECK(again.back() == "E3 IN 4 L 1000030");
}

TEST(a_new_configuration_releases_by_ascending_output) {
  Bench bench;
  bench.hardware.levels[4] = osc::Level::Low;
  configure(bench, {"IN 4", "OUT 7", "OUT 5", "LINK 4 7 when=L set=L", "LINK 4 5 when=L set=L"});
  const auto held = texts(bench.say(1, "START from=1"));
  CHECK(held.size() == 4);
  CHECK(held[2] == "E1 LINK 7 held 1000000");
  CHECK(held[3] == "E2 LINK 5 held 1000000");
  const std::string number = std::to_string(bench.next);
  CHECK(texts(bench.say(1, "CFG CLEAR")) ==
        (std::vector<std::string>{"R" + number + " OK", "E3 LINK 5 released 1000000",
                                  "E4 LINK 7 released 1000000"}));
}

TEST(a_link_whose_input_line_changed_starts_afresh) {
  Bench bench;
  configure(bench, {"IN 4", "OUT 5", "LINK 4 5 when=L set=L"});
  bench.ask(1, "START from=1");
  bench.device->edge(4, osc::Level::Low, bench.now);
  bench.device->poll(bench.now);
  bench.hardware.levels[4] = osc::Level::High;
  bench.device->edge(4, osc::Level::High, bench.now);
  bench.device->poll(bench.now);
  bench.lines(1);  // IN L, LINK held, IN H: the latch holds.
  bench.ask(1, "CFG BEGIN");
  bench.ask(1, "CFG IN 4 pull=up");
  bench.ask(1, "CFG OUT 5");
  bench.ask(1, "CFG LINK 4 5 when=L set=L");
  const auto end = texts(bench.say(1, "CFG END"));
  CHECK(end.size() == 2);
  CHECK(end.back() == "E4 LINK 5 released 1000000");
}

TEST(auth_without_a_key_is_auth_required_even_while_busy) {
  osc::Features features;
  features.bootloader = true;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  bench.nonce(1);
  CHECK_EQ(bench.ask(1, "BOOTLOADER proof=" + std::string(64, '0')), std::string("ERR auth_failed"));
  CHECK_EQ(bench.ask(1, "AUTH hmac"), std::string("ERR busy"));
  CHECK(bench.device->clear_key());
  CHECK_EQ(bench.ask(1, "AUTH hmac"), std::string("ERR auth_required"));
}

TEST(n_beyond_the_last_event_is_ignored) {
  Bench bench;
  configure(bench, {"IN 4"});
  bench.ask(1, "START from=1");
  bench.device->edge(4, osc::Level::Low, bench.now);
  bench.device->poll(bench.now);
  CHECK_EQ(bench.lines(1).size(), std::size_t(1));
  bench.device->receive(1, "N2", bench.now);
  CHECK(bench.lines(1).empty());
  bench.device->receive(1, "N1", bench.now);
  CHECK_EQ(bench.lines(1).size(), std::size_t(1));
}

TEST(n_beyond_the_last_event_does_not_restart_the_second) {
  Bench bench;
  configure(bench, {"IN 4"});
  bench.ask(1, "START from=1");
  bench.device->edge(4, osc::Level::Low, bench.now);
  bench.device->poll(bench.now);
  bench.lines(1);
  bench.device->receive(1, "N5", bench.now + 900'000);
  bench.device->poll(bench.now + kSecond);
  CHECK_EQ(bench.lines(1).size(), std::size_t(1));
}

TEST(an_update_under_way_ends_with_its_connection) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  const std::string sha = "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD";
  const std::string nonce = bench.nonce(1);
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=3 sha256=" + sha + " proof=" +
                            bench.proof(nonce, "UPDATE " + sha + "\n")),
           std::string("OK chunk=128"));
  CHECK_EQ(updater.image.size(), std::size_t(3));
  bench.device->closed(1, bench.now);
  CHECK(updater.image.empty());
}

TEST(a_pulse_exactly_as_long_as_the_debounce_time_is_reported) {
  // "That long counts" (section 4.4), whether the core looks between the
  // edges or only after both.
  for (const bool look_between : {false, true}) {
    Bench bench;
    configure(bench, {"IN 5 debounce=500"});
    bench.ask(1, "START from=1");
    bench.device->edge(5, osc::Level::Low, bench.now + 100);
    if (look_between) bench.device->poll(bench.now + 600);
    bench.device->edge(5, osc::Level::High, bench.now + 600);
    bench.device->poll(bench.now + 1100);
    CHECK(texts(bench.lines(1)) ==
          (std::vector<std::string>{"E1 IN 5 L 1000100", "E2 IN 5 H 1000600"}));
  }
}

TEST(a_level_whose_edge_was_lost_is_read_again) {
  // A bouncing chaos switch: its release is among the edges lost.
  Bench bench;
  configure(bench, {"IN 5 debounce=500", "OUT 6 init=H safe=L", "LINK 5 6 when=L set=L mode=follow"});
  bench.ask(1, "START from=1");
  bench.ask(1, "OUT 6=H");
  CHECK(bench.hardware.outputs[6] == osc::Level::High);
  auto& device = *bench.device;
  device.edge(5, osc::Level::Low, bench.now + 100);
  device.poll(bench.now + 1000);
  CHECK(bench.hardware.outputs[6] == osc::Level::Low);
  bench.lines(1);

  bench.hardware.levels[5] = osc::Level::High;
  device.edges_lost(0, bench.now + 2000);
  device.poll(bench.now + 3000);
  CHECK(bench.hardware.outputs[6] == osc::Level::Low);
  device.edges_lost(2, bench.now + 4000);
  device.poll(bench.now + 4499);
  CHECK(bench.hardware.outputs[6] == osc::Level::Low);
  device.poll(bench.now + 4500);
  CHECK(bench.hardware.outputs[6] == osc::Level::High);
  const auto lines = texts(bench.lines(1));
  CHECK(std::count(lines.begin(), lines.end(), "E3 IN 5 H 1004000") == 1);
}

TEST(a_change_under_way_settles_anew_after_lost_edges) {
  for (const bool holds : {true, false}) {
    Bench bench;
    configure(bench, {"IN 5 debounce=500"});
    bench.ask(1, "START from=1");
    auto& device = *bench.device;
    device.edge(5, osc::Level::Low, bench.now + 100);
    bench.hardware.levels[5] = holds ? osc::Level::Low : osc::Level::High;
    // Long enough since the last edge known, but others were lost.
    device.edges_lost(1, bench.now + 900);
    device.poll(bench.now + 1399);
    const auto before = texts(bench.lines(1));
    CHECK(std::none_of(before.begin(), before.end(),
                       [](const std::string& line) { return line[0] == 'E'; }));
    device.poll(bench.now + 1400);
    const auto after = texts(bench.lines(1));
    CHECK_EQ(std::count(after.begin(), after.end(), "E1 IN 5 L 1000100"), holds ? 1 : 0);
  }
}

// ---------------------------------------------------------------------------
// One session at a time (sections 3 and 4.1), where the vectors do not
// reach.

TEST(the_watchdog_limits_are_those_of_the_specification) {
  // Section 4.3: from 1500 to 60000, default 2000.
  CHECK_EQ(osc::Device::kMinWatchdogMs, uint32_t(1500));
  CHECK_EQ(osc::Device::kDefaultWatchdogMs, uint32_t(2000));
  CHECK_EQ(osc::Device::kMaxWatchdogMs, uint32_t(60000));
}

TEST(a_stored_watchdog_above_the_most_is_a_configuration_not_used) {
  // Like any stored configuration that does not fit: the most is used,
  // one more leaves none in force.
  for (const uint32_t watchdog : {kMaxWatchdogMs, kMaxWatchdogMs + 1}) {
    osc::Features features;
    features.persist = true;
    Bench bench(features);
    bench.storage.values["cfg"] =
        "OUT 5 init=H safe=L\nWATCHDOG " + std::to_string(watchdog) + "\n";
    bench.power_on();
    bench.device->opened(1, Transport::Serial, bench.now);
    CHECK_EQ(bench.device->cfg() != "none", watchdog <= kMaxWatchdogMs);
  }
}

TEST(a_session_expires_before_a_line_is_read_watchdog_first) {
  // No poll between the last line and one after the time is up.
  Bench bench;
  configure(bench, {"OUT 5 init=L safe=L", "WATCHDOG " + std::to_string(kMaxWatchdogMs)});
  CHECK_EQ(bench.ask(1, "START from=1"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "OUT 5=H"), std::string("OK"));
  bench.device->opened(2, Transport::Tcp, bench.now);
  bench.now += osc::Device::kSessionFor;
  CHECK(bench.ask(2, "INFO").find("held=0") != std::string::npos);
  CHECK(bench.device->in_safe_state());
  // The watchdog struck and reported it on the connection then active;
  // the session ended after.
  const auto sent = texts(bench.lines(1));
  CHECK(sent.size() == 1);
  CHECK_EQ(sent.at(0), "E1 SAFE " + std::to_string(bench.now) + " watchdog");
  CHECK_EQ(bench.device->watchdog_strikes(), uint32_t(1));
  CHECK(bench.say(1, "PING").empty());  // No longer active.
}

TEST(expiry_drops_what_the_session_collected) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.ask(1, "HELLO 1");
  const std::string sha = "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD";
  const std::string nonce = bench.nonce(1);
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=3 sha256=" + sha + " proof=" +
                            bench.proof(nonce, "UPDATE " + sha + "\n")),
           std::string("OK chunk=128"));
  bench.ask(1, "CFG BEGIN");
  // The serial link stays open and, but for INFO, silent.
  bench.now += 30 * kSecond;
  bench.ask(1, "INFO");
  bench.now += 30 * kSecond;
  bench.device->poll(bench.now);
  CHECK(!bench.device->held());
  CHECK(updater.image.empty());
  CHECK(bench.device->active() == std::nullopt);
  bench.ask(1, "HELLO 1");
  CHECK_EQ(bench.ask(1, "CFG END"), std::string("ERR not_configured"));
}

TEST(info_keeps_a_kept_id_a_line_that_counts_forgets_it) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Tcp, bench.now);
  device.opened(2, Transport::Tcp, bench.now);
  device.opened(3, Transport::Tcp, bench.now);
  const std::string first = session_of(bench.ask(1, "HELLO 1"));
  // Resumed on 2; the response is lost there, and only INFO follows.
  CHECK(bench.ask(2, "HELLO 1 resume=" + first).rfind("OK ", 0) == 0);
  CHECK(device.take_ended() == std::vector<ConnId>{1});
  bench.ask(2, "INFO");
  // The kept id resumes on 3; then a PING there forgets it.
  CHECK(bench.ask(3, "HELLO 1 resume=" + first).rfind("OK ", 0) == 0);
  CHECK(device.take_ended() == std::vector<ConnId>{2});
  bench.ask(3, "PING");
  device.opened(4, Transport::Tcp, bench.now);
  CHECK_EQ(bench.ask(4, "HELLO 1 resume=" + first), std::string("ERR no_session"));
}

TEST(a_session_begins_without_a_safe_event_of_its_own) {
  // The device is safe without a session: HELLO buffers nothing.
  Bench bench;
  configure(bench, {"OUT 5 init=L safe=L"});
  CHECK_EQ(bench.ask(1, "OUT 5=H"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "BYE"), std::string("OK"));  // SAFE bye: event 1.
  const std::string hello = bench.ask(1, "HELLO 1");
  CHECK(hello.find("last=1 ") != std::string::npos);
  CHECK(hello.find("safe=1") != std::string::npos);
}

TEST(a_hello_sent_again_counts_for_the_session_and_being_in_touch) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  device.receive(1, "C1 HELLO 1", bench.now);
  bench.lines(1);
  const Micros begun = bench.now;
  bench.now += 59 * kSecond;
  device.receive(1, "C1 HELLO 1", bench.now);  // Sent again: answered OK.
  CHECK(bench.lines(1).back().fields[0] == "OK");
  CHECK(device.in_touch(bench.now + kSecond));
  device.poll(begun + osc::Device::kSessionFor);
  CHECK(device.held());  // It counted: no expiry 60 s after the first.
  device.poll(bench.now + osc::Device::kSessionFor - 1);
  CHECK(device.held());
  device.poll(bench.now + osc::Device::kSessionFor);
  CHECK(!device.held());
}

TEST(a_refused_hello_keeps_the_kept_id) {
  // The response to a resume is lost; a stranger is refused elsewhere; the
  // host resumes with the id it came with.
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Tcp, bench.now);
  device.opened(2, Transport::Tcp, bench.now);
  device.opened(3, Transport::Tcp, bench.now);
  device.opened(4, Transport::Tcp, bench.now);
  const std::string first = session_of(bench.ask(1, "HELLO 1"));
  CHECK(bench.ask(2, "HELLO 1 resume=" + first).rfind("OK ", 0) == 0);  // Lost.
  CHECK(device.take_ended() == std::vector<ConnId>{1});
  CHECK_EQ(bench.ask(3, "HELLO 1"), std::string("ERR held"));
  // Refused on the active connection too: no line that counts.
  CHECK_EQ(bench.ask(2, "HELLO 1"), std::string("ERR held"));
  CHECK_EQ(bench.ask(2, "HELLO 2").rfind("ERR unsupported", 0), std::size_t(0));
  CHECK(bench.ask(4, "HELLO 1 resume=" + first).rfind("OK ", 0) == 0);
}

// ---------------------------------------------------------------------------
// Trial (section 8).

TEST(trial_is_reported_as_it_is_now_and_begin_is_busy_meanwhile) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  updater.trial = true;
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  device.receive(1, "C1 HELLO 1", bench.now);
  const auto hello = bench.lines(1).back().fields;
  CHECK(hello.size() >= 2 && hello[hello.size() - 2] == "trial=1" && hello.back() == "auth=hmac");
  CHECK(bench.ask(1, "INFO").find("held=1 trial=1") != std::string::npos);
  const std::string sha = "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD";
  const std::string nonce = bench.nonce(1);
  // After the proof (which it uses up), before anything is written.
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=3 sha256=" + sha + " proof=" +
                            bench.proof(nonce, "UPDATE " + sha + "\n")),
           std::string("ERR busy"));
  CHECK(updater.image.empty());
  // Kept: from that moment on.
  updater.trial = false;
  CHECK(bench.ask(1, "INFO").find("held=1 trial=0") != std::string::npos);
}

TEST(a_hello_sent_again_reports_trial_as_it_is_now) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  updater.trial = true;
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.device->opened(1, Transport::Serial, bench.now);
  bench.device->receive(1, "C1 HELLO 1", bench.now);
  const std::string first = texts(bench.lines(1)).back();
  updater.trial = false;
  bench.device->receive(1, "C1 HELLO 1", bench.now);
  const std::string again = texts(bench.lines(1)).back();
  CHECK(first.find("trial=1") != std::string::npos);
  CHECK(again.find("trial=0") != std::string::npos);
  CHECK_EQ(session_of(first), session_of(again));
}

TEST(no_trial_field_without_update) {
  Bench bench;
  bench.device->opened(1, Transport::Serial, bench.now);
  CHECK(bench.ask(1, "HELLO 1").find("trial") == std::string::npos);
  CHECK(bench.ask(1, "INFO").find("trial") == std::string::npos);
}
