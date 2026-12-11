// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP over Bluetooth LE on the Pico 2 W (section 3 of the specification),
// with BTstack on the CYW43, on core 0 beside Wi-Fi (see
// ../wifi/channels.hpp): a GATT server with the OSRP service, advertised
// as "OSRP <name>" (else "OSRP <uid>") with the service's UUID, one
// connection at a time. As on the ESP32:
//
// - The characteristics require an encrypted link. A host pairs with Just
//   Works and is bonded; BTstack keeps the bonds in two sectors of the
//   reserved flash area (bond_flash.cpp). Pairing is allowed only while no
//   host is bonded, or for two minutes after a short press of BOOTSEL
//   (osc::ble::Pairing); otherwise a pairing request is declined.
//   Holding BOOTSEL for 5 s forgets every bond, with the Wi-Fi settings.
// - The host's connection begins when it subscribes to the characteristic
//   from the device (which needs the encrypted link); then it takes over as
//   a new TCP connection does. What it writes before is dropped. A
//   connection that has not subscribed within 30 s is ended.
//
// BTstack runs in the CYW43's low-priority interrupt on core 0; its
// callbacks hand what the host writes to the loop through an osc::Ring,
// and the loop calls BTstack only under the CYW43 lock.

#pragma once

#include <string>

#include "osc/device.hpp"

namespace osc {

/// Sets up the GATT server and advertising; call on core 0 once, if the
/// setting `radios` has Bluetooth on. Without, the other calls do nothing,
/// but `ble_forget_bonds`.
void start_ble();

/// Hands the host's lines to core 1 and sends the device's output in
/// notifications; call often on core 0.
void ble_step();

/// Disconnects the link `conn`, if it is still there (the device ended
/// it).
void ble_close(osc::ConnId conn);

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
