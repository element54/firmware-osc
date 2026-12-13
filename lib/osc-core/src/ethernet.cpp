// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/ethernet.hpp"

#include <algorithm>
#include <iterator>

#include "text.hpp"

namespace osc {

namespace {

/// The setup access point's own address (docs/wifi.md).
constexpr uint32_t kAccessPoint = 0xC0A80401;

/// A netmask of /8 to /30.
bool is_netmask(uint32_t mask) {
  const uint32_t host = ~mask;
  return (host & (host + 1)) == 0 && host >= 0x3 && host <= 0x00FFFFFF;
}

/// Whether `address` is one a host in the network of `mask` can have.
bool is_host(uint32_t address, uint32_t mask) {
  const uint32_t first = address >> 24;
  if (first == 0 || first == 127 || first >= 224) return false;
  const uint32_t host = address & ~mask;
  return host != 0 && host != ~mask;
}

std::string value_of(const std::map<std::string, std::string>& values, const char* key) {
  const auto found = values.find(key);
  return found == values.end() ? std::string() : found->second;
}

}  // namespace

std::optional<uint32_t> parse_ipv4(std::string_view rest) {
  uint32_t address = 0;
  for (int i = 0; i < 4; ++i) {
    const std::size_t dot = rest.find('.');
    if ((dot == std::string_view::npos) != (i == 3)) return std::nullopt;
    uint64_t part = 0;
    if (!text::parse_number(rest.substr(0, dot), 255, part)) return std::nullopt;
    address = address << 8 | static_cast<uint32_t>(part);
    if (i < 3) rest.remove_prefix(dot + 1);
  }
  return address;
}

std::vector<Setting> ethernet_settings() {
  auto setting = [](const char* key, const char* initial, const char* label, const char* help) {
    Setting s;
    s.key = key;
    s.type = Setting::Type::Text;
    s.max = 15;
    s.initial = initial;
    s.auth = true;
    s.restart = true;
    s.group = "Ethernet";
    s.label = label;
    s.help = help;
    return s;
  };
  return {
      setting(kEthAddress, "", "IP address", "Empty: by DHCP, or link-local without a server"),
      setting(kEthNetmask, "255.255.255.0", "Netmask", "Only for a fixed IP address"),
      setting(kEthGateway, "", "Gateway", "Only for a fixed IP address; empty for none"),
  };
}

std::string refuse_ethernet_settings(const std::map<std::string, std::string>& after) {
  const std::string address = value_of(after, kEthAddress);
  const std::string netmask = value_of(after, kEthNetmask);
  const std::string gateway = value_of(after, kEthGateway);
  const std::optional<uint32_t> ip = parse_ipv4(address);
  const std::optional<uint32_t> mask = parse_ipv4(netmask);
  const std::optional<uint32_t> router = parse_ipv4(gateway);
  if (!address.empty() && !ip) return "the Ethernet address is not an IPv4 address";
  if (!netmask.empty() && !(mask && is_netmask(*mask))) {
    return "the Ethernet netmask is not one from 255.0.0.0 to 255.255.255.252";
  }
  if (!gateway.empty() && !router) return "the Ethernet gateway is not an IPv4 address";
  if (!ip) return {};
  if (!mask) return "a fixed Ethernet address needs a netmask";
  if (!is_host(*ip, *mask)) return "the Ethernet address is not one for a device";
  if (*ip == kAccessPoint) return "192.168.4.1 is the setup access point's address";
  if (router && (!is_host(*router, *mask) || *router == *ip || ((*router ^ *ip) & *mask) != 0)) {
    return "the Ethernet gateway is not another address in the same network";
  }
  return {};
}

std::optional<FixedAddress> fixed_address(const std::string& address, const std::string& netmask,
                                          const std::string& gateway) {
  if (address.empty()) return std::nullopt;
  const std::map<std::string, std::string> values = {
      {kEthAddress, address}, {kEthNetmask, netmask}, {kEthGateway, gateway}};
  if (!refuse_ethernet_settings(values).empty()) return std::nullopt;
  return FixedAddress{*parse_ipv4(address), *parse_ipv4(netmask),
                      parse_ipv4(gateway).value_or(0)};
}

uint32_t link_local_address(const uint8_t (&mac)[6], uint32_t attempt) {
  // FNV-1a over the MAC address and the attempt.
  uint32_t hash = 2166136261u;
  auto add = [&hash](uint8_t byte) { hash = (hash ^ byte) * 16777619u; };
  for (uint8_t byte : mac) add(byte);
  for (int shift = 0; shift < 32; shift += 8) add(static_cast<uint8_t>(attempt >> shift));
  // RFC 3927 section 2.1: the first and the last 256 are reserved.
  return 0xA9FE0100u + hash % (254u * 256u);
}

LinkLocalFallback::LinkLocalFallback(const uint8_t (&mac)[6]) {
  std::copy(std::begin(mac), std::end(mac), std::begin(mac_));
}

LinkLocalFallback::Step LinkLocalFallback::update(bool link, uint32_t address, bool answered,
                                                  Micros now) {
  const Step nothing{Step::Kind::None, 0};
  if (!link || address != 0) {
    waiting_ = false;
    probes_ = 0;
    return nothing;
  }
  if (!waiting_) {
    waiting_ = true;
    since_ = now;
  }
  if (now - since_ < kAfter) return nothing;
  if (probes_ > 0 && answered) {
    ++attempt_;
    probes_ = 0;
  }
  const uint32_t chosen = link_local_address(mac_, attempt_);
  if (probes_ > 0 && now - probed_at_ < kProbeEvery) return nothing;
  if (probes_ == kProbes) return {Step::Kind::Take, chosen};
  ++probes_;
  probed_at_ = now;
  return {Step::Kind::Probe, chosen};
}

}  // namespace osc
