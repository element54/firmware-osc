// SPDX-License-Identifier: GPL-3.0-or-later
//
// The SAM3X8E's flash: two banks of 256 KB (1024 pages of 256 bytes), each
// with a controller of its own (EEFC0 at 0x80000, EEFC1 at 0xC0000), and
// the GPNVM bits that choose what the chip boots: bit 1 flash instead of
// the ROM's SAM-BA, bit 2 the second bank instead of the first. The bank
// GPNVM2 chooses also shows at address 0 (the boot alias), and the update
// build is linked there, so it runs from either bank.
//
// A controller at work makes its bank unreadable. Page writes and reading
// the GPNVM bits go through the ROM's IAP function, which waits for the
// controller in ROM (the way the Arduino core and the default build write),
// with interrupts off when it is the bank the code runs from (their
// handlers live in flash). Changing a GPNVM bit may remap address 0 at
// once: that, and the reset after it, run from RAM.

#pragma once

#include <cstddef>
#include <cstdint>

namespace osc::eefc {

constexpr uint32_t kPageSize = 256;
constexpr uint32_t kBankPages = 1024;
/// The last pages of each bank, which no image reaches: those of the second
/// bank hold what survives a restart (flash_storage.hpp), and the update
/// build's images end before them (updater.hpp). Set once, by
/// OSC_RESERVED_PAGES in platformio.ini, which alias_ld.py reads as well.
constexpr uint32_t kReservedPages = OSC_RESERVED_PAGES;
static_assert(kReservedPages > 0 && kReservedPages < kBankPages, "OSC_RESERVED_PAGES");

/// Where `page` (0–1023) of `bank` (0 or 1) can be read.
const uint8_t* page_address(int bank, uint32_t page);

/// Erases `page` of `bank` and writes 256 bytes of `data` to it, then reads
/// it back; `false` if the controller refused or the page differs.
/// `interrupts_off` for the bank the code runs from. (what survives a restart has its
/// own write, DueFlash.)
bool write_page(int bank, uint32_t page, const uint8_t* data, bool interrupts_off);

/// The bank the ROM booted (GPNVM2).
int boot_bank();

/// Makes `bank` the one to boot (GPNVM2) and resets the chip at once.
[[noreturn]] void boot_from(int bank);

/// Boots the ROM's SAM-BA from the first bank's place (GPNVM1 and GPNVM2
/// cleared), where bossac can flash; then resets.
[[noreturn]] void rom_bootloader();

}  // namespace osc::eefc
