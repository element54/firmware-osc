// SPDX-License-Identifier: MIT
//
// Firmware update (capability `update`, section 8 of the OSRP
// specification): the core speaks `UPDATE BEGIN/DATA/END/APPLY` over
// serial links, checks the blocks and the image's SHA-256, and keeps the
// firmware on trial by section 8's rule; a port that can update gives
// it an `Updater`, which writes the image to the second slot and boots it.
// A port without one has no capability `update`.

#pragma once

#include <cstddef>
#include <cstdint>

namespace osc {

class Updater {
 public:
  virtual ~Updater() = default;
  /// The largest image the port takes, in bytes (`CAP update max=`).
  virtual uint32_t max_size() const = 0;
  /// The bytes of one `UPDATE DATA` block; at most 162, so that every line
  /// fits in 255 bytes.
  virtual uint32_t chunk() const = 0;
  /// Begins an image of `size` bytes in the other slot (e.g. erases it);
  /// `false` if it cannot (`ERR storage`).
  virtual bool begin(uint32_t size) = 0;
  /// Writes `size` bytes at `offset` of the image; blocks come in any order
  /// and may come again.
  virtual bool write(uint32_t offset, const uint8_t* data, std::size_t size) = 0;
  /// Reads back what the image holds, for its SHA-256.
  virtual bool read(uint32_t offset, uint8_t* data, std::size_t size) = 0;
  /// Drops the image; the old firmware stays.
  virtual void abort() = 0;
  /// Makes the image, checked, the one to start next (after `Request::Apply`
  /// the port restarts); `false` if it cannot.
  virtual bool activate() = 0;
  /// Whether the firmware running was started by `UPDATE APPLY` and is not
  /// kept yet, so that a restart now would start the firmware before it
  /// (`trial=1` in `HELLO`, section 8). It turns `false` once `keep` was
  /// called, and never back but by a restart after `activate`. While it is
  /// `true` the device refuses `UPDATE BEGIN` with `ERR busy`: the other
  /// slot holds the way back.
  virtual bool on_trial() const = 0;
  /// Keeps the firmware running (it was on trial): from now on a restart
  /// starts it again. `true` once it is kept, and the device buffers `KEPT`
  /// right after; `false` if it could not be kept: it stays on trial (the
  /// next restart falls back), the device sends no `KEPT`, logs it once and
  /// does not try again until the next restart.
  virtual bool keep() = 0;
};

}  // namespace osc
