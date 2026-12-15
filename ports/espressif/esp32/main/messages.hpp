// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the tasks around the OSC core hand it. One task, the core task in
// main.cpp, owns the osc::Device; everything else reaches it through
// queues and wakes it with a task notification:
//
// - input edges, from the GPIO interrupt (small items, many of them);
// - lines and connection changes, from USB, TCP and Bluetooth LE, and log
//   messages;
// - changes made at the device itself: the setup page and the BOOT button.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "osc/device.hpp"
#include "osc/line.hpp"
#include "osc/line_reader.hpp"
#include "osc/radios.hpp"

namespace osc {

/// Connections are numbered by their transport (osc::ConnId): USB is 1,
/// each TCP connection and Bluetooth LE link gets a number of its own from
/// its range, unique while it is open; TCP has one range for Wi-Fi and one
/// for Ethernet. 0 is none (log messages).
constexpr osc::ConnId kNoConn = 0;
constexpr osc::ConnId kUsbConn = 1;
constexpr osc::ConnId kWifiConns = 0x1000;
constexpr osc::ConnId kBleConns = 0x2000;
constexpr osc::ConnId kEthConns = 0x3000;
/// Numbers in each range, used in turn.
constexpr osc::ConnId kConnsPerRange = 0x1000;

/// What a connection runs over, also once it is closed.
inline osc::Medium medium_of(osc::ConnId conn) {
  return conn >= kEthConns    ? osc::Medium::Ethernet
         : conn >= kBleConns  ? osc::Medium::Ble
         : conn >= kWifiConns ? osc::Medium::Wifi
                              : osc::Medium::Usb;
}

/// The same as the device knows it.
inline osc::Transport transport_of(osc::ConnId conn) {
  switch (medium_of(conn)) {
    case osc::Medium::Ethernet:
    case osc::Medium::Wifi: return osc::Transport::Tcp;
    case osc::Medium::Ble: return osc::Transport::Ble;
    case osc::Medium::Usb: break;
  }
  return osc::Transport::Serial;
}

struct EdgeMessage {
  int64_t at;  // esp_timer time, µs since boot
  uint8_t pin;
  uint8_t level;  // 0 or 1
};

struct HostMessage {
  enum class Kind : uint8_t { Line, Opened, Closed, Log };
  Kind kind;
  /// For `Log`: 'E', 'W', 'I' or 'D'.
  char level;
  osc::ConnId conn;
  uint16_t length;
  char text[osc::kMaxLine + 1];
};

/// A change at the device itself, carried out by the core task.
struct DeviceRequest {
  enum class Kind : uint8_t {
    /// The setup page: a new Wi-Fi network (`ssid`, `password`).
    WifiNetwork,
    /// BOOT held 5 s: the settings back to their defaults, the bonds
    /// forgotten, then a restart.
    Reset,
    /// BOOT pressed: an action at the device (`Device::act`).
    Act,
  };
  Kind kind;
  std::string ssid;
  std::string password;
  /// Set by the core: done, or why not.
  bool ok = false;
  std::string why;
  /// Given by the core once it is done; null if nobody waits.
  SemaphoreHandle_t done = nullptr;
};

/// The queues and the task they wake; set up by main.cpp before any task
/// starts.
struct Channels {
  QueueHandle_t edges;
  QueueHandle_t hosts;
  /// DeviceRequest pointers.
  QueueHandle_t requests;
  TaskHandle_t core;
};
extern Channels channels;

/// Hands the core a line, a connection change or a log message; drops it
/// if the core is too far behind. Not from an interrupt.
void post(HostMessage::Kind kind, osc::ConnId conn, std::string_view text = {}, char level = 0);

/// Hands the core `request` and waits until it is carried out (the core
/// sets `ok` and `why`). `false` if the core did not take it.
bool ask_core(DeviceRequest& request);

/// Collects bytes into lines and posts each complete one for its
/// connection.
class LineSplitter {
 public:
  explicit LineSplitter(osc::ConnId conn = kNoConn) : conn_(conn) {}
  void feed(const char* data, std::size_t size);
  /// Starts afresh for the connection `conn`.
  void reset(osc::ConnId conn) {
    conn_ = conn;
    reader_.clear();
  }

 private:
  osc::ConnId conn_;
  osc::LineReader reader_;
};

}  // namespace osc
