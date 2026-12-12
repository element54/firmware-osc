// SPDX-License-Identifier: GPL-3.0-or-later

#include "osc/image_mark.hpp"

#include <cstring>

namespace osc {

std::string image_mark_text(const char (&field)[ImageMark::kField]) {
  std::size_t size = 0;
  while (size < ImageMark::kField && field[size] != '\0') ++size;
  return std::string(field, size);
}

ImageMarkSearch::ImageMarkSearch(const ImageMark& own) {
  const ImageMark* volatile mark = &own;
  std::memcpy(&own_, mark, sizeof own_);
}

void ImageMarkSearch::look(const uint8_t* piece, std::size_t size) {
  for (std::size_t i = 0; i < kPiece && i + sizeof(ImageMark) <= size; i += 4) {
    if (std::memcmp(piece + i, own_.magic, sizeof own_.magic) != 0) continue;
    if (++found_ == 1) {
      same_board_ = std::memcmp(piece + i + sizeof own_.magic, own_.board, sizeof own_.board) == 0;
    }
  }
}

MarkCheck ImageMarkSearch::result() const {
  if (found_ == 0) return MarkCheck::Missing;
  if (found_ > 1) return MarkCheck::Twice;
  return same_board_ ? MarkCheck::Ok : MarkCheck::OtherBoard;
}

}  // namespace osc
