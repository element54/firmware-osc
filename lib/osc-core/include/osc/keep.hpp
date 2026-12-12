// SPDX-License-Identifier: GPL-3.0-or-later
//
// When a new firmware image, started on trial after an update (OSRP
// section 8, `trial=1`), has shown that it works and is kept: once a host
// has held a session with it for `kHeldFor`, in touch without a break
// (`Device::in_touch`: on its active connection, a line that counts at
// least every 2 s) and without a watchdog strike, or has ended a session
// cleanly with `BYE` after that for `kByeAfter`. A session that merely
// exists, its host gone until it expires, shows nothing. Not at `HELLO`
// already, so that a firmware failing soon after still falls back. This
// is within what section 8 promises hosts: kept only after a session, and
// at the latest once a session with a line every second and no watchdog
// strike has gone on 60 s on one connection (here 30 s). The port asks it
// every round while the image is on trial, and keeps the image (marks it
// valid) when it says so, whereupon its `Updater::on_trial` turns false
// (`trial=0`); until then a reset starts the old image again, and the
// device refuses `UPDATE BEGIN` with `ERR busy`, since the other slot
// holds the old image.

#pragma once

#include <cstdint>

#include "osc/device.hpp"

namespace osc {

class KeepRule {
 public:
  /// How long a host holds the session in touch, without a break, before
  /// the image is kept.
  static constexpr Micros kHeldFor = 30'000'000;
  /// How long a host must have held the session before a `BYE` keeps the
  /// image: a `BYE` right after `HELLO` shows too little.
  static constexpr Micros kByeAfter = 10'000'000;

  /// Looks at the device; `true` once the image is to be kept (and from
  /// then on). Call often, at least once a second: a session held across
  /// two calls counts as held in between.
  bool update(const Device& device, Micros now);
  bool kept() const { return kept_; }

 private:
  bool started_ = false;
  bool kept_ = false;
  bool counting_ = false;
  Micros since_ = 0;
  uint32_t strikes_ = 0;
  uint32_t byes_ = 0;
};

}  // namespace osc
