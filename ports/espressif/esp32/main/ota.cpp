// SPDX-License-Identifier: GPL-3.0-or-later

#include "ota.hpp"

#include <algorithm>
#include <cstring>

#include "board.hpp"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "nvs.h"
#include "sdkconfig.h"

// An sdkconfig made before the update (git-ignored, so it stays) keeps the
// single-app table and no rollback: delete it (`idf.py fullclean`
// keeps it) so that sdkconfig.defaults applies.
#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE || !CONFIG_PARTITION_TABLE_CUSTOM
#error "Old sdkconfig: delete ports/espressif/esp32/sdkconfig and build again"
#endif

namespace osc {

namespace {

constexpr const char* kTag = "osc-ota";
constexpr uint32_t kSector = 4096;

/// The board an image is for, right after its `esp_app_desc_t` (ESP-IDF's
/// custom app description: `.rodata_custom_desc`), so that it is found at
/// a fixed offset of every image.
struct ImageBoard {
  uint32_t magic;
  char name[44];
};
constexpr uint32_t kImageBoardMagic = 0x4243534F;  // "OSCB"
constexpr uint32_t kImageBoardOffset =
    sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);

}  // namespace

}  // namespace osc

// Kept by `-u osc_image_board` (main/CMakeLists.txt) and by its use below.
extern "C" const osc::ImageBoard osc_image_board
    __attribute__((section(".rodata_custom_desc"), used)) = {osc::kImageBoardMagic,
                                                             OSC_BOARD_NAME};

namespace osc {

OtaUpdater::OtaUpdater() : slot_(esp_ota_get_next_update_partition(nullptr)) {}

uint32_t OtaUpdater::max_size() const {
  return slot_ != nullptr ? slot_->size : 0;
}

bool OtaUpdater::begin(uint32_t size) {
  if (slot_ == nullptr || size == 0 || size > slot_->size) return false;
  // The other slot holds the image to roll back to while this one is on
  // trial (esp_ota_begin would refuse as well; esp_partition_* does not).
  // The core refuses first, with ERR busy (Updater::on_trial).
  if (running_firmware_on_trial()) {
    ESP_LOGE(kTag, "update refused: this firmware is on trial and not kept yet");
    return false;
  }
  // Nothing erased yet: each sector when the first block reaches it, so
  // that no command waits for the whole slot (seconds).
  size_ = size;
  erased_.assign((size + kSector - 1) / kSector, false);
  on_ = true;
  return true;
}

bool OtaUpdater::write(uint32_t offset, const uint8_t* data, std::size_t size) {
  if (!on_ || size == 0 || offset > size_ || size > size_ - offset) return false;
  const uint32_t first = offset / kSector;
  const uint32_t last = (offset + static_cast<uint32_t>(size) - 1) / kSector;
  for (uint32_t sector = first; sector <= last; ++sector) {
    if (erased_[sector]) continue;
    if (esp_partition_erase_range(slot_, sector * kSector, kSector) != ESP_OK) return false;
    erased_[sector] = true;
  }
  // A block that comes again brings the same bytes: written once more,
  // they change no bit. Other bytes would fail the SHA-256 at END.
  return esp_partition_write(slot_, offset, data, size) == ESP_OK;
}

bool OtaUpdater::read(uint32_t offset, uint8_t* data, std::size_t size) {
  if (!on_ || offset > size_ || size > size_ - offset) return false;
  return esp_partition_read(slot_, offset, data, size) == ESP_OK;
}

void OtaUpdater::abort() {
  // What was written stays in the slot, which the bootloader does not start.
  on_ = false;
  size_ = 0;
  erased_.clear();
}

bool OtaUpdater::activate() {
  if (!on_) return false;
  // This chip, this firmware, this board: else the image would not start,
  // or start without its pins. Refused here, the old image stays.
  esp_image_header_t header;
  if (esp_partition_read(slot_, 0, &header, sizeof header) != ESP_OK ||
      header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) {
    ESP_LOGE(kTag, "update refused: no image for this chip (%s)", CONFIG_IDF_TARGET);
    return false;
  }
  esp_app_desc_t app;
  if (esp_ota_get_partition_description(slot_, &app) != ESP_OK ||
      std::strncmp(app.project_name, esp_app_get_description()->project_name,
                   sizeof app.project_name) != 0) {
    ESP_LOGE(kTag, "update refused: no OSC firmware");
    return false;
  }
  ImageBoard board;
  if (esp_partition_read(slot_, kImageBoardOffset, &board, sizeof board) != ESP_OK ||
      board.magic != kImageBoardMagic ||
      std::strncmp(board.name, osc_image_board.name, sizeof board.name) != 0) {
    ESP_LOGE(kTag, "update refused: firmware for another board, not %s", osc_image_board.name);
    return false;
  }
  // Checks the image (segments, checksum, appended SHA-256, chip revision)
  // and makes it the one to start, on trial (rollback).
  const esp_err_t err = esp_ota_set_boot_partition(slot_);
  if (err != ESP_OK) {
    ESP_LOGE(kTag, "update refused: %s", esp_err_to_name(err));
    return false;
  }
  ESP_LOGW(kTag, "firmware %.32s in %s starts next, on trial until a host has held it 30 s",
           app.version, slot_->label);
  on_ = false;
  return true;
}

bool OtaUpdater::on_trial() const {
  return running_firmware_on_trial();
}

bool running_firmware_on_trial() {
  esp_ota_img_states_t state;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
         state == ESP_OTA_IMG_PENDING_VERIFY;
}

bool keep_running_firmware() {
  if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) {
    ESP_LOGE(kTag, "could not keep the firmware: it rolls back at the next reset");
    return false;
  }
  ESP_LOGW(kTag, "firmware %s kept", esp_app_get_description()->version);
  return true;
}

void report_rollback() {
  // An image that was not kept and was rolled back from.
  const esp_partition_t* invalid = esp_ota_get_last_invalid_partition();
  if (invalid == nullptr) return;
  esp_app_desc_t app;
  if (esp_ota_get_partition_description(invalid, &app) != ESP_OK) return;
  nvs_handle_t handle;
  if (nvs_open("osc-ota", NVS_READWRITE, &handle) != ESP_OK) return;
  uint8_t reported[sizeof app.app_elf_sha256] = {};
  std::size_t size = sizeof reported;
  const bool before = nvs_get_blob(handle, "reported", reported, &size) == ESP_OK &&
                      size == sizeof reported &&
                      std::memcmp(reported, app.app_elf_sha256, sizeof reported) == 0;
  if (!before) {
    ESP_LOGW(kTag, "firmware %.32s in %s was not kept: rolled back", app.version, invalid->label);
    nvs_set_blob(handle, "reported", app.app_elf_sha256, sizeof app.app_elf_sha256);
    nvs_commit(handle);
  }
  nvs_close(handle);
}

}  // namespace osc
