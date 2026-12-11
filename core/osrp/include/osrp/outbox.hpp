// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the device still has to send over a link that sends in pieces, e.g.
// Bluetooth LE, where each notification carries at most the negotiated MTU
// (osrp/ble.hpp). The bytes are a stream: a piece may end inside a line and
// hold the start of the next, and the host joins them again at `\n`. A
// piece stays until it is dropped, so one the stack had no room for is
// offered again. No heap and no locks: one task or loop owns it.

#pragma once

#include <cstddef>
#include <string_view>

namespace osrp {

template <std::size_t N>
class Outbox {
  static_assert(N > 0, "an outbox holds something");

 public:
  /// Adds `text` whole, or nothing if it does not fit (a torn line would
  /// reach the host; a missing one it asks for again). `false` if dropped.
  bool add(std::string_view text) {
    if (text.size() > N - size_) return false;
    for (char c : text) {
      bytes_[(start_ + size_) % N] = c;
      ++size_;
    }
    return true;
  }

  /// Copies the next piece, at most `max` bytes, to `out` without taking
  /// it; its length, 0 if there is nothing to send.
  std::size_t peek(char* out, std::size_t max) const {
    const std::size_t n = max < size_ ? max : size_;
    for (std::size_t i = 0; i < n; ++i) out[i] = bytes_[(start_ + i) % N];
    return n;
  }

  /// Takes the first `n` bytes, e.g. a piece that went out.
  void drop(std::size_t n) {
    if (n > size_) n = size_;
    start_ = (start_ + n) % N;
    size_ -= n;
  }

  /// Forgets everything, e.g. when the host has gone.
  void clear() {
    start_ = 0;
    size_ = 0;
  }

  std::size_t size() const { return size_; }
  bool empty() const { return size_ == 0; }

 private:
  char bytes_[N];
  std::size_t start_ = 0;
  std::size_t size_ = 0;
};

}  // namespace osrp
