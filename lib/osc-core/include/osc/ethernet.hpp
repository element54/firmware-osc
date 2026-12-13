// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a port with Ethernet needs beside its driver: the settings of a
// fixed address (`ethernet_settings`) and their rules, and when and with
// which address it falls back to link-local addressing (RFC 3927) because
// no DHCP server answers. When Wi-Fi gives way to the cable is in
// osc/radios.hpp.
//
// IPv4 addresses are numbers with the first byte highest (host order).

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "osc/device.hpp"
#include "osc/settings.hpp"

namespace osc {

/// The keys of the Ethernet settings.
constexpr const char* kEthAddress = "eth_address";
constexpr const char* kEthNetmask = "eth_netmask";
constexpr const char* kEthGateway = "eth_gateway";

/// An address such as `192.168.1.50`, four numbers without leading zeros.
std::optional<uint32_t> parse_ipv4(std::string_view text);

/// The settings of a port with Ethernet: `eth_address` (empty at first:
/// by DHCP), `eth_netmask` (255.255.255.0 at first) and `eth_gateway`
/// (empty: none), texts with `auth=1` and `restart=1` in the group
/// "Ethernet".
std::vector<Setting> ethernet_settings();

/// What `SettingsPort::refuse` says of the Ethernet settings. A fixed
/// address needs a netmask (/8 to /30) in whose network it is a host's, and
/// a gateway, if any, is another host there. Without a fixed address the
/// others are not used, but must be a netmask and an address, or empty.
std::string refuse_ethernet_settings(const std::map<std::string, std::string>& after);

/// The `SettingsPort` of a port with radios and Ethernet.
class NetworkSettingsPort : public RadioSettingsPort {
 public:
  std::string refuse(const std::map<std::string, std::string>& after) override {
    std::string why = RadioSettingsPort::refuse(after);
    return why.empty() ? refuse_ethernet_settings(after) : why;
  }
};

struct FixedAddress {
  uint32_t address;
  uint32_t netmask;
  /// 0 for none.
  uint32_t gateway;
};

/// The fixed address the values of the settings give; nothing for DHCP,
/// also if they do not fit together (such values are never stored).
std::optional<FixedAddress> fixed_address(const std::string& address, const std::string& netmask,
                                          const std::string& gateway);

/// The netmask of link-local addresses.
constexpr uint32_t kLinkLocalNetmask = 0xFFFF0000;

/// The link-local address to claim: 169.254.1.0 to 169.254.254.255, chosen
/// from the MAC address, so the same after every restart; after a conflict
/// the one for the next `attempt`.
uint32_t link_local_address(const uint8_t (&mac)[6], uint32_t attempt);

/// Falls back to a link-local address: once the cable has been in for
/// `kAfter` without an address, it asks `kProbes` times by ARP who has the
/// one chosen, takes another one if anybody answers, and else has the port
/// take it. DHCP goes on asking meanwhile, and its address replaces the
/// link-local one. Not for a fixed address.
class LinkLocalFallback {
 public:
  static constexpr Micros kAfter = 6'000'000;
  static constexpr Micros kProbeEvery = 1'000'000;
  static constexpr int kProbes = 3;

  struct Step {
    enum class Kind : uint8_t {
      None,
      /// Ask by ARP who has `address`.
      Probe,
      /// Give `address` to the interface. Comes again until it has one, so
      /// the port may let it wait.
      Take,
    };
    Kind kind;
    uint32_t address;
  };

  explicit LinkLocalFallback(const uint8_t (&mac)[6]);

  /// What to do now, several times a second; `address` is the interface's,
  /// 0 for none, `answered` whether another device answered for the
  /// address probed last.
  Step update(bool link, uint32_t address, bool answered, Micros now);

 private:
  uint8_t mac_[6];
  uint32_t attempt_ = 0;
  bool waiting_ = false;
  Micros since_ = 0;
  /// Probes sent for this attempt, and when the last one was.
  int probes_ = 0;
  Micros probed_at_ = 0;
};

}  // namespace osc
