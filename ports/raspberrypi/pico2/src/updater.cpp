// SPDX-License-Identifier: GPL-3.0-or-later

#include "updater.hpp"

#include <algorithm>
#include <cstring>

#include "board.hpp"
#include "flash_storage.hpp"

#include <Arduino.h>
#include <boot/bootrom_constants.h>
#include <boot/picobin.h>
#include <boot/picoboot_constants.h>
#include <hardware/flash.h>
#include <hardware/regs/addressmap.h>
#include <hardware/watchdog.h>
#include <pico/bootrom.h>

namespace osc {

namespace {

/// What the boot ROM needs to load the partition table.
constexpr std::size_t kWorkArea = 3328;

struct Partition {
  uint32_t start = 0;
  uint32_t end = 0;
};

/// Partition `number`'s flash offsets, from the table the boot ROM loaded.
bool partition(uint32_t number, Partition& out) {
  uint32_t words[3] = {};
  const int rc = rom_get_partition_table_info(
      words, 3, PT_INFO_PARTITION_LOCATION_AND_FLAGS | PT_INFO_SINGLE_PARTITION | (number << 24));
  if (rc != 3 || words[0] != PT_INFO_PARTITION_LOCATION_AND_FLAGS) return false;
  const uint32_t first = (words[1] & PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_BITS) >>
                         PICOBIN_PARTITION_LOCATION_FIRST_SECTOR_LSB;
  const uint32_t last = (words[1] & PICOBIN_PARTITION_LOCATION_LAST_SECTOR_BITS) >>
                        PICOBIN_PARTITION_LOCATION_LAST_SECTOR_LSB;
  out.start = first * kSectorSize;
  out.end = (last + 1) * kSectorSize;
  return out.end > out.start;
}

bool overlap(uint32_t a_start, uint32_t a_end, uint32_t b_start, uint32_t b_end) {
  return a_start < b_end && b_start < a_end;
}

uint32_t word_at(const uint8_t* bytes) {
  uint32_t word;
  std::memcpy(&word, bytes, sizeof word);
  return word;
}

using BuyFunction = int (*)(uint8_t* buffer, uint32_t size);

/// The boot ROM's explicit buy from RAM, which may leave the flash out of
/// its fast XIP mode (it erases and programs): set it up again before
/// running from flash.
int __no_inline_not_in_flash_func(buy_in_ram)(BuyFunction buy, uint8_t* buffer, uint32_t size) {
  const int rc = buy(buffer, size);
  flash_start_xip();
  return rc;
}

}  // namespace

bool PicoUpdater::start() {
  boot_info_t info = {};
  if (!rom_get_boot_info(&info)) return false;
  on_trial_ = (info.tbyb_and_update_info & BOOT_TBYB_AND_UPDATE_FLAG_BUY_PENDING) != 0;
  // Started from partition A (0) or B (1) of the table partitions.json
  // makes: B is A's other half.
  if (info.partition != 0 && info.partition != 1) return false;
  {
    std::vector<uint32_t> work(kWorkArea / sizeof(uint32_t));
    if (rom_load_partition_table(reinterpret_cast<uint8_t*>(work.data()), kWorkArea, false) !=
        BOOTROM_OK) {
      return false;
    }
  }
  if (rom_get_b_partition(0) != 1) return false;
  Partition a;
  Partition b;
  if (!partition(0, a) || !partition(1, b)) return false;
  const uint32_t reserved = reserved_offset();
  const uint32_t reserved_end = reserved + kReservedSectors * kSectorSize;
  if (overlap(a.start, a.end, b.start, b.end) ||
      overlap(a.start, a.end, reserved, reserved_end) ||
      overlap(b.start, b.end, reserved, reserved_end)) {
    return false;
  }
  const Partition& target = info.partition == 0 ? b : a;
  target_start_ = target.start;
  target_end_ = target.end;
  // An image must fit the partition it runs from as well, for the next
  // update.
  max_size_ = std::min(a.end - a.start, b.end - b.start);
  ready_ = true;
  return true;
}

bool PicoUpdater::confirm() {
  if (!on_trial_) return true;
  const auto buy = reinterpret_cast<BuyFunction>(rom_func_lookup(ROM_FUNC_EXPLICIT_BUY));
  if (buy == nullptr) return false;
  // The sector holding the flag, read, erased and written again.
  std::vector<uint32_t> buffer(kSectorSize / sizeof(uint32_t));
  int rc;
  {
    FlashLock lock;
    watchdog_update();
    noInterrupts();
    rp2040.idleOtherCore();
    rc = buy_in_ram(buy, reinterpret_cast<uint8_t*>(buffer.data()), kSectorSize);
    rp2040.resumeOtherCore();
    interrupts();
  }
  if (rc == BOOTROM_OK) on_trial_ = false;
  return !on_trial_;
}

void PicoUpdater::restart_into_image() {
  if (activated_) {
    FlashLock lock;
    // The boot ROM prefers the partition that starts at this address, on
    // trial (its image is flagged try before you buy).
    rom_reboot(REBOOT2_FLAG_REBOOT_TYPE_FLASH_UPDATE | REBOOT2_FLAG_NO_RETURN_ON_SUCCESS, 10,
               XIP_BASE + target_start_, 0);
  }
  reboot();
}

bool PicoUpdater::begin(uint32_t size) {
  // While on trial the other partition holds the firmware that starts
  // again if this one fails: never overwrite it.
  if (!ready_ || on_trial_ || size == 0 || size > max_size_) return false;
  abort();
  size_ = size;
  head_.assign(kSectorSize, 0xFF);
  erased_.assign((size + kSectorSize - 1) / kSectorSize, false);
  {
    // At once: no old image stays startable under a new one's sectors.
    FlashLock lock;
    flash_erase(target_start_);
  }
  erased_[0] = true;
  open_ = true;
  return true;
}

bool PicoUpdater::write(uint32_t offset, const uint8_t* data, std::size_t size) {
  if (!open_ || offset > size_ || size > size_ - offset) return false;
  while (size > 0) {
    std::size_t n;
    if (offset < kSectorSize) {
      n = std::min<std::size_t>(size, kSectorSize - offset);
      std::memcpy(head_.data() + offset, data, n);
    } else {
      const uint32_t page = offset & ~(kPageSize - 1);
      n = std::min<std::size_t>(size, page + kPageSize - offset);
      // Erased bytes (FF) leave what the page holds besides as it is.
      uint8_t bytes[kPageSize];
      std::memset(bytes, 0xFF, sizeof bytes);
      std::memcpy(bytes + (offset - page), data, n);
      const uint32_t sector = offset / kSectorSize;
      {
        FlashLock lock;
        if (!erased_[sector]) {
          flash_erase(target_start_ + sector * kSectorSize);
          erased_[sector] = true;
        }
        flash_program(target_start_ + page, bytes, kPageSize);
      }
      uint8_t back[kPageSize];
      flash_read(target_start_ + offset, back, n);
      if (std::memcmp(back, data, n) != 0) return false;
    }
    offset += static_cast<uint32_t>(n);
    data += n;
    size -= n;
  }
  return true;
}

bool PicoUpdater::read(uint32_t offset, uint8_t* data, std::size_t size) {
  if (!open_ || offset > size_ || size > size_ - offset) return false;
  if (offset < kSectorSize) {
    const std::size_t n = std::min<std::size_t>(size, kSectorSize - offset);
    std::memcpy(data, head_.data() + offset, n);
    offset += static_cast<uint32_t>(n);
    data += n;
    size -= n;
  }
  if (size > 0) flash_read(target_start_ + offset, data, size);
  return true;
}

void PicoUpdater::abort() {
  // The partition's first sector is erased and stays so: nothing there
  // starts.
  open_ = false;
  activated_ = false;
  size_ = 0;
  head_.clear();
  head_.shrink_to_fit();
  erased_.clear();
  erased_.shrink_to_fit();
}

bool PicoUpdater::check_header() const {
  // The boot ROM takes the first block in the first 4 KB: its IMAGE_DEF
  // must say an Arm executable for the RP2350, flagged try before you buy.
  const uint8_t* bytes = head_.data();
  const uint32_t limit = std::min<uint32_t>(kSectorSize, size_);
  for (uint32_t at = 0; at + 12 <= limit; at += 4) {
    if (word_at(bytes + at) != PICOBIN_BLOCK_MARKER_START) continue;
    uint32_t item = at + 4;
    bool typed = false;
    uint32_t flags = 0;
    while (item + 12 <= limit) {
      const uint32_t header = word_at(bytes + item);
      const uint32_t type = header & 0xFF;
      if (type == PICOBIN_BLOCK_ITEM_2BS_LAST) {
        if (word_at(bytes + item + 8) != PICOBIN_BLOCK_MARKER_END) return false;
        break;
      }
      const uint32_t words = (type & 0x80) != 0 ? (header >> 8) & 0xFFFF : (header >> 8) & 0xFF;
      if (words == 0) return false;
      if (type == PICOBIN_BLOCK_ITEM_1BS_IMAGE_TYPE && words == 1) {
        typed = true;
        flags = header >> 16;
      }
      item += words * 4;
    }
    if (!typed) return false;
    return (flags & PICOBIN_IMAGE_TYPE_IMAGE_TYPE_BITS) ==
               (PICOBIN_IMAGE_TYPE_IMAGE_TYPE_EXE << PICOBIN_IMAGE_TYPE_IMAGE_TYPE_LSB) &&
           (flags & PICOBIN_IMAGE_TYPE_EXE_CPU_BITS) ==
               (PICOBIN_IMAGE_TYPE_EXE_CPU_ARM << PICOBIN_IMAGE_TYPE_EXE_CPU_LSB) &&
           (flags & PICOBIN_IMAGE_TYPE_EXE_CHIP_BITS) ==
               (PICOBIN_IMAGE_TYPE_EXE_CHIP_RP2350 << PICOBIN_IMAGE_TYPE_EXE_CHIP_LSB) &&
           (flags & PICOBIN_IMAGE_TYPE_EXE_TBYB_BITS) != 0;
  }
  return false;
}

bool PicoUpdater::check_board() {
  // Through a volatile pointer, so the compiler compares with the mark in
  // memory instead of copying its bytes into the code, where the search
  // would find them.
  const ImageMark* volatile own = &kImageMark;
  const ImageMark mark = *own;
  // The mark is word-aligned; pieces overlap by a mark's size.
  constexpr uint32_t kPiece = 1024;
  uint8_t piece[kPiece + sizeof(ImageMark)];
  for (uint32_t at = 0; at < size_; at += kPiece) {
    watchdog_update();
    const uint32_t n = std::min<uint32_t>(sizeof piece, size_ - at);
    if (!read(at, piece, n)) return false;
    for (uint32_t i = 0; i + sizeof(ImageMark) <= n && i < kPiece; i += 4) {
      if (std::memcmp(piece + i, mark.magic, sizeof mark.magic) == 0 &&
          std::memcmp(piece + i + sizeof mark.magic, mark.board, sizeof mark.board) == 0) {
        return true;
      }
    }
  }
  return false;
}

bool PicoUpdater::activate() {
  if (!open_ || size_ < kSectorSize || !check_header() || !check_board()) return false;
  {
    FlashLock lock;
    flash_erase(target_start_);
    for (uint32_t page = 0; page < kSectorSize; page += kPageSize) {
      flash_program(target_start_ + page, head_.data() + page, kPageSize);
    }
  }
  uint8_t back[kPageSize];
  for (uint32_t page = 0; page < kSectorSize; page += kPageSize) {
    flash_read(target_start_ + page, back, kPageSize);
    if (std::memcmp(back, head_.data() + page, kPageSize) != 0) return false;
  }
  activated_ = true;
  return true;
}

}  // namespace osc
