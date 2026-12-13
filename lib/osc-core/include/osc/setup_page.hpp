// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the ports with Wi-Fi share around it, without the SDK: the setup
// page the setup access point serves (a form for the network, the answers
// to it) and the TXT records of the mDNS announcement (section 3.1 of the
// OSRP specification). The ports serve the page and announce the device
// with their own HTTP server and mDNS responder.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "osc/device.hpp"

namespace osc {
namespace setup {

/// How long joining the network may take before the setup access point
/// opens.
constexpr uint32_t kJoinTimeoutMs = 20'000;

/// `text` with `&`, `<`, `>` and `"` written as HTML entities.
std::string escape(std::string_view text);

/// The form that chooses the network, showing the one stored (`ssid`).
std::string form_page(const Identity& me, const std::string& ssid);
/// The answer to a network saved: the device restarts and joins it.
std::string saved_page(const Identity& me, const std::string& ssid);
/// The answer to a network not saved, with why not.
std::string refused_page(const Identity& me, const std::string& why);

/// Why the network sent with the form is not one the radio settings take
/// (no SSID, one over 32 bytes, a password as `refuse_radio_settings`
/// refuses it), or an empty text if it is.
std::string refuse_network(const std::string& ssid, const std::string& password);

/// The value of `key` in an `application/x-www-form-urlencoded` body,
/// decoded; empty if it has none.
std::string form_value(std::string_view body, std::string_view key);

struct TxtRecord {
  const char* key;
  std::string value;
};

/// The TXT records of the `_osrp._tcp` service: `proto`, `uid`, `board`,
/// `fw`, and `name` while the device has one.
std::vector<TxtRecord> txt_records(const Identity& me, const std::string& name);

}  // namespace setup
}  // namespace osc
