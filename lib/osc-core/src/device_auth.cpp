// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's settings (section 4.8), keys and proofs (section 7) and
// firmware update and bootloader (section 8).

#include <algorithm>
#include <cstring>
#include <map>
#include <utility>

#include "osc/device.hpp"
#include "text.hpp"

namespace osc {

namespace {

Line make(std::vector<std::string> fields) {
  Line line;
  line.kind = Kind::Response;
  line.fields = std::move(fields);
  return line;
}

}  // namespace

bool Device::auth_offered() const {
  if (features_.updater != nullptr || features_.bootloader) return true;
  return std::any_of(features_.settings.begin(), features_.settings.end(),
                     [](const Setting& s) { return s.auth; });
}

const char* Device::prove(const std::string& action, Micros now) {
  if (!has_key_ || !proof_.given) return "auth_required";
  bool right = false;
  if (proof_.nonce_good) {
    HmacSha256 mac(key_, sizeof key_);
    mac.add(proof_.nonce, sizeof proof_.nonce);
    mac.add(identity_.uid);
    mac.add("\n");
    mac.add(action);
    right = same_digest(mac.finish(), proof_.value);
  }
  if (right) return nullptr;
  failed_ = true;
  failed_at_ = now;
  return "auth_failed";
}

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
  if (features_.settings_volatile) return true;
  std::string blob;
  for (std::size_t i = 0; i < features_.settings.size(); ++i) {
    blob += features_.settings[i].key + "=" + values[i] + "\n";
  }
  return storage_.save("settings", blob);
}

Device::Answer Device::list_settings(const std::vector<std::string>& words) const {
  if (features_.settings.empty()) return Answer{{}, make({"ERR", "unsupported"})};
  // At most one argument, a key (which has no `=`); fields are ignored.
  std::vector<std::string> arguments;
  for (std::size_t i = 1; i < words.size(); ++i) {
    if (words[i].find('=') == std::string::npos) arguments.push_back(words[i]);
  }
  if (arguments.size() > 1) return Answer{{}, make({"ERR", "bad_args"})};
  const bool one = arguments.size() == 1;
  Answer answer{{}, make({"OK"})};
  for (std::size_t i = 0; i < features_.settings.size(); ++i) {
    const Setting& setting = features_.settings[i];
    if (one && setting.key != arguments[0]) continue;
    Line line;
    line.fields = describe_setting(setting, stored_[i], stored_[i] != in_force_[i], line.quoted);
    answer.data.push_back(std::move(line));
  }
  if (one && answer.data.empty()) return Answer{{}, make({"ERR", "no_such_setting"})};
  return answer;
}

Device::Answer Device::set(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code, std::string why = {}) {
    Line line = make({"ERR", code});
    if (!why.empty()) {
      line.fields.push_back(why);
      line.quoted = {false, false, true};
    }
    return Answer{{}, std::move(line)};
  };
  if (features_.settings.empty()) return err("unsupported");
  if (words.size() >= 2 && words[1] == "BEGIN") {
    changes_.emplace();
    set_spoiled_ = nullptr;
    return Answer{{}, make({"OK"})};
  }
  if (!changes_) return err("not_configured");
  if (words.size() >= 2 && words[1] == "END") {
    std::vector<std::pair<std::size_t, std::string>> changes = std::move(*changes_);
    changes_.reset();
    const char* spoiled = set_spoiled_;
    set_spoiled_ = nullptr;
    if (spoiled != nullptr) return err(spoiled);
    // A proof once a setting with `auth` changes, over every change by key.
    const bool needs_proof = std::any_of(changes.begin(), changes.end(), [this](const auto& c) {
      return features_.settings[c.first].auth;
    });
    if (needs_proof) {
      if (proof_.given && !proof_.well_formed) return err("bad_args");
      std::vector<std::pair<std::string, std::string>> sorted;
      for (const auto& [index, value] : changes) {
        sorted.emplace_back(features_.settings[index].key, value);
      }
      std::sort(sorted.begin(), sorted.end());
      std::string action = "SET\n";
      for (const auto& [key, value] : sorted) action += key + "=" + value + "\n";
      if (const char* problem = prove(action, now)) return err(problem);
    }
    std::vector<std::string> values = stored_;
    for (const auto& [index, value] : changes) values[index] = value;
    const std::string why = refusal(values);
    if (!why.empty()) return err("bad_args", why);
    if (!save_settings(values)) return err("storage");
    std::vector<std::string> now_in_force;
    for (std::size_t i = 0; i < values.size(); ++i) {
      if (features_.settings[i].restart || values[i] == in_force_[i]) continue;
      in_force_[i] = values[i];
      now_in_force.push_back(features_.settings[i].key);
    }
    stored_ = std::move(values);
    if (features_.settings_port != nullptr) {
      for (const std::string& key : now_in_force) features_.settings_port->changed(key);
    }
    Answer answer{{}, make({"OK"})};
    if (stored_ != in_force_) answer.final.fields.push_back("restart=1");
    return answer;
  }
  // SET <key>=<value>: the first refusal that applies, which spoils it.
  auto refuse = [&](const char* code) {
    if (set_spoiled_ == nullptr) set_spoiled_ = code;
    return err(code);
  };
  // The argument `key=value`; unknown fields after it are ignored.
  if (words.size() < 2 || !only_fields(words, 2)) return refuse("bad_args");
  std::string_view key = words[1];
  std::string_view value;
  const bool has_value = text::key_value(words[1], key, value);
  const int index = setting_index(key);
  if (index < 0) return refuse("no_such_setting");
  const Setting& setting = features_.settings[static_cast<std::size_t>(index)];
  if (setting.type == Setting::Type::Secret && current_ != nullptr &&
      current_->transport == Transport::Tcp) {
    return refuse("insecure_link");
  }
  if (setting.auth && !has_key_) return refuse("auth_required");
  if (!has_value) return refuse("bad_args");
  std::string normal;
  if (const char* problem = read_setting(setting, value, normal)) return refuse(problem);
  auto& changes = *changes_;
  changes.erase(std::remove_if(changes.begin(), changes.end(),
                               [index](const auto& c) { return c.first == static_cast<std::size_t>(index); }),
                changes.end());
  changes.emplace_back(static_cast<std::size_t>(index), normal);
  return Answer{{}, make({"OK"})};
}

std::string Device::refusal(const std::vector<std::string>& values) const {
  if (features_.settings_port == nullptr) return {};
  std::map<std::string, std::string> after;
  for (std::size_t i = 0; i < values.size(); ++i) after[features_.settings[i].key] = values[i];
  return features_.settings_port->refuse(after);
}

bool Device::change(const std::vector<std::pair<std::string, std::string>>& changes, Micros now,
                    std::string* why) {
  std::vector<std::string> values = stored_;
  for (const auto& [key, value] : changes) {
    const int index = setting_index(key);
    if (index < 0) return false;
    std::string normal;
    if (read_setting(features_.settings[static_cast<std::size_t>(index)], value, normal) != nullptr) {
      return false;
    }
    values[static_cast<std::size_t>(index)] = normal;
  }
  // The port judges the settings together, as at `SET END`.
  std::string refused = refusal(values);
  if (!refused.empty()) {
    if (why != nullptr) *why = std::move(refused);
    return false;
  }
  if (values == stored_) return true;
  if (!save_settings(values)) return false;
  std::vector<std::string> now_in_force;
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (values[i] == stored_[i]) continue;
    stored_[i] = values[i];
    if (!features_.settings[i].restart && in_force_[i] != values[i]) {
      in_force_[i] = values[i];
      now_in_force.push_back(features_.settings[i].key);
    }
    // In the order SETTINGS lists them; the value stays on the device.
    push_event("SETTING " + features_.settings[i].key + " " + std::to_string(now), now);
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

Device::Answer Device::restart(const std::vector<std::string>& words) {
  (void)words;
  if (features_.settings.empty()) return Answer{{}, make({"ERR", "unsupported"})};
  // Safe now; the restart empties the buffer, so no SAFE event.
  enter_safe_state(nullptr, 0);
  request_ = Request::Restart;
  return Answer{{}, make({"OK"})};
}

// ---------------------------------------------------------------------------
// Keys and nonces

Device::Answer Device::auth(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  if (!auth_offered()) return err("unsupported");
  if (words.size() < 2) return err("bad_args");
  if (words[1] != "hmac") return err("unsupported");
  if (!has_key_) return err("auth_required");
  if (failed_ && now - failed_at_ < kBusyFor) return err("busy");
  hardware_.random(nonce_, sizeof nonce_);
  has_nonce_ = true;
  nonce_conn_ = current_ != nullptr ? current_->id : 0;
  nonce_at_ = now;
  return Answer{{}, make({"OK", "nonce=" + text::hex(nonce_, sizeof nonce_)})};
}

Device::Answer Device::key(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  if (!auth_offered()) return err("unsupported");
  uint8_t key[32];
  const bool setting = words.size() >= 3 && words[1] == "set" &&
                       text::parse_hex(words[2], key, sizeof key);
  const bool clearing = words.size() >= 2 && words[1] == "clear";
  const std::size_t arguments = setting ? 3 : 2;
  if (!setting && !clearing) return err("bad_args");
  for (std::size_t i = arguments; i < words.size(); ++i) {
    if (words[i].find('=') == std::string::npos) return err("bad_args");
  }
  if (proof_.given && !proof_.well_formed) return err("bad_args");
  // Only over a cable (section 7.2).
  if (current_ == nullptr || current_->transport != Transport::Serial) return err("insecure_link");
  if (clearing) {
    if (const char* problem = prove("KEY clear\n", now)) return err(problem);
    if (!storage_.erase("key")) {
      std::string stored;
      if (storage_.load("key", stored)) return err("storage");
    }
    has_key_ = false;
    return Answer{{}, make({"OK"})};
  }
  if (has_key_) {
    if (const char* problem = prove("KEY set " + text::hex(key, sizeof key) + "\n", now)) return err(problem);
  }
  if (!storage_.save("key", text::hex(key, sizeof key))) return err("storage");
  std::memcpy(key_, key, sizeof key_);
  has_key_ = true;
  return Answer{{}, make({"OK"})};
}

bool Device::clear_key() {
  if (!storage_.erase("key")) {
    std::string stored;
    if (storage_.load("key", stored)) return false;
  }
  has_key_ = false;
  has_nonce_ = false;
  return true;
}

// ---------------------------------------------------------------------------
// Update and bootloader

void Device::drop_update() {
  if (update_.on && features_.updater != nullptr) features_.updater->abort();
  update_ = Update{};
}

Device::Answer Device::start_hashing(bool applying, Micros now) {
  update_.hashing = true;
  update_.applying = applying;
  update_.conn = current_ != nullptr ? current_->id : 0;
  update_.number = current_number_;
  update_.hashed = 0;
  update_.read_failed = false;
  update_.progress = Sha256();
  if (!hash_step()) {
    Answer later;
    later.deferred = true;
    return later;
  }
  return finish_hashing(now);
}

bool Device::hash_step() {
  Updater& updater = *features_.updater;
  uint8_t piece[256];
  const uint32_t end = static_cast<uint32_t>(
      std::min<uint64_t>(update_.size, static_cast<uint64_t>(update_.hashed) + kHashStep));
  while (update_.hashed < end) {
    const std::size_t size = std::min<std::size_t>(sizeof piece, end - update_.hashed);
    if (!updater.read(update_.hashed, piece, size)) {
      update_.read_failed = true;
      return true;
    }
    update_.progress.add(piece, size);
    update_.hashed += static_cast<uint32_t>(size);
  }
  return update_.hashed >= update_.size;
}

Device::Answer Device::finish_hashing(Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  update_.hashing = false;
  const bool right = !update_.read_failed && same_digest(update_.progress.finish(), update_.sha);
  if (!update_.applying) {
    if (!right) {
      drop_update();
      return err("update_failed");
    }
    update_.sealed = true;
    return Answer{{}, make({"OK"})};
  }
  if (!right || !features_.updater->activate()) {
    drop_update();
    return err("update_failed");
  }
  update_ = Update{};
  enter_safe_state(nullptr, now);
  request_ = Request::Apply;
  return Answer{{}, make({"OK"})};
}

Device::Answer Device::update(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  if (features_.updater == nullptr) return err("unsupported");
  Updater& updater = *features_.updater;
  if (words.size() < 2) return err("bad_args");
  const std::string& what = words[1];
  // The image is being checked: nothing else until that is done.
  if (update_.hashing && (what == "BEGIN" || what == "DATA" || what == "END" || what == "APPLY")) {
    return err("busy");
  }
  if (what == "BEGIN") {
    uint64_t size = 0;
    Digest sha{};
    bool has_size = false, has_sha = false;
    for (std::size_t i = 2; i < words.size(); ++i) {
      std::string_view key, value;
      if (!text::key_value(words[i], key, value)) return err("bad_args");
      if (key == "size") {
        if (!text::parse_number(value, 0xFFFFFFFFull, size) || size == 0) return err("bad_args");
        has_size = true;
      } else if (key == "sha256") {
        if (!text::parse_hex(value, sha.data(), sha.size())) return err("bad_args");
        has_sha = true;
      }
    }
    if (!has_size || !has_sha || (proof_.given && !proof_.well_formed)) return err("bad_args");
    // The proof binds the update to the image's SHA-256, before any data.
    if (const char* problem = prove("UPDATE " + text::hex(sha.data(), sha.size()) + "\n", now)) {
      return err(problem);
    }
    // The other slot holds the firmware before, the way back (section 8).
    if (updater.on_trial()) return err("busy");
    if (size > updater.max_size()) return err("too_long");
    drop_update();
    if (!updater.begin(static_cast<uint32_t>(size))) return err("storage");
    update_.on = true;
    update_.size = static_cast<uint32_t>(size);
    update_.chunk = updater.chunk();
    update_.sha = sha;
    update_.blocks.assign((update_.size + update_.chunk - 1) / update_.chunk, false);
    return Answer{{}, make({"OK", "chunk=" + std::to_string(update_.chunk)})};
  }
  if (what == "DATA") {
    if (!update_.on || update_.sealed) return err("not_configured");
    uint64_t offset = 0;
    std::vector<uint8_t> bytes;
    if (words.size() != 4 || !text::parse_number(words[2], 0xFFFFFFFFull, offset) ||
        offset % update_.chunk != 0 || offset >= update_.size || !text::base64(words[3], bytes)) {
      return err("bad_args");
    }
    const std::size_t expected = std::min<uint64_t>(update_.chunk, update_.size - offset);
    if (bytes.size() != expected) return err("bad_args");
    if (!updater.write(static_cast<uint32_t>(offset), bytes.data(), bytes.size())) {
      return err("storage");
    }
    update_.blocks[offset / update_.chunk] = true;
    return Answer{{}, make({"OK"})};
  }
  if (what == "END") {
    if (!update_.on) return err("not_configured");
    if (update_.sealed) return Answer{{}, make({"OK"})};
    const bool complete = std::all_of(update_.blocks.begin(), update_.blocks.end(), [](bool b) { return b; });
    if (!complete) {
      drop_update();
      return err("update_failed");
    }
    return start_hashing(false, now);
  }
  if (what == "APPLY") {
    if (!update_.on || !update_.sealed) return err("not_configured");
    // The SHA-256 of the image as written, once more.
    return start_hashing(true, now);
  }
  return err("unknown_command");
}

Device::Answer Device::bootloader(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  if (!features_.bootloader) return err("unsupported");
  for (std::size_t i = 1; i < words.size(); ++i) {
    if (words[i].find('=') == std::string::npos) return err("bad_args");
  }
  if (proof_.given && !proof_.well_formed) return err("bad_args");
  if (const char* problem = prove("BOOTLOADER\n", now)) return err(problem);
  enter_safe_state(nullptr, now);
  request_ = Request::Bootloader;
  return Answer{{}, make({"OK"})};
}

}  // namespace osc
