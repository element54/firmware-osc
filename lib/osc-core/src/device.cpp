// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device: connections, HELLO and INFO, commands and their repetition,
// the safe state and events. The configuration, inputs, outputs and links
// are in device_io.cpp; settings, keys, proofs and updates in
// device_auth.cpp.

#include <algorithm>
#include <cstring>
#include <utility>

#include "osc/device.hpp"
#include "text.hpp"

namespace osc {

namespace {

constexpr uint64_t kMajor = 1;

Line make(std::vector<std::string> fields) {
  Line line;
  line.kind = Kind::Response;
  line.fields = std::move(fields);
  return line;
}

std::vector<std::string> split_words(std::string_view text) {
  std::vector<std::string> words;
  std::size_t start = 0;
  while (start < text.size()) {
    std::size_t end = text.find(' ', start);
    if (end == std::string_view::npos) end = text.size();
    if (end > start) words.emplace_back(text.substr(start, end - start));
    start = end + 1;
  }
  return words;
}

}  // namespace

bool only_fields(const std::vector<std::string>& words, std::size_t from) {
  for (std::size_t i = from; i < words.size(); ++i) {
    if (words[i].find('=') == std::string::npos) return false;
  }
  return true;
}

namespace {

/// Commands that change nothing: sent again, they are answered afresh.
bool read_only(const std::string& word) {
  return word == "INFO" || word == "CAPS" || word == "PINS" || word == "IO" || word == "SETTINGS" ||
         word == "PING" || word == "TIME";
}

}  // namespace

Device::Device(Identity identity, std::vector<PinInfo> pins, Hardware& hardware, Storage& storage,
               Features features)
    : identity_(std::move(identity)),
      pins_(std::move(pins)),
      hardware_(hardware),
      storage_(storage),
      features_(std::move(features)) {
  if (features_.buffer < kMinBuffer) features_.buffer = kMinBuffer;
  output_at_.fill(-1);
  // Only settings a device may offer, each line fitting (section 4.8).
  std::vector<Setting> settings;
  for (Setting setting : features_.settings) {
    if (features_.settings_volatile) setting.restart = false;
    const bool twice = std::any_of(settings.begin(), settings.end(),
                                   [&](const Setting& s) { return s.key == setting.key; });
    if (!setting_valid(setting) || twice) continue;
    if (!setting_fits(setting)) setting.help.clear();
    if (!setting_fits(setting)) continue;
    settings.push_back(std::move(setting));
    if (settings.size() == 64) break;
  }
  features_.settings = std::move(settings);
  for (const Setting& setting : features_.settings) stored_.push_back(setting.initial);
  in_force_ = stored_;
}

// ---------------------------------------------------------------------------
// Start

void Device::begin(Micros now) {
  last_count_ = now;
  last_tick_ = now;
  // Every power-up starts in the safe state (section 4.6): no session.
  outputs_safe_ = true;
  std::string stored;
  if (storage_.load("name", stored) && stored.size() <= kMaxName) name_ = stored;
  if (storage_.load("key", stored) && text::parse_hex(stored, key_, sizeof key_)) has_key_ = true;
  if (!features_.settings.empty() && !features_.settings_volatile &&
      storage_.load("settings", stored)) {
    std::size_t start = 0;
    while (start < stored.size()) {
      std::size_t end = stored.find('\n', start);
      if (end == std::string::npos) end = stored.size();
      std::string_view entry(stored.data() + start, end - start);
      std::string_view key, value;
      const int index = text::key_value(entry, key, value) ? setting_index(key) : -1;
      std::string normal;
      if (index >= 0 && read_setting(features_.settings[static_cast<std::size_t>(index)], value,
                                     normal) == nullptr) {
        stored_[static_cast<std::size_t>(index)] = normal;
      }
      start = end + 1;
    }
    in_force_ = stored_;
  }
  if (!features_.persist || !storage_.load("cfg", stored)) return;
  Config config;
  config.present = true;
  std::size_t start = 0;
  while (start < stored.size()) {
    const std::size_t end = stored.find('\n', start);
    if (end == std::string::npos) break;
    if (add_line(config, split_words(std::string_view(stored).substr(start, end - start))) !=
        nullptr) {
      return;  // A configuration that no longer fits is not used.
    }
    start = end + 1;
  }
  if (check(config) != nullptr) return;
  // Started safe, and with an output the host learns it (section 4.6).
  if (!config.outputs.empty()) push_event("SAFE " + std::to_string(now) + " power", now, true);
  apply(std::move(config), now);
}

// ---------------------------------------------------------------------------
// Connections

Device::Connection* Device::connection(ConnId conn) {
  for (Connection& c : connections_) {
    if (c.id == conn) return &c;
  }
  return nullptr;
}

const Device::Connection* Device::connection(ConnId conn) const {
  for (const Connection& c : connections_) {
    if (c.id == conn) return &c;
  }
  return nullptr;
}

void Device::opened(ConnId conn, Transport transport, Micros now) {
  if (connection(conn) != nullptr) closed(conn, now);
  connections_.push_back(Connection{conn, transport, false, {}});
}

void Device::closed(ConnId conn, Micros now) {
  if (active_ == conn) end_active(now);
  connections_.erase(std::remove_if(connections_.begin(), connections_.end(),
                                    [conn](const Connection& c) { return c.id == conn; }),
                     connections_.end());
}

void Device::end_active(Micros) {
  // What the connection collected is gone; the session may still be
  // resumed.
  active_.reset();
  events_on_ = false;
  hello_repeatable_ = false;
  has_last_ = false;
  collecting_.reset();
  changes_.reset();
  has_nonce_ = false;
  drop_update();
}

void Device::begin_afresh() {
  has_last_ = false;
  events_on_ = false;
  collecting_.reset();
  changes_.reset();
  has_nonce_ = false;
  drop_update();
}

void Device::expire(Micros now) {
  // The watchdog, at most kSessionFor and counting from the same line,
  // struck first where there is anything to report (section 4.6).
  log("warn", "no word from the host for 60 s: session ended");
  enter_safe_state(nullptr, now);
  session_.clear();
  kept_.clear();
  end_active(now);
}

bool Device::expired(Micros now) const {
  return !session_.empty() && now - last_count_ >= kSessionFor;
}

std::optional<Transport> Device::holder() const {
  if (session_.empty()) return std::nullopt;
  return session_transport_;
}

std::optional<ConnId> Device::holder_conn() const {
  if (session_.empty()) return std::nullopt;
  return session_conn_;
}

std::optional<ConnId> Device::oldest_inactive(Transport transport) const {
  for (const Connection& c : connections_) {
    if (c.transport == transport && active_ != c.id) return c.id;
  }
  return std::nullopt;
}

std::size_t Device::count(Transport transport) const {
  return static_cast<std::size_t>(
      std::count_if(connections_.begin(), connections_.end(),
                    [transport](const Connection& c) { return c.transport == transport; }));
}

std::optional<ConnId> Device::to_close(Transport transport, std::size_t kept) const {
  if (count(transport) <= kept) return std::nullopt;
  return oldest_inactive(transport);
}

bool Device::in_touch(Micros now) const {
  return !session_.empty() && active_.has_value() && now - last_count_ < kInTouchFor;
}

std::string Device::take_output(ConnId conn) {
  Connection* c = connection(conn);
  if (c == nullptr) return {};
  std::string taken;
  taken.swap(c->output);
  return taken;
}

std::vector<ConnId> Device::take_ended() {
  std::vector<ConnId> taken;
  taken.swap(ended_);
  return taken;
}

Request Device::take_request() {
  const Request taken = request_;
  request_ = Request::None;
  return taken;
}

// ---------------------------------------------------------------------------
// Lines

void Device::receive(ConnId id, std::string_view text, Micros now) {
  if (connection(id) == nullptr) return;
  // A session whose time is up ends before the line is read (watchdog
  // first, section 4.6).
  if (expired(now)) poll(now);
  Connection* conn = connection(id);
  if (conn == nullptr) return;
  if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
  Line line;
  if (Line::parse(text, line) != LineError::None) return;  // Noise, boot messages, cut lines.
  const bool is_command = line.kind == Kind::Command;
  const bool is_hello = is_command && line.fields[0] == "HELLO";
  const bool is_info = is_command && line.fields[0] == "INFO";
  if (!line.has_checksum && conn->need_checksum && !is_hello && !is_info) return;
  if (line.has_checksum) conn->need_checksum = true;
  const std::string_view content = line.has_checksum ? text.substr(0, text.size() - 6) : text;
  if (active_ != id) {
    // Not active: HELLO and INFO only (section 3).
    if (is_hello) hello(*conn, line, content, now);
    if (is_info) respond(*conn, line.number, info_answer(), false);
    return;
  }
  // Lines of the device's own kinds (T, R, E, L) are no host's: a
  // terminal echoing what the device sends must not keep the track
  // powered. Only C, A and N lines are valid lines of the host.
  if (!is_command && line.kind != Kind::Ack && line.kind != Kind::Nack) return;
  if (is_hello) {
    // Counts only if answered OK.
    hello(*conn, line, content, now);
    return;
  }
  // A line that counts (section 2): all but INFO, which any program on a
  // serial link may send. It feeds the watchdog, keeps the session, ends
  // the HELLO sent again and forgets a kept id.
  if (!is_info) {
    last_count_ = now;
    hello_repeatable_ = false;
    kept_.clear();
  }
  switch (line.kind) {
    case Kind::Ack:
      acknowledge(line.number, now);
      send_events(now);
      return;
    case Kind::Nack:
      if (events_on_ && line.number > acked_ && line.number <= last_seq_) {
        sent_upto_ = std::min(sent_upto_, line.number - 1);
        resend_since_ = now;
        send_events(now);
      }
      return;
    case Kind::Command: break;
    default: return;  // Not for the device.
  }
  if (update_.hashing && update_.conn == id && update_.number == line.number) {
    return;  // Until its final line is sent, the same number is dropped.
  }
  if (has_last_ && line.number == last_number_) {
    // Sent again: answered again, not carried out again.
    if (read_only(last_words_[0])) {
      current_ = conn;
      answering_ = true;
      Answer answer = command(last_words_, now);
      answering_ = false;
      current_ = nullptr;
      respond(*conn, line.number, std::move(answer), true);
    } else {
      for (const std::string& reply : last_lines_) conn->output += reply + "\n";
    }
    return;
  }
  current_ = conn;
  current_number_ = line.number;
  answering_ = true;
  Answer answer = command(line.fields, now);
  answering_ = false;
  current_ = nullptr;
  if (answer.deferred) {
    // END or APPLY checking the image: the last command until answered.
    update_.words = line.fields;
    return;
  }
  last_words_ = line.fields;
  // BYE may have left the connection inactive; its response still goes.
  respond(*conn, line.number, std::move(answer), true);
  // Events after the response, e.g. those a START asked for or a RELEASE
  // caused.
  send_events(now);
}

void Device::respond(Connection& conn, uint32_t number, Answer answer, bool keep) {
  std::vector<std::string> lines;
  for (Line& data : answer.data) {
    data.kind = Kind::Response;
    data.number = number;
    lines.push_back(data.encode());
  }
  answer.final.kind = Kind::Response;
  answer.final.number = number;
  lines.push_back(answer.final.encode());
  for (const std::string& reply : lines) conn.output += reply + "\n";
  if (keep) {
    has_last_ = true;
    last_number_ = number;
    last_lines_ = std::move(lines);
  }
}

// ---------------------------------------------------------------------------
// HELLO and INFO

Device::Answer Device::hello_answer() const {
  Line final = make({"OK", std::string("proto=") + kProto, "fw=" + identity_.firmware,
                     "board=" + identity_.board, "uid=" + identity_.uid, "name=" + name_,
                     "boot=" + text::hex(identity_.boot, 8), "cfg=" + config_.cfg,
                     "last=" + std::to_string(last_seq_), "conn=" + std::to_string(conn_count_),
                     "session=" + session_, outputs_safe_ ? "safe=1" : "safe=0"});
  // Capability `update`: always, as it is now (section 8).
  if (features_.updater != nullptr) final.fields.push_back(trial_field());
  if (auth_offered()) final.fields.push_back("auth=hmac");
  final.quoted.assign(final.fields.size(), false);
  final.quoted[5] = true;  // name
  return Answer{{}, std::move(final)};
}

std::string Device::trial_field() const {
  return features_.updater->on_trial() ? "trial=1" : "trial=0";
}

Device::Answer Device::info_answer() const {
  Line final = make({"OK", std::string("proto=") + kProto, "fw=" + identity_.firmware,
                     "board=" + identity_.board, "uid=" + identity_.uid, "name=" + name_,
                     "boot=" + text::hex(identity_.boot, 8), "conn=" + std::to_string(conn_count_),
                     outputs_safe_ ? "safe=1" : "safe=0", held() ? "held=1" : "held=0"});
  if (features_.updater != nullptr) final.fields.push_back(trial_field());
  final.quoted.assign(final.fields.size(), false);
  final.quoted[5] = true;
  return Answer{{}, std::move(final)};
}

void Device::hello(Connection& conn, const Line& line, std::string_view content, Micros now) {
  const ConnId id = conn.id;
  const bool on_active = active_ == id;
  if (on_active && hello_repeatable_ && content == hello_line_) {
    // Sent again (section 4.1): the same session and conn, nothing else
    // changes; a line that counts all the same, which keeps a kept id.
    last_count_ = now;
    respond(conn, line.number, hello_answer(), false);
    return;
  }
  auto refuse = [&](std::vector<std::string> fields) {
    // A refused HELLO changes nothing and is no line that counts.
    respond(conn, line.number, Answer{{}, make(std::move(fields))}, false);
  };
  const std::vector<std::string>& words = line.fields;
  uint64_t major = 0;
  if (words.size() < 2 || !text::parse_number(words[1], 0xFFFF, major)) {
    return refuse({"ERR", "bad_args"});
  }
  if (major != kMajor) return refuse({"ERR", "unsupported", std::string("proto=") + kProto});
  std::string resume;
  bool resuming = false;
  for (std::size_t i = 2; i < words.size(); ++i) {
    std::string_view key, value;
    if (!text::key_value(words[i], key, value)) return refuse({"ERR", "bad_args"});
    if (key == "resume") {
      uint8_t bytes[8];
      if (resuming || !text::parse_hex(value, bytes, sizeof bytes)) {
        return refuse({"ERR", "bad_args"});
      }
      resume = text::upper(value);
      resuming = true;
    }
  }
  if (resuming) {
    // The current id, or the one kept since the last resume.
    if (session_.empty() || (resume != session_ && resume != kept_)) {
      return refuse({"ERR", "no_session"});
    }
    if (resume == session_) kept_ = session_;
  } else if (!session_.empty()) {
    // One session at a time: nobody takes the device over (section 3).
    return refuse({"ERR", "held"});
  } else {
    kept_.clear();
  }

  // Valid: the session begins or goes on here, under a new id, and the
  // connection begins afresh.
  conn_count_ = conn_count_ == 0xFFFFFFFFu ? 1 : conn_count_ + 1;
  uint8_t bytes[8];
  hardware_.random(bytes, sizeof bytes);
  session_ = text::hex(bytes, sizeof bytes);
  if (active_ && active_ != id) {
    const ConnId before = *active_;
    Connection* old = connection(before);
    end_active(now);
    if (old != nullptr && old->transport != Transport::Serial) {
      // TCP closed, Bluetooth LE disconnected; a serial link stays open.
      ended_.push_back(before);
      closed(before, now);
    }
  }
  // `conn` may have moved: look it up again.
  Connection* self = connection(id);
  if (self == nullptr) return;
  active_ = self->id;
  session_transport_ = self->transport;
  session_conn_ = self->id;
  begin_afresh();
  self->need_checksum = line.has_checksum;
  hello_line_ = std::string(content);
  hello_repeatable_ = true;
  // A device without a session is safe (section 4.6): a new one begins
  // so, a resumed one leaves the outputs as they are.
  last_count_ = now;
  respond(*self, line.number, hello_answer(), false);
}

// ---------------------------------------------------------------------------
// Commands

Device::Answer Device::command(const std::vector<std::string>& words, Micros now) {
  auto ok = [](std::vector<std::string> fields = {}) {
    fields.insert(fields.begin(), "OK");
    return Answer{{}, make(std::move(fields))};
  };
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  // A proof uses up the nonce, whatever the command (section 7.1).
  proof_ = Proof{};
  for (std::size_t i = 1; i < words.size(); ++i) {
    if (words[i].rfind("proof=", 0) != 0) continue;
    proof_.given = true;
    proof_.well_formed =
        text::parse_hex(std::string_view(words[i]).substr(6), proof_.value.data(), proof_.value.size());
    if (has_nonce_) {
      proof_.nonce_good = current_ != nullptr && nonce_conn_ == current_->id && now - nonce_at_ < kNonceFor;
      std::memcpy(proof_.nonce, nonce_, sizeof nonce_);
      has_nonce_ = false;
    }
    break;
  }
  const std::string& word = words[0];
  if (word == "INFO") return info_answer();
  if (word == "CAPS") return caps();
  if (word == "PINS") return pins();
  if (word == "CFG") return configure(words, now);
  if (word == "START") return start(words, now);
  if (word == "OUT") return out(words);
  if (word == "RELEASE") return release_outputs(words, now);
  if (word == "IO") return io();
  if (word == "PING" || word == "TIME") return ok({std::to_string(now)});
  if (word == "NAME") return set_name(words);
  if (word == "BYE") {
    ++byes_;
    enter_safe_state("bye", now);
    session_.clear();
    kept_.clear();
    end_active(now);
    return ok();
  }
  if (word == "SETTINGS") return list_settings(words);
  if (word == "SET") return set(words, now);
  if (word == "RESTART") return restart(words);
  if (word == "AUTH") return auth(words, now);
  if (word == "KEY") return key(words, now);
  if (word == "UPDATE") return update(words, now);
  if (word == "BOOTLOADER") return bootloader(words, now);
  if (word == "DRIVE" || word == "LIGHTS") return err("unsupported");
  return err("unknown_command");
}

Device::Answer Device::caps() const {
  Answer answer{{}, make({"OK"})};
  answer.data.push_back(make({"CAP", "io"}));
  if (features_.persist) answer.data.push_back(make({"CAP", "persist"}));
  if (features_.updater != nullptr) {
    answer.data.push_back(
        make({"CAP", "update", "max=" + std::to_string(features_.updater->max_size())}));
  }
  if (features_.bootloader) answer.data.push_back(make({"CAP", "bootloader"}));
  if (!features_.settings.empty()) {
    Line cap = make({"CAP", "settings"});
    if (features_.settings_volatile) cap.fields.push_back("volatile=1");
    answer.data.push_back(std::move(cap));
  }
  return answer;
}

Device::Answer Device::pins() const {
  Answer answer{{}, make({"OK"})};
  for (const PinInfo& pin : pins_) {
    std::string caps;
    auto add = [&caps](bool has, const char* cap) {
      if (!has) return;
      if (!caps.empty()) caps += ",";
      caps += cap;
    };
    add(pin.in, "in");
    add(pin.out, "out");
    add(pin.pullup, "pullup");
    add(pin.pulldown, "pulldown");
    answer.data.push_back(make({"PIN", std::to_string(pin.id), pin.label, caps}));
  }
  return answer;
}

Device::Answer Device::start(const std::vector<std::string>& words, Micros now) {
  uint64_t from = 0;
  bool given = false;
  for (std::size_t i = 1; i < words.size(); ++i) {
    std::string_view key, value;
    if (!text::key_value(words[i], key, value)) return Answer{{}, make({"ERR", "bad_args"})};
    if (key == "from") {
      if (given || !text::parse_number(value, 0xFFFFFFFFull, from) || from < 1) {
        return Answer{{}, make({"ERR", "bad_args"})};
      }
      given = true;
    }
  }
  if (!given) return Answer{{}, make({"ERR", "bad_args"})};
  // Beyond the next event counts as the next; acknowledged before counts
  // as the first not acknowledged.
  if (from > last_seq_ + 1ULL) from = last_seq_ + 1ULL;
  if (from <= acked_) from = acked_ + 1ULL;
  acknowledge(static_cast<uint32_t>(from - 1), now);
  uint64_t lost = lost_;
  for (const Event& event : buffer_) {
    if (event.seq >= from) lost += event.lost;
  }
  events_on_ = true;
  sent_upto_ = static_cast<uint32_t>(from - 1);
  resend_since_ = now;
  Answer answer{{}, make({"OK"})};
  std::vector<std::pair<uint8_t, Level>> levels;
  for (const Input& input : config_.inputs) levels.emplace_back(input.pin, input.reported);
  std::sort(levels.begin(), levels.end());
  for (const auto& [pin, level] : levels) {
    answer.data.push_back(make({"LEVEL", std::to_string(pin), level == Level::High ? "H" : "L"}));
  }
  if (lost > 0) answer.final.fields.push_back("lost=" + std::to_string(lost));
  return answer;
}

Device::Answer Device::set_name(const std::vector<std::string>& words) {
  if (!features_.persist) return Answer{{}, make({"ERR", "unsupported"})};
  // One argument; unknown fields after it are ignored (section 2).
  if (words.size() < 2 || !only_fields(words, 2)) return Answer{{}, make({"ERR", "bad_args"})};
  const std::string& name = words[1];
  for (char c : name) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\' || byte < 0x20 || byte == 0x7F) {
      return Answer{{}, make({"ERR", "bad_args"})};
    }
  }
  if (name.size() > kMaxName) return Answer{{}, make({"ERR", "too_long"})};
  if (!storage_.save("name", name)) return Answer{{}, make({"ERR", "storage"})};
  name_ = name;
  return Answer{{}, make({"OK"})};
}

// ---------------------------------------------------------------------------
// Safe state

void Device::enter_safe_state(const char* reason, Micros now) {
  // Reported only when a part was not safe, and only with outputs.
  if (!outputs_safe_ && reason != nullptr && !config_.outputs.empty()) {
    push_event("SAFE " + std::to_string(now) + " " + reason, now, true);
  }
  outputs_safe_ = true;
  // The levels OUT asked for are forgotten.
  for (Output& o : config_.outputs) {
    o.wanted = o.safe;
    drive(o);
  }
}

// ---------------------------------------------------------------------------
// Ticks, debouncing, the watchdog

void Device::poll(Micros now) {
  // Events sent again go out before new ones.
  if (events_on_ && active_ && acked_ < sent_upto_ && now - resend_since_ >= kResendAfter) {
    sent_upto_ = acked_;
    resend_since_ = now;
    send_events(now);
  }
  // An image checked in steps, so that ticks, links and the watchdog go on.
  if (update_.hashing && hash_step()) {
    const ConnId conn = update_.conn;
    const uint32_t number = update_.number;
    std::vector<std::string> words = std::move(update_.words);
    Answer answer = finish_hashing(now);
    if (Connection* c = connection(conn)) {
      const bool keep = active_ == conn;
      respond(*c, number, std::move(answer), keep);
      if (keep) last_words_ = std::move(words);
    }
  }
  // Inputs by ascending pin, then the watchdog.
  settle(now, true, now);
  if (!outputs_safe_ && !config_.outputs.empty() &&
      now - last_count_ >= static_cast<Micros>(config_.watchdog_ms) * 1000) {
    enter_safe_state("watchdog", now);
    ++watchdog_strikes_;
    log("warn", "no word from the host: outputs safe");
  }
  // Then the session's expiry, counting from the same line (section 4.1).
  if (expired(now)) expire(now);
  send_events(now);
  if (active_ && now - last_tick_ >= kTickEvery) {
    last_tick_ = now;
    send_active(Kind::Tick, 0, {std::to_string(now)});
  }
}

// ---------------------------------------------------------------------------
// Events

void Device::push_event(std::string text, Micros now, bool safe) {
  const std::size_t places = features_.buffer;
  if (last_seq_ == 0xFFFFFFFFu) {
    // Every number is given: dropped and counted until the restart the
    // device asked for (section 2).
    ++lost_;
    return;
  }
  if (safe) {
    // The place kept for SAFE, ahead of a LOST that waits.
    if (buffer_.size() < places) {
      buffer_.push_back(Event{++last_seq_, std::move(text), 0});
    } else {
      ++lost_;
    }
  } else {
    buffer_lost(now);
    if (lost_ == 0 && buffer_.size() + 1 < places) {
      buffer_.push_back(Event{++last_seq_, std::move(text), 0});
    } else {
      ++lost_;
    }
  }
  if (last_seq_ == 0xFFFFFFFFu) request_ = Request::Restart;  // Numbers run out.
  send_events(now);
}

void Device::buffer_lost(Micros now) {
  if (lost_ == 0 || buffer_.size() + 1 >= features_.buffer || last_seq_ == 0xFFFFFFFFu) return;
  buffer_.push_back(
      Event{++last_seq_, "LOST " + std::to_string(lost_) + " " + std::to_string(now), lost_});
  lost_ = 0;
}

void Device::send_events(Micros now) {
  if (!events_on_ || !active_ || answering_) return;
  for (const Event& event : buffer_) {
    if (event.seq <= sent_upto_) continue;
    if (event.seq > highest_sent_) {
      // Sent for the first time while all before it were acknowledged: the
      // second before sending again starts now.
      if (acked_ + 1 == event.seq) resend_since_ = now;
      highest_sent_ = event.seq;
    }
    std::vector<std::string> fields = split_words(event.text);
    send_active(Kind::Event, event.seq, std::move(fields));
    sent_upto_ = event.seq;
  }
}

void Device::acknowledge(uint32_t seq, Micros now) {
  seq = std::min(seq, last_seq_);
  if (seq <= acked_) return;
  acked_ = seq;
  resend_since_ = now;
  sent_upto_ = std::max(sent_upto_, acked_);
  while (!buffer_.empty() && buffer_.front().seq <= acked_) buffer_.pop_front();
  buffer_lost(now);
}

void Device::send_active(Kind kind, uint32_t number, std::vector<std::string> fields) {
  if (!active_) return;
  Connection* conn = connection(*active_);
  if (conn == nullptr) return;
  Line line;
  line.kind = kind;
  line.number = number;
  line.fields = std::move(fields);
  if (kind == Kind::Log) line.quoted = {false, true};
  conn->output += line.encode() + "\n";
}

void Device::log(const char* level, const std::string& text) {
  send_active(Kind::Log, 0, {level, text});
}

void Device::edges_lost(uint32_t count, Micros now) {
  if (count == 0) return;
  log("warn", std::to_string(count) + " input edges lost");
  read_inputs_again(now);
}

}  // namespace osc
