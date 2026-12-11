// SPDX-License-Identifier: GPL-3.0-or-later

#include "usb_link.hpp"

#include <algorithm>

// Last: it defines min and max as macros, which the standard headers trip
// over.
#include <Arduino.h>
#undef min
#undef max

namespace osc {

namespace {

constexpr uint32_t kEndpoint = CDC_TX & 0xF;
/// How long to wait for the host to take a packet before dropping the rest.
constexpr uint32_t kSendWaitUs = 5000;

bool endpoint_free() {
  return (UOTGHS->UOTGHS_DEVEPTISR[kEndpoint] & UOTGHS_DEVEPTISR_TXINI) != 0;
}

}  // namespace

bool usb_configured() {
  return USBDevice.configured();
}

void usb_send(std::string_view text) {
  if (!usb_configured()) return;
  while (!text.empty()) {
    const uint32_t start = micros();
    while (!endpoint_free()) {
      if (micros() - start > kSendWaitUs) return;
    }
    const std::size_t n = std::min<std::size_t>(text.size(), EPX_SIZE);
    // UDD_Send waits for a free endpoint, which it now has.
    UDD_Send(kEndpoint, text.data(), n);
    text.remove_prefix(n);
  }
}

void usb_drain(uint32_t wait_us) {
  if (!usb_configured()) return;
  const uint32_t start = micros();
  while ((UOTGHS->UOTGHS_DEVEPTISR[kEndpoint] & UOTGHS_DEVEPTISR_NBUSYBK_Msk) != 0) {
    if (micros() - start > wait_us) return;
  }
}

bool UsbLines::next(std::string& line) {
  while (SerialUSB.available() > 0) {
    const int c = SerialUSB.read();
    if (c < 0) break;
    if (reader_.push(static_cast<char>(c))) {
      line.assign(reader_.line());
      return true;
    }
  }
  return false;
}

}  // namespace osc
