#include "font_policy.h"
#include "sf_pro_metrics.h"
#include "metric_policy.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace peach_text {
namespace {
using sf::FontCurvePoint;
using sf::FontCurveView;
using sf::SF_PRO_TRAK;
using sf::SF_PRO_NAMED_WGHT;
using sf::SF_ROUNDED_NAMED_WGHT;
using sf::namedAxis;
using sf::trackingFor;
using sf::trackingUnitsFor;
constexpr auto NAMED_EMOJI_TRACKING = std::to_array<FontCurvePoint>({
  {0, 0},
  {9, 46},
  {16, 46},
  {22, 30},
  {29, 0},
});
constexpr auto SYSTEM_EMOJI_TRACKING = std::to_array<FontCurvePoint>({
  {9, 124},
  {13, 116},
  {16, 114},
  {17, 112},
  {20, 110},
  {32, 106},
  {36, 102},
  {40, 100},
  {48, 70},
  {64, 60},
  {80, 62},
  {96, 64},
  {160, 70},
});
constexpr auto SF_COMPACT_NAMED_WGHT = std::to_array<FontCurvePoint>({
  {100, 59.254},
  {200, 200.5},
  {300, 350.524},
  {400, 457.9},
  {500, 556},
  {600, 656.2},
  {700, 790},
  {800, 943},
  {900, 1000},
});
constexpr auto SF_PRO_TIGHT_TRAK = std::to_array<FontCurvePoint>({
  {6, 54},
  {9, 10},
  {10, -4},
  {11, -16},
  {12, -28},
  {13, -40},
  {14, -50},
  {15, -60},
  {16, -68},
  {17, -80},
  {20, -76},
  {22, -58},
  {24, -34},
  {28, 0},
  {32, -2},
  {36, -7},
  {50, -14},
  {64, -21},
  {80, -28},
});
constexpr auto SF_ROUNDED_TRAK = std::to_array<FontCurvePoint>({
  {6, 174},
  {9, 130},
  {10, 116},
  {11, 104},
  {12, 92},
  {13, 80},
  {14, 70},
  {15, 60},
  {16, 52},
  {17, 45},
  {20, 37},
  {22, 32},
  {28, 26},
  {32, 24},
  {36, 22},
  {50, 14},
  {64, 6},
  {80, 0},
});
constexpr auto SF_COMPACT_TRAK = std::to_array<FontCurvePoint>({
  {5.5, 220},
  {6, 100},
  {7, 60},
  {10, 60},
  {11, 48},
  {12, 40},
  {13, 32},
  {14, 28},
  {15, 8},
  {16, 0},
  {17, -8},
  {18, -16},
  {19, -24},
  {20, 0},
  {25, -20},
  {36.5, -40},
  {44, -40},
  {77, -50},
});


size_t whitespace(const std::string& text, size_t at) {
  if (at >= text.size()) return 0;
  const auto c = static_cast<unsigned char>(text[at]);
  if (c == 0x20 || (c >= 9 && c <= 13)) return 1;
  if (c == 0xc2 && at + 1 < text.size() && static_cast<unsigned char>(text[at + 1]) == 0xa0) return 2;
  if (at + 2 >= text.size()) return 0;
  const auto b = static_cast<unsigned char>(text[at + 1]);
  const auto d = static_cast<unsigned char>(text[at + 2]);
  if ((c == 0xe1 && b == 0x9a && d == 0x80) ||
      (c == 0xe2 && b == 0x80 && ((d >= 0x80 && d <= 0x8a) || d == 0xa8 || d == 0xa9 || d == 0xaf)) ||
      (c == 0xe2 && b == 0x81 && d == 0x9f) ||
      (c == 0xe3 && b == 0x80 && d == 0x80) || (c == 0xef && b == 0xbb && d == 0xbf)) return 3;
  return 0;
}

void skipWhitespace(const std::string& text, size_t& at) {
  while (const size_t count = whitespace(text, at)) at += count;
}

void setAxis(std::vector<FontVariation>& axes, std::string axis, double value) {
  for (auto& entry : axes) if (entry.axis == axis) { entry.value = value; return; }
  axes.push_back({std::move(axis), value});
}

std::vector<FontVariation> parseVariations(const std::string& text) {
  std::vector<FontVariation> result;
  size_t at = 0;
  const auto digit = [&](size_t i) { return i < text.size() && text[i] >= '0' && text[i] <= '9'; };
  while (at < text.size()) {
    skipWhitespace(text, at);
    if (at >= text.size() || (text[at] != '\'' && text[at] != '"')) return {};
    const char quote = text[at++];
    if (text.size() - at < 5) return {};
    const auto axis = text.substr(at, 4);
    for (unsigned char c : axis) if (c < 0x20 || c > 0x7e) return {};
    at += 4;
    if (text[at++] != quote || !whitespace(text, at)) return {};
    skipWhitespace(text, at);
    const size_t start = at;
    if (at < text.size() && (text[at] == '+' || text[at] == '-')) ++at;
    const size_t integer = at;
    while (digit(at)) ++at;
    const bool integerDigits = at > integer;
    bool fractionDigits = false;
    if (at < text.size() && text[at] == '.') {
      const size_t fraction = ++at;
      while (digit(at)) ++at;
      fractionDigits = at > fraction;
    }
    if (!integerDigits && !fractionDigits) return {};
    if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
      ++at;
      if (at < text.size() && (text[at] == '+' || text[at] == '-')) ++at;
      const size_t exponent = at;
      while (digit(at)) ++at;
      if (at == exponent) return {};
    }
    const double value = std::strtod(text.substr(start, at - start).c_str(), nullptr);
    if (!std::isfinite(value)) return {};
    skipWhitespace(text, at);
    if (at < text.size() && text[at++] != ',') return {};
    if (at == text.size() && !text.empty() && text.back() == ',') return {};
    setAxis(result, axis, value);
  }
  return result;
}
}  // namespace

std::string trimFontWhitespace(const std::string& text) {
  size_t start = 0;
  skipWhitespace(text, start);
  size_t end = start;
  for (size_t at = start; at < text.size();) {
    const auto count = whitespace(text, at);
    at += count ? count : 1;
    if (!count) end = at;
  }
  return text.substr(start, end - start);
}

FontDesign systemFontDesign(bool mono) {
  if (mono) return {
    {{"wght", {{300, 294.673095703125}, {400, 400}, {500, 483.53509521484375}, {600, 571.3074951171875}, {700, 683.2929992675781}, {800, 900}}},
     {"YAXS", {{300, 294.673095703125}, {400, 324.3341064453125}, {500, 320.7021942138672}, {600, 324.9394073486328}, {700, 335.8352966308594}, {800, 294.673095703125}}}},
    std::nullopt, {}};
  return {{{"wght", {{400, 400}, {500, 496}, {600, 568}, {700, 674}, {800, 810}, {900, 934}}}},
    std::array<double, 2>{12, 256}, {{4, 120}, {6, 80}, {8, 50}, {12, 12}, {20, -20}, {36, -28}, {72, -31}, {144, -33}, {256, -36}}};
}

void FontTypography::registerDesign(std::string family, FontDesign value) {
  designs_.insert_or_assign(std::move(family), std::move(value));
}
void FontTypography::reset() { designs_.clear(); }
const FontDesign* FontTypography::design(std::string_view family) const {
  if (family == "SF Mono") {
    static const FontDesign monospace = systemFontDesign(true);
    return &monospace;
  }
  if (family == ".NewYork") {
    static const FontDesign serif = systemFontDesign(false);
    return &serif;
  }
  const auto found = designs_.find(std::string(family));
  return found == designs_.end() ? nullptr : &found->second;
}
double FontTypography::weightAxis(double weight, std::string_view family) const {
  if (const auto* value = design(family))
    for (const auto& axis : value->weightAxes)
      if (axis.axis == "wght" && !axis.values.empty()) return namedAxis(weight, axis.values);
  if (family == "SF Pro Rounded") return namedAxis(weight, SF_ROUNDED_NAMED_WGHT);
  return namedAxis(weight, family == "SF Compact" ? SF_COMPACT_NAMED_WGHT : SF_PRO_NAMED_WGHT);
}
double FontTypography::opticalSizeAxis(double size, std::string_view family) const {
  const auto* value = design(family);
  const auto range = value && value->opticalSize ? *value->opticalSize : std::array<double, 2>{17, 28};
  const double lo = std::min(range[0], range[1]), hi = std::max(range[0], range[1]);
  return std::isfinite(size) && std::isfinite(lo) && std::isfinite(hi) ? std::clamp(size, lo, hi) : hi;
}
std::vector<FontVariation> FontTypography::systemAxes(double weight, double size, std::string_view family) const {
  std::vector<FontVariation> result;
  const auto* value = design(family);
  if (value) {
    for (const auto& axis : value->weightAxes)
      if (!axis.values.empty()) result.push_back({axis.axis, namedAxis(weight, axis.values)});
  } else result.push_back({"wght", weightAxis(weight, family)});
  if (!value || value->opticalSize) result.push_back({"opsz", opticalSizeAxis(size, family)});
  return result;
}
double FontTypography::tracking(double size, double weight, std::string_view family, bool compactKeycap) const {
  if (!std::isfinite(size)) return 0;
  if (const auto* value = design(family)) return value->tracking.empty() ? 0 : trackingFor(value->tracking, size);
  if (family == "SF Pro Rounded") return trackingFor(SF_ROUNDED_TRAK, size);
  if (family == "SF Compact" || compactKeycap) return trackingFor(SF_COMPACT_TRAK, size);
  return std::isnan(weight) ? weight : trackingFor(SF_PRO_TRAK, size);
}
double fontWeightFromText(const std::string& weight) {
  if (weight == "bold") return 700;
  if (weight == "normal") return 400;
  const auto text = trimFontWhitespace(weight);
  if (text.empty()) return 0;
  if (text.size() >= 2 && text[0] == '0') {
    int base = 0;
    switch (text[1]) {
      case 'x': case 'X': base = 16; break;
      case 'o': case 'O': base = 8; break;
      case 'b': case 'B': base = 2; break;
    }
    if (base) {
      if (text.size() == 2) return 400;
      double result = 0;
      for (size_t i = 2; i < text.size(); ++i) {
        const char c = text[i];
        const int digit = c >= '0' && c <= '9' ? c - '0'
            : c >= 'A' && c <= 'F' ? c - 'A' + 10
            : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0 || digit >= base) return 400;
        result = result * base + digit;
      }
      return std::isfinite(result) ? result : 400;
    }
  }
  if (text.find_first_not_of("0123456789+-.eE") != std::string::npos) return 400;
  char* end;
  const double parsed = std::strtod(text.c_str(), &end);
  return end == text.c_str() + text.size() && std::isfinite(parsed) ? parsed : 400;
}
double fontTrackingUnits(const FontCurve& curve, double size) {
  return curve.empty() ? 0 : trackingUnitsFor(curve, size);
}
double sfProTrackingUnits(double size) { return trackingUnitsFor(SF_PRO_TRAK, size); }
double sfRoundedTrackingUnits(double size) { return trackingUnitsFor(SF_ROUNDED_TRAK, size); }
double sfProTracking(double size, bool wholeUnits) {
  if (!std::isfinite(size)) return 0;
  if (wholeUnits) return trackingFor(SF_PRO_TRAK, size);
  double tracking = SF_PRO_TRAK.front()[1];
  for (size_t i = 1; i < SF_PRO_TRAK.size(); ++i) {
    const auto& lo = SF_PRO_TRAK[i - 1];
    const auto& hi = SF_PRO_TRAK[i];
    const double ratio = std::clamp((size - lo[0]) / (hi[0] - lo[0]), 0.0, 1.0);
    tracking = lo[1] + (hi[1] - lo[1]) * ratio;
    if (size <= hi[0]) break;
  }
  return tracking * size / 2048;
}
double systemTighteningLimit(double size) { return sfProTracking(size) - trackingFor(SF_PRO_TIGHT_TRAK, size); }
double iosEmojiGlyphBearing(double size, bool system) {
  if (!std::isfinite(size)) return 0.5;
  const FontCurveView curve =
      system ? FontCurveView(SYSTEM_EMOJI_TRACKING) : FontCurveView(NAMED_EMOJI_TRACKING);
  double tracking = curve.front()[1];
  for (size_t i = 1; i < curve.size(); ++i) {
    const auto& lo = curve[i - 1];
    const auto& hi = curve[i];
    if (size >= hi[0]) { tracking = hi[1]; continue; }
    if (size > lo[0]) tracking = lo[1] + ((hi[1] - lo[1]) * (size - lo[0])) / (hi[0] - lo[0]);
    break;
  }
  const double whole = std::floor(tracking);
  return whole == 0 ? 0.5 : (iosEmojiMetrics(size, false).ascent * whole) / 2000;
}
std::vector<FontVariation> FontTypography::variations(std::vector<FontVariation> automatic,
    const std::string& settings, bool android) {
  const auto key = std::string(android ? "android:" : "ios:") + settings;
  auto found = variationCache_.find(key);
  if (found == variationCache_.end()) {
    auto axes = parseVariations(settings);
    if (variationCache_.size() == 128) variationCache_.clear();
    found = variationCache_.emplace(key, std::move(axes)).first;
  }
  for (const auto& axis : found->second) setAxis(automatic, axis.axis, axis.value);
  return automatic;
}
}  // namespace peach_text
