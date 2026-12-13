// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pins the Raspberry Pi Pico 2 and Pico 2 W offer OSRP, what the device
// says about itself, and the input edges, stamped in the pin interrupt.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "osc/device.hpp"
#include "osc/image_mark.hpp"

namespace osc {

/// The pins a track may use, numbered by GPIO and named as printed on the
/// board: GP1–GP22 and GP26–GP28.
std::vector<osc::PinInfo> track_pins();

/// In every image, once: what board it is for (pico2 or pico2w) and its
/// version (osc/image_mark.hpp), so that a host and the updater take no
/// image for another board. Also the identity's board and version.
extern const ImageMark kImageMark;

/// How often the BOOTSEL button is read (osc::Button), by core 1 on the
/// Pico 2 and by core 0 on the Pico 2 W (wifi/network.cpp).
constexpr uint32_t kButtonEveryMs = 50;

/// The chip's unique id in upper-case hex (16 digits).
std::string uid();

/// Firmware version, board, uid and a random boot number.
osc::Identity identity();

/// An input edge as the interrupt saw it.
struct Edge {
  uint64_t at;  // time_us_64() when it happened
  uint8_t pin;
  uint8_t level;  // 0 or 1
};

/// Takes the oldest edge not taken yet; `false` if there is none. Only on
/// the core that owns the device.
bool take_edge(Edge& edge);

/// Edges dropped since the last call, because nobody took them in time.
uint32_t take_dropped_edges();

/// Restarts the board by the watchdog, as after power-up, once no flash
/// write is under way (on either core).
[[noreturn]] void reboot();

/// Restarts into the boot ROM's USB drive (BOOTSEL mode), once no flash
/// write is under way; the firmware starts again at the next power-up.
[[noreturn]] void reboot_to_bootloader();

/// Pins through the Pico SDK; an input's edges wait for `take_edge`. Only on
/// the core that owns the device: the pin interrupts run there.
class PinHardware : public osc::Hardware {
 public:
  void make_input(uint8_t pin, osc::Pull pull) override;
  void make_output(uint8_t pin, osc::Level level) override;
  void release(uint8_t pin) override;
  void write(uint8_t pin, osc::Level level) override;
  osc::Level read(uint8_t pin) override;
  /// The RP2350's true random number generator, through pico_rand and
  /// conditioned with SHA-256: cryptographic quality, for session ids and
  /// nonces.
  void random(uint8_t* bytes, std::size_t size) override;
};

}  // namespace osc
