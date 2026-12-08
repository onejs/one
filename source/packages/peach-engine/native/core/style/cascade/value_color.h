#ifndef PEACH_CORE_ABI_CSS_VALUE_COLOR_H_
#define PEACH_CORE_ABI_CSS_VALUE_COLOR_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace peach::css {

// the css color spaces of color(), color-mix() and the color functions
enum class ColorSpace : uint8_t {
  Srgb, SrgbLinear, DisplayP3, A98Rgb, ProphotoRgb, Rec2020, XyzD50, XyzD65,
  Lab, Oklab, Hsl, Hwb, Lch, Oklch,
};

using ColorChannels = std::array<double, 3>;

// a color() or color-mix() space name
std::optional<ColorSpace> colorSpace(std::string_view name);
// the channel holding the hue of a polar space
std::optional<size_t> hueChannel(ColorSpace space);
// channels use each space's css reference ranges (hsl saturation 0-100, lab
// lightness 0-100, oklab lightness 0-1); a NaN hue marks an achromatic color
ColorChannels fromSrgb(ColorSpace space, const ColorChannels& srgb);
ColorChannels toSrgb(ColorSpace space, const ColorChannels& channels);

}  // namespace peach::css

#endif
