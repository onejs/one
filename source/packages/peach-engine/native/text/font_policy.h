#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_text {
using FontCurve = std::vector<std::array<double, 2>>;
struct FontVariation { std::string axis; double value; };
struct FontDesignAxis { std::string axis; FontCurve values; };
struct FontDesign {
  std::vector<FontDesignAxis> weightAxes;
  std::optional<std::array<double, 2>> opticalSize;
  FontCurve tracking;
};
FontDesign systemFontDesign(bool mono);

class FontTypography {
 public:
  void registerDesign(std::string family, FontDesign design);
  void reset();
  double weightAxis(double weight, std::string_view family) const;
  double opticalSizeAxis(double size, std::string_view family) const;
  std::vector<FontVariation> systemAxes(double weight, double size, std::string_view family) const;
  double tracking(double size, double weight, std::string_view family, bool compactKeycap) const;
  std::vector<FontVariation> variations(std::vector<FontVariation> automatic,
      const std::string& settings, bool android);
 private:
  const FontDesign* design(std::string_view family) const;
  std::unordered_map<std::string, FontDesign> designs_;
  std::unordered_map<std::string, std::vector<FontVariation>> variationCache_;
};

double systemTighteningLimit(double size);
double iosEmojiGlyphBearing(double size, bool system);
double sfProTrackingUnits(double size);
double sfRoundedTrackingUnits(double size);
double sfProTracking(double size, bool wholeUnits = true);
double fontWeightFromText(const std::string& weight);
double fontTrackingUnits(const FontCurve& curve, double size);
std::string trimFontWhitespace(const std::string& text);

// an app's by-name font request on iOS: CoreText answers a dot-prefixed name
// outside its published .AppleSystemUIFont names with Times New Roman, the
// system face's own PostScript names included (docs/ios/text-metrics.md)
inline constexpr char kIosRefusedNameFace[] = "TimesNewRomanPSMT";
inline bool iosRefusesFontName(std::string_view name) {
  return name.starts_with('.') && !name.starts_with(".AppleSystemUIFont");
}
}  // namespace peach_text
