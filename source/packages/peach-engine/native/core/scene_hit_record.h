#ifndef PEACH_CORE_SCENE_HIT_RECORD_H_
#define PEACH_CORE_SCENE_HIT_RECORD_H_

#include "input/hit_test.h"
#include "node_table.h"
#include "scene_slots.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <span>
#include <utility>

namespace peach_core_scene::hit_packet {
using peach::hit::Record;

struct HitPayload {
  uint32_t flags, gesture, press, pathBytes, fields, touchListeners;
};

// wire fields 12 and 13 stay reserved so a saved scene's path starts at the same offset.
constexpr size_t kHitFields = 14;
constexpr size_t kViewTagField = 11;
inline constexpr std::array<double, kHitFields> kHitDefaults{
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
inline std::array<double, kHitFields> hitFields(const Record& r) {
  return {r.slop[0], r.slop[1], r.slop[2], r.slop[3],
      r.padding[0], r.padding[1], r.padding[2], r.padding[3],
      r.textInset[0], r.textInset[1], r.zoom, r.viewTag};
}

inline std::span<const uint8_t> packSpan(int slot, std::vector<uint8_t>& scratch, uint32_t gestures = 0) {
  auto& table = sceneSlots();
  if (slot < 0 || size_t(slot) >= table.capacity() || table.slot(slot).state != State::live)
    return {};
  const auto* node = table.slot(slot).record.get();
  if (!node || !node->hit) return {};
  const auto& record = *node->hit;
  const auto fields = hitFields(record);
  HitPayload data{record.flags, record.gesture | gestures, record.press, uint32_t(record.path.size()), 0, record.touchListeners};
  double values[kHitFields];
  size_t count = 0;
  for (size_t i = 0; i < kHitFields; ++i) {
    const auto initial = i == kViewTagField
        ? table.integers(slot)[peach_scene::kTag] : kHitDefaults[i];
    if (fields[i] == initial) continue;
    data.fields |= 1u << i;
    values[count++] = fields[i];
  }
  const size_t total = sizeof data + count * sizeof(double) + record.path.size();
  scratch.resize(total);
  std::memcpy(scratch.data(), &data, sizeof data);
  if (count) std::memcpy(scratch.data() + sizeof data, values, count * sizeof(double));
  if (!record.path.empty())
    std::memcpy(scratch.data() + sizeof data + count * sizeof(double), record.path.data(), record.path.size());
  return scratch;
}

inline std::vector<uint8_t> pack(int slot) {
  std::vector<uint8_t> bytes;
  const auto span = packSpan(slot, bytes);
  if (span.empty()) bytes.clear();
  return bytes;
}

inline bool valid(const uint8_t* bytes, size_t length) {
  if (length < sizeof(HitPayload)) return false;
  HitPayload data;
  std::memcpy(&data, bytes, sizeof data);
  if (data.touchListeners > UINT8_MAX || data.fields >> kHitFields) return false;
  const auto prefix = sizeof data + std::popcount(data.fields) * sizeof(double);
  if (prefix > length || data.pathBytes > length - prefix || length - prefix - data.pathBytes >= 8)
    return false;
  return std::all_of(bytes + prefix + data.pathBytes, bytes + length,
                     [](uint8_t byte) { return byte == 0; });
}

inline void adopt(int slot, const uint8_t* bytes) {
  auto& table = sceneSlots();
  auto* node = table.slot(slot).record.get();
  if (!node) return;
  HitPayload data;
  std::memcpy(&data, bytes, sizeof data);
  if (node->hit) {
    Record& existing = *node->hit;
    existing.responderNegotiation = 0;
    existing.scrollCallbacks = 0;
    std::memset(existing.slop, 0, sizeof(existing.slop));
    std::memset(existing.padding, 0, sizeof(existing.padding));
    std::memset(existing.textInset, 0, sizeof(existing.textInset));
    existing.zoom = 1;
    existing.path.clear();
  } else {
    node->hit = acquireHitRecord();
  }
  Record& record = *node->hit;
  record.flags = data.flags;
  record.gesture = data.gesture;
  record.press = data.press;
  record.touchListeners = data.touchListeners;
  record.viewTag = table.integers(slot)[peach_scene::kTag];
  size_t offset = sizeof data;
  if (data.fields == (1u << 11)) {
    std::memcpy(&record.viewTag, bytes + offset, sizeof(double));
    offset += sizeof(double);
  } else if (data.fields) {
    auto fields = hitFields(record);
    for (uint32_t mask = data.fields; mask; mask &= mask - 1) {
      const int i = std::countr_zero(mask);
      std::memcpy(&fields[i], bytes + offset, sizeof(double));
      offset += sizeof(double);
    }
    std::copy_n(fields.data(), 4, record.slop);
    std::copy_n(fields.data() + 4, 4, record.padding);
    std::copy_n(fields.data() + 8, 2, record.textInset);
    record.zoom = fields[10];
    record.viewTag = fields[11];
  }
  if (data.pathBytes)
    record.path.assign(reinterpret_cast<const char*>(bytes + offset), data.pathBytes);
}

}  // namespace peach_core_scene::hit_packet

#endif
