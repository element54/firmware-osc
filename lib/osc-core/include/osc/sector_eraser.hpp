// SPDX-License-Identifier: GPL-3.0-or-later
//
// For an updater that writes an image in blocks, in any order: nothing is
// erased at `begin`, each flash sector when the first write reaches it,
// so that no command waits for the whole image to be erased (seconds).
// It keeps per sector of the image whether it was erased since `begin`.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace osc {

class SectorEraser {
 public:
  explicit SectorEraser(uint32_t sector_size) : sector_(sector_size) {}

  /// An image of `size` bytes from now on, none of its sectors erased.
  void begin(uint32_t size) {
    size_ = size;
    erased_.assign((size + sector_ - 1) / sector_, false);
  }

  /// No image any more (its memory freed): every `prepare` fails.
  void clear() {
    size_ = 0;
    erased_.clear();
    erased_.shrink_to_fit();
  }

  /// Before writing `size` bytes at `offset` of the image: erases each
  /// sector they touch that is not erased yet through `erase(sector)`
  /// (the sector's number in the image, `true` once erased). `false` if
  /// they reach beyond the image or an erase failed (that sector is tried
  /// again next time).
  template <typename Erase>
  bool prepare(uint32_t offset, std::size_t size, Erase&& erase) {
    if (offset > size_ || size > size_ - offset) return false;
    if (size == 0) return true;
    const uint32_t first = offset / sector_;
    const uint32_t last = (offset + static_cast<uint32_t>(size) - 1) / sector_;
    for (uint32_t sector = first; sector <= last; ++sector) {
      if (erased_[sector]) continue;
      if (!erase(sector)) return false;
      erased_[sector] = true;
    }
    return true;
  }

 private:
  uint32_t sector_;
  uint32_t size_ = 0;
  std::vector<bool> erased_;
};

}  // namespace osc
