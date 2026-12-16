// SPDX-License-Identifier: MIT
//
// A serial link (a USB port) as the port sees it, followed once a round,
// with the lines it brings. When the link opens again, a line begun
// before it closed is forgotten: a cable pulled in the middle of a line
// must not spoil the next host's first line, its HELLO.

#pragma once

#include <cstdint>

#include "osc/line_reader.hpp"

namespace osc {

enum class LinkChange : uint8_t { None, Opened, Closed };

class SerialLink {
 public:
  /// Whether the link is open now; says what changed since the last call
  /// (it starts closed), for the port to tell the device.
  LinkChange follow(bool open) {
    if (open == open_) return LinkChange::None;
    open_ = open;
    if (!open) return LinkChange::Closed;
    lines_.clear();
    return LinkChange::Opened;
  }

  bool is_open() const { return open_; }

  /// The link's bytes into lines.
  LineReader& lines() { return lines_; }

 private:
  bool open_ = false;
  LineReader lines_;
};

}  // namespace osc
