// SPDX-License-Identifier: MIT
//
// A 32-bit microsecond counter widened to 64 bits, and edge stamps taken
// with it.

#include <cstdint>

#include "check.hpp"
#include "osc/wide_clock.hpp"

namespace {
constexpr uint64_t kWrap = uint64_t{1} << 32;
}  // namespace

TEST(wide_clock_starts_at_the_first_reading) {
  osc::WideClock clock;
  CHECK_EQ(clock.now(500'000), uint64_t{500'000});
  CHECK_EQ(clock.now(600'000), uint64_t{600'000});
}

TEST(wide_clock_counts_the_wraps) {
  osc::WideClock clock;
  CHECK_EQ(clock.now(0xFFFF'FF00u), uint64_t{0xFFFF'FF00u});
  CHECK_EQ(clock.now(0x100u), kWrap + 0x100);
  CHECK_EQ(clock.now(0x8000'0000u), kWrap + 0x8000'0000u);
  CHECK_EQ(clock.now(0xFFFF'FFF0u), kWrap + 0xFFFF'FFF0u);
  CHECK_EQ(clock.now(5u), 2 * kWrap + 5);
}

TEST(wide_clock_never_goes_back) {
  // A reading a little before the last one is no wrap.
  osc::WideClock clock;
  CHECK_EQ(clock.now(10'000), uint64_t{10'000});
  CHECK_EQ(clock.now(9'000), uint64_t{10'000});
  CHECK_EQ(clock.now(10'500), uint64_t{10'500});
}

TEST(wide_clock_dates_a_stamp_taken_before) {
  osc::WideClock clock;
  CHECK_EQ(clock.of(1'000, 5'000), uint64_t{1'000});
  // Across a wrap of the counter.
  osc::WideClock wrapping;
  wrapping.now(0xFFFF'F000u);
  CHECK_EQ(wrapping.of(0xFFFF'FF00u, 0x200u), uint64_t{0xFFFF'FF00u});
  CHECK_EQ(wrapping.now(0x300u), kWrap + 0x300);
}

TEST(wide_clock_dates_a_stamp_after_the_reading_now) {
  // An interrupt may stamp an edge a little after what the loop reads
  // next (a counter read while its own update is under way): that edge
  // came now, not 2^32 microseconds ago.
  osc::WideClock clock;
  CHECK_EQ(clock.of(6'000, 5'000), uint64_t{5'000});
  CHECK_EQ(clock.now(5'100), uint64_t{5'100});
  // Around a wrap of the counter.
  osc::WideClock wrapping;
  wrapping.now(0xFFFF'FC00u);
  CHECK_EQ(wrapping.of(0x200u, 0xFFFF'FE00u), uint64_t{0xFFFF'FE00u});
  CHECK_EQ(wrapping.of(0x500u, 0x100u), kWrap + 0x100);
}

TEST(wide_clock_dates_a_stamp_before_its_start_at_the_start) {
  osc::WideClock clock;
  CHECK_EQ(clock.of(0xFFFF'0000u, 100), uint64_t{0});
}
