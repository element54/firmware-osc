// SPDX-License-Identifier: GPL-3.0-or-later
//
// Firmware update over OSRP (section 8) with ESP-IDF's app slots
// (partitions.csv: ota_0, ota_1, otadata) and the bootloader's rollback.

#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_partition.h"
#include "osc/sector_eraser.hpp"
#include "osc/update.hpp"

namespace osc {

/// Writes an image to the slot the firmware does not run from, blocks in
/// any order: each flash sector is erased when the first block reaches it,
/// so no step takes longer than erasing two sectors. `activate` refuses an
/// image for another chip, another project or another board (the image
/// mark `kImageMark` once, with this board; osc/image_mark.hpp), then lets
/// ESP-IDF verify it and makes it the one to start.
class OtaUpdater : public osc::Updater {
 public:
  /// A multiple of 16 (flash encryption writes 16 bytes at a time); 160
  /// bytes take as many Base64 digits as 162.
  static constexpr uint32_t kChunk = 160;

  OtaUpdater();
  /// Whether the flash has a second slot (an older partition table with
  /// only a factory app has none: then the port offers no update).
  bool available() const { return slot_ != nullptr; }

  uint32_t max_size() const override;
  uint32_t chunk() const override { return kChunk; }
  bool begin(uint32_t size) override;
  bool write(uint32_t offset, const uint8_t* data, std::size_t size) override;
  bool read(uint32_t offset, uint8_t* data, std::size_t size) override;
  void abort() override;
  bool activate() override;
  /// `running_firmware_on_trial()`: ESP-IDF's state of the running image,
  /// so `trial=0` from the moment `keep_running_firmware` marked it valid.
  bool on_trial() const override;
  /// `keep_running_firmware()`.
  void keep() override;

 private:
  const esp_partition_t* slot_ = nullptr;
  uint32_t size_ = 0;
  bool on_ = false;
  /// The flash's sector, the least it erases.
  static constexpr uint32_t kSector = 4096;
  /// Each sector of the image erased when the first block reaches it.
  SectorEraser eraser_{kSector};
};

/// Whether the firmware running is a new image on trial (rollback): every
/// reset before `keep_running_firmware` starts the old image again, and
/// the device refuses an update meanwhile with `ERR busy` (it would
/// overwrite the old image).
bool running_firmware_on_trial();

/// Keeps the image on trial (the core decides when: `OtaUpdater::keep`);
/// `false` if ESP-IDF could not mark it valid, and the image rolls back at
/// the next reset.
bool keep_running_firmware();

/// Logs, to the host that is active now, an image that did not start and
/// was rolled back from: once per image (its ELF SHA-256 is remembered in
/// NVS, namespace `osc-ota`).
void report_rollback();

}  // namespace osc
