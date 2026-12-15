// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pico 2 W's network side, on core 0 (see channels.hpp). Wi-Fi joins
// the network of the device's settings (`wifi_ssid`, `wifi_password`).
// A network lost is only joined again. Only while none is set it opens an
// access point of its own, "OSC-<last four of the uid>", with a page at
// http://192.168.4.1/ to enter the network (a change at the device,
// osc::Device::change). Holding the BOOTSEL button for 5 s forgets the
// network, switches every radio on again and forgets the Bluetooth bonds;
// a short press lets a Bluetooth host pair (../ble/ble.hpp) and is an
// action at the device (osc::Device::act). Once joined, it announces the device by mDNS as
// the OSRP specification says. TCP port 7350 is open on both
// (tcp_link.hpp). Without Wi-Fi in the setting `radios`, only the button
// is left here.

#pragma once

#include "channels.hpp"

namespace osc {

/// Starts Wi-Fi and TCP, if `start` allows Wi-Fi; may take 20 s while it
/// tries to join.
void start_network(const RadioStart& start);

/// Runs Wi-Fi, mDNS, the setup page, TCP, Bluetooth LE and the button;
/// call often.
void network_step();

}  // namespace osc
