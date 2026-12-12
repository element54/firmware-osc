// SPDX-License-Identifier: GPL-3.0-or-later
//
// Pins, a random source, storage and a firmware slot without hardware,
// for the core's tests and the simulator on the host: what the core asked
// for is kept to be looked at, and the levels the pins read are set from
// outside.

#pragma once

#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "osc/device.hpp"
#include "osc/update.hpp"

namespace osc::fakes {

class FakeHardware : public Hardware {
 public:
  void make_input(uint8_t pin, Pull pull) override {
    mode[pin] = pull == Pull::Up ? "in:up" : pull == Pull::Down ? "in:down" : "in";
    outputs.erase(pin);
  }
  void make_output(uint8_t pin, Level level) override {
    mode[pin] = "out";
    outputs[pin] = level;
  }
  void release(uint8_t pin) override {
    mode.erase(pin);
    outputs.erase(pin);
  }
  void write(uint8_t pin, Level level) override { outputs[pin] = level; }
  /// An output reads its level, any other pin what `levels` says, high if
  /// nothing.
  Level read(uint8_t pin) override {
    auto driven = outputs.find(pin);
    if (driven != outputs.end()) return driven->second;
    auto found = levels.find(pin);
    return found == levels.end() ? Level::High : found->second;
  }

  /// Random bytes; 16 bytes (a nonce) come from `nonces` first while it
  /// has some.
  void random(uint8_t* bytes, std::size_t size) override {
    if (size == 16 && !nonces.empty()) {
      std::memcpy(bytes, nonces.front().data(), 16);
      nonces.pop_front();
      return;
    }
    for (std::size_t i = 0; i < size; ++i) bytes[i] = static_cast<uint8_t>(generator());
  }

  /// What each pin was made: "in", "in:up", "in:down" or "out".
  std::map<uint8_t, std::string> mode;
  /// What the pins that are not outputs read.
  std::map<uint8_t, Level> levels;
  /// The pins driven as outputs, at their level.
  std::map<uint8_t, Level> outputs;
  std::deque<std::vector<uint8_t>> nonces;
  std::mt19937 generator{std::random_device{}()};
};

class MemoryStorage : public Storage {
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

/// A firmware slot in memory.
class MemoryUpdater : public Updater {
 public:
  MemoryUpdater(uint32_t max, uint32_t chunk) : max_(max), chunk_(chunk) {}
  uint32_t max_size() const override { return max_; }
  uint32_t chunk() const override { return chunk_; }
  bool begin(uint32_t size) override {
    image.assign(size, 0);
    return true;
  }
  bool write(uint32_t offset, const uint8_t* data, std::size_t size) override {
    if (offset + size > image.size()) return false;
    std::memcpy(image.data() + offset, data, size);
    return true;
  }
  bool read(uint32_t offset, uint8_t* data, std::size_t size) override {
    if (offset + size > image.size()) return false;
    std::memcpy(data, image.data() + offset, size);
    return true;
  }
  void abort() override { image.clear(); }
  bool activate() override {
    activated = true;
    return true;
  }
  bool on_trial() const override { return trial; }

  std::vector<uint8_t> image;
  bool activated = false;
  /// The firmware running is on trial (`trial=1`).
  bool trial = false;

 private:
  uint32_t max_;
  uint32_t chunk_;
};

}  // namespace osc::fakes
