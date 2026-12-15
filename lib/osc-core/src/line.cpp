// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/line.hpp"

#include <algorithm>

#include "text.hpp"

namespace osc {

const char* error_code(LineError error) {
  switch (error) {
    case LineError::None: return "none";
    case LineError::TooLong: return "too_long";
    case LineError::BadCrc: return "bad_crc";
    case LineError::BadKind: return "bad_kind";
    case LineError::BadNumber: return "bad_number";
    case LineError::NoWord: return "no_word";
    case LineError::BadField: return "bad_field";
    case LineError::BadQuote: return "bad_quote";
    case LineError::BadTick: return "bad_tick";
  }
  return "unknown";
}

uint16_t crc16(std::string_view bytes, uint16_t crc) {
  for (unsigned char byte : bytes) {
    crc ^= static_cast<uint16_t>(byte << 8);
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                           : static_cast<uint16_t>(crc << 1);
    }
  }
  return crc;
}

namespace {

/// Printable ASCII but space.
bool is_graphic(char c) {
  return c > ' ' && c < 0x7F;
}

bool is_control(unsigned char c) {
  return c < 0x20 || c == 0x7F;
}

const char kLetters[] = {'C', 'R', 'E', 'A', 'T'};

/// The highest number a kind carries; 0 for ticks, which have none.
uint32_t max_number(Kind kind) {
  switch (kind) {
    case Kind::Command:
    case Kind::Response: return 65535;
    case Kind::Event:
    case Kind::Ack: return 0xFFFFFFFFu;
    default: return 0;
  }
}

/// Splits `content` (the line without its checksum) into fields; `quoted`
/// tells which of them was or held a quoted string, `alone` which was a
/// quoted string alone.
LineError split(std::string_view content, std::vector<std::string>& fields,
                std::vector<bool>& quoted_fields, std::vector<bool>& alone_fields) {
  std::size_t i = 0;
  const std::size_t n = content.size();
  for (;;) {
    std::string token;
    bool quoted = false;
    bool alone = false;
    while (i < n && content[i] != ' ') {
      const char c = content[i];
      if (c == '"') {
        // Only a whole field or right after `key=`.
        if (quoted || !(token.empty() || token.back() == '=')) return LineError::BadQuote;
        alone = token.empty();
        ++i;
        for (;;) {
          if (i >= n) return LineError::BadQuote;
          const char q = content[i++];
          if (q == '"') break;
          if (q == '\\') {
            if (i >= n) return LineError::BadQuote;
            const char escaped = content[i++];
            if (escaped != '"' && escaped != '\\') return LineError::BadQuote;
            token.push_back(escaped);
          } else if (is_control(static_cast<unsigned char>(q))) {
            return LineError::BadQuote;
          } else {
            token.push_back(q);
          }
        }
        quoted = true;
        if (i < n && content[i] != ' ') return LineError::BadQuote;
      } else if (c == '*') {
        return LineError::BadField;
      } else if (is_graphic(c)) {
        token.push_back(c);
        ++i;
      } else {
        return LineError::BadField;
      }
    }
    if (token.empty() && !quoted) return LineError::BadField;
    fields.push_back(std::move(token));
    quoted_fields.push_back(quoted);
    alone_fields.push_back(alone);
    if (i >= n) return LineError::None;
    ++i;  // the space
  }
}

bool is_upper_hex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

/// A decimal number up to `max`, without leading zeros or a sign.
bool decimal(std::string_view digits, uint64_t max, uint64_t& value) {
  if (digits.empty() || digits.size() > 20 || (digits.size() > 1 && digits[0] == '0')) return false;
  uint64_t result = 0;
  for (char d : digits) {
    if (d < '0' || d > '9') return false;
    const auto digit = static_cast<uint64_t>(d - '0');
    if (result > (max - digit) / 10) return false;
    result = result * 10 + digit;
  }
  value = result;
  return true;
}

}  // namespace

LineError Line::parse(std::string_view text, Line& line) {
  // A \r before the \n belongs to the line end.
  if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
  if (text.size() > kMaxLine) return LineError::TooLong;
  // The checksum: a space, '*' and four upper-case hex digits at the end,
  // over every byte before that space.
  if (text.size() < 6) return LineError::BadCrc;
  const std::string_view tail = text.substr(text.size() - 6);
  if (tail[0] != ' ' || tail[1] != '*' || !std::all_of(tail.begin() + 2, tail.end(), is_upper_hex)) {
    return LineError::BadCrc;
  }
  uint8_t crc[2];
  if (!text::parse_hex(tail.substr(2), crc, sizeof crc)) return LineError::BadCrc;
  const std::string_view content = text.substr(0, text.size() - 6);
  if (crc16(content) != static_cast<uint16_t>(crc[0] << 8 | crc[1])) return LineError::BadCrc;

  std::vector<std::string> fields;
  std::vector<bool> quoted;
  std::vector<bool> alone;
  if (const LineError error = split(content, fields, quoted, alone); error != LineError::None) {
    return error;
  }
  if (quoted[0] || fields[0].empty()) return LineError::BadKind;
  const std::string& first = fields[0];
  int kind_index = -1;
  for (int k = 0; k < 5; ++k) {
    if (first[0] == kLetters[k]) kind_index = k;
  }
  if (kind_index < 0) return LineError::BadKind;
  const Kind kind = static_cast<Kind>(kind_index);
  const std::string_view digits = std::string_view(first).substr(1);
  uint32_t number = 0;
  const uint32_t max = max_number(kind);
  if (max == 0) {
    if (!digits.empty()) return LineError::BadNumber;
  } else {
    uint64_t value = 0;
    if (!decimal(digits, max, value) || value < 1) return LineError::BadNumber;
    number = static_cast<uint32_t>(value);
  }
  fields.erase(fields.begin());
  quoted.erase(quoted.begin());
  alone.erase(alone.begin());
  line.kind = kind;
  line.number = number;
  line.fields = std::move(fields);
  line.quoted = std::move(quoted);
  line.alone = std::move(alone);
  const bool wordy = kind == Kind::Command || kind == Kind::Response || kind == Kind::Event;
  if (wordy && line.fields.empty()) return LineError::NoWord;
  if (kind == Kind::Ack) {
    // No argument; key=value fields are ignored.
    for (std::size_t i = 0; i < line.fields.size(); ++i) {
      if (!line.is_field(i)) return LineError::BadField;
    }
  }
  if (kind == Kind::Tick) {
    // T <time> <last>, then only key=value fields.
    uint64_t value = 0;
    if (line.fields.size() < 2 || line.quoted[0] || line.quoted[1] ||
        !decimal(line.fields[0], 0xFFFFFFFFFFFFFFFFull, value) ||
        !decimal(line.fields[1], 0xFFFFFFFFull, value)) {
      return LineError::BadTick;
    }
    for (std::size_t i = 2; i < line.fields.size(); ++i) {
      if (!line.is_field(i)) return LineError::BadTick;
    }
  }
  return LineError::None;
}

bool Line::is_field(std::size_t i) const {
  if (i >= fields.size() || (i < alone.size() && alone[i])) return false;
  const std::size_t eq = fields[i].find('=');
  return eq != std::string::npos && eq > 0;
}

bool is_token(std::string_view text) {
  if (text.empty()) return false;
  for (char c : text) {
    if (!is_graphic(c) || c == '"' || c == '*') return false;
  }
  return true;
}

namespace {

std::string escape(std::string_view text) {
  std::string quoted = "\"";
  for (char c : text) {
    if (c == '"' || c == '\\') quoted.push_back('\\');
    quoted.push_back(c);
  }
  quoted.push_back('"');
  return quoted;
}

}  // namespace

std::string quote_always(std::string_view field) {
  const std::size_t eq = field.find('=');
  if (eq != std::string_view::npos && is_token(field.substr(0, eq + 1))) {
    // An empty value stays `key=`.
    if (eq + 1 == field.size()) return std::string(field);
    return std::string(field.substr(0, eq + 1)) + escape(field.substr(eq + 1));
  }
  return escape(field);
}

std::string quote(std::string_view field) {
  if (is_token(field)) return std::string(field);
  const std::size_t eq = field.find('=');
  if (eq != std::string_view::npos && is_token(field.substr(0, eq + 1))) {
    return std::string(field.substr(0, eq + 1)) + escape(field.substr(eq + 1));
  }
  return escape(field);
}

std::string Line::encode() const {
  std::string text(1, kLetters[static_cast<int>(kind)]);
  if (max_number(kind) != 0) text += std::to_string(number);
  for (std::size_t i = 0; i < fields.size(); ++i) {
    text.push_back(' ');
    const bool force = i < quoted.size() && quoted[i];
    text += force ? quote_always(fields[i]) : quote(fields[i]);
  }
  text += " *" + text::hex(crc16(text), 4);
  return text;
}

}  // namespace osc
