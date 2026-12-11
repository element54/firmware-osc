// SPDX-License-Identifier: GPL-3.0-or-later
//
// `Storage` in pages of raw flash, for boards without a file system or
// key-value store of their own (the Arduino Due; a Raspberry Pi Pico 2).
// Each key has a region of whole pages; a value is a header (magic,
// length, CRC-32) followed by its bytes. The first page, with the header,
// is written last: a power cut leaves either the old value or one that
// fails its check, never a wrong one, and the host configures again.

#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "osrp/device.hpp"

namespace osrp {

/// The pages a board gives `PagedStorage`, numbered from 0.
class Flash {
 public:
  virtual ~Flash() = default;
  /// The size of a page, the unit erased and written at once.
  virtual std::size_t page_size() const = 0;
  virtual uint32_t pages() const = 0;
  virtual void read(uint32_t page, std::size_t offset, void* out, std::size_t size) = 0;
  /// Erases `page` and writes `page_size()` bytes of `data` to it.
  virtual bool write(uint32_t page, const uint8_t* data) = 0;
};

class PagedStorage : public Storage {
 public:
  struct Region {
    const char* key;
    uint32_t pages;
  };

  /// The regions follow one another from page 0; a region past the end of
  /// `flash` takes nothing.
  PagedStorage(Flash& flash, std::initializer_list<Region> regions);

  bool save(std::string_view key, std::string_view value) override;
  bool load(std::string_view key, std::string& value) override;
  bool erase(std::string_view key) override;

 private:
  struct Place {
    const char* key;
    uint32_t first_page;
    uint32_t pages;
  };

  const Place* place_of(std::string_view key) const;

  Flash& flash_;
  std::vector<Place> places_;
};

/// CRC-32 (IEEE 802.3) over `size` bytes.
uint32_t crc32(const void* data, std::size_t size, uint32_t crc = 0);

}  // namespace osrp
