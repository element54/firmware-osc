// SPDX-License-Identifier: GPL-3.0-or-later
//
// The BOOT button (GPIO 9 on the C3, GPIO 0 on the S3), polled by a task of
// its own (osrp::Button):
//
// - a short press lets a Bluetooth LE host pair for two minutes;
// - holding it for 5 s forgets the Wi-Fi network and every bonded
//   Bluetooth host, and restarts.

#pragma once

namespace osc {

void start_button();

}  // namespace osc
