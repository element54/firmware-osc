// SPDX-License-Identifier: GPL-3.0-or-later
//
// What survives a restart (the name and the own operation's configuration;
// in the update build also the trial of a new image), in the last 32 pages
// (8 KB) of the Due's second flash bank, which no firmware image reaches:
// the default build stays in the first bank, and the update build's images
// end 8 KB before the end of either bank. Uploading new firmware with
// bossac erases the whole flash, and with it what was stored: the own
// operation drives nothing until a host configures the device again. The format is the
// core's osc::PagedStorage; this is only the flash under it.

#pragma once

#include <cstddef>
#include <cstdint>

#include "eefc.hpp"
#include "osc/paged_storage.hpp"

namespace osc {

/// The last 32 of the second bank's 1024 pages (eefc::kReservedPages),
/// numbered from 0.
class DueFlash : public osc::Flash {
 public:
  static constexpr uint32_t kPages = eefc::kReservedPages;

  std::size_t page_size() const override;
  uint32_t pages() const override { return kPages; }
  void read(uint32_t page, std::size_t offset, void* out, std::size_t size) override;
  bool write(uint32_t page, const uint8_t* data) override;
};

}  // namespace osc
