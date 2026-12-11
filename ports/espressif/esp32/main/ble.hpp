// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP over Bluetooth LE (section 3 of the specification), with NimBLE: a
// GATT server with the OSRP service, advertised as "OSRP <name>" (else
// "OSRP <uid>") with the service's UUID, one connection at a time.
//
// - The characteristics require an encrypted link. A host pairs with Just
//   Works and is bonded (keys in NVS). Pairing is allowed only while no host
//   is bonded, or for two minutes after a short press of the BOOT button
//   (osc::ble::Pairing); otherwise a pairing request is refused. Holding
//   BOOT for 5 s forgets every bond, with the Wi-Fi settings.
// - The host's connection begins when it subscribes to the characteristic
//   from the device (which needs the encrypted link); then it takes over as
//   a new TCP connection does. What it writes before is dropped. A
//   connection that has not subscribed within 30 s is ended, so a stranger
//   cannot keep the one connection.
// - Bytes from the host go through a LineSplitter to the core task;
//   what the core sends waits in an osc::Outbox and goes out in
//   notifications of the negotiated MTU (`ble_pump`).

#pragma once

#include <string>
#include <string_view>

#include "osc/device.hpp"

namespace osc {

void start_ble(const osc::Identity& identity, const std::string& name);

/// The device's name changed: advertise the new one.
void ble_set_name(const std::string& name);

/// From the core task: queues `text` for the host (dropped whole if it
/// does not fit; the host asks again).
void ble_send(std::string_view text);

/// From the core task, often: sends what is queued, as far as the stack
/// has room, and lets a host pair or not.
void ble_pump();

/// Lets a host pair for the next two minutes.
void ble_open_pairing();

/// Forgets every bonded host.
void ble_forget_bonds();

/// Ends the link of the host connected now, if any (the core ended its
/// connection: another host took over).
void ble_disconnect();

}  // namespace osc
