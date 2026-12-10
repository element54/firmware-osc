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
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "osrp/device.hpp"

using osrp::Level;
using osrp::Micros;
using osrp::Pull;

namespace {

class VectorHardware : public osrp::Hardware {
 public:
  void make_input(uint8_t pin, Pull) override { outputs.erase(pin); }
  void make_output(uint8_t pin, Level level) override { outputs[pin] = level; }
  void release(uint8_t pin) override { outputs.erase(pin); }
  void write(uint8_t pin, Level level) override { outputs[pin] = level; }
  Level read(uint8_t pin) override {
    auto found = levels.find(pin);
    return found == levels.end() ? Level::High : found->second;
  }
  /// What the pins read; every pin reads high unless set.
  std::map<uint8_t, Level> levels;
  /// The pins driven as outputs, at their level.
  std::map<uint8_t, Level> outputs;
};

class VectorStorage : public osrp::Storage {
 public:
  bool save(std::string_view key, std::string_view value) override {
    values[std::string(key)] = std::string(value);
    return true;
  }
  bool load(std::string_view key, std::string& value) override {
    auto found = values.find(std::string(key));
    if (found == values.end()) return false;
    value = found->second;
    return true;
  }
  bool erase(std::string_view key) override { return values.erase(std::string(key)) > 0; }
  std::map<std::string, std::string> values;
};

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

Level level_of(const std::string& text) {
  return text == "L" ? Level::Low : Level::High;
}

std::string show(const osrp::Line& line) {
  std::string text;
  switch (line.kind) {
    case osrp::Kind::Command: text = "C" + std::to_string(line.number); break;
    case osrp::Kind::Response: text = "R" + std::to_string(line.number); break;
    case osrp::Kind::Event: text = "E" + std::to_string(line.number); break;
    case osrp::Kind::Ack: text = "A" + std::to_string(line.number); break;
    case osrp::Kind::Nack: text = "N" + std::to_string(line.number); break;
    case osrp::Kind::Tick: text = "T"; break;
    case osrp::Kind::Log: text = "L"; break;
  }
  for (const std::string& field : line.fields) text += " " + field;
  return text;
}

bool same(const osrp::Line& a, const osrp::Line& b) {
  return a.kind == b.kind && a.number == b.number && a.fields == b.fields;
}

bool signed_line(const std::string& text) {
  if (text.size() < 6) return false;
  const std::string tail = text.substr(text.size() - 6);
  return tail[0] == ' ' && tail[1] == '*' &&
         std::all_of(tail.begin() + 2, tail.end(),
                     [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); });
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
        continue;
      }
      if (text.rfind("<! ", 0) == 0) continue;
      // Anything else is a stimulus: what came before it must be all.
      finish();
      if (text.rfind(">! ", 0) == 0) {
        feed(text.substr(3));
      } else if (text.rfind("> ", 0) == 0) {
        osrp::Line line;
        if (osrp::Line::parse(text.substr(2), line) != osrp::LineError::None) {
          fail("cannot read the host's line");
          return;
        }
        feed(line.encode());
      } else if (text[0] == '@') {
        directive(words(text.substr(1)));
      } else {
        fail("unknown line");
      }
      if (failed_) return;
    }
    line_ = lines.size();
    finish();
  }

 private:
  void fail(const std::string& message) {
    check::fail(name_.c_str(), static_cast<int>(line_), message);
    failed_ = true;
  }

  void feed(const std::string& text) {
    if (!device_) return fail("no device yet");
    device_->receive(text, now_);
    collect();
  }

  void directive(const std::vector<std::string>& w) {
    const std::string& what = w[0];
    if (what == "for" || what == "taken" || what == "end") return;
    if (what == "device") {
      identity_ = {value_of(w, "fw"), value_of(w, "board"), value_of(w, "uid"),
                   static_cast<uint32_t>(std::stoul(value_of(w, "boot"), nullptr, 16))};
      persist_ = std::find(w.begin(), w.end(), "persist") != w.end();
    } else if (what == "pin") {
      const std::string caps = "," + w[3] + ",";
      auto has = [&caps](const char* cap) {
        return caps.find("," + std::string(cap) + ",") != std::string::npos;
      };
      pins_.push_back({static_cast<uint8_t>(std::stoi(w[1])), w[2], has("in"), has("out"),
                       has("pullup"), has("pulldown")});
    } else if (what == "level") {
      hardware_.levels[static_cast<uint8_t>(std::stoi(w[1]))] = level_of(w[2]);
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
      now_ = 0;
      hardware_.outputs.clear();
      power_on();
    } else if (what == "connect") {
      device_->opened(now_);
      collect();
    } else if (what == "disconnect") {
      device_->closed(now_);
      collect();
    } else if (what == "out") {
      const auto pin = static_cast<uint8_t>(std::stoi(w[1]));
      auto found = hardware_.outputs.find(pin);
      if (found == hardware_.outputs.end()) return fail("pin " + w[1] + " is not an output");
      if (found->second != level_of(w[2])) return fail("output " + w[1] + " is not " + w[2]);
    } else {
      fail("unknown directive @" + what);
    }
  }

  void advance(Micros to) {
    if (to < now_) return fail("the clock goes back");
    now_ = to;
  }

  void power_on() {
    device_ = std::make_unique<osrp::Device>(identity_, pins_, hardware_,
                                             persist_ ? &storage_ : nullptr);
    device_->begin(now_);
  }

  /// Takes what the device sent, without ticks and log lines.
  void collect() {
    if (!device_) return;
    const std::string text = device_->take_output();
    std::size_t start = 0;
    while (start < text.size()) {
      const std::size_t end = text.find('\n', start);
      const std::string one = text.substr(start, end - start);
      start = end + 1;
      osrp::Line line;
      if (osrp::Line::parse(one, line) != osrp::LineError::None) {
        return fail("the device sent a line that cannot be read: " + one);
      }
      if (line.kind == osrp::Kind::Tick || line.kind == osrp::Kind::Log) continue;
      if (!signed_line(one)) return fail("the device sent a line without checksum: " + one);
      sent_.push_back(line);
    }
  }

  void expect(const std::string& text) {
    osrp::Line wanted;
    if (osrp::Line::parse(text, wanted) != osrp::LineError::None) {
      return fail("cannot read the device's line");
    }
    if (wanted.kind == osrp::Kind::Tick || wanted.kind == osrp::Kind::Log) return;
    if (sent_.empty()) return fail("expected [" + show(wanted) + "], the device sent nothing");
    const osrp::Line got = sent_.front();
    sent_.erase(sent_.begin());
    if (!same(got, wanted)) {
      fail("expected [" + show(wanted) + "], the device sent [" + show(got) + "]");
    }
  }

  void finish() {
    if (!sent_.empty() && !failed_) fail("the device also sent [" + show(sent_.front()) + "]");
    sent_.clear();
  }

  std::string name_;
  std::size_t line_ = 0;
  bool failed_ = false;
  osrp::Identity identity_;
  bool persist_ = false;
  std::vector<osrp::PinInfo> pins_;
  VectorHardware hardware_;
  VectorStorage storage_;
  std::unique_ptr<osrp::Device> device_;
  Micros now_ = 0;
  std::vector<osrp::Line> sent_;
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
  }
}
