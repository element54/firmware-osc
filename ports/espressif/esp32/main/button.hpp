// SPDX-License-Identifier: GPL-3.0-or-later
//
// The BOOT button (GPIO 9 on the C3, GPIO 0 on the S3), polled by a task of
// its own (osc::Button):
//
// - a short press lets a Bluetooth LE host pair for two minutes, and is an
//   action at the device (`Device::act`: it ends host operation while no
//   host is connected; it switches nothing on);
// - holding it for 5 s puts the radio settings back to their defaults
//   (every radio on, no Wi-Fi network: the setup access point opens),
//   forgets every bonded Bluetooth host, and restarts.

#pragma once

namespace osc {

void start_button();

}  // namespace osc
