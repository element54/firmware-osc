// SPDX-License-Identifier: MIT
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
// - to core 0: what the device sends on each TCP connection and Bluetooth
//   LE link, the connections to close, its name and the radios to keep on
//   (osc::RadioPlan: while a connection is active, the radios it does not
//   use are off).
//
// Core 0 numbers its connections (`new_conn_id`, never the same twice in a
// row), so a request to close one never hits a newer connection in its
// place. The device's output goes in chunks of whole lines; what does not
// fit is dropped from the first chunk that finds no room on, and the host
// asks for events again.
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
#include "osc/radios.hpp"

namespace osc {

struct HostMessage {
  enum class Kind : uint8_t { Line, Opened, Closed, Log };
  Kind kind;
  /// `Tcp` or `Ble`; none for `Log`.
  Transport transport;
  /// The connection; none for `Log`.
  osc::ConnId conn;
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
  /// BOOTSEL held 5 s: forget the Wi-Fi network, every radio on again.
  Reset,
  /// BOOTSEL pressed: an action at the device (`Device::act`).
  Act,
};

// --- From core 0 -----------------------------------------------------------

/// Waits until core 1 has started the device; the radio settings in force.
const RadioStart& wait_for_start();

/// Asks core 1 to carry out `action` and waits for it, up to 5 s: whether
/// it was done. One at a time.
bool ask_device(Action action, std::string_view ssid = {}, std::string_view password = {});

/// A number for a new connection: 2 and up (1 is USB), wrapping. Safe from
/// the loop and the BTstack callbacks alike.
osc::ConnId new_conn_id();

/// Hands the device a line, a connection change or a log message. When
/// core 1 lags behind, a connection change waits on core 0 and is never
/// dropped; lines and log messages may be.
void post(HostMessage::Kind kind, Transport transport, osc::ConnId conn, std::string_view text = {},
          const char* level = "info");

/// Hands on what had to wait; call often.
void flush_posts();

/// Hands the device a log message.
void post_log(const char* level, std::string_view text);

/// The next chunk of the device's output for a TCP connection; `false` if
/// there is none. `first` tells the first chunk of what the device handed
/// on at once (a chunk holds whole lines).
bool take_tcp_output(osc::ConnId& conn, std::string& text, bool& first);

/// The same for a Bluetooth LE link.
bool take_ble_output(osc::ConnId& conn, std::string& text, bool& first);

/// A connection the device ended (a HELLO on another took over, or one
/// more TCP connection found no room); `false` if there is none.
bool take_close(Transport& transport, osc::ConnId& conn);

/// The device's name, if it changed since the last call.
bool take_name(std::string& name);

/// The radios to have on now (osc::RadioPlan on core 1); all until core 1
/// says otherwise.
osc::Radios wanted_radios();

// --- From core 1 -----------------------------------------------------------

/// The radio settings in force, once the device has started.
void publish_start(const RadioStart& start);

/// What core 0 asked, if anything; answer with `action_done`.
bool take_action(Action& action, std::string& ssid, std::string& password);
void action_done(bool done);

/// The oldest message from core 0; `false` if there is none.
bool take_host_message(HostMessage& message);

/// Sends `text` on the TCP connection or Bluetooth LE link `conn`, if it
/// is still there.
void send(Transport transport, osc::ConnId conn, std::string_view text);

/// Asks core 0 to close the TCP connection or disconnect the Bluetooth LE
/// link `conn` (the device ended it).
void close_link(Transport transport, osc::ConnId conn);

/// Tells core 0 the radios to have on now.
void want_radios(osc::Radios radios);

/// Tells core 0 the device's name, to announce it by mDNS; `false` if
/// core 0 has not taken the earlier ones yet (try again later).
bool post_name(const std::string& name);

}  // namespace osc
