// SPDX-License-Identifier: GPL-3.0-or-later
//
// When a new firmware image, started on trial after an update (OSRP
// section 8, `trial=1`), is kept: at the first valid line from the host
// that comes 60 s or more after a valid `HELLO`, on the connection of that
// `HELLO`, which has stayed active since. Another `HELLO` on the same
// connection does not start the 60 s again; `BYE`, the end of the
// connection and a `HELLO` on another connection do. Time alone keeps
// nothing: a line must come. The device asks it as it reads each line on
// the active connection, before carrying it out (`Device`), and buffers
// `KEPT` when it says so.

#pragma once

#include <cstdint>

namespace osc {

class KeepRule {
 public:
  /// How long after the `HELLO` a line keeps the firmware.
  static constexpr uint64_t kAfter = 60'000'000;

  /// A valid `HELLO` made connection `conn` active at `now` (it was not
  /// active before).
  void activated(uint16_t conn, uint64_t now) {
    on_ = true;
    conn_ = conn;
    since_ = now;
  }
  /// No connection is active any more.
  void ended() { on_ = false; }
  /// A valid line from the host on connection `conn` at `now`: whether it
  /// keeps the firmware.
  bool keeps(uint16_t conn, uint64_t now) const {
    return on_ && conn == conn_ && now >= since_ && now - since_ >= kAfter;
  }

 private:
  bool on_ = false;
  uint16_t conn_ = 0;
  uint64_t since_ = 0;
};

}  // namespace osc
