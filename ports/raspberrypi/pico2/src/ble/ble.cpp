// SPDX-License-Identifier: MIT

#include "ble.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../board.hpp"
#include "../wifi/channels.hpp"
#include "osc/ble.hpp"
#include "osc/line_reader.hpp"
#include "osc/name.hpp"
#include "osc/outbox.hpp"
#include "osc/ring.hpp"

#include <Arduino.h>
#include <btstack.h>
#include <pico/cyw43_arch.h>

namespace osc {

namespace {

static_assert(kBleLinks == MAX_NR_HCI_CONNECTIONS, "kBleLinks is BTstack's MAX_NR_HCI_CONNECTIONS");
constexpr int kLinks = static_cast<int>(kBleLinks);
constexpr std::size_t kMaxPiece = osc::ble::piece_size(osc::ble::kPreferredMtu);
/// Advertising every 100 to 150 ms (units of 0.625 ms).
constexpr uint16_t kAdvertiseMin = 160;
constexpr uint16_t kAdvertiseMax = 240;
/// A scan response has 31 bytes.
constexpr std::size_t kMaxScanResponse = 31;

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
  /// The link's place in `links`.
  uint8_t slot;
  osc::ConnId conn;
  uint16_t length;
  char data[kMaxPiece];
};
osc::Ring<FromHost, 16> from_host;

/// A link, under the CYW43 lock (the BTstack callbacks hold it anyway).
struct Link {
  hci_con_handle_t handle = HCI_CON_HANDLE_INVALID;
  bool subscribed = false;
  /// Its number for the device, while subscribed.
  osc::ConnId conn = 0;
  uint16_t mtu = osc::ble::kMinMtu;
  /// It is disconnected unless it has subscribed by then.
  osc::Micros subscribe_by = 0;
  /// Pairing was declined: it is disconnected.
  bool refused = false;
};

/// What the loop keeps of a subscribed link, in the same place as in
/// `links`.
struct Stream {
  osc::ConnId conn = 0;
  osc::LineReader lines;
  osc::Outbox<4096> outbox;
  /// A line of the text being taken was left out: so is the rest of it.
  bool cut = false;
};

/// Whether the setting `radios` has Bluetooth on: else nothing here runs.
bool started = false;

// Under the CYW43 lock.
/// Switched on by ble_switch (osc::RadioPlan): off, a new link is
/// disconnected at once and nothing a host sends is taken.
bool switched_on = true;
std::string device_uid;
std::string name;
osc::ble::Pairing pairing;
Link links[kLinks];
bool paired = false;
uint16_t name_handle = 0;
uint16_t to_device_handle = 0;
uint16_t from_device_handle = 0;
uint8_t advertisement[3 + 18];
uint8_t scan_data[kMaxScanResponse];
btstack_packet_callback_registration_t sm_events;

// Only in the loop.
Stream streams[kLinks];

Link* link_of(hci_con_handle_t handle) {
  for (Link& link : links) {
    if (link.handle != HCI_CON_HANDLE_INVALID && link.handle == handle) return &link;
  }
  return nullptr;
}

uint8_t slot_of(const Link& link) {
  return static_cast<uint8_t>(&link - links);
}

void push(FromHost::Kind kind, const Link& link, const uint8_t* data = nullptr,
          uint16_t length = 0) {
  do {
    FromHost item;
    item.kind = kind;
    item.slot = slot_of(link);
    item.conn = link.conn;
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

/// Section 3.2: the service data with the uid first, then as much of the
/// name as fits.
void set_scan_response() {
  const std::vector<uint8_t> response = osc::ble::scan_response(device_uid, name);
  const std::size_t size = std::min(response.size(), sizeof scan_data);
  std::memcpy(scan_data, response.data(), size);
  gap_scan_response_set_data(static_cast<uint8_t>(size), scan_data);
}

// --- BTstack callbacks (core 0, the CYW43 interrupt) -------------------

uint16_t on_read(hci_con_handle_t handle, uint16_t attribute, uint16_t offset, uint8_t* buffer,
                 uint16_t size) {
  if (attribute == name_handle) {
    return att_read_callback_handle_blob(reinterpret_cast<const uint8_t*>(name.data()),
                                         static_cast<uint16_t>(name.size()), offset, buffer, size);
  }
  if (attribute == from_device_handle + 1) {
    const Link* link = link_of(handle);
    const uint16_t value = link != nullptr && link->subscribed
                               ? GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION
                               : 0;
    return att_read_callback_handle_little_endian_16(value, offset, buffer, size);
  }
  return 0;
}

int on_write(hci_con_handle_t handle, uint16_t attribute, uint16_t mode, uint16_t,
             uint8_t* buffer, uint16_t size) {
  Link* link = link_of(handle);
  if (link == nullptr || mode != ATT_TRANSACTION_MODE_NONE) return 0;
  if (attribute == from_device_handle + 1) {
    // The CCCD: BTstack checked the encrypted link before.
    const bool notify = size >= 2 && (little_endian_read_16(buffer, 0) &
                                      GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION) != 0;
    if (notify && !link->subscribed && switched_on && gap_encryption_key_size(handle) > 0) {
      link->subscribed = true;
      link->conn = new_conn_id();
      // A new connection: it becomes active only with HELLO.
      push(FromHost::Kind::Opened, *link);
    } else if (!notify && link->subscribed) {
      // The connection ends; the link has the time a new one has to
      // subscribe again.
      push(FromHost::Kind::Closed, *link);
      link->subscribed = false;
      link->conn = 0;
      const osc::Micros now = time_us_64();
      link->subscribe_by = now + pairing.subscribe_within(now);
    }
    return 0;
  }
  // Before the host subscribed, nothing it writes could be answered.
  if (attribute == to_device_handle && link->subscribed) {
    push(FromHost::Kind::Data, *link, buffer, size);
  }
  return 0;
}

void on_att_event(uint8_t type, uint16_t, uint8_t* packet, uint16_t) {
  if (type != HCI_EVENT_PACKET) return;
  switch (hci_event_packet_get_type(packet)) {
    case ATT_EVENT_CONNECTED: {
      const hci_con_handle_t handle = att_event_connected_get_handle(packet);
      Link* link = nullptr;
      for (Link& free : links) {
        if (free.handle == HCI_CON_HANDLE_INVALID) {
          link = &free;
          break;
        }
      }
      // No room, or Bluetooth is off: core 0 may not have stopped
      // advertising yet (it blocks while joining a network).
      if (link == nullptr || !switched_on) {
        gap_disconnect(handle);
        break;
      }
      const osc::Micros now = time_us_64();
      *link = Link{};
      link->handle = handle;
      link->subscribe_by = now + pairing.subscribe_within(now);
      break;
    }
    case ATT_EVENT_DISCONNECTED: {
      Link* link = link_of(att_event_disconnected_get_handle(packet));
      if (link == nullptr) break;
      if (link->subscribed) push(FromHost::Kind::Closed, *link);
      *link = Link{};
      break;
    }
    case ATT_EVENT_MTU_EXCHANGE_COMPLETE:
      if (Link* link = link_of(att_event_mtu_exchange_complete_get_handle(packet))) {
        link->mtu = att_event_mtu_exchange_complete_get_MTU(packet);
      }
      break;
    default:
      break;
  }
}

std::size_t bonds() {
  return static_cast<std::size_t>(std::max(le_device_db_count(), 0));
}

/// Encryption failed on a link: outside the pairing window it cannot
/// become a connection, so it is disconnected at once (section 3.2).
void refuse_unless_pairing(hci_con_handle_t handle) {
  if (pairing.allowed(time_us_64(), bonds())) return;
  if (Link* link = link_of(handle)) link->refused = true;
}

void on_sm_event(uint8_t type, uint16_t, uint8_t* packet, uint16_t) {
  if (type != HCI_EVENT_PACKET) return;
  switch (hci_event_packet_get_type(packet)) {
    case SM_EVENT_JUST_WORKS_REQUEST: {
      const hci_con_handle_t handle = sm_event_just_works_request_get_handle(packet);
      if (pairing.allowed(time_us_64(), bonds())) {
        sm_just_works_confirm(handle);
      } else {
        sm_bonding_decline(handle);
        // A stranger cannot keep a link busy (section 3.2); the loop
        // disconnects it, after the refusal has gone out.
        if (Link* link = link_of(handle)) link->refused = true;
      }
      break;
    }
    case SM_EVENT_PAIRING_COMPLETE:
      if (sm_event_pairing_complete_get_status(packet) == ERROR_CODE_SUCCESS) {
        paired = true;
      } else {
        refuse_unless_pairing(sm_event_pairing_complete_get_handle(packet));
      }
      break;
    case SM_EVENT_REENCRYPTION_COMPLETE:
      // A host that lost its bond (or a stranger posing as a bonded one):
      // it cannot pair again outside the window.
      if (sm_event_reencryption_complete_get_status(packet) != ERROR_CODE_SUCCESS) {
        refuse_unless_pairing(sm_event_reencryption_complete_get_handle(packet));
      }
      break;
    default:
      break;
  }
}

// --- The loop (core 0) ---------------------------------------------------

void open_stream(Stream& stream, osc::ConnId conn) {
  stream.conn = conn;
  stream.lines.clear();
  stream.outbox.clear();
  stream.cut = false;
  post(HostMessage::Kind::Opened, Transport::Ble, conn);
}

void close_stream(Stream& stream) {
  post(HostMessage::Kind::Closed, Transport::Ble, stream.conn);
  stream.conn = 0;
  stream.outbox.clear();
  stream.cut = false;
}

/// The streams as the links are now: a change lost in a full ring (or not
/// taken yet) is found here, so the device never keeps a link that is gone
/// or misses one that is there.
void follow_links() {
  osc::ConnId now[kLinks] = {};
  bool on = false;
  {
    StackLock lock;
    for (int i = 0; i < kLinks; ++i) now[i] = links[i].subscribed ? links[i].conn : 0;
    on = switched_on;
  }
  for (int i = 0; i < kLinks; ++i) {
    Stream& stream = streams[i];
    if (stream.conn != 0 && stream.conn != now[i]) close_stream(stream);
    if (on && now[i] != 0 && stream.conn == 0) open_stream(stream, now[i]);
  }
}

void take_from_host() {
  follow_links();
  bool on = false;
  {
    StackLock lock;
    on = switched_on;
  }
  FromHost item;
  while (from_host.pop(item)) {
    if (item.slot >= kLinks) continue;
    Stream& stream = streams[item.slot];
    switch (item.kind) {
      case FromHost::Kind::Opened:
        // Opened by follow_links already, or Bluetooth is off.
        if (!on || stream.conn == item.conn) break;
        if (stream.conn != 0) close_stream(stream);
        open_stream(stream, item.conn);
        break;
      case FromHost::Kind::Closed:
        if (stream.conn == item.conn) close_stream(stream);
        break;
      case FromHost::Kind::Data: {
        // Only for the link's connection, and never while Bluetooth is off.
        if (!on || stream.conn != item.conn) break;
        const osc::ConnId conn = item.conn;
        stream.lines.feed(item.data, item.length, [conn](std::string_view line) {
          post(HostMessage::Kind::Line, Transport::Ble, conn, line);
        });
        break;
      }
    }
  }
}

/// As many whole lines of each text the device handed on as fit, none
/// after the first left out: after START the response and the first
/// events go out, and the host sends START again for the rest.
void take_output() {
  std::string chunk;
  osc::ConnId conn = 0;
  bool first = false;
  while (take_ble_output(conn, chunk, first)) {
    for (Stream& stream : streams) {
      if (stream.conn == 0 || stream.conn != conn) continue;
      if (first) stream.cut = false;
      if (!stream.cut && stream.outbox.add_lines(chunk) < chunk.size()) stream.cut = true;
    }
  }
}

/// Under the lock: notifications for each subscribed link, as far as
/// BTstack takes them.
void send(Stream& stream, Link& link) {
  if (stream.conn == 0) return;
  if (!link.subscribed || link.conn != stream.conn) {
    // Gone meanwhile; its Closed is on the way.
    stream.outbox.clear();
    return;
  }
  char piece[kMaxPiece];
  const std::size_t size = std::min(kMaxPiece, osc::ble::piece_size(link.mtu));
  while (att_server_can_send_packet_now(link.handle)) {
    const std::size_t n = stream.outbox.peek(piece, size);
    if (n == 0) break;
    if (att_server_notify(link.handle, from_device_handle, reinterpret_cast<uint8_t*>(piece),
                          static_cast<uint16_t>(n)) != ERROR_CODE_SUCCESS) {
      break;
    }
    stream.outbox.drop(n);
  }
}

void disconnect(Link& link) {
  gap_disconnect(link.handle);
  link.refused = false;
  // Not again at once, should the disconnection take a while.
  link.subscribe_by = time_us_64() + osc::ble::Pairing::kSubscribe;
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
  // Section 3.2: ask for security as soon as a link is made.
  sm_set_request_security(true);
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
  // the uid and the name in the scan response.
  advertisement[0] = 2;
  advertisement[1] = BLUETOOTH_DATA_TYPE_FLAGS;
  advertisement[2] = 0x06;  // LE General Discoverable, no BR/EDR
  advertisement[3] = 17;
  advertisement[4] = BLUETOOTH_DATA_TYPE_COMPLETE_LIST_OF_128_BIT_SERVICE_CLASS_UUIDS;
  reverse_128(service.data(), advertisement + 5);
  bd_addr_t nobody = {};
  // BTstack advertises on while fewer links are connected.
  gap_set_max_number_peripheral_connections(kLinks);
  gap_advertisements_set_params(kAdvertiseMin, kAdvertiseMax, 0, 0, nobody, 0x07, 0x00);
  gap_advertisements_set_data(sizeof advertisement, advertisement);
  set_scan_response();
  gap_advertisements_enable(1);
  hci_power_control(HCI_POWER_ON);
}

void ble_step() {
  if (!started) return;
  take_from_host();
  take_output();
  bool newly_paired = false;
  {
    StackLock lock;
    const osc::Micros now = time_us_64();
    for (int i = 0; i < kLinks; ++i) {
      Link& link = links[i];
      if (link.handle == HCI_CON_HANDLE_INVALID) continue;
      if (link.refused || (!link.subscribed && now >= link.subscribe_by)) {
        disconnect(link);
        continue;
      }
      send(streams[i], link);
    }
    newly_paired = paired;
    paired = false;
  }
  if (newly_paired) log("warn", "a host paired over Bluetooth");
}

void ble_close(osc::ConnId conn) {
  if (!started) return;
  // What the device sent before it ended the link goes first, as far as
  // BTstack takes it now.
  take_output();
  StackLock lock;
  for (int i = 0; i < kLinks; ++i) {
    Link& link = links[i];
    if (!link.subscribed || link.conn != conn) continue;
    send(streams[i], link);
    gap_disconnect(link.handle);
  }
}

void ble_switch(bool on) {
  if (!started) return;
  {
    StackLock lock;
    if (on == switched_on) return;
    switched_on = on;
    gap_advertisements_enable(on ? 1 : 0);
    if (!on) {
      for (Link& link : links) {
        if (link.handle != HCI_CON_HANDLE_INVALID) gap_disconnect(link.handle);
      }
    }
  }
  log("info", on ? "Bluetooth LE on again" : "Bluetooth LE off while a host is active over another link");
}

bool ble_connected() {
  if (!started) return false;
  StackLock lock;
  return std::any_of(std::begin(links), std::end(links),
                     [](const Link& link) { return link.subscribed; });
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
  const osc::Micros now = time_us_64();
  pairing.open(now);
  // A link made just before has the window's time too.
  for (Link& link : links) {
    if (link.handle == HCI_CON_HANDLE_INVALID || link.subscribed) continue;
    link.subscribe_by = std::max(link.subscribe_by, now + pairing.subscribe_within(now));
  }
}

void ble_forget_bonds() {
  if (!started) {
    // BTstack does not run: its store goes with both banks.
    erase_bonds();
    return;
  }
  StackLock lock;
  for (Link& link : links) {
    if (link.handle != HCI_CON_HANDLE_INVALID) gap_disconnect(link.handle);
  }
  for (int i = 0; i < le_device_db_max_count(); ++i) {
    int type = BD_ADDR_TYPE_UNKNOWN;
    le_device_db_info(i, &type, nullptr, nullptr);
    if (type != BD_ADDR_TYPE_UNKNOWN) le_device_db_remove(i);
  }
}

}  // namespace osc
