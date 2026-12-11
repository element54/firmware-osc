// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's side of OSRP where the session vectors (session_test.cpp)
// do not reach: what the ports see of it (connections, requests, settings
// they declare, the key) and the canonical form of a configuration.

#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "osc/device.hpp"
#include "osc/fakes.hpp"
#include "osc/sha256.hpp"

using osc::ConnId;
using osc::Micros;
using osc::Transport;

namespace {

using osc::fakes::FakeHardware;
using osc::fakes::MemoryStorage;

constexpr Micros kSecond = 1'000'000;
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
    for (std::size_t i = 0; i < nonce_hex.size(); i += 2) {
      const auto byte = static_cast<uint8_t>(std::stoul(nonce_hex.substr(i, 2), nullptr, 16));
      mac.add(&byte, 1);
    }
    mac.add(kUid);
    mac.add("\n");
    mac.add(action);
    const osc::Digest digest = mac.finish();
    static const char kHex[] = "0123456789ABCDEF";
    std::string text;
    for (uint8_t b : digest) {
      text.push_back(kHex[b >> 4]);
      text.push_back(kHex[b & 15]);
    }
    return text;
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

TEST(only_hello_makes_a_connection_active_and_takes_over) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Serial, bench.now);
  device.opened(2, Transport::Tcp, bench.now);
  device.opened(3, Transport::Ble, bench.now);
  CHECK(!device.active().has_value());
  CHECK(!device.holder().has_value());
  // Anything but HELLO and INFO is dropped while not active.
  CHECK(bench.say(2, "PING").empty());
  CHECK_EQ(bench.say(2, "INFO").size(), std::size_t(1));
  CHECK(bench.ask(2, "HELLO 1").rfind("OK ", 0) == 0);
  CHECK(device.holder() == Transport::Tcp);
  CHECK(device.take_ended().empty());
  // Serial takes over: the TCP connection is ended.
  CHECK(bench.ask(1, "HELLO 1").rfind("OK ", 0) == 0);
  CHECK(device.holder() == Transport::Serial);
  CHECK(device.take_ended() == std::vector<ConnId>{2});
  CHECK(bench.say(2, "INFO").empty());  // Gone for the device.
  // Bluetooth LE takes over: the serial link stays open, not active.
  CHECK(bench.ask(3, "HELLO 1").rfind("OK ", 0) == 0);
  CHECK(device.take_ended().empty());
  CHECK(device.holder() == Transport::Ble);
  CHECK_EQ(bench.say(1, "INFO").size(), std::size_t(1));
  // BYE leaves nobody active.
  CHECK_EQ(bench.ask(3, "BYE"), std::string("OK"));
  CHECK(!device.holder().has_value());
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

TEST(a_host_holds_the_device_for_2_s_after_its_last_line) {
  Bench bench;
  osc::Device& device = *bench.device;
  device.opened(1, Transport::Tcp, bench.now);
  CHECK(!device.held(bench.now));
  bench.ask(1, "HELLO 1");
  CHECK(device.held(bench.now + 2 * kSecond - 1));
  CHECK(!device.held(bench.now + 2 * kSecond));
  device.closed(1, bench.now);
  CHECK(!device.held(bench.now));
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
  device.edges_lost(3);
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
  CHECK_EQ(bench.device->last_event(), uint32_t{1});
  bench.power_on();
  CHECK_EQ(*bench.device->setting("brightness"), std::string("50"));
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
  const std::string first = bench.ask(1, "HELLO 1");
  const std::string second = bench.ask(1, "HELLO 1 colour=red");
  auto session = [](const std::string& answer) {
    const std::size_t at = answer.find("session=");
    return answer.substr(at + 8, 16);
  };
  CHECK(session(first) != session(second));
  CHECK(bench.ask(1, "INFO").find("session") == std::string::npos);
}
