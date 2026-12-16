// SPDX-License-Identifier: MIT
//
// The device: connections, HELLO, commands and their timing, events and
// ticks, the trial of a new firmware. The configuration, the own
// operation, inputs and outputs are in device_io.cpp; the name and the
// settings in device_settings.cpp; the update in device_update.cpp.

#include <algorithm>
#include <utility>

#include "device_parts.hpp"
#include "osc/device.hpp"
#include "text.hpp"

namespace osc {

using parts::response;

namespace {

constexpr uint64_t kMajor = 1;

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

Device::Answer Device::ok(std::vector<std::string> fields) {
  fields.insert(fields.begin(), "OK");
  return Answer{{}, response(std::move(fields))};
}

Device::Answer Device::err(const char* code) {
  return Answer{{}, response({"ERR", code})};
}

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
    const bool twice = std::any_of(settings.begin(), settings.end(),
                                   [&](const Setting& s) { return s.key == setting.key; });
    if (!setting_valid(setting) || twice) continue;
    if (!setting_fits(setting)) setting.help.clear();
    if (!setting_fits(setting)) continue;
    settings.push_back(std::move(setting));
    if (settings.size() == 64) break;
  }
  features_.settings = std::move(settings);
  for (const Setting& setting : features_.settings) values_.push_back(setting.initial);
  in_force_ = values_;
}

// ---------------------------------------------------------------------------
// Start

void Device::begin(Micros now, Start start) {
  last_tick_ = now;
  std::string stored;
  if (features_.name && storage_.load("name", stored) && stored.size() <= kMaxName) name_ = stored;
  if (!features_.settings.empty() && storage_.load("settings", stored)) {
    std::size_t at = 0;
    while (at < stored.size()) {
      std::size_t end = stored.find('\n', at);
      if (end == std::string::npos) end = stored.size();
      std::string_view entry(stored.data() + at, end - at);
      std::string_view key, value;
      const int index = text::key_value(entry, key, value) ? setting_index(key) : -1;
      std::string normal;
      if (index >= 0 && read_setting(features_.settings[static_cast<std::size_t>(index)], value,
                                     normal) == nullptr) {
        values_[static_cast<std::size_t>(index)] = normal;
      }
      at = end + 1;
    }
    in_force_ = values_;
  }
  // What earlier firmware stored and this one no longer uses: a key for
  // proofs, and a configuration of another form.
  for (const char* old : {"key", "cfg"}) {
    if (storage_.load(old, stored)) storage_.erase(old);
  }
  // The own operation: the latest configuration a host put in force. At
  // power-up it switches the track power on, unless a chaos input stands
  // at its level; after any other start it waits for someone to act.
  Config own;
  if (storage_.load("own", stored) && read_stored(stored, own)) stored_ = stored;
  apply(std::move(own), now);
  own_on_ = start == Start::PowerUp && !stored_.empty() && !chaos_standing();
  drive_own();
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
  connections_.push_back(Connection{conn, transport, {}});
}

void Device::closed(ConnId conn, Micros) {
  if (active_ == conn) end_active();
  connections_.erase(std::remove_if(connections_.begin(), connections_.end(),
                                    [conn](const Connection& c) { return c.id == conn; }),
                     connections_.end());
}

void Device::end_active() {
  // Switches nothing (section 4.6).
  active_.reset();
  events_on_ = false;
  keep_rule_.ended();
  drop_pending();
}

void Device::drop_pending() {
  collecting_.reset();
  spoiled_ = nullptr;
  drop_update();
}

std::optional<Transport> Device::active_transport() const {
  if (!active_) return std::nullopt;
  const Connection* c = connection(*active_);
  if (c == nullptr) return std::nullopt;
  return c->transport;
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
  // What is due before the line is read: the end of a pause for flash
  // work, inputs to read again.
  if (pausing() && now >= work_.until) finish_work(now);
  if (flashed_) {
    flashed_ = false;
    read_inputs_again(now);
  }
  Line line;
  if (Line::parse(text, line) != LineError::None) return;  // Not valid: dropped.
  // From the host only C and A lines are valid (section 2): a terminal
  // echoing the device's lines is no host.
  if (line.kind != Kind::Command && line.kind != Kind::Ack) return;
  const bool is_hello = line.kind == Kind::Command && line.fields[0] == "HELLO";
  if (active_ != id) {
    // Not active: HELLO only (section 3).
    if (is_hello) hello(id, line, now);
    return;
  }
  // A valid line on the active connection may keep a firmware on trial,
  // before it is carried out, whatever it answers (section 8).
  watch_trial(id, now);
  if (line.kind == Kind::Ack) {
    // Taken at once, also while a command is under way.
    acknowledge(line.number, now);
    send_events();
    return;
  }
  if (is_hello) {
    hello(id, line, now);
    return;
  }
  // One command at a time: others that come meanwhile are dropped.
  if (work_.on) return;
  wrote_flash_ = false;
  answering_ = true;
  Answer answer = command(id, line, now);
  answering_ = false;
  if (wrote_flash_ && features_.flash_misses_edges) flashed_ = true;
  const std::string& word = line.fields[0];
  const bool flash_command = word == "NAME" || word == "SET" || word == "UPDATE";
  if (answer.later) {
    // Hashing an image: answered from `poll`.
  } else if (wrote_flash_ && flash_command && flash_work_ > 0) {
    // Simulated flash work: the response follows at the end of the pause.
    work_ = Work{};
    work_.on = true;
    work_.conn = id;
    work_.number = line.number;
    work_.read_at = now;
    work_.flash = true;
    work_.until = now + flash_work_;
    work_.answer = std::move(answer);
    if (flash_work_ > kFirstLineWithin) {
      send_wait(id, line.number);
      work_.waited = true;
    }
  } else {
    send(id, line.number, std::move(answer));
  }
  // Events after the response, e.g. those START sends again.
  send_events();
}

void Device::send(ConnId conn, uint32_t number, Answer answer) {
  Connection* c = connection(conn);
  if (c == nullptr) return;
  for (Line& data : answer.data) {
    data.kind = Kind::Response;
    data.number = number;
    c->output += data.encode() + "\n";
  }
  answer.final.kind = Kind::Response;
  answer.final.number = number;
  c->output += answer.final.encode() + "\n";
}

void Device::send_wait(ConnId conn, uint32_t number) {
  Connection* c = connection(conn);
  if (c == nullptr) return;
  Line wait = response({"WAIT"});
  wait.number = number;
  c->output += wait.encode() + "\n";
}

// ---------------------------------------------------------------------------
// HELLO

Device::Answer Device::hello_answer() const {
  Line final = response({"OK", std::string("proto=") + kProto, "fw=" + identity_.firmware,
                         "board=" + identity_.board, "uid=" + identity_.uid, "name=" + name_,
                         "boot=" + text::hex(identity_.boot, 8), "cfg=" + config_.id,
                         "last=" + std::to_string(last_seq_)});
  if (!host_) final.fields[7] = "cfg=none";
  // Capability `update`: always, as it is now (section 8).
  if (features_.updater != nullptr) {
    final.fields.push_back(features_.updater->on_trial() ? "trial=1" : "trial=0");
  }
  final.quoted.assign(final.fields.size(), false);
  final.quoted[5] = true;  // name
  return Answer{{}, std::move(final)};
}

void Device::hello(ConnId conn, const Line& line, Micros now) {
  // Refused: answered at once, also while a command is under way; the
  // active connection stays as it was.
  uint64_t major = 0;
  if (!parts::arguments(line, 1) || !text::parse_number(line.fields[1], 0xFFFFFFFFull, major)) {
    send(conn, line.number, err("bad_args"));
    return;
  }
  if (major != kMajor) {
    send(conn, line.number, Answer{{}, response({"ERR", "unsupported", std::string("proto=") + kProto})});
    return;
  }
  if (work_.on) {
    if (update_.hashing) {
      // Hashing can stop at once: the update is called off and the HELLO
      // answered now.
      work_ = Work{};
      greet(conn, line.number, now);
      return;
    }
    // Any other command runs to its end without the rest of its response;
    // an update is called off after the step under way. The HELLO is
    // answered then, with WAIT first if that is more than 1 s away.
    work_.cut = true;
    waiting_.push_back(Hello{conn, line.number});
    if (work_.flash && work_.until - now > kFirstLineWithin) send_wait(conn, line.number);
    return;
  }
  greet(conn, line.number, now);
}

void Device::greet(ConnId conn, uint32_t number, Micros now) {
  if (connection(conn) == nullptr) return;
  if (active_ != conn) {
    if (active_) {
      // The connection active before ends: TCP closed, Bluetooth LE
      // disconnected; a serial link stays open (section 3).
      const ConnId before = *active_;
      const Connection* old = connection(before);
      const bool close = old != nullptr && old->transport != Transport::Serial;
      end_active();
      if (close) {
        ended_.push_back(before);
        closed(before, now);
      }
    }
    active_ = conn;
    keep_rule_.activated(conn, now);
  }
  // Changes nothing about the operation (section 4.1).
  drop_pending();
  events_on_ = false;
  greeted_ = true;
  last_tick_ = now;
  send(conn, number, hello_answer());
}

// ---------------------------------------------------------------------------
// Commands

Device::Answer Device::command(ConnId conn, const Line& line, Micros now) {
  const std::string& word = line.fields[0];
  if (word == "CAPS") return caps(line);
  if (word == "PINS") return pins(line);
  if (word == "CFG") return configure(line, now);
  if (word == "START") return start(line, now);
  if (word == "OUT") return out(line);
  if (word == "IO") return io(line);
  if (word == "PING") {
    if (!parts::arguments(line, 0)) return err("bad_args");
    return ok({std::to_string(now)});
  }
  if (word == "NAME") return set_name(line);
  if (word == "BYE") return bye(line, now);
  if (word == "RESTART") return restart(line);
  if (word == "SETTINGS") return list_settings(line);
  if (word == "SET") return set(line, now);
  if (word == "UPDATE") return update(conn, line, now);
  return err("unknown_command");
}

Device::Answer Device::caps(const Line& line) const {
  if (!parts::arguments(line, 0)) return err("bad_args");
  // In the order of section 6.
  Answer answer = ok();
  answer.data.push_back(response({"CAP", "io"}));
  if (!features_.settings.empty()) answer.data.push_back(response({"CAP", "settings"}));
  if (features_.updater != nullptr) {
    answer.data.push_back(
        response({"CAP", "update", "max=" + std::to_string(features_.updater->max_size())}));
  }
  return answer;
}

Device::Answer Device::pins(const Line& line) const {
  if (!parts::arguments(line, 0)) return err("bad_args");
  Answer answer = ok();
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
    answer.data.push_back(response({"PIN", std::to_string(pin.id), pin.label, caps}));
  }
  return answer;
}

Device::Answer Device::start(const Line& line, Micros) {
  if (!parts::arguments(line, 0)) return err("bad_args");
  // Every buffered event is sent again, after the response.
  events_on_ = true;
  sent_upto_ = acked_;
  return ok({"first=" + std::to_string(static_cast<uint64_t>(acked_) + 1)});
}

Device::Answer Device::bye(const Line& line, Micros now) {
  if (!parts::arguments(line, 0)) return err("bad_args");
  // The connection is no longer active; its response still goes out.
  end_active();
  // With a configuration: outputs off at once, back to the own operation,
  // which keeps them off until someone acts (section 4.7).
  if (host_) end_host_operation(now);
  return ok();
}

Device::Answer Device::restart(const Line& line) {
  if (!parts::arguments(line, 0)) return err("bad_args");
  // Not while a configuration is in force (section 4.7).
  if (host_) return err("busy");
  request_ = Request::Restart;
  return ok();
}

// ---------------------------------------------------------------------------
// Work that takes long, ticks

void Device::finish_work(Micros now) {
  Work done = std::move(work_);
  work_ = Work{};
  if (done.flash) {
    // The end of the pause: inputs read again, as after missed edges
    // (section 4.6); ticks count from here.
    if (!done.cut) send(done.conn, done.number, std::move(done.answer));
    read_inputs_again(done.until);
    last_tick_ = done.until;
  } else if (!done.cut) {
    send(done.conn, done.number, finish_hashing());
  } else {
    drop_update();
  }
  std::vector<Hello> waiting = std::move(waiting_);
  waiting_.clear();
  for (const Hello& h : waiting) greet(h.conn, h.number, now);
}

void Device::poll(Micros now) {
  if (flashed_) {
    flashed_ = false;
    read_inputs_again(now);
  }
  if (work_.on) {
    if (work_.flash) {
      if (now >= work_.until) finish_work(now);
    } else if (update_.hashing && hash_step()) {
      finish_work(now);
    } else if (!work_.waited && now - work_.read_at >= kWaitAfter) {
      // Hashing goes on: the first line within 1 s is WAIT (section 2).
      work_.waited = true;
      send_wait(work_.conn, work_.number);
    }
  }
  if (pausing()) return;  // No edges, no ticks (section 4.6).
  settle(now, true, now);
  after_commits(now);
  send_events();
  if (active_ && now - last_tick_ >= kTickEvery) {
    last_tick_ = now;
    if (Connection* c = connection(*active_)) {
      Line tick;
      tick.kind = Kind::Tick;
      tick.fields = {std::to_string(now), std::to_string(last_seq_)};
      c->output += tick.encode() + "\n";
    }
  }
}

// ---------------------------------------------------------------------------
// Events

void Device::push_event(std::string text, Micros now) {
  if (last_seq_ == 0xFFFFFFFFu) {
    // Every number is given: counted as lost until the device restarts.
    ++lost_;
    return;
  }
  buffer_lost(now);
  if (lost_ == 0 && buffer_.size() < features_.buffer) {
    buffer_.push_back(Event{++last_seq_, std::move(text)});
  } else {
    ++lost_;
  }
  send_events();
}

void Device::buffer_lost(Micros now) {
  if (lost_ == 0 || buffer_.size() >= features_.buffer || last_seq_ == 0xFFFFFFFFu) return;
  buffer_.push_back(Event{++last_seq_, "LOST " + std::to_string(lost_) + " " + std::to_string(now)});
  lost_ = 0;
}

void Device::send_events() {
  if (!events_on_ || !active_ || answering_) return;
  Connection* c = connection(*active_);
  if (c == nullptr) return;
  for (const Event& event : buffer_) {
    if (event.seq <= sent_upto_) continue;
    Line line;
    line.kind = Kind::Event;
    line.number = event.seq;
    line.fields = split_words(event.text);
    c->output += line.encode() + "\n";
    sent_upto_ = event.seq;
  }
}

void Device::acknowledge(uint32_t seq, Micros now) {
  // Beyond the last event given: up to that one (section 4.4).
  seq = std::min(seq, last_seq_);
  if (seq <= acked_) return;
  acked_ = seq;
  sent_upto_ = std::max(sent_upto_, acked_);
  while (!buffer_.empty() && buffer_.front().seq <= acked_) buffer_.pop_front();
  buffer_lost(now);
}

void Device::log(const char* level, const std::string& text) {
  // Plain text, never the start of an OSRP line (section 3).
  if (!active_) return;
  Connection* c = connection(*active_);
  if (c == nullptr) return;
  c->output += std::string("log ") + level + ": " + text + "\n";
}

void Device::edges_lost(uint32_t count, Micros now) {
  if (count == 0) return;
  log("warn", std::to_string(count) + " input edges lost");
  read_inputs_again(now);
}

// ---------------------------------------------------------------------------
// Trial

void Device::watch_trial(ConnId conn, Micros now) {
  if (features_.updater == nullptr || keep_failed_ || !features_.updater->on_trial()) return;
  if (keep_rule_.keeps(conn, now)) keep(now);
}

bool Device::keep(Micros now) {
  // A keep that fails leaves the firmware on trial: no KEPT, so the host
  // does not take it for kept (section 8), and no second try, each of
  // which may block the board for its flash work, until the next start.
  if (!features_.updater->keep()) {
    keep_failed_ = true;
    log("error", "could not keep the firmware: it stays on trial");
    return false;
  }
  push_event("KEPT " + std::to_string(now), now);
  return true;
}

bool Device::keep_firmware(Micros now) {
  if (features_.updater == nullptr || keep_failed_ || !features_.updater->on_trial() ||
      !greeted_) {
    return false;
  }
  return keep(now);
}

}  // namespace osc
