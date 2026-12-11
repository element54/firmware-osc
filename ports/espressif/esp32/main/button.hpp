// SPDX-License-Identifier: GPL-3.0-or-later
//
// The BOOT button (GPIO 9 on the C3, GPIO 0 on the S3), polled by a task of
// its own (osc::Button):
//
// - a short press lets a Bluetooth LE host pair for two minutes;
// - holding it for 5 s puts the radio settings back to their defaults
//   (every radio on, no Wi-Fi network: the setup access point opens),
//   clears the key (section 7.2 of the OSRP specification), forgets every
//   bonded Bluetooth host, and restarts.

#pragma once

namespace osc {

void start_button();

}  // namespace osc
