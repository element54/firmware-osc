// SPDX-License-Identifier: GPL-3.0-or-later

#include "osrp/links.hpp"

#include "osrp/line.hpp"

namespace osrp {

namespace {

bool is_hello(std::string_view text) {
  if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
  Line line;
  return Line::parse(text, line) == LineError::None && line.kind == Kind::Command &&
         !line.fields.empty() && line.fields[0] == "HELLO";
}

}  // namespace

void Links::switch_to(Link link, Micros now) {
  if (active_ == link) return;
  if (active_ != kNone) device_.closed(now);
  active_ = link;
  if (active_ != kNone) device_.opened(now);
}

void Links::opened(Link link, Micros now) {
  // A new connection on the active link is a new host as well.
  if (active_ == link) switch_to(kNone, now);
  switch_to(link, now);
}

void Links::closed(Link link, Micros now) {
  if (active_ == link) switch_to(kNone, now);
}

void Links::receive(Link link, std::string_view text, Micros now) {
  if (link != active_) {
    if (active_ != kNone && !is_hello(text)) return;
    switch_to(link, now);
  }
  device_.receive(text, now);
}

}  // namespace osrp
