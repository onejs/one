#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_PROPERTIES_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_PROPERTIES_H_

#include "value_math.h"
#include "../../peach_core.h"
#include "../../peach_core_css.h"

#include <array>

namespace peach::css {

enum class StyleGroup : uint8_t { Inherited, Box, Paint, Rare, Count };

enum class PropertyKind : uint8_t {
  Keyword, Number, Integer, Length, Dimension, Minimum, Maximum, Inset, Gap,
  Text, Tracks, GridLine, PixelNumber, LineHeight, Weight, Color, Opacity, StrokeWidth,
  Radius, Thickness, UnderlineOffset, Ratio, Spacing, VerticalAlign, InitialLetter, Position, Perspective,
};

struct Property {
  std::string_view name;
  uint32_t field;
  PropertyKind kind;
  StyleGroup group;
  std::span<const char* const> keywords;
};

using Records = std::vector<peach_style_entry>;
using Color = std::array<double, 4>;

class PlatformColorScope {
 public:
  PlatformColorScope(peach_css_platform_color_fn resolve, uint32_t traits);
  ~PlatformColorScope();
  PlatformColorScope(const PlatformColorScope&) = delete;
  PlatformColorScope& operator=(const PlatformColorScope&) = delete;

 private:
  peach_css_platform_color_fn previousResolve_;
  uint32_t previousTraits_;
};

struct SpecifiedValue {
  ValueTokens tokens;
  std::optional<MathValue> math;
  std::optional<Color> color;
  std::string text;
  std::string keyword;
  bool inlineNumber = false;
};

struct Shorthand {
  std::string_view name;
  std::array<std::string_view, 4> parts;
  uint8_t count;
};

std::string propertyName(std::string_view name);
std::string_view physicalProperty(std::string_view name, bool rtl);
const Shorthand* shorthandFor(std::string_view property);
const Property* cssProperty(std::string_view name);
std::optional<unsigned> propertyOrdinal(const Property& property, std::string_view keyword);
SpecifiedValue parseSpecified(const Property& property, ValueView tokens, bool inlineNumber);
std::optional<Records> resolveProperty(const Property& property, const SpecifiedValue& specified,
                                       const LengthContext& context, uint32_t& dependencies,
                                       const Color& currentColor, bool dark);
std::vector<ValueView> valueTerms(ValueView value);
std::optional<Color> resolveColor(ValueView value, const Color& current, bool dark, uint32_t& dependencies);
std::optional<double> fontWeight(ValueView, double inheritedWeight);
bool validFontFamily(ValueView);
std::optional<double> pointValue(ValueView value, const LengthContext& context, uint32_t& dependencies,
                                 bool inlineNumber = false);
struct LengthPair {
  double points = 0;
  double percent = 0;
  bool relative = false;
  bool operator==(const LengthPair&) const = default;
};

enum class PercentageBasis { Positive, Negative };
std::optional<LengthPair> lengthPair(ValueView value, const LengthContext&, uint32_t&,
                                     PercentageBasis basis = PercentageBasis::Positive);
std::optional<peach_style_entry> cornerRadius(uint32_t field, ValueView x, ValueView y,
                                              const LengthContext&, uint32_t&, bool inlineNumber);
std::optional<LengthPair> positionAxis(ValueView, const LengthContext&, uint32_t&, bool horizontal,
                                       PercentageBasis basis = PercentageBasis::Positive);
std::optional<std::array<LengthPair, 2>> positionValue(std::span<const ValueView>, const LengthContext&,
                                                       uint32_t&, bool allowThree = false,
                                                       PercentageBasis basis = PercentageBasis::Positive);
std::optional<double> angleValue(ValueView value, const LengthContext&, uint32_t&);
bool matchesRegisteredType(std::string_view type, ValueView value);
std::string cssNumber(double value);
std::string lengthText(const LengthPair&, bool nonNegative);
Records textRecord(uint32_t field, std::string_view text);

}  // namespace peach::css

#endif
