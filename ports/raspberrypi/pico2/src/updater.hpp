// SPDX-License-Identifier: GPL-3.0-or-later
//
// Firmware update over OSRP (capability `update`, section 8) with the
// RP2350's A/B partitions and "try before you buy": the image goes into
// the partition the firmware does not run from; APPLY restarts into it by
// a flash update boot, and the boot ROM starts it on trial. The new
// firmware confirms itself (explicit buy, `keep`) when the core keeps it
// (the first line 60 s after the HELLO of a host still active); until then
// any restart (power, watchdog, RESTART) starts the old firmware again,
// which stays in its partition. The layout is in flash_storage.hpp.
//
// The image's first sector stays in RAM until `activate`: the partition
// never holds a startable image that was not checked, not even after an
// update broken off or a power cut. `activate` takes only an RP2350 Arm
// executable flagged try before you buy (as image.py builds it) for this
// board (the image mark `kImageMark` once, with this board).

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "flash_storage.hpp"
#include "osc/sector_eraser.hpp"
#include "osc/update.hpp"

namespace osc {

class PicoUpdater : public osc::Updater {
 public:
  /// Reads from the boot ROM how the firmware started and finds the two
  /// partitions; `false` if the flash has no A/B layout (firmware flashed
  /// without install.uf2): no capability `update` then.
  bool start();
  /// Started on trial by a flash update boot and not confirmed yet
  /// (`trial=1`); false from the moment `keep` succeeds.
  bool on_trial() const override { return on_trial_; }
  /// Confirms the running firmware (explicit buy): it starts from now on,
  /// and the old one is gone. With interrupts off and the other core idle
  /// for an erase; the boot ROM turns the watchdog off, so it is started
  /// again. A refusal is logged; the old firmware starts next.
  void keep() override;
  /// After `Request::Apply`: restarts into the new image by a flash update
  /// boot. Should that fail, an ordinary restart (the old firmware).
  [[noreturn]] void restart_into_image();

  uint32_t max_size() const override { return max_size_; }
  /// Two blocks fill a flash page and none crosses a sector.
  uint32_t chunk() const override { return 128; }
  /// Erases the partition's first sector; the others are erased as the
  /// first block for each comes (at most 400 ms each, the watchdog fed
  /// before). Refused while on trial (the core answers ERR busy first): the
  /// other partition holds the firmware to fall back on.
  bool begin(uint32_t size) override;
  bool write(uint32_t offset, const uint8_t* data, std::size_t size) override;
  bool read(uint32_t offset, uint8_t* data, std::size_t size) override;
  void abort() override;
  bool activate() override;

 private:
  bool check_header() const;
  bool check_board();

  bool ready_ = false;
  bool on_trial_ = false;
  /// Flash offsets of the partition to write.
  uint32_t target_start_ = 0;
  uint32_t target_end_ = 0;
  uint32_t max_size_ = 0;
  /// The image under way.
  bool open_ = false;
  bool activated_ = false;
  uint32_t size_ = 0;
  std::vector<uint8_t> head_;
  /// Each sector of the partition erased when the first block reaches it.
  SectorEraser eraser_{kSectorSize};
};

}  // namespace osc
