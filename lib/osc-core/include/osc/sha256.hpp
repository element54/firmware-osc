// SPDX-License-Identifier: GPL-3.0-or-later
//
// SHA-256 (FIPS 180-4), small and without any SDK: a firmware image is
// checked by its SHA-256 (section 8 of the OSRP specification).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace osc {

using Digest = std::array<uint8_t, 32>;

class Sha256 {
 public:
  Sha256();
  void add(const void* data, std::size_t size);
  void add(std::string_view text) { add(text.data(), text.size()); }
  /// The digest of everything added; the object is spent afterwards.
  Digest finish();

  static Digest of(std::string_view text) {
    Sha256 sha;
    sha.add(text);
    return sha.finish();
  }

 private:
  void block(const uint8_t* data);

  uint32_t state_[8];
  uint8_t buffer_[64];
  std::size_t used_ = 0;
  uint64_t length_ = 0;
};

/// Whether `a` and `b` are equal, in a time that does not depend on where
/// they differ.
bool same_digest(const Digest& a, const Digest& b);

}  // namespace osc
