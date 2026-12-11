// SPDX-License-Identifier: GPL-3.0-or-later
//
// Counts what an interrupt had to drop (e.g. input edges into a full
// queue), for the task that owns the device to report with
// `Device::edges_lost`. One writer (the interrupt) and one reader (the
// task), each storing only its own counter: no read-modify-write, so it
// works on chips without atomic instructions too, such as the ESP32-C3.

#pragma once

#include <atomic>
#include <cstdint>

namespace osrp {

class DropCounter {
 public:
  /// `start` only for tests: where both counters begin.
  explicit DropCounter(uint32_t start = 0) : added_(start), taken_(start) {}

  /// One more dropped; only from the writer.
  void add() {
    added_.store(added_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }

  /// How many were dropped since the last call; only from the reader.
  uint32_t take() {
    const uint32_t added = added_.load(std::memory_order_relaxed);
    const uint32_t count = added - taken_;
    taken_ = added;
    return count;
  }

 private:
  std::atomic<uint32_t> added_;
  uint32_t taken_;
};

}  // namespace osrp
