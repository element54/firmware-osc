// SPDX-License-Identifier: GPL-3.0-or-later
//
// Firmware update over OSRP (section 8) with ESP-IDF's app slots
// (partitions.csv: ota_0, ota_1, otadata) and the bootloader's rollback.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "esp_partition.h"
#include "osc/update.hpp"

namespace osc {

/// Writes an image to the slot the firmware does not run from, blocks in
/// any order: each flash sector is erased when the first block reaches it,
/// so no step takes longer than erasing two sectors. `activate` refuses an
/// image for another chip, another project or another board (the board
/// name each image carries right after its `esp_app_desc_t`), then lets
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

 private:
  const esp_partition_t* slot_ = nullptr;
  uint32_t size_ = 0;
  bool on_ = false;
  /// Per sector of the image: erased since `begin`.
  std::vector<bool> erased_;
};

/// A new image starts on trial (rollback): this keeps it, called once a
/// host's `HELLO` made a connection active. Until then every reset, also
/// one the firmware makes itself, starts the old image again. Logs once if
/// an image was rolled back before.
void confirm_running_firmware();

}  // namespace osc
