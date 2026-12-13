// SPDX-License-Identifier: GPL-3.0-or-later
//
// Reading and writing the values of OSRP lines (section 2): numbers, pins,
// levels, `key=value`, hex and Base64. Inside the core (and its host tests)
// only: not for the ports.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace osc {
namespace text {

/// A decimal number up to `max`, without leading zeros or a sign.
bool parse_number(std::string_view text, uint64_t max, uint64_t& value);
/// A whole number from −2³¹ to 2³¹−1: a `-` only before a number that is
/// not 0, no leading zeros.
bool parse_int(std::string_view text, int32_t& value);
/// A pin number, 1–128.
bool parse_pin(std::string_view text, uint8_t& pin);
/// Splits `key=value`; `false` for a field without `=`.
bool key_value(std::string_view field, std::string_view& key, std::string_view& value);

/// The value of a hex digit, either case; -1 for any other character.
int hex_digit(char c);
/// `size` bytes as upper-case hex.
std::string hex(const uint8_t* bytes, std::size_t size);
/// `value` as `digits` upper-case hex digits.
std::string hex(uint64_t value, int digits);
/// Reads exactly `size` bytes of hex, either case.
bool parse_hex(std::string_view text, uint8_t* bytes, std::size_t size);
/// `text` with a–f in upper case.
std::string upper(std::string_view text);

/// Decodes Base64 (RFC 4648, with padding); `false` if `text` is not.
bool base64(std::string_view text, std::vector<uint8_t>& bytes);

}  // namespace text
}  // namespace osc
