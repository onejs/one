#pragma once

#include "../peach_core_accessibility.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace peach::accessibility::wire {

inline constexpr uint32_t kExtended = 0x80000000u;
inline constexpr uint32_t kSemantic = 0x40000000u;
inline constexpr uint32_t kPropsFlags = 0x3fffffu | PEACH_ACCESSIBILITY_UIKIT_ELEMENT;
inline constexpr size_t kExtensionBytes = 80;
inline constexpr size_t kSemanticBytes = 136;
inline constexpr size_t kRelationCounts[] = {16, 17, 18, 24, 25, 26};
inline constexpr uint32_t kLiveOff = 1u << 16;
inline constexpr uint32_t kHasLabelFor = 1u << 17;
inline constexpr uint32_t kHtmlLabelShift = 18;
inline constexpr uint32_t kInputLabels = 1u << 12;

inline uint32_t word(const uint8_t* bytes, size_t index) {
  uint32_t value;
  std::memcpy(&value, bytes + index * 4, 4);
  return value;
}

inline double rangeValue(const uint8_t* bytes) {
  double value;
  std::memcpy(&value, bytes, sizeof value);
  return value;
}

inline size_t extension(const uint8_t* bytes) {
  return 12 + size_t(word(bytes, 3)) * 4;
}

inline peach_accessibility_string string(const uint8_t* bytes, size_t at) {
  return {reinterpret_cast<const char*>(bytes + word(bytes, at)), word(bytes, at + 1)};
}

inline std::string_view textAt(const uint8_t* bytes, size_t at) {
  const auto value = string(bytes, at);
  return {value.utf8, value.len};
}

inline uint32_t htmlMetadata(const uint8_t* bytes, size_t len) {
  return len && (word(bytes, 0) & kSemantic) ? word(bytes, extension(bytes) + 19) : 0;
}

bool validUtf8(const uint8_t* bytes, size_t len);
std::vector<uint8_t> accessibilityRecord(uint32_t flags, uint32_t role,
    std::string_view label, std::string_view hint, std::string_view identifier, std::string_view value = {},
    bool container = false, std::span<const std::string_view> inputLabels = {},
    std::string_view semanticRole = {});  // a record has inputLabels or a semanticRole

peach_status validate(const uint8_t* bytes, size_t len);
void decodeRecord(const uint8_t* bytes, size_t len, peach_accessibility_record* out);
peach_status readAction(const uint8_t* bytes, size_t len, uint32_t action,
                        peach_accessibility_action* out);
bool canPerform(const peach_accessibility_record& record, uint32_t action);

}  // namespace peach::accessibility::wire
