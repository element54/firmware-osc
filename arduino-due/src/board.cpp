// SPDX-License-Identifier: GPL-3.0-or-later

#include "board.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <string>
#include <utility>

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

// Edges from the interrupt to the loop: one writer, one reader.
constexpr uint32_t kEdges = 256;
Edge edges[kEdges];
std::atomic<uint32_t> edges_written{0};
std::atomic<uint32_t> edges_read{0};
std::atomic<uint32_t> edges_dropped{0};

void push_edge(uint8_t pin) {
  const PinDescription& description = g_APinDescription[pin];
  const uint8_t level = (description.pPort->PIO_PDSR & description.ulPin) != 0 ? 1 : 0;
  const uint32_t at = micros();
  const uint32_t written = edges_written.load(std::memory_order_relaxed);
  if (written - edges_read.load(std::memory_order_acquire) >= kEdges) {
    edges_dropped.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  edges[written % kEdges] = Edge{at, pin, level};
  edges_written.store(written + 1, std::memory_order_release);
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

uint32_t random_number() {
  pmc_enable_periph_clk(ID_TRNG);
  trng_enable(TRNG);
  while ((trng_get_interrupt_status(TRNG) & TRNG_ISR_DATRDY) == 0) {
  }
  return trng_read_output_data(TRNG);
}

}  // namespace

std::vector<osrp::PinInfo> track_pins() {
  std::vector<osrp::PinInfo> pins;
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

osrp::Identity identity() {
  return {OSC_VERSION, "arduino-due", unique_id(), random_number()};
}

bool take_edge(Edge& edge) {
  const uint32_t read = edges_read.load(std::memory_order_relaxed);
  if (read == edges_written.load(std::memory_order_acquire)) return false;
  edge = edges[read % kEdges];
  edges_read.store(read + 1, std::memory_order_release);
  return true;
}

uint32_t take_dropped_edges() {
  return edges_dropped.exchange(0, std::memory_order_relaxed);
}

void PinHardware::make_input(uint8_t pin, osrp::Pull pull) {
  // Through INPUT_PULLUP, since pinMode skips a pin that is an input
  // already, even when digitalWrite left its pull-up on.
  pinMode(pin, INPUT_PULLUP);
  if (pull != osrp::Pull::Up) pinMode(pin, INPUT);
  attachInterrupt(digitalPinToInterrupt(pin), kHandlers[pin], CHANGE);
}

void PinHardware::make_output(uint8_t pin, osrp::Level level) {
  detachInterrupt(digitalPinToInterrupt(pin));
  // The level first: pinMode takes it, so the pin never shows the other.
  digitalWrite(pin, level == osrp::Level::High ? HIGH : LOW);
  pinMode(pin, OUTPUT);
}

void PinHardware::release(uint8_t pin) {
  detachInterrupt(digitalPinToInterrupt(pin));
  // Through INPUT_PULLUP, as in make_input.
  pinMode(pin, INPUT_PULLUP);
  pinMode(pin, INPUT);
}

void PinHardware::write(uint8_t pin, osrp::Level level) {
  digitalWrite(pin, level == osrp::Level::High ? HIGH : LOW);
}

osrp::Level PinHardware::read(uint8_t pin) {
  const PinDescription& description = g_APinDescription[pin];
  return (description.pPort->PIO_PDSR & description.ulPin) != 0 ? osrp::Level::High
                                                                 : osrp::Level::Low;
}

}  // namespace osc
