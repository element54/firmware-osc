// SPDX-License-Identifier: GPL-3.0-or-later

#include "ethernet.hpp"

#include <atomic>

#include "discovery.hpp"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_eth.h"
#include "esp_eth_mac_w5500.h"
#include "esp_eth_phy_w5500.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "esp_timer.h"
#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "lwip/prot/dhcp.h"
#include "lwip/sockets.h"
#include "lwip/timeouts.h"

namespace osc {

namespace {

constexpr const char* kTag = "osc-eth";

#if CONFIG_OSC_BOARD_WAVESHARE_ETH_8DI_8RO
// As in Waveshare's demo (WS_ETH.h) and the board's wiki page.
constexpr gpio_num_t kSclk = GPIO_NUM_15;
constexpr gpio_num_t kMiso = GPIO_NUM_14;
constexpr gpio_num_t kMosi = GPIO_NUM_13;
constexpr gpio_num_t kSelect = GPIO_NUM_16;
constexpr gpio_num_t kInterrupt = GPIO_NUM_12;
constexpr gpio_num_t kReset = GPIO_NUM_39;
#else
#error "No Ethernet pins for this board"
#endif
constexpr spi_host_device_t kSpi = SPI2_HOST;
/// As in Waveshare's demo; the pins go through the GPIO matrix.
constexpr int kSpiHz = 20'000'000;
/// Below the core task (main.cpp), so that frames never keep it waiting.
constexpr uint32_t kReceivePriority = 8;
/// How often the chip is asked for its link.
constexpr uint32_t kLinkPeriodMs = 1000;
/// How often `watch` looks at the interface.
constexpr uint32_t kWatchMs = 250;

esp_netif_t* interface;

std::atomic<bool> present{false};
std::atomic<bool> link_up{false};
std::atomic<bool> has_address{false};

/// The link-local address while DHCP gives none; not with a fixed one. In
/// the TCP/IP task only, once started. lwIP's own AUTOIP is not used: it
/// would apply to Wi-Fi too, and needs the slow conflict detection for
/// every DHCP lease.
std::optional<osc::LinkLocalFallback> fallback;
/// The address probed last.
ip4_addr_t probed = {0};

/// Whether another device answered for `probed`: its entry in the ARP table
/// is only complete then.
bool answered(netif* eth) {
  if (ip4_addr_isany_val(probed)) return false;
  eth_addr* mac;
  const ip4_addr_t* address;
  return etharp_find_addr(eth, &probed, &mac, &address) >= 0;
}

/// Whether the DHCP client is checking an address offered to it. lwIP ends
/// that check when the interface's address changes, and DHCP would hang.
bool dhcp_checks(netif* eth) {
  const dhcp* client = netif_dhcp_data(eth);
  return client != nullptr && client->state == DHCP_STATE_CHECKING;
}

/// Keeps `link_up` and `has_address` and falls back to a link-local
/// address, in the TCP/IP task.
void watch(void*) {
  sys_timeout(kWatchMs, watch, nullptr);
  auto* eth = static_cast<netif*>(esp_netif_get_netif_impl(interface));
  if (eth == nullptr) return;
  const bool up = netif_is_up(eth) && netif_is_link_up(eth);
  const uint32_t address = up ? lwip_ntohl(ip4_addr_get_u32(netif_ip4_addr(eth))) : 0;
  link_up = up;
  has_address = address != 0;
  if (!fallback) return;
  using Step = osc::LinkLocalFallback::Step;
  const Step step =
      fallback->update(up, address, answered(eth), static_cast<osc::Micros>(esp_timer_get_time()));
  switch (step.kind) {
    case Step::Kind::None: break;
    case Step::Kind::Probe:
      ip4_addr_set_u32(&probed, lwip_htonl(step.address));
      etharp_query(eth, &probed, nullptr);
      break;
    case Step::Kind::Take: {
      if (dhcp_checks(eth)) break;
      ip4_addr_t own;
      ip4_addr_t netmask;
      const ip4_addr_t no_gateway = {0};
      ip4_addr_set_u32(&own, lwip_htonl(step.address));
      ip4_addr_set_u32(&netmask, lwip_htonl(osc::kLinkLocalNetmask));
      // Announced by ARP, and to `on_address` as any other.
      netif_set_addr(eth, &own, &netmask, &no_gateway);
      break;
    }
  }
}

// --- The chip and the interface ---------------------------------------------

void on_address(void*, esp_event_base_t, int32_t, void* data) {
  const auto* got = static_cast<ip_event_got_ip_t*>(data);
  ESP_LOGW(kTag, "Ethernet has the address " IPSTR, IP2STR(&got->ip_info.ip));
  announce();
}

/// The driver of the W5500, installed; null if the chip does not answer.
esp_eth_handle_t install_chip() {
  spi_bus_config_t bus = {};
  bus.sclk_io_num = kSclk;
  bus.miso_io_num = kMiso;
  bus.mosi_io_num = kMosi;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  if (spi_bus_initialize(kSpi, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return nullptr;

  spi_device_interface_config_t device = {};
  device.mode = 0;
  device.clock_speed_hz = kSpiHz;
  device.queue_size = 16;
  device.spics_io_num = kSelect;
  eth_w5500_config_t chip = ETH_W5500_DEFAULT_CONFIG(kSpi, &device);
  // Through the GPIO interrupt service GpioHardware installed (board.cpp);
  // the handler only wakes the driver's task.
  chip.base.int_gpio_num = kInterrupt;
  eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
  mac_config.rx_task_prio = kReceivePriority;
  eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
  phy_config.reset_gpio_num = kReset;
  esp_eth_mac_t* mac = esp_eth_mac_new_w5500(&chip, &mac_config);
  esp_eth_phy_t* phy = esp_eth_phy_new_w5500(&phy_config);
  esp_eth_handle_t handle = nullptr;
  if (mac != nullptr && phy != nullptr) {
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
    config.check_link_period_ms = kLinkPeriodMs;
    if (esp_eth_driver_install(&config, &handle) == ESP_OK) return handle;
  }
  if (mac != nullptr) mac->del(mac);
  if (phy != nullptr) phy->del(phy);
  spi_bus_free(kSpi);
  return nullptr;
}

bool start_interface(esp_eth_handle_t chip, const std::string& host_name,
                     const std::optional<FixedAddress>& fixed) {
  // The W5500 has no MAC address of its own: one of the ESP32's.
  uint8_t mac_address[6];
  if (esp_read_mac(mac_address, ESP_MAC_ETH) != ESP_OK) return false;
  if (esp_eth_ioctl(chip, ETH_CMD_S_MAC_ADDR, mac_address) != ESP_OK) return false;
  const esp_netif_config_t config = ESP_NETIF_DEFAULT_ETH();
  interface = esp_netif_new(&config);
  if (interface == nullptr) return false;
  esp_eth_netif_glue_handle_t glue = esp_eth_new_netif_glue(chip);
  if (glue == nullptr || esp_netif_attach(interface, glue) != ESP_OK) return false;
  esp_netif_set_hostname(interface, host_name.c_str());
  if (fixed) {
    esp_netif_ip_info_t info = {};
    info.ip.addr = htonl(fixed->address);
    info.netmask.addr = htonl(fixed->netmask);
    info.gw.addr = htonl(fixed->gateway);
    esp_netif_dhcpc_stop(interface);
    if (esp_netif_set_ip_info(interface, &info) != ESP_OK) return false;
  } else {
    fallback.emplace(mac_address);
  }
  esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_address, nullptr);
  return esp_eth_start(chip) == ESP_OK;
}

}  // namespace

void start_ethernet(const std::string& host_name, const std::optional<FixedAddress>& fixed) {
  const esp_eth_handle_t chip = install_chip();
  if (chip == nullptr) {
    ESP_LOGE(kTag, "the Ethernet chip does not answer: going on without it");
    return;
  }
  if (!start_interface(chip, host_name, fixed)) {
    ESP_LOGE(kTag, "Ethernet does not start: going on without it");
    return;
  }
  esp_netif_tcpip_exec(
      [](void*) -> esp_err_t {
        watch(nullptr);
        return ESP_OK;
      },
      nullptr);
  present = true;
}

Cable ethernet_cable() {
  return {present.load(), link_up.load(), has_address.load()};
}

bool over_ethernet(int socket) {
  if (!present.load()) return false;
  sockaddr_in local = {};
  socklen_t length = sizeof local;
  esp_netif_ip_info_t own = {};
  return getsockname(socket, reinterpret_cast<sockaddr*>(&local), &length) == 0 &&
         esp_netif_get_ip_info(interface, &own) == ESP_OK && own.ip.addr != 0 &&
         local.sin_addr.s_addr == own.ip.addr;
}

}  // namespace osc
