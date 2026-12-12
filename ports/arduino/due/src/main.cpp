// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSC on the Arduino Due: the OSC core in the Arduino loop, fed by the pin
// interrupts (edges stamped there) and the native USB port. The update
// build (OSC_UPDATE, environment `due_update`) adds firmware update over
// OSRP (updater.hpp) and with it AUTH and KEY.

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osc/device.hpp"
#include "usb_link.hpp"

#if OSC_UPDATE
#include "eefc.hpp"
#include "updater.hpp"
#endif

// Last: it defines min and max as macros, which the standard headers trip
// over.
#include <Arduino.h>
#undef min
#undef max

namespace osc {

namespace {

/// Long enough for a flash write; the loop otherwise comes round within
/// milliseconds.
constexpr uint32_t kWatchdogMs = 1000;

/// The one connection, over the native USB port.
constexpr osc::ConnId kUsb = 1;

/// How long a restart waits for the host to take the response.
constexpr uint32_t kDrainUs = 50'000;

/// Starts again as after power-up. Resetting the peripherals detaches the
/// USB port, so the host sees it go and come back.
[[noreturn]] void restart() {
  usb_drain(kDrainUs);
  USBDevice.detach();
  rstc_start_software_reset(RSTC);
  while (true) {
  }
}

#if OSC_UPDATE
/// The key is cleared at the device by pressing RESET twice, the second
/// time within this long of the first start. A general purpose backup
/// register keeps the first press: it survives a reset, not a power cut.
constexpr uint32_t kResetTwiceMs = 3000;
constexpr uint32_t kResetArmed = 0x4B455931;  // "KEY1"
/// RSTC_SR.RSTTYP of a reset by the NRST pin (the RESET button; opening
/// the programming port pulses it too).
constexpr uint32_t kUserReset = 4;

/// Whether this start follows a second press of RESET; a first press arms
/// the next.
bool reset_twice() {
  const uint32_t type = (RSTC->RSTC_SR & RSTC_SR_RSTTYP_Msk) >> RSTC_SR_RSTTYP_Pos;
  const bool armed = GPBR->SYS_GPBR[0] == kResetArmed;
  GPBR->SYS_GPBR[0] = 0;
  if (type != kUserReset) return false;
  if (armed) return true;
  GPBR->SYS_GPBR[0] = kResetArmed;
  return false;
}

/// The host asks for the ROM bootloader as the Arduino core knows it: 1200
/// baud with DTR low. The core would only clear GPNVM1 (its `banzai`), and
/// bossac would then flash the first bank while the chip still boots the
/// second; so GPNVM2 is cleared too, before the core gets to it (250 ms).
/// Broader than the core, which reacts only to the host setting the
/// control lines (DTR low) while at 1200 baud: this looks at the state, so
/// it also reacts when the host sets 1200 baud while DTR is low already,
/// and does not wait the core's 250 ms in which the host may change its
/// mind. Either way a host must not use 1200 baud (README).
bool bootloader_touch() {
  return SerialUSB.baud() == 1200 && !SerialUSB.dtr();
}
#endif

/// micros() as 64 bits: it wraps after about 71 minutes, and the loop
/// looks far more often.
class Clock {
 public:
  osc::Micros now() {
    const uint32_t low = micros();
    if (low < last_) high_ += uint64_t{1} << 32;
    last_ = low;
    return high_ | low;
  }

  /// The 64-bit time of `stamp`, a micros() value taken shortly before.
  osc::Micros of(uint32_t stamp) {
    const osc::Micros current = now();
    return current - static_cast<uint32_t>(last_ - stamp);
  }

 private:
  uint32_t last_ = 0;
  uint64_t high_ = 0;
};

struct Core {
  PinHardware hardware;
  DueFlash flash;
  // No `settings`: the port has none, so the core never stores them
  // (`save` of an unknown key fails). The update build adds `key` and the
  // trial after an update, `boot` and its second copy `boot2`.
#if OSC_UPDATE
  osc::PagedStorage storage{flash,
                            {{"name", 1},
                             {"key", 1},
                             {"boot", 1},
                             {"boot2", 1},
                             {"cfg", DueFlash::kPages - 4}}};
#else
  osc::PagedStorage storage{flash, {{"name", 1}, {"cfg", DueFlash::kPages - 1}}};
#endif
#if OSC_UPDATE
  /// The bank the firmware runs from, through the boot alias.
  int running = eefc::boot_bank();
  BootTrial trial{storage, running};
  DueUpdater updater{trial, running};
  DueKeepRule keep_rule;
  uint32_t armed_until = 0;
#endif
  osc::Device device;
  UsbLines lines;
  Clock clock;
  std::string line;
  /// Whether the core knows the USB link as open.
  bool usb_open = false;

  Core() : device(identity(), track_pins(), hardware, storage, features()) {}

  osc::Features features() {
    osc::Features features;
    features.persist = true;
#if OSC_UPDATE
    features.updater = &updater;
#endif
    // The least OSRP allows: each event's text lives on the heap, and a
    // resent buffer is built as one string, so 512 would take a good part
    // of the 96 KB of RAM.
    features.buffer = osc::Device::kMinBuffer;
    return features;
  }

  /// `after_line` right after a host line.
  void flush(bool after_line) {
    const std::string output = device.take_output(kUsb);
    if (!output.empty()) usb_send(output);
#if OSC_UPDATE
    // After an update: kept once a host held a session for 30 s or ended
    // it with BYE (DueKeepRule). Until then UPDATE BEGIN is refused.
    if (trial.on_trial()) {
      const osc::Micros now = clock.now();
      if (keep_rule.check(device.active().has_value(), device.held(now), device.in_safe_state(),
                          after_line, now)) {
        trial.confirm();
      }
    }
#else
    (void)after_line;
#endif
    // `Restart` comes when event numbers run out (RESTART is unsupported
    // without settings); `Apply` after UPDATE APPLY, with the outputs in
    // their safe state already; no bootloader.
    switch (device.take_request()) {
      case osc::Request::None:
        return;
#if OSC_UPDATE
      case osc::Request::Apply:
        usb_drain(kDrainUs);
        USBDevice.detach();
        updater.boot_new();
#endif
      default:
        restart();
    }
  }

  void begin() {
#if OSC_UPDATE
    if (reset_twice()) {
      device.clear_key();
      armed_until = 0;
    } else {
      armed_until = millis() + kResetTwiceMs;
    }
    // May boot the other bank instead, without coming back.
    trial.at_start();
#endif
    device.begin(clock.now());
  }

  void step() {
    Edge edge;
    while (take_edge(edge)) {
      device.edge(edge.pin, edge.level != 0 ? osc::Level::High : osc::Level::Low,
                  clock.of(edge.at));
    }
    // Inputs and their links at once, before host lines that may take long
    // (storing in flash): a chaos button does not wait for them.
    device.poll(clock.now());
    // The link is open while the host has the USB port configured (a bus
    // reset ends it; without VBUS sensing, an unplugged Due on its own
    // power keeps it open). It becomes active only with a valid HELLO, and
    // its end leaves the outputs as they are: the watchdog makes them
    // safe.
    if (usb_configured() != usb_open) {
      usb_open = !usb_open;
      if (usb_open) {
        lines.clear();
        device.opened(kUsb, osc::Transport::Serial, clock.now());
      } else {
        device.closed(kUsb, clock.now());
      }
    }
    while (lines.next(line)) {
      device.receive(kUsb, line, clock.now());
      flush(true);
    }
    device.edges_lost(take_dropped_edges());
    device.poll(clock.now());
    flush(false);
#if OSC_UPDATE
    if (bootloader_touch()) eefc::rom_bootloader();
    if (armed_until != 0 && static_cast<int32_t>(millis() - armed_until) >= 0) {
      GPBR->SYS_GPBR[0] = 0;
      armed_until = 0;
    }
#endif
  }
};

Core* core = nullptr;

}  // namespace

}  // namespace osc

// Called by the Arduino core before setup(); without it the watchdog is off.
void watchdogSetup() {
  watchdogEnable(osc::kWatchdogMs);
}

void setup() {
  SerialUSB.begin(115200);
  osc::core = new osc::Core();
  osc::core->begin();
}

void loop() {
  watchdogReset();
  osc::core->step();
}
