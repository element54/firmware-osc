// SPDX-License-Identifier: GPL-3.0-or-later
//
// What every port's Bluetooth LE link shares, without a Bluetooth stack.
// Section 3 of the OSRP specification: a GATT service with a
// characteristic to the device (write without response) and one from it
// (notify), both carrying a byte stream; lines are split into pieces of the
// negotiated MTU (osrp/outbox.hpp) and joined again at `\n`
// (osrp/line_reader.hpp); the device name starts with `OSRP`; the
// characteristics require an encrypted link, the device paired (bonded)
// once.
//
// Which host may pair is left to the firmware: Just Works pairing (no
// display, no keys) cannot tell the owner from a stranger, so a port lets a
// host pair only while none is bonded, or for two minutes after a short
// press of the board's button (`Pairing`).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "osrp/device.hpp"

namespace osrp {
namespace ble {

constexpr const char* kService = "e851b854-500b-458e-b8c2-f2f49bc8574d";
/// Write without response: bytes from the host.
constexpr const char* kToDevice = "9c590e76-ae06-46bb-93cc-816239508219";
/// Notify: bytes to the host.
constexpr const char* kFromDevice = "c8fb700f-9b9b-4979-a065-a26059653a9d";

/// A 128-bit UUID, its bytes in the order it is written (big-endian);
/// stacks that want little-endian reverse it.
using Uuid = std::array<uint8_t, 16>;

/// Reads `xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx` (hex digits, either case);
/// `false` if `text` is no such UUID.
bool parse_uuid(std::string_view text, Uuid& out);

/// The least ATT MTU Bluetooth LE allows.
constexpr uint16_t kMinMtu = 23;
/// What a port asks for: one piece then fills a link-layer packet with data
/// length extension (251 bytes less the L2CAP header).
constexpr uint16_t kPreferredMtu = 247;

/// The bytes one notification carries with the ATT MTU `mtu`: the MTU less
/// the ATT header (3 bytes).
constexpr std::size_t piece_size(uint16_t mtu) {
  return (mtu < kMinMtu ? kMinMtu : mtu) - 3u;
}

/// The device name: "OSRP " and the name people gave it, else "OSRP " and
/// the uid, as the mDNS instance name (section 3.1) but always starting
/// with `OSRP`.
std::string device_name(const std::string& uid, const std::string& name);

/// `text` cut to at most `max` bytes, not inside a UTF-8 character (e.g. a
/// name in an advertisement, which has room for 29 bytes).
std::string_view cut(std::string_view text, std::size_t max);

/// Bytes of a name in an advertising packet or a scan response: 31 less
/// its length and type.
constexpr std::size_t kMaxAdvertisedName = 29;

/// When a host may pair (and bond): while no host is bonded, so the first
/// one pairs without more ado, and for `kWindow` after `open` (a short
/// press of the board's button) for another host or one that lost its bond.
class Pairing {
 public:
  static constexpr Micros kWindow = 120'000'000;

  void open(Micros now) {
    opened_ = true;
    since_ = now;
  }
  void close() { opened_ = false; }

  /// Whether a host may pair now, with `bonds` hosts bonded already.
  bool allowed(Micros now, std::size_t bonds) const {
    return bonds == 0 || (opened_ && now - since_ < kWindow);
  }

 private:
  bool opened_ = false;
  Micros since_ = 0;
};

}  // namespace ble
}  // namespace osrp
