// SPDX-License-Identifier: MIT
//
// What the device still has to send over a link that sends in pieces, e.g.
// Bluetooth LE, where each notification carries at most the negotiated MTU
// (osc/ble.hpp). The bytes are a stream: a piece may end inside a line and
// hold the start of the next, and the host joins them again at `\n`. A
// piece stays until it is dropped, so one the stack had no room for is
// offered again. No heap and no locks: one task or loop owns it.
//
// The device hands a port all it has to send at once: after START that is
// the response and every event not yet acknowledged, which may be far
// more than an outbox holds. A port adds it with `add_lines`: as many whole
// lines from the front as fit, the rest left out. The host then gets the
// response and the events after it in order, with no line torn and none
// missing before the last it gets; the device keeps every event until it
// is acknowledged, and the next tick (or event) shows the host what it
// misses, so it sends START again and gets the rest (OSRP section 4.4).

#pragma once

#include <cstddef>
#include <string_view>

namespace osc {

/// The length of the longest front of `text` that holds only whole lines
/// (each ending in `\n`) and is at most `max` bytes long: 0 if the first
/// line is longer. Text after the last `\n` is no whole line.
inline std::size_t whole_lines(std::string_view text, std::size_t max) {
  if (max > text.size()) max = text.size();
  if (max == 0) return 0;
  const std::size_t end = text.rfind('\n', max - 1);
  return end == std::string_view::npos ? 0 : end + 1;
}

/// Cuts the next piece of at most `max` bytes (at least 2) off the front of
/// `text` into `out`, for a link that hands text on in pieces it may drop
/// (then the rest of that text is left out too, as with `add_lines`): as
/// many whole lines as fit, so a piece dropped tears no line. A first line
/// longer than `max` (only plain text: an OSRP line has at most 255 bytes
/// and its `\n`) is cut short to `max - 1` bytes and a `\n`; text without
/// a `\n` is ended with one. The piece's length; `text` loses what it
/// stands for. 0 if `text` is empty.
inline std::size_t next_piece(std::string_view& text, char* out, std::size_t max) {
  const std::size_t whole = whole_lines(text, max);
  if (whole > 0) {
    for (std::size_t i = 0; i < whole; ++i) out[i] = text[i];
    text.remove_prefix(whole);
    return whole;
  }
  if (text.empty()) return 0;
  const std::size_t end = text.find('\n');
  const std::size_t line = end == std::string_view::npos ? text.size() : end;
  const std::size_t length = line < max - 1 ? line : max - 1;
  for (std::size_t i = 0; i < length; ++i) out[i] = text[i];
  out[length] = '\n';
  text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  return length + 1;
}

template <std::size_t N>
class Outbox {
  static_assert(N > 0, "an outbox holds something");

 public:
  /// Adds as many whole lines from the front of `text` as fit, and none
  /// after the first left out (see above). The bytes added: less than
  /// `text.size()` if anything was left out.
  std::size_t add_lines(std::string_view text) {
    const std::size_t n = whole_lines(text, N - size_);
    add(text.substr(0, n));
    return n;
  }

  /// Adds `text` whole, or nothing if it does not fit (a torn line would
  /// reach the host). `false` if dropped.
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

}  // namespace osc
