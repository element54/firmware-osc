// SPDX-License-Identifier: GPL-3.0-or-later

#include "osrp/paged_storage.hpp"

#include <algorithm>
#include <cstring>

namespace osrp {

namespace {

/// "OSC1" in little-endian: a value is stored.
constexpr uint32_t kMagic = 0x3143534F;

struct Header {
  uint32_t magic;
  uint32_t length;
  uint32_t crc;
};

}  // namespace

uint32_t crc32(const void* data, std::size_t size, uint32_t crc) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  crc = ~crc;
  for (std::size_t i = 0; i < size; ++i) {
    crc ^= bytes[i];
    for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320 & (0u - (crc & 1)));
  }
  return ~crc;
}

PagedStorage::PagedStorage(Flash& flash, std::initializer_list<Region> regions) : flash_(flash) {
  uint32_t next = 0;
  for (const Region& region : regions) {
    if (next + region.pages > flash_.pages()) break;
    places_.push_back({region.key, next, region.pages});
    next += region.pages;
  }
}

const PagedStorage::Place* PagedStorage::place_of(std::string_view key) const {
  for (const Place& place : places_) {
    if (key == place.key) return &place;
  }
  return nullptr;
}

bool PagedStorage::save(std::string_view key, std::string_view value) {
  const Place* place = place_of(key);
  if (place == nullptr) return false;
  const std::size_t page_size = flash_.page_size();
  const std::size_t total = sizeof(Header) + value.size();
  if (total > place->pages * page_size) return false;
  const Header header{kMagic, static_cast<uint32_t>(value.size()),
                      crc32(value.data(), value.size())};
  std::vector<uint8_t> bytes(page_size);
  const uint32_t pages = static_cast<uint32_t>((total + page_size - 1) / page_size);
  for (uint32_t n = pages; n-- > 0;) {
    std::memset(bytes.data(), 0xFF, page_size);
    for (std::size_t i = 0; i < page_size; ++i) {
      const std::size_t at = n * page_size + i;
      if (at < sizeof header) {
        bytes[i] = reinterpret_cast<const uint8_t*>(&header)[at];
      } else if (at - sizeof header < value.size()) {
        bytes[i] = static_cast<uint8_t>(value[at - sizeof header]);
      }
    }
    if (!flash_.write(place->first_page + n, bytes.data())) return false;
  }
  std::string check;
  return load(key, check) && check == value;
}

bool PagedStorage::load(std::string_view key, std::string& value) {
  const Place* place = place_of(key);
  if (place == nullptr) return false;
  const std::size_t page_size = flash_.page_size();
  Header header;
  flash_.read(place->first_page, 0, &header, sizeof header);
  if (header.magic != kMagic) return false;
  if (header.length > place->pages * page_size - sizeof header) return false;
  std::string data(header.length, '\0');
  for (std::size_t done = 0; done < header.length;) {
    const std::size_t at = sizeof header + done;
    const std::size_t n = std::min<std::size_t>(header.length - done, page_size - at % page_size);
    flash_.read(place->first_page + static_cast<uint32_t>(at / page_size), at % page_size,
                &data[done], n);
    done += n;
  }
  if (crc32(data.data(), data.size()) != header.crc) return false;
  value = std::move(data);
  return true;
}

bool PagedStorage::erase(std::string_view key) {
  const Place* place = place_of(key);
  if (place == nullptr) return false;
  uint32_t magic = 0;
  flash_.read(place->first_page, 0, &magic, sizeof magic);
  if (magic != kMagic) return true;
  std::vector<uint8_t> erased(flash_.page_size(), 0xFF);
  return flash_.write(place->first_page, erased.data());
}

}  // namespace osrp
