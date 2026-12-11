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
  if (holder) {
    last_ = holder;
    holding_ = true;
  } else if (holding_) {
    holding_ = false;
    ended_at_ = now;
  }
  std::optional<Transport> rule = holder;
  if (!rule && last_) {
    if (now - ended_at_ < kBackAfter) {
      rule = last_;
    } else {
      last_.reset();
    }
  }
  Radios on = allowed;
  if (rule == Transport::Serial) {
    on.wifi = false;
    on.ble = false;
  } else if (rule == Transport::Tcp) {
    on.ble = false;
  } else if (rule == Transport::Ble) {
    on.wifi = false;
  }
  return on;
}

}  // namespace osc
