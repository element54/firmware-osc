// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP on the Due's native USB port (CDC-ACM). The host keeps DTR low, as
// OSRP asks, so the Arduino core's SerialUSB would send nothing: lines go
// straight to the USB endpoint instead, without ever waiting long for a
// host that does not read.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "osrp/line.hpp"

namespace osc {

/// Whether a USB host has set the device up.
bool usb_configured();

/// Sends `text`; what the host does not take within a few milliseconds is
/// dropped, and the host asks for events again.
void usb_send(std::string_view text);

/// Collects the bytes received into lines.
class UsbLines {
 public:
  /// The next complete line, without its line end; `false` if there is
  /// none yet. Longer lines than OSRP allows are dropped whole.
  bool next(std::string& line);

 private:
  char line_[osrp::kMaxLine + 2];
  std::size_t length_ = 0;
  bool overlong_ = false;
};

}  // namespace osc
