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

#include <btstack.h>
#include <pico/btstack_flash_bank.h>

namespace {

constexpr uint32_t kFirstSector = 5;
constexpr uint32_t kBankSize = osc::kSectorSize;

static_assert(kFirstSector + 2 <= osc::kReservedSectors, "the reserved area has eight sectors");

/// The bank's flash offset.
uint32_t bank_offset(int bank) {
  return osc::reserved_offset() + (kFirstSector + static_cast<uint32_t>(bank)) * kBankSize;
}

bool valid(int bank, uint32_t offset, uint32_t size) {
  return bank >= 0 && bank <= 1 && offset <= kBankSize && size <= kBankSize - offset;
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
  osc::flash_erase(bank_offset(bank));
}

void read(void*, int bank, uint32_t offset, uint8_t* buffer, uint32_t size) {
  if (!valid(bank, offset, size)) return;
  osc::flash_read(bank_offset(bank) + offset, buffer, size);
}

void write(void*, int bank, uint32_t offset, const uint8_t* data, uint32_t size) {
  if (!valid(bank, offset, size) || size == 0) return;
  // Flash is programmed in whole pages: what the page holds besides stays.
  const uint32_t first = offset / osc::kPageSize;
  const uint32_t last = (offset + size - 1) / osc::kPageSize;
  osc::FlashLock lock;
  for (uint32_t page = first; page <= last; ++page) {
    uint8_t bytes[osc::kPageSize];
    const uint32_t start = page * osc::kPageSize;
    osc::flash_read(bank_offset(bank) + start, bytes, osc::kPageSize);
    const uint32_t from = offset > start ? offset - start : 0;
    const uint32_t to = offset + size < start + osc::kPageSize ? offset + size - start
                                                               : osc::kPageSize;
    std::memcpy(bytes + from, data + (start + from - offset), to - from);
    osc::flash_program(bank_offset(bank) + start, bytes, osc::kPageSize);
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
