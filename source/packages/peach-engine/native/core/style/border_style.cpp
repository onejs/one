#include "border_style.h"
#include "border_values.h"
#include "style_entries.h"
#include "style_policy.h"
#include "style_sample_fields.h"
#include "style_store.h"
#include "../scene_slots.h"
#include "../../paint/boundary_policy.h"
#include "../../paint/box_geometry.h"
#include "../../paint/paint_facts.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);

namespace peach_style_store {

using namespace border;

namespace {
std::span<const std::string_view> enumMembers(uint32_t f) {
  static constexpr std::string_view direction[] = {"inherit", "ltr", "rtl"};
  static constexpr std::string_view writingDirection[] = {"auto", "ltr", "rtl"};
  static constexpr std::string_view style[] = {"solid", "dotted", "dashed", "double"};
  static constexpr std::string_view curve[] = {"circular", "continuous"};
  switch (f) {
    case field("direction"): return direction;
    case field("writingDirection"): return writingDirection;
    case field("borderStyle"): return style;
    case field("borderCurve"): return curve;
    default: return {};
  }
}
}  // namespace

bool stageBorderStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags) {
  using namespace peach_paint;
  if (!sampleFlags && (style.laneIdentity || (style.flags & kAnimatedStyle))) return false;
  bool present = false;
  const auto safe = [&](uint32_t field, bool color) {
    const auto* key = style.key(field);
    if (!key) return true;
    if (!sampleFlags)
      present |= field != peach_style_store::field("writingDirection") && key->value.defined();
    return sampleFlags || (!(key->flags & (kKeyAccessor | kKeyLive)) &&
        (!(key->flags & kKeyObject) || (color && plainPaintColorVariants(*key))));
  };
  for (const auto [id, flags] : borderSampleFields)
    if (!safe(id, flags & SampleColor)) return false;
  if (sampleFlags) present = sampleFlags & 16;
  constexpr unsigned family = 2, needsClear = 1, authoredPresence = 1u << 8, sampled = 1u << 9;
  if (!present && !peach_style_family_cache(slot, family, needsClear)) return true;
  std::vector<peach_style_entry> entries;
  entries.reserve(std::size(borderSampleFields));
  for (const auto [id, flags] : borderSampleFields) {
    if (flags & SampleColor) continue;
    entries.push_back({id, PEACH_STYLE_UNSET, {}});
    const auto* key = present ? style.key(id) : nullptr;
    if (!key || !key->value.defined()) continue;
    const auto& value = key->value;
    auto& entry = entries.back();
    if (id == field("_coreAnimationShadowPath") && value.kind == kArray) {
      if (value.elements.size() != 5) return false;
      entry.unit = PEACH_STYLE_NUMBERS;
      entry.value[0] = 5;
      const size_t start = entries.size();
      entries.resize(start + 1);
      double path[5];
      for (size_t index = 0; index < 5; ++index) path[index] = value.elements[index].number;
      std::memcpy(entries.data() + start, path, sizeof(path));
    } else if ((id == field("_squircle") && value.kind != kNumber) || id == field("_coreAnimationShadowPath")) {
      entry.unit = PEACH_STYLE_NUMBER;
      entry.value[0] = id == field("_coreAnimationShadowPath") || value.truthy();
    } else if (const auto members = enumMembers(id); !members.empty()) {
      if (value.kind != kString) continue;
      const int ordinal = styleOrdinal(value.text, members);
      if (ordinal >= 0) {
        entry.unit = PEACH_STYLE_NUMBER;
        entry.value[0] = ordinal;
      }
    } else if (value.kind == kNumber && std::isfinite(value.number)) {
      entry.unit = PEACH_STYLE_NUMBER;
      entry.value[0] = value.number;
    } else if (value.kind == kString && id != field("_squircleSmoothing")) {
      entry.unit = PEACH_STYLE_TEXT;
      entry.value[0] = double(value.text.size());
      const size_t start = entries.size();
      entries.resize(start + (value.text.size() + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
      if (!value.text.empty()) std::memcpy(entries.data() + start, value.text.data(), value.text.size());
    }
  }
  for (const auto [id, flags] : borderSampleFields) {
    if (!(flags & SampleColor)) continue;
    const auto* key = style.key(id);
    if (key && present) {
      if (const auto* variants = plainPaintColorVariants(*key)) {
        appendDynamicPaintStyleColor(entries, id, *variants);
        continue;
      }
      if (sampleFlags) {
        appendPaintStyleColor(entries, id, key->value);
        continue;
      }
    }
    entries.push_back({id, PEACH_STYLE_UNSET, {}});
    if (!key || key->value.kind == kUndefined || key->value.kind == kNull) continue;
    const auto& value = key->value;
    const auto color = value.kind == kNumber ? peach_style_policy::rgba(value.number) :
        value.kind == kString ? peach_style_policy::cssColor(value.text) : peach_style_policy::Value{};
    auto& entry = entries.back();
    if (color.kind == PEACH_SERVICE_ARRAY) {
      entry.unit = PEACH_STYLE_NUMBER;
      for (unsigned channel = 0; channel < 4; ++channel) entry.value[channel] = color.items[channel].number;
    }
  }
  return peach_core_scene::stageStyleFamily(slot, entries.data(), entries.size() * sizeof(peach_style_entry),
      family | (present ? authoredPresence | (sampleFlags & 1 ? sampled : 0) : 0)) == PEACH_OK;
}

namespace {

constexpr int kColorCount = 7;

int alphaByte(float alpha) {
  if (!std::isfinite(alpha)) return 0;
  return static_cast<int>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
}

struct AuthoredColor {
  struct Channels {
    float rgba[2][4]{};
    int alpha[2]{};
  };
  bool present = false;
  Channels normal;
  std::shared_ptr<const Channels> highContrast;

  const Channels& channels(bool contrast) const {
    return contrast && highContrast ? *highContrast : normal;
  }

  void assign(const peach_style_entry& entry) {
    if (entry.unit == PEACH_STYLE_UNSET) {
      *this = {};
      return;
    }
    present = true;
    float colors[4][4]{};
    if (entry.unit == PEACH_STYLE_DARK) {
      std::copy_n(normal.rgba[0], 4, colors[0]);
      std::copy_n(channels(true).rgba[0], 4, colors[2]);
    }
    readStyleColorPalette(entry, colors);
    const auto assignChannels = [&](Channels& target, int first) {
      for (int dark = 0; dark < 2; ++dark) {
        const auto& color = colors[first + dark];
        std::copy_n(color, 4, target.rgba[dark]);
        target.alpha[dark] = alphaByte(color[3]);
      }
    };
    assignChannels(normal, 0);
    if (std::equal(colors[0], colors[0] + 4, colors[2]) &&
        std::equal(colors[1], colors[1] + 4, colors[3])) {
      highContrast.reset();
    } else {
      auto accessible = std::make_shared<Channels>();
      assignChannels(*accessible, 2);
      highContrast = std::move(accessible);
    }
  }
};

}  // namespace

struct BorderRecord {
  double widths[7]{absent, absent, absent, absent, absent, absent, absent};
  double radii[9]{absent, absent, absent, absent, absent, absent, absent, absent, absent};
  using RadiusLengths = std::array<double, 4>;
  using CssRadii = std::array<std::optional<RadiusLengths>, CornerCount>;
  std::shared_ptr<CssRadii> cssRadii;
  std::shared_ptr<CornerCurvatures> cssCurvatures;
  // [all, top, right, bottom, left, start, end]
  AuthoredColor colors[kColorCount]{};
  bool rtl = false;
  int strokeCode = 0;
  int borderCurve = 0;
  bool squircle = false;
  bool maskedCorners = false;
  double smoothing = 1.0;
  int shadowPathState = 0;
  double shadowPath[5]{0, 0, 0, 0, 0};
  AuthoredColor background;

  // resolved edges in [top, right, bottom, left] and corners in [tl, tr, br, bl]
  double yogaWidths[5]{absent, absent, absent, absent, absent};
  double resolvedWidths[4]{0, 0, 0, 0};
  double resolvedRadii[4]{0, 0, 0, 0};
  AuthoredColor rawSideColors[4]{};
  AuthoredColor paintSideColors[4]{};
  bool uniformColor[2]{true, true};
  bool uniformWidth = true;
  bool caColorsMatch[2]{true, true};
  bool hasNonZeroRadius = false;
  bool hasVisible[2][2]{};

  double squircleShape() const {
    return maskedCorners ? peach_box::kMaskedContinuous : smoothing;
  }
};

namespace {

BorderRecord g_scratch;
std::unordered_map<int, DerivedStyleRecords> presentedBorders;

const BorderRecord& recordForRead(int slot) {
  if (!presentedBorders.empty()) {
    const auto presented = presentedBorders.find(slot);
    if (presented != presentedBorders.end()) return *presented->second.border;
  }
  return slot < 0 ? g_scratch : readDerivedStyle(slot, &DerivedStyleRecords::border);
}

AuthoredColor defaultBlackColor() {
  AuthoredColor c;
  c.present = true;
  for (int dark = 0; dark < 2; ++dark) {
    c.normal.alpha[dark] = 255;
    c.normal.rgba[dark][3] = 1;
  }
  return c;
}

bool sameColor(const AuthoredColor& a, const AuthoredColor& b, bool contrast) {
  const auto& left = a.channels(contrast);
  const auto& right = b.channels(contrast);
  for (int dark = 0; dark < 2; ++dark)
    if (!std::equal(left.rgba[dark], left.rgba[dark] + 4, right.rgba[dark])) return false;
  return true;
}

// react native compares processed colors, so two spellings of one color match
bool sideColorsMatch(const AuthoredColor& a, const AuthoredColor& b, bool contrast) {
  if (!a.present || !b.present) return a.present == b.present;
  return sameColor(a, b, contrast);
}

void resolveRecord(BorderRecord& r) {
  const double* w = r.widths;
  r.yogaWidths[All] = w[All];
  r.yogaWidths[Top] = w[Top];
  r.yogaWidths[Right] = resolveWidth(w, Right, r.rtl);
  r.yogaWidths[Bottom] = w[Bottom];
  r.yogaWidths[Left] = resolveWidth(w, Left, r.rtl);

  for (int i = 0; i < 4; ++i) {
    r.resolvedWidths[i] = widthWithFallback(r.yogaWidths[i + Top], w[All]);
  }
  r.uniformWidth = r.resolvedWidths[0] == r.resolvedWidths[1] &&
      r.resolvedWidths[1] == r.resolvedWidths[2] && r.resolvedWidths[2] == r.resolvedWidths[3];

  const double* rad = r.radii;
  r.resolvedRadii[0] = resolveRadius(rad, TopLeft, r.rtl ? 6 : 5);
  r.resolvedRadii[1] = resolveRadius(rad, TopRight, r.rtl ? 5 : 6);
  r.resolvedRadii[2] = resolveRadius(rad, BottomRight, r.rtl ? 7 : 8);
  r.resolvedRadii[3] = resolveRadius(rad, BottomLeft, r.rtl ? 8 : 7);
  r.hasNonZeroRadius = r.resolvedRadii[0] > 0.001 || r.resolvedRadii[1] > 0.001 ||
      r.resolvedRadii[2] > 0.001 || r.resolvedRadii[3] > 0.001;

  const AuthoredColor black = defaultBlackColor();
  bool hasContrast = false;
  for (int i = 0; i < 4; ++i) {
    const auto& color = resolveColor(r.colors, i + 1, r.rtl,
                                    [](const AuthoredColor& color) { return color.present; });
    r.rawSideColors[i] = color;
    r.paintSideColors[i] = color.present ? color : black;
    hasContrast |= bool(color.highContrast);
  }
  for (int contrast = 0; contrast <= int(hasContrast); ++contrast) {
    r.uniformColor[contrast] = std::all_of(r.paintSideColors + 1, r.paintSideColors + 4,
        [&](const auto& side) { return sameColor(r.paintSideColors[0], side, contrast); });
    r.caColorsMatch[contrast] = std::all_of(r.rawSideColors + 1, r.rawSideColors + 4,
        [&](const auto& side) { return sideColorsMatch(r.rawSideColors[0], side, contrast); });
    r.hasVisible[contrast][0] = r.hasVisible[contrast][1] = false;
    for (int side = 0; side < 4; ++side) {
      if (!(r.resolvedWidths[side] > 0)) continue;
      const auto& color = r.paintSideColors[side].channels(contrast);
      r.hasVisible[contrast][0] |= color.alpha[0] > 0;
      r.hasVisible[contrast][1] |= color.alpha[1] > 0;
    }
  }
  if (!hasContrast) {
    r.uniformColor[1] = r.uniformColor[0];
    r.caColorsMatch[1] = r.caColorsMatch[0];
    std::copy_n(r.hasVisible[0], 2, r.hasVisible[1]);
  }
}

bool caDrawsImpl(const BorderRecord& r, int clips, double tl, double tr, double br, double bl,
                 double w, double h, int dark) {
  const double radii[4] = {tl, tr, br, bl};
  if (!peach_box::radiiCircular(radii, w, h)) return false;
  if (r.strokeCode != 0) return false;
  if (!r.uniformWidth) return false;
  const bool contrast = peach_paint::policyContext.increaseContrast;
  if (!r.caColorsMatch[contrast]) return false;
  if (r.resolvedWidths[0] == 0 || clips != 0) return true;
  if (!r.rawSideColors[0].present) return false;
  const int alpha = r.rawSideColors[0].channels(contrast).alpha[dark != 0];
  return alpha == 0;
}

}  // namespace

namespace {

bool isColor(uint32_t f) { return colorIndex(f) >= 0 || f == field("backgroundColor"); }

double scalarValue(const peach_style_entry& entry) {
  if (entry.unit == PEACH_STYLE_UNSET) return absent;
  if (entry.unit == PEACH_STYLE_NUMBER) return entry.value[0];
  std::string_view text = styleText(entry);
  constexpr std::string_view whitespace[] = {
      " ", "\t", "\n", "\r", "\v", "\f", "\xc2\xa0", "\xe1\x9a\x80",
      "\xe2\x80\x80", "\xe2\x80\x81", "\xe2\x80\x82", "\xe2\x80\x83",
      "\xe2\x80\x84", "\xe2\x80\x85", "\xe2\x80\x86", "\xe2\x80\x87",
      "\xe2\x80\x88", "\xe2\x80\x89", "\xe2\x80\x8a", "\xe2\x80\xa8",
      "\xe2\x80\xa9", "\xe2\x80\xaf", "\xe2\x81\x9f", "\xe3\x80\x80", "\xef\xbb\xbf"};
  bool trimmed;
  do {
    trimmed = false;
    for (const auto space : whitespace) {
      if (text.size() >= space.size() && text.substr(0, space.size()) == space) {
        text.remove_prefix(space.size());
        trimmed = true;
      }
      if (text.size() >= space.size() && text.substr(text.size() - space.size()) == space) {
        text.remove_suffix(space.size());
        trimmed = true;
      }
    }
  } while (trimmed);
  const bool pixels = text.size() >= 2 && text.substr(text.size() - 2) == "px";
  if (text.empty()) return 0;
  if (!pixels && text.size() > 2 && text[0] == '0') {
    const char prefix = text[1];
    const int base = prefix == 'x' || prefix == 'X' ? 16 : prefix == 'b' || prefix == 'B' ? 2
        : prefix == 'o' || prefix == 'O' ? 8 : 0;
    if (base) {
      const int width = base == 16 ? 4 : base == 8 ? 3 : 1;
      int bits = (4 - ((text.size() - 2) * width) % 4) % 4;
      int pending = 0;
      std::string hexadecimal = "0x";
      for (size_t i = 2; i < text.size(); ++i) {
        const char c = text[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
            : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0 || digit >= base) return absent;
        pending = (pending << width) | digit;
        bits += width;
        if (bits >= 4) {
          bits -= 4;
          hexadecimal += "0123456789abcdef"[(pending >> bits) & 15];
          pending &= (1 << bits) - 1;
        }
      }
      hexadecimal += "p0";
      const double value = std::strtod(hexadecimal.c_str(), nullptr);
      return std::isfinite(value) ? value : absent;
    }
  }
  size_t end = text[0] == '+' || text[0] == '-' ? 1 : 0;
  size_t digits = 0;
  while (end < text.size() && text[end] >= '0' && text[end] <= '9') { ++end; ++digits; }
  if (end < text.size() && text[end] == '.') {
    ++end;
    while (end < text.size() && text[end] >= '0' && text[end] <= '9') { ++end; ++digits; }
  }
  if (!digits) return absent;
  if (end < text.size() && (text[end] == 'e' || text[end] == 'E')) {
    size_t exponent = end + 1;
    if (exponent < text.size() && (text[exponent] == '+' || text[exponent] == '-')) ++exponent;
    const size_t start = exponent;
    while (exponent < text.size() && text[exponent] >= '0' && text[exponent] <= '9') ++exponent;
    if (exponent != start) end = exponent;
  }
  if (!pixels && end != text.size()) return absent;
  const double value = std::strtod(std::string(text.substr(0, end)).c_str(), nullptr);
  return std::isfinite(value) ? value : absent;
}

}  // namespace

bool borderStyleOwns(uint32_t f) {
  return widthIndex(f) >= 0 || radiusIndex(f) >= 0 || isColor(f) || !enumMembers(f).empty() ||
         f == field("_cssCornerShapes") || f == field("_squircle") || f == field("_squircleSmoothing") ||
         f == field("_coreAnimationShadowPath");
}

bool borderStyleValid(const peach_style_entry* entries, size_t count) {
  if (!entries || !count) return false;
  const peach_style_entry& entry = *entries;
  // a null path (1), or a path's x, y, width, height and corner radius
  if (entry.field == field("_coreAnimationShadowPath")) {
    if (entry.unit == PEACH_STYLE_UNSET) return count == 1;
    if (entry.unit == PEACH_STYLE_NUMBER) return entry.value[0] == 1 && count == 1;
    if (entry.unit != PEACH_STYLE_NUMBERS || entry.value[0] != 5 || count < 2) return false;
    const double* nums = styleNumbers(entry);
    for (int i = 0; i < 5; ++i)
      if (!std::isfinite(nums[i])) return false;
    return true;
  }
  if (entry.unit == PEACH_STYLE_UNSET) return count == 1;
  if (entry.field == field("_cssCornerShapes"))
    return count == 1 && entry.unit == PEACH_STYLE_NUMBER && std::ranges::all_of(entry.value,
        [](double power) { return power >= 0.001 && power <= 1000; });
  if (isColor(entry.field)) return isStyleColor(entry, true);
  const auto members = enumMembers(entry.field);
  if (entry.unit == PEACH_STYLE_TEXT)
    return !members.empty() || widthIndex(entry.field) >= 0 || radiusIndex(entry.field) >= 0;
  if (count != 1) return false;
  if (const int corner = radiusIndex(entry.field);
      corner >= 0 && corner < CornerCount && entry.unit == PEACH_STYLE_POINT) return true;
  if (entry.unit != PEACH_STYLE_NUMBER) return false;
  const double value = entry.value[0];
  if (!members.empty())
    return value >= 0 && value < members.size() && std::floor(value) == value;
  return true;
}

void borderStyleSet(DerivedStyleRecords* styles, const peach_style_entry& entry) {
  BorderRecord& r = styles ? writeDerivedStyle(styles->border) : g_scratch;
  const bool unset = entry.unit == PEACH_STYLE_UNSET;
  const double value = unset ? absent : entry.value[0];
  if (const int w = widthIndex(entry.field); w >= 0) {
    r.widths[w] = scalarValue(entry);
    return;
  }
  if (const int c = radiusIndex(entry.field); c >= 0) {
    if (c < CornerCount && entry.unit == PEACH_STYLE_POINT) {
      writeDerivedStyle(r.cssRadii)[c] = std::to_array(entry.value);
      r.radii[c] = absent;
    } else {
      if (c < CornerCount && r.cssRadii) {
        writeDerivedStyle(r.cssRadii)[c].reset();
        if (std::ranges::none_of(*r.cssRadii, [](const auto& radius) { return radius.has_value(); }))
          r.cssRadii.reset();
      }
      const double radius = scalarValue(entry);
      r.radii[c] = radius < 0 ? 0 : radius;
    }
    return;
  }
  switch (entry.field) {
    case field("direction"):
    case field("writingDirection"): r.rtl = styleOrdinal(entry, enumMembers(entry.field)) == 2; return;
    case field("_cssCornerShapes"):
      if (unset || std::ranges::all_of(entry.value, [](double power) { return power == 2; })) {
        r.cssCurvatures.reset();
        return;
      }
      std::copy_n(entry.value, 4, writeDerivedStyle(r.cssCurvatures).begin());
      return;
    // solid, dotted, dashed as native-paint.ts strokeStyleCode numbers them
    case field("borderStyle"): {
      const int ordinal = styleOrdinal(entry, enumMembers(entry.field));
      r.strokeCode = border::strokeCode(ordinal);
      return;
    }
    case field("borderCurve"): r.borderCurve = styleOrdinal(entry, enumMembers(entry.field)) == 1; return;
    case field("_squircle"):
      r.squircle = !unset && value != 0;
      r.maskedCorners = !unset && value == peach_box::kMaskedContinuous;
      return;
    case field("_squircleSmoothing"):
      r.smoothing = unset ? 1.0 : std::min(1.0, std::max(0.0, value));
      return;
    case field("_coreAnimationShadowPath"):
      r.shadowPathState = unset ? 0 : entry.unit == PEACH_STYLE_NUMBERS ? 2 : 1;
      if (r.shadowPathState == 2) std::copy_n(styleNumbers(entry), 5, r.shadowPath);
      return;
    case field("backgroundColor"):
      r.background.assign(entry);
      return;
    default: break;
  }
  if (const int idx = colorIndex(entry.field); idx >= 0) r.colors[idx].assign(entry);
}

bool cssHasCornerGeometry(int slot) {
  const auto& record = recordForRead(slot);
  return record.cssRadii || record.cssCurvatures;
}

void borderStyleResolve(DerivedStyleRecords* styles) {
  if (styles && !styles->border) return;
  resolveRecord(styles ? *styles->border : g_scratch);
}

void presentBorderStyle(int slot, std::span<const peach_style_entry> entries) {
  auto& presentation = presentedBorders[slot];
  const auto* style = authoredDerivedStyles(slot);
  presentation.border = style ? style->border : nullptr;
  for (const auto& entry : entries) borderStyleSet(&presentation, entry);
  borderStyleResolve(&presentation);
  markStyleRecordSlot(slot, kStyleFamilyPresentedBorder);
}

void retireBorderPresentation(int slot) {
  if (presentedBorders.erase(slot)) unmarkStyleRecordSlot(slot, kStyleFamilyPresentedBorder);
}

void yogaBorderWidths(int slot, double widths[5]) {
  std::copy_n(recordForRead(slot).yogaWidths, 5, widths);
}
namespace {
int logicalCorner(size_t i, bool rtl) {
  static constexpr int ltr[4] = {5, 6, 8, 7};
  static constexpr int mirrored[4] = {6, 5, 7, 8};
  return rtl ? mirrored[i] : ltr[i];
}
}

std::optional<CornerRadii> cssCornerRadii(int slot, double width, double height, bool allowScalar) {
  const auto& record = recordForRead(slot);
  CornerRadii result;
  if (!record.cssRadii) {
    if (!allowScalar) return {};
    double smallest = std::numeric_limits<double>::infinity(), largest = 0;
    for (size_t i = 0; i < result.size(); ++i) {
      const auto radius = resolveRadius(record.radii, i + TopLeft, logicalCorner(i, record.rtl));
      smallest = std::min(smallest, radius);
      largest = std::max(largest, radius);
      result[i] = {radius, radius};
    }
    if (!record.cssCurvatures && (smallest == largest || largest <= std::min(width, height) / 2)) return {};
  } else {
    for (size_t i = 0; i < result.size(); ++i) {
      const size_t corner = i + TopLeft;
      const int logical = logicalCorner(i, record.rtl);
      const auto& radius = (*record.cssRadii)[corner];
      if (!radius) {
        if (std::isfinite(record.radii[corner])) {
          result[i] = {record.radii[corner], record.radii[corner]};
          continue;
        }
        if (std::isfinite(record.radii[logical])) {
          result[i] = {record.radii[logical], record.radii[logical]};
          continue;
        }
      }
      const auto& lengths = radius ? radius : (*record.cssRadii)[AllCorners];
      if (!lengths) {
        const auto scalar = resolveRadius(record.radii, corner, logical);
        result[i] = {scalar, scalar};
        continue;
      }
      const auto& r = *lengths;
      const double x = r[0] + r[1] * width, y = r[2] + r[3] * height;
      result[i] = x > 0 && y > 0 ? CornerRadius{x, y} : CornerRadius{};
    }
  }
  const auto fit = [](double extent, double sum) {
    return extent <= 0 ? 0.0 : sum > extent ? extent / sum : 1.0;
  };
  const double scale = std::min({
    fit(width, result[0].width + result[1].width),
    fit(width, result[3].width + result[2].width),
    fit(height, result[0].height + result[3].height),
    fit(height, result[1].height + result[2].height),
  });
  for (auto& corner : result) {
    corner.width *= scale;
    corner.height *= scale;
  }
  return result;
}

const CornerCurvatures* cssCornerCurvatures(int slot) { return recordForRead(slot).cssCurvatures.get(); }

int borderShadowPath(int slot, double rect[5]) {
  const BorderRecord& r = recordForRead(slot);
  std::copy_n(r.shadowPath, 5, rect);
  return r.shadowPathState;
}

bool borderHasShadowPath(int slot) {
  return recordForRead(slot).shadowPathState == 2;
}

bool shadowCastsFromPath(int slot, bool dark) {
  const BorderRecord& r = recordForRead(slot);
  if (r.shadowPathState != 0) return r.shadowPathState == 2;
  return r.background.channels(peach_paint::policyContext.increaseContrast).alpha[dark] == 255;
}

bool borderFillVisible(int slot) {
  const auto& r = recordForRead(slot);
  const auto& color = r.background.channels(peach_paint::policyContext.increaseContrast);
  return color.alpha[0] > 0 || color.alpha[1] > 0;
}

bool borderSquircle(int slot) { return recordForRead(slot).squircle; }
bool borderCurveContinuous(int slot) { return recordForRead(slot).borderCurve == 1; }
bool borderContinuousCorners(int slot) {
  const auto& record = recordForRead(slot);
  return record.squircle || record.borderCurve == 1;
}

std::array<double, 4> borderCornerRadii(int slot) {
  const auto& r = recordForRead(slot).resolvedRadii;
  return {r[0], r[1], r[2], r[3]};
}

const float* authoredBorderColor(int slot, bool dark) {
  const auto& color = recordForRead(slot).colors[0];
  return color.channels(peach_paint::policyContext.increaseContrast).rgba[dark];
}

const float* authoredBackgroundColor(int slot, bool dark) {
  const auto& color = recordForRead(slot).background;
  return color.present
      ? color.channels(peach_paint::policyContext.increaseContrast).rgba[dark]
      : nullptr;
}

bool borderHasFill(int slot) { return recordForRead(slot).background.present; }

BorderBox borderBox(int slot, bool dark) {
  const BorderRecord& r = recordForRead(slot);
  const bool contrast = peach_paint::policyContext.increaseContrast;
  BorderBox box;
  std::copy_n(r.resolvedRadii, 4, box.radii);
  std::copy_n(r.resolvedWidths, 4, box.widths);
  for (int side = 0; side < 4; ++side)
    std::copy_n(r.paintSideColors[side].channels(contrast).rgba[dark], 4, box.colors[side]);
  std::copy_n(r.background.channels(contrast).rgba[dark], 4, box.fill);
  box.hasFill = r.background.present;
  box.strokeCode = r.strokeCode;
  box.uniformColor = r.uniformColor[contrast];
  const AuthoredColor& top = r.rawSideColors[0];
  box.topRawAlpha = top.present ? top.channels(contrast).alpha[dark] : 0;
  return box;
}

}  // namespace peach_style_store

extern "C" EMSCRIPTEN_KEEPALIVE void peach_border_read(int slot, int dark) {
  using namespace peach_style_store;
  const BorderRecord& r = recordForRead(slot);
  const bool contrast = peach_paint::policyContext.increaseContrast;
  const bool darkScheme = dark != 0;
  double* out = outputBuffer();
  for (int i = 0; i < 4; ++i) out[kOutRadiusTL + i] = r.resolvedRadii[i];
  for (int i = 0; i < 4; ++i) out[kOutWidthTop + i] = r.resolvedWidths[i];
  for (int i = 0; i < 5; ++i) out[kOutYogaAll + i] = r.yogaWidths[i];
  out[kOutStrokeCode] = r.strokeCode;
  out[kOutUniformColor] = r.uniformColor[contrast] ? 1.0 : 0.0;
  out[kOutHasVisibleBorder] = r.hasVisible[contrast][darkScheme] ? 1.0 : 0.0;
  out[kOutContinuousCorners] = borderContinuousCorners(slot);
  out[kOutSquircle] = r.squircle ? 1.0 : 0.0;
  out[kOutSmoothing] = r.squircleShape();
  out[kOutHasNonZeroRadius] = r.hasNonZeroRadius ? 1.0 : 0.0;
  for (int side = 0; side < 4; ++side) {
    const float* rgba = r.paintSideColors[side].channels(contrast).rgba[darkScheme];
    for (int ch = 0; ch < 4; ++ch) out[kOutColorTopR + side * 4 + ch] = rgba[ch];
  }
  out[kOutTopRawAlphaByte] = r.rawSideColors[0].present
      ? static_cast<double>(r.rawSideColors[0].channels(contrast).alpha[darkScheme])
      : 0.0;
  out[kOutIsUniformWidth] = r.uniformWidth ? 1.0 : 0.0;
  out[kOutRawBorderRadius] = r.radii[0];
  out[kOutBgAlphaByte] = static_cast<double>(r.background.channels(contrast).alpha[darkScheme]);
  out[kOutShadowPathState] = static_cast<double>(r.shadowPathState);
}

double peach_style_store::borderSquircleShape(int slot, int part, const double radii[4], double w,
                                              double h, bool dark) {
  const BorderRecord& r = recordForRead(slot);
  if (r.squircle) return r.squircleShape();
  if (r.borderCurve != 1 || part == 4) return -1.0;
  if (!peach_box::radiiCircular(radii, w, h)) return -1.0;
  if (part == 0) return 1.0;
  if (part == 3) return shadowCastsFromPath(slot, dark) ? -1.0 : 1.0;
  return caDrawsImpl(r, part == 2 ? 1 : 0, radii[0], radii[1], radii[2], radii[3], w, h, dark)
             ? 1.0
             : -1.0;
}

bool peach_style_store::borderCoreAnimationDraws(int slot, bool clips, const double radii[4],
                                                 double w, double h, bool dark) {
  return caDrawsImpl(recordForRead(slot), clips ? 1 : 0, radii[0], radii[1], radii[2], radii[3],
                     w, h, dark);
}
