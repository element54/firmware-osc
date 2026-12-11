// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where BTstack keeps its bonds (its TLV store, two banks of one sector).
// Arduino-Pico puts them in an 8 KB array inside the program image, so
// every firmware flashed would forget them (and the UF2 file carries its
// zeros). This takes the place of its `pico_flash_bank_instance` and puts
// them in sectors 5 and 6 of the reserved area instead (the layout is in
// ../flash_storage.hpp), which flashing leaves alone like the rest of what
// survives a restart.
//
// BTstack writes from the CYW43 interrupt on core 0, holding the CYW43
// lock; the FlashLock it takes here is the one every other flash write and
// the BOOTSEL button take, so the two cores never wait for each other with
// interrupts off.

#include <cstdint>
#include <cstring>

#include "../flash_storage.hpp"
#include "ble.hpp"

#include <Arduino.h>
#include <btstack.h>
#include <hardware/flash.h>
#include <hardware/watchdog.h>
#include <pico/btstack_flash_bank.h>

extern "C" uint8_t _FS_start;
extern "C" uint8_t _FS_end;

namespace {

constexpr uint32_t kFirstSector = 5;
constexpr uint32_t kBankSize = FLASH_SECTOR_SIZE;

static_assert(kFirstSector + 2 <= 8, "the reserved area (32 KB) has eight sectors");

/// As a number: the linker's symbols are no arrays the compiler could
/// check bounds against.
uintptr_t bank_address(int bank) {
  return reinterpret_cast<uintptr_t>(&_FS_start) +
         (kFirstSector + static_cast<uint32_t>(bank)) * kBankSize;
}

const uint8_t* at(uintptr_t address) {
  return reinterpret_cast<const uint8_t*>(address);
}

uint32_t bank_offset(int bank) {
  return static_cast<uint32_t>(bank_address(bank) - XIP_BASE);
}

bool valid(int bank, uint32_t offset, uint32_t size) {
  return bank >= 0 && bank <= 1 && offset <= kBankSize && size <= kBankSize - offset &&
         bank_address(bank) + kBankSize <= reinterpret_cast<uintptr_t>(&_FS_end);
}

uint32_t get_size(void*) {
  return kBankSize;
}

uint32_t get_alignment(void*) {
  return 1;
}

void erase(void*, int bank) {
  if (!valid(bank, 0, kBankSize)) return;
  osc::FlashLock lock;
  watchdog_update();
  noInterrupts();
  rp2040.idleOtherCore();
  flash_range_erase(bank_offset(bank), kBankSize);
  rp2040.resumeOtherCore();
  interrupts();
}

void read(void*, int bank, uint32_t offset, uint8_t* buffer, uint32_t size) {
  if (!valid(bank, offset, size)) return;
  std::memcpy(buffer, at(bank_address(bank) + offset), size);
}

void write(void*, int bank, uint32_t offset, const uint8_t* data, uint32_t size) {
  if (!valid(bank, offset, size) || size == 0) return;
  // Flash is programmed in whole pages: what the page holds besides stays.
  const uint32_t first = offset / FLASH_PAGE_SIZE;
  const uint32_t last = (offset + size - 1) / FLASH_PAGE_SIZE;
  osc::FlashLock lock;
  for (uint32_t page = first; page <= last; ++page) {
    uint8_t bytes[FLASH_PAGE_SIZE];
    const uint32_t start = page * FLASH_PAGE_SIZE;
    std::memcpy(bytes, at(bank_address(bank) + start), FLASH_PAGE_SIZE);
    const uint32_t from = offset > start ? offset - start : 0;
    const uint32_t to = offset + size < start + FLASH_PAGE_SIZE ? offset + size - start
                                                                : FLASH_PAGE_SIZE;
    std::memcpy(bytes + from, data + (start + from - offset), to - from);
    noInterrupts();
    rp2040.idleOtherCore();
    flash_range_program(bank_offset(bank) + start, bytes, FLASH_PAGE_SIZE);
    rp2040.resumeOtherCore();
    interrupts();
  }
}

const hal_flash_bank_t bonds = {get_size, get_alignment, erase, read, write};

}  // namespace

void osc::erase_bonds() {
  erase(nullptr, 0);
  erase(nullptr, 1);
}

extern "C" const hal_flash_bank_t* pico_flash_bank_instance(void) {
  return &bonds;
}
