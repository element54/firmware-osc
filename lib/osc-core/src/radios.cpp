// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/radios.hpp"

namespace osc {

Radios allowed_radios(std::string_view value) {
  Radios radios{false, false};
  std::size_t start = 0;
  while (start <= value.size()) {
    std::size_t comma = value.find(',', start);
    if (comma == std::string_view::npos) comma = value.size();
    const std::string_view choice = value.substr(start, comma - start);
    if (choice == "wifi") radios.wifi = true;
    if (choice == "ble") radios.ble = true;
    start = comma + 1;
  }
  return radios;
}

Radios RadioPlan::update(Radios allowed, std::optional<Transport> holder, Micros now) {
  std::optional<Medium> medium;
  if (holder) {
    medium = *holder == Transport::Serial ? Medium::Usb
             : *holder == Transport::Tcp  ? Medium::Wifi
                                          : Medium::Ble;
  }
  return beside_session(allowed, medium, now);
}

Radios RadioPlan::update(Radios allowed, std::optional<Medium> holder, Micros now, Cable cable) {
  Radios on = beside_session(allowed, holder, now);
  if (!beside_cable(cable, holder == Medium::Wifi, now)) on.wifi = false;
  return on;
}

Radios RadioPlan::beside_session(Radios allowed, std::optional<Medium> holder, Micros now) {
  if (holder) {
    last_ = holder;
    holding_ = true;
  } else if (holding_) {
    holding_ = false;
    ended_at_ = now;
  }
  std::optional<Medium> rule = holder;
  if (!rule && last_) {
    if (now - ended_at_ < kBackAfter) {
      rule = last_;
    } else {
      last_.reset();
    }
  }
  Radios on = allowed;
  if (rule == Medium::Usb || rule == Medium::Ethernet) {
    on.wifi = false;
    on.ble = false;
  } else if (rule == Medium::Wifi) {
    on.ble = false;
  } else if (rule == Medium::Ble) {
    on.wifi = false;
  }
  return on;
}

bool RadioPlan::beside_cable(Cable cable, bool wifi_session, Micros now) {
  if (!cable.present) return true;
  if (!started_ || (cable_.link && !cable.link) || (cable_.address && !cable.address)) {
    without_since_ = now;
  }
  if (cable.link && !cable_.link) link_since_ = now;
  started_ = true;
  cable_ = cable;
  if (wifi_session) {
    wifi_session_at_ = now;
    wifi_beside_ = true;
  } else if (wifi_session_at_ && now - *wifi_session_at_ >= kWifiLinger) {
    wifi_session_at_.reset();
  }
  if (cable.address) {
    if (!wifi_session_at_) wifi_beside_ = false;
  } else if (!wifi_beside_) {
    wifi_beside_ = now - without_since_ >= kCableWithin &&
                   !(cable.link && now - link_since_ < kAddressWithin);
  }
  return wifi_beside_;
}

}  // namespace osc
