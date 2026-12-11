// SPDX-License-Identifier: GPL-3.0-or-later

#include "ble.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "messages.hpp"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "osc/ble.hpp"
#include "osc/outbox.hpp"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

extern "C" void ble_store_config_init(void);

namespace osc {

namespace {

constexpr const char* kTag = "osc-ble";
/// How long a connection may go without subscribing before it is ended.
constexpr uint64_t kSubscribeTimeoutUs = 30'000'000;
constexpr uint16_t kNoConnection = BLE_HS_CONN_HANDLE_NONE;

osc::Identity me;
std::mutex name_lock;
std::string device_name;

ble_uuid128_t service_uuid;
ble_uuid128_t to_device_uuid;
ble_uuid128_t from_device_uuid;
uint16_t to_device_handle;
uint16_t from_device_handle;
ble_gatt_chr_def characteristics[3];
ble_gatt_svc_def services[2];

uint8_t own_address_type;
std::atomic<bool> synced{false};
std::atomic<uint16_t> connection{kNoConnection};
std::atomic<bool> subscribed{false};
std::atomic<uint16_t> mtu{osc::ble::kMinMtu};
std::atomic<int> bonds{0};
esp_timer_handle_t subscribe_timer;

std::mutex pairing_lock;
osc::ble::Pairing pairing;

// Only in the NimBLE host task.
LineSplitter lines(Source::Ble);

// Only in the core task.
osc::Outbox<4096> outbox;

osc::Micros now() {
  return static_cast<osc::Micros>(esp_timer_get_time());
}

bool pairing_allowed() {
  std::lock_guard<std::mutex> guard(pairing_lock);
  return pairing.allowed(now(), static_cast<std::size_t>(bonds.load()));
}

/// Security level 1 makes NimBLE refuse every pairing request; 0 is its
/// default, where Just Works is taken. Encryption with a stored bond works
/// in both.
void gate_pairing() {
  ble_hs_cfg.sm_sec_lvl = pairing_allowed() ? 0 : 1;
}

void count_bonds() {
  int count = 0;
  if (ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC, &count) == 0) bonds = count;
}

void to_nimble(const char* text, ble_uuid128_t& uuid) {
  osc::ble::Uuid bytes{};
  osc::ble::parse_uuid(text, bytes);
  uuid.u.type = BLE_UUID_TYPE_128;
  // NimBLE keeps UUIDs little-endian.
  std::reverse_copy(bytes.begin(), bytes.end(), uuid.value);
}

int access(uint16_t conn_handle, uint16_t, ble_gatt_access_ctxt* context, void*) {
  if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_READ_NOT_PERMITTED;
  // Before the host subscribed, nothing it writes could be answered.
  if (conn_handle != connection.load() || !subscribed.load()) return 0;
  char buffer[512];
  uint16_t length = 0;
  if (ble_hs_mbuf_to_flat(context->om, buffer, sizeof buffer, &length) != 0) {
    return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  }
  lines.feed(buffer, length);
  return 0;
}

int on_gap_event(ble_gap_event* event, void*);

void advertise() {
  if (!synced.load() || connection.load() != kNoConnection) return;
  std::string name;
  {
    std::lock_guard<std::mutex> guard(name_lock);
    name = device_name;
  }
  ble_gap_adv_stop();

  // The service in the advertisement, so hosts find OSRP devices by it;
  // the name in the scan response, where it has room.
  ble_hs_adv_fields fields = {};
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  fields.uuids128 = &service_uuid;
  fields.num_uuids128 = 1;
  fields.uuids128_is_complete = 1;
  int rc = ble_gap_adv_set_fields(&fields);
  ble_hs_adv_fields response = {};
  const std::string_view shown = osc::cut_utf8(name, osc::ble::kMaxAdvertisedName);
  response.name = reinterpret_cast<const uint8_t*>(shown.data());
  response.name_len = static_cast<uint8_t>(shown.size());
  response.name_is_complete = shown.size() == name.size() ? 1 : 0;
  if (rc == 0) rc = ble_gap_adv_rsp_set_fields(&response);

  ble_gap_adv_params params = {};
  params.conn_mode = BLE_GAP_CONN_MODE_UND;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  if (rc == 0) {
    rc = ble_gap_adv_start(own_address_type, nullptr, BLE_HS_FOREVER, &params, on_gap_event,
                           nullptr);
  }
  if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGE(kTag, "cannot advertise (%d)", rc);
}

void end_subscription() {
  if (subscribed.exchange(false)) post(HostMessage::Kind::Closed, Source::Ble);
}

int on_gap_event(ble_gap_event* event, void*) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (event->connect.status != 0) {
        advertise();
        return 0;
      }
      connection = event->connect.conn_handle;
      mtu = osc::ble::kMinMtu;
      gate_pairing();
      esp_timer_stop(subscribe_timer);
      esp_timer_start_once(subscribe_timer, kSubscribeTimeoutUs);
      return 0;

    case BLE_GAP_EVENT_DISCONNECT:
      esp_timer_stop(subscribe_timer);
      end_subscription();
      connection = kNoConnection;
      advertise();
      return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
      advertise();
      return 0;

    case BLE_GAP_EVENT_MTU:
      if (event->mtu.conn_handle == connection.load()) mtu = event->mtu.value;
      return 0;

    case BLE_GAP_EVENT_SUBSCRIBE: {
      if (event->subscribe.attr_handle != from_device_handle ||
          event->subscribe.conn_handle != connection.load()) {
        return 0;
      }
      ble_gap_conn_desc description;
      const bool encrypted = ble_gap_conn_find(event->subscribe.conn_handle, &description) == 0 &&
                             description.sec_state.encrypted;
      if (event->subscribe.cur_notify && encrypted) {
        esp_timer_stop(subscribe_timer);
        lines.clear();
        if (!subscribed.exchange(true)) {
          // A new host: it takes over, as a new TCP connection does.
          post(HostMessage::Kind::Opened, Source::Ble);
        }
      } else {
        end_subscription();
      }
      return 0;
    }

    case BLE_GAP_EVENT_PARING_COMPLETE:
      count_bonds();
      if (event->pairing_complete.status == 0) ESP_LOGW(kTag, "a host paired");
      return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // A bonded host that lost its keys pairs again only while pairing is
      // allowed; the old bond goes first.
      if (!pairing_allowed()) return BLE_GAP_REPEAT_PAIRING_IGNORE;
      ble_gap_conn_desc description;
      if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &description) == 0) {
        ble_store_util_delete_peer(&description.peer_id_addr);
      }
      count_bonds();
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }

    default:
      return 0;
  }
}

void subscribe_timed_out(void*) {
  const uint16_t handle = connection.load();
  if (handle != kNoConnection && !subscribed.load()) {
    ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
  }
}

void on_sync() {
  ble_hs_util_ensure_addr(0);
  if (ble_hs_id_infer_auto(0, &own_address_type) != 0) {
    ESP_LOGE(kTag, "no Bluetooth address");
    return;
  }
  count_bonds();
  synced = true;
  advertise();
}

void on_reset(int reason) {
  synced = false;
  ESP_LOGW(kTag, "Bluetooth stack reset (%d)", reason);
}

void host_task(void*) {
  nimble_port_run();
  nimble_port_freertos_deinit();
}

void set_gap_name(const std::string& name) {
  const std::string_view gap_name = osc::cut_utf8(name, CONFIG_BT_NIMBLE_GAP_DEVICE_NAME_MAX_LEN);
  ble_svc_gap_device_name_set(std::string(gap_name).c_str());
}

}  // namespace

void start_ble(const osc::Identity& identity, const std::string& name) {
  me = identity;
  device_name = osc::advertised_name(me.uid, name);
  if (nimble_port_init() != ESP_OK) {
    ESP_LOGE(kTag, "cannot start Bluetooth");
    return;
  }
  ble_hs_cfg.sync_cb = on_sync;
  ble_hs_cfg.reset_cb = on_reset;
  // With every bond slot taken, the oldest bond makes room.
  ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
  // Just Works: no display, no keys. Bonded, with the keys to find the
  // host again under a private address.
  ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 0;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_sec_lvl = 1;

  to_nimble(osc::ble::kService, service_uuid);
  to_nimble(osc::ble::kToDevice, to_device_uuid);
  to_nimble(osc::ble::kFromDevice, from_device_uuid);
  std::memset(characteristics, 0, sizeof characteristics);
  characteristics[0].uuid = &to_device_uuid.u;
  characteristics[0].access_cb = access;
  characteristics[0].flags = BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC;
  characteristics[0].val_handle = &to_device_handle;
  characteristics[1].uuid = &from_device_uuid.u;
  characteristics[1].access_cb = access;
  // Subscribing (writing the CCCD) needs the encrypted link as well.
  characteristics[1].flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC;
  characteristics[1].val_handle = &from_device_handle;
  std::memset(services, 0, sizeof services);
  services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  services[0].uuid = &service_uuid.u;
  services[0].characteristics = characteristics;

  ble_svc_gap_init();
  ble_svc_gatt_init();
  if (ble_gatts_count_cfg(services) != 0 || ble_gatts_add_svcs(services) != 0) {
    ESP_LOGE(kTag, "cannot add the OSRP service");
    return;
  }
  set_gap_name(device_name);
  ble_store_config_init();

  esp_timer_create_args_t timer = {};
  timer.callback = subscribe_timed_out;
  timer.name = "osc-ble-sub";
  esp_timer_create(&timer, &subscribe_timer);

  nimble_port_freertos_init(host_task);
}

void ble_set_name(const std::string& name) {
  const std::string full = osc::advertised_name(me.uid, name);
  {
    std::lock_guard<std::mutex> guard(name_lock);
    if (full == device_name) return;
    device_name = full;
  }
  set_gap_name(full);
  advertise();
}

void ble_send(std::string_view text) {
  if (subscribed.load()) outbox.add(text);
}

void ble_pump() {
  gate_pairing();
  if (!subscribed.load()) {
    outbox.clear();
    return;
  }
  const uint16_t handle = connection.load();
  char piece[osc::ble::piece_size(osc::ble::kPreferredMtu)];
  const std::size_t size = std::min(sizeof piece, osc::ble::piece_size(mtu.load()));
  for (;;) {
    const std::size_t n = outbox.peek(piece, size);
    if (n == 0) return;
    os_mbuf* om = ble_hs_mbuf_from_flat(piece, static_cast<uint16_t>(n));
    // No buffer free: the rest waits for the next round.
    if (om == nullptr) return;
    // Takes `om` whatever it answers.
    if (ble_gatts_notify_custom(handle, from_device_handle, om) != 0) return;
    outbox.drop(n);
  }
}

void ble_open_pairing() {
  std::lock_guard<std::mutex> guard(pairing_lock);
  pairing.open(now());
}

void ble_disconnect() {
  const uint16_t handle = connection.load();
  if (handle != kNoConnection) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
}

void ble_forget_bonds() {
  const uint16_t handle = connection.load();
  if (handle != kNoConnection) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
  ble_store_clear();
  bonds = 0;
}

}  // namespace osc
