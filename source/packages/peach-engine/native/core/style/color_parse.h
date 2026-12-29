#ifndef PEACH_CORE_STYLE_COLOR_PARSE_H_
#define PEACH_CORE_STYLE_COLOR_PARSE_H_

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace peach_style_store {

bool parseCssColor(std::string_view token, float outRgba[4], bool clampGamut = true);
double normalizeReactColor(std::string_view token);
double normalizeReactColor(double packed);
std::optional<uint32_t> packCssColor(std::string_view token);
bool parseReactColor(std::string_view token, float outRgba[4]);
bool parseStyleColor(std::string_view token, float outRgba[4]);
void hslToRgb(double hueDegrees, double saturation, double lightness, float outRgb[3]);
double linearFromSrgb(double channel);
std::array<double, 3> srgbToOklab(const float rgb[3]);
std::array<double, 3> linearToOklab(double r, double g, double b);
std::array<double, 3> oklabToSrgb(double lightness, double a, double b, bool clampGamut = true);
void oklabToSrgb(double lightness, double a, double b, float outRgb[3], bool clampGamut = true);

}  // namespace peach_style_store

#endif  // PEACH_CORE_STYLE_COLOR_PARSE_H_
