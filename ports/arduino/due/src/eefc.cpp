// SPDX-License-Identifier: GPL-3.0-or-later

#include "eefc.hpp"

#include <cstring>

// Last: it defines min and max as macros, which the standard headers trip
// over.
#include <Arduino.h>
#undef min
#undef max

namespace osc::eefc {

namespace {

constexpr uint32_t kKey = 0x5A;
constexpr uint32_t kErrors = EEFC_FSR_FCMDE | EEFC_FSR_FLOCKE;
/// The SAM3X errata: a write with fewer flash wait states may store wrong
/// data (Atmel's own flash driver sets 6 while writing).
constexpr uint32_t kWriteWaitStates = 6;

constexpr uint32_t command(uint32_t code, uint32_t argument) {
  return EEFC_FCR_FKEY(kKey) | EEFC_FCR_FARG(argument) | EEFC_FCR_FCMD(code);
}

Efc* controller(int bank) {
  return bank == 0 ? EFC0 : EFC1;
}

/// Runs one command and waits for it, from RAM: the controller's bank is
/// unreadable meanwhile. Touches registers only, so nothing of it is
/// fetched from flash. Returns the error flags.
__attribute__((noinline, long_call, section(".ramfunc"))) uint32_t run(Efc* efc,
                                                                        uint32_t fcr,
                                                                        bool writes) {
  const uint32_t fmr = efc->EEFC_FMR;
  if (writes) efc->EEFC_FMR = (fmr & ~EEFC_FMR_FWS_Msk) | EEFC_FMR_FWS(kWriteWaitStates);
  efc->EEFC_FCR = fcr;
  uint32_t status;
  do {
    status = efc->EEFC_FSR;
  } while ((status & EEFC_FSR_FRDY) == 0);
  efc->EEFC_FMR = fmr;
  return status & kErrors;
}

/// Runs one or two commands on EEFC0 (`second` 0 for none), then resets
/// the chip.
/// From RAM with interrupts off: a GPNVM bit may remap address 0, where
/// the code was, as soon as it changes.
__attribute__((noinline, long_call, section(".ramfunc"), noreturn)) void run_and_reset(
    uint32_t first, uint32_t second) {
  __disable_irq();
  // Written out, so that no helper is called (it would live in flash).
  while ((EFC0->EEFC_FSR & EEFC_FSR_FRDY) == 0) {
  }
  EFC0->EEFC_FCR = first;
  while ((EFC0->EEFC_FSR & EEFC_FSR_FRDY) == 0) {
  }
  if (second != 0) {
    EFC0->EEFC_FCR = second;
    while ((EFC0->EEFC_FSR & EEFC_FSR_FRDY) == 0) {
    }
  }
  RSTC->RSTC_CR = RSTC_CR_KEY(0xA5) | RSTC_CR_PROCRST | RSTC_CR_PERRST;
  while (true) {
  }
}

}  // namespace

const uint8_t* page_address(int bank, uint32_t page) {
  return reinterpret_cast<const uint8_t*>((bank == 0 ? IFLASH0_ADDR : IFLASH1_ADDR) +
                                          page * kPageSize);
}

bool write_page(int bank, uint32_t page, const uint8_t* data, bool interrupts_off) {
  if (page >= kBankPages) return false;
  uint32_t words[kPageSize / 4];
  std::memcpy(words, data, kPageSize);
  const uint32_t primask = __get_PRIMASK();
  if (interrupts_off) __disable_irq();
  // Writing to the page's addresses fills the controller's latch buffer.
  volatile uint32_t* latch =
      reinterpret_cast<volatile uint32_t*>(const_cast<uint8_t*>(page_address(bank, page)));
  for (uint32_t i = 0; i < kPageSize / 4; ++i) latch[i] = words[i];
  const uint32_t errors = run(controller(bank), command(EFC_FCMD_EWP, page), true);
  if (interrupts_off && primask == 0) __enable_irq();
  return errors == 0 && std::memcmp(page_address(bank, page), data, kPageSize) == 0;
}

int boot_bank() {
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  run(EFC0, command(EFC_FCMD_GGPB, 0), false);
  const uint32_t bits = EFC0->EEFC_FRR;
  if (primask == 0) __enable_irq();
  return (bits >> 2) & 1;
}

void boot_from(int bank) {
  run_and_reset(command(bank == 0 ? EFC_FCMD_CGPB : EFC_FCMD_SGPB, 2), 0);
}

void rom_bootloader() {
  run_and_reset(command(EFC_FCMD_CGPB, 2), command(EFC_FCMD_CGPB, 1));
}

}  // namespace osc::eefc
