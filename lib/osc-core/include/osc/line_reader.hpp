// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bytes from a link (USB, TCP, a UART), as they come, into OSRP lines: a
// line ends in `\n`, a `\r` before it is dropped, and a line longer than
// OSRP allows is dropped whole. No heap: it may run in any task.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "osc/line.hpp"

namespace osc {

class LineReader {
 public:
  /// Takes one byte; `true` when it ended a line, which `line()` then
  /// holds until the next byte.
  bool push(char c);

  /// The line just ended, without its line end.
  std::string_view line() const { return {line_, length_}; }

  /// Takes `size` bytes and calls `on_line(std::string_view)` for every
  /// line they end.
  template <typename OnLine>
  void feed(const char* data, std::size_t size, OnLine&& on_line) {
    for (std::size_t i = 0; i < size; ++i) {
      if (push(data[i])) on_line(line());
    }
  }

  /// Reads from `stream` (`available()` and `read()`, as an Arduino
  /// stream has them) up to the end of the next line: `true` with the line
  /// in `line`, `false` once the stream has no more bytes for now.
  template <typename Stream>
  bool next_line(Stream& stream, std::string& line) {
    while (stream.available() > 0) {
      const int c = stream.read();
      if (c < 0) break;
      if (push(static_cast<char>(c))) {
        line.assign(this->line());
        return true;
      }
    }
    return false;
  }

  /// Forgets a line begun, e.g. when a new host connects.
  void clear() {
    length_ = 0;
    ended_ = false;
    overlong_ = false;
  }

 private:
  /// Room for the longest line and a `\r`.
  char line_[kMaxLine + 1];
  std::size_t length_ = 0;
  /// The last byte ended a line: the next one begins a new one.
  bool ended_ = false;
  bool overlong_ = false;
};

}  // namespace osc
