// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's side of the OSRP session vectors: every conversation in
// test-vectors/sessions that is meant for devices is played to the core,
// as the README there says, with every directive, and every line it sends
// is checked: the lines on each connection, the connections it closes, the
// outputs, the time of each first response line and every tick.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "device_access.hpp"
#include "osc/device.hpp"
#include "osc/fakes.hpp"
#include "text.hpp"

using osc::Level;
using osc::Micros;
using osc::Transport;

namespace {

constexpr Micros kStep = 1000;
constexpr Micros kTickLimit = 250'000;

std::vector<std::string> words(const std::string& text) {
  std::vector<std::string> result;
  std::istringstream in(text);
  std::string word;
  while (in >> word) result.push_back(word);
  return result;
}

/// `key=value` among `fields`, or "".
std::string value_of(const std::vector<std::string>& fields, const std::string& key) {
  for (const std::string& field : fields) {
    if (field.rfind(key + "=", 0) == 0) return field.substr(key.size() + 1);
  }
  return "";
}

bool has_word(const std::vector<std::string>& fields, const std::string& word) {
  return std::find(fields.begin(), fields.end(), word) != fields.end();
}

Level level_of(const std::string& text) {
  return text == "L" ? Level::Low : Level::High;
}

std::string signed_line(const std::string& text) {
  return text + " *" + osc::text::hex(osc::crc16(text), 4);
}

std::string show(const osc::Line& line) {
  static const char kLetters[] = {'C', 'R', 'E', 'A', 'T'};
  std::string text(1, kLetters[static_cast<int>(line.kind)]);
  if (line.kind != osc::Kind::Tick) text += std::to_string(line.number);
  for (const std::string& field : line.fields) text += " " + field;
  return text;
}

/// The keys the specification defines for device lines; others are left
/// out of the comparison.
const std::set<std::string> kDefinedKeys = {
    "proto", "fw",  "board", "uid", "name", "boot",  "cfg",     "last",    "trial", "first", "chunk",
    "max",   "min", "step",  "unit", "values", "value", "empty", "restart", "pending", "group",
    "label", "help"};

/// The fields as compared (sessions/README.md): unknown keys left out, an
/// ERR's text after its code too, a PIN's capabilities as a set.
std::vector<std::string> compared(const osc::Line& line) {
  std::vector<std::string> fields;
  const bool is_err = line.kind == osc::Kind::Response && line.fields.size() >= 2 &&
                      line.fields[0] == "ERR";
  for (std::size_t i = 0; i < line.fields.size(); ++i) {
    if (i > 0 && line.is_field(i)) {
      const std::string key = line.fields[i].substr(0, line.fields[i].find('='));
      if (kDefinedKeys.count(key) == 0) continue;
    } else if (is_err && i >= 2) {
      continue;
    }
    fields.push_back(line.fields[i]);
  }
  if (line.kind == osc::Kind::Response && fields.size() == 4 && fields[0] == "PIN") {
    std::vector<std::string> caps;
    std::size_t start = 0;
    for (;;) {
      const std::size_t comma = fields[3].find(',', start);
      caps.push_back(fields[3].substr(start, comma - start));
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
    std::sort(caps.begin(), caps.end());
    fields[3].clear();
    for (const std::string& cap : caps) fields[3] += (fields[3].empty() ? "" : ",") + cap;
  }
  return fields;
}

bool same(const osc::Line& a, const osc::Line& b) {
  return a.kind == b.kind && a.number == b.number && compared(a) == compared(b);
}

bool is_wait(const osc::Line& line) {
  return line.kind == osc::Kind::Response && line.fields.size() == 1 && line.fields[0] == "WAIT";
}

/// Whether the device's text is meant as an OSRP line (sessions/README.md):
/// C, R, E or A and a digit, or T and a space.
bool osrp_line(const std::string& text) {
  if (text.size() < 2) return false;
  if (text[0] == 'T') return text[1] == ' ';
  return (text[0] == 'C' || text[0] == 'R' || text[0] == 'E' || text[0] == 'A') && text[1] >= '0' &&
         text[1] <= '9';
}

/// One conversation played to a device.
class Player {
 public:
  explicit Player(std::string name) : name_(std::move(name)) {}

  void play(const std::vector<std::string>& lines) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
      line_ = i + 1;
      const std::string& text = lines[i];
      if (text.empty() || text[0] == '#') continue;
      if (text.rfind("< ", 0) == 0 || text.rfind("<- ", 0) == 0) {
        expect(text.substr(text.find(' ') + 1));
      } else if (text.rfind("<! ", 0) == 0) {
        // Not from the device.
      } else if (text.rfind("@closed ", 0) == 0) {
        closed_expected_.insert(text.substr(8));
      } else {
        // A stimulus: what came before it must be all.
        finish();
        if (text.rfind(">! ", 0) == 0) {
          feed(text.substr(3), std::nullopt);
        } else if (text.rfind("> ", 0) == 0) {
          const std::string line = text.substr(2);
          osc::Line parsed;
          if (osc::Line::parse(signed_line(line), parsed) != osc::LineError::None) {
            fail("cannot read the host's line");
          } else {
            feed(signed_line(line), parsed);
          }
        } else if (text[0] == '@') {
          directive(text.substr(1));
        } else {
          fail("unknown line");
        }
      }
      if (failed_) return;
    }
    line_ = lines.size();
    finish();
  }

 private:
  struct Conn {
    osc::ConnId id;
    Transport transport;
    bool open;
  };

  void fail(const std::string& message) {
    if (failed_) return;
    check::fail(name_.c_str(), static_cast<int>(line_), message);
    failed_ = true;
  }

  // --- The device ---------------------------------------------------------

  void make_device(osc::Start start) {
    osc::Features features;
    features.name = name_allowed_;
    features.buffer = buffer_;
    features.settings = settings_;
    features.updater = updater_.get();
    device_ = std::make_unique<osc::Device>(osc::Identity{fw_, board_, uid_, boot_}, pins_, hardware_,
                                            storage_, features);
    device_->begin(now_, start);
    if (flash_ > 0) device_->simulate_flash_work(flash_);
    tick_base_ = now_;
    active_.reset();
  }

  void directive(const std::string& text) {
    const std::vector<std::string> w = words(text);
    const std::string& name = w[0];
    if (name == "for" || name == "taken" || name == "end" || name == "silence") return;
    if (name == "device") {
      fw_ = value_of(w, "fw");
      board_ = value_of(w, "board");
      uid_ = value_of(w, "uid");
      boot_ = static_cast<uint32_t>(std::stoul(value_of(w, "boot"), nullptr, 16));
      name_allowed_ = !has_word(w, "no-name");
      if (!value_of(w, "buffer").empty()) buffer_ = std::stoul(value_of(w, "buffer"));
      if (!value_of(w, "tcp").empty()) tcp_room_ = std::stoul(value_of(w, "tcp"));
      const std::string update = value_of(w, "update");
      if (!update.empty()) {
        const std::size_t slash = update.find('/');
        updater_ = std::make_unique<osc::fakes::MemoryUpdater>(
            static_cast<uint32_t>(std::stoul(update.substr(0, slash))),
            static_cast<uint32_t>(std::stoul(update.substr(slash + 1))));
      }
    } else if (name == "pin") {
      const std::string& caps = w[3];
      auto has = [&caps](const char* cap) {
        return ("," + caps + ",").find(std::string(",") + cap + ",") != std::string::npos;
      };
      pins_.push_back({static_cast<uint8_t>(std::stoi(w[1])), w[2], has("in"), has("out"),
                       has("pullup"), has("pulldown")});
    } else if (name == "setting") {
      add_setting(text.substr(8));
    } else if (name == "power-on") {
      make_device(osc::Start::PowerUp);
    } else if (name == "restart") {
      restart(w);
    } else if (name == "at") {
      advance(std::stoull(w[1]));
    } else if (name == "edge") {
      advance(std::stoull(w[3]));
      edge(static_cast<uint8_t>(std::stoi(w[1])), level_of(w[2]));
    } else if (name == "act") {
      if (w.size() >= 3) {
        edge(static_cast<uint8_t>(std::stoi(w[1])), level_of(w[2]));
      } else {
        device_->act(now_);
        after();
      }
    } else if (name == "own") {
      osc::DeviceTestAccess::own(*device_, static_cast<uint8_t>(std::stoi(w[1])), level_of(w[2]));
    } else if (name == "out") {
      const uint8_t pin = static_cast<uint8_t>(std::stoi(w[1]));
      const auto mode = hardware_.mode.find(pin);
      if (w[2] == "-") {
        if (mode != hardware_.mode.end() && mode->second == "out") fail("pin " + w[1] + " not released");
      } else {
        const auto level = hardware_.outputs.find(pin);
        if (mode == hardware_.mode.end() || mode->second != "out" || level == hardware_.outputs.end() ||
            level->second != level_of(w[2])) {
          fail("output " + w[1] + " is not " + w[2]);
        }
      }
    } else if (name == "connect") {
      connect(w);
    } else if (name == "use") {
      current_ = w[1];
    } else if (name == "disconnect") {
      const std::string who = w.size() > 1 ? w[1] : current_;
      Conn& conn = conns_[who];
      collect();
      device_->closed(conn.id, now_);
      conn.open = false;
      after();
    } else if (name == "vanish") {
      // The device does not notice; what it sends is still compared.
    } else if (name == "change") {
      std::vector<std::pair<std::string, std::string>> changes;
      for (std::size_t i = 1; i < w.size(); ++i) {
        const std::size_t eq = w[i].find('=');
        changes.emplace_back(w[i].substr(0, eq), w[i].substr(eq + 1));
      }
      if (!device_->change(changes, now_)) fail("change refused");
      after();
    } else if (name == "flash") {
      flash_ = std::stoull(w[1]);
      device_->simulate_flash_work(flash_);
    } else if (name == "keep") {
      if (!device_->keep_firmware(now_)) fail("nothing kept");
      after();
    } else {
      fail("unknown directive @" + name);
    }
  }

  void add_setting(const std::string& description) {
    // Read as the fields of a SETTING line.
    osc::Line line;
    if (osc::Line::parse(signed_line("R1 SETTING " + description), line) != osc::LineError::None) {
      fail("cannot read the setting");
      return;
    }
    const std::vector<std::string>& f = line.fields;
    osc::Setting s;
    s.key = f[1];
    const std::string& type = f[2];
    using Type = osc::Setting::Type;
    s.type = type == "int"    ? Type::Int
             : type == "enum" ? Type::Enum
             : type == "set"  ? Type::Set
             : type == "text" ? Type::Text
             : type == "secret" ? Type::Secret
                                : Type::Bool;
    auto field = [&f](const std::string& key) -> std::optional<std::string> {
      for (std::size_t i = 3; i < f.size(); ++i) {
        if (f[i].rfind(key + "=", 0) == 0) return f[i].substr(key.size() + 1);
      }
      return std::nullopt;
    };
    if (auto v = field("min")) s.min = std::stoi(*v);
    if (auto v = field("max")) s.max = std::stoi(*v);
    if (auto v = field("step")) s.step = std::stoi(*v);
    if (auto v = field("unit")) s.unit = *v;
    if (auto v = field("values")) {
      std::size_t start = 0;
      for (;;) {
        const std::size_t comma = v->find(',', start);
        s.values.push_back(v->substr(start, comma - start));
        if (comma == std::string::npos) break;
        start = comma + 1;
      }
    }
    if (auto v = field("value")) s.initial = *v;
    if (field("empty") == std::optional<std::string>("0")) s.initial = "a secret of the device";
    s.restart = field("restart") == std::optional<std::string>("1");
    if (auto v = field("group")) s.group = *v;
    if (auto v = field("label")) s.label = *v;
    if (auto v = field("help")) s.help = *v;
    settings_.push_back(s);
  }

  void restart(const std::vector<std::string>& w) {
    collect();
    boot_ = static_cast<uint32_t>(std::stoul(value_of(w, "boot"), nullptr, 16));
    if (!value_of(w, "fw").empty()) fw_ = value_of(w, "fw");
    osc::Start start = value_of(w, "cause") == "other" ? osc::Start::Other : osc::Start::PowerUp;
    if (request_ != osc::Request::None) start = osc::Start::Other;
    // A firmware started by APPLY runs on trial; one on trial not kept
    // falls back to the one before.
    if (updater_) updater_->trial = request_ == osc::Request::Apply;
    request_ = osc::Request::None;
    // TCP and Bluetooth LE are gone; a serial link stays, not active. The
    // pins let go of what they were.
    device_.reset();
    hardware_.mode.clear();
    hardware_.outputs.clear();
    now_ = 0;
    make_device(start);
    for (auto& [who, conn] : conns_) {
      if (!conn.open) continue;
      if (conn.transport == Transport::Serial) {
        device_->opened(conn.id, Transport::Serial, now_);
      } else {
        conn.open = false;
      }
    }
  }

  void connect(const std::vector<std::string>& w) {
    Transport transport = Transport::Serial;
    std::string who = "main";
    for (std::size_t i = 1; i < w.size(); ++i) {
      if (w[i] == "serial") {
        transport = Transport::Serial;
      } else if (w[i] == "tcp") {
        transport = Transport::Tcp;
      } else if (w[i] == "ble") {
        transport = Transport::Ble;
      } else {
        who = w[i];
      }
    }
    current_ = who;
    if (transport == Transport::Serial) {
      // The serial link, if open, is the same one, opened again by a host.
      for (auto& [other, conn] : conns_) {
        if (conn.open && conn.transport == Transport::Serial) {
          const Conn link = conn;
          if (other != who) conns_.erase(other);
          conns_[who] = link;
          return;
        }
      }
    }
    collect();
    Conn conn{next_id_++, transport, true};
    conns_[who] = conn;
    device_->opened(conn.id, transport, now_);
    if (transport == Transport::Tcp && tcp_room_ > 0) {
      // No room: the oldest connection not active goes (section 3).
      if (const auto close = device_->to_close(Transport::Tcp, tcp_room_)) device_closes(*close);
    }
    after();
  }

  /// The device (or the port for it) closes connection `id`.
  void device_closes(osc::ConnId id) {
    collect();
    device_->closed(id, now_);
    for (auto& [who, conn] : conns_) {
      if (conn.id == id && conn.open) {
        conn.open = false;
        closed_got_.insert(who);
      }
    }
  }

  // --- Time and lines -----------------------------------------------------

  void advance(Micros to) {
    if (!device_) {
      now_ = to;
      return;
    }
    if (to < now_) {
      fail("the clock would go back");
      return;
    }
    while (now_ < to) {
      now_ = std::min(now_ + kStep, to);
      device_->poll(now_);
      after();
      if (failed_) return;
    }
  }

  void edge(uint8_t pin, Level level) {
    hardware_.levels[pin] = level;
    device_->edge(pin, level, now_);
    device_->poll(now_);
    after();
  }

  void feed(const std::string& text, const std::optional<osc::Line>& line) {
    if (!device_ || conns_.count(current_) == 0) {
      fail("no connection");
      return;
    }
    const Conn& conn = conns_[current_];
    if (line && line->kind == osc::Kind::Command) sent_at_[{conn.id, line->number}] = now_;
    device_->receive(conn.id, text, now_);
    after();
  }

  /// After the device did something: its lines, the connections it ended,
  /// what it asks for, the ticks' timing.
  void after() {
    if (!device_) return;
    for (osc::ConnId id : device_->take_ended()) {
      collect();
      for (auto& [who, conn] : conns_) {
        if (conn.id == id && conn.open) {
          conn.open = false;
          closed_got_.insert(who);
        }
      }
    }
    collect();
    const osc::Request request = device_->take_request();
    if (request != osc::Request::None) request_ = request;
    // Ticks: at least every 250 ms on the active connection, counted from
    // the tick before, the HELLO that made it active and the end of a
    // pause for flash work.
    const bool pausing = osc::DeviceTestAccess::pausing(*device_);
    if (device_->active() != active_) {
      active_ = device_->active();
      tick_base_ = now_;
    }
    if (was_pausing_ && !pausing) tick_base_ = now_;
    was_pausing_ = pausing;
    if (active_ && !pausing && now_ - tick_base_ >= kTickLimit) {
      fail("no tick for 250 ms at " + std::to_string(now_));
    }
  }

  /// Takes what the device sent on every open connection.
  void collect() {
    if (!device_) return;
    for (auto& [who, conn] : conns_) {
      if (!conn.open) continue;
      std::string output = device_->take_output(conn.id);
      std::size_t start = 0;
      while (start < output.size()) {
        std::size_t end = output.find('\n', start);
        if (end == std::string::npos) end = output.size();
        received(who, conn, output.substr(start, end - start));
        start = end + 1;
      }
    }
  }

  void received(const std::string& who, const Conn& conn, const std::string& text) {
    if (!osrp_line(text)) return;  // Plain text, e.g. debug output.
    osc::Line line;
    if (osc::Line::parse(text, line) != osc::LineError::None) {
      fail("the device sent a line that is not valid: " + text);
      return;
    }
    if (line.kind == osc::Kind::Tick) {
      check_tick(conn, line);
      return;
    }
    if (line.kind == osc::Kind::Response) {
      const auto sent = sent_at_.find({conn.id, line.number});
      if (sent != sent_at_.end()) {
        if (now_ - sent->second > 1'000'000) fail("first line of R" + std::to_string(line.number) + " after 1 s");
        sent_at_.erase(sent);
      }
    }
    if (is_wait(line)) return;
    got_[who].push_back(line);
  }

  void check_tick(const Conn& conn, const osc::Line& tick) {
    using Access = osc::DeviceTestAccess;
    if (device_->active() != conn.id) fail("a tick on a connection not active");
    if (tick.fields[0] != std::to_string(now_)) fail("a tick with the time " + tick.fields[0]);
    const uint32_t last = Access::last_seq(*device_);
    if (tick.fields[1] != std::to_string(last)) fail("a tick with last=" + tick.fields[1]);
    if (Access::events_on(*device_) && Access::newest_held(*device_) > Access::sent_upto(*device_)) {
      fail("a tick before every event up to its last was sent");
    }
    tick_base_ = now_;
  }

  void expect(const std::string& text) {
    osc::Line line;
    if (osc::Line::parse(signed_line(text), line) != osc::LineError::None) {
      fail("cannot read the device's line in the file");
      return;
    }
    if (line.kind == osc::Kind::Tick || is_wait(line)) return;
    expected_[current_].push_back(line);
  }

  /// Compares what the device sent since the last stimulus with the file.
  void finish() {
    collect();
    std::set<std::string> names;
    for (const auto& [who, lines] : expected_) names.insert(who);
    for (const auto& [who, lines] : got_) names.insert(who);
    for (const std::string& who : names) {
      const std::vector<osc::Line>& want = expected_[who];
      const std::vector<osc::Line>& got = got_[who];
      for (std::size_t i = 0; i < std::max(want.size(), got.size()); ++i) {
        if (i >= got.size()) {
          fail("on " + who + " missing: " + show(want[i]));
          break;
        }
        if (i >= want.size()) {
          fail("on " + who + " not expected: " + show(got[i]));
          break;
        }
        if (!same(got[i], want[i])) {
          fail("on " + who + " got [" + show(got[i]) + "], expected [" + show(want[i]) + "]");
          break;
        }
      }
    }
    if (closed_got_ != closed_expected_) {
      std::string got, want;
      for (const std::string& who : closed_got_) got += " " + who;
      for (const std::string& who : closed_expected_) want += " " + who;
      fail("closed:" + got + ", expected:" + want);
    }
    expected_.clear();
    got_.clear();
    closed_got_.clear();
    closed_expected_.clear();
  }

  std::string name_;
  std::size_t line_ = 0;
  bool failed_ = false;

  std::string fw_, board_, uid_;
  uint32_t boot_ = 0;
  bool name_allowed_ = true;
  std::size_t buffer_ = 4096;
  std::size_t tcp_room_ = 0;
  std::vector<osc::PinInfo> pins_;
  std::vector<osc::Setting> settings_;
  osc::fakes::FakeHardware hardware_;
  osc::fakes::MemoryStorage storage_;
  std::unique_ptr<osc::fakes::MemoryUpdater> updater_;
  std::unique_ptr<osc::Device> device_;
  osc::Request request_ = osc::Request::None;
  Micros flash_ = 0;

  Micros now_ = 0;
  std::map<std::string, Conn> conns_;
  std::string current_ = "main";
  osc::ConnId next_id_ = 1;
  std::optional<osc::ConnId> active_;
  Micros tick_base_ = 0;
  bool was_pausing_ = false;
  std::map<std::pair<osc::ConnId, uint32_t>, Micros> sent_at_;

  std::map<std::string, std::vector<osc::Line>> expected_;
  std::map<std::string, std::vector<osc::Line>> got_;
  std::set<std::string> closed_expected_;
  std::set<std::string> closed_got_;
};

}  // namespace

TEST(device_plays_every_session_vector) {
  const std::filesystem::path folder = std::filesystem::path(OSRP_VECTORS) / "sessions";
  std::vector<std::filesystem::path> files;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    if (entry.path().extension() == ".txt") files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  int played = 0;
  for (const auto& path : files) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string text;
    while (std::getline(in, text)) {
      if (!text.empty() && text.back() == '\r') text.pop_back();
      lines.push_back(text);
    }
    // Only files meant for devices.
    const auto for_line = std::find_if(lines.begin(), lines.end(),
                                       [](const std::string& l) { return l.rfind("@for ", 0) == 0; });
    if (for_line == lines.end() || !has_word(words(*for_line), "device")) continue;
    Player(path.filename().string()).play(lines);
    ++played;
  }
  CHECK(played >= 30);
}
