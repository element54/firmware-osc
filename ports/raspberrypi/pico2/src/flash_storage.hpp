// SPDX-License-Identifier: GPL-3.0-or-later
//
// The flash below the firmware: what survives a restart, in raw sectors of
// a 32 KB area before the EEPROM sector at the end of flash, and the
// primitives the updater and BTstack's bonds (Pico 2 W) share. The format
// of what survives is the core's osc::PagedStorage; this is only the flash
// under it.
//
// The flash of 4 MB (partitions.json; flashed once with install.uf2):
//
// | Offset | What |
// | --- | --- |
// | 0x000000 | partition table (8 KB) |
// | 0x002000 | partition A, 2024 KB: a firmware image |
// | 0x1FC000 | partition B, 2024 KB: the other image (A/B update) |
// | 0x3F6000 | free (4 KB) |
// | 0x3F7000 | the reserved area (32 KB, below) |
// | 0x3FF000 | Arduino-Pico's EEPROM sector (unused) |
//
// The firmware runs from partition A or B, which the boot ROM maps to
// XIP_BASE: it reaches nothing beyond its own partition by address (a bus
// error), so it reads the reserved area and the other partition by flash
// offset, through the untranslated XIP alias. Flashing firmware, by UF2
// file, picotool or an update over OSRP, leaves the reserved area alone.
// On flash without the partition table (firmware flashed by hand before
// `install.uf2`) the area is at the same place.
//
// The reserved area's eight 4 KB sectors:
//
// | Sector | What |
// | --- | --- |
// | 0 | `name` |
// | 1–2 | `cfg` |
// | 3 | `settings` (the radio settings, with the Wi-Fi network) |
// | 4 | `key` |
// | 5–6 | BTstack's bonds (Pico 2 W, ble/bond_flash.cpp) |
// | 7 | free |
//
// Firmware before the settings kept the Wi-Fi network in sectors 3 and 4;
// the Pico 2 W moves it into the settings once (main.cpp).

#pragma once

#include <cstddef>
#include <cstdint>

#include "osc/paged_storage.hpp"

namespace osc {

constexpr uint32_t kSectorSize = 4096;
constexpr uint32_t kPageSize = 256;
constexpr uint32_t kReservedSectors = 8;

/// The flash offset of the reserved area.
uint32_t reserved_offset();

/// Reads `size` bytes of flash from `offset`, wherever the firmware runs.
void flash_read(uint32_t offset, void* out, std::size_t size);

/// Erases the sector at `offset` (a multiple of kSectorSize) with
/// interrupts off and the other core idle, since nothing may run from
/// flash meanwhile; feeds the watchdog first (an erase takes up to 400
/// ms). Only holding a FlashLock.
void flash_erase(uint32_t offset);

/// Programs `size` bytes (whole pages of kPageSize) at `offset`, as
/// flash_erase. Only holding a FlashLock.
void flash_program(uint32_t offset, const uint8_t* data, std::size_t size);

/// `count` sectors of the reserved area from sector `first`, numbered
/// from 0; fewer if the area ends before.
class PicoFlash : public osc::Flash {
 public:
  PicoFlash(uint32_t first, uint32_t count);

  std::size_t page_size() const override;
  uint32_t pages() const override { return count_; }
  void read(uint32_t page, std::size_t offset, void* out, std::size_t size) override;
  /// With interrupts off and the other core idle for the few tens of
  /// milliseconds an erase takes; input edges are taken late.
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
