// SPDX-License-Identifier: GPL-3.0-or-later
//
// The name a device advertises on every transport that has one, section 3
// of the OSRP specification: `OSRP <name>` with the name people gave it, or
// `OSRP <uid>` while it has none. It is the Bluetooth LE device name (cut
// to fit the scan response, osc/ble.hpp) and the mDNS instance name (cut
// to a DNS label, section 3.1). Hosts identify a device by its uid, never
// by this name.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace osc {

/// "OSRP " and the name people gave the device, else "OSRP " and its uid.
std::string advertised_name(const std::string& uid, const std::string& name);

/// `text` cut to at most `max` bytes, not inside a UTF-8 character.
std::string_view cut_utf8(std::string_view text, std::size_t max);

/// Bytes of an mDNS instance name: one DNS label.
constexpr std::size_t kMaxInstanceName = 63;

/// The mDNS instance name: the advertised name cut to `kMaxInstanceName`.
std::string instance_name(const std::string& uid, const std::string& name);

/// The host name on Wi-Fi (DHCP and mDNS): `osrp-` and the uid in lower
/// case.
std::string host_name(const std::string& uid);

/// The name of the setup access point: `OSC-` and the uid's last four hex
/// digits.
std::string access_point_name(const std::string& uid);

}  // namespace osc
