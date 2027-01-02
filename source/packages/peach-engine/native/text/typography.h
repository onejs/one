#pragma once

#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

#include "paragraph_program_writer.h"
#include "../paint/paint_values.h"

namespace peach_text {

struct Typography {
    bool hasFontSize = false;
    double fontSize = 14;
    std::optional<std::string> fontFamily;
    double fontWeight = 0;
    bool hasFontStyle = false, italic = false, systemFont = false;
    bool androidLinearText = false;
    uint32_t fontVariant = 0;
    std::optional<double> lineHeight, letterSpacing;
    int textAlign = -1, writingDirection = -1, textTransform = -1, textAlignVertical = -1;
    int decorationLine = -1, decorationStyle = -1;
    std::optional<peach_paragraph_program::Color> decorationColor;
    std::optional<bool> includeFontPadding;
    bool hasShadowColor = false, hasShadowOffset = false, hasShadowRadius = false;
    std::optional<peach_paragraph_program::Color> shadowColor;
    double shadowX = 0, shadowY = 0, shadowRadius = 0;

    peach_paragraph_program::Color color;
    std::optional<peach_paragraph_program::Color> backgroundColor;
    double backgroundRadius = 0, backgroundPadding = 0;

    bool swiftUIText = false, exactLineHeight = false, uikitLabel = false, coreTextLine = false, composeText = false,
         androidTextView = false, caseSensitiveForms = false, textKitLeadingAbove = false,
         uikitLabelCenteredShrink = false, fieldLine = false, textKitCodeBackground = false;
    std::optional<double> lineAscent, lineLeading, minimumScaleFactor, hyphenationFactor;
    double baselineOffset = 0, inlineImageBaselineOffset = 0;
    double paragraphSpacing = 0, paragraphSpacingBefore = 0;
    std::string androidTextSize, fontVariationSettings, hyphenationLocale;

    peach_paint::PaintValue paragraphStyle;
    uint64_t signature = 0;
};

Typography typography(int32_t root, int32_t slot);

struct TypographyCacheScope {
    TypographyCacheScope();
    ~TypographyCacheScope();
    TypographyCacheScope(const TypographyCacheScope&) = delete;
    TypographyCacheScope& operator=(const TypographyCacheScope&) = delete;
};
struct ParagraphLineHeight {
    std::optional<double> height;
    bool hasExplicitLineHeight = false, declaresLineHeight = false, mixedParagraphs = false,
         hasAttachment = false,
         attachmentsStandOnBaseline = false, attachmentsMayGrow = false;
    double leading = 0, maxFontLineHeight = 0, fontAscent = NAN;
    std::vector<float> textKitLineHeights, paragraphGaps;
    double textKitBaselineOffset = 0;
    std::vector<std::pair<int32_t, double>> runAscents;
    int32_t firstTextSlot = -1;
};

ParagraphLineHeight paragraphLineHeight(int32_t root, std::u16string_view text,
                                        std::optional<double> fontScale, bool flatText = false);

uint64_t nestedSignature(int32_t root, bool& hasPills);

bool hasNestedText(int32_t root);

struct NestedRun {
    std::u16string_view text;
    int32_t slot = -1, owner = -1;
    uint32_t start = 0, end = 0;
    Typography typography;
    bool natural = false;
};

struct NestedAttachment {
    int32_t slot = -1;
    double width = 0, height = 0, baselineOffset = 0;
    double placeholderHeight = 0, placeholderOffset = 0;
    std::optional<double> topInset;
    bool natural = false;
};

struct NestedWalk {
    std::function<void(const NestedRun&)> run;
    std::function<void(int32_t, const Typography&, bool)> paragraphStyle;
    std::function<int32_t(const NestedAttachment&)> attachment;
};

struct AttachmentSize { double width = 0, height = 0; };
AttachmentSize inlineAttachmentSize(int32_t slot, bool seed = false);
AttachmentSize measureAttachment(int32_t slot, int32_t root);
bool startsWithAttachment(int32_t slot);
bool startsWithGenericAttachment(int32_t slot);
bool holdsInlineAttachment(int32_t slot);
bool mixedAttachmentParagraphs(int32_t root);
// a paragraph style anywhere in the text, or paragraphs split by an attachment, make it rich
bool attributedParagraphTree(int32_t root);
bool fabricAttachments(int32_t root);
struct UnattributedMetrics { double ascender, descender, lineHeight; };
UnattributedMetrics textKitUnattributedMetrics();
std::optional<double> textKitAttachmentTop(int32_t root, double lineBottom, double height);
int32_t unattributedAttachment(int32_t root, std::u16string_view text,
                               const std::vector<int32_t>& attachmentSlots);
double scaledFontSize(const Typography& style, std::optional<double> scale);
std::optional<double> naturalLineHeight(const Typography& style, double size);
void textContentInsets(int32_t slot, double* out);
// slot's padding plus border: yoga's settled values when it holds a layout node,
// else its style's, as a mirror without that node knows them
void settledContentInsets(int32_t slot, double* out);
double scaleCssFont(double size, uint32_t category);
void setTypographyConfiguration(double multiplier, bool bold, bool rtl = false);
enum class SystemTextStyle { largeTitle, body, footnote, caption1, caption2, title3 };
// what is laid out inside takes this content size category, counted from 1, where 0 is the device's:
// an app can set one for a part of its screen
class TextSizeScope {
 public:
  explicit TextSizeScope(int category);
  ~TextSizeScope();
  TextSizeScope(const TextSizeScope&) = delete;

 private:
  int outer_;
};
// whether an app's own size is in force
bool appTextSize();
// the system size of a text style at the device's content size category, held between two categories
double textStyleSize(SystemTextStyle style, int lowest = 0, int highest = 11);
// ios bars grow their titles, buttons and symbols up to the extra extra large category and stop there
double barTextScale();
// a length that follows the body style's line height at the device's content size category
double bodyScaledLength(double length);
// ios lays out its accessibility categories differently
bool accessibilityTextSize();
void textLayoutConfiguration(double& multiplier, bool& bold, bool& rtl);
uint64_t textLayoutEnvironmentGeneration();
void configureTypographyScratch(const double* data, std::optional<double> lineAscent = {});
double typographyOperation(int32_t slot, int operation, double* data);

void walkNested(int32_t root, const NestedWalk& walk, std::optional<double> fontScale = {});

}  // namespace peach_text
