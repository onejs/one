#ifndef PEACH_CORE_STYLE_TEXT_STYLE_H_
#define PEACH_CORE_STYLE_TEXT_STYLE_H_

#include <stddef.h>
#include <stdint.h>
#include <optional>
#include <string>
#include <string_view>

#include "../peach_core.h"
#include "../../layout/block_layout.h"

namespace peach_paint { struct PaintStyleFacts; }

namespace peach_style_store {

struct DerivedStyleRecords;

struct TextRecord {
  bool hasFontSize = false;
  double fontSize = 14.0;
  bool hasFontWeight = false;
  double fontWeight = 400.0;
  bool hasFontStyle = false;
  int fontStyle = 0;  // 0=normal, 1=italic
  bool hasFontVariant = false;
  uint32_t fontVariantMask = 0;
  bool hasLineHeight = false;
  double lineHeight = 0.0;
  double numberOfLines = 0;
  bool hasLetterSpacing = false;
  double letterSpacing = 0.0;
  bool hasTextAlign = false;
  int textAlign = 0;  // 0=auto, 1=left, 2=right, 3=center, 4=justify, 5=start, 6=end
  bool hasDecorationLine = false;
  int decorationLine = 0;  // 0=none, 1=underline, 2=line-through, 3=both
  bool hasDecorationColor = false;
  float decorationColors[4][4]{{0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}};
  bool hasDecorationStyle = false;
  int decorationStyle = 0;  // 0=solid, 1=double, 2=dotted, 3=dashed
  peach_block::Length decorationThickness{};
  peach_block::Length underlineOffset{};
  bool hasTextTransform = false;
  int textTransform = 0;  // 0=none, 1=uppercase, 2=lowercase, 3=capitalize
  bool hasShadowColor = false;
  float shadowColors[4][4]{};
  bool hasShadowOffset = false;
  double shadowOffsetX = 0.0;
  double shadowOffsetY = 0.0;
  bool hasShadowRadius = false;
  double shadowRadius = 0.0;
  bool hasIncludeFontPadding = false;
  bool includeFontPadding = true;
  bool hasTextAlignVertical = false;
  int textAlignVertical = 0;  // 0=auto, 1=top, 2=bottom, 3=center
  bool hasWritingDirection = false;
  int writingDirection = 0;  // 0=auto, 1=ltr, 2=rtl
  uint8_t wordBreak = 0, overflowWrap = 0;
  bool hasFontFamily = false;
  std::string fontFamily;
  std::string fontVariationSettings;
  std::string hyphenationLocale;
  std::optional<double> hyphenationFactor;
};

const TextRecord& textStyleRecord(int slot);
const float* textDecorationColor(const TextRecord& record, bool dark);

struct TextStyleSummary {
  std::optional<double> size, weight, lineHeight;
  std::string_view family;
  bool centered;
};

TextStyleSummary textStyleSummary(int slot);

struct TextHyphenationStyle {
  std::string_view locale;
  std::optional<double> factor;
};

TextHyphenationStyle textHyphenationStyle(int slot);
std::string_view textFontVariationSettings(int slot);
double textLineLimit(int slot, double paragraphLines);

// textAlign codes in input/output: 0=auto, 1=left, 2=right, 3=center, 4=justify, 5=start, 6=end
constexpr uint32_t kTextFontVariantSmallCaps = 1u << 0;
constexpr uint32_t kTextFontVariantOldstyleNums = 1u << 1;
constexpr uint32_t kTextFontVariantLiningNums = 1u << 2;
constexpr uint32_t kTextFontVariantTabularNums = 1u << 3;
constexpr uint32_t kTextFontVariantProportionalNums = 1u << 4;

enum TextOutputIndex {
  kTOutHasFontSize = 0,
  kTOutFontSize = 1,
  kTOutHasFontWeight = 2,
  kTOutFontWeight = 3,
  kTOutHasFontStyle = 4,
  kTOutFontStyle = 5,
  kTOutHasFontVariant = 6,
  kTOutFontVariantMask = 7,
  kTOutHasLineHeight = 8,
  kTOutLineHeight = 9,
  kTOutHasLetterSpacing = 10,
  kTOutLetterSpacing = 11,
  kTOutHasTextAlign = 12,
  kTOutTextAlign = 13,
  kTOutHasDecorationLine = 14,
  kTOutDecorationLine = 15,
  kTOutHasDecorationColor = 16,
  kTOutDecorationR = 17,
  kTOutDecorationG = 18,
  kTOutDecorationB = 19,
  kTOutDecorationA = 20,
  kTOutHasDecorationStyle = 21,
  kTOutDecorationStyle = 22,
  kTOutHasTextTransform = 23,
  kTOutTextTransform = 24,
  kTOutHasShadowColor = 25,
  kTOutShadowR = 26,
  kTOutShadowG = 27,
  kTOutShadowB = 28,
  kTOutShadowA = 29,
  kTOutHasShadowOffset = 30,
  kTOutShadowOffsetX = 31,
  kTOutShadowOffsetY = 32,
  kTOutHasShadowRadius = 33,
  kTOutShadowRadius = 34,
  kTOutHasIncludeFontPadding = 35,
  kTOutIncludeFontPadding = 36,
  kTOutHasTextAlignVertical = 37,
  kTOutTextAlignVertical = 38,
  kTOutHasWritingDirection = 39,
  kTOutWritingDirection = 40,
  kTOutHasFontFamily = 41,
  kTOutFontFamilyLen = 42,
};

bool stageTextStyle(int slot, const peach_paint::PaintStyleFacts& style);
peach_status evaluateTextScratch(const uint8_t* entries, size_t bytes);
bool textStyleOwns(uint32_t field);
bool textStyleValid(const peach_style_entry* entry, size_t count);
void textStyleSet(DerivedStyleRecords* styles, const peach_style_entry* entry, size_t count);


}  // namespace peach_style_store

#endif
