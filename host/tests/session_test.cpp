// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's side of the OSRP session vectors: every conversation in
// test-vectors/sessions that is meant for devices is played to the core,
// as the README there says, and every line it sends is checked.

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "osc/device.hpp"
#include "osc/fakes.hpp"

using osc::Level;
using osc::Micros;

namespace {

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

bool upper_hex(const std::string& text, std::size_t digits) {
  return text.size() == digits && std::all_of(text.begin(), text.end(), [](char c) {
           return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
         });
}

std::string lower(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

std::string upper(std::string text) {
  for (char& c : text) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return text;
}

std::string show(const osc::Line& line) {
  std::string text;
  switch (line.kind) {
    case osc::Kind::Command: text = "C" + std::to_string(line.number); break;
    case osc::Kind::Response: text = "R" + std::to_string(line.number); break;
    case osc::Kind::Event: text = "E" + std::to_string(line.number); break;
    case osc::Kind::Ack: text = "A" + std::to_string(line.number); break;
    case osc::Kind::Nack: text = "N" + std::to_string(line.number); break;
    case osc::Kind::Tick: text = "T"; break;
    case osc::Kind::Log: text = "L"; break;
  }
  for (const std::string& field : line.fields) text += " " + field;
  return text;
}

/// The fields compared: an ERR's text after its code is not.
std::vector<std::string> compared(const osc::Line& line) {
  if (line.kind != osc::Kind::Response || line.fields.size() < 2 || line.fields[0] != "ERR") {
    return line.fields;
  }
  std::vector<std::string> fields;
  for (std::size_t i = 0; i < line.fields.size(); ++i) {
    if (i >= 2 && i < line.quoted.size() && line.quoted[i]) continue;
    fields.push_back(line.fields[i]);
  }
  return fields;
}

bool same(const osc::Line& a, const osc::Line& b) {
  return a.kind == b.kind && a.number == b.number && compared(a) == compared(b);
}

bool signed_line(const std::string& text) {
  if (text.size() < 6) return false;
  const std::string tail = text.substr(text.size() - 6);
  return tail[0] == ' ' && tail[1] == '*' && upper_hex(tail.substr(2), 4);
}

osc::Setting::Type type_of(const std::string& name) {
  using Type = osc::Setting::Type;
  if (name == "int") return Type::Int;
  if (name == "enum") return Type::Enum;
  if (name == "set") return Type::Set;
  if (name == "text") return Type::Text;
  if (name == "secret") return Type::Secret;
  return Type::Bool;
}

std::vector<std::string> split_commas(const std::string& text) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (;;) {
    const std::size_t comma = text.find(',', start);
    parts.push_back(text.substr(start, comma - start));
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return parts;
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
      } else {
        // A stimulus: what came before it must be all.
        finish();
        if (text.rfind(">! ", 0) == 0) {
          // As written, but for the device's session ids (a line without
          // a checksum may resume).
          std::string raw = text.substr(3);
          if (raw.find("resume=") != std::string::npos) {
            raw.clear();
            for (const std::string& word : words(text.substr(3))) {
              raw += (raw.empty() ? "" : " ") + with_sessions(word);
            }
          }
          feed(raw);
        } else if (text.rfind("> ", 0) == 0) {
          osc::Line line;
          if (osc::Line::parse(text.substr(2), line) != osc::LineError::None) {
            fail("cannot read the host's line");
          } else {
            for (std::string& field : line.fields) field = with_sessions(field);
            feed(line.encode());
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
    unclaimed();
  }

 private:
  struct Connection {
    osc::ConnId id;
    osc::Transport transport;
    /// A serial host that went away: the device cannot tell.
    bool gone;
  };

  void fail(const std::string& message) {
    if (failed_) return;
    check::fail(name_.c_str(), static_cast<int>(line_), message);
    failed_ = true;
  }

  /// The device's session ids for the file's in a `resume=` field.
  std::string with_sessions(const std::string& field) {
    if (field.rfind("resume=", 0) != 0) return field;
    const std::string given = field.substr(7);
    const auto found = sessions_.find(upper(given));
    if (found == sessions_.end()) return field;
    return "resume=" + (given == upper(given) ? found->second : lower(found->second));
  }

  void unclaimed() {
    if (!ended_.empty()) fail("the device ended a connection the file does not close");
  }

  void feed(const std::string& text) {
    if (!device_) return fail("no device yet");
    unclaimed();
    auto found = connections_.find(use_);
    if (found == connections_.end() || found->second.gone) return fail("no connection " + use_);
    device_->receive(found->second.id, text, now_);
    collect();
  }

  void directive(const std::string& text) {
    const std::vector<std::string> w = words(text);
    const std::string& what = w[0];
    if (what == "for" || what == "taken" || what == "end") return;
    if (what == "device") {
      identity_ = {value_of(w, "fw"), value_of(w, "board"), value_of(w, "uid"),
                   static_cast<uint32_t>(std::stoul(value_of(w, "boot"), nullptr, 16))};
      features_.persist = has_word(w, "persist");
      const std::string buffer = value_of(w, "buffer");
      if (!buffer.empty()) features_.buffer = std::stoul(buffer);
      const std::string update = value_of(w, "update");
      if (!update.empty()) {
        const std::size_t slash = update.find('/');
        updater_ = std::make_unique<osc::fakes::MemoryUpdater>(
            static_cast<uint32_t>(std::stoul(update.substr(0, slash))),
            static_cast<uint32_t>(std::stoul(update.substr(slash + 1))));
        features_.updater = updater_.get();
      }
    } else if (what == "pin") {
      const std::string caps = "," + w[3] + ",";
      auto has = [&caps](const char* cap) {
        return caps.find("," + std::string(cap) + ",") != std::string::npos;
      };
      pins_.push_back({static_cast<uint8_t>(std::stoi(w[1])), w[2], has("in"), has("out"),
                       has("pullup"), has("pulldown")});
    } else if (what == "setting") {
      setting(text.substr(8));
    } else if (what == "change") {
      osc::Line line;
      if (osc::Line::parse("C1 X " + text.substr(7), line) != osc::LineError::None) {
        return fail("cannot read @change");
      }
      std::vector<std::pair<std::string, std::string>> changes;
      for (std::size_t i = 1; i < line.fields.size(); ++i) {
        const std::size_t eq = line.fields[i].find('=');
        changes.emplace_back(line.fields[i].substr(0, eq), line.fields[i].substr(eq + 1));
      }
      if (!device_ || !device_->change(changes, now_)) return fail("the device refused @change");
      collect();
    } else if (what == "nonce") {
      std::vector<uint8_t> bytes;
      for (std::size_t i = 0; i + 1 < w[1].size(); i += 2) {
        bytes.push_back(static_cast<uint8_t>(std::stoul(w[1].substr(i, 2), nullptr, 16)));
      }
      hardware_.nonces.push_back(bytes);
    } else if (what == "level") {
      // As if it changed at the clock's time: an edge for a configured
      // input (sessions/README.md); the device acts at the next clock move.
      const auto pin = static_cast<uint8_t>(std::stoi(w[1]));
      const Level level = level_of(w[2]);
      const auto before = hardware_.levels.find(pin);
      const Level was = before == hardware_.levels.end() ? Level::High : before->second;
      hardware_.levels[pin] = level;
      if (device_ && was != level) device_->edge(pin, level, now_);
      collect();
    } else if (what == "at") {
      advance(std::stoull(w[1]));
      if (device_) device_->poll(now_);
      collect();
    } else if (what == "edge") {
      advance(std::stoull(w[3]));
      const auto pin = static_cast<uint8_t>(std::stoi(w[1]));
      hardware_.levels[pin] = level_of(w[2]);
      if (device_) {
        device_->edge(pin, level_of(w[2]), now_);
        device_->poll(now_);
      }
      collect();
    } else if (what == "power-on") {
      power_on();
    } else if (what == "restart") {
      identity_.boot = static_cast<uint32_t>(std::stoul(value_of(w, "boot"), nullptr, 16));
      const std::string fw = value_of(w, "fw");
      if (!fw.empty()) identity_.firmware = fw;
      now_ = 0;
      hardware_.outputs.clear();
      hardware_.mode.clear();
      connections_.clear();
      ended_.clear();
      // Session ids are the same or new within one start of the device.
      sessions_.clear();
      // A firmware applied runs on trial; any other start (a fall-back
      // included) runs one kept or never applied (section 8).
      if (updater_) {
        updater_->trial = updater_->activated;
        updater_->activated = false;
      }
      power_on();
    } else if (what == "connect") {
      osc::Transport transport = osc::Transport::Serial;
      std::size_t next = 1;
      if (w.size() > 1 && (w[1] == "tcp" || w[1] == "ble")) {
        transport = w[1] == "tcp" ? osc::Transport::Tcp : osc::Transport::Ble;
        next = 2;
      }
      const std::string name = w.size() > next ? w[next] : "main";
      use_ = name;
      auto found = connections_.find(name);
      if (found != connections_.end() && transport == osc::Transport::Serial &&
          found->second.transport == osc::Transport::Serial) {
        // The same serial link to the device.
        found->second.gone = false;
        return;
      }
      if (found != connections_.end()) return fail("connection " + name + " is still open");
      if (!device_) return fail("no device yet");
      const osc::ConnId id = next_id_++;
      connections_[name] = Connection{id, transport, false};
      device_->opened(id, transport, now_);
      collect();
    } else if (what == "use") {
      if (connections_.count(w[1]) == 0) return fail("no connection " + w[1]);
      use_ = w[1];
    } else if (what == "disconnect") {
      const std::string name = w.size() > 1 ? w[1] : use_;
      auto found = connections_.find(name);
      if (found == connections_.end()) return fail("no connection " + name);
      if (found->second.transport == osc::Transport::Serial) {
        found->second.gone = true;
        return;
      }
      device_->closed(found->second.id, now_);
      connections_.erase(found);
      collect();
    } else if (what == "closed") {
      auto found = connections_.find(w[1]);
      if (found == connections_.end()) return fail("no connection " + w[1]);
      if (ended_.erase(found->second.id) == 0) return fail("the device has not ended " + w[1]);
      connections_.erase(found);
    } else if (what == "out") {
      const auto pin = static_cast<uint8_t>(std::stoi(w[1]));
      auto found = hardware_.outputs.find(pin);
      if (found == hardware_.outputs.end()) return fail("pin " + w[1] + " is not an output");
      if (found->second != level_of(w[2])) return fail("output " + w[1] + " is not " + w[2]);
    } else if (what == "keep") {
      // As the port does when its keep rule says so.
      if (!updater_ || !updater_->trial) return fail("no firmware on trial to keep");
      updater_->trial = false;
    } else if (what == "corrupt-image") {
      if (!updater_ || updater_->image.empty()) return fail("no image to corrupt");
      updater_->image[0] ^= 0x01;
    } else {
      fail("unknown directive @" + what);
    }
  }

  void setting(const std::string& text) {
    osc::Line line;
    if (osc::Line::parse("R1 SETTING " + text, line) != osc::LineError::None) {
      return fail("cannot read @setting");
    }
    const std::vector<std::string>& f = line.fields;
    osc::Setting s;
    s.key = f[1];
    s.type = type_of(f[2]);
    for (std::size_t i = 3; i < f.size(); ++i) {
      const std::size_t eq = f[i].find('=');
      const std::string key = f[i].substr(0, eq);
      const std::string value = f[i].substr(eq + 1);
      if (key == "min") s.min = std::stoi(value);
      if (key == "max") s.max = std::stoi(value);
      if (key == "step") s.step = std::stoi(value);
      if (key == "unit") s.unit = value;
      if (key == "values") s.values = split_commas(value);
      if (key == "value") s.initial = value;
      if (key == "empty" && value == "0") s.initial = "secret";
      if (key == "auth") s.auth = value == "1";
      if (key == "restart") s.restart = value == "1";
      if (key == "group") s.group = value;
      if (key == "label") s.label = value;
      if (key == "help") s.help = value;
    }
    features_.settings.push_back(s);
  }

  void advance(Micros to) {
    if (to < now_) return fail("the clock goes back");
    now_ = to;
  }

  void power_on() {
    features_.settings_port = nullptr;
    device_ = std::make_unique<osc::Device>(identity_, pins_, hardware_, storage_, features_);
    device_->begin(now_);
  }

  /// Takes what the device sent on each connection, without ticks and log
  /// lines; a serial host that went away gets nothing.
  void collect() {
    if (!device_) return;
    for (osc::ConnId id : device_->take_ended()) ended_.insert(id);
    for (const auto& [name, connection] : connections_) {
      const std::string text = device_->take_output(connection.id);
      if (connection.gone) continue;
      std::size_t start = 0;
      while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string one = text.substr(start, end - start);
        start = end + 1;
        osc::Line line;
        if (osc::Line::parse(one, line) != osc::LineError::None) {
          return fail("the device sent a line that cannot be read: " + one);
        }
        if (!signed_line(one)) return fail("the device sent a line without checksum: " + one);
        if (line.kind == osc::Kind::Tick || line.kind == osc::Kind::Log) continue;
        sent_[name].push_back(line);
      }
    }
  }

  void expect(const std::string& text) {
    osc::Line wanted;
    if (osc::Line::parse(text, wanted) != osc::LineError::None) {
      return fail("cannot read the device's line");
    }
    if (wanted.kind == osc::Kind::Tick || wanted.kind == osc::Kind::Log) return;
    std::vector<osc::Line>& sent = sent_[use_];
    if (sent.empty()) {
      return fail("expected [" + show(wanted) + "] on " + use_ + ", the device sent nothing");
    }
    const osc::Line got = sent.front();
    sent.erase(sent.begin());
    // A session id stands for the device's (sessions/README.md).
    for (std::string& field : wanted.fields) {
      if (field.rfind("session=", 0) != 0) continue;
      const std::string file = field.substr(8);
      std::string device;
      for (const std::string& f : got.fields) {
        if (f.rfind("session=", 0) == 0) device = f.substr(8);
      }
      if (!upper_hex(device, 16)) return fail("not a session id: [" + show(got) + "]");
      const auto known = sessions_.find(file);
      if (known != sessions_.end()) {
        if (known->second != device) return fail("expected the session of " + file + ": [" + show(got) + "]");
      } else {
        for (const auto& [from, to] : sessions_) {
          if (to == device) return fail("expected a new session: [" + show(got) + "]");
        }
        sessions_[file] = device;
      }
      field = "session=" + device;
    }
    if (!same(got, wanted)) {
      fail("expected [" + show(wanted) + "] on " + use_ + ", the device sent [" + show(got) + "]");
    }
  }

  void finish() {
    for (auto& [name, sent] : sent_) {
      if (!sent.empty() && !failed_) fail("the device also sent [" + show(sent.front()) + "] on " + name);
      sent.clear();
    }
  }

  std::string name_;
  std::size_t line_ = 0;
  bool failed_ = false;
  osc::Identity identity_;
  osc::Features features_;
  std::unique_ptr<osc::fakes::MemoryUpdater> updater_;
  std::vector<osc::PinInfo> pins_;
  osc::fakes::FakeHardware hardware_;
  osc::fakes::MemoryStorage storage_;
  std::unique_ptr<osc::Device> device_;
  Micros now_ = 0;
  std::map<std::string, Connection> connections_;
  std::string use_ = "main";
  osc::ConnId next_id_ = 1;
  std::set<osc::ConnId> ended_;
  std::map<std::string, std::vector<osc::Line>> sent_;
  /// The file's session ids and the device's.
  std::map<std::string, std::string> sessions_;
};

}  // namespace

TEST(every_session_vector_for_devices_plays_as_written) {
  const std::filesystem::path folder = std::filesystem::path(OSRP_VECTORS) / "sessions";
  std::vector<std::filesystem::path> files;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    if (entry.path().extension() == ".txt") files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  CHECK(!files.empty());
  int played = 0;
  for (const auto& path : files) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string text;
    while (std::getline(in, text)) lines.push_back(text);
    const auto marker = std::find_if(lines.begin(), lines.end(),
                                     [](const std::string& l) { return l.rfind("@for", 0) == 0; });
    if (marker == lines.end()) {
      check::fail(path.string().c_str(), 0, "no @for line");
      continue;
    }
    const auto ends = words(marker->substr(1));
    if (std::find(ends.begin(), ends.end(), "device") == ends.end()) continue;
    Player(path.string()).play(lines);
    ++played;
  }
  std::cout << "     " << played << " session vectors for devices played\n";
}
