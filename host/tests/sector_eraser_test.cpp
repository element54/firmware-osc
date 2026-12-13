// SPDX-License-Identifier: GPL-3.0-or-later
//
// osc::SectorEraser: each flash sector of an image erased once, when the
// first write reaches it.

#include <functional>
#include <vector>

#include "check.hpp"
#include "osc/sector_eraser.hpp"

namespace {

/// Erases into `erased`, failing for sector `broken`.
struct Flash {
  std::vector<uint32_t> erased;
  uint32_t broken = 0xFFFFFFFF;

  bool operator()(uint32_t sector) {
    if (sector == broken) return false;
    erased.push_back(sector);
    return true;
  }
};

}  // namespace

TEST(sector_eraser_erases_each_sector_once_when_reached) {
  osc::SectorEraser eraser(4096);
  eraser.begin(3 * 4096 + 10);
  Flash flash;
  CHECK(eraser.prepare(4096 + 100, 160, std::ref(flash)));
  CHECK(eraser.prepare(4096 + 260, 160, std::ref(flash)));
  CHECK(eraser.prepare(0, 1, std::ref(flash)));
  CHECK(eraser.prepare(3 * 4096, 10, std::ref(flash)));
  CHECK((flash.erased == std::vector<uint32_t>{1, 0, 3}));
}

TEST(sector_eraser_erases_both_sectors_a_write_crosses) {
  osc::SectorEraser eraser(4096);
  eraser.begin(4 * 4096);
  Flash flash;
  CHECK(eraser.prepare(2 * 4096 - 80, 160, std::ref(flash)));
  CHECK((flash.erased == std::vector<uint32_t>{1, 2}));
  CHECK(eraser.prepare(2 * 4096 - 16, 32, std::ref(flash)));
  CHECK_EQ(flash.erased.size(), 2u);
}

TEST(sector_eraser_refuses_writes_beyond_the_image) {
  osc::SectorEraser eraser(4096);
  eraser.begin(4096 + 100);
  Flash flash;
  CHECK(!eraser.prepare(4096 + 50, 51, std::ref(flash)));
  CHECK(!eraser.prepare(0xFFFFFFF0u, 32, std::ref(flash)));
  CHECK(eraser.prepare(4096 + 50, 50, std::ref(flash)));
  CHECK(eraser.prepare(10, 0, std::ref(flash)));
  CHECK((flash.erased == std::vector<uint32_t>{1}));
}

TEST(sector_eraser_tries_a_failed_erase_again) {
  osc::SectorEraser eraser(4096);
  eraser.begin(2 * 4096);
  Flash flash;
  flash.broken = 1;
  CHECK(!eraser.prepare(4000, 200, std::ref(flash)));
  flash.broken = 0xFFFFFFFF;
  CHECK(eraser.prepare(4096, 16, std::ref(flash)));
  CHECK((flash.erased == std::vector<uint32_t>{0, 1}));
}

TEST(sector_eraser_starts_afresh) {
  osc::SectorEraser eraser(4096);
  Flash flash;
  CHECK(!eraser.prepare(0, 1, std::ref(flash)));
  eraser.begin(4096);
  CHECK(eraser.prepare(0, 1, std::ref(flash)));
  eraser.begin(4096);
  CHECK(eraser.prepare(0, 1, std::ref(flash)));
  CHECK_EQ(flash.erased.size(), 2u);
  eraser.clear();
  CHECK(!eraser.prepare(0, 1, std::ref(flash)));
}
