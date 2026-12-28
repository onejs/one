#include "text_style.h"
#include "style_entries.h"
#include "style_policy.h"
#include "style_store.h"
#include "../scene_slots.h"
#include "../../paint/boundary_policy.h"
#include "../../paint/paint_facts.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);
extern "C" peach_status peach_style_evaluate(const uint8_t* record, size_t len);

namespace peach_style_store {

namespace {

constexpr peach_style_entry emptyTextStyle[] = {
  {field("fontSize"), PEACH_STYLE_UNSET, {}},
  {field("lineHeight"), PEACH_STYLE_UNSET, {}},
  {field("numberOfLines"), PEACH_STYLE_UNSET, {}},
  {field("letterSpacing"), PEACH_STYLE_UNSET, {}},
  {field("textShadowRadius"), PEACH_STYLE_UNSET, {}},
  {field("fontStyle"), PEACH_STYLE_UNSET, {}},
  {field("textAlign"), PEACH_STYLE_UNSET, {}},
  {field("textDecorationLine"), PEACH_STYLE_UNSET, {}},
  {field("textDecorationStyle"), PEACH_STYLE_UNSET, {}},
  {field("textDecorationThickness"), PEACH_STYLE_UNSET, {}},
  {field("textUnderlineOffset"), PEACH_STYLE_UNSET, {}},
  {field("textTransform"), PEACH_STYLE_UNSET, {}},
  {field("textAlignVertical"), PEACH_STYLE_UNSET, {}},
  {field("writingDirection"), PEACH_STYLE_UNSET, {}},
  {field("fontFamily"), PEACH_STYLE_UNSET, {}},
  {field("fontVariationSettings"), PEACH_STYLE_UNSET, {}},
  {field("_hyphenationLocale"), PEACH_STYLE_UNSET, {}},
  {field("_hyphenationFactor"), PEACH_STYLE_UNSET, {}},
  {field("fontWeight"), PEACH_STYLE_UNSET, {}},
  {field("fontVariant"), PEACH_STYLE_UNSET, {}},
  {field("textDecorationColor"), PEACH_STYLE_UNSET, {}},
  {field("textShadowColor"), PEACH_STYLE_UNSET, {}},
  {field("textShadowOffset"), PEACH_STYLE_UNSET, {}},
  {field("includeFontPadding"), PEACH_STYLE_UNSET, {}},
  {PEACH_FIELD_wordBreak, PEACH_STYLE_UNSET, {}},
  {PEACH_FIELD_overflowWrap, PEACH_STYLE_UNSET, {}},
  {PEACH_FIELD_textWrapStyle, PEACH_STYLE_UNSET, {}},
  {field("_minimumScaleFactor"), PEACH_STYLE_UNSET, {}},
};

TextRecord g_scratch;

std::string lowercaseTrimmed(const char* src, size_t len) {
  size_t start = 0;
  while (start < len && std::isspace(static_cast<unsigned char>(src[start]))) ++start;
  size_t end = len;
  while (end > start && std::isspace(static_cast<unsigned char>(src[end - 1]))) --end;
  std::string out;
  out.reserve(end - start);
  for (size_t i = start; i < end; ++i) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(src[i]))));
  }
  return out;
}

bool parseFontWeightText(const char* src, size_t len, double& out) {
  const std::string lower = lowercaseTrimmed(src, len);
  if (lower.empty()) return false;
  if (lower == "normal" || lower == "regular") {
    out = 400.0;
    return true;
  }
  if (lower == "bold") {
    out = 700.0;
    return true;
  }
  if (lower == "ultralight" || lower == "ultra-light" || lower == "thin") {
    out = lower == "thin" ? 100.0 : 200.0;
    return true;
  }
  if (lower == "light") {
    out = 300.0;
    return true;
  }
  if (lower == "medium") {
    out = 500.0;
    return true;
  }
  if (lower == "semibold" || lower == "semi-bold" || lower == "demibold") {
    out = 600.0;
    return true;
  }
  if (lower == "heavy" || lower == "extrabold" || lower == "extra-bold") {
    out = 800.0;
    return true;
  }
  if (lower == "black") {
    out = 900.0;
    return true;
  }
  char* endPtr = nullptr;
  const double parsed = std::strtod(lower.c_str(), &endPtr);
  if (endPtr == lower.c_str() || *endPtr != '\0' || !std::isfinite(parsed)) return false;
  if (parsed < 1.0 || parsed > 1000.0) return false;
  out = parsed;
  return true;
}

}  // namespace

namespace {
std::span<const std::string_view> enumMembers(uint32_t f) {
  static constexpr std::string_view font[] = {"normal", "italic"};
  static constexpr std::string_view align[] = {"left", "center", "right", "justify", "start", "end", "auto"};
  static constexpr std::string_view line[] = {"none", "underline", "line-through", "underline line-through"};
  static constexpr std::string_view decoration[] = {"solid", "double", "dotted", "dashed"};
  static constexpr std::string_view transform[] = {"none", "uppercase", "lowercase", "capitalize"};
  static constexpr std::string_view vertical[] = {"auto", "top", "bottom", "center"};
  static constexpr std::string_view direction[] = {"auto", "ltr", "rtl"};
  static constexpr std::string_view wordBreak[] = PEACH_ENUM_wordBreak_NAMES;
  static constexpr std::string_view overflowWrap[] = PEACH_ENUM_overflowWrap_NAMES;
  static constexpr std::string_view wrapStyle[] = PEACH_ENUM_textWrapStyle_NAMES;
  switch (f) {
    case PEACH_FIELD_wordBreak: return wordBreak;
    case PEACH_FIELD_overflowWrap: return overflowWrap;
    case PEACH_FIELD_textWrapStyle: return wrapStyle;
    case field("fontStyle"): return font;
    case field("textAlign"): return align;
    case field("textDecorationLine"): return line;
    case field("textDecorationStyle"): return decoration;
    case field("textTransform"): return transform;
    case field("textAlignVertical"): return vertical;
    case field("writingDirection"): return direction;
    default: return {};
  }
}

bool textLength(uint32_t field) {
  return field == peach_style_store::field("fontSize") ||
         field == peach_style_store::field("lineHeight") ||
         field == peach_style_store::field("letterSpacing") ||
         field == peach_style_store::field("textShadowRadius");
}

bool decorationLength(uint32_t f) {
  return f == field("textDecorationThickness") || f == field("textUnderlineOffset");
}

bool isColor(uint32_t f) {
  return f == field("textDecorationColor") || f == field("textShadowColor");
}
}  // namespace

bool textStyleOwns(uint32_t f) {
  return !enumMembers(f).empty() || isColor(f) || textLength(f) || decorationLength(f) ||
         f == field("fontFamily") || f == field("fontWeight") || f == field("fontVariant") ||
         f == field("fontVariationSettings") ||
         f == field("textShadowOffset") || f == field("includeFontPadding") ||
         f == field("numberOfLines") || f == field("_hyphenationLocale") ||
         f == field("_hyphenationFactor") || f == field("_minimumScaleFactor");
}

bool textStyleValid(const peach_style_entry* entry, size_t count) {
  if (entry->unit == PEACH_STYLE_UNSET) return count == 1;
  const uint32_t f = entry->field;
  if (f == field("numberOfLines")) return entry->unit == PEACH_STYLE_NUMBER;
  if (f == field("fontFamily") || f == field("fontVariationSettings") ||
      f == field("_hyphenationLocale"))
    return entry->unit == PEACH_STYLE_TEXT;
  if (f == field("_hyphenationFactor") || f == field("_minimumScaleFactor"))
    return entry->unit == PEACH_STYLE_NUMBER && std::isfinite(entry->value[0]);
  if (decorationLength(f))
    return entry->unit == PEACH_STYLE_POINT || entry->unit == PEACH_STYLE_PERCENT;
  if (f == field("fontWeight") || textLength(f)) return isStyleScalar(*entry);
  if (f == field("textShadowOffset") || f == field("fontVariant")) {
    if (entry->unit == PEACH_STYLE_LIST) {
      const bool offset = f == field("textShadowOffset");
      if (offset && entry->value[0] != 2) return false;
      const auto* end = entry + count;
      for (const auto* item = entry + 1; item < end; item += styleSpan<false>(item, end - item)) {
        if (!isStyleScalar(*item) || (!offset && item->unit == PEACH_STYLE_NUMBER)) return false;
      }
      return true;
    }
    if (f == field("textShadowOffset")) return entry->unit == PEACH_STYLE_NUMBER;
  }
  if (isColor(f)) return isStyleColor(*entry, true);
  const auto members = enumMembers(f);
  if (!members.empty() && entry->unit == PEACH_STYLE_TEXT) return true;
  if (entry->unit != PEACH_STYLE_NUMBER) return false;
  const double value = entry->value[0];
  const size_t limit = f == field("fontVariant") ? 64 : f == field("includeFontPadding") ? 2 : members.size();
  return value >= 0 && value < limit && std::floor(value) == value;
}

void textStyleSet(DerivedStyleRecords* styles, const peach_style_entry* entry, size_t count) {
  TextRecord& r = styles ? writeDerivedStyle(styles->text) : g_scratch;
  const auto members = enumMembers(entry->field);
  const int ordinal = members.empty() ? -1 : styleOrdinal(*entry, members);
  const bool present = entry->unit != PEACH_STYLE_UNSET && (members.empty() || ordinal >= 0);
  const double value = present ? (members.empty() ? entry->value[0] : ordinal) : 0;
  const auto validLength = [&](bool nonnegative, bool& authored, double fallback = 0) {
    const double length = styleScalar(*entry, 0);
    authored = std::isfinite(length) && (!nonnegative || length >= 0);
    return authored ? length : fallback;
  };
  switch (entry->field) {
    case PEACH_FIELD_wordBreak: r.wordBreak = value; return;
    case PEACH_FIELD_overflowWrap: r.overflowWrap = value; return;
    case PEACH_FIELD_textWrapStyle: r.wrapStyle = value; return;
    case field("fontFamily"):
      r.fontFamily = present ? std::string(styleText(*entry)) : std::string{};
      r.hasFontFamily = !r.fontFamily.empty();
      return;
    case field("fontVariationSettings"):
      r.fontVariationSettings = present ? std::string(styleText(*entry)) : std::string{};
      return;
    case field("_hyphenationLocale"):
      r.hyphenationLocale = present ? std::string(styleText(*entry)) : std::string{};
      return;
    case field("_hyphenationFactor"):
      r.hyphenationFactor = present ? std::optional(value) : std::nullopt;
      return;
    case field("_minimumScaleFactor"):
      r.minimumScaleFactor = present ? std::optional(value) : std::nullopt;
      return;
    case field("fontWeight"):
      r.hasFontWeight = entry->unit == PEACH_STYLE_NUMBER && value >= 1 && value <= 1000;
      r.fontWeight = r.hasFontWeight ? value : 400;
      if (entry->unit == PEACH_STYLE_TEXT) {
        const auto text = styleText(*entry);
        r.fontWeight = 400;
        r.hasFontWeight = parseFontWeightText(text.data(), text.size(), r.fontWeight);
      }
      return;
    case field("fontSize"):
      r.fontSize = validLength(true, r.hasFontSize, 14);
      return;
    case field("fontStyle"):
      r.hasFontStyle = present;
      r.fontStyle = static_cast<int>(value);
      return;
    case field("fontVariant"):
      r.hasFontVariant = present;
      if (entry->unit == PEACH_STYLE_LIST) {
        constexpr std::string_view names[] = {
          "small-caps", "oldstyle-nums", "lining-nums", "tabular-nums", "proportional-nums", "cv09", "c2sc",
        };
        r.fontVariantMask = 0;
        const auto* end = entry + count;
        for (const auto* item = entry + 1; item < end; item += styleSpan<false>(item, end - item)) {
          const int bit = styleOrdinal(*item, names);
          if (bit >= 0) r.fontVariantMask |= 1u << bit;
        }
      } else r.fontVariantMask = static_cast<uint32_t>(value);
      return;
    case field("lineHeight"):
      r.lineHeight = validLength(true, r.hasLineHeight);
      return;
    case field("numberOfLines"):
      r.numberOfLines = std::clamp(value, 0.0, double(INT32_MAX));
      return;
    case field("letterSpacing"):
      r.letterSpacing = validLength(false, r.hasLetterSpacing);
      return;
    case field("textAlign"): {
      constexpr int codes[]{1, 3, 2, 4, 5, 6, 0};
      r.hasTextAlign = present;
      r.textAlign = present ? codes[static_cast<int>(value)] : 0;
      return;
    }
    case field("textDecorationLine"):
      r.hasDecorationLine = present;
      r.decorationLine = static_cast<int>(value);
      return;
    case field("textDecorationStyle"):
      r.hasDecorationStyle = present;
      r.decorationStyle = static_cast<int>(value);
      return;
    case field("textDecorationThickness"):
    case field("textUnderlineOffset"): {
      auto& length = entry->field == field("textDecorationThickness")
          ? r.decorationThickness : r.underlineOffset;
      length = present ? peach_block::Length{
          static_cast<float>(value), entry->unit == PEACH_STYLE_PERCENT
              ? peach_block::kPercent : peach_block::kPoint} : peach_block::Length{};
      return;
    }
    case field("textTransform"):
      r.hasTextTransform = present;
      r.textTransform = static_cast<int>(value);
      return;
    case field("textShadowOffset"): {
      if (entry->unit == PEACH_STYLE_LIST) {
        const auto* x = entry + 1;
        const auto* y = x + styleSpan<false>(x, count - 1);
        const double dx = styleScalar(*x, 0);
        const double dy = styleScalar(*y, 0);
        r.hasShadowOffset = std::isfinite(dx) || std::isfinite(dy);
        r.shadowOffsetX = std::isfinite(dx) ? dx : 0;
        r.shadowOffsetY = std::isfinite(dy) ? dy : 0;
      } else {
        r.hasShadowOffset = present;
        r.shadowOffsetX = value;
        r.shadowOffsetY = present ? entry->value[1] : 0;
      }
      return;
    }
    case field("textShadowRadius"):
      r.shadowRadius = validLength(true, r.hasShadowRadius);
      return;
    case field("includeFontPadding"):
      r.hasIncludeFontPadding = present;
      r.includeFontPadding = !present || value != 0;
      return;
    case field("textAlignVertical"):
      r.hasTextAlignVertical = present;
      r.textAlignVertical = static_cast<int>(value);
      return;
    case field("writingDirection"):
      r.hasWritingDirection = present;
      r.writingDirection = static_cast<int>(value);
      return;
    default: break;
  }
  const bool decoration = entry->field == field("textDecorationColor");
  (decoration ? r.hasDecorationColor : r.hasShadowColor) = present;
  readStyleColorPalette(*entry, decoration ? r.decorationColors : r.shadowColors);
}

const TextRecord& textStyleRecord(int slot) {
  return slot < 0 ? g_scratch : readDerivedStyle(slot, &DerivedStyleRecords::text);
}

const float* textDecorationColor(const TextRecord& record, bool dark) {
  return record.decorationColors[2 * int(peach_paint::policyContext.increaseContrast) + int(dark)];
}

void textDamageOutsets(int slot, bool numericText, DamageOutsets& outsets) {
  static const TextRecord empty;
  const auto& text = slot < -1 ? empty : textStyleRecord(slot);
  if (numericText) {
    const double radius = ((text.fontSize * 25.943) / 144) * 3;
    const double roll = ((text.fontSize * 61.904) / 144) * 1.2;
    outsets.expand(radius, radius + roll, radius, radius + roll);
  }
  if (text.hasShadowColor && (text.shadowRadius != 0 || text.hasShadowOffset))
    outsets.blur(text.shadowOffsetX, text.shadowOffsetY, (text.shadowRadius / 2) * 3);
}

double textFontSize(int slot) { return slot < 0 ? 14 : textStyleRecord(slot).fontSize; }

bool textShadowSet(int slot) {
  const auto& text = textStyleRecord(slot);
  return text.shadowRadius != 0 || text.hasShadowOffset;
}

TextStyleSummary textStyleSummary(int slot) {
  const auto& text = textStyleRecord(slot);
  return {
    text.hasFontSize ? std::optional(text.fontSize) : std::nullopt,
    text.hasFontWeight ? std::optional(text.fontWeight) : std::nullopt,
    text.hasLineHeight ? std::optional(text.lineHeight) : std::nullopt,
    text.fontFamily,
    text.hasTextAlign && text.textAlign == 3,
  };
}

std::string_view textFontVariationSettings(int slot) {
  return textStyleRecord(slot).fontVariationSettings;
}

double textLineLimit(int slot, double paragraphLines) {
  return std::isnan(paragraphLines) ? textStyleRecord(slot).numberOfLines : paragraphLines;
}

peach_status evaluateTextScratch(const uint8_t* entries, size_t bytes) {
  g_scratch = {};
  return bytes ? peach_style_evaluate(entries, bytes) : PEACH_OK;
}

}  // namespace peach_style_store

extern "C" int peach_text_style_commit(
    int slot, const peach_style_entry* entries, uint32_t bytes, int sample) {
  using namespace peach_style_store;
  constexpr unsigned family = 8, needsClear = 1, present = 1u << 8, sampled = 1u << 9;
  if (slot < 0) return evaluateTextScratch(reinterpret_cast<const uint8_t*>(entries), bytes);
  if (bytes)
    return peach_core_scene::stageStyleFamily(slot, entries, bytes, family | present | (sample ? sampled : 0));
  if (!peach_style_family_cache(slot, family, needsClear)) return PEACH_OK;
  return peach_core_scene::stageStyleFamily(slot, emptyTextStyle, sizeof emptyTextStyle, family);
}

bool peach_style_store::stageTextStyle(int slot, const peach_paint::PaintStyleFacts& style) {
  using namespace peach_paint;
  if (style.laneIdentity) return false;
  std::array<const PaintValue*, std::size(emptyTextStyle)> values{};
  bool present = false;
  bool sampled = style.flags & kAnimatedStyle;
  for (const auto& key : style.keys) {
    if (!textStyleOwns(key.field)) continue;
    if (key.flags & (kKeyAccessor | kKeyLive)) return false;
    if (key.flags & kKeyObject) {
      if (!(key.flags & kKeySnapshot)) return false;
      if (key.field == field("textShadowOffset") && key.value.kind == kObject) {
        if (key.value.get("width").kind > kBoolean || key.value.get("height").kind > kBoolean)
          return false;
        sampled = true;
      } else if (isColor(key.field)) {
        if (!plainPaintColorVariants(key)) return false;
      } else if (key.field != field("fontVariant") || key.value.kind != kArray) return false;
    } else if (key.value.kind > kBoolean || (isColor(key.field) && key.value.kind == kBoolean)) {
      return false;
    }
    if (!key.value.defined()) continue;
    const auto* entry = std::find_if(std::begin(emptyTextStyle), std::end(emptyTextStyle),
        [&](const auto& field) { return field.field == key.field; });
    if (entry == std::end(emptyTextStyle)) continue;
    values[entry - std::begin(emptyTextStyle)] = &key.value;
    present = true;
  }
  if (!present) return peach_text_style_commit(slot, nullptr, 0, 0) == PEACH_OK;

  std::vector<peach_style_entry> entries;
  entries.reserve(std::size(emptyTextStyle));
  for (size_t i = 0; i < values.size(); ++i) {
    const auto id = emptyTextStyle[i].field;
    const bool color = isColor(id);
    if (color && values[i] && values[i]->kind == kObject) {
      appendDynamicPaintStyleColor(entries, id, values[i]->get("dynamic"));
      continue;
    }
    entries.push_back(emptyTextStyle[i]);
    if (!values[i]) continue;
    const auto& value = *values[i];
    auto& entry = entries.back();
    const bool scalar = id == field("fontWeight") || textLength(id);
    if (id == field("fontVariant") && value.kind == kArray && !value.elements.empty()) {
      entry.unit = PEACH_STYLE_LIST;
      entry.value[0] = value.elements.size();
      for (const auto& variant : value.elements) {
        if (variant.isString()) appendStyleText(entries, 0, variant.text);
        else entries.push_back({0, PEACH_STYLE_UNSET, {}});
      }
    } else if (id == field("textShadowOffset") && value.kind == kObject) {
      entry.unit = PEACH_STYLE_LIST;
      entry.value[0] = 2;
      for (const char* axis : {"width", "height"}) {
        const auto& length = value.get(axis);
        if (length.isString()) appendStyleText(entries, 0, length.text);
        else if (length.isNumber() && std::isfinite(length.number))
          entries.push_back({0, PEACH_STYLE_NUMBER, {length.number}});
        else entries.push_back({0, PEACH_STYLE_UNSET, {}});
      }
    } else if (value.kind == kString &&
        (scalar || color || id == field("fontFamily") || id == field("fontVariationSettings") ||
         id == field("_hyphenationLocale") ||
         !enumMembers(id).empty())) {
      entry.unit = PEACH_STYLE_TEXT;
      entry.value[0] = value.text.size();
      const size_t start = entries.size();
      entries.resize(start + (value.text.size() + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
      std::memcpy(entries.data() + start, value.text.data(), value.text.size());
    } else if (value.kind == kNumber && color) {
      entry.unit = PEACH_STYLE_ARGB;
      entry.value[0] = peach_style_policy::unsignedColor(value.number);
    } else if ((value.kind == kNumber && (scalar || id == field("numberOfLines") ||
                 id == field("_hyphenationFactor") || id == field("_minimumScaleFactor")) &&
                std::isfinite(value.number)) ||
        (value.kind == kBoolean && id == field("includeFontPadding"))) {
      entry.unit = PEACH_STYLE_NUMBER;
      entry.value[0] = value.number;
    }
  }
  return peach_text_style_commit(slot, entries.data(), entries.size() * sizeof(peach_style_entry),
      sampled) == PEACH_OK;
}

extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_text_style_inspect(int slot) {
  const auto text = peach_style_store::textStyleSummary(slot);
  double* out = peach_style_store::outputBuffer();
  out[0] = text.size.value_or(NAN);
  out[1] = text.weight.value_or(NAN);
  out[2] = text.lineHeight.value_or(NAN);
  out[3] = text.centered;
  out[4] = reinterpret_cast<uintptr_t>(text.family.data());
  out[5] = text.family.size();
  return reinterpret_cast<uintptr_t>(out);
}

extern "C" void peach_text_style_read(int slot, int dark) {
  using namespace peach_style_store;
  const TextRecord& r = textStyleRecord(slot);
  double* out = outputBuffer();
  out[kTOutHasFontSize] = r.hasFontSize ? 1.0 : 0.0;
  out[kTOutFontSize] = r.fontSize;
  out[kTOutHasFontWeight] = r.hasFontWeight ? 1.0 : 0.0;
  out[kTOutFontWeight] = r.fontWeight;
  out[kTOutHasFontStyle] = r.hasFontStyle ? 1.0 : 0.0;
  out[kTOutFontStyle] = static_cast<double>(r.fontStyle);
  out[kTOutHasFontVariant] = r.hasFontVariant ? 1.0 : 0.0;
  out[kTOutFontVariantMask] = static_cast<double>(r.fontVariantMask);
  out[kTOutHasLineHeight] = r.hasLineHeight ? 1.0 : 0.0;
  out[kTOutLineHeight] = r.lineHeight;
  out[kTOutHasLetterSpacing] = r.hasLetterSpacing ? 1.0 : 0.0;
  out[kTOutLetterSpacing] = r.letterSpacing;
  out[kTOutHasTextAlign] = r.hasTextAlign ? 1.0 : 0.0;
  out[kTOutTextAlign] = static_cast<double>(r.textAlign);
  out[kTOutHasDecorationLine] = r.hasDecorationLine ? 1.0 : 0.0;
  out[kTOutDecorationLine] = static_cast<double>(r.decorationLine);
  out[kTOutHasDecorationColor] = r.hasDecorationColor ? 1.0 : 0.0;
  const int scheme = 2 * int(peach_paint::policyContext.increaseContrast) + int(dark != 0);
  const float* decColor = textDecorationColor(r, dark != 0);
  for (int i = 0; i < 4; ++i) out[kTOutDecorationR + i] = decColor[i];
  out[kTOutHasDecorationStyle] = r.hasDecorationStyle ? 1.0 : 0.0;
  out[kTOutDecorationStyle] = static_cast<double>(r.decorationStyle);
  out[kTOutHasTextTransform] = r.hasTextTransform ? 1.0 : 0.0;
  out[kTOutTextTransform] = static_cast<double>(r.textTransform);
  out[kTOutHasShadowColor] = r.hasShadowColor ? 1.0 : 0.0;
  const float* shColor = r.shadowColors[scheme];
  for (int i = 0; i < 4; ++i) out[kTOutShadowR + i] = shColor[i];
  out[kTOutHasShadowOffset] = r.hasShadowOffset ? 1.0 : 0.0;
  out[kTOutShadowOffsetX] = r.shadowOffsetX;
  out[kTOutShadowOffsetY] = r.shadowOffsetY;
  out[kTOutHasShadowRadius] = r.hasShadowRadius ? 1.0 : 0.0;
  out[kTOutShadowRadius] = r.shadowRadius;
  out[kTOutHasIncludeFontPadding] = r.hasIncludeFontPadding ? 1.0 : 0.0;
  out[kTOutIncludeFontPadding] = r.includeFontPadding ? 1.0 : 0.0;
  out[kTOutHasTextAlignVertical] = r.hasTextAlignVertical ? 1.0 : 0.0;
  out[kTOutTextAlignVertical] = static_cast<double>(r.textAlignVertical);
  out[kTOutHasWritingDirection] = r.hasWritingDirection ? 1.0 : 0.0;
  out[kTOutWritingDirection] = static_cast<double>(r.writingDirection);
  out[kTOutHasFontFamily] = r.hasFontFamily ? 1.0 : 0.0;
  out[kTOutFontFamilyLen] = r.hasFontFamily ? static_cast<double>(r.fontFamily.size()) : 0.0;
}

extern "C" uintptr_t peach_text_family_ptr(int slot) {
  const auto& r = peach_style_store::textStyleRecord(slot);
  return r.hasFontFamily ? reinterpret_cast<uintptr_t>(r.fontFamily.data()) : 0;
}
