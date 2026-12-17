// SPDX-License-Identifier: MIT
//
// OSC on the Arduino Due: the OSC core in the Arduino loop, fed by the pin
// interrupts (edges stamped there) and the native USB port. The update
// build (OSC_UPDATE, environment `due_update`) adds firmware update over
// OSRP (updater.hpp).

#include <string>

#include "board.hpp"
#include "flash_storage.hpp"
#include "osc/device.hpp"
#include "osc/serial_link.hpp"
#include "osc/wide_clock.hpp"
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
/// The host asks for the ROM bootloader as the Arduino core knows it: 1200
/// baud with DTR low. The core would only clear GPNVM1 (its `banzai`), and
/// bossac would then flash the first bank while the chip still boots the
/// second; so GPNVM2 is cleared too, before the core gets to it (250 ms).
/// Broader than the core, which reacts only to the host setting the
/// control lines (DTR low) while at 1200 baud: this looks at the state, so
/// it also reacts when the host sets 1200 baud while DTR is low already,
/// and does not wait the core's 250 ms in which the host may change its
/// mind. Either way a host must not use 1200 baud (the handbook,
/// docs/user/src/getting-started/arduino-due.md).
bool bootloader_touch() {
  return SerialUSB.baud() == 1200 && !SerialUSB.dtr();
}
#endif

/// micros() as 64 bits (`osc::WideClock`): it wraps after about 71
/// minutes, and the loop looks far more often.
class Clock {
 public:
  osc::Micros now() { return wide_.now(micros()); }

  /// The 64-bit time of `stamp`, a micros() value an edge's interrupt took
  /// shortly before. One a little after the loop's reading (micros() read
  /// in an interrupt around the SysTick's millisecond may be one ahead)
  /// counts as now.
  osc::Micros of(uint32_t stamp) { return wide_.of(stamp, micros()); }

 private:
  osc::WideClock wide_;
};

struct Core {
  PinHardware hardware;
  DueFlash flash;
  // No `settings`: the port has none, so the core never stores them
  // (`save` of an unknown key fails). The update build adds the trial
  // after an update, `boot` and its second copy `boot2`, and keeps the
  // page of earlier firmware's `key` so that the core erases it; `own`
  // takes the pages of earlier firmware's `cfg`.
#if OSC_UPDATE
  osc::PagedStorage storage{flash,
                            {{"name", 1},
                             {"key", 1},
                             {"boot", 1},
                             {"boot2", 1},
                             {"own", DueFlash::kPages - 4}}};
#else
  osc::PagedStorage storage{flash, {{"name", 1}, {"own", DueFlash::kPages - 1}}};
#endif
#if OSC_UPDATE
  /// The bank the firmware runs from, through the boot alias.
  int running = eefc::boot_bank();
  BootTrial trial{storage, running};
  DueUpdater updater{trial, running};
#endif
  osc::Device device;
  /// The USB link as the core knows it, and the host's lines over it.
  osc::SerialLink usb;
  Clock clock;
  std::string line;

  Core() : device(identity(), track_pins(), hardware, storage, features()) {}

  osc::Features features() {
    osc::Features features;
#if OSC_UPDATE
    features.updater = &updater;
#endif
    // Flash writes run with interrupts off: input edges meanwhile are
    // missed, so the core reads the inputs again after them.
    features.flash_misses_edges = true;
    // The least OSRP allows: each event's text lives on the heap, and a
    // resent buffer is built as one string, so 512 would take a good part
    // of the 96 KB of RAM.
    features.buffer = osc::Device::kMinBuffer;
    return features;
  }

  void flush() {
    const std::string output = device.take_output(kUsb);
    if (!output.empty()) usb_send(output);
    // `Restart` after RESTART; `Apply` after UPDATE APPLY.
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

  /// RSTC_SR.RSTTYP 0, a general reset: the power came on. Power-up
  /// switches the track power of the own operation on; any other start
  /// (RESET, a watchdog, a restart) does not.
  static osc::Start start_kind() {
    const uint32_t type = (RSTC->RSTC_SR & RSTC_SR_RSTTYP_Msk) >> RSTC_SR_RSTTYP_Pos;
    return type == 0 ? osc::Start::PowerUp : osc::Start::Other;
  }

  void begin() {
#if OSC_UPDATE
    // May boot the other bank instead, without coming back.
    trial.at_start();
#endif
    device.begin(clock.now(), start_kind());
  }

  void step() {
    const uint32_t dropped = take_dropped_edges();
    Edge edge;
    while (take_edge(edge)) {
      device.edge(edge.pin, edge.level != 0 ? osc::Level::High : osc::Level::Low,
                  clock.of(edge.at));
    }
    device.edges_lost(dropped, clock.now());
    // Inputs at once, before host lines that may take long (storing in
    // flash): a chaos button does not wait for them.
    device.poll(clock.now());
    // The link is open while the host has the USB port configured (a bus
    // reset ends it; without VBUS sensing, an unplugged Due on its own
    // power keeps it open). It becomes active only with a valid HELLO, and
    // its end changes nothing.
    switch (usb.follow(usb_configured())) {
      case osc::LinkChange::Opened:
        device.opened(kUsb, osc::Transport::Serial, clock.now());
        break;
      case osc::LinkChange::Closed:
        device.closed(kUsb, clock.now());
        break;
      case osc::LinkChange::None:
        break;
    }
    while (usb.lines().next_line(SerialUSB, line)) {
      device.receive(kUsb, line, clock.now());
      flush();
    }
    device.poll(clock.now());
    flush();
#if OSC_UPDATE
    if (bootloader_touch()) eefc::rom_bootloader();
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
