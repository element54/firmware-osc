// SPDX-License-Identifier: GPL-3.0-or-later

#include "ble.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "../board.hpp"
#include "../wifi/channels.hpp"
#include "osc/ble.hpp"
#include "osc/line_reader.hpp"
#include "osc/outbox.hpp"
#include "osc/ring.hpp"

#include <Arduino.h>
#include <btstack.h>
#include <pico/cyw43_arch.h>

namespace osc {

namespace {

constexpr uint32_t kSubscribeTimeoutMs = 30'000;
constexpr std::size_t kMaxPiece = osc::ble::piece_size(osc::ble::kPreferredMtu);
/// Advertising every 100 to 150 ms (units of 0.625 ms).
constexpr uint16_t kAdvertiseMin = 160;
constexpr uint16_t kAdvertiseMax = 240;

/// The CYW43 lock: while the loop holds it, no BTstack callback runs.
class StackLock {
 public:
  StackLock() { async_context_acquire_lock_blocking(cyw43_arch_async_context()); }
  ~StackLock() { async_context_release_lock(cyw43_arch_async_context()); }
  StackLock(const StackLock&) = delete;
  StackLock& operator=(const StackLock&) = delete;
};

/// From the BTstack callbacks to the loop.
struct FromHost {
  enum class Kind : uint8_t { Data, Opened, Closed };
  Kind kind;
  osc::ConnId conn;
  uint16_t length;
  char data[kMaxPiece];
};
osc::Ring<FromHost, 8> from_host;

/// Whether the setting `radios` has Bluetooth on: else nothing here runs.
bool started = false;

// Under the CYW43 lock (the BTstack callbacks hold it anyway).
std::string device_uid;
std::string name;
osc::ble::Pairing pairing;
hci_con_handle_t connection = HCI_CON_HANDLE_INVALID;
bool subscribed = false;
/// The link's number for the device, while subscribed.
osc::ConnId link_id = 0;
uint16_t mtu = osc::ble::kMinMtu;
uint32_t connected_at = 0;
bool paired = false;
uint16_t name_handle = 0;
uint16_t to_device_handle = 0;
uint16_t from_device_handle = 0;
uint8_t advertisement[3 + 18];
uint8_t scan_response[2 + osc::ble::kMaxAdvertisedName];
btstack_packet_callback_registration_t sm_events;

// Only in the loop.
osc::LineReader lines;
osc::Outbox<4096> outbox;

void push(FromHost::Kind kind, const uint8_t* data = nullptr, uint16_t length = 0) {
  do {
    FromHost item;
    item.kind = kind;
    item.conn = link_id;
    item.length = std::min<uint16_t>(length, kMaxPiece);
    if (item.length > 0) std::memcpy(item.data, data, item.length);
    from_host.push(item);
    data += item.length;
    length -= item.length;
  } while (length > 0);
}

void log(const char* level, const std::string& text) {
  post_log(level, text);
}

void set_scan_response() {
  const std::string_view shown = osc::cut_utf8(name, osc::ble::kMaxAdvertisedName);
  scan_response[0] = static_cast<uint8_t>(shown.size() + 1);
  scan_response[1] = shown.size() == name.size() ? BLUETOOTH_DATA_TYPE_COMPLETE_LOCAL_NAME
                                                 : BLUETOOTH_DATA_TYPE_SHORTENED_LOCAL_NAME;
  std::memcpy(scan_response + 2, shown.data(), shown.size());
  gap_scan_response_set_data(static_cast<uint8_t>(shown.size() + 2), scan_response);
}

// --- BTstack callbacks (core 0, the CYW43 interrupt) -------------------

uint16_t on_read(hci_con_handle_t, uint16_t handle, uint16_t offset, uint8_t* buffer,
                 uint16_t size) {
  if (handle == name_handle) {
    return att_read_callback_handle_blob(reinterpret_cast<const uint8_t*>(name.data()),
                                         static_cast<uint16_t>(name.size()), offset, buffer, size);
  }
  if (handle == from_device_handle + 1) {
    const uint16_t value = subscribed ? GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION : 0;
    return att_read_callback_handle_little_endian_16(value, offset, buffer, size);
  }
  return 0;
}

int on_write(hci_con_handle_t handle, uint16_t attribute, uint16_t mode, uint16_t,
             uint8_t* buffer, uint16_t size) {
  if (handle != connection || mode != ATT_TRANSACTION_MODE_NONE) return 0;
  if (attribute == from_device_handle + 1) {
    // The CCCD: BTstack checked the encrypted link before.
    const bool notify = size >= 2 && (little_endian_read_16(buffer, 0) &
                                      GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION) != 0;
    if (notify && !subscribed && gap_encryption_key_size(handle) > 0) {
      subscribed = true;
      link_id = new_conn_id();
      // A new connection: it takes over only with HELLO.
      push(FromHost::Kind::Opened);
    } else if (!notify && subscribed) {
      subscribed = false;
      push(FromHost::Kind::Closed);
    }
    return 0;
  }
  // Before the host subscribed, nothing it writes could be answered.
  if (attribute == to_device_handle && subscribed) push(FromHost::Kind::Data, buffer, size);
  return 0;
}

void on_att_event(uint8_t type, uint16_t, uint8_t* packet, uint16_t) {
  if (type != HCI_EVENT_PACKET) return;
  switch (hci_event_packet_get_type(packet)) {
    case ATT_EVENT_CONNECTED:
      connection = att_event_connected_get_handle(packet);
      subscribed = false;
      mtu = osc::ble::kMinMtu;
      connected_at = millis();
      break;
    case ATT_EVENT_DISCONNECTED:
      if (subscribed) push(FromHost::Kind::Closed);
      subscribed = false;
      connection = HCI_CON_HANDLE_INVALID;
      break;
    case ATT_EVENT_MTU_EXCHANGE_COMPLETE:
      if (att_event_mtu_exchange_complete_get_handle(packet) == connection) {
        mtu = att_event_mtu_exchange_complete_get_MTU(packet);
      }
      break;
    default:
      break;
  }
}

void on_sm_event(uint8_t type, uint16_t, uint8_t* packet, uint16_t) {
  if (type != HCI_EVENT_PACKET) return;
  switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST: {
      const hci_con_handle_t handle = sm_event_just_works_request_get_handle(packet);
      const auto bonds = static_cast<std::size_t>(std::max(le_device_db_count(), 0));
      if (pairing.allowed(time_us_64(), bonds)) {
        sm_just_works_confirm(handle);
      } else {
        sm_bonding_decline(handle);
      }
      break;
    }
    case SM_EVENT_PAIRING_COMPLETE:
      if (sm_event_pairing_complete_get_status(packet) == ERROR_CODE_SUCCESS) paired = true;
      break;
    default:
      break;
  }
}

// --- The loop (core 0) ---------------------------------------------------

void take_from_host() {
  FromHost item;
  while (from_host.pop(item)) {
    switch (item.kind) {
      case FromHost::Kind::Opened:
        lines.clear();
        post(HostMessage::Kind::Opened, Source::Ble, item.conn);
        break;
      case FromHost::Kind::Closed:
        post(HostMessage::Kind::Closed, Source::Ble, item.conn);
        break;
      case FromHost::Kind::Data: {
        const osc::ConnId conn = item.conn;
        lines.feed(item.data, item.length, [conn](std::string_view line) {
          post(HostMessage::Kind::Line, Source::Ble, conn, line);
        });
        break;
      }
    }
  }
}

}  // namespace

void start_ble() {
  started = true;
  device_uid = uid();
  name = osc::advertised_name(device_uid, "");
  osc::ble::Uuid service{};
  osc::ble::Uuid to_device{};
  osc::ble::Uuid from_device{};
  osc::ble::parse_uuid(osc::ble::kService, service);
  osc::ble::parse_uuid(osc::ble::kToDevice, to_device);
  osc::ble::parse_uuid(osc::ble::kFromDevice, from_device);

  StackLock lock;
  l2cap_init();
  // One piece then fills a link-layer packet, as on the ESP32.
  l2cap_set_max_le_mtu(osc::ble::kPreferredMtu);
  sm_init();
  // Just Works: no display, no keys; bonded. (This BTstack build has no LE
  // Secure Connections, so it is legacy pairing.)
  sm_set_io_capabilities(IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
  sm_set_authentication_requirements(SM_AUTHREQ_BONDING);
  sm_events.callback = on_sm_event;
  sm_add_event_handler(&sm_events);

  // BTstack takes UUIDs in the order they are written.
  att_db_util_init();
  att_db_util_add_service_uuid16(ORG_BLUETOOTH_SERVICE_GENERIC_ACCESS);
  name_handle = att_db_util_add_characteristic_uuid16(
      ORG_BLUETOOTH_CHARACTERISTIC_GAP_DEVICE_NAME, ATT_PROPERTY_READ | ATT_PROPERTY_DYNAMIC,
      ATT_SECURITY_NONE, ATT_SECURITY_NONE, nullptr, 0);
  att_db_util_add_service_uuid128(service.data());
  to_device_handle = att_db_util_add_characteristic_uuid128(
      to_device.data(), ATT_PROPERTY_WRITE_WITHOUT_RESPONSE | ATT_PROPERTY_DYNAMIC,
      ATT_SECURITY_NONE, ATT_SECURITY_ENCRYPTED, nullptr, 0);
  // Its CCCD (the next handle) takes the write permission: subscribing
  // needs the encrypted link as well.
  from_device_handle = att_db_util_add_characteristic_uuid128(
      from_device.data(), ATT_PROPERTY_NOTIFY | ATT_PROPERTY_DYNAMIC, ATT_SECURITY_ENCRYPTED,
      ATT_SECURITY_ENCRYPTED, nullptr, 0);
  att_server_init(att_db_util_get_address(), on_read, on_write);
  att_server_register_packet_handler(on_att_event);

  // The service in the advertisement, so hosts find OSRP devices by it;
  // the name in the scan response, where it has room.
  advertisement[0] = 2;
  advertisement[1] = BLUETOOTH_DATA_TYPE_FLAGS;
  advertisement[2] = 0x06;  // LE General Discoverable, no BR/EDR
  advertisement[3] = 17;
  advertisement[4] = BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS;
  reverse_128(service.data(), advertisement + 5);
  bd_addr_t nobody = {};
  gap_set_max_number_peripheral_connections(1);
  gap_advertisements_set_params(kAdvertiseMin, kAdvertiseMax, 0, 0, nobody, 0x07, 0x00);
  gap_advertisements_set_data(sizeof advertisement, advertisement);
  set_scan_response();
  gap_advertisements_enable(1);
  hci_power_control(HCI_POWER_ON);
}

void ble_step() {
  if (!started) return;
  take_from_host();
  bool newly_paired = false;
  {
    StackLock lock;
    std::string chunk;
    osc::ConnId conn = 0;
    while (take_ble_output(conn, chunk)) {
      if (subscribed && conn == link_id) outbox.add(chunk);
    }
    if (!subscribed) {
      outbox.clear();
      if (connection != HCI_CON_HANDLE_INVALID && millis() - connected_at > kSubscribeTimeoutMs) {
        // A stranger cannot keep the one connection.
        gap_disconnect(connection);
        connected_at = millis();
      }
    } else {
      char piece[kMaxPiece];
      const std::size_t size = std::min(kMaxPiece, osc::ble::piece_size(mtu));
      while (att_server_can_send_packet_now(connection)) {
        const std::size_t n = outbox.peek(piece, size);
        if (n == 0) break;
        if (att_server_notify(connection, from_device_handle, reinterpret_cast<uint8_t*>(piece),
                              static_cast<uint16_t>(n)) != ERROR_CODE_SUCCESS) {
          break;
        }
        outbox.drop(n);
      }
    }
    newly_paired = paired;
    paired = false;
  }
  if (newly_paired) log("warn", "a host paired over Bluetooth");
}

void ble_close(osc::ConnId conn) {
  if (!started) return;
  StackLock lock;
  if (subscribed && link_id == conn && connection != HCI_CON_HANDLE_INVALID) {
    gap_disconnect(connection);
  }
}

bool ble_connected() {
  if (!started) return false;
  StackLock lock;
  return subscribed;
}

void ble_set_name(const std::string& device_name) {
  if (!started) return;
  StackLock lock;
  const std::string full = osc::advertised_name(device_uid, device_name);
  if (full == name) return;
  name = full;
  set_scan_response();
}

void ble_open_pairing() {
  if (!started) return;
  StackLock lock;
  pairing.open(time_us_64());
}

void ble_forget_bonds() {
  if (!started) {
    // BTstack does not run: its store goes with both banks.
    erase_bonds();
    return;
  }
  StackLock lock;
  if (connection != HCI_CON_HANDLE_INVALID) gap_disconnect(connection);
  for (int i = 0; i < le_device_db_max_count(); ++i) {
    int type = BD_ADDR_TYPE_UNKNOWN;
    le_device_db_info(i, &type, nullptr, nullptr);
    if (type != BD_ADDR_TYPE_UNKNOWN) le_device_db_remove(i);
  }
}

}  // namespace osc
