// SPDX-License-Identifier: MIT

#include "updater.hpp"

#include <cstring>
#include <string>
#include <string_view>

#include "board.hpp"

namespace osc {

namespace {

// The SAM3X8E's RAM as the Arduino core links it (SRAM0's mirror at
// 0x20070000 and SRAM1 after it): the initial stack pointer lies within.
constexpr uint32_t kRamStart = 0x20070000;
constexpr uint32_t kRamEnd = 0x20088000;
/// The Cortex-M3's own vectors: a handler lies past them.
constexpr uint32_t kVectorsSize = 16 * 4;

bool handler_inside(uint32_t vector, uint32_t size) {
  const uint32_t address = vector & ~1u;
  return (vector & 1u) != 0 && address >= kVectorsSize && address < size;
}

std::string record(int bank, uint32_t starts) {
  return "bank=" + std::to_string(bank) + " starts=" + std::to_string(starts);
}

bool parse_record(const std::string& text, int& bank, uint32_t& starts) {
  const std::string_view kBank = "bank=";
  const std::string_view kStarts = " starts=";
  const std::string_view view(text);
  if (view.size() < kBank.size() + 1 + kStarts.size() + 1 || view.substr(0, 5) != kBank ||
      view.substr(6, kStarts.size()) != kStarts) {
    return false;
  }
  const char digit = view[5];
  if (digit != '0' && digit != '1') return false;
  uint32_t count = 0;
  for (const char c : view.substr(6 + kStarts.size())) {
    if (c < '0' || c > '9' || count > 1000) return false;
    count = count * 10 + static_cast<uint32_t>(c - '0');
  }
  bank = digit - '0';
  starts = count;
  return true;
}

}  // namespace

bool looks_like_image(int bank, uint32_t size) {
  if (size < 0x100 || size > kImagePages * eefc::kPageSize) return false;
  uint32_t vectors[4];
  std::memcpy(vectors, eefc::page_address(bank, 0), sizeof vectors);
  const uint32_t sp = vectors[0];
  if (sp <= kRamStart || sp > kRamEnd || sp % 4 != 0) return false;
  // Reset, NMI, hard fault: an image linked for 0x80000 (a plain Arduino
  // build) has them there, past any size, and is refused.
  return handler_inside(vectors[1], size) && handler_inside(vectors[2], size) &&
         handler_inside(vectors[3], size);
}

// ---------------------------------------------------------------------------
// BootTrial

bool BootTrial::load(std::string& text) {
  return storage_.load("boot", text) || storage_.load("boot2", text);
}

bool BootTrial::save(const std::string& text) {
  const bool first = storage_.save("boot", text);
  return storage_.save("boot2", text) && first;
}

bool BootTrial::erase() {
  const bool first = storage_.erase("boot");
  return storage_.erase("boot2") && first;
}

void BootTrial::at_start() {
  std::string text;
  if (!load(text)) return;
  int bank = 0;
  uint32_t starts = 0;
  if (!parse_record(text, bank, starts) || bank != running_) {
    erase();
    return;
  }
  // Given up, or the start cannot be counted (then the trial would never
  // end): back to the old firmware, if it is still there. The record
  // stays; the old firmware forgets it, since it names the other bank.
  if (starts >= kStarts || !save(record(bank, starts + 1))) {
    if (looks_like_image(1 - running_, kImagePages * eefc::kPageSize)) eefc::boot_from(1 - running_);
    erase();
    return;
  }
  on_trial_ = true;
}

bool BootTrial::confirm() {
  if (!on_trial_) return true;
  if (confirm_failed_) return false;
  // `kept` in the copy read first: from here on no count can come back,
  // whatever erase a power cut interrupts (at_start drops a record it
  // cannot read as a trial).
  const bool kept = storage_.save("boot", "kept") && storage_.erase("boot2") &&
                    storage_.erase("boot");
  if (kept || erase()) {
    on_trial_ = false;
    return true;
  }
  confirm_failed_ = true;
  return false;
}

bool BootTrial::begin(int bank) {
  return save(record(bank, 0));
}

// ---------------------------------------------------------------------------
// DueUpdater

bool DueUpdater::begin(uint32_t size) {
  abort();
  // The other bank holds the old firmware, the way back, until this one
  // is confirmed.
  if (trial_.on_trial()) return false;
  if (size == 0 || size > max_size()) return false;
  // The first page erased at once: whatever happens, the other bank no
  // longer looks like an image until the new one is complete.
  uint8_t erased[eefc::kPageSize];
  std::memset(erased, 0xFF, sizeof erased);
  if (!eefc::write_page(target(), 0, erased, false)) return false;
  written_.reset();
  size_ = size;
  open_ = true;
  return true;
}

DueUpdater::Slot* DueUpdater::take_slot() {
  Slot* oldest = &slots_[0];
  for (Slot& slot : slots_) {
    if (!slot.used) return &slot;
    if (slot.age < oldest->age) oldest = &slot;
  }
  // Every slot holds a page still missing blocks: the oldest is written
  // as it is, and taken up again from flash when its blocks come.
  if (!flush(*oldest)) return nullptr;
  return oldest;
}

bool DueUpdater::flush(Slot& slot) {
  if (!slot.used) return true;
  slot.used = false;
  // The image's pages are in the other bank: the code keeps running, and
  // so do the interrupts.
  if (!eefc::write_page(target(), slot.page, slot.bytes, false)) return false;
  written_.set(slot.page);
  return true;
}

bool DueUpdater::flush_all() {
  bool ok = true;
  for (Slot& slot : slots_) ok = flush(slot) && ok;
  return ok;
}

bool DueUpdater::write(uint32_t offset, const uint8_t* data, std::size_t size) {
  if (!open_ || size == 0 || offset >= size_ || size > size_ - offset) return false;
  const uint32_t page = offset / eefc::kPageSize;
  const uint32_t at = offset % eefc::kPageSize;
  // Blocks are chunk bytes at multiples of chunk, so none crosses a page.
  if (at % kChunk != 0 || at + size > eefc::kPageSize) return false;
  const uint8_t* in_flash = eefc::page_address(target(), page) + at;
  // A block again, as it is written already.
  if (written_.test(page) && std::memcmp(in_flash, data, size) == 0) return true;

  Slot* slot = nullptr;
  for (Slot& candidate : slots_) {
    if (candidate.used && candidate.page == page) slot = &candidate;
  }
  if (slot == nullptr) {
    slot = take_slot();
    if (slot == nullptr) return false;
    slot->used = true;
    slot->page = page;
    if (written_.test(page)) {
      // A page written before: the rest of it from flash.
      std::memcpy(slot->bytes, eefc::page_address(target(), page), eefc::kPageSize);
      slot->chunks = kAllChunks;
    } else {
      std::memset(slot->bytes, 0xFF, eefc::kPageSize);
      // Blocks past the image's end never come.
      slot->chunks = 0;
      for (uint32_t i = 0; i < kChunksPerPage; ++i) {
        if (page * eefc::kPageSize + i * kChunk >= size_) slot->chunks |= 1u << i;
      }
    }
  }
  slot->age = ++ages_;
  std::memcpy(slot->bytes + at, data, size);
  slot->chunks |= 1u << (at / kChunk);
  if (slot->chunks == kAllChunks) return flush(*slot);
  return true;
}

bool DueUpdater::read(uint32_t offset, uint8_t* data, std::size_t size) {
  if (!open_ || offset >= size_ || size > size_ - offset) return false;
  if (!flush_all()) return false;
  std::memcpy(data, eefc::page_address(target(), 0) + offset, size);
  return true;
}

void DueUpdater::abort() {
  open_ = false;
  for (Slot& slot : slots_) slot.used = false;
}

bool DueUpdater::activate() {
  if (!open_ || !flush_all()) return false;
  if (!looks_like_image(target(), size_)) return false;
  // The image mark once, for this board.
  if (check_image_mark(size_, kImageMark, [this](uint32_t at, uint8_t* bytes, std::size_t n) {
        return read(at, bytes, n);
      }) != MarkCheck::Ok) {
    return false;
  }
  if (!trial_.begin(target())) return false;
  open_ = false;
  return true;
}

}  // namespace osc
