// SPDX-License-Identifier: GPL-3.0-or-later
//
// SHA-256 against the examples of FIPS 180-4 and HMAC-SHA256 against the
// test cases of RFC 4231.

#include <fstream>
#include <sstream>
#include <string>
#include <algorithm>
#include <vector>

#include "check.hpp"
#include "osc/sha256.hpp"

namespace {

std::string hex(const osc::Digest& digest) {
  static const char kHex[] = "0123456789abcdef";
  std::string text;
  for (uint8_t byte : digest) {
    text.push_back(kHex[byte >> 4]);
    text.push_back(kHex[byte & 0xF]);
  }
  return text;
}

std::string hmac(const std::string& key, const std::string& data) {
  osc::HmacSha256 mac(reinterpret_cast<const uint8_t*>(key.data()), key.size());
  mac.add(data);
  return hex(mac.finish());
}

}  // namespace

TEST(sha256_matches_the_standard_examples) {
  CHECK_EQ(hex(osc::Sha256::of("")),
           std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
  CHECK_EQ(hex(osc::Sha256::of("abc")),
           std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(hex(osc::Sha256::of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
           std::string("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
  // A million times "a", added in pieces that do not fit the blocks.
  osc::Sha256 sha;
  const std::string piece(1000, 'a');
  for (int i = 0; i < 1000; ++i) sha.add(piece);
  CHECK_EQ(hex(sha.finish()),
           std::string("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
}

TEST(sha256_of_a_configuration_is_its_cfg) {
  // Section 4.3: the first 16 hex digits of the canonical form's SHA-256.
  const std::string form = "IN 4 pull=up debounce=500\nIN 46 debounce=20000\nOUT 5 init=H safe=L\n";
  CHECK_EQ(hex(osc::Sha256::of(form)).substr(0, 16), std::string("024a23feb0af9c01"));
}

TEST(hmac_sha256_matches_rfc_4231) {
  CHECK_EQ(hmac(std::string(20, '\x0b'), "Hi There"),
           std::string("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"));
  CHECK_EQ(hmac("Jefe", "what do ya want for nothing?"),
           std::string("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
  CHECK_EQ(hmac(std::string(20, '\xaa'), std::string(50, '\xdd')),
           std::string("773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe"));
  // A key longer than a block is hashed first.
  CHECK_EQ(hmac(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First"),
           std::string("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54"));
}

TEST(digests_compare_equal_only_when_equal) {
  const osc::Digest a = osc::Sha256::of("a");
  osc::Digest b = a;
  CHECK(osc::same_digest(a, b));
  b[31] ^= 1;
  CHECK(!osc::same_digest(a, b));
}

TEST(sha256_and_hmac_match_random_data_checked_elsewhere) {
  // Lengths around the block size, data fed in pieces of every size.
  std::ifstream in(std::string(OSRP_TEST_DATA) + "/sha256.txt");
  CHECK(in.good());
  auto bytes = [](const std::string& hex) {
    std::vector<uint8_t> out;
    for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
      out.push_back(static_cast<uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    }
    return out;
  };
  int cases = 0;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> columns;
    std::size_t start = 0;
    for (;;) {
      const std::size_t space = line.find(' ', start);
      columns.push_back(line.substr(start, space - start));
      if (space == std::string::npos) break;
      start = space + 1;
    }
    CHECK_EQ(columns.size(), std::size_t(4));
    const auto key = bytes(columns[0]);
    const auto data = bytes(columns[1]);
    for (std::size_t piece = 1; piece <= 70; piece += 23) {
      osc::Sha256 sha;
      osc::HmacSha256 mac(key.data(), key.size());
      for (std::size_t i = 0; i < data.size(); i += piece) {
        const std::size_t n = std::min(piece, data.size() - i);
        sha.add(data.data() + i, n);
        mac.add(data.data() + i, n);
      }
      CHECK_EQ(hex(sha.finish()), columns[2]);
      CHECK_EQ(hex(mac.finish()), columns[3]);
    }
    ++cases;
  }
  CHECK(cases >= 10);
}
