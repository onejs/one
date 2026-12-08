#pragma once

#include "../peach_core_css.h"
#include <cstring>
#include <iterator>
#include <string_view>

namespace peach::css::platform {

// iOS 27.0 UIFont.preferredFont(forTextStyle:) point sizes by Dynamic Type category
// (xs, s, m, l, xl, xxl, xxxl, ax1..ax5), matching src/settings/dynamic-type.ts.
inline uint32_t iosDefaultFont(const char* keyword, size_t length, uint32_t textSize,
                               double sizeWeight[2]) {
  struct Entry {
    std::string_view name;
    double weight;
    double sizes[12];
  };
  static constexpr Entry kFonts[] = {
      {"-apple-system-headline", 600, {14, 15, 16, 17, 19, 21, 23, 28, 33, 40, 47, 53}},
      {"-apple-system-body", 400, {14, 15, 16, 17, 19, 21, 23, 28, 33, 40, 47, 53}},
      {"-apple-system-subheadline", 400, {12, 13, 14, 15, 17, 19, 21, 25, 30, 36, 42, 49}},
      {"-apple-system-footnote", 400, {12, 12, 12, 13, 15, 17, 19, 23, 27, 33, 38, 44}},
      {"-apple-system-caption1", 400, {11, 11, 11, 12, 14, 16, 18, 22, 26, 32, 37, 43}},
      {"-apple-system-caption2", 400, {11, 11, 11, 11, 13, 15, 17, 20, 24, 29, 34, 40}},
      {"-apple-system-title1", 400, {25, 26, 27, 28, 30, 32, 34, 38, 43, 48, 53, 58}},
      {"-apple-system-title2", 400, {19, 20, 21, 22, 24, 26, 28, 34, 39, 44, 50, 56}},
      {"-apple-system-title3", 400, {17, 18, 19, 20, 22, 24, 26, 31, 37, 43, 49, 55}},
  };
  const std::string_view key(keyword, length);
  if (textSize >= 12) textSize = 3;
  for (const auto& entry : kFonts) {
    if (entry.name == key) {
      sizeWeight[0] = entry.sizes[textSize];
      sizeWeight[1] = entry.weight;
      return 1;
    }
  }
  return 0;
}

struct PlatformFont {
  char keyword[32];
  size_t length;
  double sizes[12];
  double weight;
};
inline PlatformFont platformFonts[16];
inline size_t platformFontCount = 0;
inline size_t platformFontIndex(const char* keyword, size_t length) {
  size_t i = 0;
  while (i < platformFontCount &&
      (platformFonts[i].length != length || std::memcmp(platformFonts[i].keyword, keyword, length) != 0))
    ++i;
  return i;
}
inline uint32_t platformFont(const char* keyword, size_t length, uint32_t textSize, double sizeWeight[2]) {
  size_t i = platformFontIndex(keyword, length);
  if (i == platformFontCount || textSize >= std::size(platformFonts[i].sizes)) return 0;
  sizeWeight[0] = platformFonts[i].sizes[textSize];
  sizeWeight[1] = platformFonts[i].weight;
  return 1;
}
inline peach_status setFont(peach_core* core, const uint8_t* record, size_t length) {
  constexpr size_t values = sizeof(PlatformFont::sizes) + sizeof(PlatformFont::weight);
  if (!core || !record || length <= values || length - values > sizeof(PlatformFont::keyword)) return PEACH_E_INVALID;
  const char* keyword = reinterpret_cast<const char*>(record + values);
  size_t keywordLength = length - values;
  size_t i = platformFontIndex(keyword, keywordLength);
  if (i == std::size(platformFonts)) return PEACH_E_INVALID;
  PlatformFont& font = platformFonts[i];
  std::memcpy(font.keyword, keyword, keywordLength);
  font.length = keywordLength;
  std::memcpy(font.sizes, record, sizeof(font.sizes));
  std::memcpy(&font.weight, record + sizeof(font.sizes), sizeof(font.weight));
  if (i == platformFontCount) ++platformFontCount;
  return PEACH_OK;
}
inline peach_status setTextSize(peach_core* core, uint32_t textSize) {
  if (!core || textSize >= std::size(PlatformFont{}.sizes)) return PEACH_E_INVALID;
  peach_css_platform_fonts(core, platformFont, textSize);
  return PEACH_OK;
}

}  // namespace peach::css::platform
