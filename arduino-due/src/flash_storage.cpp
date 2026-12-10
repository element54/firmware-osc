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

constexpr uint32_t kPageSize = IFLASH1_PAGE_SIZE;
constexpr uint32_t kWordsPerPage = kPageSize / 4;
/// "OSC1": a value is stored.
constexpr uint32_t kMagic = 0x3143534F;

struct Header {
  uint32_t magic;
  uint32_t length;
  uint32_t crc;
};

/// Where a key lives: pages of the second bank, counted from its start.
/// The last 32 of its 1024 pages; the firmware is far smaller than the
/// first bank.
struct Region {
  const char* key;
  uint32_t first_page;
  uint32_t pages;
};

constexpr uint32_t kFirstPage = IFLASH1_NB_OF_PAGES - 32;
constexpr Region kRegions[] = {
    {"name", kFirstPage, 1},
    {"cfg", kFirstPage + 1, 31},
};

const Region* region_of(std::string_view key) {
  for (const Region& region : kRegions) {
    if (key == region.key) return &region;
  }
  return nullptr;
}

uint32_t* page_address(uint32_t page) {
  return reinterpret_cast<uint32_t*>(IFLASH1_ADDR + page * kPageSize);
}

uint32_t crc32(const uint8_t* data, std::size_t size) {
  uint32_t crc = 0xFFFFFFFF;
  for (std::size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320 & (0u - (crc & 1)));
  }
  return ~crc;
}

/// Erases page `page` of the second bank and writes `words` to it. With
/// interrupts off for the few milliseconds it takes, since the IAP
/// function runs from ROM and an interrupt handler from flash; input edges
/// meanwhile are taken late.
bool write_page(uint32_t page, const uint32_t (&words)[kWordsPerPage]) {
  noInterrupts();
  // Writing to the page's addresses fills the flash's latch buffer.
  volatile uint32_t* latch = page_address(page);
  for (uint32_t i = 0; i < kWordsPerPage; ++i) latch[i] = words[i];
  const uint32_t status = efc_perform_command(EFC1, EFC_FCMD_EWP, page);
  interrupts();
  return status == 0;
}

}  // namespace

bool FlashStorage::save(std::string_view key, std::string_view value) {
  const Region* region = region_of(key);
  if (region == nullptr) return false;
  const std::size_t total = sizeof(Header) + value.size();
  if (total > region->pages * kPageSize) return false;
  const Header header{kMagic, static_cast<uint32_t>(value.size()),
                      crc32(reinterpret_cast<const uint8_t*>(value.data()), value.size())};
  // The first page, with the header, comes last. A power cut before it
  // leaves the old header over new data, and one while it is written a
  // broken page: the CRC refuses both, and the host configures again.
  const uint32_t pages = static_cast<uint32_t>((total + kPageSize - 1) / kPageSize);
  for (uint32_t n = pages; n-- > 0;) {
    uint32_t words[kWordsPerPage];
    std::memset(words, 0xFF, sizeof words);
    auto* bytes = reinterpret_cast<uint8_t*>(words);
    const std::size_t from = n * kPageSize;
    for (std::size_t i = 0; i < kPageSize; ++i) {
      const std::size_t at = from + i;
      if (at < sizeof header) {
        bytes[i] = reinterpret_cast<const uint8_t*>(&header)[at];
      } else if (at - sizeof header < value.size()) {
        bytes[i] = static_cast<uint8_t>(value[at - sizeof header]);
      }
    }
    if (!write_page(region->first_page + n, words)) return false;
  }
  std::string check;
  return load(key, check) && check == value;
}

bool FlashStorage::load(std::string_view key, std::string& value) {
  const Region* region = region_of(key);
  if (region == nullptr) return false;
  const auto* base = reinterpret_cast<const uint8_t*>(page_address(region->first_page));
  Header header;
  std::memcpy(&header, base, sizeof header);
  if (header.magic != kMagic) return false;
  if (header.length > region->pages * kPageSize - sizeof header) return false;
  const uint8_t* data = base + sizeof header;
  if (crc32(data, header.length) != header.crc) return false;
  value.assign(reinterpret_cast<const char*>(data), header.length);
  return true;
}

bool FlashStorage::erase(std::string_view key) {
  const Region* region = region_of(key);
  if (region == nullptr) return false;
  if (page_address(region->first_page)[0] != kMagic) return true;
  uint32_t words[kWordsPerPage];
  std::memset(words, 0xFF, sizeof words);
  return write_page(region->first_page, words);
}

}  // namespace osc
