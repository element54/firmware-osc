// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP over Bluetooth LE on the Pico 2 W (section 3.2 of the
// specification), with BTstack on the CYW43, on core 0 beside Wi-Fi (see
// ../wifi/channels.hpp): a GATT server with the OSRP service, advertised
// with the service's UUID, and a scan response with the uid and the name
// (osc::ble::scan_response). Two links at once (as many as Arduino-Pico's
// BTstack takes), so a host can ask INFO while another holds the device,
// and resume its session before the device notices that its link broke.
// As on the ESP32:
//
// - The characteristics require an encrypted link, and the device asks for
//   security as soon as a link is made. A host pairs with Just Works and
//   is bonded; BTstack keeps the bonds in two sectors of the reserved
//   flash area (bond_flash.cpp). Pairing is allowed only while no host is
//   bonded, or for two minutes after a short press of BOOTSEL
//   (osc::ble::Pairing); otherwise a pairing request is declined and the
//   link disconnected. Holding BOOTSEL for 5 s forgets every bond.
// - A link becomes a connection of the device when the host subscribes to
//   the characteristic from the device (which needs the encrypted link);
//   it becomes active only with HELLO, as every connection does. What it
//   writes before is dropped. A link that has not subscribed within 5 s
//   (30 s while pairing is open) is disconnected.
//
// BTstack runs in the CYW43's low-priority interrupt on core 0; its
// callbacks hand what the host writes to the loop through an osc::Ring,
// and the loop calls BTstack only under the CYW43 lock.

#pragma once

#include <cstddef>
#include <string>

#include "osc/device.hpp"

namespace osc {

/// Links at once: MAX_NR_HCI_CONNECTIONS of Arduino-Pico's BTstack, built
/// into its library, so there is no third link to make room with.
constexpr std::size_t kBleLinks = 2;

/// Sets up the GATT server and advertising; call on core 0 once, if the
/// setting `radios` has Bluetooth on. Without, the other calls do nothing,
/// but `ble_forget_bonds`.
void start_ble();

/// Hands the hosts' lines to core 1 and sends the device's output in
/// notifications; call often on core 0.
void ble_step();

/// Disconnects the link `conn`, if it is still there (the device ended
/// it).
void ble_close(osc::ConnId conn);

/// Switches Bluetooth LE on or off while it runs (osc::RadioPlan): off,
/// it stops advertising and disconnects every link.
void ble_switch(bool on);

/// Whether a host is connected and subscribed.
bool ble_connected();

/// The device's name changed: advertise the new one.
void ble_set_name(const std::string& name);

/// Lets a host pair for the next two minutes.
void ble_open_pairing();

/// Forgets every bonded host.
void ble_forget_bonds();

/// Erases BTstack's store of bonds (bond_flash.cpp); only while BTstack
/// does not use it, before a restart.
void erase_bonds();

}  // namespace osc
