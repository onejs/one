#pragma once
#include <cmath>
#include <cstdint>
struct peach_style_entry;
namespace peach_layout_style {
constexpr uint32_t kUnitNumber = 0, kUnitPoint = 1, kUnitPercent = 2, kUnitAuto = 3, kUnitUnset = 4;
constexpr uint32_t kUnitIntrinsic = 6, kUnitCalculated = 7;
enum Key : uint8_t {
#define PEACH_LAYOUT_KEY(name, kind) k_##name,
#include "style_keys.inc"
#undef PEACH_LAYOUT_KEY
  kKeyCount
};
#define PEACH_LAYOUT_ENUM(key, member, value) constexpr uint32_t kEnum_##key##_##member = value;
#include "style_enums.inc"
#undef PEACH_LAYOUT_ENUM
struct Authored {
  // zero absent, otherwise unit plus one; unset preserves an invalid physical alias's presence
  uint8_t unit[kKeyCount];
  float value[kKeyCount];
};
// a control writes left for its leading edge and right for its trailing one
constexpr int leadingKey(int key) {
  switch (key) {
    case k_left: return k_start;
    case k_right: return k_end;
    case k_marginLeft: return k_marginStart;
    case k_marginRight: return k_marginEnd;
    case k_paddingLeft: return k_paddingStart;
    case k_paddingRight: return k_paddingEnd;
    default: return key;
  }
}
inline bool validAuthored(const Authored& style) {
  for (int i = 0; i < kKeyCount; ++i)
    if (style.unit[i] > kUnitUnset + 1 ||
        (style.unit[i] && !std::isfinite(style.value[i]))) return false;
  return true;
}
void paddingStyleEdges(const Authored& style, double (&edges)[11]);
double textBackgroundPadding(const Authored& style);
constexpr uint32_t kReactNative = 1, kPortal = 2, kTextInput = 4;
constexpr uint32_t kControllerLayout = 8, kCssLayout = 16;
constexpr uint8_t kViewportFixed = 3;
constexpr int kRecordValues = 50, kRecordUnits = 37, kRecordEnums = 15;
constexpr int kRecordDisplay = 9;
constexpr uint8_t kRecordDisplayNone = 1;
void encode(const Authored& style, float* values, uint8_t* units, uint8_t* enums, uint32_t flags = 0);
bool encodeStored(int32_t slot, bool suppressMinHeight, float* values, uint8_t* units, uint8_t* enums, uint32_t flags);
const double* encodeSampled(const peach_style_entry* entries, uint32_t bytes,
    bool suppressMinHeight, int borderSlot, int visualSlot, float* values, uint8_t* units,
    uint8_t* enums, uint32_t flags);
void adjustScrollPadding(float* values, uint8_t* units, const float edges[4], bool rtl);
}
