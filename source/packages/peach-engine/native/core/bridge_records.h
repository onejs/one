#pragma once

#include "peach_core_closure.h"
#include "peach_core_gesture.h"
#include "peach_core_list.h"
#include "peach_core_text.h"
#include "peach_core_value.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

extern "C" peach_status peach_txn_list_set_record(peach_txn* txn, peach_node list,
                                                     const uint8_t* bytes, size_t length);
extern "C" peach_status peach_txn_list_transition(peach_txn* txn, peach_node row, uint32_t flags,
                                                  const uint8_t* bytes, size_t length);

namespace peach {

inline std::optional<uint32_t> uint32Field(std::optional<double> number, uint32_t maximum = UINT32_MAX) {
  if (number && *number >= 0 && *number <= maximum && std::trunc(*number) == *number)
    return static_cast<uint32_t>(*number);
  return std::nullopt;
}

class BridgeRecord {
 public:
  BridgeRecord(const uint8_t* bytes, size_t length) : bytes(bytes), length(length) {}

  template<class T>
  T read(size_t offset) const {
    T value{};
    if (contains(offset, 1, sizeof(T))) std::memcpy(&value, bytes + offset, sizeof value);
    return value;
  }

  template<class E>
  bool readEnum(size_t offset, uint32_t low, uint32_t high, E& out) const {
    const uint32_t raw = read<uint32_t>(offset);
    if (raw < low || raw > high) return false;
    out = static_cast<E>(raw);
    return true;
  }

  template<class T>
  bool array(uint32_t offset, uint32_t count, size_t header, std::vector<T>& out) const {
    if (!count) return true;
    if (offset < header || !contains(offset, count, sizeof(T))) return false;
    out.resize(count);
    std::memcpy(out.data(), bytes + offset, size_t(count) * sizeof(T));
    return true;
  }

  bool contains(size_t offset, size_t count, size_t stride) const {
    return offset <= length && count <= (length - offset) / stride;
  }

 private:
  const uint8_t* bytes;
  size_t length;
};

struct ValueRecord {
  static constexpr size_t headerSize = 48;
  static size_t size(const peach_value_data& data) {
    return headerSize + ((data.length + 7) & ~size_t(7));
  }

  static bool read(const uint8_t* bytes, size_t length, peach_value_data& data) {
    if (length < headerSize) return false;
    const BridgeRecord record(bytes, length);
    data.length = record.read<uint32_t>(12);
    if (data.length > length - headerSize) return false;
    if (!record.readEnum(8, PEACH_VALUE_NUMBER, PEACH_VALUE_OPAQUE, data.kind)) return false;
    std::memcpy(data.number, bytes + 16, sizeof data.number);
    data.bytes = bytes + headerSize;
    return true;
  }

  static void write(uint8_t* bytes, const peach_value_data& data) {
    const uint32_t kind = data.kind, length = uint32_t(data.length);
    std::memset(bytes, 0, sizeof(peach_value));
    std::memcpy(bytes + 8, &kind, sizeof kind);
    std::memcpy(bytes + 12, &length, sizeof length);
    std::memcpy(bytes + 16, data.number, sizeof data.number);
    if (length) std::memcpy(bytes + headerSize, data.bytes, length);
    const auto end = headerSize + length;
    std::memset(bytes + end, 0, size(data) - end);
  }
};

struct ScrollRecord {
  static constexpr size_t headerSize = 112;
  peach_scroll_props value{};
  std::vector<double> offsets;
  bool valid;
  ScrollRecord(const uint8_t* bytes, size_t length) {
    const BridgeRecord record(bytes, length);
    peach_toggle alwaysBounce = PEACH_TOGGLE_DEFAULT;
    peach_deceleration deceleration = PEACH_DECELERATION_DEFAULT;
    peach_snap_alignment snapAlignment = PEACH_SNAP_START;
    const uint32_t flags = record.read<uint32_t>(0);
    const bool hasOffset = (flags & PEACH_SCROLL_CONTENT_OFFSET) != 0;
    valid = length >= headerSize &&
      record.array(record.read<uint32_t>(36), record.read<uint32_t>(40), headerSize, offsets)
      && record.readEnum(4, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_OFF, alwaysBounce)
      && record.readEnum(8, PEACH_DECELERATION_DEFAULT, PEACH_DECELERATION_RATE, deceleration)
      && record.readEnum(32, PEACH_SNAP_START, PEACH_SNAP_END, snapAlignment);
    value = {flags, alwaysBounce, deceleration,
      record.read<double>(16), record.read<double>(24), snapAlignment,
      offsets.data(), offsets.size(), record.read<double>(48), record.read<double>(56),
      record.read<double>(64), record.read<double>(72),
      hasOffset ? record.read<double>(80) : 0, hasOffset ? record.read<double>(88) : 0,
      record.read<double>(96), record.read<double>(104)};
  }
};

struct ListRecord {
  static constexpr size_t headerSize = 40;

  peach_list_props value{};
  peach_list_motion motion{};
  std::vector<double> driverData[PEACH_LIST_CHANGES];
#ifndef PEACH_STANDALONE_WASM_LISTS
  static constexpr size_t windowSize = 8;
  enum { windowEnabled = 1, windowReserve = 2 };
  struct {
    uint32_t prefetch_lookahead = 0;
    uint32_t pinned_count = 0;
    const uint8_t* pinned = nullptr;
    bool reserve = false;
    uint32_t pin(uint32_t index) const {
      uint32_t value;
      std::memcpy(&value, pinned + sizeof(value) * index, sizeof(value));
      return value;
    }
  } window;
  bool hasWindow = false;
#endif
  const uint8_t* keyBytes = nullptr;
  std::vector<uint64_t> alignedKeys;
  bool valid = false;
  ListRecord(const uint8_t* bytes, size_t length) {
    const BridgeRecord record(bytes, length);
    value.count = record.read<uint32_t>(0);
    value.follow_end = record.read<uint32_t>(4);
    value.estimate = record.read<double>(8);
    value.lead = record.read<double>(16);
    value.follow_threshold = record.read<double>(32);
    const uint32_t flags = record.read<uint32_t>(24);
    size_t end = headerSize + size_t(value.count) * sizeof(uint64_t);
    if (value.count > (1u << 24) || flags > 1 || end > length) return;
    if (flags) {
      for (size_t change = 0; change < PEACH_LIST_CHANGES; ++change) {
        if (end + 8 > length) return;
        const auto count = record.read<uint32_t>(end);
        const auto observe = record.read<uint32_t>(end + 4);
        if (observe > 1) return;
        end += 8;
        if (!record.contains(end, count, sizeof(double))) return;
        auto& data = driverData[change];
        data.resize(count);
        if (count) std::memcpy(data.data(), bytes + end, size_t(count) * sizeof(double));
        motion.changes[change] = {data.data(), count, observe};
        end += size_t(count) * sizeof(double);
      }
      value.motion = &motion;
    }
#ifndef PEACH_STANDALONE_WASM_LISTS
    const uint32_t windowFlags = record.read<uint32_t>(28);
    if (windowFlags) {
      hasWindow = (windowFlags & windowEnabled) != 0;
      if (!hasWindow || (windowFlags & ~(windowEnabled | windowReserve))) return;
      window.prefetch_lookahead = record.read<uint32_t>(end);
      window.pinned_count = record.read<uint32_t>(end + 4);
      if (window.pinned_count > value.count || !record.contains(end, windowSize, 1)) return;
      end += windowSize;
      window.pinned = bytes + end;
      window.reserve = (windowFlags & windowReserve) != 0;
      end += sizeof(uint32_t) * window.pinned_count;
    }
#endif
    if (end != length) return;
    valid = true;
    keyBytes = bytes + headerSize;
    if (value.count) {
      if ((reinterpret_cast<uintptr_t>(keyBytes) & (alignof(uint64_t) - 1)) == 0) {
        value.keys = reinterpret_cast<const uint64_t*>(keyBytes);
      } else {
        alignedKeys.resize(value.count);
        std::memcpy(alignedKeys.data(), keyBytes, size_t(value.count) * sizeof(uint64_t));
        value.keys = alignedKeys.data();
      }
    }
  }

  static std::vector<uint8_t> encode(const peach_list_props& props) {
    const size_t keyBytes = size_t(props.count) * sizeof(uint64_t);
    size_t length = headerSize + keyBytes;
    if (props.motion)
      for (const auto& driver : props.motion->changes) length += 8 + sizeof(double) * driver.count;
    std::vector<uint8_t> bytes(length);
    const auto write = [&](size_t offset, const auto& field) {
      std::memcpy(bytes.data() + offset, &field, sizeof field);
    };
    write(0, props.count);
    write(4, props.follow_end);
    write(8, props.estimate);
    write(16, props.lead);
    write(24, uint32_t(props.motion != nullptr));
    write(32, props.follow_threshold);
    if (keyBytes) std::memcpy(bytes.data() + headerSize, props.keys, keyBytes);
    if (props.motion) {
      size_t end = headerSize + keyBytes;
      for (const auto& driver : props.motion->changes) {
        write(end, driver.count);
        write(end + 4, driver.observe);
        end += 8;
        const size_t size = sizeof(double) * driver.count;
        if (size) std::memcpy(bytes.data() + end, driver.data, size);
        end += size;
      }
    }
    return bytes;
  }
};

struct MotionRecord {
  peach_kernel value{};
  std::vector<peach_kernel_instruction> code;
  std::vector<double> pool;
  bool valid;
  MotionRecord(const uint8_t* bytes, size_t length) {
    static_assert(sizeof(peach_kernel_instruction) == 24);
    const BridgeRecord record(bytes, length);
    valid = length >= 16 && record.array(record.read<uint32_t>(0), record.read<uint32_t>(4), 16, code)
      && record.array(record.read<uint32_t>(8), record.read<uint32_t>(12), 16, pool);
    value = {code.data(), code.size(), pool.data(), pool.size()};
  }

  peach_status bind(peach_core* core, peach_node target, uint32_t output,
                    peach_node scroll, uint32_t horizontal) const {
    if (!valid) return PEACH_E_INVALID;
    return scroll ? peach_closure_scroll_motion(core, target, scroll, horizontal, &value, output)
                  : peach_closure_motion(core, target, &value, output);
  }
};

struct RecognizerRecord {
  peach_recognizer_desc value{};
  std::vector<peach_recognizer> required, simultaneous, blocks;
  std::vector<std::vector<peach_recognizer>> branches;
  std::vector<std::vector<peach_gesture_group_member>> members;
  std::vector<peach_gesture_group> groups;
  bool valid = false;

  template<class Resolve>
  RecognizerRecord(const uint8_t* bytes, size_t length, Resolve resolve, bool relations = true) {
    constexpr size_t header = 320;
    static_assert(sizeof(peach_hit_slop) == 48 && sizeof(peach_tap_config) == 56
      && sizeof(peach_long_press_config) == 24 && sizeof(peach_pan_config) == 120
      && sizeof(peach_fling_config) == 12);
    if (length < header) return;
    const BridgeRecord record(bytes, length);
    if (!record.readEnum(0, PEACH_RECOGNIZER_TAP, PEACH_RECOGNIZER_NATIVE_VIEW, value.kind) ||
        !record.readEnum(56, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_OFF, value.cancels_touches_in_view) ||
        !record.readEnum(60, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_OFF, value.delays_touches_began) ||
        !record.readEnum(64, PEACH_TOGGLE_DEFAULT, PEACH_TOGGLE_OFF, value.delays_touches_ended))
      return;
    value.flags = record.read<uint32_t>(4);
    value.hit_slop = record.read<peach_hit_slop>(8);
    value.tap = record.read<peach_tap_config>(72);
    value.long_press = record.read<peach_long_press_config>(128);
    value.pan = record.read<peach_pan_config>(176);
    value.fling = record.read<peach_fling_config>(296);
    value.wheel_smoothing_ms = record.read<float>(316);
    if (!relations) { valid = true; return; }

    const auto handles = [&](size_t at, auto& out) {
      if (!record.array(record.read<uint32_t>(at), record.read<uint32_t>(at + 4), header, out))
        return false;
      for (auto& handle : out) handle = resolve(handle);
      return true;
    };
    if (!handles(152, required) || !handles(160, simultaneous) || !handles(168, blocks)) return;
    const auto groupOffset = record.read<uint32_t>(308), groupCount = record.read<uint32_t>(312);
    if (groupCount && (groupOffset < header || !record.contains(groupOffset, groupCount, 12))) return;
    members.resize(groupCount);
    groups.reserve(groupCount);
    for (size_t index = 0; index < groupCount; ++index) {
      const size_t at = size_t(groupOffset) + index * 12;
      peach_gesture_group_kind groupKind = PEACH_GESTURE_RACE;
      if (!record.readEnum(at, PEACH_GESTURE_RACE, PEACH_GESTURE_SIMULTANEOUS, groupKind)) return;
      const auto offset = record.read<uint32_t>(at + 4), count = record.read<uint32_t>(at + 8);
      if (count && (offset < header || !record.contains(offset, count, 8))) return;
      auto& group = members[index];
      group.reserve(count);
      for (size_t member = 0; member < count; ++member) {
        auto& branch = branches.emplace_back();
        if (!handles(size_t(offset) + member * 8, branch)) return;
        group.push_back({branch.data(), branch.size()});
      }
      groups.push_back({groupKind, group.data(), group.size()});
    }
    value.require_to_fail = required.data(); value.require_to_fail_count = required.size();
    value.simultaneous_with = simultaneous.data(); value.simultaneous_with_count = simultaneous.size();
    value.blocks = blocks.data(); value.blocks_count = blocks.size();
    value.groups = groups.data(); value.group_count = groups.size();
    valid = true;
  }
};

}  // namespace peach
