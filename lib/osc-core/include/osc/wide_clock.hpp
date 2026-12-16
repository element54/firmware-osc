// SPDX-License-Identifier: MIT
//
// A 32-bit microsecond counter (e.g. Arduino's micros(), which wraps after
// about 71 minutes) widened to the 64-bit time the device takes, and edge
// stamps an interrupt took with the same counter dated on it. The port
// passes each reading in, so this stays free of any SDK.

#pragma once

#include <cstdint>

namespace osc {

class WideClock {
 public:
  /// The 64-bit time of `reading`, the counter read now. Readings must come
  /// less than 2^31 microseconds (about 35 minutes) apart. A reading a
  /// little before the last one (no wrap that soon) gives the time before
  /// again: the time never goes back.
  uint64_t now(uint32_t reading) {
    if (!started_) {
      started_ = true;
      last_ = reading;
      wide_ = reading;
      return wide_;
    }
    const uint32_t step = reading - last_;
    if (static_cast<int32_t>(step) > 0) {
      wide_ += step;
      last_ = reading;
    }
    return wide_;
  }

  /// The 64-bit time of `stamp`, the counter as an interrupt read it
  /// shortly before `reading` (less than 2^31 microseconds). A stamp a
  /// little after the reading, which an interrupt can take while the
  /// counter's own update is under way, counts as now; one from before the
  /// first reading as 0.
  uint64_t of(uint32_t stamp, uint32_t reading) {
    const uint64_t current = now(reading);
    const uint32_t ago = last_ - stamp;
    if (static_cast<int32_t>(ago) < 0) return current;
    return ago > current ? 0 : current - ago;
  }

 private:
  bool started_ = false;
  uint32_t last_ = 0;
  uint64_t wide_ = 0;
};

}  // namespace osc
