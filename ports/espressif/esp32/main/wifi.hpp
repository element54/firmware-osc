// SPDX-License-Identifier: GPL-3.0-or-later
//
// Wi-Fi: joins the network of the settings `wifi_ssid` and `wifi_password`
// (osc::radio_settings). Without one, or when it cannot join for 20 s, it
// opens an access point of its own, "OSC-<last four of the uid>", with a
// page at http://192.168.4.1/ to enter the network; the page changes the
// settings at the device (`Device::change`, through the core task) and
// restarts. Once joined, it announces the device by mDNS as the OSRP
// specification says.

#pragma once

#include <string>

#include "osc/device.hpp"

namespace osc {

/// Starts Wi-Fi with the network in force (`ssid` empty: the access point
/// at once).
void start_wifi(const osc::Identity& identity, const std::string& name, const std::string& ssid,
                const std::string& password);

/// From the core task: with `on` false, stops Wi-Fi (the access point, the
/// setup page and every TCP connection with it); with `on`, starts it
/// again (osc::RadioPlan). Nothing before `start_wifi`.
void wifi_power(bool on);

/// Whether the radio runs now (for the random number generator's entropy).
bool wifi_running();

/// The device's name changed: announce the new one.
void announce_name(const std::string& name);

/// The network that earlier firmware kept in an NVS namespace of its
/// own (moved into the settings once): `false` if there is none.
bool old_network(std::string& ssid, std::string& password);
void forget_old_network();

}  // namespace osc
