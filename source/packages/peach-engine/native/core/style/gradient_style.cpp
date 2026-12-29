#include "gradient_style.h"
#include "../hot_ops.h"
#include "border_values.h"
#include "slot_records.h"
#include "color_parse.h"
#include "style_entries.h"
#include "style_store.h"
#include "style_value.h"
#include "../scene_slots.h"
#include "../../scene_geometry.h"
#include "../../paint/gradient_paint.h"
#include "../../paint/image_paint.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "../../paint/paint_facts.h"
#include "include/core/SkBlendMode.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

extern "C" uint32_t peach_scene_topology_stage(uint32_t, int, intptr_t, intptr_t);

namespace peach_style_store {

std::optional<SkBlendMode> backgroundBlendMode(std::string_view keyword) {
  constexpr std::pair<std::string_view, SkBlendMode> modes[]{
    {"normal", SkBlendMode::kSrcOver}, {"multiply", SkBlendMode::kMultiply},
    {"screen", SkBlendMode::kScreen}, {"overlay", SkBlendMode::kOverlay},
    {"darken", SkBlendMode::kDarken}, {"lighten", SkBlendMode::kLighten},
    {"color-dodge", SkBlendMode::kColorDodge}, {"color-burn", SkBlendMode::kColorBurn},
    {"hard-light", SkBlendMode::kHardLight}, {"soft-light", SkBlendMode::kSoftLight},
    {"difference", SkBlendMode::kDifference}, {"exclusion", SkBlendMode::kExclusion},
    {"hue", SkBlendMode::kHue}, {"saturation", SkBlendMode::kSaturation},
    {"color", SkBlendMode::kColor}, {"luminosity", SkBlendMode::kLuminosity},
  };
  for (const auto& [name, mode] : modes)
    if (name == keyword) return mode;
  return {};
}

std::array<double, 4> gradientLinearPoints(const GradientPaint& s, double w, double h) {
  double sx = s.startX * w, sy = s.startY * h, ex = s.endX * w, ey = s.endY * h;
  if (s.cssCorner || s.hasCssAngle) {
    double dx, dy;
    if (s.cssCorner) {
      dx = s.cssCorner == 2 || s.cssCorner == 3 ? h : -h;
      dy = s.cssCorner >= 3 ? w : -w;
      const double magnitude = std::hypot(dx, dy);
      if (magnitude == 0) return {w / 2, h / 2, w / 2, h / 2};
      dx /= magnitude;
      dy /= magnitude;
    } else {
      const double radians = s.cssAngle * 3.141592653589793 / 180;
      dx = std::sin(radians);
      dy = -std::cos(radians);
    }
    const double half = (std::abs(w * dx) + std::abs(h * dy)) / 2;
    const double cx = (s.hasCenter ? s.centerX : 0.5) * w;
    const double cy = (s.hasCenter ? s.centerY : 0.5) * h;
    sx = cx - dx * half;
    sy = cy - dy * half;
    ex = cx + dx * half;
    ey = cy + dy * half;
  }
  return {sx, sy, ex, ey};
}

std::array<double, 4> gradientRadialGeometry(const GradientPaint& s, double w, double h) {
  const double cx = gradientCenterOffset(s.cx, s.cxUnit, w);
  const double cy = gradientCenterOffset(s.cy, s.cyUnit, h);
  if (s.hasRadii)
    return {cx, cy, s.rxUnit == kGradUnitFraction ? s.rx * w : s.rx, s.ryUnit == kGradUnitFraction ? s.ry * h : s.ry};

  const double closestX = std::min(std::abs(cx), std::abs(w - cx));
  const double farthestX = std::max(std::abs(cx), std::abs(w - cx));
  const double closestY = std::min(std::abs(cy), std::abs(h - cy));
  const double farthestY = std::max(std::abs(cy), std::abs(h - cy));
  const bool closest = s.sizeKeyword == kRadialClosestSide || s.sizeKeyword == kRadialClosestCorner;
  const bool corner = s.sizeKeyword != kRadialClosestSide && s.sizeKeyword != kRadialFarthestSide;
  const double sideX = closest ? closestX : farthestX;
  const double sideY = closest ? closestY : farthestY;
  if (s.shape == 0) {
    const double radius = corner ? std::hypot(sideX, sideY) :
        closest ? std::min(sideX, sideY) : std::max(sideX, sideY);
    return {cx, cy, radius, radius};
  }
  const double scale = corner ? std::sqrt(2.0) : 1.0;
  return {cx, cy, scale * sideX, scale * sideY};
}

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kAbsent = std::numeric_limits<double>::quiet_NaN();

struct BgLength {
  bool present = false;
  double value = 0.0;
  bool isPct = false;
  double pxOffset = 0.0;
  double negativeBasisPct = kAbsent;
};

struct BgSizeEntry {
  int kind = kBgSizeLength;
  BgLength x{};
  BgLength y{};
};

struct BgPositionEntry {
  BgLength top{};
  BgLength left{};
  BgLength right{};
  BgLength bottom{};
};

struct BgRepeatEntry {
  int x = kBgRepeatRepeat;
  int y = kBgRepeatRepeat;
};

struct GradientStop {
  float light[4]{0, 0, 0, 0};
  float dark[4]{0, 0, 0, 0};
  double pos = kAbsent;
  double pxOffset = 0.0;
  bool hint = false;
};

struct ResolvedStop {
  float rgba[4]{0, 0, 0, 0};
  double t = 0.0;
  bool operator==(const ResolvedStop&) const = default;
};

enum class HueArc { None, Shorter, Longer, Increasing, Decreasing };

struct GradientLayer {
  int type = kGradLinear;
  int interpolation = kGradInterpDefault;
  HueArc hueArc = HueArc::None;
  bool caLinearStops = false;
  bool tileStops = false;
  bool repeating = false;
  bool hasHints = false;

  // Linear
  double startX = 0.5;
  double startY = 0.0;
  double endX = 0.5;
  double endY = 1.0;
  bool hasCssAngle = false;
  double cssAngle = 0.0;
  int cssCorner = kGradCornerNone;
  bool hasCenter = false;
  double centerX = 0.5;
  double centerY = 0.5;

  // Radial / Sweep
  int shape = 1;  // 0 = circle, 1 = ellipse
  int sizeKeyword = kRadialFarthestCorner;
  double cxVal = 0.5;
  int cxUnit = kGradUnitFraction;
  double cyVal = 0.5;
  int cyUnit = kGradUnitFraction;
  bool hasRxRy = false;
  double rxVal = 0.0;
  int rxUnit = kGradUnitFraction;
  double ryVal = 0.0;
  int ryUnit = kGradUnitFraction;
  double startAngle = 0.0;
  bool unitAngles = false;

  // Mesh
  int meshRows = 0;
  int meshColumns = 0;
  bool meshSmoothsColors = true;
  bool meshPerceptual = false;
  std::array<float, 4> bounds{};
  bool symbolBounds = false, parentBounds = false;
  bool meshHasBg = false;
  float meshBgLight[4]{0, 0, 0, 0};
  float meshBgDark[4]{0, 0, 0, 0};
  std::vector<double> meshPoints;

  std::vector<GradientStop> rawStops;
  std::string url;
};

struct GradientSlotRecord {
  uint64_t revision = 0;
  int authorTraits = -1;
  bool authorDirty = false;
  bool authorLive = false;
  std::shared_ptr<peach_gradient::Background> painter;
  std::vector<uint8_t> imageBytes;
  uint64_t imageRevision = 0;
  std::vector<GradientLayer> layers;
  std::vector<SkBlendMode> bgBlends;
  std::vector<GradientLayer> masks;
  struct MaskGeometry {
    GradientMaskOptions options;
    BgSizeEntry size;
    BgPositionEntry position;
    BgRepeatEntry repeat;
    std::string url;
  };
  std::vector<MaskGeometry> maskGeometry;
  std::shared_ptr<peach_gradient::Mask> maskPainter;
  std::vector<BgSizeEntry> bgSizes;
  std::vector<BackgroundBox> bgOrigins, bgClips;
  enum Attachment : uint8_t { Scroll, Local, Fixed };
  std::vector<Attachment> attachments;
  bool localAttachment = false, fixedAttachment = false;
  std::array<double, 2> backgroundScrollExtent{};
  std::optional<BackgroundCanvas> canvas;
  std::vector<BgPositionEntry> bgPositions;
  std::vector<BgRepeatEntry> bgRepeats;
  std::unique_ptr<GradientLayer> presentedLayer;
  bool hasPresentedLayer = false;
};

SlotRecords<GradientSlotRecord> g_records;
std::vector<int> g_fixedSlots;
uint64_t g_backgroundImageRevision = 0;
GradientSlotRecord g_scratch;

GradientSlotRecord& recordForWrite(int slot) {
  if (slot < 0) return g_scratch;
  if (slot >= static_cast<int>(g_records.size())) {
    g_records.resize(static_cast<size_t>(slot) + 1);
  }
  markStyleRecordSlot(slot, kStyleFamilyGradient);
  return g_records.write(slot);
}

const GradientSlotRecord& recordForRead(int slot) {
  return slot < 0 ? g_scratch : g_records.read(slot);
}

double gradientStyleCache(double slotLane, double operation, double traits, double) {
  auto* record = g_records.find(static_cast<int>(slotLane));
  if (!record) return 0;
  if (operation == 1 && record->authorTraits >= 0) record->authorDirty = true;
  return record->authorDirty || record->authorLive ||
      (record->authorTraits >= 0 && record->authorTraits != static_cast<int>(traits));
}
const bool gradientStyleCacheRegistered =
    peach::shell::hot::add(peach::shell::hot::kGradientStyle, gradientStyleCache);

std::string_view trimSv(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

bool eqIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool startsWithIgnoreCase(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && eqIgnoreCase(s.substr(0, prefix.size()), prefix);
}

bool parseDoubleStrict(std::string_view s, double& out) {
  s = trimSv(s);
  if (s.empty()) return false;
  char buf[64];
  if (s.size() >= sizeof(buf)) return false;
  for (size_t i = 0; i < s.size(); ++i) buf[i] = s[i];
  buf[s.size()] = '\0';
  char* end = nullptr;
  double v = std::strtod(buf, &end);
  if (end != buf + s.size() || !std::isfinite(v)) return false;
  out = v;
  return true;
}

std::vector<std::string_view> splitTopLevelCommas(std::string_view s) {
  std::vector<std::string_view> out;
  int depth = 0;
  size_t start = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if (c == '(') ++depth;
    else if (c == ')' && depth > 0) --depth;
    else if (c == ',' && depth == 0) {
      out.push_back(trimSv(s.substr(start, i - start)));
      start = i + 1;
    }
  }
  out.push_back(trimSv(s.substr(start)));
  return out;
}

std::vector<std::string_view> splitWhitespaceTopLevel(std::string_view s) {
  std::vector<std::string_view> out;
  int depth = 0;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && depth == 0 && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    if (i >= s.size()) break;
    size_t start = i;
    while (i < s.size()) {
      char c = s[i];
      if (c == '(') ++depth;
      else if (c == ')' && depth > 0) --depth;
      else if (depth == 0 && std::isspace(static_cast<unsigned char>(c))) break;
      ++i;
    }
    out.push_back(s.substr(start, i - start));
  }
  return out;
}

bool parseAngleDeg(std::string_view tok, double& outDeg) {
  tok = trimSv(tok);
  if (tok.empty()) return false;
  double mult = 1.0;
  if (tok.size() > 3 && eqIgnoreCase(tok.substr(tok.size() - 3), "deg")) {
    tok = tok.substr(0, tok.size() - 3);
  } else if (tok.size() > 3 && eqIgnoreCase(tok.substr(tok.size() - 3), "rad")) {
    tok = tok.substr(0, tok.size() - 3);
    mult = 180.0 / kPi;
  } else if (tok.size() > 4 && eqIgnoreCase(tok.substr(tok.size() - 4), "turn")) {
    tok = tok.substr(0, tok.size() - 4);
    mult = 360.0;
  } else if (tok.size() > 4 && eqIgnoreCase(tok.substr(tok.size() - 4), "grad")) {
    tok = tok.substr(0, tok.size() - 4);
    mult = 0.9;
  } else if (tok == "0") {
    outDeg = 0.0;
    return true;
  } else {
    return false;
  }
  double v = 0.0;
  if (!parseDoubleStrict(tok, v)) return false;
  outDeg = v * mult;
  return true;
}

void pointsFromAngleDeg(double deg, double& sx, double& sy, double& ex, double& ey) {
  double rad = deg * kPi / 180.0;
  double dx = std::sin(rad);
  double dy = -std::cos(rad);
  sx = 0.5 - dx * 0.5;
  sy = 0.5 - dy * 0.5;
  ex = 0.5 + dx * 0.5;
  ey = 0.5 + dy * 0.5;
}

bool parseDirectionKeyword(std::string_view dir, GradientLayer& layer) {
  dir = trimSv(dir);
  if (!startsWithIgnoreCase(dir, "to ")) return false;
  auto words = splitWhitespaceTopLevel(dir.substr(3));
  if (words.empty() || words.size() > 2) return false;
  bool top = false, bottom = false, left = false, right = false;
  for (auto w : words) {
    if (eqIgnoreCase(w, "top")) {
      if (top || bottom) return false;
      top = true;
    } else if (eqIgnoreCase(w, "bottom")) {
      if (top || bottom) return false;
      bottom = true;
    } else if (eqIgnoreCase(w, "left")) {
      if (left || right) return false;
      left = true;
    } else if (eqIgnoreCase(w, "right")) {
      if (left || right) return false;
      right = true;
    } else {
      return false;
    }
  }
  if ((top || bottom) && (left || right)) {
    layer.cssCorner = top ? (left ? kGradCornerTopLeft : kGradCornerTopRight)
                          : (left ? kGradCornerBottomLeft : kGradCornerBottomRight);
    layer.startX = left ? 1.0 : 0.0;
    layer.startY = top ? 1.0 : 0.0;
    layer.endX = left ? 0.0 : 1.0;
    layer.endY = top ? 0.0 : 1.0;
    return true;
  }
  if (top) {
    layer.hasCssAngle = true;
    layer.cssAngle = 0.0;
    layer.startX = 0.5;
    layer.startY = 1.0;
    layer.endX = 0.5;
    layer.endY = 0.0;
    return true;
  }
  if (right) {
    layer.hasCssAngle = true;
    layer.cssAngle = 90.0;
    layer.startX = 0.0;
    layer.startY = 0.5;
    layer.endX = 1.0;
    layer.endY = 0.5;
    return true;
  }
  if (bottom) {
    layer.hasCssAngle = true;
    layer.cssAngle = 180.0;
    layer.startX = 0.5;
    layer.startY = 0.0;
    layer.endX = 0.5;
    layer.endY = 1.0;
    return true;
  }
  if (left) {
    layer.hasCssAngle = true;
    layer.cssAngle = 270.0;
    layer.startX = 1.0;
    layer.startY = 0.5;
    layer.endX = 0.0;
    layer.endY = 0.5;
    return true;
  }
  return false;
}

bool parsePositionLengthToken(std::string_view tok, BgLength& out, bool allowZero,
                              bool allowCalculation);

bool parseStopItem(std::string_view arg, GradientLayer& layer) {
  auto& outStops = layer.rawStops;
  const bool angular = layer.type == kGradSweep;
  auto tokens = splitWhitespaceTopLevel(arg);
  if (tokens.empty()) return false;
  const auto stopPosition = [&](std::string_view token) -> BgLength {
    double degrees = 0;
    if (angular && parseAngleDeg(token, degrees)) return {true, degrees / 360, true};
    BgLength length;
    if (!parsePositionLengthToken(token, length, !angular, !angular) || (angular && !length.isPct))
      return {};
    if (length.isPct) length.value /= 100;
    return length;
  };

  GradientStop s;
  if (tokens.size() == 1) {
    const auto hint = stopPosition(tokens.front());
    if (hint.present) {
      if (outStops.empty() || outStops.back().hint) return false;
      s.pos = hint.isPct ? hint.value : 0;
      s.pxOffset = hint.isPct ? hint.pxOffset : hint.value;
      s.hint = true;
      outStops.push_back(s);
      return true;
    }
  }

  size_t colorEnd = tokens.size();
  BgLength first, second;
  if (colorEnd >= 2) first = stopPosition(tokens.back());
  if (first.present) {
    --colorEnd;
    if (colorEnd >= 2) {
      const auto previous = stopPosition(tokens[colorEnd - 1]);
      if (previous.present) {
        second = first;
        first = previous;
        --colorEnd;
      }
    }
  }

  // Reconstruct color slice if multiple space-separated tokens or single token.
  std::string colorStr;
  for (size_t i = 0; i < colorEnd; ++i) {
    if (i > 0) colorStr.push_back(' ');
    colorStr.append(tokens[i]);
  }
  float rgba[4]{};
  // keep extended srgb channels until oklab interpolation.
  if (!parseCssColor(colorStr, rgba, layer.interpolation != kGradInterpOklab)) return false;

  for (int i = 0; i < 4; ++i) {
    s.light[i] = rgba[i];
    s.dark[i] = rgba[i];
  }
  const auto appendStop = [&](const BgLength& length) {
    s.pos = length.isPct ? length.value : length.present ? 0 : kAbsent;
    s.pxOffset = length.isPct ? length.pxOffset : length.value;
    outStops.push_back(s);
  };
  appendStop(first);
  if (second.present) appendStop(second);
  return true;
}

bool parsePositionLengthToken(std::string_view tok, BgLength& out, bool allowZero,
                              bool allowCalculation) {
  tok = trimSv(tok);
  if (tok.empty()) return false;
  if (allowCalculation && tok.starts_with("calc(") && tok.ends_with("px)")) {
    const auto basis = tok.substr(5);
    const size_t sep = tok.find(basis.starts_with("min(") || basis.starts_with("max(") ? ')' : '%', 5);
    if (sep == std::string_view::npos || sep >= tok.size() - 3) return false;
    const auto fixed = trimSv(tok.substr(sep + 1, tok.size() - sep - 4));
    BgLength relative;
    double pixels = 0;
    if (fixed.empty() || (fixed[0] != '+' && fixed[0] != '-') ||
        !parsePositionLengthToken(tok.substr(5, sep - 4), relative, false, true) || !relative.isPct ||
        !parseDoubleStrict(fixed.substr(1), pixels) || pixels < 0) return false;
    out = {true, relative.value, true, fixed[0] == '-' ? -pixels : pixels, relative.negativeBasisPct};
    return true;
  }
  const bool minimum = tok.starts_with("min(");
  if (allowCalculation && (minimum || tok.starts_with("max(")) && tok.ends_with(')')) {
    const auto args = tok.substr(4, tok.size() - 5);
    const auto comma = args.find(',');
    if (comma == std::string_view::npos) return false;
    const auto first = trimSv(args.substr(0, comma));
    const auto second = trimSv(args.substr(comma + 1));
    double a = 0, b = 0;
    if (!first.ends_with('%') || !second.ends_with('%') ||
        !parseDoubleStrict(first.substr(0, first.size() - 1), a) ||
        !parseDoubleStrict(second.substr(0, second.size() - 1), b)) return false;
    const auto [low, high] = std::minmax(a, b);
    out = {true, minimum ? low : high, true, 0.0, minimum ? high : low};
    return true;
  }
  if (tok.back() == '%') {
    double v = 0;
    if (!parseDoubleStrict(tok.substr(0, tok.size() - 1), v)) return false;
    out = {true, v, true};
    return true;
  }
  if (tok.size() > 2 && eqIgnoreCase(tok.substr(tok.size() - 2), "px")) {
    double v = 0;
    if (!parseDoubleStrict(tok.substr(0, tok.size() - 2), v)) return false;
    out = {true, v, false};
    return true;
  }
  if (allowZero && tok == "0") {
    out = {true, 0.0, false};
    return true;
  }
  return false;
}

bool parseSizeLengthToken(std::string_view tok, BgLength& out) {
  tok = trimSv(tok);
  if (eqIgnoreCase(tok, "auto")) {
    out = {false, 0.0, false};
    return true;
  }
  // react native rejects a unitless zero size, unlike a position
  return parsePositionLengthToken(tok, out, false, true) &&
      (out.value >= 0 || tok.starts_with("calc("));
}

bool parsePositionTokens(const std::vector<std::string_view>& tokens, BgPositionEntry& out,
                         bool allowCalculation = false);

bool parseGradientCenterTokens(
    const std::vector<std::string_view>& tokens,
    double& cxVal,
    int& cxUnit,
    double& cyVal,
    int& cyUnit) {
  BgPositionEntry position;
  if (!parsePositionTokens(tokens, position)) return false;
  auto setAxis = [](const BgLength& near, const BgLength& far, double& value, int& unit) {
    const auto& offset = far.present ? far : near;
    if (offset.isPct) {
      value = offset.value / 100.0;
      if (far.present) value = 1.0 - value;
      unit = kGradUnitFraction;
    } else {
      value = offset.value;
      unit = far.present ? kGradUnitPxFromEnd : kGradUnitPx;
    }
  };
  setAxis(position.left, position.right, cxVal, cxUnit);
  setAxis(position.top, position.bottom, cyVal, cyUnit);
  return true;
}

bool gradientInterpolation(std::string_view& descriptor, GradientLayer& layer) {
  const auto words = splitWhitespaceTopLevel(descriptor);
  const auto position = std::find_if(words.begin(), words.end(), [](std::string_view token) {
    return eqIgnoreCase(token, "in");
  });
  if (position == words.end()) return true;
  auto after = position + 1;
  if (after == words.end()) return false;
  const auto space = *after++;
  const bool oklch = eqIgnoreCase(space, "oklch");
  if (oklch || eqIgnoreCase(space, "oklab")) layer.interpolation = kGradInterpOklab;
  if (oklch || eqIgnoreCase(space, "hsl")) {
    layer.hueArc = HueArc::Shorter;
    if (words.end() - after >= 2 && eqIgnoreCase(after[1], "hue")) {
      const auto method = *after;
      if (eqIgnoreCase(method, "longer")) layer.hueArc = HueArc::Longer;
      else if (eqIgnoreCase(method, "increasing")) layer.hueArc = HueArc::Increasing;
      else if (eqIgnoreCase(method, "decreasing")) layer.hueArc = HueArc::Decreasing;
      else if (!eqIgnoreCase(method, "shorter")) return false;
      after += 2;
    }
  } else if (layer.interpolation == kGradInterpDefault && !eqIgnoreCase(space, "srgb")) return false;
  if (position == words.begin()) {
    descriptor = after == words.end() ? std::string_view{} :
        descriptor.substr(after->data() - descriptor.data());
  } else {
    if (after != words.end()) return false;
    descriptor = trimSv(descriptor.substr(0, position->data() - descriptor.data()));
  }
  return true;
}

bool parseLinearGradientArgs(std::string_view body, GradientLayer& out) {
  auto args = splitTopLevelCommas(body);
  if (args.size() < 2) return false;

  out = GradientLayer{};
  out.type = kGradLinear;
  out.hasCssAngle = true;
  out.cssAngle = 180.0;
  out.startX = 0.5;
  out.startY = 0.0;
  out.endX = 0.5;
  out.endY = 1.0;

  size_t stopStart = 0;
  double angleDeg = 0.0;
  auto descriptor = args[0];
  if (!gradientInterpolation(descriptor, out)) return false;
  if (parseAngleDeg(descriptor, angleDeg)) {
    out.hasCssAngle = true;
    out.cssAngle = angleDeg;
    pointsFromAngleDeg(angleDeg, out.startX, out.startY, out.endX, out.endY);
    stopStart = 1;
  } else if (descriptor.empty() || parseDirectionKeyword(descriptor, out)) {
    stopStart = 1;
  }

  for (size_t i = stopStart; i < args.size(); ++i) {
    if (!parseStopItem(args[i], out)) return false;
  }
  return out.rawStops.size() >= 2;
}

bool parseRadialDescriptor(std::string_view desc, GradientLayer& out) {
  auto toks = splitWhitespaceTopLevel(desc);
  if (toks.empty()) return false;

  size_t atIdx = toks.size();
  for (size_t i = 0; i < toks.size(); ++i) {
    if (eqIgnoreCase(toks[i], "at")) {
      atIdx = i;
      break;
    }
  }
  if (atIdx < toks.size()) {
    std::vector<std::string_view> posToks(toks.begin() + atIdx + 1, toks.end());
    if (!parseGradientCenterTokens(
            posToks, out.cxVal, out.cxUnit, out.cyVal, out.cyUnit)) {
      return false;
    }
    toks.resize(atIdx);
  }

  bool seenShape = false;
  bool seenSize = false;
  std::vector<std::pair<double, bool>> lenSizes;

  for (auto t : toks) {
    if (eqIgnoreCase(t, "circle")) {
      if (seenShape) return false;
      seenShape = true;
      out.shape = 0;
    } else if (eqIgnoreCase(t, "ellipse")) {
      if (seenShape) return false;
      seenShape = true;
      out.shape = 1;
    } else if (eqIgnoreCase(t, "closest-side")) {
      if (seenSize || !lenSizes.empty()) return false;
      seenSize = true;
      out.sizeKeyword = kRadialClosestSide;
    } else if (eqIgnoreCase(t, "closest-corner")) {
      if (seenSize || !lenSizes.empty()) return false;
      seenSize = true;
      out.sizeKeyword = kRadialClosestCorner;
    } else if (eqIgnoreCase(t, "farthest-side")) {
      if (seenSize || !lenSizes.empty()) return false;
      seenSize = true;
      out.sizeKeyword = kRadialFarthestSide;
    } else if (eqIgnoreCase(t, "farthest-corner")) {
      if (seenSize || !lenSizes.empty()) return false;
      seenSize = true;
      out.sizeKeyword = kRadialFarthestCorner;
    } else {
      BgLength length;
      if (seenSize || !parsePositionLengthToken(t, length, true, false) || length.value < 0)
        return false;
      lenSizes.emplace_back(length.isPct ? length.value / 100 : length.value, !length.isPct);
    }
  }

  if (lenSizes.size() == 1) {
    if (seenShape && out.shape != 0) return false;
    if (!lenSizes[0].second) return false;  // CSS forbids % for single circle radius
    out.shape = 0;
    out.hasRxRy = true;
    out.rxVal = lenSizes[0].first;
    out.rxUnit = kGradUnitPx;
    out.ryVal = lenSizes[0].first;
    out.ryUnit = kGradUnitPx;
    out.sizeKeyword = kRadialSizeNone;
  } else if (lenSizes.size() == 2) {
    if (seenShape && out.shape != 1) return false;
    out.shape = 1;
    out.hasRxRy = true;
    out.rxVal = lenSizes[0].first;
    out.rxUnit = lenSizes[0].second ? kGradUnitPx : kGradUnitFraction;
    out.ryVal = lenSizes[1].first;
    out.ryUnit = lenSizes[1].second ? kGradUnitPx : kGradUnitFraction;
    out.sizeKeyword = kRadialSizeNone;
  } else if (lenSizes.size() > 2) {
    return false;
  }
  return true;
}

bool parseRadialGradientArgs(std::string_view body, GradientLayer& out) {
  auto args = splitTopLevelCommas(body);
  if (args.size() < 2) return false;

  out = GradientLayer{};
  out.type = kGradRadial;
  out.shape = 1;
  out.sizeKeyword = kRadialFarthestCorner;

  auto descriptor = args[0];
  if (!gradientInterpolation(descriptor, out)) return false;
  if (!descriptor.empty() && !parseStopItem(descriptor, out) &&
      !parseRadialDescriptor(descriptor, out)) return false;

  for (size_t i = 1; i < args.size(); ++i) {
    if (!parseStopItem(args[i], out)) return false;
  }
  return out.rawStops.size() >= 2;
}

bool parseConicGradientArgs(std::string_view body, GradientLayer& out) {
  const auto args = splitTopLevelCommas(body);
  if (args.size() < 2) return false;
  out.type = kGradSweep;
  out.hasCssAngle = true;
  if (!parseStopItem(args[0], out)) {
    auto header = args[0];
    if (!gradientInterpolation(header, out)) return false;
    auto descriptor = splitWhitespaceTopLevel(header);
    if (!descriptor.empty() && eqIgnoreCase(descriptor.front(), "from")) {
      if (descriptor.size() < 2 || !parseAngleDeg(descriptor[1], out.startAngle)) return false;
      descriptor.erase(descriptor.begin(), descriptor.begin() + 2);
    }
    if (!descriptor.empty()) {
      if (!eqIgnoreCase(descriptor.front(), "at")) return false;
      descriptor.erase(descriptor.begin());
      if (!parseGradientCenterTokens(descriptor, out.cxVal, out.cxUnit, out.cyVal, out.cyUnit))
        return false;
    }
  }
  for (size_t stop = 1; stop < args.size(); ++stop)
    if (!parseStopItem(args[stop], out)) return false;
  return out.rawStops.size() >= 2;
}

void toHsl(const float rgba[4], double out[4]) {
  const double r = rgba[0], g = rgba[1], b = rgba[2];
  const double low = std::min({r, g, b}), high = std::max({r, g, b});
  const double lightness = (low + high) / 2, chroma = high - low;
  out[0] = kAbsent;
  out[1] = 0;
  out[2] = lightness * rgba[3];
  out[3] = rgba[3];
  if (chroma == 0) return;
  double hue = high == r ? (g - b) / chroma :
      high == g ? 2 + (b - r) / chroma : 4 + (r - g) / chroma;
  if (hue < 0) hue += 6;
  out[0] = hue * 60;
  out[1] = chroma / (1 - std::abs(2 * lightness - 1)) * rgba[3];
}

void fixHueArc(HueArc arc, double& a, double& b) {
  if (std::isnan(a)) a = b;
  if (std::isnan(b)) b = a;
  if (std::isnan(a)) a = b = 0;
  const double delta = b - a;
  if ((arc == HueArc::Shorter && delta > 180) ||
      (arc == HueArc::Longer && delta > 0 && delta < 180) ||
      (arc == HueArc::Decreasing && delta > 0)) a += 360;
  if ((arc == HueArc::Shorter && delta < -180) ||
      (arc == HueArc::Longer && delta <= 0 && delta > -180) ||
      (arc == HueArc::Increasing && delta < 0)) b += 360;
}

void toOklab(const float rgba[4], bool polar, double out[4]) {
  const auto [lightness, a, b] = srgbToOklab(rgba);
  const double alpha = rgba[3];
  out[3] = alpha;
  if (polar) {
    const double chroma = std::hypot(a, b);
    double hue = std::atan2(b, a) * (180 / kPi);
    if (hue < 0) hue += 360;
    // https://www.w3.org/tr/css-color-4/#ok-lch
    out[0] = chroma > 0.000004 ? hue : kAbsent;
    out[1] = chroma * alpha;
    out[2] = lightness * alpha;
  } else {
    out[0] = lightness * alpha;
    out[1] = a * alpha;
    out[2] = b * alpha;
  }
}

void mixOklab(const double a[4], const double b[4], double f, float outRgba[4]) {
  double mix[4];
  for (int c = 0; c < 4; ++c) mix[c] = a[c] + (b[c] - a[c]) * f;
  const double alpha = mix[3];
  if (alpha == 0) {
    std::fill_n(outRgba, 4, 0.0f);
    return;
  }
  const auto rgb = oklabToSrgb(mix[0] / alpha, mix[1] / alpha, mix[2] / alpha);
  for (int c = 0; c < 3; ++c)
    outRgba[c] = static_cast<float>(std::round(rgb[c] * 25500.0) / 25500.0);
  outRgba[3] = static_cast<float>(std::round(alpha * 1000.0) / 1000.0);
}

void colorAtPremul(const std::vector<ResolvedStop>& stops, double t, float out[4]);

// SwiftUI draws two straight pieces between stops whose middle is much lighter mixed in linear light than
// in oklab, and the exact oklab curve between the rest. a piece never aims below the last lightness that
// shows, so a black end stays black for a moment (RAN, iOS 27.0: 40 pairs, translucent ones among them)
struct PerceptualSpan {
  std::array<double, 4> from, to;
  std::vector<ResolvedStop> pieces;

  PerceptualSpan(const std::array<double, 4>& a, const std::array<double, 4>& b) : from(a), to(b) {
    constexpr double kStraight = 0.1, kDarkest = 0.04;
    if (a[3] <= 0 || b[3] <= 0) return;
    const auto at = [&](double fraction) {
      ResolvedStop stop;
      stop.t = fraction;
      mixOklab(a.data(), b.data(), fraction, stop.rgba);
      return stop;
    };
    const double la = a[0] / a[3], lb = b[0] / b[3], alpha = a[3] + b[3];
    const auto low = at(0), high = at(1);
    double linear[3];
    for (int c = 0; c < 3; ++c)
      linear[c] = (linearFromSrgb(low.rgba[c]) * a[3] + linearFromSrgb(high.rgba[c]) * b[3]) / alpha;
    if (linearToOklab(linear[0], linear[1], linear[2])[0] - (a[0] + b[0]) / alpha <= kStraight) return;
    pieces.push_back(low);
    if (la < kDarkest) pieces.push_back(at((kDarkest - la) / (lb - la)));
    pieces.push_back(at(0.5));
    if (lb < kDarkest) pieces.push_back(at((la - kDarkest) / (la - lb)));
    pieces.push_back(high);
  }

  void color(double fraction, float out[4]) const {
    if (pieces.empty()) mixOklab(from.data(), to.data(), fraction, out);
    else colorAtPremul(pieces, fraction, out);
  }
};

std::vector<ResolvedStop> samplePerceptualStops(const std::vector<ResolvedStop>& stops) {
  ++perceptualRamps;
  constexpr int sampleCount = 256;
  std::vector<std::array<double, 4>> perceptual(stops.size());
  for (size_t i = 0; i < stops.size(); ++i) toOklab(stops[i].rgba, false, perceptual[i].data());

  std::vector<PerceptualSpan> spans;
  for (size_t i = 0; i + 1 < stops.size(); ++i) spans.emplace_back(perceptual[i], perceptual[i + 1]);

  std::vector<ResolvedStop> sampled;
  size_t before = 0;
  for (int index = 0; index < sampleCount; ++index) {
    const double position = (index + 0.5) / sampleCount;
    while (before + 1 < stops.size() && stops[before + 1].t <= position) ++before;
    ResolvedStop sample = stops[before];
    if (before + 1 < stops.size() && position > stops[before].t) {
      const double fraction = (position - stops[before].t) / (stops[before + 1].t - stops[before].t);
      spans[before].color(fraction, sample.rgba);
    }
    sample.t = position;
    const size_t size = sampled.size();
    // only the endpoints of an unchanged run affect the paint.
    if (size >= 2 &&
        std::equal(sample.rgba, sample.rgba + 4, sampled[size - 1].rgba) &&
        std::equal(sample.rgba, sample.rgba + 4, sampled[size - 2].rgba)) {
      sampled.back() = sample;
    } else {
      sampled.push_back(sample);
    }
  }
  return sampled;
}

void colorAtPremul(const std::vector<ResolvedStop>& stops, double t, float out[4]) {
  if (stops.empty()) return;
  if (t <= stops.front().t) {
    for (int c = 0; c < 4; ++c) out[c] = stops.front().rgba[c];
    return;
  }
  if (t >= stops.back().t) {
    for (int c = 0; c < 4; ++c) out[c] = stops.back().rgba[c];
    return;
  }
  size_t idx = 0;
  for (size_t i = 0; i + 1 < stops.size(); ++i) {
    if (stops[i + 1].t > t) {
      idx = i;
      break;
    }
  }
  double span = stops[idx + 1].t - stops[idx].t;
  double f = span > 0.0 ? (t - stops[idx].t) / span : 0.0;
  const float* lo = stops[idx].rgba;
  const float* hi = stops[idx + 1].rgba;
  double alpha = lo[3] + (hi[3] - lo[3]) * f;
  out[3] = static_cast<float>(alpha);
  for (int c = 0; c < 3; ++c) {
    out[c] = alpha == 0.0
                 ? 0.0f
                 : static_cast<float>(
                       (lo[c] * lo[3] + (hi[c] * hi[3] - lo[c] * lo[3]) * f) / alpha);
  }
}

void clipStops(std::vector<ResolvedStop>& stops, double end) {
  ResolvedStop first{}, last{};
  last.t = end;
  colorAtPremul(stops, 0, first.rgba);
  colorAtPremul(stops, end, last.rgba);
  std::erase_if(stops, [end](const ResolvedStop& stop) { return stop.t < 0 || stop.t > end; });
  if (stops.empty() || stops.front().t != 0) stops.insert(stops.begin(), first);
  if (stops.back().t != end) stops.push_back(last);
}

void repeatStops(std::vector<ResolvedStop>& stops, double end) {
  const double start = stops.front().t;
  const double period = stops.back().t - start;
  if (period == 0) {
    const auto color = stops.back();
    stops.assign(2, color);
    stops.front().t = 0;
    stops.back().t = end;
    return;
  }
  if (!std::isfinite(period)) {
    clipStops(stops, end);
    return;
  }
  const double cycles = std::ceil(end / period) + 2;
  if (cycles * stops.size() > 8192) {
    // bound the run of stops sent to the layer for very dense patterns.
    double rgba[4]{};
    for (size_t i = 1; i < stops.size(); ++i) {
      const auto& left = stops[i - 1];
      const auto& right = stops[i];
      const double weight = 0.5 * ((right.t - left.t) / period);
      for (int c = 0; c < 3; ++c)
        rgba[c] += weight * (left.rgba[c] * left.rgba[3] + right.rgba[c] * right.rgba[3]);
      rgba[3] += weight * (left.rgba[3] + right.rgba[3]);
    }
    ResolvedStop average{};
    average.rgba[3] = rgba[3];
    if (rgba[3] != 0) for (int c = 0; c < 3; ++c) average.rgba[c] = rgba[c] / rgba[3];
    stops.assign(2, average);
    stops.back().t = end;
    return;
  }
  std::vector<ResolvedStop> tiled;
  tiled.reserve(static_cast<size_t>(cycles) * stops.size());
  double phase = std::fmod(start, period);
  if (phase >= 0) phase -= period;
  for (size_t index = 0; index < static_cast<size_t>(cycles); ++index) {
    const double cycleStart = phase + index * period;
    for (auto stop : stops) {
      stop.t = cycleStart + (stop.t - start);
      tiled.push_back(stop);
    }
  }
  clipStops(tiled, end);
  stops = std::move(tiled);
}

void resolveStopPositions(const GradientLayer& layer, bool dark, std::vector<ResolvedStop>& out,
                          double length) {
  out.clear();
  size_t n = layer.rawStops.size();
  if (n == 0) return;

  out.resize(n);
  std::vector<bool> hasPos(n);
  for (size_t i = 0; i < n; ++i) {
    const auto& stop = layer.rawStops[i];
    const float* src = dark ? stop.dark : stop.light;
    for (int c = 0; c < 4; ++c) out[i].rgba[c] = src[c];
    out[i].t = stop.pos + stop.pxOffset / length;
    hasPos[i] = !std::isnan(stop.pos);
  }

  if (layer.caLinearStops) {
    float prevRgb[3]{0, 0, 0};
    bool hasPrev = false;
    for (size_t i = 0; i < n; ++i) {
      float* c = out[i].rgba;
      if (c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f && c[3] == 0.0f) {
        if (hasPrev) {
          c[0] = prevRgb[0];
          c[1] = prevRgb[1];
          c[2] = prevRgb[2];
        }
      } else {
        prevRgb[0] = c[0];
        prevRgb[1] = c[1];
        prevRgb[2] = c[2];
        hasPrev = true;
      }
    }
  }

  if (n == 1) {
    if (!hasPos[0]) out[0].t = 0.0;
    return;
  }

  // Fill endpoints & enforce monotonic CSS color-stop fixup.
  if (!hasPos[0]) {
    out[0].t = 0.0;
    hasPos[0] = true;
  }
  if (!hasPos[n - 1]) {
    out[n - 1].t = 1.0;
    hasPos[n - 1] = true;
  }
  double maxSoFar = out[0].t;
  for (size_t i = 1; i < n; ++i) {
    if (hasPos[i]) {
      if (out[i].t < maxSoFar) out[i].t = maxSoFar;
      maxSoFar = out[i].t;
    }
  }
  size_t i = 0;
  while (i < n) {
    if (hasPos[i]) {
      ++i;
      continue;
    }
    size_t prev = i - 1;
    size_t next = i + 1;
    while (next < n && !hasPos[next]) ++next;
    double step = (out[next].t - out[prev].t) / static_cast<double>(next - prev);
    for (size_t k = i; k < next; ++k) {
      out[k].t = out[prev].t + step * static_cast<double>(k - prev);
    }
    i = next;
  }
}

void interpolateStops(const GradientLayer& layer, std::vector<ResolvedStop>& out) {
  size_t n = out.size();
  const bool swiftPerceptual = layer.interpolation == kGradInterpSwiftUIPerceptual;
  if (swiftPerceptual) {
    out = samplePerceptualStops(out);
    n = out.size();
  }
  const bool polar = layer.hueArc != HueArc::None;
  const bool oklab = layer.interpolation == kGradInterpOklab || swiftPerceptual;
  if (polar || oklab || layer.hasHints) {
    std::vector<ResolvedStop> sub;
    sub.reserve(n);
    sub.push_back(out[0]);
    for (size_t k = 0; k + 1 < n;) {
      const auto& from = out[k++];
      const bool hasHint = layer.hasHints && layer.rawStops[k].hint;
      const auto& hint = out[k];
      if (hasHint) ++k;
      const auto& to = out[k];
      const double span = to.t - from.t;
      const double center = hasHint && span > 0 ? (hint.t - from.t) / span : 0.5;
      if (center <= 0 || center >= 1) {
        auto edge = center <= 0 ? to : from;
        edge.t = hint.t;
        sub.push_back(edge);
        sub.push_back(to);
        continue;
      }
      if (!polar && !oklab && center == 0.5) {
        sub.push_back(to);
        continue;
      }
      double a[4]{}, b[4]{};
      if (oklab) {
        toOklab(from.rgba, polar, a);
        toOklab(to.rgba, polar, b);
      } else if (polar) {
        toHsl(from.rgba, a);
        toHsl(to.rgba, b);
      } else {
        a[3] = from.rgba[3];
        b[3] = to.rgba[3];
        for (int c = 0; c < 3; ++c) {
          a[c] = from.rgba[c] * a[3];
          b[c] = to.rgba[c] * b[3];
        }
      }
      if (polar) fixHueArc(layer.hueArc, a[0], b[0]);
      auto makeAt = [&](double f) -> ResolvedStop {
        ResolvedStop s;
        if (swiftPerceptual) {
          mixOklab(a, b, f, s.rgba);
          return s;
        }
        double mix[4];
        for (int c = 0; c < 4; ++c) mix[c] = a[c] + (b[c] - a[c]) * f;
        const double alpha = mix[3];
        if (alpha > 0) {
          if (!oklab && !polar) {
            for (int c = 0; c < 3; ++c) s.rgba[c] = mix[c] / alpha;
          } else if (!oklab) hslToRgb(mix[0], mix[1] / alpha, mix[2] / alpha, s.rgba);
          else if (polar) {
            const double angle = mix[0] * (kPi / 180), chroma = mix[1] / alpha;
            oklabToSrgb(mix[2] / alpha, chroma * std::cos(angle), chroma * std::sin(angle), s.rgba);
          } else {
            oklabToSrgb(mix[0] / alpha, mix[1] / alpha, mix[2] / alpha, s.rgba);
          }
        }
        s.rgba[3] = alpha;
        return s;
      };
      auto split = [&](auto& self, double lo, double hi, const ResolvedStop& low, const ResolvedStop& high, int depth) -> void {
        ResolvedStop mid = makeAt((lo + hi) * 0.5);
        mid.t = (low.t + high.t) * 0.5;
        bool off = false;
        for (int c = 0; c < 3; ++c) {
          double diffByte = std::abs(mid.rgba[c] - (low.rgba[c] + high.rgba[c]) * 0.5) * 255.0;
          if (diffByte > 0.5) {
            off = true;
            break;
          }
        }
        if (!off && std::abs(mid.rgba[3] - (low.rgba[3] + high.rgba[3]) * 0.5) > 0.002) {
          off = true;
        }
        if (off && depth < 8) {
          self(self, lo, (lo + hi) * 0.5, low, mid, depth + 1);
          sub.push_back(mid);
          self(self, (lo + hi) * 0.5, hi, mid, high, depth + 1);
        }
      };
      double previousWeight = 0;
      auto previous = from;
      if (center != 0.5) {
        // sample both sides of the hint, with more stops on the longer side
        const bool later = center > 0.5;
        const double exponent = std::log(0.5) / std::log(center);
        for (int point = later ? -6 : -2; point <= (later ? 2 : 6); ++point) {
          const double fraction = center + point * (point < 0
              ? center / (later ? 13 : 3) : (1 - center) / (later ? 3 : 13));
          const double weight = std::pow(fraction, exponent);
          auto next = makeAt(weight);
          next.t = from.t + span * fraction;
          if (polar || oklab) split(split, previousWeight, weight, previous, next, 0);
          sub.push_back(next);
          previous = next;
          previousWeight = weight;
        }
      }
      if (polar || oklab) split(split, previousWeight, 1.0, previous, to, 0);
      sub.push_back(to);
    }
    out = std::move(sub);
  }
}

void resolveLayerStops(const GradientLayer& layer, bool dark, std::vector<ResolvedStop>& out,
                       double length = 1) {
  resolveStopPositions(layer, dark, out, length);
  if (out.size() < 2) return;

  // match after scheme and length resolution, before sweep rotation and tiling.
  if (layer.interpolation == kGradInterpSwiftUIPerceptual && !layer.hasHints &&
      layer.hueArc == HueArc::None && out.size() <= 16) {
    struct Ramp {
      std::vector<ResolvedStop> stops, colors;
    };
    static thread_local std::array<Ramp, 16> ramps;
    static thread_local size_t next = 0;
    const auto found = std::find_if(ramps.begin(), ramps.end(),
                                    [&](const Ramp& ramp) { return ramp.stops == out; });
    if (found != ramps.end()) {
      out = found->colors;
    } else {
      auto stops = out;
      interpolateStops(layer, out);
      if (out.size() <= 512) {
        ramps[next] = {std::move(stops), out};
        next = (next + 1) % ramps.size();
      }
    }
  } else {
    interpolateStops(layer, out);
  }

  if (layer.type == kGradSweep && layer.hasCssAngle) {
    if (layer.repeating) repeatStops(out, 1);
    else if (out.front().t != 0 || out.back().t != 1) clipStops(out, 1);
  }

  if (layer.type == kGradSweep && std::isfinite(layer.startAngle) && layer.startAngle != 0.0) {
    double turn = std::fmod(layer.startAngle / 360.0, 1.0);
    if (turn < 0.0) turn += 1.0;
    if (turn != 0.0) {
      ResolvedStop wrap;
      wrap.t = 0.0;
      colorAtPremul(out, 1.0 - turn, wrap.rgba);
      std::vector<ResolvedStop> rotated;
      rotated.reserve(out.size() + 2);
      rotated.push_back(wrap);
      for (const auto& s : out) {
        if (s.t > 1.0 - turn) {
          ResolvedStop copy = s;
          copy.t = s.t + turn - 1.0;
          rotated.push_back(copy);
        }
      }
      for (const auto& s : out) {
        if (s.t <= 1.0 - turn) {
          ResolvedStop copy = s;
          copy.t = s.t + turn;
          rotated.push_back(copy);
        }
      }
      wrap.t = 1.0;
      rotated.push_back(wrap);
      out = std::move(rotated);
    }
  }
}

bool parseRepeatWord(std::string_view w, int& out) {
  if (eqIgnoreCase(w, "repeat")) {
    out = kBgRepeatRepeat;
    return true;
  }
  if (eqIgnoreCase(w, "space")) {
    out = kBgRepeatSpace;
    return true;
  }
  if (eqIgnoreCase(w, "round")) {
    out = kBgRepeatRound;
    return true;
  }
  if (eqIgnoreCase(w, "no-repeat")) {
    out = kBgRepeatNoRepeat;
    return true;
  }
  return false;
}

bool parsePositionTokens(const std::vector<std::string_view>& toks, BgPositionEntry& out,
                         bool allowCalculation) {
  if (toks.empty() || toks.size() > 4) return false;
  out = BgPositionEntry{};

  auto pct = [](double v) -> BgLength { return {true, v, true}; };
  auto isH = [](std::string_view t) {
    return eqIgnoreCase(t, "left") || eqIgnoreCase(t, "right");
  };
  auto isV = [](std::string_view t) {
    return eqIgnoreCase(t, "top") || eqIgnoreCase(t, "bottom");
  };

  if (toks.size() == 1) {
    auto t = toks[0];
    if (eqIgnoreCase(t, "center")) {
      out.left = pct(50);
      out.top = pct(50);
      return true;
    }
    if (eqIgnoreCase(t, "left")) {
      out.left = pct(0);
      out.top = pct(50);
      return true;
    }
    if (eqIgnoreCase(t, "right")) {
      out.left = pct(100);
      out.top = pct(50);
      return true;
    }
    if (eqIgnoreCase(t, "top")) {
      out.left = pct(50);
      out.top = pct(0);
      return true;
    }
    if (eqIgnoreCase(t, "bottom")) {
      out.left = pct(50);
      out.top = pct(100);
      return true;
    }
    BgLength l{};
    if (!parsePositionLengthToken(t, l, true, allowCalculation)) return false;
    out.left = l;
    out.top = pct(50);
    return true;
  }

  if (toks.size() == 2) {
    auto t1 = toks[0];
    auto t2 = toks[1];
    BgLength l1{}, l2{};
    bool p1 = parsePositionLengthToken(t1, l1, true, allowCalculation);
    bool p2 = parsePositionLengthToken(t2, l2, true, allowCalculation);
    if (p1 && p2) {
      out.left = l1;
      out.top = l2;
      return true;
    }
    if (isV(t1) && (isH(t2) || eqIgnoreCase(t2, "center"))) {
      out.top = eqIgnoreCase(t1, "top") ? pct(0) : pct(100);
      out.left = eqIgnoreCase(t2, "left") ? pct(0) : eqIgnoreCase(t2, "right") ? pct(100) : pct(50);
      return true;
    }
    if ((isH(t1) || eqIgnoreCase(t1, "center") || p1) &&
        (isV(t2) || eqIgnoreCase(t2, "center") || p2)) {
      if (p1 && !isV(t2) && !eqIgnoreCase(t2, "center")) return false;
      if (isH(t1)) out.left = eqIgnoreCase(t1, "left") ? pct(0) : pct(100);
      else if (eqIgnoreCase(t1, "center")) out.left = pct(50);
      else out.left = l1;

      if (isV(t2)) out.top = eqIgnoreCase(t2, "top") ? pct(0) : pct(100);
      else if (eqIgnoreCase(t2, "center")) out.top = pct(50);
      else out.top = l2;
      return true;
    }
    if (eqIgnoreCase(t1, "center") && isH(t2)) {
      out.left = eqIgnoreCase(t2, "left") ? pct(0) : pct(100);
      out.top = pct(50);
      return true;
    }
    return false;
  }

  // 3 or 4 tokens
  size_t i = 0;
  bool hasX = false, hasY = false;
  while (i < toks.size()) {
    auto kw = toks[i++];
    if (eqIgnoreCase(kw, "center")) {
      const bool horizontalEdgeFollows = i < toks.size() && isH(toks[i]);
      if (!hasX && !horizontalEdgeFollows) {
        out.left = pct(50);
        hasX = true;
      } else if (!hasY) {
        out.top = pct(50);
        hasY = true;
      } else {
        return false;
      }
      continue;
    }
    if (!isH(kw) && !isV(kw)) return false;
    BgLength off = pct(0);
    if (i < toks.size()) {
      BgLength maybe{};
      if (parsePositionLengthToken(toks[i], maybe, true, allowCalculation)) {
        off = maybe;
        ++i;
      }
    }
    if (eqIgnoreCase(kw, "left")) {
      if (hasX) return false;
      out.left = off;
      hasX = true;
    } else if (eqIgnoreCase(kw, "right")) {
      if (hasX) return false;
      out.right = off;
      hasX = true;
    } else if (eqIgnoreCase(kw, "top")) {
      if (hasY) return false;
      out.top = off;
      hasY = true;
    } else if (eqIgnoreCase(kw, "bottom")) {
      if (hasY) return false;
      out.bottom = off;
      hasY = true;
    }
  }
  return hasX && hasY;
}

double resolveBgLength(const BgLength& l, double area) {
  if (!l.isPct) return l.value;
  const double percent = area < 0 && !std::isnan(l.negativeBasisPct)
      ? l.negativeBasisPct : l.value;
  return (percent / 100.0) * area + l.pxOffset;
}

struct AxisTilePlan {
  double first = 0.0;
  int count = 0;
  double step = 0.0;
};

AxisTilePlan planBgAxis(
    double at,
    double tile,
    double paintDim,
    double posDim,
    double posAt,
    int repeatKind) {
  if (repeatKind == kBgRepeatNoRepeat) {
    return {at, 1, tile};
  }
  double origin = at;
  double step = tile;
  if (repeatKind == kBgRepeatSpace) {
    double fit = std::floor(posDim / tile);
    if (fit <= 1.0) {
      return {at, 1, tile};
    }
    origin = posAt;
    step += (posDim - fit * tile) / (fit - 1.0);
  }
  double first = std::fmod(origin, step);
  if (first > 0) first -= step;
  const double count = std::ceil((paintDim - first) / step);
  if (!(count >= 1 && count <= std::numeric_limits<int>::max())) return {};
  return {first, static_cast<int>(count), step};
}

}  // namespace

void ensureGradientCapacity(size_t capacity) {
  if (capacity > g_records.size()) g_records.resize(capacity);
}

void retireGradientSlot(int slot) {
  if (slot >= 0 && slot < static_cast<int>(g_records.size())) {
    if (recordForRead(slot).fixedAttachment) std::erase(g_fixedSlots, slot);
    g_records.reset(slot);
  }
}

namespace {

// a layer's float64s: the header, then each stop, then its mesh coordinates
constexpr int kLayerHeader = 38;
constexpr int kStopWidth = 10;

void appendCssLayers(std::vector<GradientLayer>& layers, std::string_view css, bool caGradients) {
  for (auto part : splitTopLevelCommas(css)) {
    if (part.empty() || part.back() != ')') continue;
    size_t paren = part.find('(');
    if (paren == std::string_view::npos) continue;
    std::string_view fn = trimSv(part.substr(0, paren));
    std::string_view body = part.substr(paren + 1, part.size() - paren - 2);
    GradientLayer layer;
    const bool repeating = startsWithIgnoreCase(fn, "repeating-");
    if (repeating) fn.remove_prefix(10);
    if (eqIgnoreCase(fn, "linear-gradient") && parseLinearGradientArgs(body, layer)) {
      if (caGradients && layer.interpolation == kGradInterpDefault) {
        layer.interpolation = kGradInterpUnpremultiplied;
        layer.caLinearStops = true;
      }
    } else if (!(eqIgnoreCase(fn, "radial-gradient") && parseRadialGradientArgs(body, layer)) &&
               !(eqIgnoreCase(fn, "conic-gradient") && parseConicGradientArgs(body, layer))) {
      continue;
    }
    if (layer.rawStops.back().hint) continue;
    layer.hasHints = std::any_of(layer.rawStops.begin(), layer.rawStops.end(),
        [](const GradientStop& stop) { return stop.hint; });
    layer.repeating = repeating;
    layer.tileStops = repeating || std::any_of(layer.rawStops.begin(), layer.rawStops.end(),
        [&](const GradientStop& stop) {
          return stop.pxOffset != 0 || (layer.type == kGradRadial && (stop.pos < 0 || stop.pos > 1));
        });
    layers.push_back(std::move(layer));
  }
}

// [0]=type, [1]=interp, [2]=startX, [3]=startY, [4]=endX, [5]=endY,
// [6]=hasCssAngle, [7]=cssAngle, [8]=cssCorner, [9]=hasCenter, [10]=centerX, [11]=centerY,
// [12]=shape, [13]=sizeKeyword, [14]=cxVal, [15]=cxUnit, [16]=cyVal, [17]=cyUnit,
// [18]=hasRxRy, [19]=rxVal, [20]=rxUnit, [21]=ryVal, [22]=ryUnit,
// [23]=startAngle, [24]=unitAngles,
// [25]=meshRows, [26]=meshCols, [27]=meshSmoothsColors,
// [28]=meshHasBg, [29..32]=bgLightRgba, [33..36]=bgDarkRgba, [37]=caLinearStops
GradientLayer layerFromNumbers(const double* in, int stops, int meshCoords) {
  GradientLayer layer;
  layer.type = static_cast<int>(in[0]);
  layer.interpolation = static_cast<int>(in[1]);
  layer.startX = in[2];
  layer.startY = in[3];
  layer.endX = in[4];
  layer.endY = in[5];
  layer.hasCssAngle = in[6] != 0.0;
  layer.cssAngle = in[7];
  layer.cssCorner = static_cast<int>(in[8]);
  layer.hasCenter = in[9] != 0.0;
  layer.centerX = in[10];
  layer.centerY = in[11];
  layer.shape = static_cast<int>(in[12]);
  layer.sizeKeyword = static_cast<int>(in[13]);
  layer.cxVal = in[14];
  layer.cxUnit = static_cast<int>(in[15]);
  layer.cyVal = in[16];
  layer.cyUnit = static_cast<int>(in[17]);
  layer.hasRxRy = in[18] != 0.0;
  layer.rxVal = in[19];
  layer.rxUnit = static_cast<int>(in[20]);
  layer.ryVal = in[21];
  layer.ryUnit = static_cast<int>(in[22]);
  layer.startAngle = in[23];
  layer.unitAngles = in[24] != 0.0;
  layer.meshRows = static_cast<int>(in[25]);
  layer.meshColumns = static_cast<int>(in[26]);
  layer.meshSmoothsColors = in[27] != 0.0;
  layer.meshHasBg = in[28] != 0.0;
  for (int i = 0; i < 4; ++i) {
    layer.meshBgLight[i] = static_cast<float>(in[29 + i]);
    layer.meshBgDark[i] = static_cast<float>(in[33 + i]);
  }
  layer.caLinearStops = in[37] != 0.0;
  const double* stop = in + kLayerHeader;
  for (int i = 0; i < stops; ++i, stop += kStopWidth) {
    GradientStop s;
    s.pos = stop[0] != 0.0 ? stop[1] : kAbsent;
    for (int c = 0; c < 4; ++c) {
      s.light[c] = static_cast<float>(stop[2 + c]);
      s.dark[c] = static_cast<float>(stop[6 + c]);
    }
    layer.rawStops.push_back(s);
  }
  layer.meshPoints.assign(stop, stop + meshCoords);
  return layer;
}

std::vector<BgSizeEntry> parseBgSizeCss(std::string_view css) {
  std::vector<BgSizeEntry> parsed;
  if (css.empty()) return parsed;
  for (auto l : splitTopLevelCommas(css)) {
    if (l.empty()) return {};
    if (eqIgnoreCase(l, "cover") || eqIgnoreCase(l, "contain")) {
      parsed.push_back({eqIgnoreCase(l, "cover") ? kBgSizeCover : kBgSizeContain});
      continue;
    }
    auto toks = splitWhitespaceTopLevel(l);
    if (toks.empty() || toks.size() > 2) return {};
    BgLength x{}, y{false, 0, false};
    if (!parseSizeLengthToken(toks[0], x)) return {};
    if (toks.size() == 2 && !parseSizeLengthToken(toks[1], y)) return {};
    parsed.push_back({kBgSizeLength, x, y});
  }
  return parsed;
}

std::vector<BgPositionEntry> parseBgPositionCss(std::string_view css) {
  std::vector<BgPositionEntry> parsed;
  if (css.empty()) return parsed;
  for (auto l : splitTopLevelCommas(css)) {
    BgPositionEntry entry{};
    if (!parsePositionTokens(splitWhitespaceTopLevel(l), entry, true)) return {};
    parsed.push_back(entry);
  }
  return parsed;
}

std::vector<BgRepeatEntry> parseBgRepeatCss(std::string_view css) {
  std::vector<BgRepeatEntry> parsed;
  if (css.empty()) return parsed;
  for (auto l : splitTopLevelCommas(css)) {
    auto toks = splitWhitespaceTopLevel(l);
    if (toks.size() == 1) {
      if (eqIgnoreCase(toks[0], "repeat-x")) {
        parsed.push_back({kBgRepeatRepeat, kBgRepeatNoRepeat});
        continue;
      }
      if (eqIgnoreCase(toks[0], "repeat-y")) {
        parsed.push_back({kBgRepeatNoRepeat, kBgRepeatRepeat});
        continue;
      }
      int r = kBgRepeatRepeat;
      if (!parseRepeatWord(toks[0], r)) return {};
      parsed.push_back({r, r});
    } else if (toks.size() == 2) {
      int rx = 0, ry = 0;
      if (!parseRepeatWord(toks[0], rx) || !parseRepeatWord(toks[1], ry)) return {};
      parsed.push_back({rx, ry});
    } else {
      return {};
    }
  }
  return parsed;
}

// the byte length of the javascript white space (String.prototype.trim, \s)
// starting at `at`, or 0
size_t jsSpace(std::string_view s, size_t at) {
  const auto byte = [&](size_t offset) {
    return at + offset < s.size() ? static_cast<unsigned char>(s[at + offset]) : 0;
  };
  const unsigned char c = byte(0);
  if (c == ' ' || (c >= 0x09 && c <= 0x0d)) return 1;
  if (c == 0xc2 && byte(1) == 0xa0) return 2;
  const unsigned char b = byte(1), d = byte(2);
  if ((c == 0xe1 && b == 0x9a && d == 0x80) || (c == 0xe2 && b == 0x81 && d == 0x9f) ||
      (c == 0xe3 && b == 0x80 && d == 0x80) || (c == 0xef && b == 0xbb && d == 0xbf) ||
      (c == 0xe2 && b == 0x80 && ((d >= 0x80 && d <= 0x8a) || d == 0xa8 || d == 0xa9 || d == 0xaf)))
    return 3;
  return 0;
}

std::string_view jsTrim(std::string_view s) {
  for (size_t space; !s.empty() && (space = jsSpace(s, 0));) s.remove_prefix(space);
  while (!s.empty()) {
    size_t space = 0;
    for (size_t width = 1; width <= 3 && width <= s.size() && !space; ++width)
      if (jsSpace(s, s.size() - width) == width) space = width;
    if (!space) break;
    s.remove_suffix(space);
  }
  return s;
}

bool endsWith(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

// javascript's Number(string)
double jsNumber(std::string_view s) {
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  s = jsTrim(s);
  if (s.empty()) return 0;
  if (s.size() > 2 && s[0] == '0') {
    const char prefix = static_cast<char>(std::tolower(static_cast<unsigned char>(s[1])));
    const int radix = prefix == 'x' ? 16 : prefix == 'o' ? 8 : prefix == 'b' ? 2 : 0;
    if (radix) {
      double value = 0;
      for (char c : s.substr(2)) {
        const int digit = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
                          : std::isxdigit(static_cast<unsigned char>(c))
                              ? std::tolower(static_cast<unsigned char>(c)) - 'a' + 10
                              : 99;
        if (digit >= radix) return kNaN;
        value = value * radix + digit;
      }
      return value;
    }
  }
  size_t at = s[0] == '+' || s[0] == '-' ? 1 : 0;
  if (s.substr(at) == "Infinity")
    return s[0] == '-' ? -std::numeric_limits<double>::infinity()
                       : std::numeric_limits<double>::infinity();
  const auto digits = [&] {
    const size_t start = at;
    while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) ++at;
    return at - start;
  };
  size_t mantissa = digits();
  if (at < s.size() && s[at] == '.') {
    ++at;
    mantissa += digits();
  }
  if (!mantissa) return kNaN;
  if (at < s.size() && (s[at] == 'e' || s[at] == 'E')) {
    ++at;
    if (at < s.size() && (s[at] == '+' || s[at] == '-')) ++at;
    if (!digits()) return kNaN;
  }
  if (at != s.size()) return kNaN;
  const std::string copy(s);
  return std::strtod(copy.c_str(), nullptr);
}

// javascript's value >>> 0
uint32_t jsUint32(double value) {
  if (!std::isfinite(value)) return 0;
  double wrapped = std::fmod(std::trunc(value), 4294967296.0);
  if (wrapped < 0) wrapped += 4294967296.0;
  return static_cast<uint32_t>(wrapped);
}

// a value read as a style colour in each scheme (parse-color.ts
// parseStyleColorRgba); an object's reading arrives with it
void styleColor(const StyleValue& value, double* light, double* dark) {
  double rgba[4]{};
  if (value.kind == StyleValue::kNumber) {
    const uint32_t argb = jsUint32(value.number);
    rgba[0] = ((argb >> 16) & 0xff) / 255.0;
    rgba[1] = ((argb >> 8) & 0xff) / 255.0;
    rgba[2] = (argb & 0xff) / 255.0;
    rgba[3] = ((argb >> 24) & 0xff) / 255.0;
  } else if (value.kind == StyleValue::kString) {
    float parsed[4];
    if (parseStyleColor(value.text, parsed))
      for (int c = 0; c < 4; ++c) rgba[c] = parsed[c];
  } else if (value.kind >= StyleValue::kArray) {
    std::copy(value.color, value.color + 4, light);
    std::copy(value.color + 4, value.color + 8, dark);
    return;
  }
  std::copy(rgba, rgba + 4, light);
  std::copy(rgba, rgba + 4, dark);
}

bool colorSchemes(const StyleValue& value, double* light, double* dark) {
  if (value.nullish()) {
    std::fill(light, light + 4, 0.0);
    std::fill(dark, dark + 4, 0.0);
    return false;
  }
  styleColor(value, light, dark);
  return true;
}

struct LengthPct {
  double v;
  bool fraction;
};

LengthPct cssLengthPct(const StyleValue& value, LengthPct fallback) {
  if (value.finite()) return {value.number, true};
  if (value.record()) {
    const StyleValue& v = value.get(field("v"));
    if (v.finite()) return {v.number, !value.get(field("unit")).is("px")};
  }
  if (value.kind == StyleValue::kString) {
    const std::string_view trimmed = jsTrim(value.text);
    if (endsWith(trimmed, "%")) {
      const double n = jsNumber(trimmed.substr(0, trimmed.size() - 1));
      if (std::isfinite(n)) return {n / 100, true};
    } else if (endsWith(trimmed, "px")) {
      const double n = jsNumber(trimmed.substr(0, trimmed.size() - 2));
      if (std::isfinite(n)) return {n, false};
    } else if (trimmed == "0") {
      return {0, false};
    }
  }
  return fallback;
}

// a stop position, NaN when it has none
double stopPosition(const StyleValue& value) {
  constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
  if (value.finite()) return value.number;
  if (value.kind == StyleValue::kString) {
    const std::string_view trimmed = jsTrim(value.text);
    if (!endsWith(trimmed, "%")) return kNone;
    const double percentage = jsNumber(trimmed.substr(0, trimmed.size() - 1));
    return std::isfinite(percentage) ? percentage / 100 : kNone;
  }
  const StyleValue& number = value.get(field("value"));
  const StyleValue& unit = value.get(field("unit"));
  if (number.finite() && (unit.is("%") || unit.is("percent"))) return number.number / 100;
  return kNone;
}

int radialKeyword(const StyleValue& value) {
  if (value.kind == StyleValue::kArray && value.items.size() == 1 && !value.items[0].nullish())
    return radialKeyword(value.items[0]);
  if (value.is("closest-side")) return kRadialClosestSide;
  if (value.is("closest-corner")) return kRadialClosestCorner;
  if (value.is("farthest-side")) return kRadialFarthestSide;
  if (value.is("farthest-corner")) return kRadialFarthestCorner;
  return kRadialSizeNone;
}

struct LinearDirection {
  double sx = 0.5, sy = 0, ex = 0.5, ey = 1;
  bool hasAngle = true;
  double angle = 180;
  int corner = kGradCornerNone;
};

LinearDirection angleDirection(double angle) {
  const double rad = (angle * kPi) / 180;
  const double dx = std::sin(rad);
  const double dy = -std::cos(rad);
  return {0.5 - dx * 0.5, 0.5 - dy * 0.5, 0.5 + dx * 0.5, 0.5 + dy * 0.5, true, angle};
}

std::string asciiLower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool keywordDirection(std::string_view value, LinearDirection& out) {
  const std::string keyword = asciiLower(jsTrim(value));
  const std::string full = keyword.rfind("to ", 0) == 0 ? keyword : "to " + keyword;
  GradientLayer points;
  if (full.size() > kStyleTextCapacity || !parseDirectionKeyword(full, points)) return false;
  out = {points.startX, points.startY,       points.endX,      points.endY,
         points.hasCssAngle, points.cssAngle, points.cssCorner};
  return true;
}

// react native's direction record (processBackgroundImage) to points
LinearDirection recordDirection(const StyleValue& direction) {
  const StyleValue& type = direction.get(field("type"));
  const StyleValue& value = direction.get(field("value"));
  LinearDirection out;
  if (type.is("angle") && value.finite()) return angleDirection(value.number);
  if (type.is("keyword") && value.kind == StyleValue::kString && keywordDirection(value.text, out))
    return out;
  if (type.is("points") && value.record()) {
    const StyleValue& start = value.get(field("start"));
    const StyleValue& end = value.get(field("end"));
    const StyleValue& sx = start.get(field("x"));
    const StyleValue& sy = start.get(field("y"));
    const StyleValue& ex = end.get(field("x"));
    const StyleValue& ey = end.get(field("y"));
    return {sx.isNumber() ? sx.number : 0.5, sy.isNumber() ? sy.number : 0,
            ex.isNumber() ? ex.number : 0.5, ey.isNumber() ? ey.number : 1,
            false,                           0};
  }
  return {};
}

// react native's direction string, as processBackgroundImage reads it; false
// for one it rejects, which drops the gradient
bool stringDirection(std::string_view direction, LinearDirection& out) {
  const std::string value = asciiLower(direction);
  const size_t unit = value.find_first_of("abcdefghijklmnopqrstuvwxyz");
  if (unit != std::string::npos && unit > 0) {
    std::string_view number = std::string_view(value).substr(0, unit);
    const std::string_view suffix = std::string_view(value).substr(unit);
    if (number[0] == '+' || number[0] == '-') number.remove_prefix(1);
    const size_t dot = number.find('.');
    const auto digits = [](std::string_view s) {
      return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
    };
    const bool numeric = !number.empty() && number.back() != '.' && digits(number.substr(0, dot)) &&
                         (dot == std::string_view::npos || digits(number.substr(dot + 1)));
    if (numeric && (suffix == "deg" || suffix == "grad" || suffix == "rad" || suffix == "turn")) {
      const double n = std::strtod(value.c_str(), nullptr);
      const double degrees = suffix == "deg"    ? n
                             : suffix == "grad" ? n * 0.9
                             : suffix == "rad"  ? (n * 180) / kPi
                                                : n * 360;
      out = std::isfinite(degrees) ? angleDirection(degrees) : LinearDirection{};
      return true;
    }
  }
  std::string keyword;
  for (size_t at = 0; at < value.size();) {
    size_t run = 0;
    for (size_t space; (space = jsSpace(value, at + run));) run += space;
    if (run) {
      keyword += ' ';
      at += run;
    } else {
      keyword += value[at++];
    }
  }
  keyword = std::string(jsTrim(keyword));
  if (keyword == "to top" || keyword == "to right" || keyword == "to bottom" ||
      keyword == "to left") {
    out = angleDirection(keyword == "to top"     ? 0
                         : keyword == "to right" ? 90
                         : keyword == "to bottom" ? 180
                                                  : 270);
    return true;
  }
  const char* corner = keyword == "to top right" || keyword == "to right top"         ? "to top right"
                       : keyword == "to bottom right" || keyword == "to right bottom" ? "to bottom right"
                       : keyword == "to top left" || keyword == "to left top"         ? "to top left"
                       : keyword == "to bottom left" || keyword == "to left bottom"   ? "to bottom left"
                                                                                      : nullptr;
  if (!corner) return false;
  if (!keywordDirection(corner, out)) out = {};
  return true;
}

// a layer's float64s (layerFromNumbers) from its stops' colours and positions
GradientLayer layerFrom(const double* header, const std::vector<const StyleValue*>& colors,
                        const std::vector<double>& positions, const std::vector<double>& mesh) {
  std::vector<double> numbers(kLayerHeader + colors.size() * kStopWidth + mesh.size());
  std::copy(header, header + kLayerHeader, numbers.begin());
  for (size_t i = 0; i < colors.size(); ++i) {
    double* stop = numbers.data() + kLayerHeader + i * kStopWidth;
    const bool hasPos = i < positions.size() && std::isfinite(positions[i]);
    stop[0] = hasPos ? 1 : 0;
    stop[1] = hasPos ? positions[i] : 0;
    colorSchemes(*colors[i], stop + 2, stop + 6);
  }
  std::copy(mesh.begin(), mesh.end(), numbers.begin() + kLayerHeader + colors.size() * kStopWidth);
  return layerFromNumbers(numbers.data(), static_cast<int>(colors.size()),
                          static_cast<int>(mesh.size()));
}

void writeCenter(double* in, LengthPct cx, LengthPct cy) {
  in[14] = cx.v;
  in[15] = cx.fraction ? 1 : 0;
  in[16] = cy.v;
  in[17] = cy.fraction ? 1 : 0;
}

void writeRadii(double* in, LengthPct rx, LengthPct ry) {
  in[18] = 1;
  in[19] = rx.v;
  in[20] = rx.fraction ? 1 : 0;
  in[21] = ry.v;
  in[22] = ry.fraction ? 1 : 0;
}

// one authored layer object: react native's processed linear-gradient and
// radial-gradient, or the engine's linear, radial, sweep and mesh gradients
bool appendLayer(GradientSlotRecord& rec, const StyleValue& item, bool caGradients) {
  double in[kLayerHeader]{};
  std::vector<const StyleValue*> colors;
  std::vector<double> positions;
  const StyleValue& type = item.get(field("type"));
  const StyleValue& colorStops = item.get(field("colorStops"));

  const auto setBounds = [&](GradientLayer& layer) {
    const auto& bounds = item.get(field("bounds"));
    layer.symbolBounds = bounds.is("symbol");
    layer.parentBounds = bounds.is("parent");
    if (bounds.kind != StyleValue::kArray || bounds.items.size() != 4) return;
    for (const auto& v : bounds.items) if (!v.finite()) return;
    for (int i = 0; i < 4; ++i) layer.bounds[i] = bounds.items[i].number;
  };
  if (type.is("mesh")) {
    const StyleValue& rowsValue = item.get(field("rows"));
    const StyleValue& columnsValue = item.get(field("columns"));
    const double rows = rowsValue.isNumber() && rowsValue.number > 0 ? std::floor(rowsValue.number) : 0;
    const double columns =
        columnsValue.isNumber() && columnsValue.number > 0 ? std::floor(columnsValue.number) : 0;
    const StyleValue& meshColors = item.get(field("colors"));
    if (meshColors.kind != StyleValue::kArray || rows < 2 || columns < 2) return false;
    in[0] = kGradMesh;
    in[25] = rows;
    in[26] = columns;
    in[27] = item.get(field("smoothsColors")).kind == StyleValue::kFalse ? 0 : 1;
    const StyleValue& background = item.get(field("background"));
    if (!background.nullish()) in[28] = colorSchemes(background, in + 29, in + 33) ? 1 : 0;
    std::vector<double> mesh;
    const StyleValue& meshPoints = item.get(field("points"));
    if (meshPoints.kind == StyleValue::kArray) {
      const auto& first = meshPoints.at(0);
      const bool bezier = first.kind == StyleValue::kArray && first.items.size() == 10;
      for (const StyleValue& point : meshPoints.items) {
        if (bezier) {
          if (point.kind != StyleValue::kArray || point.items.size() != 10) return false;
          for (const StyleValue& coordinate : point.items) {
            if (!coordinate.isNumber() || !std::isfinite(coordinate.number)) return false;
            mesh.push_back(coordinate.number);
          }
          continue;
        }
        const StyleValue& x = point.record() ? point.get(field("x")) : point.at(0);
        const StyleValue& y = point.record() ? point.get(field("y")) : point.at(1);
        if (x.isNumber() && y.isNumber()) {
          mesh.push_back(x.number);
          mesh.push_back(y.number);
        }
      }
    }
    for (const StyleValue& color : meshColors.items) colors.push_back(&color);
    rec.layers.push_back(layerFrom(in, colors, positions, mesh));
    setBounds(rec.layers.back());
    rec.layers.back().meshPerceptual = item.get(field("interpolation")).is("oklab");
    return true;
  }

  if (type.is("linear-gradient") && colorStops.kind == StyleValue::kArray) {
    if (colorStops.items.size() < 2) return false;
    const StyleValue& direction = item.get(field("direction"));
    LinearDirection points;
    if (direction.kind == StyleValue::kString) {
      if (!stringDirection(direction.text, points)) return false;
    } else if (direction.kind == StyleValue::kNull) {
      return false;
    } else {
      points = recordDirection(direction);
    }
    in[0] = kGradLinear;
    in[1] = caGradients ? kGradInterpUnpremultiplied : kGradInterpDefault;
    in[2] = points.sx;
    in[3] = points.sy;
    in[4] = points.ex;
    in[5] = points.ey;
    in[6] = points.hasAngle ? 1 : 0;
    in[7] = points.angle;
    in[8] = points.corner;
    in[37] = caGradients ? 1 : 0;
    for (const StyleValue& stop : colorStops.items) {
      if (!stop.record()) return false;
      const StyleValue& list = stop.get(field("positions"));
      const StyleValue& position = stop.get(field("position"));
      const StyleValue& first = position.nullish() ? list.at(0) : position;
      const StyleValue& second = position.nullish() ? list.at(1) : StyleValue::undefinedValue();
      colors.push_back(&stop.get(field("color")));
      positions.push_back(stopPosition(first));
      if (second.kind != StyleValue::kUndefined) {
        colors.push_back(&stop.get(field("color")));
        positions.push_back(stopPosition(second));
      }
    }
    rec.layers.push_back(layerFrom(in, colors, positions, {}));
    return true;
  }

  if (type.is("radial-gradient") && colorStops.kind == StyleValue::kArray) {
    if (colorStops.items.size() < 2) return false;
    in[0] = kGradRadial;
    in[12] = item.get(field("shape")).is("circle") ? 0 : 1;
    const StyleValue& size = item.get(field("size"));
    StyleValue farthestCorner;
    farthestCorner.kind = StyleValue::kString;
    farthestCorner.text = "farthest-corner";
    const int keyword = radialKeyword(size.nullish() ? farthestCorner : size);
    in[13] = keyword ? keyword : kRadialFarthestCorner;
    const StyleValue& position = item.get(field("position"));
    LengthPct cx{0.5, true};
    LengthPct cy{0.5, true};
    const StyleValue& left = position.get(field("left"));
    const StyleValue& right = position.get(field("right"));
    const StyleValue& top = position.get(field("top"));
    const StyleValue& bottom = position.get(field("bottom"));
    if (!left.nullish()) {
      cx = cssLengthPct(left, cx);
    } else if (!right.nullish()) {
      const LengthPct r = cssLengthPct(right, cx);
      if (r.fraction) cx = {1 - r.v, true};
    }
    if (!top.nullish()) {
      cy = cssLengthPct(top, cy);
    } else if (!bottom.nullish()) {
      const LengthPct b = cssLengthPct(bottom, cy);
      if (b.fraction) cy = {1 - b.v, true};
    }
    writeCenter(in, cx, cy);
    if (size.record()) {
      writeRadii(in, cssLengthPct(size.get(field("x")), {0, true}),
                 cssLengthPct(size.get(field("y")), {0, true}));
      in[13] = 0;
    }
    for (const StyleValue& stop : colorStops.items) {
      if (!stop.record()) return false;
      colors.push_back(&stop.get(field("color")));
      const StyleValue& position = stop.get(field("position"));
      positions.push_back(
          stopPosition(position.nullish() ? stop.get(field("positions")).at(0) : position));
    }
    rec.layers.push_back(layerFrom(in, colors, positions, {}));
    return true;
  }

  const StyleValue& stopColors = item.get(field("colors"));
  if (stopColors.kind != StyleValue::kArray || stopColors.items.size() < 2) return false;
  const StyleValue& locations = item.get(field("locations"));
  for (size_t i = 0; i < stopColors.items.size(); ++i) {
    colors.push_back(&stopColors.items[i]);
    const StyleValue& location = locations.at(i);
    positions.push_back(location.finite() ? location.number
                                          : std::numeric_limits<double>::quiet_NaN());
  }
  const StyleValue& interpolation = item.get(field("interpolation"));
  in[1] = interpolation.is("swiftui-perceptual") ? kGradInterpSwiftUIPerceptual
          : interpolation.is("oklab")            ? kGradInterpOklab
          : interpolation.is("generic-rgb")      ? kGradInterpGenericRGB
          : interpolation.is("unpremultiplied") ? kGradInterpUnpremultiplied
                                                : kGradInterpDefault;
  const StyleValue& center = item.get(field("center"));
  const auto centerAxis = [&](const char* key, const char* axis) {
    const StyleValue& own = item.get(field(key));
    return cssLengthPct(own.nullish() ? center.get(field(axis)) : own, {0.5, true});
  };

  if (type.is("radial")) {
    in[0] = kGradRadial;
    in[12] = item.get(field("shape")).is("circle") ? 0 : 1;
    const StyleValue& sizeKeyword = item.get(field("sizeKeyword"));
    const int keyword = sizeKeyword.kind == StyleValue::kString ? radialKeyword(sizeKeyword) : 0;
    in[13] = keyword ? keyword : kRadialFarthestCorner;
    writeCenter(in, centerAxis("cx", "x"), centerAxis("cy", "y"));
    const StyleValue& rxValue = item.get(field("rxValue"));
    const StyleValue& ryValue = item.get(field("ryValue"));
    const StyleValue& radius = item.get(field("radius"));
    const StyleValue& rx = item.get(field("rx"));
    const StyleValue& ry = item.get(field("ry"));
    if (!rxValue.nullish() && !ryValue.nullish()) {
      writeRadii(in, cssLengthPct(rxValue, {0, true}), cssLengthPct(ryValue, {0, true}));
    } else if (radius.finite()) {
      writeRadii(in, {radius.number, true}, {radius.number, true});
    } else if (rx.isNumber() && ry.isNumber()) {
      writeRadii(in, {rx.number, true}, {ry.number, true});
    }
  } else if (type.is("sweep")) {
    in[0] = kGradSweep;
    writeCenter(in, centerAxis("cx", "x"), centerAxis("cy", "y"));
    const StyleValue& startAngle = item.get(field("startAngle"));
    in[23] = startAngle.finite() ? startAngle.number : 0;
    in[24] = item.get(field("unitAngles")).truthy() ? 1 : 0;
  } else {
    in[0] = kGradLinear;
    const StyleValue& start = item.get(field("start"));
    const StyleValue& end = item.get(field("end"));
    const StyleValue& sx = start.get(field("x"));
    const StyleValue& sy = start.get(field("y"));
    const StyleValue& ex = end.get(field("x"));
    const StyleValue& ey = end.get(field("y"));
    in[2] = sx.isNumber() ? sx.number : 0.5;
    in[3] = sy.isNumber() ? sy.number : 0;
    in[4] = ex.isNumber() ? ex.number : 0.5;
    in[5] = ey.isNumber() ? ey.number : 1;
    const StyleValue& cssAngle = item.get(field("cssAngle"));
    if (cssAngle.finite()) {
      in[6] = 1;
      in[7] = cssAngle.number;
    }
    const StyleValue& cssCorner = item.get(field("cssCorner"));
    if (cssCorner.is("top-left") || cssCorner.is("top left")) in[8] = kGradCornerTopLeft;
    if (cssCorner.is("top-right") || cssCorner.is("top right")) in[8] = kGradCornerTopRight;
    if (cssCorner.is("bottom-right") || cssCorner.is("bottom right")) in[8] = kGradCornerBottomRight;
    if (cssCorner.is("bottom-left") || cssCorner.is("bottom left")) in[8] = kGradCornerBottomLeft;
    const StyleValue& centerX = center.get(field("x"));
    const StyleValue& centerY = center.get(field("y"));
    if (centerX.isNumber() && centerY.isNumber()) {
      in[9] = 1;
      in[10] = centerX.number;
      in[11] = centerY.number;
    }
  }
  rec.layers.push_back(layerFrom(in, colors, positions, {}));
  setBounds(rec.layers.back());
  return true;
}

// the authored image ([image, _gradientColors, _gradientStart, _gradientEnd,
// _gradientLocations]): css strings, layer objects or a list of either, else
// a linear gradient through _gradientColors
void setImage(GradientSlotRecord& rec, const StyleValue& value, bool caGradients) {
  const StyleValue& image = value.at(0);
  const StyleValue& colors = value.at(1);
  if (image.kind == StyleValue::kString) {
    appendCssLayers(rec.layers, image.text, caGradients);
  } else if (image.kind == StyleValue::kArray) {
    for (const StyleValue& item : image.items) {
      if (item.kind == StyleValue::kString) appendCssLayers(rec.layers, item.text, caGradients);
      else if (item.record()) appendLayer(rec, item, caGradients);
    }
  } else if (image.record()) {
    appendLayer(rec, image, caGradients);
  } else if (colors.kind == StyleValue::kArray && colors.items.size() >= 2) {
    StyleValue linear;
    linear.kind = StyleValue::kObject;
    StyleValue type;
    type.kind = StyleValue::kString;
    type.text = "linear";
    const char* keys[] = {"type", "colors", "start", "end", "locations"};
    const StyleValue* values[] = {&type, &colors, &value.at(2), &value.at(3), &value.at(4)};
    for (size_t index = 0; index < 5; ++index) {
      linear.keys.push_back(field(keys[index]));
      linear.items.push_back(*values[index]);
    }
    appendLayer(rec, linear, caGradients);
  }
}

// a background length (react native's fromRawValue), absent for auto or one
// it rejects
bool backgroundLength(const StyleValue& value, bool nonNegative, BgLength& out) {
  if (value.isNumber()) {
    if (!std::isfinite(value.number) || (nonNegative && value.number < 0)) return false;
    out = {true, value.number, false};
    return true;
  }
  if (value.kind != StyleValue::kString) return false;
  const std::string_view trimmed = jsTrim(value.text);
  if (trimmed == "auto") return false;
  const bool pct = endsWith(trimmed, "%");
  const std::string_view raw = pct                       ? trimmed.substr(0, trimmed.size() - 1)
                               : endsWith(trimmed, "px") ? trimmed.substr(0, trimmed.size() - 2)
                                                         : trimmed;
  const double n = jsNumber(raw);
  if (!std::isfinite(n) || (nonNegative && n < 0)) return false;
  out = {true, n, pct};
  return true;
}

int repeatCode(const StyleValue& value) {
  return value.is("space")       ? kBgRepeatSpace
         : value.is("round")     ? kBgRepeatRound
         : value.is("no-repeat") ? kBgRepeatNoRepeat
                                 : kBgRepeatRepeat;
}

// a background size, position or repeat: a css string, a list of entries
// (all dropped when one is invalid), or nothing
void setBackground(GradientSlotRecord& rec, uint32_t f, const StyleValue& value, bool ios) {
  static const std::vector<StyleValue> kNoItems;
  const bool text = value.kind == StyleValue::kString;
  const std::vector<StyleValue>& items = value.kind == StyleValue::kArray ? value.items : kNoItems;
  if (f == field("backgroundBlendMode")) {
    rec.bgBlends.clear();
    if (!text) return;
    for (auto word : splitTopLevelCommas(value.text)) {
      const auto mode = backgroundBlendMode(word);
      if (!mode) {
        rec.bgBlends.clear();
        return;
      }
      rec.bgBlends.push_back(*mode);
    }
    if (std::all_of(rec.bgBlends.begin(), rec.bgBlends.end(),
                    [](auto mode) { return mode == SkBlendMode::kSrcOver; })) rec.bgBlends.clear();
  } else if (f == field("backgroundAttachment")) {
    rec.attachments.clear();
    rec.localAttachment = rec.fixedAttachment = false;
    if (text) {
      for (auto word : splitTopLevelCommas(value.text)) {
        if (word != "local" && word != "scroll" && word != "fixed") {
          rec.attachments.clear();
          rec.localAttachment = rec.fixedAttachment = false;
          break;
        }
        const auto attachment = word == "local" ? GradientSlotRecord::Local
            : word == "fixed" ? GradientSlotRecord::Fixed : GradientSlotRecord::Scroll;
        rec.attachments.push_back(attachment);
        rec.localAttachment |= attachment == GradientSlotRecord::Local;
        rec.fixedAttachment |= attachment == GradientSlotRecord::Fixed;
      }
      if (!rec.localAttachment && !rec.fixedAttachment) rec.attachments.clear();
    }
    if (!rec.localAttachment) rec.backgroundScrollExtent = {};
  } else if (f == field("backgroundOrigin") || f == field("backgroundClip")) {
    auto& boxes = f == field("backgroundOrigin") ? rec.bgOrigins : rec.bgClips;
    boxes.clear();
    if (!text || value.text.empty()) return;
    for (auto word : splitTopLevelCommas(value.text)) {
      if (word == "border-box") boxes.push_back(BackgroundBox::Border);
      else if (word == "padding-box") boxes.push_back(BackgroundBox::Padding);
      else if (word == "border-area" && f == field("backgroundClip")) boxes.push_back(BackgroundBox::BorderArea);
      else if (word == "border-area text" && f == field("backgroundClip")) boxes.push_back(BackgroundBox::BorderAreaText);
      else if (word == "content-box") boxes.push_back(BackgroundBox::Content);
      else if (f == field("backgroundClip") && word == "text") boxes.push_back(BackgroundBox::Text);
      else { boxes.clear(); return; }
    }
  } else if (f == field("experimental_backgroundSize")) {
    rec.bgSizes = text ? parseBgSizeCss(value.text) : std::vector<BgSizeEntry>();
    for (const StyleValue& item : items) {
      if (item.is("cover") || item.is("contain")) {
        rec.bgSizes.push_back({item.is("cover") ? kBgSizeCover : kBgSizeContain});
        continue;
      }
      BgSizeEntry entry;
      const StyleValue& x = item.get(field("x"));
      const StyleValue& y = item.get(field("y"));
      if (!item.record() ||
          (!x.nullish() && !x.is("auto") && !backgroundLength(x, true, entry.x)) ||
          (!y.nullish() && !y.is("auto") && !backgroundLength(y, true, entry.y))) {
        rec.bgSizes.clear();
        return;
      }
      rec.bgSizes.push_back(entry);
    }
  } else if (f == field("experimental_backgroundPosition")) {
    rec.bgPositions = text ? parseBgPositionCss(value.text) : std::vector<BgPositionEntry>();
    for (const StyleValue& item : items) {
      BgPositionEntry entry;
      const std::pair<const char*, BgLength*> sides[] = {
          {"top", &entry.top}, {"left", &entry.left}, {"right", &entry.right}, {"bottom", &entry.bottom}};
      bool valid = item.record();
      for (const auto& [side, length] : sides) {
        const StyleValue& raw = item.get(field(side));
        if (!raw.nullish() && !backgroundLength(raw, false, *length)) valid = false;
      }
      if (!valid) {
        rec.bgPositions.clear();
        return;
      }
      // ios places an unset top or left at 0
      if (ios) {
        if (!entry.top.present) entry.top = {true, 0.0, false};
        if (!entry.left.present) entry.left = {true, 0.0, false};
      }
      rec.bgPositions.push_back(entry);
    }
  } else {
    rec.bgRepeats = text ? parseBgRepeatCss(value.text) : std::vector<BgRepeatEntry>();
    for (const StyleValue& item : items) {
      if (!item.record()) {
        rec.bgRepeats.clear();
        return;
      }
      rec.bgRepeats.push_back({repeatCode(item.get(field("x"))), repeatCode(item.get(field("y")))});
    }
  }
}

bool readReactGradient(const peach_style_entry& entry, size_t count, GradientLayer* layer) {
  const auto* end = &entry + count;
  const auto* item = &entry + 1;
  auto read = [&](std::initializer_list<uint32_t> units) -> const peach_style_entry* {
    if (item == end || item->field != entry.field || std::find(units.begin(), units.end(), item->unit) == units.end())
      return nullptr;
    const auto* result = item;
    item += styleSpan(item, static_cast<size_t>(end - item));
    return result;
  };
  const auto* direction = read({PEACH_STYLE_UNSET, PEACH_STYLE_NUMBER, PEACH_STYLE_TEXT});
  if (!direction) return false;
  if (layer) {
    double angle = direction->unit == PEACH_STYLE_UNSET ? 180.0 : direction->value[0];
    std::string_view descriptor;
    if (direction->unit == PEACH_STYLE_TEXT) {
      descriptor = styleText(*direction);
      if (!gradientInterpolation(descriptor, *layer)) return false;
      angle = 180.0;
    }
    if (descriptor.empty() || parseAngleDeg(descriptor, angle)) {
      layer->hasCssAngle = true;
      layer->cssAngle = angle;
      pointsFromAngleDeg(angle, layer->startX, layer->startY, layer->endX, layer->endY);
    } else if (!parseDirectionKeyword(descriptor, *layer)) return false;
    if (layer->interpolation == kGradInterpDefault) {
      layer->interpolation = kGradInterpUnpremultiplied;
      layer->caLinearStops = true;
    }
  }
  while (item < end) {
    const auto* light = read({PEACH_STYLE_UNSET, PEACH_STYLE_NUMBER, PEACH_STYLE_TEXT});
    const auto* dark = read({PEACH_STYLE_UNSET, PEACH_STYLE_NUMBER, PEACH_STYLE_TEXT});
    const auto* length = read({PEACH_STYLE_NUMBER});
    if (!light || !dark || !length || length->value[0] < 0 || length->value[0] > end - item ||
        std::floor(length->value[0]) != length->value[0] ||
        (light->unit == PEACH_STYLE_UNSET) != (dark->unit == PEACH_STYLE_UNSET)) return false;
    const size_t positions = static_cast<size_t>(length->value[0]);
    GradientStop color;
    color.hint = light->unit == PEACH_STYLE_UNSET;
    const auto rgba = [](const peach_style_entry& value, float* channels) {
      if (value.unit == PEACH_STYLE_TEXT) return parseReactColor(styleText(value), channels);
      std::copy_n(value.value, 4, channels);
      return true;
    };
    if (layer && !color.hint && (!rgba(*light, color.light) || !rgba(*dark, color.dark))) return false;
    for (size_t index = 0; index < std::max<size_t>(1, positions); ++index) {
      BgLength position;
      if (positions) {
        const auto* value = read({PEACH_STYLE_UNSET, PEACH_STYLE_POINT, PEACH_STYLE_TEXT});
        if (!value) return false;
        if (layer && value->unit == PEACH_STYLE_POINT) position = {true, value->value[0]};
        if (layer && value->unit == PEACH_STYLE_TEXT) {
          if (!parsePositionLengthToken(styleText(*value), position, true, true)) return false;
          if (position.isPct) position.value /= 100;
        }
      }
      if (!layer) continue;
      if (color.hint && (!position.present || layer->rawStops.empty() || layer->rawStops.back().hint))
        return false;
      color.pos = position.isPct ? position.value : position.present ? 0 : kAbsent;
      color.pxOffset = position.isPct ? position.pxOffset : position.value;
      layer->tileStops |= color.pxOffset != 0;
      layer->hasHints |= color.hint;
      layer->rawStops.push_back(color);
    }
  }
  return !layer || (layer->rawStops.size() >= 2 && !layer->rawStops.back().hint);
}

bool readEntryValue(const peach_style_entry& entry, StyleValue* value) {
  size_t at = 0;
  const size_t count = static_cast<size_t>(entry.value[0]);
  return readStyleValue(styleNumbers(entry), count, at, value) && at == count;
}

void writeGradientValue(std::vector<double>& words, const peach_paint::PaintValue& value,
                        unsigned depth = 0) {
  using namespace peach_paint;
  if (depth < 30) {
    switch (value.kind) {
      case kNull: words.push_back(StyleValue::kNull); return;
      case kBoolean: words.push_back(value.number ? StyleValue::kTrue : StyleValue::kFalse); return;
      case kNumber: words.insert(words.end(), {StyleValue::kNumber, value.number}); return;
      case kString: appendStyleValueText(words, value.text); return;
      case kArray:
        words.insert(words.end(), {StyleValue::kArray, double(value.elements.size())});
        words.resize(words.size() + 8);
        for (const auto& item : value.elements) writeGradientValue(words, item, depth + 1);
        return;
      case kObject: {
        words.insert(words.end(), {StyleValue::kObject, double(value.members.size())});
        const auto& dynamic = value.get("dynamic");
        const auto& variants = dynamic.kind == kObject ? dynamic : value;
        for (const bool dark : {false, true}) {
          const auto& ink = dynamicColorVariant(variants, dark, false);
          const auto kind = ink.isNumber() ? StyleValue::kNumber :
              ink.isString() ? StyleValue::kString : StyleValue::kUndefined;
          double colors[8];
          styleColor({.kind = kind, .number = ink.number, .text = ink.text}, colors, colors + 4);
          words.insert(words.end(), colors, colors + 4);
        }
        for (const auto& [key, item] : value.members) {
          words.push_back(double(key));
          writeGradientValue(words, item, depth + 1);
        }
        return;
      }
    }
  }
  words.push_back(StyleValue::kUndefined);
}

}  // namespace

bool gradientHasAuthor(int slot) {
  const auto& record = recordForRead(slot);
  return record.authorTraits >= 0 || record.hasPresentedLayer || !record.layers.empty() || !record.bgSizes.empty() ||
      !record.bgPositions.empty() || !record.bgRepeats.empty();
}

bool gradientNeedsAuthor(int slot, int traits) {
  return gradientStyleCache(slot, 0, traits, 0) != 0;
}

void gradientInvalidate(int slot) { gradientStyleCache(slot, 1, 0, 0); }

void gradientDidAuthor(int slot, int traits, bool live) {
  auto& record = recordForWrite(slot);
  record.authorTraits = traits;
  record.authorLive = live;
  record.authorDirty = false;
}

void appendGenericRGBGradient(std::vector<peach_style_entry>& entries,
                              const std::array<double, 4>& top, const std::array<double, 4>& bottom) {
  std::vector<double> words;
  const auto container = [&](StyleValue::Kind kind, double count) {
    words.insert(words.end(), {double(kind), count});
    words.resize(words.size() + 8);
  };
  container(StyleValue::kArray, 5);
  container(StyleValue::kObject, 2);
  words.push_back(field("interpolation"));
  appendStyleValueText(words, "generic-rgb");
  words.push_back(field("colors"));
  container(StyleValue::kArray, 2);
  for (const auto& rgba : {top, bottom}) {
    words.insert(words.end(), {StyleValue::kObject, 0});
    words.insert(words.end(), rgba.begin(), rgba.end());
    words.insert(words.end(), rgba.begin(), rgba.end());
  }
  words.insert(words.end(), 4, StyleValue::kUndefined);
  appendStyleNumbers(entries, field("experimental_backgroundImage"), words, 1);
}

void appendAuthoredGradient(std::vector<peach_style_entry>& entries,
                            const peach_paint::PaintValue& source) {
  std::vector<double> words{StyleValue::kArray, 5.0, 0, 0, 0, 0, 0, 0, 0, 0};
  writeGradientValue(words, source);
  words.insert(words.end(), 4, StyleValue::kUndefined);
  appendStyleNumbers(entries, field("experimental_backgroundImage"), words, 1);
}

std::optional<LinearGradientModel> parseLinearGradientModel(const peach_style_entry* entry, size_t count) {
  if (!entry || !count || entry->field != field("experimental_backgroundImage") ||
      entry->unit != PEACH_STYLE_NUMBERS) return std::nullopt;
  StyleValue value;
  if (!readEntryValue(*entry, &value)) return std::nullopt;
  GradientSlotRecord temp;
  setImage(temp, value, entry->value[1] != 0);
  if (temp.layers.size() != 1) return std::nullopt;
  const auto& layer = temp.layers.front();
  if (layer.type != kGradLinear || layer.hasCssAngle || layer.cssCorner || layer.repeating ||
      layer.tileStops || layer.interpolation != kGradInterpUnpremultiplied ||
      layer.rawStops.size() < 2 || layer.rawStops.size() > 16 ||
      !std::isfinite(layer.startX) || !std::isfinite(layer.startY) ||
      !std::isfinite(layer.endX) || !std::isfinite(layer.endY))
    return std::nullopt;
  LinearGradientModel model;
  model.startX = layer.startX;
  model.startY = layer.startY;
  model.endX = layer.endX;
  model.endY = layer.endY;
  model.count = static_cast<uint32_t>(layer.rawStops.size());
  for (uint32_t i = 0; i < model.count; ++i) {
    const auto& stop = layer.rawStops[i];
    const double pos = std::isfinite(stop.pos) ? stop.pos : double(i) / double(model.count - 1);
    model.locations[i] = pos;
    for (int c = 0; c < 4; ++c) model.rgba[i * 4 + c] = stop.light[c];
  }
  return model;
}

namespace {
std::array<uint32_t, 16> sortedStopOrder(const double* locations, uint32_t count) {
  std::array<uint32_t, 16> order{};
  for (uint32_t i = 0; i < count; ++i) order[i] = i;
  std::sort(order.begin(), order.begin() + count, [&](uint32_t a, uint32_t b) {
    return locations[a] == locations[b] ? a < b : locations[a] < locations[b];
  });
  return order;
}
}  // namespace

void appendLinearGradientStyle(std::vector<peach_style_entry>& entries,
                               const LinearGradientModel& model, const double* locations) {
  const uint32_t n = model.count;
  if (n < 2 || n > 16) return;
  const auto order = sortedStopOrder(locations, n);
  std::vector<double> words;
  const auto container = [&](StyleValue::Kind kind, double count) {
    words.insert(words.end(), {double(kind), count});
    words.resize(words.size() + 8);
  };
  container(StyleValue::kArray, 5);
  container(StyleValue::kObject, 6);
  words.push_back(field("type"));
  appendStyleValueText(words, "linear");
  words.push_back(field("start"));
  container(StyleValue::kObject, 2);
  words.insert(words.end(), {double(field("x")), StyleValue::kNumber, model.startX,
                             double(field("y")), StyleValue::kNumber, model.startY});
  words.push_back(field("end"));
  container(StyleValue::kObject, 2);
  words.insert(words.end(), {double(field("x")), StyleValue::kNumber, model.endX,
                             double(field("y")), StyleValue::kNumber, model.endY});
  words.push_back(field("interpolation"));
  appendStyleValueText(words, "unpremultiplied");
  words.push_back(field("colors"));
  container(StyleValue::kArray, double(n));
  for (uint32_t i = 0; i < n; ++i) {
    const float* c = model.rgba.data() + order[i] * 4;
    words.insert(words.end(), {StyleValue::kOpaque, c[0], c[1], c[2], c[3], c[0], c[1], c[2], c[3]});
  }
  words.push_back(field("locations"));
  container(StyleValue::kArray, double(n));
  for (uint32_t i = 0; i < n; ++i) {
    words.insert(words.end(), {StyleValue::kNumber, locations[order[i]]});
  }
  words.insert(words.end(), 4, StyleValue::kUndefined);
  appendStyleNumbers(entries, field("experimental_backgroundImage"), words, 0);
}

void presentLinearGradientLocations(int slot, const LinearGradientModel& model, const double* locations) {
  if (slot < 0 || model.count < 2 || model.count > 16) return;
  const auto order = sortedStopOrder(locations, model.count);
  auto& rec = recordForWrite(slot);
  if (!rec.presentedLayer) rec.presentedLayer = std::make_unique<GradientLayer>();
  auto& layer = *rec.presentedLayer;
  layer.type = kGradLinear;
  layer.interpolation = kGradInterpUnpremultiplied;
  layer.startX = model.startX;
  layer.startY = model.startY;
  layer.endX = model.endX;
  layer.endY = model.endY;
  layer.hasCssAngle = false;
  layer.cssCorner = 0;
  layer.hasCenter = false;
  layer.repeating = false;
  layer.tileStops = false;
  layer.url.clear();
  layer.rawStops.resize(model.count);
  for (uint32_t i = 0; i < model.count; ++i) {
    const uint32_t src = order[i];
    auto& stop = layer.rawStops[i];
    stop = GradientStop{};
    stop.pos = locations[src];
    for (int c = 0; c < 4; ++c) stop.light[c] = stop.dark[c] = model.rgba[src * 4 + c];
  }
  rec.hasPresentedLayer = true;
  ++rec.revision;
}

void retireGradientPresentation(int slot) {
  if (slot < 0) return;
  auto* rec = g_records.find(slot);
  if (!rec || !rec->hasPresentedLayer) return;
  rec->hasPresentedLayer = false;
  ++rec->revision;
}

int stageGradientStyle(int slot, const peach_paint::PaintStyleFacts& style, bool initial) {
  using namespace peach_paint;
  if (style.laneIdentity || (style.flags & kAnimatedStyle)) return 0;

  constexpr auto image = field("experimental_backgroundImage");
  constexpr uint32_t keys[] = {
      field("_gradient"), image, field("backgroundImage"), field("_gradientColors"),
      field("experimental_backgroundSize"), field("experimental_backgroundPosition"),
      field("experimental_backgroundRepeat"),
  };
  std::array<const PaintValue*, std::size(keys)> values{};
  bool authored = false;
  for (size_t i = 0; i < values.size(); ++i) {
    const auto* item = style.key(keys[i]);
    if (!item) continue;
    if (item->flags & (kKeyLive | kKeyAccessor)) return 0;
    if (!item->value.defined()) continue;
    values[i] = &item->value;
    authored = true;
  }
  if (!authored && (initial || !gradientHasAuthor(slot))) return 1;

  const auto personality = peach_core_scene::sceneDevice().personality;
  const bool coreAnimation = personality == PEACH_PERSONALITY_IOS;
  const bool cssPosition = personality != PEACH_PERSONALITY_ANDROID;
  const int traits = int(coreAnimation) | (int(cssPosition) << 1);
  const auto append = [](std::vector<peach_style_entry>& entries, uint32_t key,
                         const PaintValue* value, bool option = false) {
    if (!value || value->isNull()) entries.push_back({key, PEACH_STYLE_UNSET, {}});
    else if (value->isString()) appendStyleText(entries, key, value->text, option);
    else {
      std::vector<double> words;
      writeGradientValue(words, *value);
      appendStyleNumbers(entries, key, words, option);
    }
  };
  const PaintValue* source = nullptr;
  for (size_t i = 0; i < 3 && !source; ++i)
    if (values[i] && !values[i]->isNull()) source = values[i];

  std::vector<peach_style_entry> entries;
  if ((source && !source->isString()) || values[3]) {
    std::vector<double> words{StyleValue::kArray, 5.0, 0, 0, 0, 0, 0, 0, 0, 0};
    const PaintValue empty;
    writeGradientValue(words, source ? *source : empty);
    writeGradientValue(words, values[3] ? *values[3] : empty);
    for (const auto* key : {"_gradientStart", "_gradientEnd", "_gradientLocations"}) {
      const auto* item = style.key(field(key));
      writeGradientValue(words, item ? item->value : empty);
    }
    appendStyleNumbers(entries, image, words, coreAnimation);
  } else append(entries, image, source, coreAnimation);
  append(entries, keys[4], values[4]);
  append(entries, keys[5], values[5], cssPosition);
  append(entries, keys[6], values[6]);
  constexpr uint32_t styleCommand = 3;
  const int status = peach_scene_topology_stage(styleCommand, slot,
      reinterpret_cast<intptr_t>(entries.data()), entries.size() * sizeof(peach_style_entry)) & 255;
  if (status != PEACH_OK) return -status;
  gradientDidAuthor(slot, authored ? traits : -1, false);
  return 1;
}

bool gradientStyleOwns(uint32_t f) {
  return f == field("experimental_backgroundImage") ||
      f == field("experimental_backgroundSize") || f == field("experimental_backgroundPosition") ||
      f == field("experimental_backgroundRepeat") ||
      f == field("backgroundOrigin") || f == field("backgroundClip") ||
      f == field("backgroundAttachment") || f == field("backgroundBlendMode") ||
      f == field("borderImage") || f == field("maskImage");
}

// each field is unset or a numbers entry of one authored value
// (style_value.h); the image's value[1] marks core animation gradients and a
// position's value[1] ios
bool gradientStyleValid(const peach_style_entry* entry, size_t count) {
  if (entry->unit == PEACH_STYLE_UNSET) return true;
  if (entry->field == field("borderImage")) {
    const auto repeat = [](double value) {
      return value >= 0 && value <= double(border::ImageRepeat::Space) && value == std::floor(value);
    };
    if (entry->unit != PEACH_STYLE_LIST ||
        (entry->value[0] != 2 && entry->value[0] != 6 && entry->value[0] != 10) ||
        (entry->value[1] != 0 && entry->value[1] != 1) ||
        !repeat(entry->value[2]) || !repeat(entry->value[3])) return false;
    const auto source = static_cast<size_t>(entry->value[0]);
    if (count <= source || entry[1].field != entry->field || entry[1].unit != PEACH_STYLE_NUMBER ||
        entry[source].field != entry->field || entry[source].unit != PEACH_STYLE_TEXT ||
        entry[source].value[0] <= 0 ||
        (entry[source].value[1] != 0 && entry[source].value[1] != 1)) return false;
    return std::all_of(entry + 2, entry + std::min(source, size_t(6)), [&](const auto& width) {
      return width.field == entry->field && (width.unit == PEACH_STYLE_AUTO || width.unit == PEACH_STYLE_POINT ||
          (width.unit == PEACH_STYLE_NUMBER && width.value[0] >= 0));
    }) && (source != 10 || std::all_of(entry + 6, entry + 10, [&](const auto& outset) {
      return outset.field == entry->field && outset.value[0] >= 0 &&
          (outset.unit == PEACH_STYLE_NUMBER || outset.unit == PEACH_STYLE_POINT);
    }));
  }
  if (entry->field == field("maskImage") ||
      entry->field == field("backgroundOrigin") || entry->field == field("backgroundClip") ||
      entry->field == field("backgroundAttachment") || entry->field == field("backgroundBlendMode"))
    return entry->unit == PEACH_STYLE_TEXT;
  const bool platformFlag = entry->value[1] == 0 || entry->value[1] == 1;
  if (entry->unit == PEACH_STYLE_NUMBERS)
    return platformFlag && readEntryValue(*entry, nullptr);
  if (entry->unit == PEACH_STYLE_TEXT && entry->field == field("experimental_backgroundImage"))
    return platformFlag;
  if (entry->field != field("experimental_backgroundImage"))
    return entry->unit == PEACH_STYLE_TEXT;
  if (entry->unit != PEACH_STYLE_LIST) return false;
  const peach_style_entry* end = entry + count;
  const auto validText = [&](const peach_style_entry& item) {
    return item.field == entry->field && item.unit == PEACH_STYLE_TEXT &&
           (item.value[1] == 0 || item.value[1] == 1);
  };
  for (const auto* item = entry + 1; item < end;
       item += styleSpan(item, static_cast<size_t>(end - item))) {
    if (validText(*item)) continue;
    if (item->unit == PEACH_STYLE_LIST && item->value[1] == 2) {
      if (!readReactGradient(*item, styleSpan(item, static_cast<size_t>(end - item)), nullptr)) return false;
      continue;
    }
    if (item->field != entry->field || item->unit != PEACH_STYLE_LIST || item->value[0] != 2)
      return false;
    const auto* light = item + 1;
    const auto* dark = light + styleSpan(light, static_cast<size_t>(end - light));
    if (!validText(*light) || !validText(*dark)) return false;
  }
  return true;
}

std::optional<BackgroundPositionComponent> parseBackgroundPositionComponent(std::string_view text) {
  BgLength length;
  if (!parsePositionLengthToken(text, length, true, true)) return {};
  if (!length.isPct) return BackgroundPositionComponent{length.value, 0, 0};
  return BackgroundPositionComponent{length.pxOffset, length.value,
      std::isnan(length.negativeBasisPct) ? length.value : length.negativeBasisPct};
}

static bool gradientMaskStyleSet(int slot, const peach_style_entry& entry);

void gradientStyleSet(int slot, const peach_style_entry* entry, size_t count) {
  if (entry->field == field("maskImage")) {
    const bool masked = gradientMaskStyleSet(slot, *entry);
    if (masked) gradientMaskPainter(slot) = std::make_shared<peach_gradient::Mask>();
    if (slot >= 0) {
      peach_paint::ensurePaintCapacity(static_cast<size_t>(slot) + 1);
      peach_paint::paintNodeFacts[slot].gradientMask = masked;
    }
    return;
  }
  GradientSlotRecord& rec = recordForWrite(slot);
  ++rec.revision;
  StyleValue value;
  if (entry->unit == PEACH_STYLE_NUMBERS) readEntryValue(*entry, &value);
  if (entry->unit == PEACH_STYLE_TEXT) {
    value.kind = StyleValue::kString;
    value.text = styleText(*entry);
  }
  if (entry->field != field("experimental_backgroundImage")) {
    const bool fixed = rec.fixedAttachment;
    setBackground(rec, entry->field, value, entry->value[1] != 0);
    if (fixed != rec.fixedAttachment) {
      if (rec.fixedAttachment) g_fixedSlots.push_back(slot);
      else std::erase(g_fixedSlots, slot);
    }
    return;
  }
  rec.layers.clear();
  if (entry->unit != PEACH_STYLE_LIST) {
    if (entry->unit == PEACH_STYLE_TEXT) appendCssLayers(rec.layers, value.text, entry->value[1] != 0);
    else setImage(rec, value, entry->value[1] != 0);
    return;
  }
  const peach_style_entry* end = entry + count;
  for (const auto* item = entry + 1; item < end;
       item += styleSpan(item, static_cast<size_t>(end - item))) {
    if (item->unit == PEACH_STYLE_TEXT) {
      const auto text = styleText(*item);
      if (text.size() > 1 && text.front() == '@') rec.layers.emplace_back().url = text.substr(1);
      else appendCssLayers(rec.layers, text, item->value[1] != 0);
      continue;
    }
    if (item->value[1] == 2) {
      GradientLayer layer;
      if (readReactGradient(*item, styleSpan(item, static_cast<size_t>(end - item)), &layer))
        rec.layers.push_back(std::move(layer));
      continue;
    }
    const auto* light = item + 1;
    const auto* dark = light + styleSpan(light, static_cast<size_t>(end - light));
    const size_t first = rec.layers.size();
    appendCssLayers(rec.layers, styleText(*light), light->value[1] != 0);
    GradientSlotRecord darkRecord;
    appendCssLayers(darkRecord.layers, styleText(*dark), dark->value[1] != 0);
    for (size_t layer = 0; layer < darkRecord.layers.size() && first + layer < rec.layers.size();
         ++layer) {
      auto& stops = rec.layers[first + layer].rawStops;
      const auto& darkStops = darkRecord.layers[layer].rawStops;
      for (size_t stop = 0; stop < stops.size() && stop < darkStops.size(); ++stop)
        std::copy_n(darkStops[stop].dark, 4, stops[stop].dark);
    }
  }
}

static GradientPaint resolveGradientPaint(const GradientLayer& l, bool dark, double width, double height) {
  GradientPaint paint;
  paint.type = l.type;
  paint.genericRGB = l.interpolation == kGradInterpGenericRGB;
  paint.unpremultiplied = paint.genericRGB || l.interpolation == kGradInterpUnpremultiplied;
  paint.startX = l.startX;
  paint.startY = l.startY;
  paint.endX = l.endX;
  paint.endY = l.endY;
  paint.hasCssAngle = l.hasCssAngle;
  paint.cssAngle = l.cssAngle;
  paint.cssCorner = l.cssCorner;
  paint.hasCenter = l.hasCenter;
  paint.centerX = l.centerX;
  paint.centerY = l.centerY;
  paint.cx = l.cxVal;
  paint.cxUnit = l.cxUnit;
  paint.cy = l.cyVal;
  paint.cyUnit = l.cyUnit;
  paint.shape = l.shape;
  paint.hasRadii = l.hasRxRy;
  paint.rx = l.rxVal;
  paint.rxUnit = l.rxUnit;
  paint.ry = l.ryVal;
  paint.ryUnit = l.ryUnit;
  paint.sizeKeyword = l.sizeKeyword;
  paint.unitAngles = l.unitAngles;
  paint.meshRows = l.meshRows;
  paint.meshColumns = l.meshColumns;
  paint.meshSmoothsColors = l.meshSmoothsColors;
  paint.meshPerceptual = l.meshPerceptual;
  paint.bounds = l.bounds;
  paint.symbolBounds = l.symbolBounds;
  paint.parentBounds = l.parentBounds;
  paint.meshHasBackground = l.meshHasBg;
  const float* background = dark ? l.meshBgDark : l.meshBgLight;
  for (int c = 0; c < 4; ++c) {
    const double scale = c == 3 ? 1 : 255;
    const double value = std::round(static_cast<double>(background[c]) * scale * 10000) / 10000;
    paint.meshBackground[c] = static_cast<float>(std::clamp(value, 0.0, scale) / scale);
  }
  paint.meshPoints = l.meshPoints;
  std::array<double, 4> radial{};
  double length = 1;
  const bool tileStops = l.tileStops && width > 0 && height > 0;
  if (tileStops && l.type == kGradRadial) {
    radial = gradientRadialGeometry(paint, width, height);
    if (radial[2] > 0) length = radial[2];
  } else if (tileStops && l.type == kGradLinear) {
    const auto [x1, y1, x2, y2] = gradientLinearPoints(paint, width, height);
    length = std::max(1e-9, std::hypot(x2 - x1, y2 - y1));
  }
  std::vector<ResolvedStop> stops;
  resolveLayerStops(l, dark, stops, length);
  if (tileStops && l.type == kGradRadial && !stops.empty()) {
    if (l.repeating && radial[2] > 0 && radial[3] > 0) {
      const auto [cx, cy, rx, ry] = radial;
      const double end = std::max(1.0, std::hypot(std::max(cx, width - cx) / rx,
                                                  std::max(cy, height - cy) / ry));
      repeatStops(stops, end);
    } else if (stops.front().t < 0) {
      clipStops(stops, std::max(1.0, stops.back().t));
    }
    const double scale = stops.back().t;
    if (scale > 1) {
      paint.hasRadii = true;
      paint.rx = radial[2] * scale;
      paint.ry = radial[3] * scale;
      paint.rxUnit = paint.ryUnit = kGradUnitPx;
      for (auto& stop : stops) stop.t /= scale;
    }
  } else if (tileStops && l.type == kGradLinear && !stops.empty()) {
    if (l.repeating) repeatStops(stops, 1);
    else if (stops.front().t < 0 || stops.back().t > 1) clipStops(stops, 1);
  } else if (!tileStops && l.type == kGradLinear && !l.repeating && !l.hasCssAngle && !l.cssCorner &&
             !stops.empty() && (stops.front().t < 0 || stops.back().t > 1)) {
    const double a = stops.front().t, b = stops.back().t, span = b - a;
    if (span > 1e-9) {
      const double sx = paint.startX, sy = paint.startY;
      const double dx = paint.endX - sx, dy = paint.endY - sy;
      paint.startX = sx + a * dx;
      paint.startY = sy + a * dy;
      paint.endX = sx + b * dx;
      paint.endY = sy + b * dy;
      for (auto& stop : stops) stop.t = std::clamp((stop.t - a) / span, 0.0, 1.0);
      stops.front().t = 0.0;
      stops.back().t = 1.0;
    } else {
      const auto chosen = a <= 0 ? stops.back() : stops.front();
      stops.assign(2, chosen);
      stops[0].t = 0.0;
      stops[1].t = 1.0;
    }
  }
  for (const ResolvedStop& stop : stops) {
    for (int c = 0; c < 3; ++c) {
      const double channel = std::round(static_cast<double>(stop.rgba[c]) * 255 * 10000) / 10000;
      paint.rgba.push_back(static_cast<float>(std::clamp(channel, 0.0, 255.0) / 255));
    }
    const double alpha = std::round(static_cast<double>(stop.rgba[3]) * 10000) / 10000;
    paint.rgba.push_back(static_cast<float>(std::clamp(alpha, 0.0, 1.0)));
    paint.locations.push_back(stop.t);
  }
  return paint;
}

GradientPaint gradientPaintForTile(int slot, bool dark, size_t layer, double width, double height, bool mask) {
  const auto& rec = recordForRead(slot);
  if (!mask && layer == 0 && rec.hasPresentedLayer && rec.presentedLayer)
    return resolveGradientPaint(*rec.presentedLayer, dark, width, height);
  const auto& layers = mask ? rec.masks : rec.layers;
  return layer < layers.size() ? resolveGradientPaint(layers[layer], dark, width, height) : GradientPaint{};
}

GradientPaint gradientImagePaint(std::string_view css, double width, double height) {
  std::vector<GradientLayer> layers;
  appendCssLayers(layers, css, false);
  return layers.empty() ? GradientPaint{} : resolveGradientPaint(layers.front(), false, width, height);
}

std::span<const SkBlendMode> backgroundBlendModes(int slot) {
  return recordForRead(slot).bgBlends;
}

static bool gradientMaskStyleSet(int slot, const peach_style_entry& entry) {
  auto& rec = recordForWrite(slot);
  rec.masks.clear();
  rec.maskGeometry.clear();
  rec.maskPainter.reset();
  if (entry.unit != PEACH_STYLE_TEXT) return false;
  auto text = styleText(entry);
  if (text.find('\t') == std::string_view::npos) {
    appendCssLayers(rec.masks, text, false);
    rec.maskGeometry.resize(rec.masks.size());
    return !rec.masks.empty();
  }
  while (!text.empty()) {
    const size_t end = text.find('\n');
    auto line = text.substr(0, end);
    std::string_view parts[5];
    for (auto& part : parts) {
      const size_t tab = line.find('\t');
      part = line.substr(0, tab);
      line.remove_prefix(tab == std::string_view::npos ? line.size() : tab + 1);
    }
    const size_t count = rec.masks.size();
    auto& geometry = rec.maskGeometry.emplace_back();
    if (parts[0].starts_with('@')) geometry.url = parts[0].substr(1);
    else appendCssLayers(rec.masks, parts[0], false);
    rec.masks.resize(count + 1);
    const auto sizes = parseBgSizeCss(parts[1]);
    const auto positions = parseBgPositionCss(parts[2]);
    const auto repeats = parseBgRepeatCss(parts[3]);
    if (!sizes.empty()) geometry.size = sizes.front();
    if (!positions.empty()) geometry.position = positions.front();
    if (!repeats.empty()) geometry.repeat = repeats.front();
    if (parts[4].size() == 4) {
      const auto code = [&](int index, int max) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(parts[4][index] - '0', 0, max));
      };
      geometry.options = {code(0, 2), code(1, 3), static_cast<MaskMode>(code(2, 2)), code(3, 3)};
    }
    text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
  }
  return !rec.masks.empty();
}

size_t gradientMaskCount(int slot) { return recordForRead(slot).masks.size(); }

GradientMaskOptions gradientMaskOptions(int slot, size_t layer) {
  return recordForRead(slot).maskGeometry[layer].options;
}

std::string_view gradientMaskImageUrl(int slot, size_t layer) {
  return recordForRead(slot).maskGeometry[layer].url;
}

std::shared_ptr<peach_gradient::Mask>& gradientMaskPainter(int slot) {
  return recordForWrite(slot).maskPainter;
}

GradientPaint gradientPaint(int slot, bool dark, size_t layer) {
  return gradientPaintForTile(slot, dark, layer, 0, 0);
}

bool gradientUsesTileStops(int slot, size_t layer) {
  const auto& rec = recordForRead(slot);
  if (layer == 0 && rec.hasPresentedLayer) return false;
  return layer < rec.layers.size() && rec.layers[layer].tileStops;
}

size_t gradientLayerCount(int slot) {
  const auto& rec = recordForRead(slot);
  return rec.hasPresentedLayer ? std::max<size_t>(1, rec.layers.size()) : rec.layers.size();
}
std::string_view backgroundImageUrl(int slot, size_t layer) {
  const auto& rec = recordForRead(slot);
  if (layer == 0 && rec.hasPresentedLayer) return {};
  return rec.layers[layer].url;
}
uint64_t gradientRevision(int slot) { return recordForRead(slot).revision; }
std::shared_ptr<peach_gradient::Background>& gradientPainter(int slot) {
  return recordForWrite(slot).painter;
}

namespace {
struct ImageWireHeader {
  uint32_t layers, bytes;
};
enum ImageWireKind : uint32_t { kWireRaster, kWireEncoded, kWireSvg };
struct ImageWireLayer {
  uint32_t bytes, kind;
};
// leads an svg's raster; NAN where the svg gives no size
struct ImageWireSvg {
  double width, height, ratio;
};

template <typename Decode>
bool readBackgroundImages(std::span<const uint8_t> input, Decode decode) {
  if (input.empty()) return true;
  if (input.size() < sizeof(ImageWireHeader)) return false;
  ImageWireHeader header;
  std::memcpy(&header, input.data(), sizeof header);
  input = input.subspan(sizeof header);
  if (!header.layers || header.bytes > input.size() || input.size() - header.bytes >= 8 ||
      header.layers > header.bytes / sizeof(ImageWireLayer)) return false;
  if (!std::all_of(input.begin() + header.bytes, input.end(), [](uint8_t byte) { return byte == 0; }))
    return false;
  input = input.first(header.bytes);
  for (uint32_t i = 0; i < header.layers; ++i) {
    if (input.size() < sizeof(ImageWireLayer)) return false;
    ImageWireLayer layer;
    std::memcpy(&layer, input.data(), sizeof layer);
    input = input.subspan(sizeof layer);
    if (layer.kind > kWireSvg || (layer.kind && !layer.bytes) || layer.bytes > input.size() ||
        (layer.kind == kWireSvg && layer.bytes <= sizeof(ImageWireSvg)))
      return false;
    decode(i, input.first(layer.bytes), ImageWireKind(layer.kind));
    input = input.subspan(layer.bytes);
  }
  return input.empty();
}

void storeBackgroundImages(int slot, std::vector<uint8_t> bytes) {
  if (bytes == recordForRead(slot).imageBytes) return;
  auto& record = recordForWrite(slot);
  record.imageBytes = std::move(bytes);
  record.imageRevision = ++g_backgroundImageRevision;
}
}

void publishBackgroundImages(int slot, std::span<const BackgroundImageBytes> images) {
  std::vector<uint8_t> bytes;
  if (std::any_of(images.begin(), images.end(), [](const auto& image) { return !image.data.empty(); })) {
    bytes.resize(sizeof(ImageWireHeader));
    for (const auto& image : images) {
      const auto append = [&](const auto& value) {
        const auto* data = reinterpret_cast<const uint8_t*>(&value);
        bytes.insert(bytes.end(), data, data + sizeof value);
      };
      const auto* svg = image.data.empty() ? nullptr : image.svg;
      append(ImageWireLayer{static_cast<uint32_t>(image.data.size() + (svg ? sizeof(ImageWireSvg) : 0)),
          svg ? kWireSvg : image.encoded ? kWireEncoded : kWireRaster});
      if (svg) append(ImageWireSvg{svg->width.value_or(NAN), svg->height.value_or(NAN), svg->ratio});
      bytes.insert(bytes.end(), image.data.begin(), image.data.end());
    }
    const ImageWireHeader header{static_cast<uint32_t>(images.size()),
        static_cast<uint32_t>(bytes.size() - sizeof(ImageWireHeader))};
    std::memcpy(bytes.data(), &header, sizeof header);
  }
  storeBackgroundImages(slot, std::move(bytes));
}

bool hasAnyBackgroundImages() { return g_backgroundImageRevision != 0; }
uint64_t backgroundImagesRevision(int slot) { return recordForRead(slot).imageRevision; }
std::span<const uint8_t> backgroundImagesBytes(int slot) { return recordForRead(slot).imageBytes; }

bool validBackgroundImages(std::span<const uint8_t> bytes) {
  return readBackgroundImages(bytes, [](uint32_t, std::span<const uint8_t>, ImageWireKind) {});
}

void adoptBackgroundImages(int slot, std::span<const uint8_t> bytes) {
  auto& painter = gradientPainter(slot);
  if (!painter) painter = std::make_shared<peach_gradient::Background>();
  painter->images.clear();
  painter->vectors.clear();
  readBackgroundImages(bytes, [&](uint32_t layer, std::span<const uint8_t> data, ImageWireKind kind) {
    if (data.empty()) return;
    if (kind == kWireSvg) {
      ImageWireSvg size;
      std::memcpy(&size, data.data(), sizeof size);
      data = data.subspan(sizeof size);
      ImageIntrinsicSize intrinsic{.ratio = size.ratio};
      if (std::isfinite(size.width)) intrinsic.width = size.width;
      if (std::isfinite(size.height)) intrinsic.height = size.height;
      auto svg = std::make_shared<peach_paint::DrawnSvg>(intrinsic);
      svg->pixels = peach_image_paint::rasterImage(data.data(), data.size());
      if (painter->vectors.size() <= layer) painter->vectors.resize(size_t(layer) + 1);
      painter->vectors[layer] = std::move(svg);
      return;
    }
    if (painter->images.size() <= layer) painter->images.resize(size_t(layer) + 1);
    painter->images[layer] = kind == kWireEncoded
        ? SkImages::DeferredFromEncodedData(SkData::MakeWithCopy(data.data(), data.size()))
        : peach_image_paint::rasterImage(data.data(), data.size());
  });
  storeBackgroundImages(slot, {bytes.begin(), bytes.end()});
}

bool gradientUsesPositionedBackground(int slot) {
  const auto& rec = recordForRead(slot);
  const size_t count = rec.hasPresentedLayer ? std::max<size_t>(1, rec.layers.size()) : rec.layers.size();
  if (count == 0) return false;
  bool positioned = false;
  for (size_t i = 0; i < count; ++i) {
    const auto& layer = (i == 0 && rec.hasPresentedLayer && rec.presentedLayer) ? *rec.presentedLayer : rec.layers[i];
    if (layer.type == kGradMesh) return false;
    positioned |= layer.repeating || !layer.url.empty();
  }
  return positioned || rec.canvas || !rec.bgSizes.empty() || !rec.bgPositions.empty() || !rec.bgRepeats.empty() ||
         gradientHasBackgroundBoxes(slot) || !rec.attachments.empty();
}

[[clang::noinline]] bool gradientTilePlan(int slot, size_t layer, double paintX, double paintY, double paintW,
                      double paintH, double borderL, double borderT, double borderR,
                      double borderB, GradientTilePlan& out, bool mask,
                      double imageWidth, double imageHeight, const ImageIntrinsicSize* vector) {
  const auto& rec = recordForRead(slot);
  const BgSizeEntry* size = rec.bgSizes.empty() ? nullptr : &rec.bgSizes[layer % rec.bgSizes.size()];
  const BgPositionEntry* pos =
      rec.bgPositions.empty() ? nullptr : &rec.bgPositions[layer % rec.bgPositions.size()];
  BgRepeatEntry repeat =
      rec.bgRepeats.empty() ? BgRepeatEntry{} : rec.bgRepeats[layer % rec.bgRepeats.size()];
  if (mask) {
    const auto& geometry = rec.maskGeometry[layer];
    size = &geometry.size;
    pos = &geometry.position;
    repeat = geometry.repeat;
  }
  if (!(paintW > 0.0) || !(paintH > 0.0)) return 0;
  double posX = paintX + borderL;
  double posY = paintY + borderT;
  double posW = std::max(0.0, paintW - borderL - borderR);
  double posH = std::max(0.0, paintH - borderT - borderB);

  double tileW = posW;
  double tileH = posH;
  if (size && size->kind == kBgSizeLength) {
    if (size->x.present) tileW = resolveBgLength(size->x, posW);
    if (size->y.present) tileH = resolveBgLength(size->y, posH);
  }
  const bool intrinsic = imageWidth > 0 && imageHeight > 0;
  const bool autoX = !size || !size->x.present;
  const bool autoY = !size || !size->y.present;
  const double ratio = vector ? vector->ratio : 0;
  if (vector) {
    if (size && size->kind != kBgSizeLength || autoX && autoY && !vector->width && !vector->height && ratio > 0) {
      if (ratio > 0) {
        const bool widthLimited = posW <= posH * ratio;
        const bool byWidth = size && size->kind == kBgSizeCover ? !widthLimited : widthLimited;
        tileW = byWidth ? posW : posH * ratio;
        tileH = byWidth ? posW / ratio : posH;
      }
    } else if (autoX && autoY) {
      tileW = vector->width.value_or(ratio > 0 && vector->height ? *vector->height * ratio : posW);
      tileH = vector->height.value_or(ratio > 0 && vector->width ? *vector->width / ratio : posH);
    } else if (autoX) tileW = ratio > 0 ? tileH * ratio : vector->width.value_or(posW);
    else if (autoY) tileH = ratio > 0 ? tileW / ratio : vector->height.value_or(posH);
  } else if (intrinsic) {
    if (size && size->kind != kBgSizeLength) {
      const double x = posW / imageWidth, y = posH / imageHeight;
      const double scale = size->kind == kBgSizeCover ? std::max(x, y) : std::min(x, y);
      tileW = imageWidth * scale;
      tileH = imageHeight * scale;
    } else if (autoX && autoY) {
      tileW = imageWidth;
      tileH = imageHeight;
    } else if (autoX) tileW = tileH * imageWidth / imageHeight;
    else if (autoY) tileH = tileW * imageHeight / imageWidth;
  }
  const int rx = repeat.x;
  const int ry = repeat.y;
  const double unroundedW = tileW, unroundedH = tileH;
  if (rx == kBgRepeatRound && tileW > 0.0) tileW = posW / std::max(1.0, std::round(posW / tileW));
  if (ry == kBgRepeatRound && tileH > 0.0) tileH = posH / std::max(1.0, std::round(posH / tileH));
  if (intrinsic && (!size || size->kind == kBgSizeLength)) {
    if (rx == kBgRepeatRound && ry != kBgRepeatRound && autoY) tileH = tileW * imageHeight / imageWidth;
    if (ry == kBgRepeatRound && rx != kBgRepeatRound && autoX) tileW = tileH * imageWidth / imageHeight;
  }
  if (ratio > 0 && (!size || size->kind == kBgSizeLength)) {
    if (rx == kBgRepeatRound && ry != kBgRepeatRound && autoY) tileH = tileW / ratio;
    if (ry == kBgRepeatRound && rx != kBgRepeatRound && autoX) tileW = tileH * ratio;
  }
  if (!(tileW > 0.0) || !(tileH > 0.0)) return 0;

  const double availX = posW - (rx == kBgRepeatRound ? unroundedW : tileW);
  const double availY = posH - (ry == kBgRepeatRound ? unroundedH : tileH);
  double tileX = posX;
  double tileY = posY;
  if (pos) {
    if (pos->left.present) tileX += resolveBgLength(pos->left, availX);
    else if (pos->right.present) tileX += availX - resolveBgLength(pos->right, availX);
    if (pos->top.present) tileY += resolveBgLength(pos->top, availY);
    else if (pos->bottom.present) tileY += availY - resolveBgLength(pos->bottom, availY);
  }
  if (!std::isfinite(tileX) || !std::isfinite(tileY)) return 0;

  AxisTilePlan xPlan = planBgAxis(tileX - paintX, tileW, paintW, posW, posX - paintX, rx);
  AxisTilePlan yPlan = planBgAxis(tileY - paintY, tileH, paintH, posH, posY - paintY, ry);
  if (!xPlan.count || !yPlan.count) return false;

  out = {tileW, tileH, paintX + xPlan.first, xPlan.count, xPlan.step,
         paintY + yPlan.first, yPlan.count, yPlan.step};
  return true;
}

bool gradientHasBackgroundBoxes(int slot) {
  const auto& rec = recordForRead(slot);
  return !rec.bgOrigins.empty() || !rec.bgClips.empty();
}

bool backgroundHasTextClip(int slot) {
  const auto& clips = recordForRead(slot).bgClips;
  return std::any_of(clips.begin(), clips.end(), backgroundClipsText);
}

bool backgroundHasBorderAreaClip(int slot) {
  const auto& clips = recordForRead(slot).bgClips;
  return std::any_of(clips.begin(), clips.end(), backgroundClipsBorderArea);
}

bool gradientNeedsContentInsets(int slot) {
  const auto& rec = recordForRead(slot);
  const auto content = [](const auto& boxes) {
    return std::find(boxes.begin(), boxes.end(), BackgroundBox::Content) != boxes.end();
  };
  return content(rec.bgOrigins) || content(rec.bgClips);
}

BackgroundBox backgroundClip(int slot, int layer) {
  const auto& clips = recordForRead(slot).bgClips;
  if (clips.empty()) return BackgroundBox::Border;
  return layer < 0 ? clips.back() : clips[std::min(size_t(layer), clips.size() - 1)];
}

bool backgroundHasLocalAttachment(int slot) {
  return recordForRead(slot).localAttachment;
}

std::span<const int> fixedBackgroundSlots() { return g_fixedSlots; }

BackgroundViewport fixedBackgroundViewport(int slot, double width, double height) {
  using namespace peach_scene;
  if (!recordForRead(slot).fixedAttachment) return {};
  if (!recordForRead(slot).canvas) {
    for (int current = slot; current >= 0; current = geometryInts(current)[kParent])
      if (transformActive(current)) return {};
  }
  double left, top;
  absolutePosition(slot, true, left, top, false, stickyTranslateY);
  return {-left, -top, width, height};
}

bool backgroundSetScrollExtent(int slot, const std::array<double, 2>& extent) {
  if (!backgroundHasLocalAttachment(slot)) return false;
  auto& current = recordForWrite(slot).backgroundScrollExtent;
  if (current == extent) return false;
  current = extent;
  return true;
}

bool backgroundSetCanvas(int slot, std::optional<BackgroundCanvas> canvas) {
  if (recordForRead(slot).canvas == canvas) return false;
  auto& record = recordForWrite(slot);
  if (record.canvas.has_value() != canvas.has_value()) ++record.revision;
  record.canvas = canvas;
  return true;
}

BackgroundScroll backgroundScroll(int slot, double width, double height, const double* offset) {
  const auto& record = recordForRead(slot);
  if (record.canvas) return {width, height, offset[0], offset[1]};
  const auto& extent = record.backgroundScrollExtent;
  if (extent[0] == 0 && extent[1] == 0) return {};
  return {std::max(width, extent[0]), std::max(height, extent[1]), offset[0], offset[1]};
}

static GradientSlotRecord::Attachment backgroundAttachment(const GradientSlotRecord& record, int layer) {
  const auto& attachments = record.attachments;
  if (attachments.empty()) return GradientSlotRecord::Scroll;
  return layer < 0 ? attachments.back() : attachments[size_t(layer) % attachments.size()];
}

const double* backgroundLayerClip(int slot, int layer, double width, double height,
                                  const double* border, const double* content,
                                  const BackgroundScroll& scroll, double* adjusted) {
  if (recordForRead(slot).canvas) return nullptr;
  const auto box = backgroundClip(slot, layer);
  const auto* insets = backgroundBoxInsets(box, border, content);
  if (!scroll.active() || backgroundAttachment(recordForRead(slot), layer) != GradientSlotRecord::Local)
    return box == BackgroundBox::Padding || box == BackgroundBox::Content ? insets : nullptr;
  adjusted[0] = std::max(border[0], insets[0] - scroll.top);
  adjusted[1] = std::max(border[1], insets[1] + scroll.left + width - scroll.width);
  adjusted[2] = std::max(border[2], insets[2] + scroll.top + height - scroll.height);
  adjusted[3] = std::max(border[3], insets[3] - scroll.left);
  return adjusted;
}

[[clang::noinline]] bool backgroundTilePlan(int slot, size_t layer, double x, double y, double w, double h,
                        const double* border, const double* content, GradientTilePlan& out,
                        double imageWidth, double imageHeight, const BackgroundScroll& scroll,
                        const ImageIntrinsicSize* vector, const BackgroundViewport& viewport) {
  const auto& record = recordForRead(slot);
  const auto& origins = record.bgOrigins;
  const auto originBox = origins.empty() ? BackgroundBox::Padding : origins[layer % origins.size()];
  if (viewport.width > 0 && viewport.height > 0 &&
      backgroundAttachment(record, layer) == GradientSlotRecord::Fixed) {
    double adjusted[4];
    const auto* clip = backgroundLayerClip(slot, layer, w, h, border, content, scroll, adjusted);
    if (!clip) clip = backgroundBoxInsets(BackgroundBox::Border, border, content);
    return gradientTilePlan(slot, layer, x + clip[3], y + clip[0], w - clip[3] - clip[1],
        h - clip[0] - clip[2], viewport.left - clip[3], viewport.top - clip[0],
        w - viewport.left - viewport.width - clip[1], h - viewport.top - viewport.height - clip[2],
        out, false, imageWidth, imageHeight, vector);
  }
  if (const auto& canvas = record.canvas) {
    const auto* insets = backgroundBoxInsets(originBox, canvas->border.data(), canvas->content.data());
    const double left = canvas->x + insets[3] - scroll.left;
    const double top = canvas->y + insets[0] - scroll.top;
    return gradientTilePlan(slot, layer, x, y, w, h, left, top,
        w - canvas->width - left + insets[1] + insets[3],
        h - canvas->height - top + insets[0] + insets[2], out, false, imageWidth, imageHeight, vector);
  }
  const auto* origin = backgroundBoxInsets(originBox, border, content);
  double adjusted[4];
  const auto* clip = backgroundLayerClip(slot, layer, w, h, border, content, scroll, adjusted);
  if (!clip) clip = backgroundBoxInsets(BackgroundBox::Border, border, content);
  const bool local = scroll.active() && backgroundAttachment(record, layer) == GradientSlotRecord::Local;
  const double left = local ? scroll.left : 0, top = local ? scroll.top : 0;
  const double right = local ? w - scroll.width + left : 0;
  const double bottom = local ? h - scroll.height + top : 0;
  return gradientTilePlan(slot, layer, x + clip[3], y + clip[0], w - clip[3] - clip[1],
      h - clip[0] - clip[2], origin[3] - clip[3] - left, origin[0] - clip[0] - top,
      origin[1] - clip[1] + right, origin[2] - clip[2] + bottom, out, false, imageWidth, imageHeight, vector);
}

}  // namespace peach_style_store

using namespace peach_style_store;

extern "C" {

EMSCRIPTEN_KEEPALIVE int peach_gradient_layer_count(int slot) {
  return static_cast<int>(gradientLayerCount(slot));
}

// a layer's stops resolved for the scheme from `offset`, up to 25 after the
// stop count in word 0: each its rgba rounded as a css rgba() carries it, then
// its location. -1 for no such layer. offset 0 resolves the stops and later
// offsets page through that resolution
int peach_gradient_read_stops(int slot, int layer, int dark, int offset) {
  const auto& rec = recordForRead(slot);
  const size_t totalLayers = gradientLayerCount(slot);
  if (layer < 0 || static_cast<size_t>(layer) >= totalLayers) return -1;
  static std::vector<ResolvedStop> stops;
  if (offset == 0) {
    const auto& target = (layer == 0 && rec.hasPresentedLayer && rec.presentedLayer) ? *rec.presentedLayer : rec.layers[layer];
    resolveLayerStops(target, dark != 0, stops);
  }
  double* out = outputBuffer();
  const int total = static_cast<int>(stops.size());
  out[0] = total;
  const int count = offset < 0 ? 0 : std::max(0, std::min(total - offset, 25));
  for (int i = 0; i < count; ++i) {
    const ResolvedStop& stop = stops[offset + i];
    double* at = out + 1 + i * 5;
    for (int c = 0; c < 3; ++c)
      at[c] = std::clamp(std::round(static_cast<double>(stop.rgba[c]) * 255 * 10000) / 10000, 0.0, 255.0);
    at[3] = std::clamp(std::round(static_cast<double>(stop.rgba[3]) * 10000) / 10000, 0.0, 1.0);
    at[4] = stop.t;
  }
  return count;
}

EMSCRIPTEN_KEEPALIVE int peach_gradient_plan_layer_tile(
    int slot, int layer, double x, double y, double w, double h,
    double borderL, double borderT, double borderR, double borderB) {
  GradientTilePlan plan;
  if (layer < 0 || !gradientTilePlan(slot, layer, x, y, w, h, borderL, borderT, borderR, borderB, plan))
    return 0;
  double* out = outputBuffer();
  out[0] = plan.tileW; out[1] = plan.tileH;
  out[2] = plan.firstX; out[3] = plan.countX; out[4] = plan.stepX;
  out[5] = plan.firstY; out[6] = plan.countY; out[7] = plan.stepY;
  return 1;
}

}  // extern "C"
