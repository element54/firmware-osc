// SPDX-License-Identifier: GPL-3.0-or-later
//
// osc::ImageMark: the mark of board and version in a firmware image, and
// the updater's search for it.

#include <cstring>
#include <string>
#include <vector>

#include "check.hpp"
#include "osc/image_mark.hpp"

using osc::ImageMark;
using osc::MarkCheck;

namespace osc {

std::ostream& operator<<(std::ostream& out, MarkCheck check) {
  return out << static_cast<int>(check);
}

}  // namespace osc

namespace {

constexpr ImageMark kPico = osc::image_mark("pico2", "0.1.0");
constexpr ImageMark kPicoW = osc::image_mark("pico2w", "0.1.0");

/// An image of `size` bytes (not 0xFF, nor zero) with `mark` at each of
/// `at`.
std::vector<uint8_t> image(std::size_t size, const ImageMark& mark, std::vector<std::size_t> at) {
  std::vector<uint8_t> bytes(size);
  for (std::size_t i = 0; i < size; ++i) bytes[i] = static_cast<uint8_t>(i * 7 + 3);
  for (std::size_t offset : at) std::memcpy(bytes.data() + offset, &mark, sizeof mark);
  return bytes;
}

MarkCheck mark_in(const std::vector<uint8_t>& bytes, const ImageMark& own) {
  return osc::check_image_mark(static_cast<uint32_t>(bytes.size()), own,
                               [&](uint32_t offset, uint8_t* out, std::size_t n) {
                                 if (offset + n > bytes.size()) return false;
                                 std::memcpy(out, bytes.data() + offset, n);
                                 return true;
                               });
}

}  // namespace

TEST(image_mark_layout) {
  CHECK_EQ(sizeof(ImageMark), 48u);
  CHECK_EQ(alignof(ImageMark), 4u);
  const auto* bytes = reinterpret_cast<const uint8_t*>(&kPicoW);
  const uint8_t expected[48] = {0x7f, 'O', 'S', 'C', ' ', 'i', 'm', 'a', 'g', 'e', ' ', 'm',
                                'a',  'r', 'k', 0x02, 'p', 'i', 'c', 'o', '2', 'w', 0,   0,
                                0,    0,   0,   0,    0,   0,   0,   0,   '0', '.', '1', '.',
                                '0',  0,   0,   0,    0,   0,   0,   0,   0,   0,   0,   0};
  CHECK(std::memcmp(bytes, expected, sizeof expected) == 0);
}

TEST(image_mark_text_without_padding) {
  CHECK_EQ(osc::image_mark_text(kPicoW.board), "pico2w");
  CHECK_EQ(osc::image_mark_text(kPicoW.version), "0.1.0");
  constexpr ImageMark full = osc::image_mark("abcdefghijklmnop", "1.20.300-rc.1+x");
  CHECK_EQ(osc::image_mark_text(full.board), "abcdefghijklmnop");
  CHECK_EQ(osc::image_mark_text(full.version), "1.20.300-rc.1+x");
}

TEST(image_mark_found_for_the_same_board) {
  CHECK_EQ(mark_in(image(5000, kPico, {0}), kPico), MarkCheck::Ok);
  CHECK_EQ(mark_in(image(5000, kPico, {4096}), kPico), MarkCheck::Ok);
  // At the very end, and in an image smaller than a piece.
  CHECK_EQ(mark_in(image(5000, kPico, {5000 - 48}), kPico), MarkCheck::Ok);
  CHECK_EQ(mark_in(image(48, kPico, {0}), kPico), MarkCheck::Ok);
  // A size not a multiple of 4, the mark near its end.
  CHECK_EQ(mark_in(image(5001, kPico, {4952}), kPico), MarkCheck::Ok);
  // The last piece shorter than a mark: the mark ends in the overlap.
  CHECK_EQ(mark_in(image(2048 + 20, kPico, {2048 + 20 - 48}), kPico), MarkCheck::Ok);
  CHECK_EQ(mark_in(image(2048 + 20, kPico, {}), kPico), MarkCheck::Missing);
  // Another version is the same board.
  CHECK_EQ(mark_in(image(5000, osc::image_mark("pico2", "0.2.0"), {200}), kPico), MarkCheck::Ok);
}

TEST(image_mark_across_two_pieces_found_once) {
  for (std::size_t at = 1024 - 44; at < 1024 + 4; at += 4) {
    CHECK_EQ(mark_in(image(3000, kPico, {at}), kPico), MarkCheck::Ok);
  }
  // Right where the overlap ends and the next piece begins.
  CHECK_EQ(mark_in(image(3000, kPico, {1024}), kPico), MarkCheck::Ok);
  CHECK_EQ(mark_in(image(3000, kPico, {2048 - 48}), kPico), MarkCheck::Ok);
}

TEST(image_mark_for_another_board) {
  CHECK_EQ(mark_in(image(5000, kPicoW, {1000}), kPico), MarkCheck::OtherBoard);
  CHECK_EQ(mark_in(image(5000, kPico, {1000}), kPicoW), MarkCheck::OtherBoard);
  CHECK_EQ(mark_in(image(5000, osc::image_mark("arduino-due", "0.1.0"), {8}), kPico),
           MarkCheck::OtherBoard);
}

TEST(image_mark_missing) {
  CHECK_EQ(mark_in(image(5000, kPico, {}), kPico), MarkCheck::Missing);
  CHECK_EQ(mark_in(std::vector<uint8_t>{}, kPico), MarkCheck::Missing);
  // Not word-aligned: no mark.
  CHECK_EQ(mark_in(image(5000, kPico, {1002}), kPico), MarkCheck::Missing);
  // Cut off by the image's end.
  auto cut = image(5000, kPico, {});
  std::memcpy(cut.data() + 5000 - 40, &kPico, 40);
  CHECK_EQ(mark_in(cut, kPico), MarkCheck::Missing);
  // Version 1 of the mark is no mark.
  auto old = image(5000, kPico, {100});
  old[100 + 15] = 0x01;
  CHECK_EQ(mark_in(old, kPico), MarkCheck::Missing);
}

TEST(image_mark_twice_refused) {
  CHECK_EQ(mark_in(image(5000, kPico, {100, 3000}), kPico), MarkCheck::Twice);
  CHECK_EQ(mark_in(image(5000, kPico, {100, 1000}), kPico), MarkCheck::Twice);
  CHECK_EQ(mark_in(image(5000, kPicoW, {100, 3000}), kPico), MarkCheck::Twice);
}

TEST(image_mark_unreadable) {
  const auto bytes = image(5000, kPico, {0});
  const MarkCheck result = osc::check_image_mark(
      5000, kPico, [&](uint32_t offset, uint8_t* out, std::size_t n) {
        if (offset >= 2048) return false;
        std::memcpy(out, bytes.data() + offset, n);
        return true;
      });
  CHECK_EQ(result, MarkCheck::Unreadable);
}
