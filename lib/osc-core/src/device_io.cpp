// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's configuration (section 4.3), its own operation, inputs
// (4.4), outputs (4.5) and actions at the device (4.6).

#include <algorithm>
#include <utility>

#include "device_parts.hpp"
#include "osc/device.hpp"
#include "text.hpp"

namespace osc {

using parts::response;

namespace {

const char* level_text(Level level) {
  return level == Level::High ? "H" : "L";
}

bool parse_level(std::string_view text, Level& level) {
  if (text == "H") {
    level = Level::High;
    return true;
  }
  if (text == "L") {
    level = Level::Low;
    return true;
  }
  return false;
}

Level other(Level level) {
  return level == Level::High ? Level::Low : Level::High;
}

/// A token the host chooses (section 2): 1–32 bytes of letters, digits,
/// `_` and `-`.
bool is_id(std::string_view text) {
  if (text.empty() || text.size() > 32) return false;
  return std::all_of(text.begin(), text.end(), [](char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '-';
  });
}

}  // namespace

// ---------------------------------------------------------------------------
// Configuration

Device::Answer Device::configure(const Line& line, Micros now) {
  if (line.fields.size() < 2) return err("unknown_command");
  const std::string& what = line.fields[1];
  if (what == "BEGIN") {
    // A refused BEGIN keeps the collection.
    if (!parts::arguments(line, 1)) return err("bad_args");
    collecting_ = Config{};
    spoiled_ = nullptr;
    return ok();
  }
  if (what == "END") {
    // Nothing is collected afterwards, whatever it answers.
    std::optional<Config> collected = std::move(collecting_);
    collecting_.reset();
    const char* spoiled = spoiled_;
    spoiled_ = nullptr;
    if (!collected) return err("not_configured");
    // Its own fault first, then that of the first line refused.
    parts::Fields fields;
    std::string_view id;
    bool twice = false;
    if (!parts::arguments(line, 1, &fields) || !fields.get("id", id, twice) || twice ||
        !is_id(id) || id == "none") {
      return err("bad_args");
    }
    if (spoiled != nullptr) return err(spoiled);
    collected->id = std::string(id);
    // Stored for the own operation (only when it changed, to spare the
    // flash); the configuration comes into force even if storing fails.
    const std::string form = stored_form(*collected);
    if (form != stored_) {
      if (save("own", form)) {
        stored_ = form;
      } else {
        log("warn", "storing the configuration failed");
      }
    }
    host_ = true;
    apply(std::move(*collected), now);
    return ok();
  }
  if (what != "IN" && what != "OUT") return err("unknown_command");
  if (!collecting_) return err("not_configured");
  if (const char* problem = add_line(*collecting_, line, 1)) {
    // Spoils the collection, even if a later line names the same pin.
    if (spoiled_ == nullptr) spoiled_ = problem;
    return err(problem);
  }
  return ok();
}

const char* Device::add_line(Config& config, const Line& line, std::size_t from) const {
  const std::string& what = line.fields[from];
  // `IN <pin>` or `OUT <pin>`, then fields: none the line does not define,
  // none twice.
  parts::Fields fields;
  uint8_t id = 0;
  if (line.fields.size() < from + 2) return "bad_args";
  for (std::size_t i = from + 2; i < line.fields.size(); ++i) {
    if (!line.is_field(i)) return "bad_args";
    const std::string& field = line.fields[i];
    const std::size_t eq = field.find('=');
    fields.list.emplace_back(std::string_view(field).substr(0, eq),
                             std::string_view(field).substr(eq + 1));
  }
  if (!text::parse_pin(line.fields[from + 1], id)) return "bad_args";
  bool twice = false;
  std::string_view value;
  if (what == "IN") {
    if (fields.other_than({"pull", "debounce", "chaos"})) return "bad_args";
    Input input{id, Pull::None, 0, false, Level::Low, Level::Low, Level::Low, false, false, 0, 0};
    if (fields.get("pull", value, twice)) {
      if (value == "up") {
        input.pull = Pull::Up;
      } else if (value == "down") {
        input.pull = Pull::Down;
      } else if (value != "none") {
        return "bad_args";
      }
    }
    if (fields.get("debounce", value, twice)) {
      uint64_t debounce = 0;
      if (!text::parse_number(value, kMaxDebounce, debounce)) return "bad_args";
      input.debounce_us = static_cast<uint32_t>(debounce);
    }
    if (fields.get("chaos", value, twice)) {
      if (!parse_level(value, input.chaos_level)) return "bad_args";
      input.chaos = true;
    }
    if (twice) return "bad_args";
    const PinInfo* info = pin(id);
    if (info == nullptr) return "no_such_pin";
    if (!info->in || (input.pull == Pull::Up && !info->pullup) ||
        (input.pull == Pull::Down && !info->pulldown)) {
      return "pin_cannot";
    }
    // The last line for a pin counts.
    config.outputs.erase(std::remove_if(config.outputs.begin(), config.outputs.end(),
                                        [id](const Output& o) { return o.pin == id; }),
                         config.outputs.end());
    config.inputs.erase(std::remove_if(config.inputs.begin(), config.inputs.end(),
                                       [id](const Input& i) { return i.pin == id; }),
                        config.inputs.end());
    config.inputs.push_back(input);
    return nullptr;
  }
  // OUT
  if (fields.other_than({"off", "chaos"})) return "bad_args";
  Output output{id, Level::Low, false, Level::Low};
  if (!fields.get("off", value, twice) || !parse_level(value, output.off)) return "bad_args";
  if (fields.get("chaos", value, twice)) {
    if (value != "0") return "bad_args";
    output.lamp = true;
  }
  if (twice) return "bad_args";
  const PinInfo* info = pin(id);
  if (info == nullptr) return "no_such_pin";
  if (!info->out) return "pin_cannot";
  config.inputs.erase(std::remove_if(config.inputs.begin(), config.inputs.end(),
                                     [id](const Input& i) { return i.pin == id; }),
                      config.inputs.end());
  config.outputs.erase(std::remove_if(config.outputs.begin(), config.outputs.end(),
                                      [id](const Output& o) { return o.pin == id; }),
                       config.outputs.end());
  config.outputs.push_back(output);
  return nullptr;
}

std::string Device::stored_form(const Config& config) {
  // The configuration lines, one per pin, then the id.
  std::string form;
  for (const Input& input : config.inputs) {
    form += "IN " + std::to_string(input.pin);
    if (input.pull == Pull::Up) form += " pull=up";
    if (input.pull == Pull::Down) form += " pull=down";
    if (input.debounce_us != 0) form += " debounce=" + std::to_string(input.debounce_us);
    if (input.chaos) form += std::string(" chaos=") + level_text(input.chaos_level);
    form += "\n";
  }
  for (const Output& output : config.outputs) {
    form += "OUT " + std::to_string(output.pin) + " off=" + level_text(output.off);
    if (output.lamp) form += " chaos=0";
    form += "\n";
  }
  return form;
}

bool Device::read_stored(const std::string& text, Config& config) const {
  std::size_t at = 0;
  while (at < text.size()) {
    std::size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    Line line;
    std::size_t start = at;
    while (start < end) {
      std::size_t space = text.find(' ', start);
      if (space == std::string::npos || space > end) space = end;
      line.fields.push_back(text.substr(start, space - start));
      start = space + 1;
    }
    line.alone.assign(line.fields.size(), false);
    if (line.fields.empty() || (line.fields[0] != "IN" && line.fields[0] != "OUT") ||
        add_line(config, line, 0) != nullptr) {
      return false;  // One that no longer fits this firmware is not used.
    }
    at = end + 1;
  }
  return true;
}

void Device::apply(Config config, Micros now) {
  Config old = std::move(config_);
  auto old_input = [&old](uint8_t pin) -> const Input* {
    for (const Input& i : old.inputs) {
      if (i.pin == pin) return &i;
    }
    return nullptr;
  };
  auto old_output = [&old](uint8_t pin) -> const Output* {
    for (const Output& o : old.outputs) {
      if (o.pin == pin) return &o;
    }
    return nullptr;
  };
  auto used = [&config](uint8_t pin) {
    return std::any_of(config.inputs.begin(), config.inputs.end(),
                       [&](const Input& i) { return i.pin == pin; }) ||
           std::any_of(config.outputs.begin(), config.outputs.end(),
                       [&](const Output& o) { return o.pin == pin; });
  };
  // Pins the configuration leaves out are released.
  for (const Input& input : old.inputs) {
    if (!used(input.pin)) hardware_.release(input.pin);
  }
  for (const Output& output : old.outputs) {
    if (!used(output.pin)) hardware_.release(output.pin);
  }
  // An input that stays the same keeps its level and a change under way;
  // any other starts at the level it reads, without an event.
  for (Input& input : config.inputs) {
    const Input* before = old_input(input.pin);
    if (before != nullptr && before->pull == input.pull && before->debounce_us == input.debounce_us &&
        before->chaos == input.chaos && (!input.chaos || before->chaos_level == input.chaos_level)) {
      input = *before;
    } else {
      hardware_.make_input(input.pin, input.pull);
      input.reported = input.raw = hardware_.read(input.pin);
      input.pending = false;
      input.bounced = false;
      input.first_edge = input.last_edge = now;
    }
  }
  // A pin that is an output already keeps its level; a new output starts
  // at `off`.
  for (Output& output : config.outputs) {
    const Output* before = old_output(output.pin);
    if (before != nullptr) {
      output.level = before->level;
    } else {
      output.level = output.off;
      hardware_.make_output(output.pin, output.level);
    }
  }
  config_ = std::move(config);
  index_outputs();
  // A chaos input already at its level switches the outputs off now.
  if (host_ && chaos_standing()) chaos_off();
}

// ---------------------------------------------------------------------------
// Host operation and the own operation

void Device::end_host_operation(Micros now) {
  // Every output of the configuration off, then the own operation with
  // the configuration stored, which keeps the track power off until
  // someone acts at the device (section 4.6).
  for (Output& o : config_.outputs) drive(o, o.off);
  host_ = false;
  Config own;
  if (!stored_.empty() && !read_stored(stored_, own)) own = Config{};
  apply(std::move(own), now);
  own_on_ = false;
  drive_own();
}

void Device::drive_own() {
  if (host_) return;
  // Track power is on away from `off`; lamps stay off.
  for (Output& o : config_.outputs) drive(o, own_on_ && !o.lamp ? other(o.off) : o.off);
}

bool Device::chaos_standing() const {
  return std::any_of(config_.inputs.begin(), config_.inputs.end(),
                     [](const Input& i) { return i.chaos && i.reported == i.chaos_level; });
}

void Device::chaos_off() {
  for (Output& o : config_.outputs) {
    if (!o.lamp) drive(o, o.off);
  }
}

void Device::act(Micros now) {
  // While a connection is active an action changes nothing (section 4.6);
  // in the own operation the board's button switches nothing either.
  if (host_ && !active_) end_host_operation(now);
}

// ---------------------------------------------------------------------------
// Outputs

Device::Answer Device::out(const Line& line) {
  std::vector<std::pair<uint8_t, Level>> changes;
  for (std::size_t i = 1; i < line.fields.size(); ++i) {
    std::string_view key, value;
    uint8_t id = 0;
    Level level;
    if (!text::key_value(line.fields[i], key, value) || !text::parse_pin(key, id) ||
        !parse_level(value, level)) {
      return err("bad_args");
    }
    for (const auto& change : changes) {
      if (change.first == id) return err("bad_args");
    }
    changes.emplace_back(id, level);
  }
  if (changes.empty()) return err("bad_args");
  for (const auto& change : changes) {
    if (pin(change.first) == nullptr) return err("no_such_pin");
  }
  for (const auto& change : changes) {
    if (!host_ || output(change.first) == nullptr) return err("not_configured");
  }
  if (chaos_standing()) {
    for (const auto& [id, level] : changes) {
      const Output* o = output(id);
      if (!o->lamp && level != o->off) return err("chaos");
    }
  }
  for (const auto& [id, level] : changes) drive(*output(id), level);
  return ok();
}

Device::Answer Device::io(const Line& line) const {
  if (!parts::arguments(line, 0)) return err("bad_args");
  Answer answer = ok();
  if (!host_) return answer;
  std::vector<std::pair<uint8_t, Level>> levels;
  for (const Input& input : config_.inputs) levels.emplace_back(input.pin, input.reported);
  for (const Output& o : config_.outputs) levels.emplace_back(o.pin, o.level);
  std::sort(levels.begin(), levels.end());
  for (const auto& [pin, level] : levels) {
    answer.data.push_back(response({"LEVEL", std::to_string(pin), level_text(level)}));
  }
  return answer;
}

const PinInfo* Device::pin(uint8_t id) const {
  for (const PinInfo& info : pins_) {
    if (info.id == id) return &info;
  }
  return nullptr;
}

Device::Input* Device::input(uint8_t pin) {
  for (Input& i : config_.inputs) {
    if (i.pin == pin) return &i;
  }
  return nullptr;
}

Device::Output* Device::output(uint8_t pin) {
  if (pin >= output_at_.size() || output_at_[pin] < 0) return nullptr;
  return &config_.outputs[static_cast<std::size_t>(output_at_[pin])];
}

const Device::Output* Device::output(uint8_t pin) const {
  if (pin >= output_at_.size() || output_at_[pin] < 0) return nullptr;
  return &config_.outputs[static_cast<std::size_t>(output_at_[pin])];
}

void Device::index_outputs() {
  output_at_.fill(-1);
  for (std::size_t i = 0; i < config_.outputs.size(); ++i) {
    output_at_[config_.outputs[i].pin] = static_cast<int16_t>(i);
  }
}

void Device::drive(Output& o, Level level) {
  o.level = level;
  hardware_.write(o.pin, level);
}

// ---------------------------------------------------------------------------
// Inputs

void Device::edge(uint8_t pin, Level level, Micros at) {
  // During a pause for flash work the device sees no edges (section 4.6).
  if (pausing()) return;
  Input* target = input(pin);
  if (target == nullptr) return;
  // A change due before this edge was stable long enough: reported first,
  // so a pulse that reaches the core whole is not lost. One due now waits
  // for `poll`, which reports changes of the same instant by pin; but this
  // input's own change, due exactly now, has been stable for the debounce
  // time ("that long counts") and goes before the edge that ends it.
  settle(at, false, at);
  target = input(pin);
  if (target != nullptr && target->pending && target->last_edge + target->debounce_us == at) {
    commit(*target, at);
  }
  after_commits(at);
  target = input(pin);
  if (target == nullptr) return;
  const Micros previous_edge = target->last_edge;
  target->raw = level;
  target->last_edge = at;
  if (level == target->reported) {
    // Back where it was before the change settled: a pulse too short, or
    // a bounce of a change that goes on.
    target->bounced = target->pending;
    target->pending = false;
    return;
  }
  if (!target->pending) {
    target->pending = true;
    // A change that bounced back within the debounce time began at its
    // first edge.
    const bool resumed = target->bounced && at - previous_edge < target->debounce_us;
    if (!resumed) target->first_edge = at;
    target->bounced = false;
  }
}

void Device::read_inputs_again(Micros now) {
  for (Input& input : config_.inputs) {
    const Level level = hardware_.read(input.pin);
    if (level == input.raw && !input.pending) continue;
    // The debounce time runs anew: nothing tells whether the level held.
    input.last_edge = now;
    if (level == input.raw) continue;
    input.raw = level;
    input.pending = level != input.reported;
    input.bounced = false;
    input.first_edge = now;
  }
}

void Device::settle(Micros before, bool inclusive, Micros now) {
  std::vector<std::pair<Micros, std::size_t>> due;
  for (std::size_t i = 0; i < config_.inputs.size(); ++i) {
    const Input& input = config_.inputs[i];
    if (!input.pending) continue;
    const Micros at = input.last_edge + input.debounce_us;
    if (at < before || (inclusive && at == before)) due.emplace_back(at, i);
  }
  std::sort(due.begin(), due.end(), [this](const auto& a, const auto& b) {
    if (a.first != b.first) return a.first < b.first;
    return config_.inputs[a.second].pin < config_.inputs[b.second].pin;
  });
  // `config_` does not change in the loop: an action that ends host
  // operation waits for `after_commits`.
  for (const auto& entry : due) commit(config_.inputs[entry.second], now);
}

void Device::commit(Input& in, Micros now) {
  in.pending = false;
  in.bounced = false;
  in.reported = in.raw;
  const bool fired = in.chaos && in.reported == in.chaos_level;
  if (host_) {
    push_event("IN " + std::to_string(in.pin) + " " + level_text(in.reported) + " " +
                   std::to_string(in.first_edge),
               now);
    if (fired) {
      // At once, in the device (section 4.3); with no connection active
      // the press is also an action that ends host operation, after its
      // IN event (section 4.6).
      chaos_off();
      if (!active_) ending_ = true;
    }
  } else if (!host_ && fired) {
    // The own operation: each activation switches the track power off
    // when it is on and on when it is off.
    own_on_ = !own_on_;
    drive_own();
  }
}

void Device::after_commits(Micros now) {
  if (!ending_) return;
  ending_ = false;
  end_host_operation(now);
}

}  // namespace osc
