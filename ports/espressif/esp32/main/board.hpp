// SPDX-License-Identifier: MIT
//
// The pins each supported chip offers OSRP (ESP32-C3, ESP32-S3) and what
// the device says about itself.

#pragma once

#include <vector>

#include "driver/gpio.h"
#include "osc/device.hpp"
#include "osc/image_mark.hpp"
#include "sdkconfig.h"

/// The board in `HELLO` (`board=`, at most 16 bytes), also in the image
/// mark (`kImageMark`) so that an update for another board is refused
/// (ota.cpp).
#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
#define OSC_BOARD_NAME "esp32-s3-8di-8ro"
#else
#define OSC_BOARD_NAME CONFIG_IDF_TARGET
#endif

namespace osc {

/// This image's mark: board `OSC_BOARD_NAME` and the firmware version
/// (`OSC_VERSION`, the project's version; osc/image_mark.hpp), so that a
/// host and the updater take no image for another board.
extern const ImageMark kImageMark;

/// The pins a track may use, numbered by GPIO; `board.cpp` says per chip
/// which and why the others are left out.
std::vector<osc::PinInfo> track_pins();

/// The BOOT button (button.hpp).
gpio_num_t boot_button();

/// Firmware version, board, uid (the factory MAC address in hex) and a
/// random boot number.
osc::Identity identity();

/// Lets go of every output before a restart the firmware makes itself:
/// `esp_restart` resets the CPUs, not the GPIOs or the Waveshare board's
/// relay expander, which would keep their outputs through it, so they go
/// off now, as at power-up. (A panic does the same in board.cpp.) Only
/// from the core task.
void release_outputs();

/// Whether an output the core switched could not be switched for a while
/// (the Waveshare board's expander did not take it; each call tries
/// again): the core task then restarts, which lets every output go. Once
/// per failure: after that restart it says `false` until the expander
/// took a write again. Only from the core task.
bool outputs_stuck(osc::Micros now);

/// Input edges dropped since the last call, because `channels.edges` was
/// full; only from the core task.
uint32_t take_dropped_edges();

/// Pins through the GPIO driver; input edges go to `channels.edges` with
/// their time, taken in the interrupt.
class GpioHardware : public osc::Hardware {
 public:
  GpioHardware();
  void make_input(uint8_t pin, osc::Pull pull) override;
  void make_output(uint8_t pin, osc::Level level) override;
  void release(uint8_t pin) override;
  void write(uint8_t pin, osc::Level level) override;
  osc::Level read(uint8_t pin) override;
};

}  // namespace osc
