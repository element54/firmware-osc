// SPDX-License-Identifier: MIT
//
// The device's side of OSRP where the session vectors (session_test.cpp)
// do not reach: OSC's own operation, what the ports see of the device
// (requests, storage, flash work, debug lines, settings they declare) and
// an image hashed in steps.

#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "device_access.hpp"
#include "osc/device.hpp"
#include "osc/fakes.hpp"
#include "osc/outbox.hpp"
#include "osc/sha256.hpp"
#include "text.hpp"

using osc::ConnId;
using osc::Level;
using osc::Micros;
using osc::Transport;

namespace {

using osc::fakes::FakeHardware;
using osc::fakes::MemoryStorage;

constexpr Micros kSecond = 1'000'000;
constexpr const char* kUid = "7C1F0A93D2E4";

std::vector<osc::PinInfo> pins() {
  std::vector<osc::PinInfo> all;
  for (uint8_t id : {4, 5, 6, 7, 8}) {
    all.push_back({id, "GPIO" + std::to_string(id), true, true, true, true});
  }
  all.push_back({46, "GPIO46", true, false, false, false});
  return all;
}

/// Base64 of `n` bytes `x`.
std::string base64_of_x(std::size_t n) {
  std::string text;
  for (std::size_t i = 0; i + 3 <= n; i += 3) text += "eHh4";
  if (n % 3 == 1) text += "eA==";
  if (n % 3 == 2) text += "eHg=";
  return text;
}

std::string signed_line(const std::string& text) {
  return text + " *" + osc::text::hex(osc::crc16(text), 4);
}

/// A port's settings handler that remembers what it was told.
struct Port : osc::SettingsPort {
  std::string refusal;
  std::vector<std::string> changed_keys;
  std::string refuse(const std::map<std::string, std::string>&) override { return refusal; }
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

  explicit Bench(osc::Features with = {}) : features(std::move(with)) {}

  void start(osc::Start how = osc::Start::PowerUp) {
    device = std::make_unique<osc::Device>(osc::Identity{"0.1.0", "test", kUid, 0x5D21A7F0}, pins(),
                                           hardware, storage, features);
    device->begin(now, how);
  }

  /// Switched off and on (or restarted otherwise): the pins let go.
  void restart(osc::Start how) {
    device.reset();
    hardware.mode.clear();
    hardware.outputs.clear();
    start(how);
  }

  /// Sends the command `words` on `conn` and returns its final line, its
  /// fields joined ("" if none came).
  std::string ask(ConnId conn, const std::string& words) {
    device->receive(conn, signed_line("C" + std::to_string(next++) + " " + words), now);
    std::string last;
    for (const osc::Line& line : lines(conn)) {
      if (line.kind != osc::Kind::Response) continue;
      last.clear();
      for (const std::string& field : line.fields) last += (last.empty() ? "" : " ") + field;
    }
    return last;
  }

  void send(ConnId conn, const std::string& text) { device->receive(conn, signed_line(text), now); }

  /// The OSRP lines sent on `conn`, without ticks; `plain` gets the rest.
  std::vector<osc::Line> lines(ConnId conn, std::vector<std::string>* plain = nullptr) {
    const std::string text = device->take_output(conn);
    std::vector<osc::Line> result;
    std::size_t start = 0;
    while (start < text.size()) {
      const std::size_t end = text.find('\n', start);
      const std::string one = text.substr(start, end - start);
      osc::Line line;
      if (osc::Line::parse(one, line) == osc::LineError::None) {
        if (line.kind != osc::Kind::Tick) result.push_back(line);
      } else if (plain != nullptr) {
        plain->push_back(one);
      }
      start = end + 1;
    }
    return result;
  }

  /// Opens `conn` and greets the device on it.
  void greet(ConnId conn, Transport transport = Transport::Serial) {
    device->opened(conn, transport, now);
    CHECK_EQ(ask(conn, "HELLO 1").substr(0, 2), std::string("OK"));
  }

  void configure(ConnId conn, const std::vector<std::string>& lines, const std::string& id = "t1") {
    CHECK_EQ(ask(conn, "CFG BEGIN"), std::string("OK"));
    for (const std::string& line : lines) CHECK_EQ(ask(conn, "CFG " + line), std::string("OK"));
    CHECK_EQ(ask(conn, "CFG END id=" + id), std::string("OK"));
  }

  void edge(uint8_t pin, Level level, Micros at) {
    now = at;
    hardware.levels[pin] = level;
    device->edge(pin, level, at);
    device->poll(at);
  }

  Level out(uint8_t pin) { return hardware.outputs.at(pin); }
};

/// A track: power on pin 6 (off high), a lamp on pin 7, a chaos button on
/// pin 8 pulling it low, a sensor on pin 4.
const std::vector<std::string> kTrack = {"IN 4 pull=up", "IN 8 pull=up debounce=20000 chaos=L",
                                         "OUT 6 off=H", "OUT 7 off=H chaos=0"};

}  // namespace

// --- The own operation ------------------------------------------------------

TEST(own_operation_never_set_up_drives_nothing) {
  Bench bench;
  bench.start();
  CHECK(bench.hardware.mode.empty());
  CHECK(!bench.device->own_power());
}

TEST(own_operation_takes_the_latest_configuration_and_powers_the_track_at_power_up) {
  Bench bench;
  bench.start();
  bench.greet(1);
  bench.configure(1, kTrack);
  CHECK(bench.storage.values.count("own") == 1);
  // Host operation: the outputs stay as the host sets them.
  CHECK(bench.out(6) == Level::High);
  bench.restart(osc::Start::PowerUp);
  CHECK(!bench.device->host_operation());
  CHECK(bench.device->own_power());
  CHECK(bench.out(6) == Level::Low);   // Track power on.
  CHECK(bench.out(7) == Level::High);  // The lamp stays off.
  CHECK_EQ(bench.hardware.mode.at(8), std::string("in:up"));
  // A host sees no configuration and switches nothing of the own operation.
  bench.greet(1);
  CHECK_EQ(bench.ask(1, "IO"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "OUT 6=H"), std::string("ERR not_configured"));
  CHECK_EQ(bench.ask(1, "START"), std::string("OK first=1"));
  // The chaos button: pressed switches off, the next press after its
  // release on again; no events.
  bench.edge(8, Level::Low, 2 * kSecond);
  bench.device->poll(2 * kSecond + 20000);
  CHECK(bench.out(6) == Level::High);
  bench.edge(8, Level::High, 3 * kSecond);
  bench.device->poll(3 * kSecond + 20000);
  CHECK(bench.out(6) == Level::High);
  bench.edge(8, Level::Low, 4 * kSecond);
  bench.device->poll(4 * kSecond + 20000);
  CHECK(bench.out(6) == Level::Low);
  CHECK_EQ(osc::DeviceTestAccess::last_seq(*bench.device), uint32_t(0));
  CHECK(bench.lines(1).empty());
}

TEST(own_operation_keeps_the_power_off_while_a_chaos_input_stands_at_power_up) {
  Bench bench;
  bench.start();
  bench.greet(1);
  bench.configure(1, kTrack);
  bench.hardware.levels[8] = Level::Low;  // A switch left on.
  bench.restart(osc::Start::PowerUp);
  CHECK(!bench.device->own_power());
  CHECK(bench.out(6) == Level::High);
  // Off and on again switches the power on.
  bench.edge(8, Level::High, 2 * kSecond);
  bench.device->poll(2 * kSecond + 20000);
  CHECK(bench.out(6) == Level::High);
  bench.edge(8, Level::Low, 3 * kSecond);
  bench.device->poll(3 * kSecond + 20000);
  CHECK(bench.out(6) == Level::Low);
}

TEST(own_operation_waits_for_an_action_after_any_other_start) {
  Bench bench;
  bench.start();
  bench.greet(1);
  bench.configure(1, kTrack);
  bench.restart(osc::Start::Other);
  CHECK(bench.out(6) == Level::High);
  // The board's button switches nothing; a press on the chaos button does.
  bench.device->act(bench.now);
  CHECK(bench.out(6) == Level::High);
  bench.edge(8, Level::Low, 2 * kSecond);
  bench.device->poll(2 * kSecond + 20000);
  CHECK(bench.out(6) == Level::Low);
}

TEST(own_operation_after_bye_keeps_the_power_off_until_someone_acts) {
  Bench bench;
  bench.start();
  bench.greet(1);
  bench.configure(1, kTrack);
  CHECK_EQ(bench.ask(1, "OUT 6=L 7=L"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "BYE"), std::string("OK"));
  CHECK(bench.out(6) == Level::High);
  CHECK(bench.out(7) == Level::High);
  bench.edge(8, Level::Low, 2 * kSecond);
  bench.device->poll(2 * kSecond + 20000);
  CHECK(bench.out(6) == Level::Low);
  CHECK(bench.out(7) == Level::High);
}

TEST(own_operation_ignores_a_stored_configuration_that_no_longer_fits) {
  Bench bench;
  bench.storage.values["own"] = "OUT 6 init=H\n";
  bench.storage.values["cfg"] = "OUT 6 init=H safe=L\n";
  bench.storage.values["key"] = "00";
  bench.start();
  CHECK(bench.hardware.mode.empty());
  // What earlier firmware stored and this one no longer uses is gone.
  CHECK(bench.storage.values.count("cfg") == 0);
  CHECK(bench.storage.values.count("key") == 0);
}

TEST(configuration_is_stored_only_when_it_changed) {
  struct Counting : MemoryStorage {
    int saves = 0;
    bool save(std::string_view key, std::string_view value) override {
      ++saves;
      return MemoryStorage::save(key, value);
    }
  };
  Bench bench;
  Counting storage;
  bench.device = std::make_unique<osc::Device>(osc::Identity{"0.1.0", "test", kUid, 1}, pins(),
                                               bench.hardware, storage);
  bench.device->begin(0);
  bench.greet(1);
  bench.configure(1, kTrack, "a");
  CHECK_EQ(storage.saves, 1);
  bench.configure(1, kTrack, "b");
  CHECK_EQ(storage.saves, 1);
  bench.configure(1, {"OUT 6 off=H"}, "c");
  CHECK_EQ(storage.saves, 2);
}

// --- What the ports see -----------------------------------------------------

TEST(restart_and_apply_are_requests_for_the_port) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  CHECK_EQ(bench.ask(1, "RESTART"), std::string("OK"));
  CHECK(bench.device->take_request() == osc::Request::Restart);
  CHECK(bench.device->take_request() == osc::Request::None);
  const osc::Digest sha = osc::Sha256::of(std::string(300, 'x'));
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=300 sha256=" + osc::text::hex(sha.data(), sha.size())),
           std::string("OK chunk=128"));
  CHECK_EQ(bench.ask(1, "UPDATE DATA 0 " + base64_of_x(128)), std::string("OK"));
  CHECK_EQ(bench.ask(1, "UPDATE DATA 128 " + base64_of_x(128)), std::string("OK"));
  CHECK_EQ(bench.ask(1, "UPDATE DATA 256 " + base64_of_x(44)), std::string("OK"));
  CHECK(bench.device->take_request() == osc::Request::None);
  CHECK_EQ(bench.ask(1, "UPDATE END"), std::string("OK"));
  CHECK_EQ(bench.ask(1, "UPDATE APPLY"), std::string("OK"));
  CHECK(updater.activated);
  CHECK(bench.device->take_request() == osc::Request::Apply);
}

TEST(hello_during_hashing_calls_the_update_off_at_once) {
  osc::fakes::MemoryUpdater updater(1 << 20, 96);
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  const std::string block = base64_of_x(96);
  const std::string image(96 * 100, 'x');
  const osc::Digest sha = osc::Sha256::of(image);
  CHECK_EQ(bench.ask(1, "UPDATE BEGIN size=9600 sha256=" + osc::text::hex(sha.data(), sha.size())),
           std::string("OK chunk=96"));
  for (int i = 0; i < 100; ++i) {
    CHECK_EQ(bench.ask(1, "UPDATE DATA " + std::to_string(i * 96) + " " + block), std::string("OK"));
  }
  // Hashed in steps: no answer yet; WAIT once it takes 500 ms.
  CHECK_EQ(bench.ask(1, "UPDATE END"), std::string(""));
  bench.now += 500'000;
  bench.device->poll(bench.now);
  CHECK_EQ(bench.lines(1).at(0).fields.at(0), std::string("WAIT"));
  // A PING meanwhile is dropped; a valid HELLO calls the update off.
  CHECK_EQ(bench.ask(1, "PING"), std::string(""));
  CHECK_EQ(bench.ask(1, "HELLO 1").substr(0, 2), std::string("OK"));
  bench.device->poll(bench.now + 1);
  CHECK(bench.lines(1).empty());
  CHECK_EQ(bench.ask(1, "UPDATE APPLY"), std::string("ERR not_configured"));
}

TEST(an_image_hashed_in_steps_is_answered_once_done) {
  osc::fakes::MemoryUpdater updater(1 << 20, 96);
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  const std::string block = base64_of_x(96);
  const osc::Digest sha = osc::Sha256::of(std::string(96 * 100, 'x'));
  bench.ask(1, "UPDATE BEGIN size=9600 sha256=" + osc::text::hex(sha.data(), sha.size()));
  for (int i = 0; i < 100; ++i) bench.ask(1, "UPDATE DATA " + std::to_string(i * 96) + " " + block);
  CHECK_EQ(bench.ask(1, "UPDATE END"), std::string(""));
  for (int i = 0; i < 3; ++i) bench.device->poll(bench.now);
  std::vector<osc::Line> lines = bench.lines(1);
  CHECK_EQ(lines.size(), std::size_t(1));
  CHECK_EQ(lines.at(0).fields.at(0), std::string("OK"));
  CHECK_EQ(bench.ask(1, "UPDATE APPLY"), std::string("OK"));
  CHECK(updater.activated);
  CHECK(bench.device->take_request() == osc::Request::Apply);
}

TEST(own_rule_keeps_only_after_a_hello) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  updater.trial = true;
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.start();
  CHECK(!bench.device->keep_firmware(bench.now));
  bench.greet(1);
  CHECK(bench.device->keep_firmware(bench.now));
  CHECK_EQ(updater.keeps, 1);
  CHECK(!bench.device->keep_firmware(bench.now));
}

TEST(a_keep_that_fails_sends_no_kept_and_is_not_tried_again) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  updater.trial = true;
  updater.keep_fails = true;
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  CHECK_EQ(bench.ask(1, "START"), std::string("OK first=1"));
  bench.now += 61 * kSecond;
  int logs = 0;
  for (int i = 0; i < 5; ++i) {
    bench.now += kSecond;
    std::vector<std::string> plain;
    bench.send(1, "C" + std::to_string(bench.next++) + " PING");
    for (const osc::Line& line : bench.lines(1, &plain)) CHECK(line.kind != osc::Kind::Event);
    for (const std::string& text : plain) {
      if (text.find("could not keep") != std::string::npos) ++logs;
    }
  }
  // Tried once, told once; still on trial, so the next restart falls back.
  CHECK_EQ(updater.keeps, 1);
  CHECK_EQ(logs, 1);
  CHECK(updater.trial);
  CHECK(!bench.device->keep_firmware(bench.now));
  CHECK_EQ(updater.keeps, 1);
  bench.device->opened(2, Transport::Serial, bench.now);
  CHECK(bench.ask(2, "HELLO 1").find("trial=1") != std::string::npos);
}

TEST(own_rule_sends_no_kept_when_the_keep_fails) {
  osc::fakes::MemoryUpdater updater(4096, 128);
  updater.trial = true;
  updater.keep_fails = true;
  osc::Features features;
  features.updater = &updater;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  CHECK(!bench.device->keep_firmware(bench.now));
  CHECK(!bench.device->keep_firmware(bench.now));
  CHECK_EQ(updater.keeps, 1);
  CHECK_EQ(bench.ask(1, "START"), std::string("OK first=1"));
  for (const osc::Line& line : bench.lines(1)) CHECK(line.kind != osc::Kind::Event);
}

TEST(flash_work_that_misses_edges_reads_the_inputs_again) {
  osc::Features features;
  features.flash_misses_edges = true;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  bench.configure(1, {"IN 4 pull=up"});
  CHECK_EQ(bench.ask(1, "START"), std::string("OK first=1"));
  // Pin 4 went low while the name was written; the edge never came.
  bench.hardware.levels[4] = Level::Low;
  CHECK_EQ(bench.ask(1, "NAME \"Track\""), std::string("OK"));
  bench.now += 1000;
  bench.device->poll(bench.now);
  const std::vector<osc::Line> lines = bench.lines(1);
  CHECK_EQ(lines.size(), std::size_t(1));
  CHECK_EQ(lines.at(0).fields.at(0), std::string("IN"));
  CHECK_EQ(lines.at(0).fields.at(3), std::to_string(bench.now));
}

TEST(lost_edges_are_told_in_plain_text_and_the_inputs_read_again) {
  Bench bench;
  bench.start();
  bench.greet(1);
  bench.configure(1, {"IN 4 pull=up"});
  CHECK_EQ(bench.ask(1, "START"), std::string("OK first=1"));
  bench.hardware.levels[4] = Level::Low;
  bench.now += 1000;
  bench.device->edges_lost(3, bench.now);
  bench.device->poll(bench.now);
  std::vector<std::string> plain;
  const std::vector<osc::Line> lines = bench.lines(1, &plain);
  CHECK_EQ(plain.size(), std::size_t(1));
  CHECK_EQ(plain.at(0), std::string("log warn: 3 input edges lost"));
  CHECK_EQ(lines.size(), std::size_t(1));
  CHECK_EQ(lines.at(0).fields.at(0), std::string("IN"));
}

TEST(takeover_ends_tcp_and_ble_but_keeps_the_serial_link_open) {
  Bench bench;
  bench.start();
  bench.greet(1, Transport::Tcp);
  bench.greet(2, Transport::Ble);
  CHECK(bench.device->take_ended() == std::vector<ConnId>{1});
  bench.greet(3, Transport::Serial);
  CHECK(bench.device->take_ended() == std::vector<ConnId>{2});
  bench.greet(4, Transport::Tcp);
  CHECK(bench.device->take_ended().empty());
  CHECK_EQ(bench.device->count(Transport::Serial), std::size_t(1));
  CHECK(bench.device->active_transport() == Transport::Tcp);
  CHECK(bench.device->oldest_inactive(Transport::Serial) == ConnId(3));
}

TEST(tcp_room_closes_the_oldest_connection_not_active) {
  Bench bench;
  bench.start();
  bench.device->opened(1, Transport::Tcp, bench.now);
  bench.greet(2, Transport::Tcp);
  bench.device->opened(3, Transport::Tcp, bench.now);
  CHECK(!bench.device->to_close(Transport::Tcp, 3));
  bench.device->opened(4, Transport::Tcp, bench.now);
  CHECK(bench.device->to_close(Transport::Tcp, 3) == ConnId(1));
}

TEST(buffer_holds_at_least_64_events) {
  osc::Features features;
  features.buffer = 3;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  bench.configure(1, {"IN 4"});
  for (int i = 0; i < 70; ++i) {
    bench.edge(4, i % 2 == 0 ? Level::Low : Level::High, bench.now + 1000);
  }
  // 64 events, then LOST once there is room.
  CHECK_EQ(osc::DeviceTestAccess::last_seq(*bench.device), uint32_t(64));
  bench.send(1, "A64");
  CHECK_EQ(osc::DeviceTestAccess::last_seq(*bench.device), uint32_t(65));
}

TEST(events_a_link_left_out_come_again_with_the_next_start) {
  // A host away for a while: more events wait than a Bluetooth LE link's
  // outbox holds. The port takes the response to START and as many whole
  // events after it as fit; the host acknowledges those, sees from the
  // next tick that it misses some, and sends START again for the rest.
  osc::Features features;
  features.buffer = 512;
  Bench bench(features);
  bench.start();
  bench.greet(1, Transport::Ble);
  bench.configure(1, {"IN 4"});
  for (int i = 0; i < 400; ++i) {
    bench.edge(4, i % 2 == 0 ? Level::Low : Level::High, bench.now + 1000);
  }
  CHECK_EQ(osc::DeviceTestAccess::last_seq(*bench.device), uint32_t(400));
  bench.lines(1);
  uint32_t taken = 0;
  int rounds = 0;
  bool tick_above = true;
  while (tick_above && rounds < 10) {
    ++rounds;
    bench.send(1, "C" + std::to_string(bench.next++) + " START");
    // The port's outbox, sent empty before the tick that follows.
    osc::Outbox<4096> box;
    std::string sent;
    for (int part = 0; part < 2; ++part) {
      if (part == 1) {
        bench.now += 250000;
        bench.device->poll(bench.now);
      }
      box.add_lines(bench.device->take_output(1));
      std::string piece(box.size(), ' ');
      box.drop(box.peek(&piece[0], piece.size()));
      sent += piece;
    }
    // What the host gets: the response first, then events in order.
    tick_above = false;
    bool answered = false;
    std::size_t start = 0;
    while (start < sent.size()) {
      const std::size_t end = sent.find('\n', start);
      CHECK(end != std::string::npos);
      osc::Line line;
      CHECK(osc::Line::parse(sent.substr(start, end - start), line) == osc::LineError::None);
      start = end + 1;
      if (line.kind == osc::Kind::Response) {
        CHECK_EQ(line.fields[1], "first=" + std::to_string(taken + 1));
        answered = true;
      } else if (line.kind == osc::Kind::Event) {
        CHECK(answered);
        CHECK_EQ(line.number, taken + 1);
        taken = line.number;
      } else if (line.kind == osc::Kind::Tick) {
        if (std::stoul(line.fields[1]) > taken) tick_above = true;
      }
    }
    CHECK(answered);
    bench.send(1, "A" + std::to_string(taken));
  }
  CHECK(rounds > 1);
  CHECK_EQ(taken, uint32_t(400));
}

// --- Settings the ports declare ---------------------------------------------

namespace {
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
}  // namespace

TEST(settings_port_refuses_with_its_reason_and_is_told_of_changes) {
  Port port;
  osc::Features features;
  features.settings = {brightness()};
  features.settings_port = &port;
  Bench bench(features);
  bench.start();
  bench.greet(1);
  port.refusal = "too bright for the basement";
  CHECK_EQ(bench.ask(1, "SET brightness=80"),
           std::string("ERR bad_args too bright for the basement"));
  CHECK(port.changed_keys.empty());
  port.refusal.clear();
  CHECK_EQ(bench.ask(1, "SET brightness=80"), std::string("OK"));
  CHECK(port.changed_keys == std::vector<std::string>{"brightness"});
  CHECK_EQ(*bench.device->setting("brightness"), std::string("80"));
  // At the device itself.
  port.refusal = "no";
  std::string why;
  CHECK(!bench.device->change({{"brightness", "30"}}, bench.now, &why));
  CHECK_EQ(why, std::string("no"));
  port.refusal.clear();
  CHECK(bench.device->change({{"brightness", "30"}}, bench.now));
  CHECK(bench.device->reset_settings(bench.now));
  CHECK_EQ(*bench.device->setting("brightness"), std::string("60"));
}

TEST(settings_that_do_not_fit_are_not_offered) {
  osc::Setting bad = brightness();
  bad.key = "Bad Key";
  osc::Features features;
  features.settings = {brightness(), bad, brightness()};
  Bench bench(features);
  bench.start();
  bench.greet(1);
  bench.device->receive(1, signed_line("C9 SETTINGS"), bench.now);
  CHECK_EQ(bench.lines(1).size(), std::size_t(2));  // One setting and OK.
}

TEST(name_is_stored_and_taken_at_start) {
  Bench bench;
  bench.start();
  bench.greet(1);
  CHECK_EQ(bench.ask(1, "NAME \"Basement\""), std::string("OK"));
  CHECK_EQ(bench.storage.values.at("name"), std::string("Basement"));
  bench.restart(osc::Start::PowerUp);
  CHECK_EQ(bench.device->name(), std::string("Basement"));
}
