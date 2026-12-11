// SPDX-License-Identifier: GPL-3.0-or-later

#include "usb_link.hpp"

#include <algorithm>
#include <cstdint>

#include <Arduino.h>
#include <tusb.h>

namespace osc {

namespace {

/// How long to wait for the host to take a packet before dropping the rest.
constexpr uint64_t kSendWaitUs = 5000;

}  // namespace

void start_usb() {
  // The Arduino core has begun `Serial` before setup().
  Serial.ignoreFlowControl(true);
}

bool usb_connected() {
  return tud_ready();
}

void usb_send(std::string_view text) {
  if (!usb_connected()) return;
  while (!text.empty()) {
    const uint64_t start = time_us_64();
    int room;
    while ((room = Serial.availableForWrite()) <= 0) {
      if (time_us_64() - start > kSendWaitUs) return;
    }
    // No more than fits, so Serial.write does not wait.
    const std::size_t n = std::min(text.size(), static_cast<std::size_t>(room));
    Serial.write(reinterpret_cast<const uint8_t*>(text.data()), n);
    text.remove_prefix(n);
  }
}

bool UsbLines::next(std::string& line) {
  while (Serial.available() > 0) {
    const int c = Serial.read();
    if (c < 0) break;
    if (reader_.push(static_cast<char>(c))) {
      line.assign(reader_.line());
      return true;
    }
  }
  return false;
}

}  // namespace osc
