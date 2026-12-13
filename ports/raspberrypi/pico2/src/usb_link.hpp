// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP on the Pico's USB port (CDC-ACM, the Arduino core's `Serial`; the
// baud rate is ignored). The host keeps DTR low, as OSRP asks, so `Serial`
// is told to send anyway, and never waits long for a host that does not
// read.

#pragma once

#include <string_view>

namespace osc {

/// Sends even while the host keeps DTR low; call once at start.
void start_usb();

/// Whether a USB host has set the device up and not suspended it.
bool usb_connected();

/// Sends `text`; what the host does not take within a few milliseconds is
/// dropped, and the host asks for events again.
void usb_send(std::string_view text);

}  // namespace osc
