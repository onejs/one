#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace peach_style_policy {
constexpr uint32_t colorStyleFieldHash(std::string_view key) {
  uint32_t hash = 2166136261u;
  for (const unsigned char c : key) hash = (hash ^ c) * 16777619u;
  return hash;
}
inline bool authoredColorKeyHash(uint32_t fieldHash) {
  switch (fieldHash) {
    case colorStyleFieldHash("color"):
    case colorStyleFieldHash("backgroundColor"):
    case colorStyleFieldHash("borderColor"):
    case colorStyleFieldHash("shadowColor"):
    case colorStyleFieldHash("borderTopColor"):
    case colorStyleFieldHash("borderBottomColor"):
    case colorStyleFieldHash("borderLeftColor"):
    case colorStyleFieldHash("borderRightColor"):
    case colorStyleFieldHash("borderStartColor"):
    case colorStyleFieldHash("borderEndColor"):
    case colorStyleFieldHash("borderBlockColor"):
    case colorStyleFieldHash("borderBlockStartColor"):
    case colorStyleFieldHash("borderBlockEndColor"):
    case colorStyleFieldHash("overlayColor"):
    case colorStyleFieldHash("textDecorationColor"):
    case colorStyleFieldHash("textShadowColor"):
    case colorStyleFieldHash("tintColor"):
    case colorStyleFieldHash("outlineColor"):
    case colorStyleFieldHash("fill"):
    case colorStyleFieldHash("floodColor"):
    case colorStyleFieldHash("lightingColor"):
    case colorStyleFieldHash("stopColor"):
    case colorStyleFieldHash("stroke"):
      return true;
    default:
      return false;
  }
}
template <typename Char>
inline bool scanAuthoredColorKey(std::basic_string_view<Char> key) {
  static constexpr std::string_view keys[] = {
      "color", "backgroundColor", "borderColor", "shadowColor",
      "borderTopColor", "borderBottomColor", "borderLeftColor", "borderRightColor",
      "borderStartColor", "borderEndColor", "borderBlockColor", "borderBlockStartColor",
      "borderBlockEndColor", "overlayColor", "textDecorationColor", "textShadowColor",
      "tintColor", "outlineColor", "fill", "floodColor", "lightingColor", "stopColor", "stroke"};
  for (const auto candidate : keys)
    if (std::equal(key.begin(), key.end(), candidate.begin(), candidate.end())) return true;
  return false;
}
inline bool authoredColorKey(std::string_view key) { return scanAuthoredColorKey(key); }
inline bool authoredColorKey(std::u16string_view key) { return scanAuthoredColorKey(key); }
}
