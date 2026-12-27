#include "leaf_record.h"
#include "scene_record_types.h"
#include "../image/image_cache.h"
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace peach_leaf_record {
namespace {

struct Record {
  uint16_t type = 0;
  bool live = true;
  uint64_t revision = 0;
  uint64_t imageDemand = 0;
  std::vector<uint8_t> bytes;
  std::shared_ptr<peach_pixel_surface::Pin> pixels;
  std::shared_ptr<peach_walk::DecodedLeafPicture> picture;

  void replace(int slot, uint16_t next, const uint8_t* data, size_t length) {
    if (type == PEACH_SCENE_SVG_PICTURE) {
      // keep the previous picture only while its replacement can wait on images
      peach_scene_svg_picture_record header{};
      if (next == type && length >= sizeof header) std::memcpy(&header, data, sizeof header);
      if (!(header.flags & (PEACH_SCENE_PICTURE_ENCODED_IMAGES | PEACH_SCENE_PICTURE_SHARED_IMAGES))) {
        picture.reset();
        peach_image::image_cache().leaf_release(slot);
      }
    }
    if (next != PEACH_SCENE_IMAGE || !length) imageDemand = 0;
    type = next;
  }
};

std::vector<std::unique_ptr<Record>> records;
size_t storedCount = 0;
uint64_t clock = 0;

inline Record* findRecord(int slot) {
  return slot >= 0 && static_cast<size_t>(slot) < records.size()
      ? records[static_cast<size_t>(slot)].get() : nullptr;
}
inline Record& ensureRecord(int slot) {
  const size_t idx = static_cast<size_t>(slot);
  if (idx >= records.size()) records.resize(idx + 1);
  if (!records[idx]) {
    records[idx] = std::make_unique<Record>();
    ++storedCount;
  }
  return *records[idx];
}

// the wasm libc memcmp compares a byte per step; records run to whole serialized pictures
bool sameBytes(const std::vector<uint8_t>& held, const uint8_t* bytes, size_t length) {
  if (held.size() != length) return false;
  const uint8_t* at = held.data();
  size_t i = 0;
  for (; i + 8 <= length; i += 8) {
    uint64_t a, b;
    std::memcpy(&a, at + i, 8);
    std::memcpy(&b, bytes + i, 8);
    if (a != b) return false;
  }
  for (; i < length; ++i)
    if (at[i] != bytes[i]) return false;
  return true;
}

}  // namespace

void store(int slot, uint16_t type, std::vector<uint8_t> bytes,
           std::shared_ptr<peach_pixel_surface::Pin> pixels) {
  if (slot < 0) return;
  auto& record = ensureRecord(slot);
  record.pixels = std::move(pixels);
  const bool same = record.revision && record.type == type &&
                    sameBytes(record.bytes, bytes.data(), bytes.size());
  record.live = true;
  if (same) return;
  record.replace(slot, type, bytes.data(), bytes.size());
  record.bytes = std::move(bytes);
  record.revision = ++clock;
}

bool store(int slot, uint16_t type, const uint8_t* bytes, size_t length) {
  if (slot < 0 || (!bytes && length)) return false;
  auto& record = ensureRecord(slot);
  record.pixels.reset();
  if (record.revision && record.type == type && sameBytes(record.bytes, bytes, length)) {
    record.live = true;
    return false;
  }
  record.live = true;
  record.replace(slot, type, bytes, length);
  if (length) record.bytes.assign(bytes, bytes + length);
  else record.bytes.clear();
  record.revision = ++clock;
  return true;
}

bool clear(int slot, uint16_t type) {
  auto* record = findRecord(slot);
  if (record && record->live && record->type == type && !record->bytes.empty()) {
    store(slot, type, {});
    return true;
  }
  return false;
}

std::shared_ptr<peach_walk::DecodedLeafPicture>& decodedPicture(int slot) {
  return ensureRecord(slot).picture;
}

bool setImageDemand(int slot, uint64_t token) {
  auto* record = findRecord(slot);
  if (!record || !record->live || record->type != PEACH_SCENE_IMAGE || record->imageDemand == token)
    return false;
  record->imageDemand = token;
  return true;
}

View read(int slot) {
  const auto* record = findRecord(slot);
  if (!record || !record->live) return {};
  return {record->type, record->revision, record->bytes.data(), record->bytes.size()};
}

std::shared_ptr<peach_pixel_surface::Pin> pixels(int slot) {
  const auto* record = findRecord(slot);
  return !record || !record->live ? nullptr : record->pixels;
}

void release(int slot) {
  auto* record = findRecord(slot);
  if (!record) return;
  if (record->type == PEACH_SCENE_SVG_PICTURE) peach_image::image_cache().leaf_release(slot);
  records[static_cast<size_t>(slot)].reset();
  --storedCount;
}
bool hasAny() { return storedCount != 0; }

void withdraw(int slot) {
  auto* record = findRecord(slot);
  if (!record) return;
  record->live = false;
  record->pixels.reset();
}

void reset() {
  for (size_t slot = 0; storedCount && slot < records.size(); ++slot)
    release(static_cast<int>(slot));
  records.clear();
  clock = 0;
}

void snapshot(peach_core_scene::SnapshotWriter& out) {
  out.value(clock);
  uint32_t liveCount = 0;
  for (const auto& entry : records)
    if (entry && entry->live) ++liveCount;
  out.value(liveCount);
  for (size_t slot = 0; slot < records.size(); ++slot) {
    const auto& entry = records[slot];
    if (!entry || !entry->live) continue;
    out.value(static_cast<int>(slot));
    out.value(entry->type);
    out.value(entry->revision);
    out.vector(entry->bytes);
  }
}

void restore(peach_core_scene::SnapshotReader& in) {
  reset();
  clock = in.value<uint64_t>();
  const auto count = in.value<uint32_t>();
  for (uint32_t index = 0; index < count; ++index) {
    const auto slot = in.value<int>();
    const auto type = in.value<uint16_t>();
    const auto revision = in.value<uint64_t>();
    if (slot < 0) {
      std::vector<uint8_t> discarded;
      in.vector(discarded);
      continue;
    }
    auto& record = ensureRecord(slot);
    record.type = type;
    record.revision = revision;
    in.vector(record.bytes);
  }
}

}  // namespace peach_leaf_record
