// SPDX-License-Identifier: GPL-3.0-or-later

#include "flash_storage.hpp"

#include <cstring>

// Last: it defines min and max as macros, which the standard headers trip
// over.
#include <Arduino.h>
#undef min
#undef max

namespace osc {

namespace {

static_assert(eefc::kPageSize == IFLASH1_PAGE_SIZE && eefc::kBankPages == IFLASH1_NB_OF_PAGES,
              "eefc.hpp's flash geometry is the SAM3X8E's");

constexpr uint32_t kPageSize = eefc::kPageSize;
constexpr uint32_t kWordsPerPage = kPageSize / 4;
/// The firmware is far smaller than the first bank.
constexpr uint32_t kFirstPage = eefc::kBankPages - DueFlash::kPages;

uint32_t* page_address(uint32_t page) {
  return reinterpret_cast<uint32_t*>(IFLASH1_ADDR + (kFirstPage + page) * kPageSize);
}

}  // namespace

std::size_t DueFlash::page_size() const {
  return kPageSize;
}

void DueFlash::read(uint32_t page, std::size_t offset, void* out, std::size_t size) {
  std::memcpy(out, reinterpret_cast<const uint8_t*>(page_address(page)) + offset, size);
}

/// With interrupts off for the few milliseconds it takes, since the IAP
/// function runs from ROM and an interrupt handler from flash; input edges
/// meanwhile are taken late. The same in the update build, which may run
/// from this very bank: the ROM fetches from neither bank.
bool DueFlash::write(uint32_t page, const uint8_t* data) {
  uint32_t words[kWordsPerPage];
  std::memcpy(words, data, kPageSize);
  noInterrupts();
  // Writing to the page's addresses fills the flash's latch buffer.
  volatile uint32_t* latch = page_address(page);
  for (uint32_t i = 0; i < kWordsPerPage; ++i) latch[i] = words[i];
  const uint32_t status = efc_perform_command(EFC1, EFC_FCMD_EWP, kFirstPage + page);
  interrupts();
  return status == 0;
}

}  // namespace osc
