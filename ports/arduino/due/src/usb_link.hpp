// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP on the Due's native USB port (CDC-ACM). The host keeps DTR low, as
// OSRP asks, so the Arduino core's SerialUSB would send nothing: lines go
// straight to the USB endpoint instead, without ever waiting long for a
// host that does not read.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "osc/line_reader.hpp"

namespace osc {

/// Whether a USB host has set the device up.
bool usb_configured();

/// Sends `text`; what the host does not take within a few milliseconds is
/// dropped, and the host asks for events again.
void usb_send(std::string_view text);

/// Waits up to `wait_us` for the host to take what was sent, e.g. before
/// a restart.
void usb_drain(uint32_t wait_us);

/// Collects the bytes received into lines.
class UsbLines {
 public:
  /// The next complete line, without its line end; `false` if there is
  /// none yet.
  bool next(std::string& line);
  /// Forgets a line begun, when the link comes up again.
  void clear() { reader_.clear(); }

 private:
  osc::LineReader reader_;
};

}  // namespace osc
