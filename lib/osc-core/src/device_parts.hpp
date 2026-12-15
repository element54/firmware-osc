// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the parts of `osc::Device` (device*.cpp) share: building response
// lines and reading a command's arguments and fields (section 2).

#pragma once

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "osc/line.hpp"

namespace osc {
namespace parts {

/// A response line with these fields (number and kind set when sent).
inline Line response(std::vector<std::string> fields) {
  Line line;
  line.kind = Kind::Response;
  line.fields = std::move(fields);
  return line;
}

/// The `key=value` fields after a command's arguments.
struct Fields {
  std::vector<std::pair<std::string_view, std::string_view>> list;

  /// Field `key`: `false` if it is not given; `twice` if it is given more
  /// than once.
  bool get(std::string_view key, std::string_view& value, bool& twice) const {
    bool found = false;
    for (const auto& [k, v] : list) {
      if (k != key) continue;
      if (found) twice = true;
      value = v;
      found = true;
    }
    return found;
  }
  /// Whether any key but `known` is given.
  bool other_than(std::initializer_list<std::string_view> known) const {
    for (const auto& field : list) {
      bool is_known = false;
      for (std::string_view k : known) is_known = is_known || field.first == k;
      if (!is_known) return true;
    }
    return false;
  }
};

/// Whether `line` (a command, its word first) has exactly `count`
/// arguments after the word, by position, and only `key=value` fields
/// after them, which go to `fields`.
inline bool arguments(const Line& line, std::size_t count, Fields* fields = nullptr) {
  if (line.fields.size() < count + 1) return false;
  for (std::size_t i = count + 1; i < line.fields.size(); ++i) {
    if (!line.is_field(i)) return false;
    if (fields != nullptr) {
      const std::string& field = line.fields[i];
      const std::size_t eq = field.find('=');
      fields->list.emplace_back(std::string_view(field).substr(0, eq),
                                std::string_view(field).substr(eq + 1));
    }
  }
  return true;
}

}  // namespace parts
}  // namespace osc
