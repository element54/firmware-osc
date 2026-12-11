// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/line.hpp"

namespace osc {

const char* error_code(LineError error) {
  switch (error) {
    case LineError::None: return "none";
    case LineError::BadCrc: return "bad_crc";
    case LineError::Empty: return "empty";
    case LineError::BadKind: return "bad_kind";
    case LineError::BadNumber: return "bad_number";
    case LineError::NoWord: return "no_word";
    case LineError::BadField: return "bad_field";
    case LineError::BadQuote: return "bad_quote";
    case LineError::TooLong: return "too_long";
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

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return c - 'a' + 10;
}

/// Printable ASCII but space.
bool is_graphic(char c) {
  return c > ' ' && c < 0x7F;
}

bool is_control(unsigned char c) {
  return c < 0x20 || c == 0x7F;
}

const char kLetters[] = {'C', 'R', 'E', 'A', 'N', 'T', 'L'};

/// The highest number a kind may carry; 0 for kinds without one.
uint32_t max_number(Kind kind) {
  switch (kind) {
    case Kind::Command:
    case Kind::Response: return 65535;
    case Kind::Event:
    case Kind::Ack:
    case Kind::Nack: return 0xFFFFFFFFu;
    default: return 0;
  }
}

/// Splits `content` into fields; `quoted` tells which of them was quoted.
/// A last field that begins with `*` is the checksum, given back apart.
LineError split(std::string_view content, std::vector<std::string>& fields,
                std::vector<bool>& quoted_fields, std::string_view& checksum,
                std::size_t& checksum_at) {
  std::size_t i = 0;
  const std::size_t n = content.size();
  for (;;) {
    if (i < n && content[i] == '*' && i > 0) {
      // A checksum, which must be the last field.
      const std::size_t end = content.find(' ', i);
      if (end != std::string_view::npos) return LineError::BadField;
      checksum = content.substr(i + 1);
      checksum_at = i - 1;
      return LineError::None;
    }
    std::string token;
    bool quoted = false;
    while (i < n && content[i] != ' ') {
      const char c = content[i];
      if (c == '"') {
        // Only a whole field or right after `key=`.
        if (quoted || !(token.empty() || token.back() == '=')) return LineError::BadQuote;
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
            return LineError::BadField;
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
    if (i >= n) return LineError::None;
    ++i;  // the space
  }
}

bool is_upper_hex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

}  // namespace

LineError Line::parse(std::string_view text, Line& line) {
  if (text.size() > kMaxLine) return LineError::TooLong;
  if (text.empty()) return LineError::Empty;
  std::vector<std::string> fields;
  std::vector<bool> quoted;
  std::string_view checksum;
  std::size_t checksum_at = std::string_view::npos;
  if (const LineError error = split(text, fields, quoted, checksum, checksum_at);
      error != LineError::None) {
    return error;
  }
  const bool has_checksum = checksum_at != std::string_view::npos;
  if (has_checksum) {
    // Four upper-case hex digits, no more, no fewer.
    if (checksum.size() != 4) return LineError::BadCrc;
    uint16_t given = 0;
    for (char c : checksum) {
      if (!is_upper_hex(c)) return LineError::BadCrc;
      given = static_cast<uint16_t>(given << 4 | hex_value(c));
    }
    if (crc16(text.substr(0, checksum_at)) != given) return LineError::BadCrc;
  }
  if (fields.empty() || quoted[0] || fields[0].empty()) return LineError::BadKind;
  const std::string& first = fields[0];
  int kind_index = -1;
  for (int k = 0; k < 7; ++k) {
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
    // Decimal without leading zeros.
    if (digits.empty() || digits.size() > 10 || digits[0] == '0') return LineError::BadNumber;
    uint64_t value = 0;
    for (char d : digits) {
      if (d < '0' || d > '9') return LineError::BadNumber;
      value = value * 10 + static_cast<uint64_t>(d - '0');
    }
    if (value < 1 || value > max) return LineError::BadNumber;
    number = static_cast<uint32_t>(value);
  }
  fields.erase(fields.begin());
  quoted.erase(quoted.begin());
  const bool wordy = kind == Kind::Command || kind == Kind::Response || kind == Kind::Event;
  if (wordy && fields.empty()) return LineError::NoWord;
  if ((kind == Kind::Ack || kind == Kind::Nack) && !fields.empty()) return LineError::BadField;
  line.kind = kind;
  line.number = number;
  line.fields = std::move(fields);
  line.quoted = std::move(quoted);
  line.has_checksum = has_checksum;
  return LineError::None;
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
  static const char kHex[] = "0123456789ABCDEF";
  const uint16_t crc = crc16(text);
  text += " *";
  for (int shift = 12; shift >= 0; shift -= 4) text.push_back(kHex[(crc >> shift) & 0xF]);
  return text;
}

}  // namespace osc
