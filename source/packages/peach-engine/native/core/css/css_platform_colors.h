#pragma once

#include "../peach_core_css.h"
#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace peach::css::platform {

struct Rgba {
  double r, g, b, a;
};

constexpr Rgba hexRgba(uint32_t rgb, double a = 1.0) {
  return {((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0, a};
}

constexpr Rgba byteRgba(uint8_t r, uint8_t g, uint8_t b, double a) {
  return {r / 255.0, g / 255.0, b / 255.0, a};
}

struct IOSSemanticColor {
  std::string_view name;
  Rgba light;
  Rgba highContrastLight;
  Rgba dark;
  Rgba highContrastDark;
};

// measured iOS 27 UIColor semantic palette (mirrors src/engine/ios-semantic-colors.ts)
inline constexpr IOSSemanticColor kIOSSemanticColors[] = {
    {"systemBlue", hexRgba(0x0088FF), hexRgba(0x1E6EF4), hexRgba(0x0091FF), hexRgba(0x5CB8FF)},
    {"systemGreen", hexRgba(0x34C759), hexRgba(0x008932), hexRgba(0x30D158), hexRgba(0x4AD968)},
    {"systemIndigo", hexRgba(0x6155F5), hexRgba(0x564ADE), hexRgba(0x6D7CFF), hexRgba(0xA7AAFF)},
    {"systemOrange", hexRgba(0xFF8D28), hexRgba(0xC55300), hexRgba(0xFF9230), hexRgba(0xFFA056)},
    {"systemPink", hexRgba(0xFF2D55), hexRgba(0xE7124D), hexRgba(0xFF375F), hexRgba(0xFF8AC4)},
    {"systemPurple", hexRgba(0xCB30E0), hexRgba(0xB02FC2), hexRgba(0xDB34F2), hexRgba(0xEA8DFF)},
    {"systemRed", hexRgba(0xFF383C), hexRgba(0xE9152D), hexRgba(0xFF4245), hexRgba(0xFF6165)},
    {"systemTeal", hexRgba(0x00C3D0), hexRgba(0x008198), hexRgba(0x00D2E0), hexRgba(0x3BDDEC)},
    {"systemYellow", hexRgba(0xFFCC00), hexRgba(0xA16A00), hexRgba(0xFFD600), hexRgba(0xFEDF43)},
    {"systemMint", hexRgba(0x00C8B3), hexRgba(0x008575), hexRgba(0x00DAC3), hexRgba(0x54DFCB)},
    {"systemCyan", hexRgba(0x00C0E8), hexRgba(0x007EAE), hexRgba(0x3CD3FE), hexRgba(0x6DD9FF)},
    {"systemBrown", hexRgba(0xAC7F5E), hexRgba(0x956D51), hexRgba(0xB78A66), hexRgba(0xDBA679)},
    {"systemGray", hexRgba(0x8E8E93), hexRgba(0x6C6C70), hexRgba(0x8E8E93), hexRgba(0xAEAEB2)},
    {"systemGray2", hexRgba(0xAEAEB2), hexRgba(0x8E8E93), hexRgba(0x636366), hexRgba(0x7C7C80)},
    {"systemGray3", hexRgba(0xC7C7CC), hexRgba(0xAEAEB2), hexRgba(0x48484A), hexRgba(0x545456)},
    {"systemGray4", hexRgba(0xD1D1D6), hexRgba(0xBCBCC0), hexRgba(0x3A3A3C), hexRgba(0x444446)},
    {"systemGray5", hexRgba(0xE5E5EA), hexRgba(0xD8D8DC), hexRgba(0x2C2C2E), hexRgba(0x363638)},
    {"systemGray6", hexRgba(0xF2F2F7), hexRgba(0xEBEBF0), hexRgba(0x1C1C1E), hexRgba(0x242426)},
    {"systemBackground", hexRgba(0xFFFFFF), hexRgba(0xFFFFFF), hexRgba(0x000000), hexRgba(0x000000)},
    {"secondarySystemBackground", hexRgba(0xF2F2F7), hexRgba(0xEBEBF0), hexRgba(0x1C1C1E), hexRgba(0x242426)},
    {"tertiarySystemBackground", hexRgba(0xFFFFFF), hexRgba(0xFFFFFF), hexRgba(0x2C2C2E), hexRgba(0x363638)},
    {"systemGroupedBackground", hexRgba(0xF2F2F7), hexRgba(0xEBEBF0), hexRgba(0x000000), hexRgba(0x000000)},
    {"secondarySystemGroupedBackground", hexRgba(0xFFFFFF), hexRgba(0xFFFFFF), hexRgba(0x1C1C1E), hexRgba(0x242426)},
    {"tertiarySystemGroupedBackground", hexRgba(0xF2F2F7), hexRgba(0xEBEBF0), hexRgba(0x2C2C2E), hexRgba(0x363638)},
    {"systemFill", byteRgba(120, 120, 128, 0.2), byteRgba(120, 120, 128, 0.28),
     byteRgba(120, 120, 128, 0.36), byteRgba(120, 120, 128, 0.44)},
    {"secondarySystemFill", byteRgba(120, 120, 128, 0.16), byteRgba(120, 120, 128, 0.24),
     byteRgba(120, 120, 128, 0.32), byteRgba(120, 120, 128, 0.4)},
    {"tertiarySystemFill", byteRgba(118, 118, 128, 0.12), byteRgba(118, 118, 128, 0.2),
     byteRgba(118, 118, 128, 0.24), byteRgba(118, 118, 128, 0.32)},
    {"quaternarySystemFill", byteRgba(116, 116, 128, 0.08), byteRgba(116, 116, 128, 0.16),
     byteRgba(118, 118, 128, 0.18), byteRgba(118, 118, 128, 0.26)},
    {"label", hexRgba(0x000000), hexRgba(0x000000), hexRgba(0xFFFFFF), hexRgba(0xFFFFFF)},
    {"secondaryLabel", byteRgba(60, 60, 67, 0.6), byteRgba(60, 60, 67, 0.8),
     byteRgba(235, 235, 245, 0.6), byteRgba(235, 235, 245, 0.7)},
    {"tertiaryLabel", byteRgba(60, 60, 67, 76 / 255.0), byteRgba(60, 60, 67, 0.7),
     byteRgba(235, 235, 245, 0.3), byteRgba(235, 235, 245, 0.55)},
    {"quaternaryLabel", byteRgba(60, 60, 67, 45 / 255.0), byteRgba(60, 60, 67, 0.55),
     byteRgba(235, 235, 245, 0.16), byteRgba(235, 235, 245, 0.4)},
    {"placeholderText", byteRgba(60, 60, 67, 0.3), byteRgba(60, 60, 67, 0.7),
     byteRgba(235, 235, 245, 0.3), byteRgba(235, 235, 245, 0.55)},
    {"separator", byteRgba(60, 60, 67, 0.12), byteRgba(60, 60, 67, 0.12),
     byteRgba(84, 84, 88, 0.5), byteRgba(84, 84, 88, 0.5)},
    {"opaqueSeparator", hexRgba(0xE7E7E8), hexRgba(0xE7E7E8), hexRgba(0x2A2A2C), hexRgba(0x2A2A2C)},
    {"link", hexRgba(0x007AFF), hexRgba(0x007AFF), hexRgba(0x0A84FF), hexRgba(0x0A84FF)},
    {"lightText", byteRgba(255, 255, 255, 0.6), byteRgba(255, 255, 255, 0.6),
     byteRgba(255, 255, 255, 0.6), byteRgba(255, 255, 255, 0.6)},
    {"darkText", hexRgba(0x000000), hexRgba(0x000000), hexRgba(0x000000), hexRgba(0x000000)},
};

inline std::optional<std::array<double, 4>> resolveIOSSemanticColor(std::string_view raw, bool dark,
                                                                    bool highContrast) {
  std::string_view name = raw;
  if (name.size() > 5 && name.ends_with("Color")) name.remove_suffix(5);
  for (const auto& entry : kIOSSemanticColors) {
    if (name != entry.name) continue;
    const Rgba& c = dark ? (highContrast ? entry.highContrastDark : entry.dark)
                         : (highContrast ? entry.highContrastLight : entry.light);
    return std::array{c.r, c.g, c.b, c.a};
  }
  return std::nullopt;
}

inline uint32_t resolveIOSCssColor(const char* keyword, size_t length, uint32_t dark,
                                   uint32_t traits, double rgba[4]) {
  static constexpr std::pair<std::string_view, std::string_view> kAppleCssColors[] = {
#define PEACH_IOS_COLOR_KEYWORD(suffix, role) {"-apple-system-" suffix, #role},
#include "ios_color_keywords.inc"
#undef PEACH_IOS_COLOR_KEYWORD
  };
  const std::string_view key(keyword, length);
  for (const auto& [cssName, semanticName] : kAppleCssColors) {
    if (key != cssName) continue;
    const auto resolved = resolveIOSSemanticColor(
        semanticName, dark != 0, (traits & PEACH_CSS_COLOR_HIGH_CONTRAST) != 0);
    if (!resolved) return 0;
    for (int i = 0; i < 4; ++i) rgba[i] = (*resolved)[i];
    return 1;
  }
  return 0;
}

}  // namespace peach::css::platform
