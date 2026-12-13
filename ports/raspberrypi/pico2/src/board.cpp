// SPDX-License-Identifier: GPL-3.0-or-later

#include "board.hpp"

#include <cstdio>
#include <cstring>

#include "flash_storage.hpp"
#include "osc/ring.hpp"
#include "osc/sha256.hpp"

#include <Arduino.h>
#include <hardware/gpio.h>
#include <pico/rand.h>
#include <pico/time.h>
#include <pico/unique_id.h>

namespace osc {

namespace {

// The GPIOs on the board's pins. Left out: GP0 (OSRP has no pin 0) and the
// GPIOs the board keeps for itself, which are not on its pins: GP23–GP25
// and GP29 (on the Pico 2 the power supply's mode, VBUS sense, the LED and
// VSYS sense; on the Pico 2 W the Wi-Fi chip, which also carries the LED).
constexpr uint8_t kTrackPins[] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13,
                                  14, 15, 16, 17, 18, 19, 20, 21, 22, 26, 27, 28};

// Edges from the interrupt to the loop.
osc::Ring<Edge, 256> edges;

void edge_isr(void* arg) {
  const auto pin = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(arg));
  edges.push(Edge{time_us_64(), pin, static_cast<uint8_t>(gpio_get(pin) ? 1 : 0)});
}

}  // namespace

__attribute__((used)) const ImageMark kImageMark = image_mark(
#if OSC_RADIO
    "pico2w",
#else
    "pico2",
#endif
    OSC_VERSION);

std::vector<osc::PinInfo> track_pins() {
  std::vector<osc::PinInfo> pins;
  for (uint8_t id : kTrackPins) {
    // No pull-downs: on the RP2350 (erratum E9) an input with its pull-down
    // on can stay high once driven high; use a resistor of 8.2 kΩ or less.
    pins.push_back({id, "GP" + std::to_string(id), true, true, true, false});
  }
  return pins;
}

std::string uid() {
  pico_unique_board_id_t id;
  pico_get_unique_board_id(&id);
  std::string text;
  char part[3];
  for (uint8_t byte : id.id) {
    std::snprintf(part, sizeof part, "%02X", byte);
    text += part;
  }
  return text;
}

osc::Identity identity() {
  return {image_mark_text(kImageMark.version), image_mark_text(kImageMark.board), uid(),
          get_rand_32()};
}

bool take_edge(Edge& edge) {
  return edges.pop(edge);
}

uint32_t take_dropped_edges() {
  return edges.take_dropped();
}

void reboot() {
  // Held to the end: a write half done would spoil what it writes.
  FlashLock lock;
  rp2040.reboot();
  for (;;) {
  }
}

void reboot_to_bootloader() {
  FlashLock lock;
  rp2040.rebootToBootloader();
  for (;;) {
  }
}

void PinHardware::make_input(uint8_t pin, osc::Pull pull) {
  gpio_set_dir(pin, GPIO_IN);
  gpio_set_pulls(pin, pull == osc::Pull::Up, pull == osc::Pull::Down);
  gpio_set_function(pin, GPIO_FUNC_SIO);
  // Through the Arduino core, which owns the GPIO interrupt and hands each
  // pin's events to its own handler.
  attachInterruptParam(pin, edge_isr, CHANGE, reinterpret_cast<void*>(static_cast<uintptr_t>(pin)));
}

void PinHardware::make_output(uint8_t pin, osc::Level level) {
  detachInterrupt(pin);
  // The level first, so the pin never shows the other one (pinMode would
  // drive it low first).
  gpio_put(pin, level == osc::Level::High);
  gpio_disable_pulls(pin);
  gpio_set_function(pin, GPIO_FUNC_SIO);
  gpio_set_dir(pin, GPIO_OUT);
}

void PinHardware::release(uint8_t pin) {
  detachInterrupt(pin);
  gpio_set_dir(pin, GPIO_IN);
  gpio_disable_pulls(pin);
  gpio_set_function(pin, GPIO_FUNC_SIO);
}

void PinHardware::write(uint8_t pin, osc::Level level) {
  gpio_put(pin, level == osc::Level::High);
}

osc::Level PinHardware::read(uint8_t pin) {
  return gpio_get(pin) ? osc::Level::High : osc::Level::Low;
}

void PinHardware::random(uint8_t* bytes, std::size_t size) {
  // pico_rand mixes 64 raw samples of the RP2350's TRNG (its ring
  // oscillator, decorrelators bypassed) into every number it returns, so
  // each 32 bytes here are the SHA-256 of 32 of them: 2048 raw TRNG bits
  // for 256 bits, well above what the raw samples need to give full
  // entropy, and no state of the generator shows in the output.
  while (size > 0) {
    osc::Sha256 sha;
    for (int i = 0; i < 32; ++i) {
      const uint64_t word = get_rand_64();
      sha.add(&word, sizeof word);
    }
    const uint64_t at = time_us_64();
    sha.add(&at, sizeof at);
    const osc::Digest digest = sha.finish();
    const std::size_t n = size < digest.size() ? size : digest.size();
    std::memcpy(bytes, digest.data(), n);
    bytes += n;
    size -= n;
  }
}

}  // namespace osc
