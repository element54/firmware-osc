// SPDX-License-Identifier: GPL-3.0-or-later
//
// A ring of `N` items from one writer (an interrupt, e.g. with input edges)
// to one reader (the loop or task that owns the device), without locks.
// What does not fit is dropped and counted, to report with
// `Device::edges_lost`. Each side stores only its own counter, so it works
// on chips without atomic read-modify-write.

#pragma once

#include <atomic>
#include <cstdint>

#include "osrp/drop_counter.hpp"

namespace osrp {

template <typename T, uint32_t N>
class Ring {
  static_assert(N > 0 && (N & (N - 1)) == 0, "N must be a power of two");

 public:
  /// `start` only for tests: where the counters begin.
  explicit Ring(uint32_t start = 0) : written_(start), read_(start) {}

  /// Only from the writer; `false` if the ring is full.
  bool push(const T& item) {
    const uint32_t written = written_.load(std::memory_order_relaxed);
    if (written - read_.load(std::memory_order_acquire) >= N) {
      dropped_.add();
      return false;
    }
    items_[written % N] = item;
    written_.store(written + 1, std::memory_order_release);
    return true;
  }

  /// Only from the reader: the oldest item, `false` if there is none.
  bool pop(T& item) {
    const uint32_t read = read_.load(std::memory_order_relaxed);
    if (read == written_.load(std::memory_order_acquire)) return false;
    item = items_[read % N];
    read_.store(read + 1, std::memory_order_release);
    return true;
  }

  /// Only from the reader: items dropped since the last call.
  uint32_t take_dropped() { return dropped_.take(); }

 private:
  T items_[N];
  std::atomic<uint32_t> written_;
  std::atomic<uint32_t> read_;
  DropCounter dropped_;
};

}  // namespace osrp
