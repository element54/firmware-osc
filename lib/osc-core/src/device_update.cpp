// SPDX-License-Identifier: GPL-3.0-or-later
//
// Firmware update over a serial link (section 8): UPDATE BEGIN, DATA, END
// and APPLY.

#include <algorithm>
#include <utility>

#include "device_parts.hpp"
#include "osc/device.hpp"
#include "text.hpp"

namespace osc {

using parts::response;

void Device::drop_update() {
  if (update_.on && features_.updater != nullptr) features_.updater->abort();
  // An END still hashing is answered no more.
  if (update_.hashing && work_.on && !work_.flash) work_ = Work{};
  update_ = Update{};
}

bool Device::hash_step() {
  Updater& updater = *features_.updater;
  uint8_t piece[256];
  const uint32_t end = static_cast<uint32_t>(
      std::min<uint64_t>(update_.size, static_cast<uint64_t>(update_.hashed) + kHashStep));
  while (update_.hashed < end) {
    const std::size_t size = std::min<std::size_t>(sizeof piece, end - update_.hashed);
    if (!updater.read(update_.hashed, piece, size)) {
      update_.read_failed = true;
      return true;
    }
    update_.progress.add(piece, size);
    update_.hashed += static_cast<uint32_t>(size);
  }
  return update_.hashed >= update_.size;
}

Device::Answer Device::finish_hashing() {
  update_.hashing = false;
  const bool right = !update_.read_failed && same_digest(update_.progress.finish(), update_.sha);
  if (!right) {
    drop_update();
    return err("update_failed");
  }
  update_.sealed = true;
  return ok();
}

Device::Answer Device::update(ConnId conn, const Line& line, Micros now) {
  if (line.fields.size() < 2) return err("unknown_command");
  const std::string& what = line.fields[1];
  if (what != "BEGIN" && what != "DATA" && what != "END" && what != "APPLY") {
    return err("unknown_command");
  }
  if (features_.updater == nullptr) return err("unsupported");
  Updater& updater = *features_.updater;
  // A refused BEGIN, DATA, END or APPLY ends an update under way.
  auto refuse = [this](const char* code) {
    drop_update();
    return err(code);
  };
  if (what == "BEGIN") {
    // Only over a serial link (section 7).
    const Connection* c = connection(conn);
    if (c == nullptr || c->transport != Transport::Serial) return refuse("unsupported");
    parts::Fields fields;
    std::string_view value;
    bool twice = false;
    uint64_t size = 0;
    Digest sha{};
    if (!parts::arguments(line, 1, &fields) || !fields.get("size", value, twice) ||
        !text::parse_number(value, 0xFFFFFFFFull, size) || size == 0 ||
        !fields.get("sha256", value, twice) || value.size() != 64 ||
        !text::parse_hex(value, sha.data(), sha.size()) || twice) {
      return refuse("bad_args");
    }
    // Not in host operation, nor while the other slot holds the way back.
    if (host_ || updater.on_trial()) return refuse("busy");
    if (size > updater.max_size()) return refuse("too_long");
    drop_update();
    wrote_flash_ = true;
    if (!updater.begin(static_cast<uint32_t>(size))) return refuse("storage");
    update_.on = true;
    update_.size = static_cast<uint32_t>(size);
    update_.chunk = updater.chunk();
    update_.sha = sha;
    return ok({"chunk=" + std::to_string(update_.chunk)});
  }
  if (!update_.on || update_.sealed) {
    // After END answered OK only APPLY goes on.
    if (what != "APPLY" || !update_.on) return refuse("not_configured");
  }
  if (what == "DATA") {
    // The next block, in order, of its length.
    uint64_t offset = 0;
    std::vector<uint8_t> bytes;
    if (!parts::arguments(line, 3) || !text::parse_number(line.fields[2], 0xFFFFFFFFull, offset) ||
        offset != update_.next || !text::base64(line.fields[3], bytes)) {
      return refuse("bad_args");
    }
    const std::size_t expected = std::min<uint64_t>(update_.chunk, update_.size - offset);
    if (bytes.size() != expected) return refuse("bad_args");
    wrote_flash_ = true;
    if (!updater.write(static_cast<uint32_t>(offset), bytes.data(), bytes.size())) {
      return refuse("storage");
    }
    update_.next += static_cast<uint32_t>(bytes.size());
    return ok();
  }
  if (what == "END") {
    if (!parts::arguments(line, 1)) return refuse("bad_args");
    if (update_.next != update_.size) return refuse("update_failed");
    // The SHA-256 of the image as written, read back in steps of `poll`.
    update_.hashing = true;
    update_.hashed = 0;
    update_.read_failed = false;
    update_.progress = Sha256();
    if (hash_step()) return finish_hashing();
    work_ = Work{};
    work_.on = true;
    work_.conn = conn;
    work_.number = line.number;
    work_.read_at = now;
    Answer later;
    later.later = true;
    return later;
  }
  // APPLY, once END answered OK.
  if (!update_.sealed) return refuse("not_configured");
  if (!parts::arguments(line, 1)) return refuse("bad_args");
  if (!updater.activate()) return refuse("update_failed");
  update_ = Update{};
  request_ = Request::Apply;
  return ok();
}

}  // namespace osc
