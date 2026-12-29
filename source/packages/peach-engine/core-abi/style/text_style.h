#pragma once

// the text half of a node's style record. color and fontSize live in the
// core's cold record; the face, line, alignment, decoration, shadow and
// variant fields live here for the painter's paragraph style.
#include "../core/core.h"
#include "../../native/layout/inline_alignment.h"
#include "../../native/layout/block_layout.h"
#include "peach_core_closure_fields.h"

#include <limits>

namespace peach_core_impl {
struct TextStyles;

// the fields a text node set itself, which its nested Text children inherit
// as Fabric's TextAttributes::apply does
enum TextSet : uint32_t {
  kSetColor = 1u << 0,
  kSetFontSize = 1u << 1,
  kSetFontWeight = 1u << 2,
  kSetFontStyle = 1u << 3,
  kSetFontFamily = 1u << 4,
  kSetFontVariationSettings = 1u << 5,
  kSetFontVariant = 1u << 6,
  kSetLineHeight = 1u << 7,
  kSetLetterSpacing = 1u << 8,
  kSetTextAlign = 1u << 9,
  kSetDecorationLine = 1u << 10,
  kSetDecorationColor = 1u << 11,
  kSetDecorationStyle = 1u << 12,
  kSetTextTransform = 1u << 13,
  kSetShadowColor = 1u << 14,
  kSetShadowOffset = 1u << 15,
  kSetShadowRadius = 1u << 16,
  kSetWritingDirection = 1u << 17,
  kSetAllowFontScaling = 1u << 18,
  kSetMaxFontSizeMultiplier = 1u << 19,
  kSetDynamicTypeRamp = 1u << 20,
  kSetFillColor = 1u << 21,
  kSetFontSmoothing = 1u << 22,
};
// React Native's FontVariant bits: small-caps is bit 1, stylistic-twenty bit 25
constexpr uint32_t kFontVariantMask = ((1u << 30) - 1) & ~1u;

// a text node's face, line metrics, alignment, decoration and shadow;
// lineHeight is NaN and textAlign PEACH_ENUM_textAlign_COUNT while unset
struct TextFace {
  double fontWeight = 400;
  uint32_t fontStyle = PEACH_ENUM_fontStyle_normal;
  double lineHeight = std::numeric_limits<double>::quiet_NaN();
  double letterSpacing = 0;
  double wordSpacing = 0;
  uint32_t textAlignLast = PEACH_ENUM_textAlignLast_auto;
  peach_block::Length textIndent{0, peach_block::kPoint};
  peach_inline::VerticalAlign verticalAlign = peach_inline::VerticalAlign::baseline;
  double verticalOffset = 0;
  uint32_t textAlign = PEACH_ENUM_textAlign_COUNT;
  uint32_t textDecorationLine = PEACH_ENUM_textDecorationLine_none;
  float textDecorationColor[4] = {0, 0, 0, 0};
  uint32_t textDecorationStyle = PEACH_ENUM_textDecorationStyle_solid;
  peach_block::Length textDecorationThickness{};
  peach_block::Length textUnderlineOffset{};
  uint32_t textTransform = PEACH_ENUM_textTransform_none;
  float textFillColor[4] = {};
  float textShadowColor[4] = {0, 0, 0, 0};
  double textShadowOffsetX = 0;
  double textShadowOffsetY = 0;
  double textShadowRadius = 0;
  bool includeFontPadding = true;
  uint8_t fontSmoothing = PEACH_ENUM_WebkitFontSmoothing_auto;
  uint32_t textAlignVertical = PEACH_ENUM_textAlignVertical_auto;
  uint32_t writingDirection = PEACH_ENUM_writingDirection_auto;
  uint32_t fontVariant = 0;
  uint32_t whiteSpace = PEACH_ENUM_whiteSpace_normal;
  uint8_t wrapStyle = PEACH_ENUM_textWrapStyle_auto;
  uint8_t wordBreak = PEACH_ENUM_wordBreak_normal, overflowWrap = PEACH_ENUM_overflowWrap_normal;
  uint8_t hyphens = PEACH_ENUM_hyphens_manual;
  uint32_t lineClamp = 0;
  bool ellipsizes = false;
  uint32_t fontFamily = 0;
  uint32_t fontVariationSettings = 0;
  bool allowFontScaling = true;
  double maxFontSizeMultiplier = std::numeric_limits<double>::quiet_NaN();
  uint32_t dynamicTypeRamp = PEACH_ENUM__dynamicTypeRamp_none;
  uint32_t set = 0;
};
TextStyles* textStylesCreate();
void textStylesDestroy(TextStyles* styles);
// whether the entry is a field this extension reads, and a value it takes.
// fontWeight is numeric (1 to 1000). fontFamily and fontVariationSettings
// take PEACH_STYLE_TEXT entries, which the core applies as interned atoms.
// fontFamily is React Native's family name or a css family list.
// fontVariant takes React Native's FontVariant bits.
bool textStyleOwns(const peach_closure_style_entry& entry);
bool textStyleValid(const peach_closure_style_entry& entry, std::string_view text);
// a field that changes the paragraph's measure marks the node's layout dirty
bool textStyle(TextStyles* styles, peach_core* core, int slot, const peach_closure_style_entry& entry);
// whether a text field changes the paragraph's measure, which marks the node's layout dirty
bool textStyleMeasures(uint32_t field);
// gives a node the face another node with the same computed style ended with, marking it as its writes would
void textStyleStamp(TextStyles* styles, peach_core* core, int slot, const TextFace& face, bool measures);
const TextFace& textStyleFace(TextStyles* styles, peach_core* core, int slot);
void textStyleRetire(TextStyles* styles, int slot);
}  // namespace peach_core_impl
