#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_EFFECTS_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_EFFECTS_H_

#include "value_properties.h"

#include <variant>

namespace peach::css {

struct ShadowValue {
  double x = 0, y = 0, blur = 0, spread = 0;
  bool inset = false;
  std::optional<Color> color;

  bool operator==(const ShadowValue&) const = default;
};

std::optional<ShadowValue> parseShadow(ValueView, const LengthContext&, uint32_t&, const Color&,
                                       bool dark, bool box);
std::optional<std::vector<ShadowValue>> parseBoxShadow(ValueView, const LengthContext&, uint32_t&,
                                                       const Color&, bool dark);
Records shadowRecords(std::span<const ShadowValue>, const Color&);
using FilterOperations = std::vector<std::variant<std::string, ShadowValue>>;
std::optional<FilterOperations> parseFilter(ValueView, const LengthContext&, uint32_t&, const Color&, bool dark);
std::string filterText(const FilterOperations&, const Color&);
std::optional<Records> transformValue(std::string_view property, ValueView, const LengthContext&,
                                      uint32_t&, bool inlineNumber);
std::optional<Records> svgTransformAttribute(ValueView);
std::optional<std::string> clipPathValue(ValueView, const LengthContext&, uint32_t&);
std::optional<std::string> clipRectValue(ValueView, const LengthContext&, uint32_t&);
// shape-outside in clip-path's encoding: a basic shape and a shape box, the
// margin box by default; empty for none
std::optional<std::string> shapeOutsideValue(ValueView, const LengthContext&, uint32_t&);

struct ClipPathFrame {
  explicit ClipPathFrame(std::string text);
  std::string text;
  size_t shapeOffset = 0, prefix = 0;
  std::vector<LengthPair> lengths;
};
std::string interpolateClipPath(const ClipPathFrame&, const ClipPathFrame&, double fraction);

struct TimingCurve {
  std::array<double, 4> values{0.25, 0.1, 0.25, 1};
  bool stepped = false;
  std::vector<double> linear;

  bool operator==(const TimingCurve&) const = default;
};

struct StyleTiming {
  double duration = 0, delay = 0;
  TimingCurve curve;
  bool allowDiscrete = false;

  bool operator==(const StyleTiming&) const = default;
};

struct TransitionList {
  std::vector<std::string> properties{"all"};
  std::vector<double> durations{0}, delays{0};
  std::vector<TimingCurve> curves{TimingCurve{}};
  std::vector<bool> discrete{false};

  std::optional<StyleTiming> find(std::string_view property, bool rtl = false) const;
};

bool transitionProperty(std::string_view name);
bool applyTransition(TransitionList&, std::string_view property, ValueView);
std::optional<double> parseStyleTime(ValueView);
std::optional<TimingCurve> parseStyleTimingCurve(ValueView);
std::string serializeTimingCurve(const TimingCurve&);
std::optional<std::string> computedTransitionProperty(const TransitionList*, std::string_view property);

}  // namespace peach::css

#endif
