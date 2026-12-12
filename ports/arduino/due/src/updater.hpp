// SPDX-License-Identifier: GPL-3.0-or-later
//
// Firmware update over OSRP (capability `update`, update build only): the
// image goes into the flash bank the firmware does not run from, and
// GPNVM2 makes that bank the one the chip boots. The update build is
// linked for the boot alias at address 0, so the same image runs from
// either bank. An image takes at most the first 992 pages (248 KB) of its
// bank: the last 32 stay free in both banks, and those of the second hold
// `persist` (flash_storage.hpp).
//
// The chip has no fallback of its own: it boots whatever bank GPNVM2
// names. So the new firmware is on trial (the `boot` record in `persist`)
// until it is kept (DueKeepRule): a host held a session for 30 s after a
// valid HELLO, or ended it with BYE. Each start counts, and the fourth
// start on trial boots the old bank again.

#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>

#include "eefc.hpp"
#include "osc/device.hpp"
#include "osc/update.hpp"

namespace osc {

/// Pages of a bank an image may take.
constexpr uint32_t kImagePages = eefc::kBankPages - 32;

/// Whether `bank` holds what looks like an image of `size` bytes linked for
/// the boot alias: a stack pointer in RAM, and the reset, NMI and hard
/// fault handlers inside the image (Thumb code).
bool looks_like_image(int bank, uint32_t size);

/// The new firmware's trial after an update. Its record is kept twice
/// (`boot`, then `boot2`; erased in the same order), so a power cut while
/// one page is written leaves the other: the record before or after, never
/// none where there was one. A start that cannot count itself boots the old
/// firmware.
class BootTrial {
 public:
  /// Starts on trial before the firmware is kept: the fourth boots the
  /// old bank again.
  static constexpr uint32_t kStarts = 3;

  BootTrial(osc::Storage& storage, int running) : storage_(storage), running_(running) {}

  /// At start, before the device: counts a start on trial, and boots the
  /// other bank once the trial has had its starts. Forgets a record of a
  /// switch that never happened (a power cut before the reset) or of a
  /// trial given up (this is the old firmware again).
  void at_start();
  bool on_trial() const { return on_trial_; }
  /// The firmware is kept (DueKeepRule). If the record cannot be erased, it
  /// is not tried again until the next start, which asks again.
  void confirm();
  /// Before booting `bank`: its trial begins; `false` if the record cannot
  /// be stored (then the update is refused).
  bool begin(int bank);

 private:
  bool load(std::string& text);
  bool save(const std::string& text);
  bool erase();

  osc::Storage& storage_;
  int running_;
  bool on_trial_ = false;
  bool confirm_failed_ = false;
};

/// When a new firmware is kept: after a valid HELLO, the session held for
/// 30 s on end (`Device::held`, a valid line at least every 2 s) without a
/// watchdog strike, or a clean BYE. A strike, a gap or a new HELLO starts
/// the 30 s afresh; a session that ends otherwise (the link closed) keeps
/// nothing.
class DueKeepRule {
 public:
  static constexpr osc::Micros kKeepAfter = 30'000'000;

  /// Called after each host line (`after_line`) and each round, with what
  /// the device says; `true` once the firmware is to be kept. On the Due
  /// the one USB link is the only connection, so a session that ends while
  /// a line is taken was ended by BYE (a HELLO elsewhere cannot take it
  /// over), and one that ends otherwise by the link closing. A watchdog
  /// strike is the outputs going safe within the session: only HELLO, BYE
  /// and the watchdog make them safe on the Due (it has no settings, and
  /// no update runs on trial).
  bool check(bool active, bool held, bool safe, bool after_line, osc::Micros now);

 private:
  bool counting_ = false;
  osc::Micros since_ = 0;
  bool was_safe_ = true;
};

class DueUpdater : public osc::Updater {
 public:
  static constexpr uint32_t kChunk = 128;

  DueUpdater(BootTrial& trial, int running) : trial_(trial), running_(running) {}

  uint32_t max_size() const override { return kImagePages * eefc::kPageSize; }
  uint32_t chunk() const override { return kChunk; }
  bool begin(uint32_t size) override;
  bool write(uint32_t offset, const uint8_t* data, std::size_t size) override;
  bool read(uint32_t offset, uint8_t* data, std::size_t size) override;
  void abort() override;
  bool activate() override;

  /// After `Request::Apply` and the response: boots the new image.
  [[noreturn]] void boot_new() { eefc::boot_from(target()); }

 private:
  static constexpr uint32_t kChunksPerPage = eefc::kPageSize / kChunk;
  static constexpr uint32_t kAllChunks = (1u << kChunksPerPage) - 1;

  /// A page being put together from its blocks, in RAM.
  struct Slot {
    bool used = false;
    uint32_t page = 0;
    uint32_t age = 0;
    uint32_t chunks = 0;  // a bit per block present
    uint8_t bytes[eefc::kPageSize];
  };

  int target() const { return 1 - running_; }
  /// A free slot; null if a page could not be written to free one.
  Slot* take_slot();
  /// Writes the slot's page with what it has and frees it.
  bool flush(Slot& slot);
  bool flush_all();

  BootTrial& trial_;
  int running_;
  bool open_ = false;
  uint32_t size_ = 0;
  uint32_t ages_ = 0;
  std::array<Slot, 8> slots_{};
  /// Pages of the image written to flash.
  std::bitset<kImagePages> written_;
};

}  // namespace osc
