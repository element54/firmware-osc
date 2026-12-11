// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/settings.hpp"

#include <algorithm>

#include "osc/line.hpp"
#include "text.hpp"

namespace osc {

namespace {

bool is_choice(std::string_view text) {
  if (text.empty() || text.size() > 16) return false;
  return std::all_of(text.begin(), text.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
  });
}

bool is_key(std::string_view text) {
  if (text.empty() || text.size() > 32) return false;
  return std::all_of(text.begin(), text.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
  });
}

std::vector<std::string> split_choices(std::string_view text) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (;;) {
    const std::size_t comma = text.find(',', start);
    parts.emplace_back(text.substr(start, comma - start));
    if (comma == std::string_view::npos) break;
    start = comma + 1;
  }
  return parts;
}

std::string join(const std::vector<std::string>& parts) {
  std::string joined;
  for (const std::string& part : parts) {
    if (!joined.empty()) joined += ",";
    joined += part;
  }
  return joined;
}

}  // namespace

const char* type_name(Setting::Type type) {
  switch (type) {
    case Setting::Type::Bool: return "bool";
    case Setting::Type::Int: return "int";
    case Setting::Type::Enum: return "enum";
    case Setting::Type::Set: return "set";
    case Setting::Type::Text: return "text";
    case Setting::Type::Secret: return "secret";
  }
  return "text";
}

const char* read_setting(const Setting& setting, std::string_view value, std::string& normal) {
  switch (setting.type) {
    case Setting::Type::Bool:
      if (value != "0" && value != "1") return "bad_args";
      normal = std::string(value);
      return nullptr;
    case Setting::Type::Int: {
      int32_t number = 0;
      if (!text::parse_int(value, number)) return "bad_args";
      if (number < setting.min || number > setting.max) return "bad_args";
      const int64_t offset = static_cast<int64_t>(number) - setting.min;
      if (setting.step > 1 && offset % setting.step != 0) return "bad_args";
      normal = std::string(value);
      return nullptr;
    }
    case Setting::Type::Enum:
      if (std::find(setting.values.begin(), setting.values.end(), value) == setting.values.end()) {
        return "bad_args";
      }
      normal = std::string(value);
      return nullptr;
    case Setting::Type::Set: {
      std::vector<bool> chosen(setting.values.size(), false);
      if (!value.empty()) {
        for (const std::string& part : split_choices(value)) {
          const auto found = std::find(setting.values.begin(), setting.values.end(), part);
          if (found == setting.values.end()) return "bad_args";
          const std::size_t index = static_cast<std::size_t>(found - setting.values.begin());
          if (chosen[index]) return "bad_args";
          chosen[index] = true;
        }
      }
      std::vector<std::string> ordered;
      for (std::size_t i = 0; i < chosen.size(); ++i) {
        if (chosen[i]) ordered.push_back(setting.values[i]);
      }
      normal = join(ordered);
      return nullptr;
    }
    case Setting::Type::Text:
    case Setting::Type::Secret:
      if (value.size() > static_cast<std::size_t>(setting.max)) return "too_long";
      for (char c : value) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 || byte == 0x7F) return "bad_args";
      }
      normal = std::string(value);
      return nullptr;
  }
  return "bad_args";
}

std::vector<std::string> describe_setting(const Setting& setting, const std::string& value,
                                          bool pending, std::vector<bool>& quoted) {
  std::vector<std::string> fields;
  quoted.clear();
  auto add = [&](std::string field, bool quote = false) {
    fields.push_back(std::move(field));
    quoted.push_back(quote);
  };
  add("SETTING");
  add(setting.key);
  add(type_name(setting.type));
  switch (setting.type) {
    case Setting::Type::Int:
      add("min=" + std::to_string(setting.min));
      add("max=" + std::to_string(setting.max));
      if (setting.step != 1) add("step=" + std::to_string(setting.step));
      if (!setting.unit.empty()) add("unit=" + setting.unit);
      break;
    case Setting::Type::Enum:
    case Setting::Type::Set: add("values=" + join(setting.values)); break;
    case Setting::Type::Text:
    case Setting::Type::Secret: add("max=" + std::to_string(setting.max)); break;
    case Setting::Type::Bool: break;
  }
  if (setting.type == Setting::Type::Secret) {
    add(value.empty() ? "empty=1" : "empty=0");
  } else {
    add("value=" + value, setting.type == Setting::Type::Text);
  }
  if (setting.auth) add("auth=1");
  if (setting.restart) add("restart=1");
  if (pending) add("pending=1");
  if (!setting.group.empty()) add("group=" + setting.group, true);
  add("label=" + setting.label, true);
  if (!setting.help.empty()) add("help=" + setting.help, true);
  return fields;
}

bool setting_fits(const Setting& setting) {
  // The longest value as sent: every byte of a text escaped.
  std::string longest;
  switch (setting.type) {
    case Setting::Type::Bool: longest = "0"; break;
    case Setting::Type::Int: {
      const std::string low = std::to_string(setting.min);
      const std::string high = std::to_string(setting.max);
      longest = low.size() > high.size() ? low : high;
      break;
    }
    case Setting::Type::Enum:
      for (const std::string& choice : setting.values) {
        if (choice.size() > longest.size()) longest = choice;
      }
      break;
    case Setting::Type::Set: longest = join(setting.values); break;
    case Setting::Type::Text:
      longest = std::string(static_cast<std::size_t>(setting.max), '"');
      break;
    case Setting::Type::Secret: break;
  }
  Line line;
  line.kind = Kind::Response;
  line.number = 65535;
  line.fields = describe_setting(setting, longest, true, line.quoted);
  return line.encode().size() <= kMaxLine;
}

bool setting_valid(const Setting& setting) {
  if (!is_key(setting.key)) return false;
  if (setting.label.empty() || setting.label.size() > 48) return false;
  if (setting.group.size() > 32 || setting.help.size() > 96) return false;
  switch (setting.type) {
    case Setting::Type::Int:
      if (setting.min > setting.max || setting.step < 1) return false;
      if (!setting.unit.empty() && !is_token(setting.unit)) return false;
      break;
    case Setting::Type::Enum:
    case Setting::Type::Set:
      if (setting.values.empty() || setting.values.size() > 8) return false;
      for (std::size_t i = 0; i < setting.values.size(); ++i) {
        if (!is_choice(setting.values[i])) return false;
        for (std::size_t k = 0; k < i; ++k) {
          if (setting.values[k] == setting.values[i]) return false;
        }
      }
      break;
    case Setting::Type::Text:
    case Setting::Type::Secret:
      if (setting.max < 1 || setting.max > 64) return false;
      break;
    case Setting::Type::Bool: break;
  }
  std::string normal;
  return read_setting(setting, setting.initial, normal) == nullptr && normal == setting.initial;
}

std::vector<Setting> radio_settings(bool wifi, bool ble) {
  std::vector<Setting> settings;
  if (!wifi && !ble) return settings;
  Setting radios;
  radios.key = kRadios;
  radios.type = Setting::Type::Set;
  if (wifi) radios.values.push_back("wifi");
  if (ble) radios.values.push_back("ble");
  radios.initial = join(radios.values);
  radios.auth = true;
  radios.restart = true;
  radios.group = "Radio";
  radios.label = "Radios";
  radios.help = "Radios to use; USB always works";
  settings.push_back(radios);
  if (!wifi) return settings;
  Setting ssid;
  ssid.key = kWifiSsid;
  ssid.type = Setting::Type::Text;
  ssid.max = 32;
  ssid.auth = true;
  ssid.restart = true;
  ssid.group = "Radio";
  ssid.label = "Wi-Fi network";
  ssid.help = "Empty: the device opens a setup access point";
  settings.push_back(ssid);
  Setting password;
  password.key = kWifiPassword;
  password.type = Setting::Type::Secret;
  password.max = 63;
  password.auth = true;
  password.restart = true;
  password.group = "Radio";
  password.label = "Wi-Fi password";
  password.help = "Empty for an open network, else 8 to 63 bytes";
  settings.push_back(password);
  return settings;
}

std::string refuse_radio_settings(const std::map<std::string, std::string>& after) {
  const auto password = after.find(kWifiPassword);
  if (password != after.end() && !password->second.empty() &&
      (password->second.size() < 8 || password->second.size() > 63)) {
    return "a Wi-Fi password has 8 to 63 bytes";
  }
  return {};
}

}  // namespace osc
