// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings (capability `settings`, section 4.8 of the OSRP specification):
// what a port lets people choose besides the configuration, described to
// the host, which shows and changes them without knowing them beforehand.
// A port declares its settings (`Setting`) and is told of changes
// (`SettingsPort`); the core lists them, checks and stores the values
// (through `Storage`), and asks for a proof where a setting says `auth`.
//
// OSC's own settings are those of the radios (`radio_settings`): which
// radios are on and the Wi-Fi network, all with `auth=1` (section 7.3) and
// taking effect after a restart. The device's name is no setting: `NAME`
// (capability `persist`) sets it, and a setting of the same would be a
// second way to the same value.

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace osc {

struct Setting {
  enum class Type : uint8_t { Bool, Int, Enum, Set, Text, Secret };

  /// 1–32 bytes of `a`–`z`, `0`–`9`, `_` and `.`; never changes meaning.
  std::string key;
  Type type = Type::Bool;
  /// `int`: the lowest and highest value.
  int32_t min = 0;
  /// `int`: the highest value; `text` and `secret`: the most bytes (1–64).
  int32_t max = 0;
  /// `int`: values are `min` plus a whole multiple of it.
  int32_t step = 1;
  /// `int`: an optional token, e.g. `ms`.
  std::string unit;
  /// `enum` and `set`: at most 8 choices of 1–16 bytes of `a`–`z`, `0`–`9`
  /// and `_`.
  std::vector<std::string> values;
  /// The firmware's default, as a value of the setting.
  std::string initial;
  /// Changing it needs a proof (section 7.1).
  bool auth = false;
  /// A change takes effect only after a restart.
  bool restart = false;
  /// Texts for people, in English: optional heading (≤ 32 bytes), name
  /// (≤ 48 bytes) and optional sentence (≤ 96 bytes).
  std::string group;
  std::string label;
  std::string help;
};

/// The type's name as `SETTING` gives it.
const char* type_name(Setting::Type type);

/// Reads `text` as a value of `setting`: `nullptr` with the value as kept
/// in `normal` (a set's choices in the order of `values`), else the error
/// code of section 4.8 (`too_long`, `bad_args`).
const char* read_setting(const Setting& setting, std::string_view text, std::string& normal);

/// The fields of the data line `SETTING …` for `setting` with the value
/// stored, `pending` if it differs from the one in force; `quoted` marks
/// the texts sent quoted.
std::vector<std::string> describe_setting(const Setting& setting, const std::string& value,
                                          bool pending, std::vector<bool>& quoted);

/// Whether every `SETTING` line of `setting` fits in a line (section 4.8:
/// with its longest value, `pending=1`, as `R65535 SETTING …` with its
/// checksum).
bool setting_fits(const Setting& setting);

/// Whether `setting` is one a device may offer: a key, choices and limits
/// as section 4.8 asks, its initial value one it takes.
bool setting_valid(const Setting& setting);

/// What a port does about its settings. Both have defaults that do nothing.
class SettingsPort {
 public:
  virtual ~SettingsPort() = default;
  /// The changes `SET END` collected, before they are stored: an empty
  /// text if the device takes the settings together as `after` gives them
  /// (every setting, by key), else why not (sent with `ERR bad_args`).
  virtual std::string refuse(const std::map<std::string, std::string>& after) {
    (void)after;
    return {};
  }
  /// A setting without `restart` has a new value in force
  /// (`Device::setting`), by `SET END` or `Device::change`.
  virtual void changed(const std::string& key) { (void)key; }
};

// ---------------------------------------------------------------------------
// OSC's settings of the radios.

/// The keys of the radio settings.
constexpr const char* kRadios = "radios";
constexpr const char* kWifiSsid = "wifi_ssid";
constexpr const char* kWifiPassword = "wifi_password";

/// The settings of a port with Wi-Fi and/or Bluetooth LE: `radios` (a set
/// of `wifi` and `ble`, all on at first), and with Wi-Fi `wifi_ssid` (text,
/// 32 bytes) and `wifi_password` (secret, 63 bytes); every one `auth=1`
/// and `restart=1`, in the group "Radio". None without radios.
std::vector<Setting> radio_settings(bool wifi, bool ble);

/// What `SettingsPort::refuse` says of the radio settings: a Wi-Fi password
/// is empty (an open network) or has 8 to 63 bytes (WPA2).
std::string refuse_radio_settings(const std::map<std::string, std::string>& after);

/// The `SettingsPort` of a port whose only settings are the radio settings:
/// it refuses with `refuse_radio_settings`.
class RadioSettingsPort : public SettingsPort {
 public:
  std::string refuse(const std::map<std::string, std::string>& after) override {
    return refuse_radio_settings(after);
  }
};

}  // namespace osc
