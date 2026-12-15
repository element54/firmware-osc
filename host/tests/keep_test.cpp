// SPDX-License-Identifier: GPL-3.0-or-later
//
// When a firmware on trial is kept (section 8): the rule on its own. How
// the device applies it, with KEPT, is in the session vectors
// (update-trial.txt) and device_test.cpp.

#include "check.hpp"
#include "osc/keep.hpp"

namespace {
constexpr uint64_t kSecond = 1'000'000;
}

TEST(keep_rule_keeps_at_a_line_60_s_after_the_hello) {
  osc::KeepRule rule;
  CHECK(!rule.keeps(1, 100 * kSecond));  // No HELLO yet.
  rule.activated(1, 10 * kSecond);
  CHECK(!rule.keeps(1, 70 * kSecond - 1));
  CHECK(rule.keeps(1, 70 * kSecond));
  CHECK(rule.keeps(1, 500 * kSecond));
}

TEST(keep_rule_counts_only_lines_on_the_connection_of_the_hello) {
  osc::KeepRule rule;
  rule.activated(1, 0);
  CHECK(!rule.keeps(2, 61 * kSecond));
  CHECK(rule.keeps(1, 61 * kSecond));
}

TEST(keep_rule_begins_again_once_the_connection_is_no_longer_active) {
  osc::KeepRule rule;
  rule.activated(1, 0);
  rule.ended();
  CHECK(!rule.keeps(1, 61 * kSecond));
  rule.activated(1, 30 * kSecond);
  CHECK(!rule.keeps(1, 61 * kSecond));
  CHECK(rule.keeps(1, 90 * kSecond));
  // Another connection taking over begins again too.
  rule.activated(2, 100 * kSecond);
  CHECK(!rule.keeps(1, 200 * kSecond));
  CHECK(!rule.keeps(2, 160 * kSecond - 1));
  CHECK(rule.keeps(2, 160 * kSecond));
}
