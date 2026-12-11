// SPDX-License-Identifier: GPL-3.0-or-later
//
// What survives a restart, in raw sectors of the flash area the build
// reserves before the EEPROM sector at the end of flash
// (`board_build.filesystem_size` in platformio.ini; no filesystem uses it).
// The firmware cannot grow into it, and flashing new firmware (picotool or
// a UF2 file) leaves it alone. The format is the core's
// osrp::PagedStorage; this is only the flash under it.

#pragma once

#include <cstddef>
#include <cstdint>

#include "osrp/paged_storage.hpp"

namespace osc {

/// `count` sectors of the reserved area from sector `first`, numbered
/// from 0; fewer if the area ends before.
class PicoFlash : public osrp::Flash {
 public:
  PicoFlash(uint32_t first, uint32_t count);

  std::size_t page_size() const override;
  uint32_t pages() const override { return count_; }
  void read(uint32_t page, std::size_t offset, void* out, std::size_t size) override;
  /// With interrupts off and the other core idle for the few tens of
  /// milliseconds an erase takes, since nothing may run from flash
  /// meanwhile; input edges are taken late.
  bool write(uint32_t page, const uint8_t* data) override;

 private:
  uint32_t first_;
  uint32_t count_;
};

/// Held while the flash is unreadable (a write, reading the BOOTSEL
/// button), so the two cores never wait for each other with interrupts
/// off. Take it with interrupts on. With Bluetooth (the Pico 2 W), BTstack
/// writes its bonds under it from the CYW43 interrupt on core 0
/// (ble/bond_flash.cpp), so on core 0 it holds the CYW43 lock first: that
/// interrupt then cannot preempt the core while it holds this lock.
class FlashLock {
 public:
  FlashLock();
  ~FlashLock();
  FlashLock(const FlashLock&) = delete;
  FlashLock& operator=(const FlashLock&) = delete;

 private:
  bool stack_locked_ = false;
};

}  // namespace osc
