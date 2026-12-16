// SPDX-License-Identifier: MIT

#include "ble.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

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
#include "nvs.h"
#include "osc/ble.hpp"
#include "osc/outbox.hpp"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

extern "C" void ble_store_config_init(void);

namespace osc {

namespace {

constexpr const char* kTag = "osc-ble";
constexpr uint16_t kNoHandle = BLE_HS_CONN_HANDLE_NONE;
/// Links at once (CONFIG_BT_NIMBLE_MAX_CONNECTIONS): those kept and one
/// to make room with (ble.hpp).
constexpr int kLinks = CONFIG_BT_NIMBLE_MAX_CONNECTIONS;
/// NimBLE asks for the MTU of sdkconfig.defaults; the pieces are sized for
/// the core's.
static_assert(CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU == osc::ble::kPreferredMtu,
              "CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU is osc::ble::kPreferredMtu");

osc::Identity me;
/// The advertised name, "OSRP <name>" or "OSRP <uid>".
std::string device_name;

ble_uuid128_t service_uuid;
ble_uuid128_t to_device_uuid;
ble_uuid128_t from_device_uuid;
uint16_t to_device_handle;
uint16_t from_device_handle;
ble_gatt_chr_def characteristics[3];
ble_gatt_svc_def services[2];

uint8_t own_address_type;
std::atomic<bool> started{false};
std::atomic<bool> synced{false};
/// Off while osc::RadioPlan wants Bluetooth LE off.
std::atomic<bool> powered{true};
std::atomic<int> bonds{0};

/// A link from a central. Written in the NimBLE host task, read in the core
/// task, under `links_lock`.
struct Link {
  uint16_t handle = kNoHandle;
  osc::ConnId id = kNoConn;
  bool subscribed = false;
  uint16_t mtu = osc::ble::kMinMtu;
  /// Disconnected if not subscribed by then.
  osc::Micros deadline = 0;
  bool encrypted = false;
  /// Disconnected if not encrypted by then while pairing is not allowed.
  osc::Micros encrypt_by = 0;
};
/// How long a link has to encrypt with its bond after the security
/// request. NimBLE refuses a pairing request without an event while
/// pairing is not allowed (`sm_sec_lvl` 1), so a stranger is found out
/// only by this. 5 s, not less: some bonded centrals encrypt only after
/// service discovery, on a slow connection interval. Outside the pairing
/// window it ends with the subscribe deadline; it matters for a link made
/// in the window once the window has closed.
constexpr osc::Micros kEncryptWithin = 5'000'000;
/// A deadline that has passed and been acted on.
constexpr osc::Micros kDone = UINT64_MAX;
std::mutex links_lock;
Link links[kLinks];
osc::ConnId next_id = 0;
/// Guards `device_name` too.
std::mutex name_lock;

std::mutex pairing_lock;
osc::ble::Pairing pairing;

// Only in the NimBLE host task: one per link, by its slot.
LineSplitter lines[kLinks];

// Only in the core task: what waits for each link.
struct Queued {
  osc::ConnId id = kNoConn;
  osc::Outbox<4096> outbox;
};
Queued queued[kLinks];

osc::Micros now() {
  return static_cast<osc::Micros>(esp_timer_get_time());
}

bool pairing_allowed() {
  std::lock_guard<std::mutex> guard(pairing_lock);
  return pairing.allowed(now(), static_cast<std::size_t>(bonds.load()));
}

osc::Micros subscribe_within() {
  std::lock_guard<std::mutex> guard(pairing_lock);
  return pairing.subscribe_within(now());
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

/// The slot of the link `handle`, or -1; under `links_lock`.
int slot_of(uint16_t handle) {
  for (int i = 0; i < kLinks; ++i) {
    if (links[i].handle == handle) return i;
  }
  return -1;
}

int connected_links() {
  std::lock_guard<std::mutex> guard(links_lock);
  int count = 0;
  for (const Link& link : links) count += link.handle != kNoHandle ? 1 : 0;
  return count;
}

void disconnect_all() {
  std::vector<uint16_t> handles;
  {
    std::lock_guard<std::mutex> guard(links_lock);
    for (const Link& link : links) {
      if (link.handle != kNoHandle) handles.push_back(link.handle);
    }
  }
  for (uint16_t handle : handles) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
}

int access(uint16_t conn_handle, uint16_t, ble_gatt_access_ctxt* context, void*) {
  if (context->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_READ_NOT_PERMITTED;
  int slot;
  {
    std::lock_guard<std::mutex> guard(links_lock);
    slot = slot_of(conn_handle);
    // Before the host subscribed, nothing it writes could be answered.
    if (slot < 0 || !links[slot].subscribed) return 0;
  }
  char buffer[512];
  uint16_t length = 0;
  if (ble_hs_mbuf_to_flat(context->om, buffer, sizeof buffer, &length) != 0) {
    return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  }
  lines[slot].feed(buffer, length);
  return 0;
}

int on_gap_event(ble_gap_event* event, void*);

void advertise() {
  if (!synced.load() || !powered.load() || connected_links() >= kLinks) return;
  std::string name;
  {
    std::lock_guard<std::mutex> guard(name_lock);
    name = device_name;
  }
  ble_gap_adv_stop();

  // The service in the advertisement, so hosts find OSRP devices by it;
  // the uid and the name in the scan response (section 3.2).
  ble_hs_adv_fields fields = {};
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  fields.uuids128 = &service_uuid;
  fields.num_uuids128 = 1;
  fields.uuids128_is_complete = 1;
  int rc = ble_gap_adv_set_fields(&fields);
  const std::vector<uint8_t> response = osc::ble::scan_response(me.uid, name);
  if (rc == 0) rc = ble_gap_adv_rsp_set_data(response.data(), static_cast<int>(response.size()));

  ble_gap_adv_params params = {};
  params.conn_mode = BLE_GAP_CONN_MODE_UND;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  if (rc == 0) {
    rc = ble_gap_adv_start(own_address_type, nullptr, BLE_HS_FOREVER, &params, on_gap_event,
                           nullptr);
  }
  if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGE(kTag, "cannot advertise (%d)", rc);
}

/// Disconnects `handle` if pairing is not allowed now: a central without a
/// bond, found out by a failed encryption or pairing (section 3.2).
void refuse_stranger(uint16_t handle) {
  if (!pairing_allowed()) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
}

int on_gap_event(ble_gap_event* event, void*) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
      if (event->connect.status != 0) {
        advertise();
        return 0;
      }
      const uint16_t handle = event->connect.conn_handle;
      if (!powered.load()) {
        ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
      }
      bool placed = false;
      {
        std::lock_guard<std::mutex> guard(links_lock);
        const int slot = slot_of(kNoHandle);
        if (slot >= 0) {
          Link& link = links[slot];
          link.handle = handle;
          link.id = static_cast<osc::ConnId>(kBleConns + next_id);
          next_id = static_cast<osc::ConnId>((next_id + 1) % kConnsPerRange);
          link.subscribed = false;
          link.mtu = osc::ble::kMinMtu;
          link.deadline = now() + subscribe_within();
          link.encrypted = false;
          link.encrypt_by = now() + kEncryptWithin;
          placed = true;
        }
      }
      if (!placed) {
        ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
        return 0;
      }
      gate_pairing();
      // Security at once: a bonded host encrypts, another one pairs, if it
      // may.
      ble_gap_security_initiate(handle);
      // Room for another link: advertise on.
      advertise();
      return 0;
    }

    case BLE_GAP_EVENT_DISCONNECT: {
      osc::ConnId closed = kNoConn;
      {
        std::lock_guard<std::mutex> guard(links_lock);
        const int slot = slot_of(event->disconnect.conn.conn_handle);
        if (slot >= 0) {
          if (links[slot].subscribed) closed = links[slot].id;
          links[slot] = Link{};
        }
      }
      if (closed != kNoConn) post(HostMessage::Kind::Closed, closed);
      advertise();
      return 0;
    }

    case BLE_GAP_EVENT_ADV_COMPLETE:
      advertise();
      return 0;

    case BLE_GAP_EVENT_MTU: {
      std::lock_guard<std::mutex> guard(links_lock);
      const int slot = slot_of(event->mtu.conn_handle);
      if (slot >= 0) links[slot].mtu = event->mtu.value;
      return 0;
    }

    case BLE_GAP_EVENT_SUBSCRIBE: {
      if (event->subscribe.attr_handle != from_device_handle) return 0;
      const uint16_t handle = event->subscribe.conn_handle;
      ble_gap_conn_desc description;
      const bool encrypted =
          ble_gap_conn_find(handle, &description) == 0 && description.sec_state.encrypted;
      const bool on = event->subscribe.cur_notify && encrypted;
      osc::ConnId opened = kNoConn;
      osc::ConnId closed = kNoConn;
      {
        std::lock_guard<std::mutex> guard(links_lock);
        const int slot = slot_of(handle);
        if (slot < 0) return 0;
        Link& link = links[slot];
        if (on && !link.subscribed) {
          link.subscribed = true;
          lines[slot].reset(link.id);
          opened = link.id;
        } else if (!on && link.subscribed) {
          // The connection ends; the link has to subscribe again in time,
          // under a new number.
          link.subscribed = false;
          closed = link.id;
          link.id = static_cast<osc::ConnId>(kBleConns + next_id);
          next_id = static_cast<osc::ConnId>((next_id + 1) % kConnsPerRange);
          link.deadline = now() + subscribe_within();
        }
      }
      // A new connection: active only with HELLO, as every connection.
      if (opened != kNoConn) post(HostMessage::Kind::Opened, opened);
      if (closed != kNoConn) post(HostMessage::Kind::Closed, closed);
      return 0;
    }

    case BLE_GAP_EVENT_ENC_CHANGE:
      if (event->enc_change.status != 0) {
        refuse_stranger(event->enc_change.conn_handle);
      } else {
        std::lock_guard<std::mutex> guard(links_lock);
        const int slot = slot_of(event->enc_change.conn_handle);
        if (slot >= 0) links[slot].encrypted = true;
      }
      return 0;

    case BLE_GAP_EVENT_PARING_COMPLETE:
      count_bonds();
      if (event->pairing_complete.status == 0) {
        ESP_LOGW(kTag, "a host paired");
      } else {
        refuse_stranger(event->pairing_complete.conn_handle);
      }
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
  started = true;
  nimble_port_freertos_init(host_task);
}

void ble_set_name(const std::string& name) {
  if (!started.load()) return;
  const std::string full = osc::advertised_name(me.uid, name);
  {
    std::lock_guard<std::mutex> guard(name_lock);
    if (full == device_name) return;
    device_name = full;
  }
  set_gap_name(full);
  advertise();
}

void ble_send(osc::ConnId conn, std::string_view text) {
  // As many whole lines from the front as fit: after START the response
  // and the first events go out even when every buffered event does not
  // fit, and the host sends START again for the rest.
  Queued* free_one = nullptr;
  for (Queued& q : queued) {
    if (q.id == conn) {
      q.outbox.add_lines(text);
      return;
    }
    if (q.id == kNoConn && free_one == nullptr) free_one = &q;
  }
  if (free_one == nullptr) return;
  free_one->id = conn;
  free_one->outbox.clear();
  free_one->outbox.add_lines(text);
}

void ble_pump() {
  if (!started.load()) return;
  gate_pairing();
  std::vector<uint16_t> late;
  const osc::Micros t = now();
  for (Queued& q : queued) {
    if (q.id == kNoConn) continue;
    uint16_t handle = kNoHandle;
    uint16_t mtu = osc::ble::kMinMtu;
    {
      std::lock_guard<std::mutex> guard(links_lock);
      for (const Link& link : links) {
        if (link.handle != kNoHandle && link.id == q.id && link.subscribed) {
          handle = link.handle;
          mtu = link.mtu;
        }
      }
    }
    if (handle == kNoHandle) {
      // The link is gone or no longer subscribed.
      q.id = kNoConn;
      q.outbox.clear();
      continue;
    }
    char piece[osc::ble::piece_size(osc::ble::kPreferredMtu)];
    const std::size_t size = std::min(sizeof piece, osc::ble::piece_size(mtu));
    for (;;) {
      const std::size_t n = q.outbox.peek(piece, size);
      if (n == 0) break;
      os_mbuf* om = ble_hs_mbuf_from_flat(piece, static_cast<uint16_t>(n));
      // No buffer free: the rest waits for the next round.
      if (om == nullptr) break;
      // Takes `om` whatever it answers.
      if (ble_gatts_notify_custom(handle, from_device_handle, om) != 0) break;
      q.outbox.drop(n);
    }
  }
  const bool may_pair = pairing_allowed();
  {
    std::lock_guard<std::mutex> guard(links_lock);
    for (Link& link : links) {
      if (link.handle == kNoHandle || link.deadline == kDone) continue;
      // Not subscribed in time, or a central without a bond that did not
      // encrypt while it may not pair (section 3.2).
      if (!link.subscribed &&
          (t > link.deadline || (!link.encrypted && !may_pair && t > link.encrypt_by))) {
        late.push_back(link.handle);
        // Once; the disconnect event clears the link.
        link.deadline = kDone;
      }
    }
  }
  for (uint16_t handle : late) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
}

void ble_power(bool on) {
  if (!started.load() || powered.exchange(on) == on) return;
  if (on) {
    ESP_LOGI(kTag, "Bluetooth LE on");
    advertise();
  } else {
    ESP_LOGI(kTag, "Bluetooth LE off");
    ble_gap_adv_stop();
    disconnect_all();
  }
}

void ble_open_pairing() {
  osc::Micros within;
  {
    std::lock_guard<std::mutex> guard(pairing_lock);
    pairing.open(now());
    within = pairing.subscribe_within(now());
  }
  // Links made before the window opened get its time too.
  std::lock_guard<std::mutex> guard(links_lock);
  for (Link& link : links) {
    if (link.handle == kNoHandle || link.subscribed || link.deadline == kDone) continue;
    link.deadline = std::max(link.deadline, now() + within);
  }
}

void ble_disconnect(osc::ConnId conn) {
  uint16_t handle = kNoHandle;
  {
    std::lock_guard<std::mutex> guard(links_lock);
    for (const Link& link : links) {
      if (link.handle != kNoHandle && link.id == conn) handle = link.handle;
    }
  }
  if (handle != kNoHandle) ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
}

void ble_forget_bonds() {
  if (started.load()) {
    disconnect_all();
    ble_store_clear();
  }
  // Also while NimBLE is not running (Bluetooth LE switched off by the
  // setting `radios`): its store in NVS.
  nvs_handle_t handle;
  if (nvs_open("nimble_bond", NVS_READWRITE, &handle) == ESP_OK) {
    nvs_erase_all(handle);
    nvs_commit(handle);
    nvs_close(handle);
  }
  bonds = 0;
}

}  // namespace osc
