// SPDX-License-Identifier: GPL-3.0-or-later

#include "board.hpp"

#include <array>
#include <cstdio>
#include <string>
#include <utility>

#include "osc/ring.hpp"

// Last: it defines min and max as macros, which the standard headers trip
// over.
#include <Arduino.h>
#undef min
#undef max

namespace osc {

namespace {

// Left out: D0 and D1 (the programming port's serial line), DAC0 and DAC1
// (66, 67) and CANRX and CANTX (68, 69).
constexpr uint8_t kFirstDigital = 2;
constexpr uint8_t kLastDigital = 53;
constexpr uint8_t kFirstAnalog = 54;  // A0
constexpr uint8_t kAnalogs = 12;      // A0–A11
constexpr uint8_t kLastPin = kFirstAnalog + kAnalogs - 1;

// Edges from the interrupt to the loop.
osc::Ring<Edge, 256> edges;

void push_edge(uint8_t pin) {
  const PinDescription& description = g_APinDescription[pin];
  const uint8_t level = (description.pPort->PIO_PDSR & description.ulPin) != 0 ? 1 : 0;
  edges.push(Edge{micros(), pin, level});
}

// attachInterrupt takes no argument, so each pin gets a handler of its own.
template <uint8_t Pin>
void edge_isr() {
  push_edge(Pin);
}

template <std::size_t... Pins>
constexpr auto make_handlers(std::index_sequence<Pins...>) {
  return std::array<void (*)(), sizeof...(Pins)>{&edge_isr<static_cast<uint8_t>(Pins)>...};
}

constexpr auto kHandlers = make_handlers(std::make_index_sequence<kLastPin + 1>{});

std::string hex(const uint32_t* words, std::size_t count) {
  std::string text;
  char part[9];
  for (std::size_t i = 0; i < count; ++i) {
    std::snprintf(part, sizeof part, "%08lX", static_cast<unsigned long>(words[i]));
    text += part;
  }
  return text;
}

/// The chip's 128-bit unique identifier, read through the flash controller
/// (from RAM, with interrupts off, since the flash is unreadable meanwhile).
std::string unique_id() {
  uint32_t words[4] = {};
  noInterrupts();
  efc_perform_read_sequence(EFC0, EFC_FCMD_STUI, EFC_FCMD_SPUI, words, 4);
  interrupts();
  return hex(words, 4);
}

/// A fresh 32-bit word from the chip's true random number generator, which
/// makes one every 84 clock cycles once it runs; reading TRNG_ISR clears
/// DATRDY, so no word is handed out twice.
uint32_t random_number() {
  static bool started = false;
  if (!started) {
    pmc_enable_periph_clk(ID_TRNG);
    trng_enable(TRNG);
    started = true;
  }
  while ((trng_get_interrupt_status(TRNG) & TRNG_ISR_DATRDY) == 0) {
  }
  return trng_read_output_data(TRNG);
}

}  // namespace

std::vector<osc::PinInfo> track_pins() {
  std::vector<osc::PinInfo> pins;
  for (uint8_t id = kFirstDigital; id <= kLastDigital; ++id) {
    pins.push_back({id, "D" + std::to_string(id), true, true, true, false});
  }
  for (uint8_t i = 0; i < kAnalogs; ++i) {
    // The SAM3X has pull-ups but no pull-downs.
    pins.push_back(
        {static_cast<uint8_t>(kFirstAnalog + i), "A" + std::to_string(i), true, true, true, false});
  }
  return pins;
}

__attribute__((used)) const ImageMark kImageMark = image_mark("arduino-due", OSC_VERSION);

osc::Identity identity() {
  return {image_mark_text(kImageMark.version), image_mark_text(kImageMark.board), unique_id(),
          random_number()};
}

bool take_edge(Edge& edge) {
  return edges.pop(edge);
}

uint32_t take_dropped_edges() {
  return edges.take_dropped();
}

void PinHardware::make_input(uint8_t pin, osc::Pull pull) {
  // Through INPUT_PULLUP, since pinMode skips a pin that is an input
  // already, even when digitalWrite left its pull-up on.
  pinMode(pin, INPUT_PULLUP);
  if (pull != osc::Pull::Up) pinMode(pin, INPUT);
  attachInterrupt(digitalPinToInterrupt(pin), kHandlers[pin], CHANGE);
}

void PinHardware::make_output(uint8_t pin, osc::Level level) {
  detachInterrupt(digitalPinToInterrupt(pin));
  // The level first: pinMode takes it, so the pin never shows the other.
  digitalWrite(pin, level == osc::Level::High ? HIGH : LOW);
  pinMode(pin, OUTPUT);
}

void PinHardware::release(uint8_t pin) {
  detachInterrupt(digitalPinToInterrupt(pin));
  // Through INPUT_PULLUP, as in make_input.
  pinMode(pin, INPUT_PULLUP);
  pinMode(pin, INPUT);
}

void PinHardware::write(uint8_t pin, osc::Level level) {
  digitalWrite(pin, level == osc::Level::High ? HIGH : LOW);
}

osc::Level PinHardware::read(uint8_t pin) {
  const PinDescription& description = g_APinDescription[pin];
  return (description.pPort->PIO_PDSR & description.ulPin) != 0 ? osc::Level::High
                                                                 : osc::Level::Low;
}

void PinHardware::random(uint8_t* bytes, std::size_t size) {
  for (std::size_t i = 0; i < size; i += 4) {
    const uint32_t word = random_number();
    for (std::size_t k = 0; k < 4 && i + k < size; ++k) {
      bytes[i + k] = static_cast<uint8_t>(word >> (8 * k));
    }
  }
}

}  // namespace osc
