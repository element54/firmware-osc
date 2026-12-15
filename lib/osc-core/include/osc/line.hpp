// SPDX-License-Identifier: GPL-3.0-or-later
//
// OSRP lines: reading and writing one line with its checksum, as section 2
// of the OSRP specification (https://github.com/element54/osrp) says.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace osc {

/// The longest line, without its line end.
constexpr std::size_t kMaxLine = 255;

enum class Kind : uint8_t { Command, Response, Event, Ack, Tick };

enum class LineError : uint8_t {
  None,
  TooLong,
  BadCrc,
  BadKind,
  BadNumber,
  NoWord,
  BadField,
  BadQuote,
  BadTick,
};

/// The code of an error, as the test vectors name it.
const char* error_code(LineError error);

/// CRC-16/CCITT-FALSE over `bytes`.
uint16_t crc16(std::string_view bytes, uint16_t crc = 0xFFFF);

struct Line {
  Kind kind = Kind::Command;
  /// 0 for ticks, which have none.
  uint32_t number = 0;
  /// The fields after the kind, quoted strings unquoted.
  std::vector<std::string> fields;
  /// Which fields were (or are to be sent) quoted; may be shorter than
  /// `fields`. A field is quoted when sent if it must be or is marked here.
  std::vector<bool> quoted;
  /// Which fields read were a quoted string alone (an argument, also with
  /// an `=` in it), not `key="…"`.
  std::vector<bool> alone;

  /// Reads `text` (without its `\n`; a `\r` before it is part of the line
  /// end) into `line`. Every line carries its checksum (section 2).
  static LineError parse(std::string_view text, Line& line);

  /// Whether field `i` is a `key=value` field: not a quoted string alone,
  /// with a key before its `=`.
  bool is_field(std::size_t i) const;

  /// The line as sent, with its checksum, without the line end.
  std::string encode() const;
};

/// Whether `text` can be sent as a bare token.
bool is_token(std::string_view text);

/// `field` as sent: bare if it can be, else quoted, after its `key=` if it
/// has one.
std::string quote(std::string_view field);
/// `field` as sent, quoted (after its `key=` if it has one) even if it need
/// not be, but an empty value after `key=`.
std::string quote_always(std::string_view field);

}  // namespace osc
