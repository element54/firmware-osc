// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's name (section 4.1) and settings (section 4.8).

#include <algorithm>
#include <map>
#include <utility>

#include "device_parts.hpp"
#include "osc/device.hpp"
#include "text.hpp"

namespace osc {

using parts::response;

bool Device::save(std::string_view key, std::string_view value) {
  wrote_flash_ = true;
  return storage_.save(key, value);
}

// ---------------------------------------------------------------------------
// Name

Device::Answer Device::set_name(const Line& line) {
  if (!features_.name) return err("unsupported");
  // Every field after NAME is an argument: exactly one (section 2).
  if (line.fields.size() != 2) return err("bad_args");
  const std::string& name = line.fields[1];
  for (char c : name) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\' || byte < 0x20 || byte == 0x7F) return err("bad_args");
  }
  if (name.size() > kMaxName) return err("too_long");
  if (!save("name", name)) return err("storage");
  name_ = name;
  return ok();
}

// ---------------------------------------------------------------------------
// Settings

int Device::setting_index(std::string_view key) const {
  for (std::size_t i = 0; i < features_.settings.size(); ++i) {
    if (features_.settings[i].key == key) return static_cast<int>(i);
  }
  return -1;
}

const std::string* Device::setting(std::string_view key) const {
  const int index = setting_index(key);
  return index < 0 ? nullptr : &in_force_[static_cast<std::size_t>(index)];
}

bool Device::save_settings(const std::vector<std::string>& values) {
  std::string blob;
  for (std::size_t i = 0; i < features_.settings.size(); ++i) {
    blob += features_.settings[i].key + "=" + values[i] + "\n";
  }
  return save("settings", blob);
}

std::string Device::refusal(const std::vector<std::string>& values) const {
  if (features_.settings_port == nullptr) return {};
  std::map<std::string, std::string> after;
  for (std::size_t i = 0; i < values.size(); ++i) after[features_.settings[i].key] = values[i];
  return features_.settings_port->refuse(after);
}

Device::Answer Device::list_settings(const Line& line) const {
  if (features_.settings.empty()) return err("unsupported");
  // At most one argument, a key.
  const bool one = line.fields.size() >= 2 && !line.is_field(1);
  if (!parts::arguments(line, one ? 1 : 0)) return err("bad_args");
  Answer answer = ok();
  for (std::size_t i = 0; i < features_.settings.size(); ++i) {
    const Setting& setting = features_.settings[i];
    if (one && setting.key != line.fields[1]) continue;
    Line data;
    data.fields = describe_setting(setting, values_[i], values_[i] != in_force_[i], data.quoted);
    answer.data.push_back(std::move(data));
  }
  if (one && answer.data.empty()) return err("no_such_setting");
  return answer;
}

Device::Answer Device::set(const Line& line, Micros) {
  if (features_.settings.empty()) return err("unsupported");
  // SET <key>=<value>, the command's one argument (section 2).
  if (line.fields.size() != 2) return err("bad_args");
  std::string_view key = line.fields[1];
  std::string_view value;
  const bool has_value = text::key_value(line.fields[1], key, value);
  const int index = setting_index(key);
  if (index < 0) return err("no_such_setting");
  const auto at = static_cast<std::size_t>(index);
  const Setting& setting = features_.settings[at];
  if (!has_value) return err("bad_args");
  std::string normal;
  if (const char* problem = read_setting(setting, value, normal)) return err(problem);
  std::vector<std::string> values = values_;
  values[at] = normal;
  // The port judges the settings together.
  const std::string why = refusal(values);
  if (!why.empty()) {
    Answer refused{{}, response({"ERR", "bad_args", why})};
    refused.final.quoted = {false, false, true};
    return refused;
  }
  if (!save_settings(values)) return err("storage");
  values_ = std::move(values);
  if (setting.restart) return ok({"restart=1"});
  if (in_force_[at] != normal) {
    in_force_[at] = normal;
    if (features_.settings_port != nullptr) features_.settings_port->changed(setting.key);
  }
  return ok();
}

bool Device::change(const std::vector<std::pair<std::string, std::string>>& changes, Micros,
                    std::string* why) {
  std::vector<std::string> values = values_;
  for (const auto& [key, value] : changes) {
    const int index = setting_index(key);
    if (index < 0) return false;
    std::string normal;
    if (read_setting(features_.settings[static_cast<std::size_t>(index)], value, normal) != nullptr) {
      return false;
    }
    values[static_cast<std::size_t>(index)] = normal;
  }
  // The port judges the settings together, as at `SET`.
  std::string refused = refusal(values);
  if (!refused.empty()) {
    if (why != nullptr) *why = std::move(refused);
    return false;
  }
  if (values == values_) return true;
  if (!save_settings(values)) return false;
  if (features_.flash_misses_edges) flashed_ = true;
  std::vector<std::string> now_in_force;
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (values[i] == values_[i]) continue;
    values_[i] = values[i];
    if (!features_.settings[i].restart && in_force_[i] != values[i]) {
      in_force_[i] = values[i];
      now_in_force.push_back(features_.settings[i].key);
    }
  }
  if (features_.settings_port != nullptr) {
    for (const std::string& key : now_in_force) features_.settings_port->changed(key);
  }
  return true;
}

bool Device::reset_settings(Micros now) {
  std::vector<std::pair<std::string, std::string>> defaults;
  for (const Setting& setting : features_.settings) defaults.emplace_back(setting.key, setting.initial);
  return change(defaults, now);
}

}  // namespace osc
