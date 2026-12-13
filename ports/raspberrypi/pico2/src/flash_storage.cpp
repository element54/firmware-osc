// SPDX-License-Identifier: GPL-3.0-or-later

#include "flash_storage.hpp"

#include <cstring>

#include <Arduino.h>
#include <hardware/flash.h>
#include <hardware/regs/addressmap.h>
#include <hardware/watchdog.h>
#include <pico/mutex.h>
#if OSC_RADIO
#include <pico/cyw43_arch.h>
#endif

// Arduino-Pico's EEPROM sector, the last of the flash, from its linker
// script; the reserved area lies before it.
extern "C" uint8_t _EEPROM_start;

namespace osc {

namespace {

static_assert(kSectorSize == FLASH_SECTOR_SIZE && kPageSize == FLASH_PAGE_SIZE,
              "the Pico SDK's flash geometry");

auto_init_mutex(flash_mutex);

}  // namespace

uint32_t reserved_offset() {
  const auto eeprom = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&_EEPROM_start) - XIP_BASE);
  return eeprom - kReservedSectors * kSectorSize;
}

void flash_read(uint32_t offset, void* out, std::size_t size) {
  std::memcpy(out, reinterpret_cast<const void*>(XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE + offset),
              size);
}

void flash_erase(uint32_t offset) {
  watchdog_update();
  noInterrupts();
  rp2040.idleOtherCore();
  flash_range_erase(offset, kSectorSize);
  rp2040.resumeOtherCore();
  interrupts();
}

void flash_program(uint32_t offset, const uint8_t* data, std::size_t size) {
  watchdog_update();
  noInterrupts();
  rp2040.idleOtherCore();
  flash_range_program(offset, data, size);
  rp2040.resumeOtherCore();
  interrupts();
}

FlashLock::FlashLock() {
#if OSC_RADIO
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
#if OSC_RADIO
  if (stack_locked_) async_context_release_lock(cyw43_arch_async_context());
#endif
}

PicoFlash::PicoFlash(uint32_t first, uint32_t count) : first_(first), count_(0) {
  if (first < kReservedSectors) {
    count_ = count < kReservedSectors - first ? count : kReservedSectors - first;
  }
}

std::size_t PicoFlash::page_size() const {
  return kSectorSize;
}

void PicoFlash::read(uint32_t page, std::size_t offset, void* out, std::size_t size) {
  flash_read(reserved_offset() + (first_ + page) * kSectorSize + offset, out, size);
}

bool PicoFlash::write(uint32_t page, const uint8_t* data) {
  if (page >= count_) return false;
  const uint32_t offset = reserved_offset() + (first_ + page) * kSectorSize;
  {
    FlashLock lock;
    flash_erase(offset);
    flash_program(offset, data, kSectorSize);
  }
  uint8_t back[kPageSize];
  for (uint32_t at = 0; at < kSectorSize; at += kPageSize) {
    flash_read(offset + at, back, kPageSize);
    if (std::memcmp(back, data + at, kPageSize) != 0) return false;
  }
  return true;
}

}  // namespace osc
