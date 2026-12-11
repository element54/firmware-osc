// SPDX-License-Identifier: GPL-3.0-or-later
//
// SHA-256 (FIPS 180-4) and HMAC-SHA256 (RFC 2104), small and without any
// SDK: the configuration's `cfg` is the SHA-256 of its canonical form
// (section 4.3 of the OSRP specification), a proof is an HMAC-SHA256 with
// the device's key (section 7.1), and a firmware image is checked by its
// SHA-256 (section 8).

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

/// HMAC-SHA256 of the parts added, with `key`.
class HmacSha256 {
 public:
  HmacSha256(const uint8_t* key, std::size_t key_size);
  void add(const void* data, std::size_t size) { inner_.add(data, size); }
  void add(std::string_view text) { inner_.add(text); }
  Digest finish();

 private:
  Sha256 inner_;
  uint8_t outer_key_[64];
};

/// Whether `a` and `b` are equal, in a time that does not depend on where
/// they differ.
bool same_digest(const Digest& a, const Digest& b);

}  // namespace osc
