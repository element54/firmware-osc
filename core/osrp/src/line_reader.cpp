// SPDX-License-Identifier: GPL-3.0-or-later

#include "osrp/line_reader.hpp"

namespace osrp {

bool LineReader::push(char c) {
  if (ended_) clear();
  if (c != '\n') {
    if (length_ < sizeof line_) {
      line_[length_++] = c;
    } else {
      overlong_ = true;
    }
    return false;
  }
  ended_ = true;
  if (length_ > 0 && line_[length_ - 1] == '\r') --length_;
  if (overlong_ || length_ > kMaxLine) {
    length_ = 0;
    return false;
  }
  return true;
}

}  // namespace osrp
