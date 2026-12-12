// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP over Bluetooth LE (section 3.2 of the specification), with NimBLE: a
// GATT server with the OSRP service, advertised with the service's UUID; its
// scan response carries the service data with the uid and the name
// "OSRP <name>" (else "OSRP <uid>") as far as it fits
// (osc::ble::scan_response). Two links kept at a time (`kBleLinks`), so
// that a host can ask `INFO` while another holds the device, and NimBLE
// takes one more: when it subscribes too, the core task disconnects the
// oldest link that is not active (`Device::oldest_inactive`), as for TCP,
// so that a host whose link broke unnoticed, beside a stranger's, finds
// room to resume its session (a stranger who reconnects at once may still
// take the slot first).
//
// - The characteristics require an encrypted link. The device asks for
//   security as soon as a link is made. A host pairs with Just Works and is
//   bonded (keys in NVS). Pairing is allowed only while no host is bonded,
//   or for two minutes after a short press of the BOOT button
//   (osc::ble::Pairing); otherwise a pairing request is refused and the
//   link disconnected. Holding BOOT for 5 s forgets every bond.
// - A link counts as an OSRP connection once the host has subscribed to the
//   characteristic from the device on an encrypted link; like every
//   connection it becomes active only with `HELLO`. What it writes before
//   is dropped. A link that has not subscribed within 5 s (30 s while the
//   pairing window is open) is disconnected.
// - Bytes from the host go through a LineSplitter per link to the core
//   task; what the core sends waits in an osc::Outbox per link and goes out
//   in notifications of the link's MTU (`ble_pump`).

#pragma once

#include <string>
#include <string_view>

#include "osc/device.hpp"
#include "sdkconfig.h"

namespace osc {

/// Bluetooth LE links kept at once; NimBLE takes one more
/// (CONFIG_BT_NIMBLE_MAX_CONNECTIONS), to make room with.
constexpr int kBleLinks = 2;
static_assert(CONFIG_BT_NIMBLE_MAX_CONNECTIONS == kBleLinks + 1,
              "an old sdkconfig: delete it (sdkconfig.defaults asks for 3 links)");

void start_ble(const osc::Identity& identity, const std::string& name);

/// Whether NimBLE runs (its controller enabled, so the RF subsystem too),
/// also while Bluetooth LE is switched off.
bool ble_running();

/// The device's name changed: advertise the new one.
void ble_set_name(const std::string& name);

/// From the core task: queues `text` for the link `conn` (dropped whole if
/// it does not fit; the host asks again).
void ble_send(osc::ConnId conn, std::string_view text);

/// From the core task, often: sends what is queued, as far as the stack
/// has room, lets a host pair or not, and disconnects links that did not
/// subscribe in time.
void ble_pump();

/// From the core task: with `on` false, stops advertising and disconnects
/// every link (osc::RadioPlan); with `on`, advertises again.
void ble_power(bool on);

/// Lets a host pair for the next two minutes.
void ble_open_pairing();

/// Forgets every bonded host, also while Bluetooth LE is not started.
void ble_forget_bonds();

/// Disconnects the link `conn` if it is still connected (the core ended
/// its connection: the session was resumed on another one).
void ble_disconnect(osc::ConnId conn);

}  // namespace osc
