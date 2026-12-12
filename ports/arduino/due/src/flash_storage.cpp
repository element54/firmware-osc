// SPDX-License-Identifier: GPL-3.0-or-later

#include "flash_storage.hpp"

#include <cstring>

#include "eefc.hpp"

namespace osc {

namespace {

constexpr int kBank = 1;
constexpr uint32_t kFirstPage = eefc::kBankPages - DueFlash::kPages;

}  // namespace

std::size_t DueFlash::page_size() const {
  return eefc::kPageSize;
}

void DueFlash::read(uint32_t page, std::size_t offset, void* out, std::size_t size) {
  std::memcpy(out, eefc::page_address(kBank, kFirstPage + page) + offset, size);
}

/// With interrupts off for the few milliseconds it takes: the update build
/// may run from this very bank, and interrupt handlers live in flash. Input
/// edges meanwhile are taken late.
bool DueFlash::write(uint32_t page, const uint8_t* data) {
  if (page >= kPages) return false;
  return eefc::write_page(kBank, kFirstPage + page, data, true);
}

}  // namespace osc
