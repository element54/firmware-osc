// SPDX-License-Identifier: GPL-3.0-or-later
//
// Counting what an interrupt had to drop, for a task to report.

#include <cstdint>

#include "check.hpp"
#include "osrp/drop_counter.hpp"

TEST(drop_counter_tells_each_drop_once) {
  osrp::DropCounter dropped;
  CHECK_EQ(dropped.take(), 0u);
  dropped.add();
  dropped.add();
  CHECK_EQ(dropped.take(), 2u);
  CHECK_EQ(dropped.take(), 0u);
  dropped.add();
  CHECK_EQ(dropped.take(), 1u);
}

TEST(drop_counter_counts_across_the_wrap) {
  osrp::DropCounter dropped(UINT32_MAX - 1);
  dropped.add();
  dropped.add();
  dropped.add();
  CHECK_EQ(dropped.take(), 3u);
}
