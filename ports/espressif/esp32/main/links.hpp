// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two of the ways a host reaches the device: USB Serial/JTAG and TCP (the
// third, Bluetooth LE, is in ble.hpp). Each runs a task of its own that
// posts lines to the core; the core sends with the functions here, to one
// connection at a time.

#pragma once

#include <string_view>

#include "osc/device.hpp"

namespace osc {

void start_usb();
/// Whether a USB host is there (it polls the port).
bool usb_connected();
void usb_send(std::string_view text);

/// TCP connections open at once at most. The TCP task accepts one more
/// while this many are open, so that the core can close the oldest that is
/// not active (`Device::to_close`) when it finds no room.
constexpr int kTcpConnections = 3;

/// Listens on TCP port 7350; each connection accepted is posted as opened
/// with a number of its own, from the range of Wi-Fi or Ethernet
/// (messages.hpp).
void start_tcp();
void tcp_send(osc::ConnId conn, std::string_view text);
/// Closes the connection `conn` if it is still open, after what was sent
/// to it before; the number names it, so a connection accepted meanwhile
/// is never closed in its place.
void tcp_close(osc::ConnId conn);
/// Closes every TCP connection over Wi-Fi (it goes off).
void tcp_close_wifi();

}  // namespace osc
