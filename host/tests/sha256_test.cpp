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
#include "text.hpp"

namespace {

std::string hex(const osc::Digest& digest) {
  return osc::text::hex(digest.data(), digest.size());
}

std::string hmac(const std::string& key, const std::string& data) {
  osc::HmacSha256 mac(reinterpret_cast<const uint8_t*>(key.data()), key.size());
  mac.add(data);
  return hex(mac.finish());
}

}  // namespace

TEST(sha256_matches_the_standard_examples) {
  CHECK_EQ(hex(osc::Sha256::of("")),
           std::string("E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855"));
  CHECK_EQ(hex(osc::Sha256::of("abc")),
           std::string("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
  CHECK_EQ(hex(osc::Sha256::of("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
           std::string("248D6A61D20638B8E5C026930C3E6039A33CE45964FF2167F6ECEDD419DB06C1"));
  // A million times "a", added in pieces that do not fit the blocks.
  osc::Sha256 sha;
  const std::string piece(1000, 'a');
  for (int i = 0; i < 1000; ++i) sha.add(piece);
  CHECK_EQ(hex(sha.finish()),
           std::string("CDC76E5C9914FB9281A1C7E284D73E67F1809A48A497200E046D39CCC7112CD0"));
}

TEST(sha256_of_a_configuration_is_its_cfg) {
  // Section 4.3: the first 16 hex digits of the canonical form's SHA-256.
  const std::string form = "IN 4 pull=up debounce=500\nIN 46 debounce=20000\nOUT 5 init=H safe=L\n";
  CHECK_EQ(hex(osc::Sha256::of(form)).substr(0, 16), std::string("024A23FEB0AF9C01"));
}

TEST(hmac_sha256_matches_rfc_4231) {
  CHECK_EQ(hmac(std::string(20, '\x0b'), "Hi There"),
           std::string("B0344C61D8DB38535CA8AFCEAF0BF12B881DC200C9833DA726E9376C2E32CFF7"));
  CHECK_EQ(hmac("Jefe", "what do ya want for nothing?"),
           std::string("5BDCC146BF60754E6A042426089575C75A003F089D2739839DEC58B964EC3843"));
  CHECK_EQ(hmac(std::string(20, '\xaa'), std::string(50, '\xdd')),
           std::string("773EA91E36800E46854DB8EBD09181A72959098B3EF8C122D9635514CED565FE"));
  // A key longer than a block is hashed first.
  CHECK_EQ(hmac(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First"),
           std::string("60E431591EE0B67F0D8A26AACBF5B77F8E0BC6213728C5140546040F0EE37F54"));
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
    std::vector<uint8_t> out(hex.size() / 2);
    CHECK(osc::text::parse_hex(hex, out.data(), out.size()));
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
      CHECK_EQ(hex(sha.finish()), osc::text::upper(columns[2]));
      CHECK_EQ(hex(mac.finish()), osc::text::upper(columns[3]));
    }
    ++cases;
  }
  CHECK(cases >= 10);
}
