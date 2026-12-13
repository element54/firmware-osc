// SPDX-License-Identifier: GPL-3.0-or-later
//
// The device's configuration (section 4.3), inputs (4.4), outputs and links
// (4.5).

#include <algorithm>
#include <optional>
#include <utility>

#include "osc/device.hpp"
#include "osc/sha256.hpp"
#include "text.hpp"

namespace osc {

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

Line make(std::vector<std::string> fields) {
  Line line;
  line.kind = Kind::Response;
  line.fields = std::move(fields);
  return line;
}

/// The fields of a configuration line after its arguments: `key=value`,
/// each key once.
bool fields_of(const std::vector<std::string>& words, std::size_t from,
               std::vector<std::pair<std::string_view, std::string_view>>& fields) {
  for (std::size_t i = from; i < words.size(); ++i) {
    std::string_view key, value;
    if (!text::key_value(words[i], key, value) || key.empty()) return false;
    for (const auto& field : fields) {
      if (field.first == key) return false;
    }
    fields.emplace_back(key, value);
  }
  return true;
}

}  // namespace

Device::Answer Device::configure(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  if (words.size() < 2) return err("unknown_command");
  const std::string& what = words[1];
  const bool line = what == "IN" || what == "OUT" || what == "LINK" || what == "WATCHDOG";
  if (what == "SENSOR") return err("unsupported");
  if (what != "BEGIN" && what != "END" && what != "CLEAR" && !line) return err("unknown_command");
  if (what == "BEGIN") {
    collecting_ = Config{};
    collecting_->present = true;
    spoiled_ = nullptr;
    return Answer{{}, make({"OK"})};
  }
  if (what == "CLEAR") {
    collecting_.reset();
    apply(Config{}, now);
    storage_.erase("cfg");
    return Answer{{}, make({"OK"})};
  }
  if (what == "END") {
    bool save = false;
    bool malformed = false;
    for (std::size_t i = 2; i < words.size(); ++i) {
      std::string_view key, value;
      if (!text::key_value(words[i], key, value)) {
        malformed = true;
      } else if (key == "save") {
        if (value != "0" && value != "1") malformed = true;
        save = value == "1";
      }
    }
    // The general order of section 2: unsupported, not_configured,
    // bad_args; a refused line's code before the checks of the whole.
    std::optional<Config> collected = std::move(collecting_);
    collecting_.reset();
    const char* spoiled = spoiled_;
    spoiled_ = nullptr;
    if (save && !features_.persist) return err("unsupported");
    if (!collected) return err("not_configured");
    Config config = std::move(*collected);
    if (spoiled != nullptr) return err(spoiled);
    if (malformed) return err("bad_args");
    if (const char* problem = check(config)) return err(problem);
    config.cfg = text::hex(Sha256::of(canonical(config)).data(), 8);
    if (save && !storage_.save("cfg", canonical(config))) return err("storage");
    apply(std::move(config), now);
    return Answer{{}, make({"OK", "cfg=" + config_.cfg})};
  }
  if (!collecting_) return err("not_configured");
  const std::vector<std::string> rest(words.begin() + 1, words.end());
  if (const char* problem = add_line(*collecting_, rest)) {
    if (spoiled_ == nullptr) spoiled_ = problem;
    return err(problem);
  }
  return Answer{{}, make({"OK"})};
}

const char* Device::add_line(Config& config, const std::vector<std::string>& words) const {
  if (words.empty()) return "bad_args";
  const std::string& what = words[0];
  std::vector<std::pair<std::string_view, std::string_view>> fields;
  if (what == "IN") {
    uint8_t id = 0;
    if (words.size() < 2 || !text::parse_pin(words[1], id) || !fields_of(words, 2, fields)) {
      return "bad_args";
    }
    Input input{id, Pull::None, 0, Level::Low, Level::Low, false, false, 0, 0};
    for (const auto& [key, value] : fields) {
      if (key == "pull") {
        if (value == "up") {
          input.pull = Pull::Up;
        } else if (value == "down") {
          input.pull = Pull::Down;
        } else if (value == "none") {
          input.pull = Pull::None;
        } else {
          return "bad_args";
        }
      } else if (key == "debounce") {
        uint64_t debounce = 0;
        if (!text::parse_number(value, kMaxDebounce, debounce)) return "bad_args";
        input.debounce_us = static_cast<uint32_t>(debounce);
      } else {
        return "bad_args";
      }
    }
    const PinInfo* info = pin(id);
    if (info == nullptr) return "no_such_pin";
    if (!info->in || (input.pull == Pull::Up && !info->pullup) ||
        (input.pull == Pull::Down && !info->pulldown)) {
      return "pin_cannot";
    }
    // A later line for the same input replaces the earlier one.
    config.inputs.erase(std::remove_if(config.inputs.begin(), config.inputs.end(),
                                       [id](const Input& i) { return i.pin == id; }),
                        config.inputs.end());
    config.inputs.push_back(input);
  } else if (what == "OUT") {
    uint8_t id = 0;
    if (words.size() < 2 || !text::parse_pin(words[1], id) || !fields_of(words, 2, fields)) {
      return "bad_args";
    }
    Level init = Level::Low;
    std::optional<Level> safe;
    for (const auto& [key, value] : fields) {
      Level level;
      if (!parse_level(value, level)) return "bad_args";
      if (key == "init") {
        init = level;
      } else if (key == "safe") {
        safe = level;
      } else {
        return "bad_args";
      }
    }
    const PinInfo* info = pin(id);
    if (info == nullptr) return "no_such_pin";
    if (!info->out) return "pin_cannot";
    config.outputs.erase(std::remove_if(config.outputs.begin(), config.outputs.end(),
                                        [id](const Output& o) { return o.pin == id; }),
                         config.outputs.end());
    config.outputs.push_back(Output{id, init, safe.value_or(init), init, 0});
  } else if (what == "LINK") {
    uint8_t in = 0, out = 0;
    if (words.size() < 3 || !text::parse_pin(words[1], in) || !text::parse_pin(words[2], out) ||
        !fields_of(words, 3, fields)) {
      return "bad_args";
    }
    Link link{in, out, Level::Low, Level::Low, true, false};
    bool has_when = false, has_set = false;
    for (const auto& [key, value] : fields) {
      if (key == "when") {
        if (!parse_level(value, link.when)) return "bad_args";
        has_when = true;
      } else if (key == "set") {
        if (!parse_level(value, link.set)) return "bad_args";
        has_set = true;
      } else if (key == "mode") {
        if (value == "latch") {
          link.latch = true;
        } else if (value == "follow") {
          link.latch = false;
        } else {
          return "bad_args";
        }
      } else {
        return "bad_args";
      }
    }
    if (!has_when || !has_set) return "bad_args";
    if (pin(in) == nullptr || pin(out) == nullptr) return "no_such_pin";
    // The specification sets no limit; memory does (a line costs a
    // little, and the checks of the whole grow with the square).
    if (config.links.size() >= kMaxLinks) return "too_long";
    config.links.push_back(link);
  } else if (what == "WATCHDOG") {
    uint64_t ms = 0;
    if (words.size() != 2 || !text::parse_number(words[1], kMaxWatchdogMs, ms) ||
        ms < kMinWatchdogMs) {
      return "bad_args";
    }
    config.watchdog_ms = static_cast<uint32_t>(ms);
  } else {
    return "bad_args";
  }
  return nullptr;
}

const char* Device::check(const Config& config) const {
  std::vector<uint8_t> used;
  auto claim = [&used](uint8_t pin) {
    if (std::find(used.begin(), used.end(), pin) != used.end()) return false;
    used.push_back(pin);
    return true;
  };
  for (const Input& input : config.inputs) {
    if (!claim(input.pin)) return "pin_in_use";
  }
  for (const Output& output : config.outputs) {
    if (!claim(output.pin)) return "pin_in_use";
  }
  for (const Link& link : config.links) {
    const bool input = std::any_of(config.inputs.begin(), config.inputs.end(),
                                   [&](const Input& i) { return i.pin == link.input; });
    const bool output = std::any_of(config.outputs.begin(), config.outputs.end(),
                                    [&](const Output& o) { return o.pin == link.output; });
    if (!input || !output) return "not_configured";
  }
  for (std::size_t i = 0; i < config.links.size(); ++i) {
    const Link& link = config.links[i];
    const auto target = std::find_if(config.outputs.begin(), config.outputs.end(),
                                     [&](const Output& o) { return o.pin == link.output; });
    if (link.set != target->safe) return "bad_args";
    for (std::size_t k = 0; k < i; ++k) {
      if (config.links[k].input == link.input && config.links[k].output == link.output) {
        return "bad_args";
      }
    }
  }
  return nullptr;
}

std::string Device::canonical(const Config& config) {
  std::string form;
  std::vector<const Input*> inputs;
  for (const Input& input : config.inputs) inputs.push_back(&input);
  std::sort(inputs.begin(), inputs.end(), [](const Input* a, const Input* b) { return a->pin < b->pin; });
  for (const Input* input : inputs) {
    form += "IN " + std::to_string(input->pin);
    if (input->pull == Pull::Up) form += " pull=up";
    if (input->pull == Pull::Down) form += " pull=down";
    if (input->debounce_us != 0) form += " debounce=" + std::to_string(input->debounce_us);
    form += "\n";
  }
  std::vector<const Output*> outputs;
  for (const Output& output : config.outputs) outputs.push_back(&output);
  std::sort(outputs.begin(), outputs.end(),
            [](const Output* a, const Output* b) { return a->pin < b->pin; });
  for (const Output* output : outputs) {
    form += "OUT " + std::to_string(output->pin);
    if (output->init != Level::Low) form += std::string(" init=") + level_text(output->init);
    // `safe` defaults to `init`.
    if (output->safe != output->init) form += std::string(" safe=") + level_text(output->safe);
    form += "\n";
  }
  for (const Link& link : config.links) {
    form += "LINK " + std::to_string(link.input) + " " + std::to_string(link.output) +
            " when=" + level_text(link.when) + " set=" + level_text(link.set);
    if (!link.latch) form += " mode=follow";
    form += "\n";
  }
  if (config.watchdog_ms != kDefaultWatchdogMs) {
    form += "WATCHDOG " + std::to_string(config.watchdog_ms) + "\n";
  }
  return form;
}

void Device::apply(Config config, Micros now) {
  if (config.present) {
    config.cfg = text::hex(Sha256::of(canonical(config)).data(), 8);
  } else {
    config.cfg = "none";
  }
  const Config old = std::move(config_);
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
  auto same_input = [&](const Input& input) {
    const Input* before = old_input(input.pin);
    return before != nullptr && before->pull == input.pull && before->debounce_us == input.debounce_us;
  };
  auto kept_output = [&](const Output& output) {
    const Output* before = old_output(output.pin);
    return before != nullptr && before->safe == output.safe;
  };
  std::array<bool, 129> was_held{};
  for (const Output& output : old.outputs) was_held[output.pin] = output.holders > 0;
  auto held_before = [&was_held](uint8_t pin) { return was_held[pin]; };

  // Pins no longer used float again.
  for (const Input& input : old.inputs) {
    const bool used = std::any_of(config.inputs.begin(), config.inputs.end(),
                                  [&](const Input& i) { return i.pin == input.pin; }) ||
                      std::any_of(config.outputs.begin(), config.outputs.end(),
                                  [&](const Output& o) { return o.pin == input.pin; });
    if (!used) hardware_.release(input.pin);
  }
  for (const Output& output : old.outputs) {
    const bool used = std::any_of(config.inputs.begin(), config.inputs.end(),
                                  [&](const Input& i) { return i.pin == output.pin; }) ||
                      std::any_of(config.outputs.begin(), config.outputs.end(),
                                  [&](const Output& o) { return o.pin == output.pin; });
    if (!used) hardware_.release(output.pin);
  }

  // Inputs: an unchanged line keeps its level and a change under way.
  for (Input& input : config.inputs) {
    if (same_input(input)) {
      input = *old_input(input.pin);
    } else {
      hardware_.make_input(input.pin, input.pull);
      input.reported = input.raw = hardware_.read(input.pin);
      input.pending = false;
      input.bounced = false;
      input.first_edge = input.last_edge = now;
    }
  }
  // Outputs: one kept with the same `safe` keeps its wanted level; a new
  // one starts at `init`, or at `safe` in the safe state.
  std::vector<bool> kept;
  for (Output& output : config.outputs) {
    kept.push_back(kept_output(output));
    if (kept.back()) {
      output.wanted = old_output(output.pin)->wanted;
    } else {
      output.wanted = outputs_safe_ ? output.safe : output.init;
    }
  }
  // Links: an unchanged one keeps its state; any other holds if its
  // input's reported level is `when`.
  for (Link& link : config.links) {
    const Input* in = nullptr;
    for (const Input& i : config.inputs) {
      if (i.pin == link.input) in = &i;
    }
    const Output* out = nullptr;
    for (const Output& o : config.outputs) {
      if (o.pin == link.output) out = &o;
    }
    const Link* before = nullptr;
    for (const Link& l : old.links) {
      if (l.input == link.input && l.output == link.output && l.when == link.when &&
          l.set == link.set && l.latch == link.latch) {
        before = &l;
      }
    }
    if (before != nullptr && in != nullptr && out != nullptr && same_input(*in) && kept_output(*out)) {
      link.holding = before->holding;
    } else {
      link.holding = in != nullptr && in->reported == link.when;
    }
  }

  config_ = std::move(config);
  index_outputs();
  for (std::size_t i = 0; i < config_.outputs.size(); ++i) {
    const Output& output = config_.outputs[i];
    const Output* before = old_output(output.pin);
    if (before != nullptr) {
      drive(output);
    } else {
      hardware_.make_output(output.pin, level_of(output));
    }
  }

  // Releases by ascending output, then holds in the order of the links.
  std::vector<uint8_t> released;
  for (const Output& output : old.outputs) {
    if (held_before(output.pin) && !held_output(output.pin)) released.push_back(output.pin);
  }
  std::sort(released.begin(), released.end());
  for (uint8_t pin : released) {
    push_event("LINK " + std::to_string(pin) + " released " + std::to_string(now), now);
  }
  std::vector<uint8_t> held;
  for (const Link& link : config_.links) {
    if (!link.holding || held_before(link.output)) continue;
    if (std::find(held.begin(), held.end(), link.output) != held.end()) continue;
    held.push_back(link.output);
    push_event("LINK " + std::to_string(link.output) + " held " + std::to_string(now), now);
  }
}

Device::Answer Device::out(const std::vector<std::string>& words) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  std::vector<std::pair<uint8_t, Level>> changes;
  for (std::size_t i = 1; i < words.size(); ++i) {
    std::string_view key, value;
    uint8_t id = 0;
    Level level;
    if (!text::key_value(words[i], key, value) || !text::parse_pin(key, id) ||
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
    if (output(change.first) == nullptr) return err("not_configured");
  }
  for (const auto& [id, level] : changes) {
    Output* target = output(id);
    target->wanted = level;
  }
  // The host is there: the outputs' part of the safe state is over.
  outputs_safe_ = false;
  for (const auto& change : changes) drive(*output(change.first));
  return Answer{{}, make({"OK"})};
}

Device::Answer Device::release_outputs(const std::vector<std::string>& words, Micros now) {
  auto err = [](const char* code) { return Answer{{}, make({"ERR", code})}; };
  std::vector<uint8_t> targets;
  for (std::size_t i = 1; i < words.size(); ++i) {
    uint8_t id = 0;
    if (!text::parse_pin(words[i], id)) return err("bad_args");
    if (std::find(targets.begin(), targets.end(), id) != targets.end()) return err("bad_args");
    targets.push_back(id);
  }
  if (targets.empty()) return err("bad_args");
  for (uint8_t id : targets) {
    if (pin(id) == nullptr) return err("no_such_pin");
  }
  for (uint8_t id : targets) {
    if (output(id) == nullptr) return err("not_configured");
  }
  for (uint8_t id : targets) {
    if (!held_output(id)) continue;
    // Latches let go; what a switch holds stays held.
    for (Link& link : config_.links) {
      if (link.output == id && link.latch) set_holding(link, false);
    }
    if (held_output(id)) continue;
    drive(*output(id));
    push_event("LINK " + std::to_string(id) + " released " + std::to_string(now), now);
  }
  return Answer{{}, make({"OK"})};
}

Device::Answer Device::io() const {
  Answer answer{{}, make({"OK"})};
  std::vector<std::pair<uint8_t, Level>> levels;
  for (const Input& input : config_.inputs) levels.emplace_back(input.pin, input.reported);
  for (const Output& o : config_.outputs) levels.emplace_back(o.pin, level_of(o));
  std::sort(levels.begin(), levels.end());
  for (const auto& [pin, level] : levels) {
    answer.data.push_back(make({"LEVEL", std::to_string(pin), level_text(level)}));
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

bool Device::held_output(uint8_t pin) const {
  const Output* o = output(pin);
  return o != nullptr && o->holders > 0;
}

void Device::set_holding(Link& link, bool holding) {
  if (link.holding == holding) return;
  link.holding = holding;
  if (Output* o = output(link.output)) {
    o->holders = static_cast<uint16_t>(holding ? o->holders + 1 : o->holders - 1);
  }
}

void Device::index_outputs() {
  output_at_.fill(-1);
  for (std::size_t i = 0; i < config_.outputs.size(); ++i) {
    config_.outputs[i].holders = 0;
    output_at_[config_.outputs[i].pin] = static_cast<int16_t>(i);
  }
  for (const Link& link : config_.links) {
    if (!link.holding) continue;
    if (Output* o = output(link.output)) ++o->holders;
  }
}

Level Device::level_of(const Output& o) const {
  // Held, an output is at its safe level, which every link sets.
  return held_output(o.pin) ? o.safe : o.wanted;
}

void Device::drive(const Output& o) {
  hardware_.write(o.pin, level_of(o));
}

void Device::edge(uint8_t pin, Level level, Micros at) {
  Input* target = input(pin);
  if (target == nullptr) return;
  // A change due before this edge was stable long enough: reported first,
  // so a pulse that reaches the core whole is not lost. One due now waits
  // for `poll`, which reports changes of the same instant by pin; but this
  // input's own change, due exactly now, has been stable for the debounce
  // time ("that long counts") and goes before the edge that ends it.
  settle(at, false, at);
  if (target->pending && target->last_edge + target->debounce_us == at) commit(*target, at);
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
  for (const auto& entry : due) commit(config_.inputs[entry.second], now);
}

void Device::commit(Input& in, Micros now) {
  in.pending = false;
  in.bounced = false;
  in.reported = in.raw;
  push_event("IN " + std::to_string(in.pin) + " " + level_text(in.reported) + " " +
                 std::to_string(in.first_edge),
             now);
  // Its LINK events follow, in the order of the links.
  for (Link& link : config_.links) {
    if (link.input != in.pin) continue;
    const bool was = held_output(link.output);
    if (in.reported == link.when) {
      set_holding(link, true);
    } else if (!link.latch) {
      set_holding(link, false);
    } else {
      continue;
    }
    const bool is = held_output(link.output);
    if (was == is) continue;
    if (const Output* target = output(link.output)) drive(*target);
    push_event("LINK " + std::to_string(link.output) + (is ? " held " : " released ") +
                   std::to_string(now),
               now);
  }
}

}  // namespace osc
