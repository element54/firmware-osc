// SPDX-License-Identifier: GPL-3.0-or-later

#include "discovery.hpp"

#include <atomic>
#include <mutex>
#include <vector>

#include "esp_event.h"
#include "esp_netif.h"
#include "mdns.h"
#include "osc/name.hpp"
#include "osc/setup_page.hpp"

namespace osc {

namespace {

osc::Identity me;
std::string device_name;
std::mutex name_lock;
std::atomic<bool> announced{false};

}  // namespace

void start_network(const osc::Identity& identity, const std::string& name) {
  me = identity;
  device_name = name;
  esp_netif_init();
  esp_event_loop_create_default();
}

void announce() {
  if (announced.exchange(true)) return;
  std::string name;
  {
    std::lock_guard<std::mutex> guard(name_lock);
    name = device_name;
  }
  mdns_init();
  mdns_hostname_set(osc::host_name(me.uid).c_str());
  const std::string instance = osc::instance_name(me.uid, name);
  mdns_instance_name_set(instance.c_str());
  const std::vector<setup::TxtRecord> records = setup::txt_records(me, name);
  std::vector<mdns_txt_item_t> txt;
  for (const setup::TxtRecord& record : records) txt.push_back({record.key, record.value.c_str()});
  mdns_service_add(instance.c_str(), "_osrp", "_tcp", osc::kTcpPort, txt.data(), txt.size());
}

void announce_name(const std::string& name) {
  {
    std::lock_guard<std::mutex> guard(name_lock);
    device_name = name;
  }
  if (!announced) return;
  const std::string instance = osc::instance_name(me.uid, name);
  mdns_instance_name_set(instance.c_str());
  mdns_service_instance_name_set("_osrp", "_tcp", instance.c_str());
  if (name.empty()) {
    mdns_service_txt_item_remove("_osrp", "_tcp", "name");
  } else {
    mdns_service_txt_item_set("_osrp", "_tcp", "name", name.c_str());
  }
}

}  // namespace osc
