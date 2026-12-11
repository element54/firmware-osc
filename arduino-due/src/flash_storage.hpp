// SPDX-License-Identifier: GPL-3.0-or-later
//
// What survives a restart (capability `persist`), in the last pages of the
// Due's second flash bank, which the firmware never reaches. Uploading new
// firmware erases the whole flash, and with it what was stored: the host
// sends the configuration again when it next connects. The format is the
// core's osrp::PagedStorage; this is only the flash under it.

#pragma once

#include <cstddef>
#include <cstdint>

#include "osrp/paged_storage.hpp"

namespace osc {

/// The last 32 of the second bank's 1024 pages, numbered from 0.
class DueFlash : public osrp::Flash {
 public:
  static constexpr uint32_t kPages = 32;

  std::size_t page_size() const override;
  uint32_t pages() const override { return kPages; }
  void read(uint32_t page, std::size_t offset, void* out, std::size_t size) override;
  bool write(uint32_t page, const uint8_t* data) override;
};

}  // namespace osc
