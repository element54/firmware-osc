// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ring from an interrupt to the loop.

#include <cstdint>

#include "check.hpp"
#include "osrp/ring.hpp"

TEST(ring_gives_back_in_order) {
  osrp::Ring<int, 4> ring;
  int value = 0;
  CHECK(!ring.pop(value));
  CHECK(ring.push(1));
  CHECK(ring.push(2));
  CHECK(ring.pop(value));
  CHECK_EQ(value, 1);
  CHECK(ring.push(3));
  CHECK(ring.pop(value));
  CHECK_EQ(value, 2);
  CHECK(ring.pop(value));
  CHECK_EQ(value, 3);
  CHECK(!ring.pop(value));
}

TEST(ring_drops_and_counts_what_does_not_fit) {
  osrp::Ring<int, 4> ring;
  for (int i = 0; i < 6; ++i) ring.push(i);
  CHECK_EQ(ring.take_dropped(), 2u);
  CHECK_EQ(ring.take_dropped(), 0u);
  int value = 0;
  for (int i = 0; i < 4; ++i) {
    CHECK(ring.pop(value));
    CHECK_EQ(value, i);
  }
  CHECK(ring.push(9));
  CHECK(ring.pop(value));
  CHECK_EQ(value, 9);
}

TEST(ring_counts_past_the_wrap_of_its_counters) {
  osrp::Ring<int, 4> ring(UINT32_MAX - 2);
  int value = 0;
  for (int i = 0; i < 20; ++i) {
    CHECK(ring.push(i));
    CHECK(ring.push(i + 100));
    CHECK(ring.pop(value));
    CHECK_EQ(value, i);
    CHECK(ring.pop(value));
    CHECK_EQ(value, i + 100);
  }
  for (int i = 0; i < 5; ++i) ring.push(i);
  CHECK_EQ(ring.take_dropped(), 1u);
}
