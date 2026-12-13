// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ethernet, on boards with a W5500 on SPI (`CONFIG_OSC_ETHERNET`, by the
// choice of the board): an address by DHCP, a link-local one while no DHCP
// server answers (osc::LinkLocalFallback), or the fixed one of the settings
// (osc::ethernet_settings). It is never switched off; when Wi-Fi gives way
// to it says osc::RadioPlan. On other boards nothing of it is built.

#pragma once

#include <optional>
#include <string>

#include "osc/ethernet.hpp"
#include "osc/radios.hpp"
#include "sdkconfig.h"

namespace osc {

#if CONFIG_OSC_ETHERNET

/// Whether the board has Ethernet.
constexpr bool kEthernet = true;

/// Starts the chip and the interface, after `start_network`. A chip that
/// does not answer is logged, and everything else goes on without it.
void start_ethernet(const std::string& host_name, const std::optional<FixedAddress>& fixed);

/// How the cable is now; `present` only with a chip that answered.
Cable ethernet_cable();

/// Whether the TCP connection on `socket` came to the address of the
/// Ethernet interface (else to one of Wi-Fi's).
bool over_ethernet(int socket);

#else

constexpr bool kEthernet = false;
inline void start_ethernet(const std::string&, const std::optional<FixedAddress>&) {}
inline Cable ethernet_cable() { return {false, false, false}; }
inline bool over_ethernet(int) { return false; }

#endif

}  // namespace osc
