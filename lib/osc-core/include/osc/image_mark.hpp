// SPDX-License-Identifier: GPL-3.0-or-later
//
// The image mark: 48 bytes, word-aligned, once in every firmware image of
// the ESP32 ports, the Pico 2, Pico 2 W and Arduino Due, saying what board the image is
// for and what version it is. A host finds it by its magic and checks the
// board before it sends the image (and shows the version); the device's
// updater checks the board again at `UPDATE APPLY`.
//
//   magic[16]    "\x7f" "OSC image mark" "\x03"
//   board[16]    the board as HELLO sends it in `board=`
//   version[16]  the firmware version as HELLO sends it in `fw=`
//
// The magic's last byte is raised whenever a host that knows only the
// earlier marks must not send the image: 3 since the firmware speaks the
// simplified OSRP, which such a host could not talk to after the update
// (it moves to this firmware over USB instead).
//
// Board and version are zero-padded (no terminating zero when a text has
// all 16 bytes). The magic must occur once in an image: only the mark
// itself may hold it, so nothing else (a literal to search for, a
// comparison the compiler folds into constants) may copy its bytes into
// the image. `image_mark` builds a mark at compile time, and
// `check_image_mark` compares with the mark it is given only in RAM.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace osc {

struct alignas(4) ImageMark {
  static constexpr std::size_t kField = 16;
  char magic[kField];
  char board[kField];
  char version[kField];
};
static_assert(sizeof(ImageMark) == 48, "the image mark is 48 bytes");

/// The mark of an image for `board` with firmware `version`, both of at
/// most 16 bytes. For a constant: `__attribute__((used)) extern const
/// ImageMark kImageMark = image_mark("pico2", OSC_VERSION);` (constant
/// initialization, so the magic is only in the mark).
template <std::size_t B, std::size_t V>
constexpr ImageMark image_mark(const char (&board)[B], const char (&version)[V]) {
  static_assert(B >= 2 && B - 1 <= ImageMark::kField, "a board of 1 to 16 bytes");
  static_assert(V >= 2 && V - 1 <= ImageMark::kField, "a version of 1 to 16 bytes");
  ImageMark mark{};
  const char magic[ImageMark::kField] = {'\x7f', 'O', 'S', 'C', ' ', 'i', 'm', 'a',
                                         'g',    'e', ' ', 'm', 'a', 'r', 'k', '\x03'};
  for (std::size_t i = 0; i < ImageMark::kField; ++i) mark.magic[i] = magic[i];
  for (std::size_t i = 0; i + 1 < B; ++i) mark.board[i] = board[i];
  for (std::size_t i = 0; i + 1 < V; ++i) mark.version[i] = version[i];
  return mark;
}

/// A field of a mark as text, without the padding.
std::string image_mark_text(const char (&field)[ImageMark::kField]);

enum class MarkCheck {
  Ok,          // the mark once, for the same board
  Missing,     // no mark
  OtherBoard,  // the mark once, for another board
  Twice,       // the magic more than once
  Unreadable,  // the image could not be read
};

/// Looks for a mark in an image piece by piece, at word-aligned offsets:
/// each piece is `kPiece` bytes of the image followed by the next
/// `sizeof(ImageMark)` (fewer at the end), so a mark across two pieces is
/// found once.
class ImageMarkSearch {
 public:
  static constexpr uint32_t kPiece = 1024;

  /// Compares with a copy of `own` taken through a volatile pointer, so
  /// that the compiler cannot fold its magic into constants in the code.
  explicit ImageMarkSearch(const ImageMark& own);
  /// The next piece, `size` bytes (at most kPiece + sizeof(ImageMark)).
  void look(const uint8_t* piece, std::size_t size);
  MarkCheck result() const;

 private:
  ImageMark own_;
  uint32_t found_ = 0;
  bool same_board_ = false;
};

/// Reads an image of `size` bytes through `read(offset, bytes, n)` (`false`
/// if it cannot) and checks its mark against `own`.
template <typename Read>
MarkCheck check_image_mark(uint32_t size, const ImageMark& own, Read&& read) {
  ImageMarkSearch search(own);
  uint8_t piece[ImageMarkSearch::kPiece + sizeof(ImageMark)];
  for (uint32_t at = 0; at < size; at += ImageMarkSearch::kPiece) {
    const uint32_t left = size - at;
    const uint32_t n = left < sizeof piece ? left : static_cast<uint32_t>(sizeof piece);
    if (!read(at, piece, n)) return MarkCheck::Unreadable;
    search.look(piece, n);
  }
  return search.result();
}

}  // namespace osc
