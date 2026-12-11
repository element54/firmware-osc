// SPDX-License-Identifier: GPL-3.0-or-later
//
// What survives a restart, in pages of raw flash, power cuts included.

#include <cstring>
#include <string>
#include <vector>

#include "check.hpp"
#include "osrp/paged_storage.hpp"

namespace {

/// Flash in memory that can lose its power: after `writes_left` pages
/// more, nothing is written any more; the page being written when the
/// power goes is torn, its first half new, the rest erased.
class RamFlash : public osrp::Flash {
 public:
  static constexpr std::size_t kPageSize = 64;

  explicit RamFlash(uint32_t pages) : bytes_(pages * kPageSize, 0xFF) {}

  std::size_t page_size() const override { return kPageSize; }
  uint32_t pages() const override { return static_cast<uint32_t>(bytes_.size() / kPageSize); }
  void read(uint32_t page, std::size_t offset, void* out, std::size_t size) override {
    std::memcpy(out, &bytes_[page * kPageSize + offset], size);
  }
  bool write(uint32_t page, const uint8_t* data) override {
    ++written;
    uint8_t* to = &bytes_[page * kPageSize];
    if (writes_left == 0) return false;
    if (--writes_left == 0 && torn) {
      std::memset(to, 0xFF, kPageSize);
      std::memcpy(to, data, kPageSize / 2);
      return false;
    }
    std::memcpy(to, data, kPageSize);
    return true;
  }

  uint8_t& byte(uint32_t page, std::size_t offset) { return bytes_[page * kPageSize + offset]; }

  /// Pages written (or tried) so far.
  int written = 0;
  int writes_left = 1 << 30;
  bool torn = false;

 private:
  std::vector<uint8_t> bytes_;
};

/// "name" in page 0, "cfg" in pages 1 to 4.
struct Bench {
  RamFlash flash{5};
  osrp::PagedStorage storage{flash, {{"name", 1}, {"cfg", 4}}};

  std::string loaded(const char* key) {
    std::string value;
    return storage.load(key, value) ? value : "(none)";
  }
};

std::string text(std::size_t size, char first) {
  std::string value;
  for (std::size_t i = 0; i < size; ++i) value += static_cast<char>(first + i % 26);
  return value;
}

}  // namespace

TEST(paged_storage_keeps_what_was_saved) {
  Bench bench;
  CHECK_EQ(bench.loaded("name"), std::string("(none)"));
  CHECK(bench.storage.save("name", "Lane 1"));
  const std::string long_config = text(200, 'a');
  CHECK(bench.storage.save("cfg", long_config));
  CHECK_EQ(bench.loaded("name"), std::string("Lane 1"));
  CHECK_EQ(bench.loaded("cfg"), long_config);
  // Shorter over longer.
  CHECK(bench.storage.save("cfg", "IN 4"));
  CHECK_EQ(bench.loaded("cfg"), std::string("IN 4"));
  CHECK(bench.storage.save("name", ""));
  CHECK_EQ(bench.loaded("name"), std::string(""));
}

TEST(paged_storage_refuses_unknown_keys_and_too_much) {
  Bench bench;
  CHECK(!bench.storage.save("other", "x"));
  CHECK_EQ(bench.loaded("other"), std::string("(none)"));
  CHECK(!bench.storage.erase("other"));
  // One page holds the header and 52 bytes.
  CHECK(bench.storage.save("name", text(52, 'a')));
  CHECK(!bench.storage.save("name", text(53, 'b')));
  CHECK_EQ(bench.loaded("name"), text(52, 'a'));
  CHECK(bench.storage.save("cfg", text(4 * 64 - 12, 'c')));
}

TEST(paged_storage_erases) {
  Bench bench;
  CHECK(bench.storage.erase("cfg"));
  const int before = bench.flash.written;
  CHECK(bench.storage.erase("cfg"));
  // Nothing stored, nothing written.
  CHECK_EQ(bench.flash.written, before);
  bench.storage.save("cfg", text(100, 'a'));
  bench.storage.save("name", "Lane 1");
  CHECK(bench.storage.erase("cfg"));
  CHECK_EQ(bench.loaded("cfg"), std::string("(none)"));
  CHECK_EQ(bench.loaded("name"), std::string("Lane 1"));
}

TEST(paged_storage_never_loads_a_value_half_written) {
  // A power cut before the first page, which holds the header, is written
  // last: the old header over new data fails its check.
  Bench bench;
  bench.storage.save("cfg", text(150, 'a'));
  bench.flash.writes_left = 2;
  CHECK(!bench.storage.save("cfg", text(150, 'n')));
  CHECK_EQ(bench.loaded("cfg"), std::string("(none)"));

  // One page torn while it is written.
  Bench torn;
  torn.storage.save("name", "Old");
  torn.flash.writes_left = 1;
  torn.flash.torn = true;
  CHECK(!torn.storage.save("name", text(40, 'n')));
  CHECK_EQ(torn.loaded("name"), std::string("(none)"));

  // A value of one page is all old or all new.
  Bench cut;
  cut.storage.save("name", "Old");
  cut.flash.writes_left = 0;
  CHECK(!cut.storage.save("name", "New"));
  CHECK_EQ(cut.loaded("name"), std::string("Old"));
}

TEST(paged_storage_refuses_a_spoilt_value) {
  Bench bench;
  bench.storage.save("cfg", text(100, 'a'));
  bench.flash.byte(2, 7) ^= 0x01;
  CHECK_EQ(bench.loaded("cfg"), std::string("(none)"));
  // A header claiming more than the region holds.
  Bench big;
  big.storage.save("name", "Lane 1");
  big.flash.byte(0, 5) = 0x10;
  CHECK_EQ(big.loaded("name"), std::string("(none)"));
}

TEST(paged_storage_ignores_regions_past_the_flash) {
  RamFlash flash(2);
  osrp::PagedStorage storage(flash, {{"name", 1}, {"cfg", 4}});
  CHECK(storage.save("name", "Lane 1"));
  CHECK(!storage.save("cfg", "IN 4"));
  std::string value;
  CHECK(!storage.load("cfg", value));
}

TEST(paged_storage_checks_with_the_usual_crc32) {
  CHECK_EQ(osrp::crc32("123456789", 9), 0xCBF43926u);
}
