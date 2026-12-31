#pragma once

#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>

namespace peach_text {
namespace paragraph = skia::textlayout;

struct ParagraphAttributes {
  uint32_t style = 0;
  double firstIndent = 0, headIndent = 0, tailIndent = 0;
  double minimumHeight = 0, maximumHeight = 0, heightMultiple = 0;
  double lineSpacing = 0, spacing = 0, spacingBefore = 0;
  int align = -1;

  double lineHeight(double natural) const {
    const double height = std::max(heightMultiple > 0 ? natural * heightMultiple : natural, minimumHeight);
    return maximumHeight > 0 ? std::min(height, maximumHeight) : height;
  }
};
struct AttributedRun {
  uint32_t start, end;
  paragraph::TextStyle style;
  ParagraphAttributes paragraph;
  std::optional<paragraph::PlaceholderStyle> placeholder;
};
struct TextCut { uint32_t start, end; };
struct AttributedFragment {
  std::shared_ptr<paragraph::Paragraph> paragraph;
  uint32_t start, end, hardEnd;
  double x, y, top, height;
  ParagraphAttributes style;
  bool first;
  std::optional<TextCut> cut;
  std::optional<paragraph::LineMetrics> lastLine;
};
struct AttributedRect {
  double left, top, right, bottom;
  paragraph::TextDirection direction;
};
struct CaretGeometry { double top, height; std::optional<double> x; };
struct ParagraphDecoration {
  bool background = false, quote = false;
  uint32_t backgroundKey = 0;
  SkColor4f backgroundColor{}, quoteColor{}, markerColor{};
  double radius = 0, quoteWidth = 0, referenceHeight = std::numeric_limits<double>::infinity();
  int markerKind = 0;
  double size = 0, gap = 0;
  std::shared_ptr<paragraph::Paragraph> marker;
  sk_sp<SkImage> image;
};

class AttributedParagraph {
 public:
  using GraphemeBoundaries = std::function<std::vector<uint32_t>(const std::u16string&)>;
  AttributedParagraph(sk_sp<paragraph::FontCollection> collection, paragraph::ParagraphStyle style,
      std::u16string text, std::vector<AttributedRun> runs, ParagraphAttributes emptyStyle,
      std::string ellipsize, GraphemeBoundaries boundaries);
  ~AttributedParagraph();
  void layout(double width);
  void clear();
  void draw(SkCanvas* canvas, double x, double y, double scale);
  void drawDecorations(SkCanvas* canvas, double x, double y, double scale) const;
  SkRect inkBounds() const;
  std::vector<ParagraphDecoration>& decorations() { return decorations_; }
  std::shared_ptr<paragraph::Paragraph> markerProgram(const uint8_t* program, size_t length, int& status) const;
  bool exceeded() const { return exceeded_; }
  double height() const { return height_; }
  const std::string& ellipsize() const { return ellipsize_; }
  double width() const { return width_; }
  double intrinsicWidth() const { return intrinsicWidth_; }
  double longestLine() const;
  double minIntrinsicWidth() const;
  double alphabeticBaseline() const;
  double ideographicBaseline() const;
  const std::vector<AttributedFragment>& fragments() const { return fragments_; }
  const std::vector<paragraph::LineMetrics>& lines() const { return lines_; }
  const std::u16string& text() const { return text_; }
  paragraph::PositionWithAffinity position(double x, double y) const;
  paragraph::SkRange<size_t> wordBoundary(uint32_t offset) const;
  std::vector<AttributedRect> rects(uint32_t start, uint32_t end,
      paragraph::RectHeightStyle height, paragraph::RectWidthStyle width) const;
  std::vector<AttributedRect> placeholders() const;
  std::optional<CaretGeometry> caret(uint32_t offset, double scale, int align, bool rtl) const;
  uint32_t sourceOffset(const AttributedFragment& fragment, uint32_t local) const;
  uint32_t localOffset(const AttributedFragment& fragment, uint32_t source) const;
  uint32_t byteOffset(uint32_t utf16) const;
 private:
  std::shared_ptr<paragraph::Paragraph> build(uint32_t start, uint32_t end,
      const ParagraphAttributes& style, size_t maxLines = SIZE_MAX,
      std::optional<TextCut> cut = {}, bool unwrapped = false) const;
  std::pair<std::shared_ptr<paragraph::Paragraph>, TextCut> truncate(
      uint32_t start, uint32_t end, double width, const ParagraphAttributes& style) const;
  sk_sp<paragraph::FontCollection> collection_;
  paragraph::ParagraphStyle style_;
  std::u16string text_;
  std::vector<AttributedRun> runs_;
  ParagraphAttributes emptyStyle_;
  std::string ellipsize_;
  GraphemeBoundaries boundaries_;
  std::vector<AttributedFragment> fragments_;
  std::vector<paragraph::LineMetrics> lines_;
  std::vector<uint32_t> byteOffsets_;
  std::vector<ParagraphDecoration> decorations_;
  double width_ = 0, height_ = 0, intrinsicWidth_ = 0;
  bool exceeded_ = false;
};
std::unique_ptr<AttributedParagraph> readAttributedParagraph(
    sk_sp<paragraph::FontCollection> collection, uintptr_t pointer, uint32_t length,
    std::string ellipsize, AttributedParagraph::GraphemeBoundaries boundaries);
// a plain paragraph from a PPG1 program another realm built, unlaid out
std::shared_ptr<paragraph::Paragraph> buildProgram(
    sk_sp<paragraph::FontCollection> collection, const uint8_t* program, size_t length, int* status = nullptr);
// a paragraph from the PPG1 program the host wrote at `program`, whose status
// word it fills; a slot of 0 or more also prepares that node's layout paragraph
std::shared_ptr<paragraph::Paragraph> buildHostProgram(
    sk_sp<paragraph::FontCollection> collection, uint8_t* program, uint32_t length, int32_t slot,
    uint32_t revision);
struct WordFadeSpan;
void paragraphRangeRects(paragraph::Paragraph* paragraph, AttributedParagraph* attributed,
                         size_t first, size_t last, std::vector<SkRect>& out);
void paintTextFade(SkCanvas* canvas, double x, double y, paragraph::Paragraph* paragraph,
                   AttributedParagraph* attributed, std::span<const WordFadeSpan> ink);
}  // namespace peach_text
