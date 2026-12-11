// SPDX-License-Identifier: GPL-3.0-or-later
//
// Between the two cores of the Pico 2 W. Wi-Fi and Bluetooth in the
// Arduino-Pico core may only run on core 0 (where the CYW43 driver runs),
// and joining a network blocks it for seconds, so core 1 owns the
// osc::Device (with the pins and USB) and core 0 runs Wi-Fi, TCP, mDNS,
// the setup page and Bluetooth LE. Each direction is an osc::Ring with one
// writer and one reader, so neither core ever waits for the other:
//
// - to core 1: lines and connection changes from TCP and Bluetooth LE, and
//   log messages;
// - to core 0: what the device sends to its TCP or Bluetooth LE host, and
//   its name.
//
// What does not fit is dropped: a host asks for events again, a torn line
// fails its checksum.
//
// Besides, the radio settings live in the device (osc::radio_settings,
// stored by the core on core 1): core 1 hands core 0 those in force at
// start (`publish_start`), and core 0 asks core 1 to change them for the
// setup page and the BOOTSEL button (`ask_device`), waiting for the answer.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "osc/device.hpp"
#include "osc/line.hpp"

namespace osc {

/// Where a host talks to the device from core 0.
enum class Source : uint8_t { Tcp, Ble };

struct HostMessage {
  enum class Kind : uint8_t { Line, Opened, Closed, Log };
  Kind kind;
  Source source;
  /// For `Log`: "error", "warn", "info" or "debug".
  const char* level;
  uint16_t length;
  char text[osc::kMaxLine + 1];
};

/// The radio settings in force at start.
struct RadioStart {
  bool wifi = false;
  bool ble = false;
  std::string ssid;
  std::string password;
};

/// What core 0 asks of the device.
enum class Action : uint8_t {
  /// The setup page: join `ssid` with `password` from the next start.
  SetNetwork,
  /// BOOTSEL held 5 s: forget the Wi-Fi network, every radio on again,
  /// the key cleared.
  Reset,
};

// --- From core 0 -----------------------------------------------------------

/// Waits until core 1 has started the device; the radio settings in force.
const RadioStart& wait_for_start();

/// Asks core 1 to carry out `action` and waits for it, up to 5 s: whether
/// it was done. One at a time.
bool ask_device(Action action, std::string_view ssid = {}, std::string_view password = {});

/// Hands the device a line, a connection change or a log message.
void post(HostMessage::Kind kind, Source source, std::string_view text = {},
          const char* level = "info");

/// The next piece of the device's output for the TCP host; `false` if
/// there is none.
bool take_tcp_output(std::string& text);

/// The same for the Bluetooth LE host.
bool take_ble_output(std::string& text);

/// The device's name, if it changed since the last call.
bool take_name(std::string& name);

/// Whether core 1 asked to end the TCP connection (another host took
/// over); asks once.
bool take_tcp_close();

/// The same for the Bluetooth LE link.
bool take_ble_close();

// --- From core 1 -----------------------------------------------------------

/// The radio settings in force, once the device has started.
void publish_start(const RadioStart& start);

/// What core 0 asked, if anything; answer with `action_done`.
bool take_action(Action& action, std::string& ssid, std::string& password);
void action_done(bool done);

/// The oldest message from core 0; `false` if there is none.
bool take_host_message(HostMessage& message);

/// Sends `text` to the TCP host, if one is connected.
void tcp_send(std::string_view text);

/// Sends `text` to the Bluetooth LE host, if one is connected.
void ble_send(std::string_view text);

/// Asks core 0 to close the TCP connection (the device ended it).
void close_tcp();

/// Asks core 0 to disconnect the Bluetooth LE link.
void close_ble();

/// Tells core 0 the device's name, to announce it by mDNS; `false` if
/// core 0 has not taken the earlier ones yet (try again later).
bool post_name(const std::string& name);

}  // namespace osc
