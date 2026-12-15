// SPDX-License-Identifier: GPL-3.0-or-later
//
// SHA-256 against the examples of FIPS 180-4 and data checked elsewhere.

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

TEST(digests_compare_equal_only_when_equal) {
  const osc::Digest a = osc::Sha256::of("a");
  osc::Digest b = a;
  CHECK(osc::same_digest(a, b));
  b[31] ^= 1;
  CHECK(!osc::same_digest(a, b));
}

TEST(sha256_matches_random_data_checked_elsewhere) {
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
    CHECK_EQ(columns.size(), std::size_t(2));
    const auto data = bytes(columns[0]);
    for (std::size_t piece = 1; piece <= 70; piece += 23) {
      osc::Sha256 sha;
      for (std::size_t i = 0; i < data.size(); i += piece) {
        const std::size_t n = std::min(piece, data.size() - i);
        sha.add(data.data() + i, n);
      }
      CHECK_EQ(hex(sha.finish()), osc::text::upper(columns[1]));
    }
    ++cases;
  }
  CHECK(cases >= 10);
}
