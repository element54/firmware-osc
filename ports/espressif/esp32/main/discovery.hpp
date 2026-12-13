// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Wi-Fi and Ethernet share: the network stack, and the announcement
// of the device by mDNS as the OSRP specification says (section 3.1), the
// same on both.

#pragma once

#include <string>

#include "osc/device.hpp"

namespace osc {

/// Sets up the network stack and the event loop, before `start_wifi` and
/// `start_ethernet`.
void start_network(const osc::Identity& identity, const std::string& name);

/// The device has an address: announces it, once; on an interface that
/// gets its address later, or another one, mDNS announces by itself. From
/// the event loop's task.
void announce();

/// The device's name changed: announce the new one.
void announce_name(const std::string& name);

}  // namespace osc
