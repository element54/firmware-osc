// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pico 2 W's network side, on core 0 (see channels.hpp). Wi-Fi joins
// the network stored in flash. Without one, or when it cannot join for
// 20 s, it opens an access point of its own, "OSC-<last four of the uid>",
// with a page at http://192.168.4.1/ to enter the network. Holding the
// BOOTSEL button for 5 s forgets the network (and the Bluetooth bonds); a
// short press lets a Bluetooth host pair (../ble/ble.hpp). Once joined, it
// announces the device by mDNS as the OSRP specification says. TCP port
// 7350 is open on both (tcp_link.hpp).

#pragma once

namespace osc {

/// Starts Wi-Fi and TCP; may take 20 s while it tries to join.
void start_network();

/// Runs Wi-Fi, mDNS, the setup page, TCP, Bluetooth LE and the button;
/// call often.
void network_step();

}  // namespace osc
