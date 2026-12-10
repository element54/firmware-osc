// SPDX-License-Identifier: GPL-3.0-or-later
//
// What survives a restart (capability `persist`), in the last pages of the
// Due's second flash bank, which the firmware never reaches. Uploading new
// firmware erases the whole flash, and with it what was stored: the host
// sends the configuration again when it next connects.

#pragma once

#include <string>
#include <string_view>

#include "osrp/device.hpp"

namespace osc {

/// The values the core keeps, `name` and `cfg`, each in pages of its own.
class FlashStorage : public osrp::Storage {
 public:
  bool save(std::string_view key, std::string_view value) override;
  bool load(std::string_view key, std::string& value) override;
  bool erase(std::string_view key) override;
};

}  // namespace osc
