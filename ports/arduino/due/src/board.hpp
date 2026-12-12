// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pins the Arduino Due offers OSRP, what the device says about itself,
// and the input edges, stamped in the pin interrupt.

#pragma once

#include <cstdint>
#include <vector>

#include "osc/device.hpp"
#include "osc/image_mark.hpp"

namespace osc {

/// The pins a track may use, numbered and named as the Arduino does:
/// D2–D53, and A0–A11 as 54–65.
std::vector<osc::PinInfo> track_pins();

/// In every image (both builds), once: the board (arduino-due) and the
/// version (osc/image_mark.hpp), for a host to check before an update and
/// for the updater at APPLY. Also the identity's board and version.
extern const ImageMark kImageMark;

/// Firmware version, board, uid (the chip's unique identifier in hex) and
/// a random boot number.
osc::Identity identity();

/// An input edge as the interrupt saw it.
struct Edge {
  uint32_t at;  // micros() when it happened
  uint8_t pin;
  uint8_t level;  // 0 or 1
};

/// Takes the oldest edge not taken yet; `false` if there is none.
bool take_edge(Edge& edge);

/// Edges dropped since the last call, because nobody took them in time.
uint32_t take_dropped_edges();

/// Pins through the Arduino core; an input's edges wait for `take_edge`.
class PinHardware : public osc::Hardware {
 public:
  void make_input(uint8_t pin, osc::Pull pull) override;
  void make_output(uint8_t pin, osc::Level level) override;
  void release(uint8_t pin) override;
  void write(uint8_t pin, osc::Level level) override;
  osc::Level read(uint8_t pin) override;
  /// The chip's true random number generator.
  void random(uint8_t* bytes, std::size_t size) override;
};

}  // namespace osc
