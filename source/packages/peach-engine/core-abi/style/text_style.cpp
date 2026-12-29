#include "text_style.h"
#include "../../native/core/style/slot_records.h"
#include "../../native/layout/block_layout.h"
#include "../mount/stream.h"
#include "../text/text_record.h"

#include <cmath>
#include <cstring>
#include <deque>
#include <string_view>
#include <unordered_map>
#include <vector>

using namespace peach_core_impl;

namespace {
bool sameDouble(double a, double b) {
  return a == b || (std::isnan(a) && std::isnan(b));
}
bool sameFloat(float a, float b) {
  return a == b || (std::isnan(a) && std::isnan(b));
}
bool sameLength(peach_block::Length a, peach_block::Length b) {
  return a.unit == b.unit && sameFloat(a.value, b.value);
}
bool sameTextFace(const TextFace& a, const TextFace& b) {
  if (a.set != b.set || a.fontStyle != b.fontStyle || a.fontFamily != b.fontFamily ||
      a.fontVariationSettings != b.fontVariationSettings || a.fontVariant != b.fontVariant ||
      a.textAlign != b.textAlign || a.textAlignLast != b.textAlignLast ||
      a.textDecorationLine != b.textDecorationLine || a.textDecorationStyle != b.textDecorationStyle ||
      a.textTransform != b.textTransform || a.includeFontPadding != b.includeFontPadding ||
      a.fontSmoothing != b.fontSmoothing ||
      a.textAlignVertical != b.textAlignVertical || a.writingDirection != b.writingDirection ||
      a.whiteSpace != b.whiteSpace || a.wrapStyle != b.wrapStyle ||
      a.wordBreak != b.wordBreak || a.overflowWrap != b.overflowWrap || a.hyphens != b.hyphens ||
      a.lineClamp != b.lineClamp || a.ellipsizes != b.ellipsizes ||
      a.allowFontScaling != b.allowFontScaling || a.dynamicTypeRamp != b.dynamicTypeRamp ||
      a.verticalAlign != b.verticalAlign)
    return false;
  if (!sameDouble(a.fontWeight, b.fontWeight) || !sameDouble(a.lineHeight, b.lineHeight) ||
      !sameDouble(a.letterSpacing, b.letterSpacing) || !sameDouble(a.wordSpacing, b.wordSpacing) ||
      !sameDouble(a.verticalOffset, b.verticalOffset) ||
      !sameDouble(a.textShadowOffsetX, b.textShadowOffsetX) ||
      !sameDouble(a.textShadowOffsetY, b.textShadowOffsetY) ||
      !sameDouble(a.textShadowRadius, b.textShadowRadius) ||
      !sameDouble(a.maxFontSizeMultiplier, b.maxFontSizeMultiplier))
    return false;
  if (!sameLength(a.textIndent, b.textIndent) ||
      !sameLength(a.textDecorationThickness, b.textDecorationThickness) ||
      !sameLength(a.textUnderlineOffset, b.textUnderlineOffset))
    return false;
  for (int i = 0; i < 4; ++i) {
    if (!sameFloat(a.textDecorationColor[i], b.textDecorationColor[i]) ||
        !sameFloat(a.textFillColor[i], b.textFillColor[i]) ||
        !sameFloat(a.textShadowColor[i], b.textShadowColor[i]))
      return false;
  }
  return true;
}
uint64_t hashDouble(double v) {
  uint64_t bits = 0;
  if (!std::isnan(v)) {
    const double norm = v == 0.0 ? 0.0 : v;
    std::memcpy(&bits, &norm, sizeof bits);
  }
  return bits;
}
size_t hashTextFace(const TextFace& f) {
  auto mix = [](uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
  };
  uint64_t h = f.set;
  h = mix(h, hashDouble(f.fontWeight));
  h = mix(h, hashDouble(f.lineHeight));
  h = mix(h, hashDouble(f.letterSpacing));
  h = mix(h, hashDouble(f.wordSpacing));
  h = mix(h, (uint64_t(f.fontStyle) << 32) | f.fontFamily);
  h = mix(h, (uint64_t(f.textAlign) << 32) | f.whiteSpace);
  h = mix(h, (uint64_t(f.textDecorationLine) << 32) | f.textTransform);
  h = mix(h, (uint64_t(f.fontVariant) << 32) | f.lineClamp);
  h = mix(h, (uint64_t(f.ellipsizes) << 16) | (uint64_t(f.wordBreak) << 8) | f.overflowWrap);
  h = mix(h, (uint64_t(f.fontSmoothing) << 32) | f.fontVariationSettings);
  h = mix(h, hashDouble(f.textShadowRadius));
  return static_cast<size_t>(h);
}
}  // namespace

struct peach_core_impl::TextStyles {
  peach_style_store::SlotPool<TextFace> owned;
  // stamped faces are shared across nodes with identical computed text styles
  std::deque<TextFace> interned;
  std::unordered_multimap<size_t, uint32_t> internedByHash;
  // 0 = default, >0 = interned[ref - 1], -1 = owned.find(slot)
  std::vector<int32_t> slotRef;
  const TextFace* lastStampedPtr = nullptr;
  uint32_t lastStampedId = 0;

  uint32_t intern(const TextFace& face) {
    if (lastStampedPtr == &face && lastStampedId > 0 && sameTextFace(interned[lastStampedId - 1], face))
      return lastStampedId;
    const size_t h = hashTextFace(face);
    const auto [begin, end] = internedByHash.equal_range(h);
    for (auto it = begin; it != end; ++it) {
      if (sameTextFace(interned[it->second - 1], face)) {
        lastStampedPtr = &face;
        lastStampedId = it->second;
        return it->second;
      }
    }
    interned.push_back(face);
    const uint32_t id = static_cast<uint32_t>(interned.size());
    internedByHash.emplace(h, id);
    lastStampedPtr = &face;
    lastStampedId = id;
    return id;
  }
};

namespace {
TextFace& faceAt(TextStyles* styles, peach_core*, int slot) {
  const size_t idx = static_cast<size_t>(slot);
  if (idx >= styles->slotRef.size()) styles->slotRef.resize(idx + 1, 0);
  const int32_t ref = styles->slotRef[idx];
  if (ref < 0) return styles->owned.write(slot);
  auto& out = styles->owned.write(slot);
  if (ref > 0) out = styles->interned[static_cast<size_t>(ref - 1)];
  styles->slotRef[idx] = -1;
  return out;
}

bool ordinal(double value, uint32_t count) {
  return value >= 0 && value < count && value == std::floor(value);
}

double fontWeight(std::string_view value) {
  if (value == "bold") return 700;
  if (value.size() == 3 && value.front() >= '1' && value.front() <= '9' &&
      value.substr(1) == "00") return (value.front() - '0') * 100;
  return 400;
}

bool fontVariantWhitespace(uint32_t code) {
  return (code >= 9 && code <= 13) || code == 0x20 || code == 0xa0 ||
      code == 0x1680 || (code >= 0x2000 && code <= 0x200a) ||
      code == 0x2028 || code == 0x2029 || code == 0x202f || code == 0x205f ||
      code == 0x3000 || code == 0xfeff;
}

uint32_t fontVariant(std::string_view value) {
  constexpr std::string_view variants[] = {
    "small-caps", "oldstyle-nums", "lining-nums", "tabular-nums", "proportional-nums",
    "stylistic-one", "stylistic-two", "stylistic-three", "stylistic-four", "stylistic-five",
    "stylistic-six", "stylistic-seven", "stylistic-eight", "stylistic-nine", "stylistic-ten",
    "stylistic-eleven", "stylistic-twelve", "stylistic-thirteen", "stylistic-fourteen",
    "stylistic-fifteen", "stylistic-sixteen", "stylistic-seventeen", "stylistic-eighteen",
    "stylistic-nineteen", "stylistic-twenty",
  };
  uint32_t bits = 0;
  const auto add = [&](std::string_view name) {
    for (size_t i = 0; i < std::size(variants); ++i)
      if (name == variants[i]) { bits |= 1u << (i + 1); break; }
  };
  const bool array = value.starts_with('a');
  size_t start = 1;
  for (size_t at = start; at < value.size();) {
    const size_t end = at;
    uint32_t code = static_cast<uint8_t>(value[at++]);
    if (code >= 0xc0) {
      const size_t count = code < 0xe0 ? 1 : code < 0xf0 ? 2 : 3;
      code &= (0x7f >> (count + 1));
      for (size_t i = 0; i < count; ++i)
        code = (code << 6) | (static_cast<uint8_t>(value[at++]) & 0x3f);
    }
    if (array ? code == 0 : fontVariantWhitespace(code)) {
      add(value.substr(start, end - start));
      start = at;
    }
  }
  add(value.substr(start));
  return bits;
}

uint32_t setBit(uint32_t field) {
  switch (field) {
    case PEACH_FIELD_color: return kSetColor;
    case PEACH_FIELD_textFillColor: return kSetFillColor;
    case PEACH_FIELD_fontSize: return kSetFontSize;
    case PEACH_FIELD_fontWeight: return kSetFontWeight;
    case PEACH_FIELD_fontStyle: return kSetFontStyle;
    case PEACH_FIELD_fontFamily: return kSetFontFamily;
    case PEACH_FIELD_fontVariationSettings: return kSetFontVariationSettings;
    case PEACH_FIELD_fontVariant: return kSetFontVariant;
    case PEACH_FIELD_lineHeight: return kSetLineHeight;
    case PEACH_FIELD_letterSpacing: return kSetLetterSpacing;
    case PEACH_FIELD_textAlign: return kSetTextAlign;
    case PEACH_FIELD_textDecorationLine: return kSetDecorationLine;
    case PEACH_FIELD_textDecorationColor: return kSetDecorationColor;
    case PEACH_FIELD_textDecorationStyle: return kSetDecorationStyle;
    case PEACH_FIELD_textTransform: return kSetTextTransform;
    case PEACH_FIELD_WebkitFontSmoothing: return kSetFontSmoothing;
    case PEACH_FIELD_textShadowColor: return kSetShadowColor;
    case PEACH_FIELD_textShadowOffset: return kSetShadowOffset;
    case PEACH_FIELD_textShadowRadius: return kSetShadowRadius;
    case PEACH_FIELD_writingDirection: return kSetWritingDirection;
    case PEACH_FIELD__allowFontScaling: return kSetAllowFontScaling;
    case PEACH_FIELD__maxFontSizeMultiplier: return kSetMaxFontSizeMultiplier;
    case PEACH_FIELD__dynamicTypeRamp: return kSetDynamicTypeRamp;
    default: return 0;
  }
}

// as core.cpp marks a layout field's node; a face change also lays out the
// inline formatting context the node is in
void markLayoutDirty(peach_core* core, int slot) {
  auto& node = core->cold[slot];
  if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
  node.layoutDirty = true;
  node.inlineDirty = true;
}
}  // namespace

TextStyles* peach_core_impl::textStylesCreate() { return new TextStyles; }
void peach_core_impl::textStylesDestroy(TextStyles* styles) { delete styles; }

bool peach_core_impl::textStyleOwns(const peach_closure_style_entry& entry) {
  switch (entry.field) {
    case PEACH_FIELD_textDecorationThickness:
    case PEACH_FIELD_textUnderlineOffset:
    case PEACH_FIELD_verticalAlign:
    case PEACH_FIELD_textIndent:
    case PEACH_FIELD_wordSpacing:
    case PEACH_FIELD_textAlignLast:
    case PEACH_FIELD_textWrapStyle:
    case PEACH_FIELD_wordBreak:
    case PEACH_FIELD_overflowWrap:
    case PEACH_FIELD_hyphens:
    case PEACH_FIELD__cssLineClamp:
      return peach_block::kInlineLayout;
    case PEACH_FIELD_color:
    case PEACH_FIELD_textFillColor:
    case PEACH_FIELD_fontSize:
    case PEACH_FIELD_fontWeight:
    case PEACH_FIELD_fontStyle:
    case PEACH_FIELD_fontFamily:
    case PEACH_FIELD_lineHeight:
    case PEACH_FIELD_letterSpacing:
    case PEACH_FIELD_textAlign:
    case PEACH_FIELD_textDecorationLine:
    case PEACH_FIELD_textDecorationColor:
    case PEACH_FIELD_textDecorationStyle:
    case PEACH_FIELD_textTransform:
    case PEACH_FIELD_WebkitFontSmoothing:
    case PEACH_FIELD_textShadowColor:
    case PEACH_FIELD_textShadowOffset:
    case PEACH_FIELD_textShadowRadius:
    case PEACH_FIELD_includeFontPadding:
    case PEACH_FIELD_textAlignVertical:
    case PEACH_FIELD_writingDirection:
    case PEACH_FIELD_whiteSpace:
    case PEACH_FIELD_textOverflow:
    case PEACH_FIELD_fontVariant:
    case PEACH_FIELD_fontVariationSettings:
    case PEACH_FIELD__allowFontScaling:
    case PEACH_FIELD__maxFontSizeMultiplier:
    case PEACH_FIELD__dynamicTypeRamp:
      return true;
    default:
      return false;
  }
}

bool peach_core_impl::textStyleValid(const peach_closure_style_entry& entry, std::string_view text) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  if (entry.unit == PEACH_STYLE_TEXT) {
    if (entry.field == PEACH_FIELD_fontWeight) return true;
    if (entry.field == PEACH_FIELD_fontVariant) return text.starts_with('a') || text.starts_with('s');
  }
  if (entry.field == PEACH_FIELD_fontFamily || entry.field == PEACH_FIELD_fontVariationSettings)
    return entry.unit == PEACH_STYLE_TEXT;
  if (entry.field == PEACH_FIELD_textAlignLast)
    return peach_block::kInlineLayout && entry.unit == peach_core_style::kUnitNumber &&
        ordinal(entry.value[0], PEACH_ENUM_textAlignLast_COUNT);
  if (entry.field == PEACH_FIELD_wordSpacing)
    return peach_block::kInlineLayout && entry.unit == peach_core_style::kUnitNumber &&
        std::isfinite(entry.value[0]);
  if (entry.field == PEACH_FIELD_textDecorationThickness || entry.field == PEACH_FIELD_textUnderlineOffset) {
    const bool thickness = entry.field == PEACH_FIELD_textDecorationThickness;
    return peach_block::kInlineLayout &&
        (entry.unit == peach_core_style::kUnitPoint || entry.unit == peach_core_style::kUnitPercent) &&
        std::isfinite(entry.value[0]) && (!thickness || entry.value[0] >= 0 ||
          (entry.unit == peach_core_style::kUnitPoint && entry.value[0] == -1));
  }
  if (entry.field == PEACH_FIELD_textIndent)
    return peach_block::kInlineLayout &&
        (entry.unit == peach_core_style::kUnitPoint || entry.unit == peach_core_style::kUnitPercent) &&
        std::isfinite(entry.value[0]);
  if (entry.field == PEACH_FIELD_verticalAlign) {
    if constexpr (!peach_block::kInlineLayout) return false;
    else {
      peach_inline::VerticalAlign align;
      double offset;
      return entry.unit == PEACH_STYLE_TEXT && peach_inline::parseVerticalAlign(text, align, offset);
    }
  }
  if (entry.field == PEACH_FIELD_color || entry.field == PEACH_FIELD_textFillColor ||
      entry.field == PEACH_FIELD_textDecorationColor ||
      entry.field == PEACH_FIELD_textShadowColor)
    return validColor(entry);

  if (entry.field == PEACH_FIELD_textShadowOffset) {
    return (entry.unit == peach_core_style::kUnitNumber || entry.unit == peach_core_style::kUnitPoint) &&
           std::isfinite(entry.value[0]) && std::isfinite(entry.value[1]);
  }

  if (entry.field == PEACH_FIELD_textShadowRadius) {
    return (entry.unit == peach_core_style::kUnitNumber || entry.unit == peach_core_style::kUnitPoint) &&
           std::isfinite(entry.value[0]) && entry.value[0] >= 0;
  }

  if (entry.unit != peach_core_style::kUnitNumber) return false;
  const double value = entry.value[0];
  if (!std::isfinite(value)) return false;

  switch (entry.field) {
    case PEACH_FIELD_fontSize: return value >= 0 && value <= 256;
    case PEACH_FIELD_fontWeight: return value >= 1 && value <= 1000;
    case PEACH_FIELD_fontStyle: return ordinal(value, PEACH_ENUM_fontStyle_COUNT);
    case PEACH_FIELD_textAlign: return ordinal(value, PEACH_ENUM_textAlign_COUNT);
    case PEACH_FIELD_letterSpacing: return true;
    case PEACH_FIELD_textDecorationLine: return ordinal(value, PEACH_ENUM_textDecorationLine_COUNT);
    case PEACH_FIELD_textDecorationStyle: return ordinal(value, PEACH_ENUM_textDecorationStyle_COUNT);
    case PEACH_FIELD_textTransform: return ordinal(value, PEACH_ENUM_textTransform_COUNT);
    case PEACH_FIELD_WebkitFontSmoothing: return ordinal(value, PEACH_ENUM_WebkitFontSmoothing_COUNT);
    case PEACH_FIELD_includeFontPadding:
    case PEACH_FIELD__allowFontScaling: return value == 0 || value == 1;
    // any number; under 1 the multiplier is uncapped
    case PEACH_FIELD__maxFontSizeMultiplier: return true;
    case PEACH_FIELD__dynamicTypeRamp: return ordinal(value, PEACH_ENUM__dynamicTypeRamp_COUNT);
    case PEACH_FIELD_textAlignVertical: return ordinal(value, PEACH_ENUM_textAlignVertical_COUNT);
    case PEACH_FIELD_writingDirection: return ordinal(value, PEACH_ENUM_writingDirection_COUNT);
    case PEACH_FIELD_fontVariant:
      return ordinal(value, kFontVariantMask + 1) && !(static_cast<uint32_t>(value) & ~kFontVariantMask);
    case PEACH_FIELD_whiteSpace: return ordinal(value, PEACH_ENUM_whiteSpace_COUNT);
    case PEACH_FIELD_textWrapStyle: return ordinal(value, PEACH_ENUM_textWrapStyle_COUNT);
    case PEACH_FIELD_hyphens: return ordinal(value, PEACH_ENUM_hyphens_COUNT);
    case PEACH_FIELD_wordBreak: return ordinal(value, PEACH_ENUM_wordBreak_COUNT);
    case PEACH_FIELD_overflowWrap: return ordinal(value, PEACH_ENUM_overflowWrap_COUNT);
    case PEACH_FIELD__cssLineClamp: return ordinal(value, INT32_MAX);
    case PEACH_FIELD_textOverflow: return ordinal(value, PEACH_ENUM_textOverflow_COUNT);
    default: return value >= 0;
  }
}

bool peach_core_impl::textStyle(TextStyles* styles, peach_core* core, int slot,
    const peach_closure_style_entry& entry) {
  if (core->table->slot(slot).kind == PEACH_NODE_TEXT) markTextDirty(core, slot);
  mountChanged(core, slot, kMountSelf);
  TextFace& face = faceAt(styles, core, slot);
  const TextFace defaults;
  const Cold cold;
  const bool unset = entry.unit == peach_core_style::kUnitUnset;
  const double value = entry.value[0];
  if (const uint32_t bit = setBit(entry.field)) face.set = unset ? face.set & ~bit : face.set | bit;
  switch (entry.field) {
    case PEACH_FIELD_color:
      for (int channel = 0; channel < 4; channel++)
        core->cold[slot].color[channel] = unset ? cold.color[channel] : static_cast<float>(entry.value[channel]);
      break;
    case PEACH_FIELD_textFillColor:
      for (int channel = 0; channel < 4; channel++)
        face.textFillColor[channel] = unset ? 0 : static_cast<float>(entry.value[channel]);
      break;
    case PEACH_FIELD_textAlign:
      face.textAlign = unset ? defaults.textAlign : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_textDecorationLine:
      face.textDecorationLine = unset ? defaults.textDecorationLine : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_textDecorationColor:
      for (int i = 0; i < 4; i++)
        face.textDecorationColor[i] = unset ? defaults.textDecorationColor[i] : static_cast<float>(entry.value[i]);
      break;
    case PEACH_FIELD_textDecorationStyle:
      face.textDecorationStyle = unset ? defaults.textDecorationStyle : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_textDecorationThickness:
    case PEACH_FIELD_textUnderlineOffset: {
      auto& length = entry.field == PEACH_FIELD_textDecorationThickness
          ? face.textDecorationThickness : face.textUnderlineOffset;
      length = unset ? peach_block::Length{} : peach_block::Length{
        static_cast<float>(value), entry.unit == peach_core_style::kUnitPercent
            ? peach_block::kPercent : peach_block::kPoint};
      break;
    }
    case PEACH_FIELD_textShadowColor:
      for (int i = 0; i < 4; i++)
        face.textShadowColor[i] = unset ? defaults.textShadowColor[i] : static_cast<float>(entry.value[i]);
      break;
    case PEACH_FIELD_textShadowOffset:
      face.textShadowOffsetX = unset ? defaults.textShadowOffsetX : entry.value[0];
      face.textShadowOffsetY = unset ? defaults.textShadowOffsetY : entry.value[1];
      break;
    case PEACH_FIELD_textShadowRadius:
      face.textShadowRadius = unset ? defaults.textShadowRadius : entry.value[0];
      break;
    case PEACH_FIELD_textAlignVertical:
      face.textAlignVertical = unset ? defaults.textAlignVertical : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_fontSize:
      core->cold[slot].fontSize = unset ? cold.fontSize : value;
      break;
    case PEACH_FIELD_fontWeight:
      face.fontWeight = unset ? defaults.fontWeight : entry.unit == PEACH_STYLE_TEXT
          ? fontWeight(atomString(core, static_cast<uint32_t>(value))) : value;
      break;
    case PEACH_FIELD_fontStyle:
      face.fontStyle = unset ? defaults.fontStyle : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_fontFamily:
      face.fontFamily = unset ? 0 : static_cast<uint32_t>(value);
      if (face.fontFamily) painterFontFamily(core, face.fontFamily);
      break;
    case PEACH_FIELD_fontVariationSettings:
      face.fontVariationSettings = unset ? 0 : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_lineHeight:
      face.lineHeight = unset ? defaults.lineHeight : value;
      break;
    case PEACH_FIELD_letterSpacing:
      face.letterSpacing = unset ? defaults.letterSpacing : value;
      break;
    case PEACH_FIELD_textTransform:
      face.textTransform = unset ? defaults.textTransform : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_WebkitFontSmoothing:
      face.fontSmoothing = unset ? defaults.fontSmoothing : static_cast<uint8_t>(value);
      break;
    case PEACH_FIELD_includeFontPadding:
      face.includeFontPadding = unset ? defaults.includeFontPadding : (value != 0);
      break;
    case PEACH_FIELD_writingDirection:
      face.writingDirection = unset ? defaults.writingDirection : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_fontVariant:
      face.fontVariant = unset ? defaults.fontVariant : entry.unit == PEACH_STYLE_TEXT
          ? fontVariant(atomString(core, static_cast<uint32_t>(value))) : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD__allowFontScaling:
      face.allowFontScaling = unset ? defaults.allowFontScaling : (value != 0);
      break;
    case PEACH_FIELD__maxFontSizeMultiplier:
      face.maxFontSizeMultiplier = unset ? defaults.maxFontSizeMultiplier : value;
      break;
    case PEACH_FIELD__dynamicTypeRamp:
      face.dynamicTypeRamp = unset ? defaults.dynamicTypeRamp : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_whiteSpace:
      face.whiteSpace = unset ? defaults.whiteSpace : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_textOverflow:
      face.ellipsizes = !unset && value == PEACH_ENUM_textOverflow_ellipsis;
      break;
    case PEACH_FIELD_textWrapStyle:
      face.wrapStyle = unset ? defaults.wrapStyle : static_cast<uint8_t>(value);
      break;
    case PEACH_FIELD_wordBreak:
      face.wordBreak = unset ? defaults.wordBreak : static_cast<uint8_t>(value);
      break;
    case PEACH_FIELD_overflowWrap:
      face.overflowWrap = unset ? defaults.overflowWrap : static_cast<uint8_t>(value);
      break;
    case PEACH_FIELD_hyphens:
      face.hyphens = unset ? defaults.hyphens : static_cast<uint8_t>(value);
      break;
    case PEACH_FIELD__cssLineClamp:
      face.lineClamp = unset ? 0 : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_textAlignLast:
      if constexpr (peach_block::kInlineLayout)
        face.textAlignLast = unset ? defaults.textAlignLast : static_cast<uint32_t>(value);
      break;
    case PEACH_FIELD_wordSpacing:
      if constexpr (peach_block::kInlineLayout)
        face.wordSpacing = unset ? defaults.wordSpacing : value;
      break;
    case PEACH_FIELD_textIndent:
      if constexpr (peach_block::kInlineLayout)
        face.textIndent = unset ? defaults.textIndent : peach_block::Length{static_cast<float>(value),
            entry.unit == peach_core_style::kUnitPercent ? peach_block::kPercent : peach_block::kPoint};
      break;
    case PEACH_FIELD_verticalAlign:
      if constexpr (peach_block::kInlineLayout) {
        face.verticalAlign = defaults.verticalAlign;
        face.verticalOffset = defaults.verticalOffset;
        if (!unset) peach_inline::parseVerticalAlign(atomString(core, static_cast<uint32_t>(value)),
            face.verticalAlign, face.verticalOffset);
      }
      break;
    default:
      return false;
  }
  if (textStyleMeasures(entry.field)) markLayoutDirty(core, slot);
  return true;
}

bool peach_core_impl::textStyleMeasures(uint32_t field) {
  switch (field) {
    case PEACH_FIELD_color: case PEACH_FIELD_textFillColor: case PEACH_FIELD_textAlign:
    case PEACH_FIELD_WebkitFontSmoothing:
    case PEACH_FIELD_textDecorationLine: case PEACH_FIELD_textDecorationColor:
    case PEACH_FIELD_textDecorationStyle: case PEACH_FIELD_textDecorationThickness:
    case PEACH_FIELD_textUnderlineOffset: case PEACH_FIELD_textShadowColor:
    case PEACH_FIELD_textShadowOffset: case PEACH_FIELD_textShadowRadius:
    case PEACH_FIELD_textAlignVertical:
      return false;
    default:
      return true;
  }
}

void peach_core_impl::textStyleStamp(TextStyles* styles, peach_core* core, int slot, const TextFace& face,
                                     bool measures) {
  if (core->table->slot(slot).kind == PEACH_NODE_TEXT) markTextDirty(core, slot);
  const size_t idx = static_cast<size_t>(slot);
  if (idx >= styles->slotRef.size()) styles->slotRef.resize(idx + 1, 0);
  if (styles->slotRef[idx] < 0) styles->owned.erase(slot);
  static const TextFace kDefault{};
  styles->slotRef[idx] = sameTextFace(face, kDefault) ? 0 : static_cast<int32_t>(styles->intern(face));
  if (measures) markLayoutDirty(core, slot);
}

const TextFace& peach_core_impl::textStyleFace(TextStyles* styles, peach_core*, int slot) {
  static const TextFace kDefault{};
  if (!styles || slot < 0) return kDefault;
  const size_t idx = static_cast<size_t>(slot);
  if (idx >= styles->slotRef.size()) return kDefault;
  const int32_t ref = styles->slotRef[idx];
  if (ref > 0) return styles->interned[static_cast<size_t>(ref - 1)];
  if (ref < 0) {
    if (const auto* face = styles->owned.find(slot)) return *face;
  }
  return kDefault;
}

// the core resets the cold record's color and size itself
void peach_core_impl::textStyleRetire(TextStyles* styles, int slot) {
  if (!styles || slot < 0) return;
  const size_t idx = static_cast<size_t>(slot);
  if (idx < styles->slotRef.size()) {
    if (styles->slotRef[idx] < 0) styles->owned.erase(slot);
    styles->slotRef[idx] = 0;
  }
}
