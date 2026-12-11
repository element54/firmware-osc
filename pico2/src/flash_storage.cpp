// SPDX-License-Identifier: GPL-3.0-or-later

#include "flash_storage.hpp"

#include <cstring>

#include <Arduino.h>
#include <hardware/flash.h>
#include <hardware/watchdog.h>
#include <pico/mutex.h>
#if OSC_BLE
#include <pico/cyw43_arch.h>
#endif

// The reserved area, from the Arduino-Pico linker script.
extern "C" uint8_t _FS_start;
extern "C" uint8_t _FS_end;

namespace osc {

namespace {

constexpr uint32_t kSectorSize = FLASH_SECTOR_SIZE;

auto_init_mutex(flash_mutex);

uint32_t reserved_sectors() {
  return static_cast<uint32_t>(&_FS_end - &_FS_start) / kSectorSize;
}

}  // namespace

FlashLock::FlashLock() {
#if OSC_BLE
  async_context_t* stack = cyw43_arch_async_context();
  if (get_core_num() == 0 && stack != nullptr) {
    async_context_acquire_lock_blocking(stack);
    stack_locked_ = true;
  }
#endif
  mutex_enter_blocking(&flash_mutex);
}

FlashLock::~FlashLock() {
  mutex_exit(&flash_mutex);
#if OSC_BLE
  if (stack_locked_) async_context_release_lock(cyw43_arch_async_context());
#endif
}

PicoFlash::PicoFlash(uint32_t first, uint32_t count) : first_(first), count_(0) {
  const uint32_t sectors = reserved_sectors();
  if (first < sectors) count_ = count < sectors - first ? count : sectors - first;
}

std::size_t PicoFlash::page_size() const {
  return kSectorSize;
}

void PicoFlash::read(uint32_t page, std::size_t offset, void* out, std::size_t size) {
  std::memcpy(out, &_FS_start + (first_ + page) * kSectorSize + offset, size);
}

bool PicoFlash::write(uint32_t page, const uint8_t* data) {
  if (page >= count_) return false;
  const uint8_t* address = &_FS_start + (first_ + page) * kSectorSize;
  const auto offset = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(address) - XIP_BASE);
  {
    FlashLock lock;
    // An erase takes up to a few hundred milliseconds.
    watchdog_update();
    noInterrupts();
    rp2040.idleOtherCore();
    flash_range_erase(offset, kSectorSize);
    flash_range_program(offset, data, kSectorSize);
    rp2040.resumeOtherCore();
    interrupts();
  }
  return std::memcmp(address, data, kSectorSize) == 0;
}

}  // namespace osc
