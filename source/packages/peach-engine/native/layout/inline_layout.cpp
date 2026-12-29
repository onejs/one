#include "inline_paragraph.h"
#include "../core/style/visual_style.h"
#include "../text/text_transform.h"
#include "../core/peach_core_text.h"

#include "include/core/SkFont.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkTypeface.h"
#include "include/private/SkTArray.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#include "src/core/SkLRUCache.h"
#include "src/core/SkUTF.h"

#include <unicode/ustring.h>

#include <algorithm>
#include <array>
#include <climits>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_inline {
namespace {

using namespace skia::textlayout;
using skia_private::STArray;
using peach_block::InlineItem;
using peach_block::InlineLayout;
using peach_block::InlineLines;
using peach_block::InlineRect;
using peach_block::join;

struct FontBox {
  double ascent = 0;
  double descent = 0;
  double lineHeight = 0;
  double xHeight = 0;
  double capHeight = 0;
  double rawAscent = 0;
  double fontHeight = 0;
  double tightAscentOffset = 0;
  double baselineScale = 0;

  double paintBaseline(double y) const {
    return baselineScale > 0 ? std::ceil(y * baselineScale) / baselineScale : y + tightAscentOffset;
  }
};

// a box's height above and below the baseline with its half leading
using Extent = AlignmentExtent;

// blink's layout unit
double snap(double value) { return std::round(value * 64) / 64; }
double snapUp(double value) {
  const double error = std::max(1e-3, std::abs(value) * 64 * std::numeric_limits<float>::epsilon() * 4);
  return std::ceil(value * 64 - error) / 64;
}

// the width skparagraph's line breaker compares with a line's room
double breakWidth(double width) {
  const double magnitude = std::abs(width);
  return magnitude < 10000 ? std::floor(width * 100) / 100
      : magnitude < 100000 ? std::floor(width * 10) / 10 : std::floor(width);
}

bool sameFace(const Face& a, const Face& b) {
  const auto fields = [](const Face& face) {
    return std::tie(face.fontSize, face.weight, face.italic, face.textTransform, face.fontVariant,
        face.letterSpacing, face.wordSpacing, face.textIndent.unit, face.verticalAlign,
        face.verticalOffset, face.whiteSpace, face.align, face.alignLast, face.clips, face.ellipsizes,
        face.iosMetrics, face.leadingAbove, face.deviceScale, face.wrapStyle, face.hyphens,
        face.lineClamp, face.wordBreak, face.overflowWrap, face.families);
  };
  const auto sameLength = [](double x, double y) {
    return x == y || (std::isnan(x) && std::isnan(y));
  };
  return sameLength(a.lineHeight, b.lineHeight) && sameLength(a.textIndent.value, b.textIndent.value) &&
      fields(a) == fields(b) && std::ranges::equal(a.variations, b.variations, [](const auto& left, const auto& right) {
        return left.axis == right.axis && left.value == right.value;
      });
}

SkFontStyle fontStyle(const Face& face) {
  return SkFontStyle(static_cast<int>(face.weight), SkFontStyle::kNormal_Width,
                     face.italic ? SkFontStyle::kItalic_Slant : SkFontStyle::kUpright_Slant);
}

SkFontArguments fontArguments(const Face& face) {
  SkFontArguments arguments;
  arguments.setVariationDesignPosition({face.variations.data(), static_cast<int>(face.variations.size())});
  return arguments;
}

sk_sp<SkTypeface> variedTypeface(FontCollection& fonts, const sk_sp<SkTypeface>& typeface, const Face& face) {
  if (face.variations.empty()) return typeface;
  auto varied = fonts.cloneTypeface(typeface, FontArguments(fontArguments(face)));
  return varied ? std::move(varied) : typeface;
}

bool noSoftWrap(uint8_t space) {
  return space == kNowrap || space == kPre || space == kPreLineNowrap || space == kBreakSpacesNowrap;
}

TextStyle textStyle(const Face& face) {
  TextStyle style;
  style.setFontFamilies(*face.families);
  style.setFontSize(static_cast<SkScalar>(face.fontSize));
  style.setFontStyle(fontStyle(face));
  style.setLetterSpacing(static_cast<SkScalar>(face.letterSpacing));
  style.setWordSpacing(static_cast<SkScalar>(face.wordSpacing));
  style.setNoSoftWrap(noSoftWrap(face.whiteSpace));
  style.setCssWordBreak(face.wordBreak);
  style.setCssOverflowWrap(face.overflowWrap);
  if (!face.variations.empty()) style.setFontArguments(fontArguments(face));
  if (face.fontVariant) {
    constexpr std::pair<uint32_t, const char*> features[] = {
      {PEACH_FONT_VARIANT_OLDSTYLE_NUMS, "onum"},
      {PEACH_FONT_VARIANT_LINING_NUMS, "lnum"},
      {PEACH_FONT_VARIANT_TABULAR_NUMS, "tnum"},
      {PEACH_FONT_VARIANT_PROPORTIONAL_NUMS, "pnum"},
      {PEACH_FONT_VARIANT_ORDINAL, "ordn"},
      {PEACH_FONT_VARIANT_SLASHED_ZERO, "zero"},
      {PEACH_FONT_VARIANT_DIAGONAL_FRACTIONS, "frac"},
      {PEACH_FONT_VARIANT_STACKED_FRACTIONS, "afrc"},
    };
    for (const auto& [bit, tag] : features)
      if (face.fontVariant & bit) style.addFontFeature(SkString(tag), 1);
  }
  return style;
}

// the leading splits with the odd pixel below (blink's CalculateLeadingSpace)
Extent extent(const FontBox& box) {
  const double above = box.ascent + std::floor((box.lineHeight - box.ascent - box.descent) / 2);
  return {above, box.lineHeight - above};
}

size_t utf16Length(const std::string& utf8) {
  size_t length = 0;
  for (const char c : utf8) {
    const auto byte = static_cast<unsigned char>(c);
    if ((byte & 0xc0) != 0x80) length += byte >= 0xf0 ? 2 : 1;
  }
  return length;
}

bool collapses(uint8_t whiteSpace) {
  return whiteSpace == kNormal || whiteSpace == kNowrap || whiteSpace == kPreLine || whiteSpace == kPreLineNowrap;
}

uint8_t physicalAlign(uint8_t align, bool rtl) {
  if (align == kStart) return rtl ? kRight : kLeft;
  if (align == kEnd) return rtl ? kLeft : kRight;
  return align;
}

// css text 3 4.1.1: collapsible spaces and tabs fold into one space, and one
// after another collapsible space or at the context's start goes away.
// segment breaks are collapsible spaces unless the white space keeps them
std::string collapse(std::string_view text, uint8_t whiteSpace, bool& afterSpace,
                     std::vector<uint32_t>* offsets, bool mapIdentity = false) {
  std::string out;
  if (offsets) offsets->clear();
  if (!collapses(whiteSpace)) {
    out.assign(text);
    if (!out.empty()) afterSpace = out.back() == '\n';
    return out;
  }
  out.reserve(text.size());
  const auto startOffsets = [&] {
    offsets->reserve(text.size());
    for (size_t index = 0; index < out.size(); ++index) offsets->push_back(index);
  };
  const auto append = [&](char c, size_t index) {
    if (offsets && (!offsets->empty() || index != out.size())) {
      if (offsets->empty()) startOffsets();
      offsets->push_back(index);
    }
    out += c;
  };
  for (size_t index = 0; index < text.size(); ++index) {
    const char c = text[index];
    if (c == '\n' && (whiteSpace == kPreLine || whiteSpace == kPreLineNowrap)) {
      while (!out.empty() && out.back() == ' ') out.pop_back();
      if (offsets && !offsets->empty()) offsets->resize(out.size());
      append('\n', index);
      afterSpace = true;
    } else if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      if (!afterSpace) append(' ', index);
      afterSpace = true;
    } else {
      append(c, index);
      afterSpace = false;
    }
  }
  if (offsets && offsets->empty() && (mapIdentity || out.size() != text.size())) startOffsets();
  return out;
}

void transformText(std::string& utf8, uint8_t transform) {
  UErrorCode status = U_ZERO_ERROR;
  std::u16string utf16(utf16Length(utf8), 0);
  u_strFromUTF8(utf16.data(), utf16.size(), nullptr, utf8.data(), utf8.size(), &status);
  if (U_FAILURE(status)) return;
  utf16 = peach_text::transformText(std::move(utf16), transform);
  int32_t bytes = 0;
  u_strToUTF8(nullptr, 0, &bytes, utf16.data(), utf16.size(), &status);
  if (status != U_BUFFER_OVERFLOW_ERROR) return;
  status = U_ZERO_ERROR;
  utf8.resize(bytes);
  u_strToUTF8(utf8.data(), bytes, nullptr, utf16.data(), utf16.size(), &status);
}

struct ItemKey {
  int32_t node;
  uint8_t kind, clear;
  bool continuation, anonymousTable, initialLetter;
  uint64_t revision;
  double width, ascent, descent;
  bool operator==(const ItemKey&) const = default;
};

struct FittedLines {
  std::vector<InlineRect> lines;
  std::vector<std::pair<size_t, InlineRect>> emptyLines;
  double clearedBottom = 0;

  const InlineRect* phantom(size_t at) const {
    for (const auto& [byte, rect] : emptyLines) if (byte == at) return &rect;
    return nullptr;
  }
};

class PrettyLineWidths final : public InlineConstraints {
 public:
  PrettyLineWidths(SkScalar width, const std::vector<SkScalar>& widths)
      : width_(width), widths_(widths) {}
  void startLine(size_t) override {}
  SkScalar advance(size_t, size_t, SkScalar, SkScalar) override { return current(); }
  bool needsRetry() const override { return false; }
  SkScalar width(size_t, size_t, SkScalar) override { return current(); }
  void commit(size_t, size_t) override { ++line_; }
  SkScalar formattedWidth(size_t) override { return width_; }

 private:
  SkScalar current() const { return line_ < widths_.size() ? widths_[line_] : width_; }
  const SkScalar width_;
  const std::vector<SkScalar>& widths_;
  size_t line_ = 0;
};

class SkiaInlineParagraph final : public InlineParagraph {
 public:
  explicit SkiaInlineParagraph(std::unique_ptr<Paragraph> paragraph) : paragraph_(std::move(paragraph)) {}

  void layout(SkScalar width, InlineConstraints* constraints) override {
    if (constraints) paragraph_->layoutWithLineConstraints(width, *constraints);
    else paragraph_->layout(width);
  }
  size_t lineNumber() override { return paragraph_->lineNumber(); }
  SkScalar getLongestLine() override { return paragraph_->getLongestLine(); }
  SkScalar getMinIntrinsicWidth() override { return paragraph_->getMinIntrinsicWidth(); }
  SkScalar getMaxIntrinsicWidth() override { return paragraph_->getMaxIntrinsicWidth(); }
  void getLineMetrics(std::vector<LineMetrics>& metrics) override { paragraph_->getLineMetrics(metrics); }
  RangeBoxes getRectsForRange(unsigned start, unsigned end) override {
    const auto rects = paragraph_->getRectsForRange(start, end, RectHeightStyle::kTight, RectWidthStyle::kAdvance);
    RangeBoxes result;
    result.push_back_n(rects.size(), rects.data());
    return result;
  }
  std::vector<TextBox> getRectsForPlaceholders() override { return paragraph_->getRectsForPlaceholders(); }
  void visit(const Paragraph::Visitor& visitor) override { paragraph_->visit(visitor); }

 private:
  std::unique_ptr<Paragraph> paragraph_;
};

class SkiaInlineBuilder final : public InlineParagraphBuilder {
 public:
  SkiaInlineBuilder(const ParagraphStyle& style, sk_sp<FontCollection> fonts, sk_sp<SkUnicode> unicode)
      : builder_(ParagraphBuilder::make(style, std::move(fonts), std::move(unicode))) {}

  void addText(const TextStyle& style, std::string text) override {
    builder_->pushStyle(style);
    builder_->addText(text.data(), text.size());
    builder_->pop();
  }
  void addPlaceholder(const PlaceholderStyle& placeholder) override { builder_->addPlaceholder(placeholder); }
  std::unique_ptr<InlineParagraph> build() override {
    return std::make_unique<SkiaInlineParagraph>(builder_->Build());
  }

 private:
  std::unique_ptr<ParagraphBuilder> builder_;
};

struct Built {
  std::vector<std::vector<uint32_t>> sourceOffsets;
  int32_t container = -1;
  uint64_t revision = 0;
  uint64_t fontGeneration = 0;
  FontCollection* fonts = nullptr;
  bool rtl = false;
  std::vector<ItemKey> key;
  double width = NAN;
  double initialLetterScale = 0;
  double indent = NAN;
  double balanceInput = NAN;
  SkScalar balanceWidth = 0;
  double prettyInput = NAN;
  FittedLines fitted;
  void layout(SkScalar size) {
    if (width == size && std::isnan(prettyInput)) return;
    paragraph->layout(size);
    width = size;
    prettyInput = NAN;
  }

  void layoutBalanced(SkScalar size) {
    if (balanceInput != size) {
      layout(size);
      const auto lines = paragraph->lineNumber();
      balanceInput = size;
      balanceWidth = size;
      if (lines > 1 && lines <= 6 && text.find('\n') == std::string::npos) {
        SkScalar low = std::clamp(paragraph->getMaxIntrinsicWidth() / lines, 0.0f, size);
        while (balanceWidth - low > 0.25f) {
          const SkScalar probe = (low + balanceWidth) * 0.5f;
          layout(probe);
          if (paragraph->lineNumber() <= lines && paragraph->getLongestLine() <= probe)
            balanceWidth = probe;
          else low = probe;
        }
      }
    }
    layout(balanceWidth);
  }

  void layoutPretty(SkScalar size) {
    if (prettyInput == size) return;
    layout(size);
    const size_t lines = paragraph->lineNumber();
    if (lines < 2 || lines > 6 || nonAscii || text.size() > 1024 ||
        (!end.empty() && text.size() != end.back()) ||
        text.find('\n') != std::string::npos) return;
    std::vector<LineMetrics> metrics;
    paragraph->getLineMetrics(metrics);
    const auto& last = metrics.back();
    if (last.fWidth >= size / 3 ||
        text.find(' ', last.fStartIndex) < last.fEndExcludingWhitespaces) return;

    struct Word { size_t start, end; SkScalar left, right; };
    std::vector<Word> words;
    for (size_t start = text.find_first_not_of(' '); start < text.size();) {
      const size_t end = std::min(text.size(), text.find(' ', start));
      words.push_back({start, end, 0, 0});
      start = text.find_first_not_of(' ', end);
    }
    if (words.size() < 4 || words.size() > 96) return;
    layout(1e9f);
    for (auto& word : words) {
      const auto rects = paragraph->getRectsForRange(word.start, word.end);
      if (rects.empty()) { layout(size); return; }
      word.left = rects.front().rect.left();
      word.right = rects.back().rect.right();
    }
    const size_t count = words.size(), stride = count + 1;
    std::vector<double> costs((lines + 1) * stride, INFINITY);
    std::vector<size_t> previous(costs.size(), count);
    costs[0] = 0;
    for (size_t line = 1; line <= lines; ++line) {
      for (size_t end = line; end <= count; ++end) {
        if ((line == lines) != (end == count)) continue;
        const auto cell = line * stride + end;
        for (size_t start = end; start >= line;) {
          --start;
          const double room = size - (words[end - 1].right - words[start].left);
          if (room < -0.01) break;
          const double penalty = end == count - 1 ? 10000 : 0;
          const double cost = costs[(line - 1) * stride + start] + penalty +
              (end == count ? 0 : room * room);
          if (cost >= costs[cell]) continue;
          costs[cell] = cost;
          previous[cell] = start;
        }
      }
    }
    if (!std::isfinite(costs.back())) { layout(size); return; }
    std::vector<SkScalar> widths(lines, size);
    for (size_t line = lines, end = count; line > 0; --line) {
      const size_t start = previous[line * stride + end];
      widths[line - 1] = std::min(size, words[end - 1].right - words[start].left + 0.01f);
      end = start;
    }
    PrettyLineWidths fit(size, widths);
    paragraph->layout(size, &fit);
    width = prettyInput = size;
  }

  std::unique_ptr<InlineParagraph> paragraph;
  // each item's utf-16 range; a placeholder is one unit
  std::vector<uint32_t> start;
  std::vector<uint32_t> end;
  // each item's placeholder ordinal, or -1
  std::vector<int32_t> placeholder;
  // each item's utf-8 start in the paragraph's text
  std::vector<uint32_t> utf8;
  std::string text;
  bool nonAscii = false;
  // whether each item's text holds a forced line break
  std::vector<bool> forced;
  std::vector<bool> preserved;
};

struct InlineFloat { size_t at; int32_t node; bool preserved; double top = NAN; };

struct LineExtent {
  size_t start, end;
  bool empty;
  bool noWrap;
  bool continuation;
  uint8_t clear;
  size_t box;
  double cloneStart = 0, cloneEnd = 0;
};

class LineFitter final : public InlineConstraints {
 public:
  LineFitter(peach_block::LineSpace* space, std::span<const AlignmentBox> boxes, double width, double indent, bool noWrap,
             std::vector<LineExtent> extents, std::vector<InlineFloat> floats,
             InlineParagraph& paragraph, const Built& built, const std::vector<InlineItem>& items,
             bool justify, bool justifyLast, bool rtl)
      : paragraph_(paragraph), built_(built), items_(items), justify_(justify), justifyLast_(justifyLast),
        space_(space), boxes_(boxes), active_(boxes.size()), width_(width), indent_(indent), extents_(std::move(extents)),
        floats_(std::move(floats)), noWrap_(noWrap), rtl_(rtl) {
    if (space_) top_ = space_->initialLineTop();
  }
  FittedLines fitted;

  void startLine(size_t) override {
    if (space_) space_->resetLine();
    nextFloat_ = committedFloat_;
    retry_ = false;
    required_ = INFINITY;
  }
  SkScalar advance(size_t start, size_t at, SkScalar prefix, SkScalar trailingSpaces) override {
    placeFloats(start, at, prefix, trailingSpaces);
    broken_ = capped(room(top_, maximum_, 0)).width;
    return static_cast<SkScalar>(broken_);
  }
  void placeFloats(size_t start, size_t at, SkScalar prefix, SkScalar trailingSpaces) {
    while (nextFloat_ < floats_.size() && floats_[nextFloat_].at <= at) {
      InlineFloat& item = floats_[nextFloat_++];
      const double before = prefix - (item.preserved ? 0 : trailingSpaces);
      if (std::isnan(item.top)) {
        const InlineRect interval = room(top_, maximum_, std::min({width_, noWrap(start) ? 0.0 : before, required_}));
        retry_ |= top_ != interval.y;
        top_ = interval.y;
        item.top = top_;
      }
      space_->placeFloat(item.node, item.top, maximum_, before);
      if (before > 0) required_ = std::min(required_, before);
    }
  }
  bool needsRetry() const override { return retry_; }
  size_t nextFloat() const override { return nextFloat_ < floats_.size() ? floats_[nextFloat_].at : SIZE_MAX; }
  SkScalar width(size_t start, size_t end, SkScalar advance) override {
    clear_ = 0;
    std::fill(active_.begin(), active_.end(), 0);
    active_[0] = 1;
    if (start == end) breakLimit_ = INFINITY;
    cloneStart_ = cloneEnd_ = 0;
    for (const LineExtent& box : extents_) {
      if (box.start < start && start < box.end) cloneStart_ += box.cloneStart;
      if (start < end && box.start < end && end < box.end) cloneEnd_ += box.cloneEnd;
      if (box.empty && box.continuation) continue;
      if (box.empty && box.start == box.end && fitted.phantom(box.start)) continue;
      if (box.start < end && box.end > start ||
          box.empty && box.start >= start && box.start < end) {
        active_[box.box] = 1;
        if (box.end == end) clear_ |= box.clear;
      }
    }
    const Extent own = alignLine(boxes_, active_, false).extent;
    height_ = own.above + own.below;
    if (start == end) {
      maximum_ = height_;
      for (size_t i = committedFloat_; i < floats_.size(); ++i) floats_[i].top = NAN;
    }
    // a line that breaks again with less content takes its own height
    if (rebroken_) maximum_ = height_;
    rebroken_ = false;
    const double oldMaximum = maximum_;
    maximum_ = std::max(maximum_, height_);
    if (start != end) {
      const bool paragraphEnd = end == built_.text.size();
      if (paragraphEnd) finalAdvance_ = advance;
      // lookahead stops at a hard break or the last cluster
      const size_t last = paragraphEnd || built_.text[end - 1] == '\n' ? end - 1 : end;
      placeFloats(start, last, advance, 0);
    }
    retry_ |= oldMaximum != maximum_ && nextFloat_ != committedFloat_;
    const double content = noWrap(start) ? 0.0 : std::min({width_, required_, static_cast<double>(advance)});
    // css 2 section 9.5: a line box the floats shorten breaks again in place,
    // and moves down only when that leaves it unable to hold its content
    const InlineRect here = room(top_, maximum_, 0);
    const bool overflows = start != end && breakWidth(content) > here.width;
    if (overflows && (retry_ || here.width != broken_)) {
      pending_ = here;
      rebroken_ = true;
      // floats placed beside a line of a stale height move on the retry, so
      // only a settled line keeps its content from fitting again
      if (!retry_ && cloneEnd_ == 0) unfit_ = std::min(unfit_, breakWidth(content));
    } else {
      pending_ = room(top_, maximum_, content);
      if (pending_.y != top_) unfit_ = INFINITY;
      else pending_ = capped(pending_);
    }
    if (pending_.y != top_ && std::any_of(extents_.begin(), extents_.end(), [start](const LineExtent& box) {
          return box.empty && box.start == start && box.end == start;
        }) && !fitted.phantom(start))
      fitted.emptyLines.emplace_back(start, room(top_, 0, 0, false));
    retry_ |= top_ != pending_.y;
    top_ = pending_.y;
    if (cloneEnd_ > 0) breakLimit_ = std::min(breakLimit_, pending_.width);
    broken_ = std::min(pending_.width, breakLimit_);
    return static_cast<SkScalar>(broken_);
  }
  void commit(size_t start, size_t end) override {
    if (end == built_.text.size() && start != end && built_.text[end - 1] != '\n' &&
        nextFloat_ < floats_.size()) {
      // trailing floats can change alignment after the line break is settled
      advance(start, end, finalAdvance_, 0);
      pending_ = room(top_, maximum_, 0);
    }
    pending_.height = height_;
    broken_ = NAN;
    unfit_ = INFINITY;
    fitted.lines.push_back(pending_);
    top_ += height_;
    committedFloat_ = nextFloat_;
    if (space_) {
      space_->commitLine();
      if (clear_) {
        fitted.clearedBottom = space_->clearance(clear_);
        top_ = std::max(top_, fitted.clearedBottom);
      }
    }
  }
  SkScalar formattedWidth(size_t line) override {
    const double available = line < fitted.lines.size() ? fitted.lines[line].width : width_;
    if (!justify_ && !justifyLast_) return static_cast<SkScalar>(available);
    if (formatMetrics_.empty()) paragraph_.getLineMetrics(formatMetrics_);
    if (line >= formatMetrics_.size()) return static_cast<SkScalar>(available);
    const auto& metrics = formatMetrics_[line];
    const bool last = line + 1 == formatMetrics_.size() || metrics.fHardBreak;
    if (!(last ? justifyLast_ : justify_)) return static_cast<SkScalar>(available);
    double rounding = 0;
    for (size_t index = 0; index < items_.size(); ++index) {
      if (items_[index].kind != InlineItem::kRun) continue;
      const uint32_t from = std::max(built_.start[index], static_cast<uint32_t>(metrics.fStartIndex));
      const uint32_t to = std::min(built_.end[index], static_cast<uint32_t>(metrics.fEndExcludingWhitespaces));
      if (from >= to) continue;
      const auto rects = paragraph_.getRectsForRange(from, to);
      if (rects.empty()) continue;
      const double advance = std::max(0.0, static_cast<double>(rects.back().rect.fRight - rects.front().rect.fLeft));
      rounding += snapUp(advance) - advance;
    }
    // blink computes expansion from the rounded widths of the unexpanded fragments
    return static_cast<SkScalar>(std::max(0.0, available - rounding));
  }
  bool justifyLastLine() const override { return justifyLast_; }
 private:
  InlineParagraph& paragraph_;
  const Built& built_;
  const std::vector<InlineItem>& items_;
  bool justify_, justifyLast_;
  std::vector<LineMetrics> formatMetrics_;
  bool noWrap(size_t start) const {
    return noWrap_ && std::any_of(extents_.begin(), extents_.end(), [start](const LineExtent& box) {
      return box.noWrap && box.start <= start && box.end > start;
    });
  }
  // a line broken again may widen with its shorter height, but stays a
  // hundredth below the content that did not fit, so it settles
  InlineRect capped(InlineRect rect) const {
    const double limit = unfit_ - 0.01;
    if (rect.y != top_ || rect.width <= limit) return rect;
    // the line keeps its inline start edge
    if (rtl_) rect.x += rect.width - limit;
    rect.width = limit;
    return rect;
  }
  InlineRect room(double top, double height, double required, bool fitIndent = true) {
    const double indent = (fitted.lines.empty() ? indent_ : 0) + cloneStart_;
    const double insets = fitIndent ? indent + cloneEnd_ : 0;
    InlineRect rect = space_ ? space_->available(top, height, std::max(0.0, breakWidth(required) + insets))
                             : InlineRect{0, top, width_, 0};
    rect.x += rtl_ ? cloneEnd_ : indent;
    rect.width = std::max(0.0, rect.width - insets);
    return rect;
  }
  peach_block::LineSpace* space_;
  std::span<const AlignmentBox> boxes_;
  std::vector<uint8_t> active_;
  double cloneStart_ = 0, cloneEnd_ = 0, breakLimit_ = INFINITY;
  double width_, indent_, top_ = 0, maximum_ = 0, height_ = 0, required_ = INFINITY;
  // the width the paragraph last broke the current line in, and the narrowest
  // content that did not fit it in place
  double broken_ = NAN, unfit_ = INFINITY;
  bool rebroken_ = false;
  SkScalar finalAdvance_ = 0;
  InlineRect pending_;
  std::vector<LineExtent> extents_;
  std::vector<InlineFloat> floats_;
  size_t nextFloat_ = 0, committedFloat_ = 0;
  uint8_t clear_ = 0;
  bool noWrap_;
  bool rtl_;
  bool retry_ = false;
};

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
class FrozenInlineSource final : public Source {
 public:
  struct Slot {
    std::string_view utf8;
    uint64_t revision;
    size_t textStart;
    size_t face;
    bool text, rtl;
  };
  struct MetricFace {
    Face face;
    FontBox box;
    TextStyle style;
  };

  FrozenInlineSource(FontCollection& fonts, uint64_t generation) : fonts_(&fonts), generation_(generation) {}
  bool text(int32_t node) override { return record(node).text; }
  bool rightToLeft(int32_t node) override { return record(node).rtl; }
  size_t textStart(int32_t node) override { return record(node).textStart; }
  std::string_view utf8(int32_t node) override { return record(node).utf8; }
  uint64_t revision(int32_t node) override { return record(node).revision; }
  Face face(int32_t node) override { return metricFace(node).face; }
  const MetricFace& metricFace(int32_t node) const { return faces[record(node).face]; }
  FontCollection* fonts() override { return fonts_; }
  uint64_t fontGeneration() override { return generation_; }

  const FontBox& fontBox(const Face& face) const {
    const auto found = std::ranges::find_if(faces, [&](const auto& entry) {
      return sameFace(entry.face, face);
    });
    SkASSERT_RELEASE(found != faces.end());
    return found->box;
  }

  std::vector<uint32_t> slotIndices;
  std::vector<Slot> slots;
  std::vector<MetricFace> faces;
  CoreTextResolvedFonts resolvedFonts;

 private:
  const Slot& record(int32_t node) const {
    SkASSERT_RELEASE(static_cast<size_t>(node) < slotIndices.size());
    const auto index = slotIndices[node];
    SkASSERT_RELEASE(index < slots.size());
    return slots[index];
  }
  FontCollection* fonts_;
  uint64_t generation_;
};
#endif

class Paragraphs final : public Engine {
 public:
  Paragraphs(Source& source, ParagraphFactory* factory)
      : source_(source), factory_(factory), unicode_(SkUnicodes::ICU::Make()) {}

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  ~Paragraphs() override {
    if (!frozenSource_ && factory_ == makeCoreTextParagraph) shapes_.clear();
  }

  std::unique_ptr<peach_block::FrozenInlineLayout> freezeForLayout(std::span<const int32_t> nodes) override {
    FontCollection* fonts = source_.fonts();
    if (factory_ != makeCoreTextParagraph || !fonts) return {};
    const size_t need = size_t(*std::ranges::max_element(nodes)) + 1;
    glyphs_->resize(std::max(glyphs_->size(), need));
    glyphGens_->resize(std::max(glyphGens_->size(), need), 0);
    struct Batch final : peach_block::FrozenInlineLayout {
      FrozenInlineSource source;
      std::vector<std::vector<Glyphs>>& glyphs;
      std::vector<uint64_t>& glyphGens;
      Paragraphs& owner;
      Batch(FontCollection& fonts, uint64_t generation, std::vector<std::vector<Glyphs>>& glyphs,
            std::vector<uint64_t>& glyphGens, Paragraphs& owner)
          : source(fonts, generation), glyphs(glyphs), glyphGens(glyphGens), owner(owner) {}
      std::unique_ptr<InlineEngine> makeWorker() const override {
        auto& workerSource = const_cast<FrozenInlineSource&>(source);
        auto engine = std::make_unique<Paragraphs>(workerSource, makeCoreTextParagraph);
        engine->frozenSource_ = &source;
        engine->glyphs_ = &glyphs;
        engine->glyphGens_ = &glyphGens;
        return engine;
      }
      void buildWorkerInputs(InlineEngine& target, peach_block::Tree& tree,
                             std::span<const peach_block::ColdInlineBlock> blocks) const override {
        auto& worker = static_cast<Paragraphs&>(target);
        worker.coldContexts_.reserve(blocks.size());
        size_t next = 0;
        std::vector<InlineItem> items;
        for (CoreTextPreparation entry; worker.nextColdLayout(tree, blocks, next, items, entry);)
          worker.coldInputs_.push_back(entry);
      }
      void shapeWorkerInputs(std::span<const std::unique_ptr<InlineEngine>> workers,
                             const std::function<void()>& ownerWork) override {
        size_t capacity = 0;
        for (const auto& engine : workers)
          capacity += static_cast<Paragraphs&>(*engine).coldInputs_.size();
        size_t group = 0, next = 0;
        owner.shapes_.prepare(capacity, source.fontGeneration(), [&](CoreTextPreparation& entry) {
          while (group < workers.size()) {
            const auto& inputs = static_cast<Paragraphs&>(*workers[group]).coldInputs_;
            if (next < inputs.size()) {
              entry = inputs[next++];
              entry.workerGroup = group;
              return true;
            }
            ++group;
            next = 0;
          }
          return false;
        }, true, ownerWork);
        for (const auto& engine : workers) static_cast<Paragraphs&>(*engine).coldInputs_.clear();
      }
    };
    auto batch = std::make_unique<Batch>(*fonts, source_.fontGeneration(), *glyphs_, *glyphGens_, *this);
    auto& frozen = batch->source;
    frozen.slots.reserve(nodes.size());
    frozen.slotIndices.resize(size_t(*std::ranges::max_element(nodes)) + 1, UINT32_MAX);
    struct FaceKeyHash {
      size_t operator()(const FaceKey& key) const {
        size_t hash = 0;
        for (const auto part : key)
          hash ^= std::hash<uint64_t>{}(part) + size_t{0x9e3779b9} + (hash << 6) + (hash >> 2);
        return hash;
      }
    };
    std::unordered_map<FaceKey, size_t, FaceKeyHash> indices;
    const auto append = [&](Face value) {
      const auto box = fontBox(value);
      auto style = textStyle(value);
      frozen.resolvedFonts.resolve(style, *fonts);
      frozen.faces.push_back({std::move(value), box, std::move(style)});
    };
    for (int32_t node : nodes) {
      size_t faceIndex;
      if (const auto key = source_.faceKey(node)) {
        const auto [entry, inserted] = indices.try_emplace(*key, frozen.faces.size());
        faceIndex = entry->second;
        if (inserted) append(face(node));
      } else {
        auto current = face(node);
        const auto found = std::ranges::find_if(frozen.faces, [&](const auto& entry) {
          return sameFace(entry.face, current);
        });
        faceIndex = found - frozen.faces.begin();
        if (found == frozen.faces.end()) append(std::move(current));
      }
      frozen.slotIndices[node] = static_cast<uint32_t>(frozen.slots.size());
      frozen.slots.push_back({source_.utf8(node), source_.revision(node), source_.textStart(node),
          faceIndex, source_.text(node), source_.rightToLeft(node)});
    }
    return batch;
  }
#endif

  bool batchesColdLayout() const override {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    return factory_ == makeCoreTextParagraph;
#else
    return false;
#endif
  }

  void prepareColdLayout(peach_block::Tree& tree, std::span<const peach_block::ColdInlineBlock> blocks) override {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (!source_.fonts()) return;
    coldContexts_.reserve(blocks.size());
    size_t nextBlock = 0;
    std::vector<InlineItem> items;
    shapes_.prepare(blocks.size(), source_.fontGeneration(), [&](CoreTextPreparation& entry) {
      return nextColdLayout(tree, blocks, nextBlock, items, entry);
    });
#endif
  }

#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  bool nextColdLayout(peach_block::Tree& tree, std::span<const peach_block::ColdInlineBlock> blocks,
                      size_t& nextBlock, std::vector<InlineItem>& items, CoreTextPreparation& entry) {
    while (nextBlock < blocks.size()) {
      const auto [block, width] = blocks[nextBlock++];
      items.clear();
      const bool rtl = source_.rightToLeft(block);
      if (!peach_block::widthIndependentInlineItems(tree, block, rtl, items) || items.empty()) continue;
      const auto [contextEntry, inserted] = coldContexts_.try_emplace(items.front().node);
      if (!inserted) continue;
      auto& built = context(block, items, rtl, kRegular, &contextEntry->second);
      if (!built.paragraph) continue;
      const bool unwrapped = built.text.size() <= 96;
      const auto hint = !unwrapped && std::isfinite(width) && width > 0 && width < 1e9
          ? std::optional<SkScalar>(width) : std::nullopt;
      entry = {built.paragraph.get(), unwrapped, hint};
      if (unwrapped) built.width = 1e9;
      return true;
    }
    return false;
  }
#endif

  void finishColdLayout() override { coldContexts_.clear(); }

  const std::vector<Glyphs>& glyphs(int32_t node) const override {
    static const std::vector<Glyphs> none;
    return static_cast<size_t>(node) < glyphs_->size() ? (*glyphs_)[node] : none;
  }

  std::vector<peach_inline::CapturedLine> captureLines(
      int32_t node, std::span<const InlineRect> fragments) const override {
    const auto source = source_.utf8(node);
    struct Line {
      size_t start = SIZE_MAX;
      const EllipsizedLine* ellipsis = nullptr;
    };
    std::map<double, Line> starts;
    for (const auto& run : glyphs(node)) {
      if (run.ellipsizedLine) {
        starts[run.baseline].ellipsis = run.ellipsizedLine.get();
      } else if (!run.sourceOffsets.empty()) {
        auto& line = starts[run.baseline];
        line.start = std::min<size_t>(line.start, *std::ranges::min_element(run.sourceOffsets));
      }
    }
    if (starts.size() != fragments.size() || starts.empty()) return {};

    const auto face = source_.face(node);
    std::vector<peach_inline::CapturedLine> lines;
    lines.reserve(starts.size());
    for (auto at = starts.begin(); at != starts.end(); ++at) {
      const auto [start, ellipsis] = at->second;
      if (ellipsis) {
        auto frame = fragments[lines.size()];
        const double left = ellipsis->rtl ? ellipsis->edge : frame.x;
        const double right = ellipsis->rtl ? frame.x + frame.width : ellipsis->edge;
        frame.x = left;
        frame.width = std::max(0.0, right - left);
        lines.push_back({ellipsis->text, frame, at->first});
        continue;
      }
      const auto next = std::next(at);
      const size_t end = next == starts.end() ? source.size() : next->second.start;
      if (start >= end || end > source.size()) return {};
      bool afterSpace = false;
      auto text = collapse(source.substr(start, end - start), face.whiteSpace,
                           afterSpace, nullptr);
      const auto last = text.find_last_not_of(collapses(face.whiteSpace) ? " \r\n" : "\r\n");
      text.resize(last == std::string::npos ? 0 : last + 1);
      if (face.textTransform) transformText(text, face.textTransform);
      lines.push_back({std::move(text), fragments[lines.size()], at->first});
    }
    return lines;
  }

  uint64_t glyphGeneration(int32_t node) const override {
    return static_cast<size_t>(node) < glyphGens_->size() ? (*glyphGens_)[node] : 0;
  }

  void touchGlyphGen(int32_t node) {
    if (static_cast<size_t>(node) >= glyphGens_->size()) glyphGens_->resize(node + 1, 0);
    ++(*glyphGens_)[node];
  }

  void retire(int32_t node) override {
    if (static_cast<size_t>(node) < glyphs_->size()) std::vector<Glyphs>().swap((*glyphs_)[node]);
    touchGlyphGen(node);
    if (contexts_.find(node)) contexts_.remove(node);
  }

  void purgeCache() override {
    contexts_.reset();
    fontBoxes_ = {};
    fontBoxFonts_.reset();
    fontBoxFontGeneration_ = 0;
    nextFontBox_ = 0;
    singleRuns_ = {};
    runFonts_.reset();
    runFontGeneration_ = 0;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (factory_ == makeCoreTextParagraph) shapes_.clear();
#endif
  }

  std::string_view textRun(int32_t node) {
    const auto text = source_.utf8(node);
    return text.substr(std::min(text.size(), source_.textStart(node)));
  }

  bool text(int32_t node) override { return source_.text(node); }
  bool whitespaceOnly(int32_t node) override {
    const auto text = textRun(node);
    if (text.empty()) return true;
    if (text.find_first_not_of(" \t\n\r\f") != std::string_view::npos) return false;
    Face storage;
    const auto mode = sourceFace(node, storage).whiteSpace;
    return collapses(mode) && ((mode != kPreLine && mode != kPreLineNowrap) || text.find('\n') == std::string_view::npos);
  }
  peach_block::CellAlign cellAlignment(int32_t node) override {
    Face storage;
    switch (sourceFace(node, storage).verticalAlign) {
      case VerticalAlign::top: return peach_block::kCellTop;
      case VerticalAlign::middle: return peach_block::kCellMiddle;
      case VerticalAlign::bottom: return peach_block::kCellBottom;
      default: return peach_block::kCellBaseline;
    }
  }

  InitialLetterMetrics initialLetterMetrics(int32_t paragraph, int32_t letter, double size,
                                            double width) override {
    auto block = source_.face(paragraph);
    auto cap = source_.face(letter);
    const FontBox strut = fontBox(block), original = fontBox(cap);
    const double glyphHeight = original.capHeight > 0 ? original.capHeight : original.ascent;
    const double capHeight = strut.capHeight > 0 ? strut.capHeight : strut.ascent;
    const double desired = strut.lineHeight * (size - 1) + capHeight;
    const double adjusted = glyphHeight > 0 && cap.fontSize > 0
        ? std::clamp(desired * cap.fontSize / glyphHeight, 1.0, 10000.0) : cap.fontSize;
    const double indent = block.textIndent.unit == peach_block::kPercent
        ? snap(width * block.textIndent.value / 100) : snap(block.textIndent.value);
    return {extent(strut).above, strut.lineHeight,
            cap.fontSize > 0 ? adjusted / cap.fontSize : 1,
            std::isfinite(indent) ? indent : 0};
  }

  double setInitialLetterScale(double scale) override {
    return std::exchange(initialLetterScale_, scale);
  }

  void layout(int32_t container, const std::vector<InlineItem>& items, double width, bool firstLine,
              InlineLayout mode, InlineLines& out, const std::vector<size_t>& cursors,
              peach_block::LineSpace* space) override {
    auto* entry = !space && cursors.empty() ? singleRun(container, items, firstLine) : nullptr;
    if (!entry) {
      layoutItems(container, items, width, firstLine, mode, out, cursors, space);
      return;
    }
    if (mode != InlineLayout::Place) {
      for (const auto& measure : entry->measures) {
        if (measure && measure->width == width && measure->mode == mode) {
          out = measure->lines;
          return;
        }
      }
      layoutItems(container, items, width, firstLine, mode, out, cursors, space);
      entry->measures[entry->nextMeasure] = RunMeasure{width, mode, out};
      entry->nextMeasure = (entry->nextMeasure + 1) % entry->measures.size();
      return;
    }
    const int32_t slot = items.front().node;
    if (entry->layout && entry->layout->width == width) {
      out = entry->layout->lines;
      if (static_cast<size_t>(slot) >= glyphs_->size()) glyphs_->resize(slot + 1);
      (*glyphs_)[slot] = entry->layout->glyphs;
      touchGlyphGen(slot);
      return;
    }
    layoutItems(container, items, width, firstLine, mode, out, cursors, space);
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (!frozenSource_)
#endif
      out.inkRevision = ++nextInkRevision_;
    entry->layout = RunLayout{width, out, (*glyphs_)[slot]};
#if defined(__ANDROID__)
    // singleRuns_ and glyphs_ now hold the shaped result; drop the full SkParagraph build
    if (contexts_.find(slot)) contexts_.remove(slot);
#endif
  }

  void widths(int32_t container, const std::vector<InlineItem>& items, bool firstLine, double& min,
              double& max) override {
    auto* entry = singleRun(container, items, firstLine);
    if (entry && entry->widths) {
      std::tie(min, max) = *entry->widths;
      return;
    }
    itemWidths(container, items, firstLine, min, max);
    if (entry) entry->widths = std::pair{min, max};
  }

 private:
  struct RunLayout {
    double width;
    InlineLines lines;
    std::vector<Glyphs> glyphs;
  };

  struct RunMeasure {
    double width;
    InlineLayout mode;
    InlineLines lines;
  };

  struct SingleRun {
    std::string text;
    Face block, run;
    bool rtl, firstLine;
    std::optional<std::pair<double, double>> widths;
    std::optional<RunLayout> layout;
    std::array<std::optional<RunMeasure>, 2> measures{};
    size_t nextMeasure = 0;
  };

  // a frozen batch shares one face per style; other sources build a face per call
  const Face& face(int32_t node, Face& storage) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (frozenSource_ && initialLetterScale_ <= 0) return frozenSource_->metricFace(node).face;
#endif
    return storage = face(node);
  }
  const Face& sourceFace(int32_t node, Face& storage) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (frozenSource_) return frozenSource_->metricFace(node).face;
#endif
    return storage = source_.face(node);
  }
  FontBox fontBox(int32_t node, const Face& face) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (frozenSource_ && initialLetterScale_ <= 0) return frozenSource_->metricFace(node).box;
#endif
    return fontBox(face);
  }

  Face face(int32_t node) {
    Face value = source_.face(node);
    if (initialLetterScale_ > 0) {
      value.fontSize *= initialLetterScale_;
      value.lineHeight = NAN;
      value.verticalAlign = VerticalAlign::baseline;
      value.textIndent = {0, peach_block::kPoint};
      value.align = kStart;
      value.alignLast = kAuto;
      value.wrapStyle = Wrap::autoWrap;
      value.lineClamp = 0;
    }
    return value;
  }

  SingleRun* singleRun(int32_t container, const std::vector<InlineItem>& items, bool firstLine) {
    if (initialLetterScale_ || items.size() != 1 || items.front().kind != InlineItem::kRun || items.front().continuation ||
        items.front().clear || items.front().anonymousTable) return nullptr;
    const int32_t slot = items.front().node;
    const auto text = textRun(slot);
    if (text.size() > 256) return nullptr;
    auto* fonts = source_.fonts();
    if (!fonts) return nullptr;
    const uint64_t fontGen = source_.fontGeneration();
    if (fonts != runFonts_.get() || fontGen != runFontGeneration_) {
      singleRuns_ = {};
      runFonts_ = sk_ref_sp(fonts);
      runFontGeneration_ = fontGen;
    }
    // identical runs can share both intrinsic measurements and placed glyphs
    auto& entry = singleRuns_[std::hash<std::string_view>{}(text) % singleRuns_.size()];
    const bool rtl = source_.rightToLeft(container);
    Face blockStorage, runStorage;
    const Face& block = sourceFace(container, blockStorage);
    const Face& run = sourceFace(slot, runStorage);
    if (!entry || entry->text != text || entry->rtl != rtl || entry->firstLine != firstLine ||
        !sameFace(entry->block, block) || !sameFace(entry->run, run))
      entry.emplace(SingleRun{std::string(text), block, run, rtl, firstLine, {}, {}});
    return &*entry;
  }

  void layoutItems(int32_t container, const std::vector<InlineItem>& items, double width, bool firstLine,
                   InlineLayout mode, InlineLines& out, const std::vector<size_t>& cursors,
                   peach_block::LineSpace* space) {
    const size_t count = items.size();
    out = {};
    const bool measure = mode == InlineLayout::Measure;
    if (!measure) {
      out.rects.assign(count, {});
      out.cursors.assign(cursors.size(), {});
      out.fragments.assign(count, {});
    }
    if (mode == InlineLayout::Place) {
      for (const InlineItem& item : items) {
        if (item.kind != InlineItem::kRun) continue;
        if (static_cast<size_t>(item.node) >= glyphs_->size()) glyphs_->resize(item.node + 1);
        (*glyphs_)[item.node].clear();
        touchGlyphGen(item.node);
      }
    }
    const bool rtl = source_.rightToLeft(container);
    Face rootStorage;
    const Face& rootFace = face(container, rootStorage);
    const double indent = !firstLine ? 0 : rootFace.textIndent.unit == peach_block::kPercent
        ? snap(width * rootFace.textIndent.value / 100) : snap(rootFace.textIndent.value);
    const bool justifyLast = rootFace.alignLast == kJustify;
    const auto clones = [](const InlineItem& item) {
      return item.kind == InlineItem::kOpen && peach_style_store::clonesDecoration(item.node);
    };
    const bool hasClones = std::any_of(items.begin(), items.end(), clones);
    const bool constrained = space || indent != 0 || rootFace.align == kJustify || justifyLast || hasClones;
    Built empty;
    Built& built = items.empty() ? empty : context(container, items, rtl,
        constrained ? kConstrained : kRegular);
    if (!built.paragraph) {
      if (measure || built.start.size() != count) return;
      if (space) {
        space->resetLine();
        for (const InlineItem& item : items)
          if (item.kind == InlineItem::kFloat)
            space->placeFloat(item.node, item.initialLetter ? space->initialLineTop() : 0, 0, 0);
        space->commitLine();
      }
      const InlineRect room = space ? space->available(0, 0, 0) : InlineRect{0, 0, width, 0};
      for (size_t i = 0; i < count; ++i) if (items[i].kind == InlineItem::kOpen) {
        out.rects[i] = {room.x, room.y, 0, 0};
        out.phantom.push_back(i);
      }
      if (!out.cursors.empty()) {
        const auto align = physicalAlign(rootFace.align, rtl);
        const double x = room.x + (align == kRight ? room.width : align == kCenter ? room.width / 2 : 0);
        for (auto& cursor : out.cursors) cursor = {x, room.y};
      }
      return;
    }
    InlineParagraph& paragraph = *built.paragraph;
    const bool bounded = std::isfinite(width);
    STArray<4, FontBox> boxes;
    STArray<5, AlignmentBox> alignments;
    STArray<4, uint8_t> whiteSpace;
    boxes.resize(count);
    alignments.resize(count + 1);
    whiteSpace.push_back_n(count, kNormal);
    const auto configure = [](AlignmentBox& box, const Face& face, const FontBox& font, Extent own) {
      box.fontSize = face.fontSize;
      box.ascent = font.ascent;
      box.descent = font.descent;
      box.xHeight = font.xHeight;
      box.lineHeight = font.lineHeight;
      box.extent = own;
    };
    // fractional keeps ios natural font metrics; otherwise each face keeps its
    // rounded ascent and descent
    const auto metricsFace = [](const Face& face, bool fractional, Face& storage) -> const Face& {
      if (fractional || !face.iosMetrics) return face;
      storage = face;
      storage.iosMetrics = false;
      return storage;
    };
    const auto configureBoxes = [&](bool fractional) {
      Face rootMetrics;
      const Face& root = metricsFace(rootFace, fractional, rootMetrics);
      const FontBox rootFont = fontBox(container, root);
      configure(alignments[0], root, rootFont, extent(rootFont));
      STArray<4, int32_t> parents{0};
      for (size_t i = 0; i < count; ++i) {
        const auto& item = items[i];
        alignments[i + 1].parent = parents.back();
        if (item.kind == InlineItem::kClose) {
          if (parents.size() > 1) parents.pop_back();
          continue;
        }
        if (item.kind == InlineItem::kFloat) continue;
        Face storage, metrics;
        const Face& face = metricsFace(this->face(item.node, storage), fractional, metrics);
        whiteSpace[i] = face.whiteSpace;
        boxes[i] = fontBox(item.node, face);
        configure(alignments[i + 1], face, boxes[i], item.kind == InlineItem::kAtomicInline
            ? Extent{item.ascent, item.descent} : extent(boxes[i]));
        if (item.kind != InlineItem::kRun && !item.anonymousTable) {
          alignments[i + 1].align = face.verticalAlign;
          alignments[i + 1].value = face.verticalOffset;
        }
        if (item.kind == InlineItem::kOpen) parents.push_back(static_cast<int32_t>(i + 1));
      }
    };
    configureBoxes(true);
    const FittedLines* fitted = constrained ? &built.fitted : nullptr;
    if (constrained && (space || built.width != width || built.indent != indent)) {
      std::vector<LineExtent> extents;
      std::vector<InlineFloat> floats;
      std::vector<size_t> open;
      bool preserved = false;
      for (size_t i = 0; i < count; ++i) {
        const auto& item = items[i];
        if (item.kind == InlineItem::kFloat) {
          floats.push_back({built.utf8[i], item.node, preserved});
          continue;
        }
        if (item.kind == InlineItem::kRun && built.start[i] != built.end[i])
          preserved = built.preserved[i];
        if (item.kind == InlineItem::kClose) {
          if (!open.empty()) {
            LineExtent& box = extents[open.back()];
            box.end = i + 1 < count ? built.utf8[i + 1] : built.text.size();
            box.empty = box.empty && box.start == box.end;
            const auto& opening = items[box.box - 1];
            if (clones(opening)) {
              box.cloneStart = opening.inner;
              box.cloneEnd = item.inner;
            }
            // empty tags after a soft break stay with the preceding line's content
            if (box.empty && box.start > 0 && built.text[box.start - 1] != '\n') {
              size_t before = box.start;
              while (before > 0 && built.text[before - 1] == ' ') --before;
              if (before > 0) box.start = before - 1;
            }
            open.pop_back();
          }
          continue;
        }
        extents.push_back({built.utf8[i], i + 1 < count ? built.utf8[i + 1] : built.text.size(),
                           item.kind == InlineItem::kOpen && built.start[i] == built.end[i],
                           item.kind == InlineItem::kRun &&
                               noSoftWrap(whiteSpace[i]), item.continuation,
                           item.clear && built.forced[i] ? item.clear : uint8_t{0}, i + 1});
        if (item.kind == InlineItem::kOpen) open.push_back(extents.size() - 1);
      }
      LineFitter fitter(space, alignments, width, indent,
          noSoftWrap(rootFace.whiteSpace), std::move(extents), std::move(floats),
          paragraph, built, items, rootFace.align == kJustify, justifyLast, rtl);
      paragraph.layout(static_cast<SkScalar>(width), &fitter);
      built.fitted = std::move(fitter.fitted);
      // float placement updates the caller's exclusion space on every pass
      built.width = space ? NAN : width;
      built.indent = indent;
    } else if (!constrained) {
      const auto extent = static_cast<SkScalar>(bounded ? std::max(0.0, width) : 1e9);
      if (bounded && rootFace.wrapStyle == Wrap::balance) built.layoutBalanced(extent);
      else if (bounded && !rtl && !rootFace.lineClamp && rootFace.wrapStyle == Wrap::pretty)
        built.layoutPretty(extent);
      else built.layout(extent);
    }
    std::vector<LineMetrics> metrics;
    paragraph.getLineMetrics(metrics);
    size_t lineCount = metrics.size();
    // as in blink, a forced break that ends the context starts no line
    if (lineCount > 1 && metrics[lineCount - 2].fHardBreak &&
        metrics[lineCount - 2].fEndIncludingNewline >= built.end.back())
      --lineCount;
    if (!lineCount) return;
    const bool clamped = rootFace.lineClamp && rootFace.lineClamp < lineCount;
    if (clamped) lineCount = rootFace.lineClamp;
    // textkit sizes an unclamped single line by its rounded ascent and descent,
    // and wrapped, clamped or truncated text by its fractional font height
    // (TESTED: iOS 27 one-line 13pt rows step 27pt under a 12pt gap; a
    // truncated 16pt title over two clamped 14pt lines fills 53pt)
    const bool fractional = rootFace.iosMetrics &&
        (lineCount > 1 || rootFace.lineClamp || rootFace.ellipsizes);
    if (rootFace.iosMetrics && !fractional) configureBoxes(false);
    const auto visibleEnd = clamped ? static_cast<uint32_t>(metrics[lineCount - 1].fEndIncludingNewline) : UINT_MAX;
    // each line's range, and its end before trailing white space
    STArray<4, uint32_t> lineStart, lineEnd, lineNext;
    lineStart.resize(lineCount);
    lineEnd.resize(lineCount);
    lineNext.resize(lineCount);
    uint32_t previous = 0;
    for (size_t line = 0; line < lineCount; ++line) {
      lineStart[line] = previous;
      lineEnd[line] = static_cast<uint32_t>(metrics[line].fEndExcludingWhitespaces);
      const uint32_t preservedEnd = static_cast<uint32_t>(metrics[line].fHardBreak
          ? metrics[line].fEndIndex : metrics[line].fEndIncludingNewline);
      for (size_t index = 0; index < count; ++index) {
        if (built.preserved[index] && built.start[index] < preservedEnd &&
            built.end[index] > previous)
          lineEnd[line] = std::max(lineEnd[line], std::min(built.end[index], preservedEnd));
      }
      lineNext[line] = line + 1 == lineCount ? UINT_MAX
                                             : static_cast<uint32_t>(metrics[line].fEndIncludingNewline);
      previous = lineNext[line];
    }
    const auto lineOf = [&](uint32_t index) {
      size_t line = 0;
      while (line + 1 < lineCount && index >= lineNext[line]) ++line;
      return line;
    };
    const auto emptyLineOf = [&](uint32_t index) {
      const size_t line = lineOf(index);
      return line > 0 && index == lineStart[line] && !metrics[line - 1].fHardBreak ? line - 1 : line;
    };
    STArray<4, int32_t> closeOf;
    closeOf.push_back_n(count, -1);
    STArray<4, size_t> open;
    for (size_t index = 0; index < count; ++index) {
      if (items[index].kind == InlineItem::kOpen) open.push_back(index);
      if (items[index].kind == InlineItem::kClose && !open.empty()) {
        closeOf[open.back()] = static_cast<int32_t>(index);
        open.pop_back();
      }
    }
    // the root inline box's strut sits on every line (css 2 10.8.1)
    STArray<4, double> above, below;
    above.resize(lineCount);
    below.resize(lineCount);
    const auto afterFinalBreak = [&](size_t index) {
      return !built.text.empty() && built.text.back() == '\n' && built.start[index] == built.end.back();
    };
    const auto rangeEnd = [&](size_t index) {
      const auto end = items[index].kind == InlineItem::kOpen && closeOf[index] >= 0
          ? built.end[closeOf[index]] : built.end[index];
      return std::min(end, visibleEnd);
    };
    STArray<4, size_t> itemLine;
    itemLine.resize(count);
    for (size_t i = 0; i < count; ++i)
      itemLine[i] = built.start[i] >= rangeEnd(i) ? emptyLineOf(built.start[i]) : lineOf(built.start[i]);
    struct Shifts { size_t first = SIZE_MAX; std::vector<double> values; };
    STArray<4, Shifts> shifts;
    STArray<5, uint8_t> active;
    struct Continuation { double start = 0, end = 0; };
    std::vector<std::vector<Continuation>> insets;
    if (hasClones && !measure) insets.resize(count);
    if (!measure) shifts.resize(count);
    active.resize(count + 1);
    for (size_t line = 0; line < lineCount; ++line) {
      std::fill(active.begin(), active.end(), 0);
      active[0] = 1;
      for (size_t index = 0; index < count; ++index) {
        const InlineItem& item = items[index];
        if (item.kind == InlineItem::kClose || item.kind == InlineItem::kFloat) continue;
        const uint32_t start = built.start[index], end = rangeEnd(index);
        if (start >= end) {
          if (item.kind != InlineItem::kOpen || item.continuation || afterFinalBreak(index)) continue;
          if (fitted && fitted->phantom(built.utf8[index])) continue;
          active[index + 1] = line == itemLine[index];
        } else if (item.kind == InlineItem::kAtomicInline) {
          active[index + 1] = line == itemLine[index];
        } else active[index + 1] = line >= itemLine[index] && lineStart[line] < end;
      }
      if (!insets.empty()) {
        Continuation edges;
        for (size_t i = count; i-- > 0;) {
          if (!active[i + 1] || closeOf[i] < 0) continue;
          const bool before = built.start[i] < lineStart[line];
          const bool after = lineEnd[line] < rangeEnd(i);
          if (clones(items[i])) {
            if (before) edges.start += items[i].inner;
            if (after) edges.end += items[closeOf[i]].inner;
          }
          if (before || after) insets[i].push_back({before ? edges.start : 0, after ? edges.end : 0});
        }
      }
      LineAlignment aligned = alignLine(alignments, active, !measure);
      above[line] = aligned.extent.above;
      below[line] = aligned.extent.below;
      if (measure || aligned.shifts.empty()) continue;
      for (size_t index = 0; index < count; ++index) if (active[index + 1]) {
        auto& own = shifts[index];
        if (own.first == SIZE_MAX) own.first = line;
        own.values.resize(line - own.first + 1);
        own.values[line - own.first] = aligned.shifts[index + 1];
      }
    }
    STArray<4, double> baseline;
    baseline.resize(lineCount);
    double top = 0;
    for (size_t line = 0; line < lineCount; ++line) {
      if (fitted) top = fitted->lines[line].y;
      baseline[line] = top + above[line];
      top += above[line] + below[line];
    }
    out.lines = static_cast<int32_t>(lineCount);
    out.height = fitted && !clamped ? std::max(top, fitted->clearedBottom) : top;
    if (fractional && std::isnan(rootFace.lineHeight))
      out.height = std::ceil(out.height * rootFace.deviceScale) / rootFace.deviceScale;
    out.firstBaseline = baseline.front();
    out.lastBaseline = baseline.back();
    if (measure) return;

    bool visualOrder = rtl;
    if (!visualOrder && built.nonAscii) {
      std::vector<SkUnicode::BidiRegion> regions;
      if (unicode_->getBidiRegions(built.text.data(), static_cast<int>(built.text.size()),
                                   SkUnicode::TextDirection::kLTR, &regions))
        visualOrder = std::any_of(regions.begin(), regions.end(), [](const auto& region) {
          return region.level & 1;
        });
    }
    // the horizontal extent of a range on one line
    const auto span = [&](uint32_t from, uint32_t to, double& left, double& right) {
      left = INFINITY;
      right = -INFINITY;
      for (const TextBox& text :
           paragraph.getRectsForRange(from, to)) {
        left = std::min(left, static_cast<double>(text.rect.fLeft));
        right = std::max(right, static_cast<double>(text.rect.fRight));
      }
      return std::isfinite(left);
    };
    const auto logical = [&](uint32_t from, uint32_t to, double& left, double& right) {
      const auto rects = paragraph.getRectsForRange(from, to);
      if (rects.empty()) return false;
      left = rects.front().rect.fLeft;
      right = rects.back().rect.fRight;
      return true;
    };
    const auto advanceTo = [&](size_t line, uint32_t at) {
      const uint32_t to = std::min(at, lineEnd[line]);
      double left, right;
      // measure from lineStart so multi-code-unit clusters (surrogate pairs, vs16, zwj) are never split
      if (to <= lineStart[line] || !logical(lineStart[line], to, left, right)) return metrics[line].fLeft;
      return right;
    };
    // blink snaps each text fragment's width up to its layout unit, so later
    // content on a line drifts right of skparagraph's positions. each line
    // keeps its fragments' ends and the drift after each, in visual order for bidi
    STArray<4, STArray<4, std::pair<double, double>>> drifts;
    drifts.resize(lineCount);
    for (size_t index = 0; index < count; ++index) {
      const uint32_t start = built.start[index], end = built.end[index];
      if (items[index].kind != InlineItem::kRun || start >= end) continue;
      const bool preWrap = whiteSpace[index] == kPreWrap;
      for (size_t line = lineOf(start); line < lineCount && lineStart[line] < end; ++line) {
        const uint32_t from = std::max(start, lineStart[line]);
        const uint32_t to = std::min(end, lineEnd[line]);
        if (from >= to) continue;
        const uint32_t split = preWrap && line + 1 < lineCount && !metrics[line].fHardBreak
            ? std::clamp(static_cast<uint32_t>(metrics[line].fEndExcludingWhitespaces), from, to) : from;
        uint32_t cursor = from;
        auto& fragments = drifts[line];
        for (const uint32_t edge : {split, to}) {
          if (cursor >= edge) continue;
          if (visualOrder) {
            for (const TextBox& fragment :
                 paragraph.getRectsForRange(cursor, edge)) {
              const double advance = std::max(0.0, static_cast<double>(fragment.rect.width()));
              fragments.emplace_back(fragment.rect.fRight, snapUp(advance) - advance);
            }
            cursor = edge;
            continue;
          }
          double left, right;
          if (!logical(cursor, edge, left, right)) continue;
          const double before = fragments.empty() ? 0 : fragments.back().second;
          fragments.emplace_back(edge, before + snapUp(std::max(0.0, right - left)) - (right - left));
          cursor = edge;
        }
      }
    }
    if (visualOrder) {
      for (auto& fragments : drifts) {
        std::sort(fragments.begin(), fragments.end());
        double total = 0;
        for (auto& [end, correction] : fragments) {
          total += correction;
          correction = total;
        }
      }
    }
    const auto drift = [&](size_t line, uint32_t index, double x) {
      const double at = visualOrder ? x + 1e-4 : index;
      double value = 0;
      for (const auto& [end, total] : drifts[line]) {
        if (end > at) break;
        value = total;
      }
      return value;
    };
    STArray<4, double> offset;
    offset.push_back_n(lineCount, 0.0);
    for (size_t line = 0; line < lineCount; ++line) {
      // skparagraph shifts each left aligned line by half its first letter
      // spacing; css letter spacing trails each letter
      offset[line] = -metrics[line].fLeft + (fitted ? fitted->lines[line].x : 0);
      const uint8_t align = physicalAlign((line + 1 == lineCount || metrics[line].fHardBreak) &&
              rootFace.alignLast != kAuto ? rootFace.alignLast : rootFace.align, rtl);
      if (!bounded || align == kLeft || align == kJustify) continue;
      uint32_t alignmentEnd = lineEnd[line];
      if (line + 1 < lineCount && !metrics[line].fHardBreak &&
          alignmentEnd > metrics[line].fEndExcludingWhitespaces) {
        const size_t item = std::upper_bound(built.start.begin(), built.start.end(), alignmentEnd - 1)
            - built.start.begin() - 1;
        if (whiteSpace[item] == kPreWrap)
          alignmentEnd = static_cast<uint32_t>(metrics[line].fEndExcludingWhitespaces);
      }
      double right = metrics[line].fLeft;
      if (visualOrder) {
        double left, extent;
        if (span(lineStart[line], alignmentEnd, left, extent)) right = extent;
      } else right = advanceTo(line, alignmentEnd);
      const double room = (fitted ? fitted->lines[line].x + fitted->lines[line].width : width)
          - right - drift(line, alignmentEnd, right) - offset[line];
      const double shift = rtl && rootFace.clips && align == kRight ? room : std::max(0.0, room);
      offset[line] += align == kCenter ? shift / 2 : shift;
    }
    const auto itemBaseline = [&](size_t index, size_t line) {
      const auto& own = shifts[index];
      return baseline[line] + (line >= own.first && line - own.first < own.values.size()
          ? own.values[line - own.first] : 0);
    };
    // where a line's content before index ends
    const auto lineX = [&](size_t line, uint32_t index) {
      const uint32_t to = std::min(index, lineEnd[line]);
      const double x = advanceTo(line, to);
      return x + offset[line] + drift(line, to, x);
    };
    for (size_t cursor = 0; cursor < cursors.size(); ++cursor) {
      const size_t boundary = cursors[cursor];
      const uint32_t at = boundary < count ? built.start[boundary] : built.end.back();
      if (!built.text.empty() && built.text.back() == '\n' && at == built.end.back()) {
        out.cursors[cursor] = {0, top, top};
      } else {
        const size_t line = lineOf(at);
        const size_t prior = lineOf(at ? at - 1 : 0);
        out.cursors[cursor] = {lineX(line, at), baseline[line] - above[line],
                              at ? baseline[prior] + below[prior] : 0};
      }
    }
    auto placeholders = paragraph.getRectsForPlaceholders();
    for (size_t index = 0; index < count; ++index) if (built.placeholder[index] >= 0) {
      double left, right;
      if (logical(built.start[index], built.end[index], left, right)) {
        auto& rect = placeholders[built.placeholder[index]].rect;
        rect.fLeft = static_cast<SkScalar>(left);
        rect.fRight = static_cast<SkScalar>(right);
      }
    }
    for (size_t index = 0; index < count; ++index) {
      const InlineItem& item = items[index];
      const uint32_t start = built.start[index], end = rangeEnd(index);
      if (item.kind == InlineItem::kClose || start >= visibleEnd) continue;
      InlineRect& rect = out.rects[index];
      if (start >= end) {
        if (item.kind != InlineItem::kOpen) continue;
        // a split continuation can have bounds on an existing line without adding a strut
        if (afterFinalBreak(index)) {
          rect = {0, top, 0, 0};
          continue;
        }
        if (const InlineRect* phantom = fitted ? fitted->phantom(built.utf8[index]) : nullptr) {
          const uint8_t physical = physicalAlign(rootFace.align, rtl);
          const double align = physical == kCenter ? 0.5 : physical == kRight ? 1 : 0;
          rect = {phantom->x + align * phantom->width, phantom->y, 0, 0};
          out.phantom.push_back(index);
          continue;
        }
        const size_t line = emptyLineOf(start);
        const double x = lineX(line, start);
        join(rect, x, x, itemBaseline(index, line) - boxes[index].ascent, itemBaseline(index, line) + boxes[index].descent);
        continue;
      }
      if (item.kind == InlineItem::kAtomicInline) {
        const size_t line = lineOf(start);
        const double anchor = placeholders[built.placeholder[index]].rect.fLeft;
        const double left = anchor + offset[line] + drift(line, start, anchor);
        const double y = itemBaseline(index, line) - item.ascent;
        rect = {left, y, item.width, item.ascent + item.descent};
        continue;
      }
      const FontBox& box = boxes[index];
      const int32_t close = closeOf[index];
      InlineRect emptyBreak;
      for (size_t line = lineOf(start); line < lineCount && lineStart[line] < end; ++line) {
        const uint32_t from = std::max(start, lineStart[line]);
        const uint32_t to = std::min(end, lineEnd[line]);
        if (from >= to) {
          // a forced break alone on its line still has an empty box where
          // the line's content ends
          const bool zeroSizeInline = item.kind == InlineItem::kOpen
              && alignments[index + 1].fontSize == 0;
          const bool enclosesBreak = item.kind == InlineItem::kOpen && metrics[line].fHardBreak &&
              end >= metrics[line].fEndIncludingNewline && start < metrics[line].fEndIncludingNewline;
          if ((!built.forced[index] && !zeroSizeInline && !enclosesBreak) || start >= lineNext[line])
            continue;
          double x = lineX(line, lineEnd[line]);
          double first, last;
          if (rtl && metrics[line].fHardBreak &&
              span(lineStart[line], lineEnd[line], first, last))
            x = first + offset[line] + drift(line, lineStart[line], first);
          if (!enclosesBreak || std::isnan(emptyBreak.width)) {
            join(enclosesBreak ? emptyBreak : rect, x, x,
                 itemBaseline(index, line) - box.ascent, itemBaseline(index, line) + box.descent);
          }
          continue;
        }
        uint32_t contentFrom = from, contentTo = to;
        const bool leadingEdge =
            item.kind == InlineItem::kOpen && built.placeholder[index] >= 0 && from == start;
        const bool trailingEdge = item.kind == InlineItem::kOpen && close >= 0 &&
            built.placeholder[close] >= 0 && to == end;
        if (leadingEdge && item.margin + item.inner < 0) ++contentFrom;
        if (trailingEdge && items[close].margin + items[close].inner < 0) --contentTo;
        double left, right;
        if (contentFrom >= contentTo) {
          if (rtl && trailingEdge)
            left = placeholders[built.placeholder[close]].rect.fLeft + items[close].margin;
          else left = leadingEdge ? placeholders[built.placeholder[index]].rect.fLeft + item.margin
              : advanceTo(line, from) - item.inner;
          right = left + item.inner + (close >= 0 ? items[close].inner : 0);
        } else {
          if (!(item.kind == InlineItem::kRun && !visualOrder ? logical(contentFrom, contentTo, left, right)
                                                             : span(contentFrom, contentTo, left, right))) continue;
          const InlineItem* leading = leadingEdge ? &item : nullptr;
          const InlineItem* trailing = trailingEdge ? &items[close] : nullptr;
          const InlineItem* physicalLeft = rtl ? trailing : leading;
          const InlineItem* physicalRight = rtl ? leading : trailing;
          if (physicalLeft) left += physicalLeft->margin + physicalLeft->inner < 0
              ? -physicalLeft->inner : physicalLeft->margin;
          if (physicalRight) right -= physicalRight->margin + physicalRight->inner < 0
              ? -physicalRight->inner : physicalRight->margin;
        }
        left += offset[line] + drift(line, from, left);
        right += offset[line] + drift(line, to, right);
        if (!insets.empty() && line - itemLine[index] < insets[index].size()) {
          const auto edges = insets[index][line - itemLine[index]];
          left -= rtl ? edges.end : edges.start;
          right += rtl ? edges.start : edges.end;
        }
        join(rect, left, right, itemBaseline(index, line) - box.ascent, itemBaseline(index, line) + box.descent);
        out.fragments[index].push_back(
            {left, itemBaseline(index, line) - box.ascent, right - left, box.ascent + box.descent});
      }
      if (std::isnan(rect.width)) rect = emptyBreak;
    }
    // measuring at other widths must preserve the glyphs in the placed frame
    if (mode != InlineLayout::Place) return;
    struct Trail {
      double cut = NAN;
      double start;
      double edge;
      size_t owner = SIZE_MAX;
      bool firstClipped = false;
      std::optional<TruncatedLine> native;
      std::map<uint32_t, bool> paintedClusters;
    };
    std::vector<Trail> trails;
    SkFont ellipsisFont;
    SkGlyphID ellipsis = 0;
    double markerWidth = 0;
    if (bounded && (rootFace.ellipsizes || clamped)) {
      if (!factory_) {
        auto& fonts = *source_.fonts();
        for (const auto& typeface : fonts.findTypefaces(*rootFace.families, fontStyle(rootFace))) {
          SkFont font(variedTypeface(fonts, typeface, rootFace), rootFace.fontSize);
          ellipsis = font.unicharToGlyph(0x2026);
          if (!ellipsis) continue;
          font.setHinting(SkFontHinting::kNone);
          font.setSubpixel(true);
          markerWidth = font.getWidth(ellipsis);
          ellipsisFont = font;
          break;
        }
      }
      if (factory_ || (ellipsis && markerWidth > 0)) {
        trails.resize(lineCount);
        for (size_t line = 0; line < lineCount; ++line) {
          const double start = fitted ? fitted->lines[line].x : 0;
          const double end = fitted ? start + fitted->lines[line].width : width;
          double left, right;
          if (!span(lineStart[line], lineEnd[line], left, right)) continue;
          const bool clampTail = clamped && line + 1 == lineCount;
          const double correction = drift(line, lineEnd[line], right);
          const bool clips = rootFace.ellipsizes &&
              (rtl ? snap(left + offset[line]) < start : snap(right + offset[line] + correction) > end);
          if (!clampTail && !clips) continue;
          auto& trail = trails[line];
          trail.start = (rtl ? right + correction : left) + offset[line];
          trail.edge = rtl ? INFINITY : -INFINITY;
          if (factory_) {
            trail.native = paragraph.truncate(line, lineEnd[line],
                std::max(0.0, (rtl ? trail.start - start : end - trail.start) - correction));
          } else {
            trail.cut = rtl ? start + markerWidth : end - markerWidth;
          }
        }
      }
    }
    // each text node's glyphs where its fragments sit, in its rect
    paragraph.visit([&](int line, const Paragraph::VisitorInfo* info) {
      if (!info || line < 0 || static_cast<size_t>(line) >= lineCount) return;
      Trail* trail = !trails.empty() && (trails[line].native || std::isfinite(trails[line].cut)) ? &trails[line] : nullptr;
      std::vector<Glyphs>* run = nullptr;
      size_t current = count, sourceIndex = count;
      double glyphBaseline = 0, logicalDrift = 0;
      uint32_t cluster = UINT_MAX;
      double clusterLeft = 0, clusterRight = 0;
      for (int glyph = 0; glyph < info->count; ++glyph) {
        const uint32_t byte = info->utf8Starts[glyph];
        if (sourceIndex == count || byte < built.utf8[sourceIndex] ||
            (sourceIndex + 1 < count && byte >= built.utf8[sourceIndex + 1])) {
          sourceIndex = std::upper_bound(built.utf8.begin(), built.utf8.end(), byte) - built.utf8.begin() - 1;
          if (!visualOrder) logicalDrift = drift(line, std::max(built.start[sourceIndex], lineStart[line]), 0);
        }
        const size_t index = sourceIndex;
        const InlineRect& rect = out.rects[index];
        if (byte >= built.text.size() || items[index].kind != InlineItem::kRun || std::isnan(rect.width) ||
            built.text[byte] == '\n')
          continue;
        const double x = info->origin.fX + info->positions[glyph].fX;
        const double correction = visualOrder ? drift(line, 0, x) : logicalDrift;
        const double placedX = x + offset[line] + correction;
        if (trail) {
          if (cluster != byte) {
            cluster = byte;
            clusterLeft = placedX;
            int next = glyph + 1;
            while (next < info->count && info->utf8Starts[next] == byte) ++next;
            clusterRight = placedX + (next < info->count ? info->positions[next].fX - info->positions[glyph].fX
                : info->font.getWidth(info->glyphs[next - 1]));
          }
          const bool clipped = trail->native
              ? !std::ranges::binary_search(trail->native->retained, byte)
              : rtl ? clusterLeft < trail->cut : clusterRight > trail->cut;
          trail->paintedClusters.try_emplace(byte, !clipped);
          if (clipped) {
            if (std::abs((rtl ? clusterRight : clusterLeft) - trail->start) > 1.0 / 64) continue;
            trail->firstClipped = true;
          } else {
            const double edge = rtl ? clusterLeft : clusterRight;
            if (rtl ? edge < trail->edge : edge > trail->edge) {
              trail->owner = index;
              trail->edge = edge;
            }
          }
        }
        if (index != current) {
          current = index;
          glyphBaseline = boxes[index].paintBaseline(itemBaseline(index, line));
          run = &(*glyphs_)[items[index].node];
          run->push_back({info->font, {}, {}, static_cast<float>(glyphBaseline - rect.y)});
          // a glyph usually consumes a byte of its item, so this covers the run's remaining glyphs
          const size_t itemEnd = index + 1 < count ? built.utf8[index + 1] : built.text.size();
          const size_t bound = std::min<size_t>(info->count - glyph, itemEnd - byte);
          run->back().ids.reserve(bound);
          run->back().sourceOffsets.reserve(bound);
          run->back().positions.reserve(bound);
        }
        Glyphs& placed = run->back();
        placed.ids.push_back(info->glyphs[glyph]);
        const auto& offsets = built.sourceOffsets[index];
        const uint32_t relative = byte - built.utf8[index];
        placed.sourceOffsets.push_back(offsets.empty() ? relative + source_.textStart(items[index].node)
            : offsets[std::min<size_t>(relative, offsets.size() - 1)]);
        placed.positions.push_back(SkPoint::Make(
            static_cast<SkScalar>(placedX - rect.x),
            static_cast<SkScalar>(glyphBaseline + info->positions[glyph].fY - rect.y)));
      }
    });
    if (!trails.empty()) {
      for (size_t index = 0; index < count; ++index) {
        if (items[index].kind != InlineItem::kAtomicInline) continue;
        const auto& rect = out.rects[index];
        if (std::isnan(rect.width)) continue;
        auto& trail = trails[lineOf(built.start[index])];
        if (!trail.native && !std::isfinite(trail.cut)) continue;
        const double start = rtl ? rect.x + rect.width : rect.x;
        const double end = rtl ? rect.x : rect.x + rect.width;
        const bool clipped = trail.native
            ? !std::ranges::binary_search(trail.native->retained, built.utf8[index])
            : rtl ? end < trail.cut : end > trail.cut;
        if (clipped) {
          if (std::abs(start - trail.start) <= 1.0 / 64) trail.firstClipped = true;
          else if (trail.owner != SIZE_MAX && !trail.firstClipped) out.elided.push_back(index);
        } else if (rtl ? end < trail.edge : end > trail.edge) {
          trail.edge = end;
        }
      }
    }
    for (size_t line = 0; line < trails.size(); ++line) {
      auto& trail = trails[line];
      if (trail.owner == SIZE_MAX || trail.firstClipped) continue;
      const auto& rect = out.rects[trail.owner];
      const double glyphBaseline = boxes[trail.owner].paintBaseline(baseline[line]) - rect.y;
      const double width = trail.native ? trail.native->markerWidth : markerWidth;
      const auto capture = [&](double markerLeft) {
        const size_t start = built.utf8[trail.owner];
        const size_t end = trail.owner + 1 < count ? built.utf8[trail.owner + 1] : built.text.size();
        const char* last = built.text.data() + start;
        const char* limit = built.text.data() + end;
        uint32_t units = built.start[trail.owner];
        while (last < limit && units < lineEnd[line])
          units += SkUTF::NextUTF8(&last, limit) >= 0x10000 ? 2 : 1;
        const size_t lineEndByte = last - built.text.data();
        std::string shown;
        size_t shownEnd = start;
        for (auto at = trail.paintedClusters.lower_bound(start);
             at != trail.paintedClusters.end() && at->first < lineEndByte; ++at) {
          if (!at->second) continue;
          const auto next = std::next(at);
          const size_t clusterEnd = next == trail.paintedClusters.end()
              ? lineEndByte : std::min<size_t>(lineEndByte, next->first);
          shown.append(built.text, at->first, clusterEnd - at->first);
          shownEnd = clusterEnd;
        }
        const auto& offsets = built.sourceOffsets[trail.owner];
        const size_t relative = shownEnd - start;
        const int32_t owner = items[trail.owner].node;
        const uint32_t sourceEnd = offsets.empty() ? relative + source_.textStart(owner)
            : relative < offsets.size() ? offsets[relative] : source_.utf8(owner).size();
        shown += "…";
        return std::make_shared<const EllipsizedLine>(
            EllipsizedLine{std::move(shown), rtl ? markerLeft : markerLeft + width, rtl, sourceEnd});
      };
      if (trail.native) {
        const double markerLeft = trail.edge - (rtl ? width : 0) - rect.x;
        if (!trail.native->marker.empty())
          trail.native->marker.front().ellipsizedLine = capture(markerLeft);
        for (auto& marker : trail.native->marker) {
          marker.baseline = static_cast<float>(glyphBaseline);
          for (auto& point : marker.positions) {
            point.fX += markerLeft;
            point.fY += marker.baseline;
          }
          (*glyphs_)[items[trail.owner].node].push_back(std::move(marker));
        }
        continue;
      }
      if (clamped && line + 1 == lineCount && !metrics[line].fHardBreak) {
        // skparagraph omits trailing spaces from the glyph visitor on a soft wrap.
        const auto trim = static_cast<uint32_t>(metrics[line].fEndExcludingWhitespaces);
        const auto end = static_cast<uint32_t>(metrics[line].fEndIncludingNewline);
        double left, right;
        if (trim < end && span(trim, end, left, right)) {
          const double edge = (rtl ? left : right) + offset[line] + drift(line, end, rtl ? left : right);
          if (rtl ? edge >= trail.cut && edge < trail.edge : edge <= trail.cut && edge > trail.edge)
            trail.edge = edge;
        }
      }
      const double markerLeft = trail.edge - (rtl ? width : 0) - rect.x;
      (*glyphs_)[items[trail.owner].node].push_back({ellipsisFont, {ellipsis},
          {SkPoint::Make(markerLeft, glyphBaseline)},
          static_cast<float>(glyphBaseline), {},
          capture(markerLeft)});
    }
  }

  void itemWidths(int32_t container, const std::vector<InlineItem>& items, bool firstLine, double& min,
                  double& max) {
    min = max = 0;
    if (items.empty()) return;
    const bool rtl = source_.rightToLeft(container);
    Face storage;
    const Face& face = this->face(container, storage);
    const double indent = firstLine && face.textIndent.unit == peach_block::kPoint
        ? snap(face.textIndent.value) : 0;
    const auto indented = [&](Built& built, SkScalar width) {
      built.layout(width);
      std::vector<LineMetrics> lines;
      built.paragraph->getLineMetrics(lines);
      double value = 0;
      for (size_t line = 0; line < lines.size(); ++line)
        value = std::max(value, lines[line].fWidth + (line == 0 ? indent : 0));
      return value;
    };
    const bool negativeAdvances = std::any_of(items.begin(), items.end(), [](const InlineItem& item) {
      return item.kind == InlineItem::kAtomicInline ? item.minWidth < 0 : item.margin + item.inner < 0;
    });
    const bool atomic = std::any_of(items.begin(), items.end(), [](const InlineItem& item) {
      return item.kind == InlineItem::kAtomicInline;
    });
    const bool mixed = atomic || std::count_if(items.begin(), items.end(), [](const InlineItem& item) {
      return item.kind == InlineItem::kRun;
    }) > 1;
    Built& built = context(container, items, rtl, kRegular);
    if (built.paragraph) {
      auto& paragraph = *built.paragraph;
      built.layout(1e9);
      max = indent == 0 && !negativeAdvances ? paragraph.getMaxIntrinsicWidth()
          : indented(built, 1e9);
      if (mixed && !negativeAdvances) {
        std::vector<LineMetrics> lines;
        paragraph.getLineMetrics(lines);
        for (size_t line = 0; line < lines.size(); ++line) {
          const auto& metrics = lines[line];
          double width = metrics.fWidth + (line == 0 ? indent : 0);
          for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].kind != InlineItem::kRun) continue;
            const auto from = std::max<size_t>(built.start[i], metrics.fStartIndex);
            const auto to = std::min<size_t>(built.end[i], built.preserved[i]
                ? metrics.fEndIndex : metrics.fEndExcludingWhitespaces);
            if (from >= to) continue;
            for (const auto& fragment : paragraph.getRectsForRange(
                 from, to)) {
              const double advance = fragment.rect.width();
              width += snapUp(advance) - advance;
            }
          }
          max = std::max(max, snapUp(width));
        }
      }
      if (!atomic && !negativeAdvances) max = snapUp(max);
      const bool allNoWrap = !atomic && !negativeAdvances &&
          std::all_of(items.begin(), items.end(), [&](const InlineItem& item) {
            if (item.kind != InlineItem::kRun) return true;
            Face storage;
            return noSoftWrap(sourceFace(item.node, storage).whiteSpace);
          });
      const bool adaptiveAtomic = atomic && std::any_of(items.begin(), items.end(), [](const InlineItem& item) {
        return item.kind == InlineItem::kAtomicInline && item.minWidth != item.width;
      });
      const bool breakWordIndent = !allNoWrap && indent != 0 &&
          std::any_of(items.begin(), items.end(), [&](const InlineItem& item) {
            if (item.kind != InlineItem::kRun) return false;
            Face storage;
            return sourceFace(item.node, storage).overflowWrap == PEACH_ENUM_overflowWrap_break_word;
          });
      if (allNoWrap) {
        min = max;
      } else if (adaptiveAtomic || breakWordIndent) {
        Built& minimum = context(container, items, rtl, kMinimum);
        if (minimum.paragraph) {
          if (indent == 0) {
            minimum.layout(1e9);
            min = minimum.paragraph->getMinIntrinsicWidth();
          } else {
            min = indented(minimum, 0);
          }
        }
      } else {
        min = indent == 0 ? paragraph.getMinIntrinsicWidth() : indented(built, 0);
      }
    }
    if (negativeAdvances) min = std::min(min, max);
    // keep layout-unit rounding from wrapping text at its max-content width
    max = std::max(min, snapUp(max));
  }

  enum Variant { kRegular, kMinimum, kConstrained, kVariants };
  struct Context {
    std::array<std::unique_ptr<Built>, kVariants> variants;
  };

  ItemKey itemKey(const InlineItem& item, Variant variant) {
    const bool atomic = item.kind == InlineItem::kAtomicInline;
    return {item.node, item.kind, item.clear, item.continuation, item.anonymousTable, item.initialLetter,
            source_.revision(item.node),
            atomic ? (variant == kMinimum ? item.minWidth : item.width) : item.margin + item.inner,
            atomic ? item.ascent : 0, atomic ? item.descent : 0};
  }

  Built& context(int32_t container, const std::vector<InlineItem>& items, bool rtl, Variant variant,
                 Context* cached = nullptr) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    const bool batching = cached != nullptr;
#endif
    const int32_t slot = items.front().node;
    if (!cached && !coldContexts_.empty()) {
      const auto cold = coldContexts_.find(slot);
      if (cold != coldContexts_.end()) cached = &cold->second;
    }
    if (!cached) cached = contexts_.find(slot);
    if (!cached) cached = contexts_.insert(slot, Context{});
    auto& entry = cached->variants[variant];
    FontCollection* fonts = source_.fonts();
    const uint64_t revision = source_.revision(container);
    const uint64_t fontGen = source_.fontGeneration();
    const auto matches = [&](const std::unique_ptr<Built>& candidate) {
      return candidate && candidate->initialLetterScale == initialLetterScale_ &&
          candidate->container == container && candidate->revision == revision &&
          candidate->fontGeneration == fontGen && candidate->fonts == fonts && candidate->rtl == rtl &&
          candidate->key.size() == items.size() &&
          std::equal(items.begin(), items.end(), candidate->key.begin(),
                     [&](const InlineItem& item, const ItemKey& key) { return itemKey(item, variant) == key; });
    };
    if (matches(entry)) return *entry;
    entry = std::make_unique<Built>();
    Built& built = *entry;
    built.container = container;
    built.initialLetterScale = initialLetterScale_;
    built.revision = revision;
    built.fontGeneration = fontGen;
    built.fonts = fonts;
    built.rtl = rtl;
    if (variant != kMinimum) {
      const auto& other = cached->variants[variant == kRegular ? kConstrained : kRegular];
      if (matches(other) && other->paragraph) {
        built.paragraph = other->paragraph->copyForLayout();
        if (built.paragraph) {
          built.key = other->key;
          built.sourceOffsets = other->sourceOffsets;
          built.start = other->start;
          built.end = other->end;
          built.placeholder = other->placeholder;
          built.utf8 = other->utf8;
          built.text = other->text;
          built.nonAscii = other->nonAscii;
          built.forced = other->forced;
          built.preserved = other->preserved;
          return built;
        }
      }
    }
    built.key.reserve(items.size());
    for (const InlineItem& item : items) built.key.push_back(itemKey(item, variant));
    if (fonts) build(container, items, rtl, variant == kMinimum, built, fonts);
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (!batching && factory_ == makeCoreTextParagraph && built.paragraph)
      shapes_.reuse(*built.paragraph, fontGen);
#endif
    return built;
  }

  FontBox fontBox(const Face& face) {
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (frozenSource_) return frozenSource_->fontBox(face);
#endif
    FontBox box;
    if (FontCollection* fonts = source_.fonts(); face.fontSize > 0 && fonts) {
      const uint64_t fontGen = source_.fontGeneration();
      if (fonts != fontBoxFonts_.get() || fontGen != fontBoxFontGeneration_) {
        fontBoxes_ = {};
        fontBoxFonts_ = sk_ref_sp(fonts);
        fontBoxFontGeneration_ = fontGen;
        nextFontBox_ = 0;
      }
      const auto style = fontStyle(face);
      const auto size = static_cast<SkScalar>(face.fontSize);
      const auto cached = std::ranges::find_if(fontBoxes_, [&](const auto& entry) {
        return entry && entry->size == size && entry->style == style &&
            entry->families == face.families &&
            std::ranges::equal(entry->axes, face.variations, [](const auto& a, const auto& b) {
              return a.axis == b.axis && a.value == b.value;
            });
      });
      if (cached != fontBoxes_.end()) {
        box = (*cached)->box;
      } else {
        // blink's primary font: the first listed family that has a face
        const auto faces = fonts->findTypefaces(*face.families, style);
        if (!faces.empty()) {
          SkFont font(variedTypeface(*fonts, faces.front(), face), size);
          font.setHinting(SkFontHinting::kNone);
          font.setSubpixel(true);
          SkFontMetrics metrics;
          font.getMetrics(&metrics);
          // blink rounds the ascent, descent and line gap to whole pixels
          box.ascent = std::floor(-metrics.fAscent + 0.5);
          box.descent = std::floor(metrics.fDescent + 0.5);
          box.xHeight = metrics.fXHeight;
          box.capHeight = metrics.fCapHeight;
          box.lineHeight = box.ascent + box.descent + std::floor(metrics.fLeading + 0.5);
          box.rawAscent = -metrics.fAscent;
          box.fontHeight = -metrics.fAscent + metrics.fDescent;
        }
        fontBoxes_[nextFontBox_] = FontBoxEntry{size, style, face.families, face.variations, box};
        nextFontBox_ = (nextFontBox_ + 1) % fontBoxes_.size();
      }
    }
    if (!std::isnan(face.lineHeight)) box.lineHeight = snap(face.lineHeight);
    else if (face.iosMetrics && box.fontHeight > 0) {
      // textkit keeps fractional font metrics until the paragraph is measured.
      box.ascent = box.rawAscent;
      box.descent = box.fontHeight - box.rawAscent;
      box.lineHeight = box.fontHeight;
      box.baselineScale = face.deviceScale;
    }
    const double halfLeading = (face.lineHeight - box.ascent - box.descent) / 2;
    if (face.leadingAbove && box.fontHeight > 0 && !std::isnan(face.lineHeight) &&
        face.lineHeight > box.fontHeight) {
      // ios uitextview placeholder uilabel puts extra line height over the
      // pixel-ceiled natural line above its rounded ascender.
      const double scale = face.deviceScale > 0 ? face.deviceScale : 1;
      const double ceiledNatural = std::ceil(box.fontHeight * scale - 1e-6) / scale;
      const double roundedAscent = std::floor(box.rawAscent * scale + 0.5) / scale;
      box.tightAscentOffset =
          (box.lineHeight - ceiledNatural + roundedAscent) - extent(box).above;
    } else if (face.iosMetrics && box.fontHeight > 0 && halfLeading >= 0 && halfLeading < 1) {
      // tight ios css lines floor glyph ascent without changing line box geometry.
      box.tightAscentOffset =
          std::floor(box.rawAscent + (face.lineHeight - box.fontHeight) / 2) - box.ascent;
    } else {
      box.tightAscentOffset = 0;
    }
    return box;
  }

  // the context as one paragraph: a run per text item in its own style, and
  // a placeholder per atomic inline and per inline box edge with a size.
  // minimum gives atomic inlines their min-content widths. false when the
  // context holds nothing to lay out
  void build(int32_t container, const std::vector<InlineItem>& items, bool rtl, bool minimum,
             Built& built, FontCollection* fonts) {
    const size_t count = items.size();
    STArray<4, std::string> texts;
    texts.resize(count);
    built.sourceOffsets.resize(count);
    STArray<4, uint8_t> whiteSpace;
    whiteSpace.push_back_n(count, kNormal);
    STArray<4, Face> ownedFaces;
    ownedFaces.resize(count);
    STArray<4, const Face*> faces;
    faces.push_back_n(count, static_cast<const Face*>(nullptr));
    bool afterSpace = true;
    bool discretionaryHyphens = false;
    std::string* trailingSpace = nullptr;
    for (size_t index = 0; index < count; ++index) {
      const InlineItem& item = items[index];
      if (item.kind == InlineItem::kAtomicInline || item.initialLetter) {
        afterSpace = false;
        trailingSpace = nullptr;
      }
      if (item.kind != InlineItem::kRun) continue;
      faces[index] = &face(item.node, ownedFaces[index]);
      whiteSpace[index] = faces[index]->whiteSpace;
      auto& text = texts[index];
      const auto source = textRun(item.node);
      auto& offsets = built.sourceOffsets[index];
      const auto start = source_.textStart(item.node);
      text = collapse(source, whiteSpace[index], afterSpace, &offsets, start != 0);
      if (start) for (auto& offset : offsets) offset += static_cast<uint32_t>(start);
      if (text.empty()) continue;
      if (faces[index]->textTransform) transformText(text, faces[index]->textTransform);
      constexpr std::string_view softHyphen = "\xc2\xad";
      size_t hyphen = text.find(softHyphen);
      if (hyphen != std::string::npos) {
        if (faces[index]->hyphens == Hyphens::none) {
          constexpr std::string_view wordJoiner = "\xe2\x81\xa0";
          do {
            text.replace(hyphen, softHyphen.size(), wordJoiner);
            hyphen = text.find(softHyphen, hyphen + wordJoiner.size());
          } while (hyphen != std::string::npos);
        } else discretionaryHyphens = true;
      }
      if (trailingSpace && text.front() == '\n') trailingSpace->pop_back();
      trailingSpace = collapses(whiteSpace[index]) && text.back() == ' ' ? &text : nullptr;
    }
    if (trailingSpace) trailingSpace->pop_back();
    Face rootStorage;
    const Face& root = face(container, rootStorage);
    const auto withStyle = [&](int32_t node, const Face& value, auto use) {
      // break-word allows emergency breaks during layout, never in min-content sizing
      const bool suppressBreakWord = minimum && value.overflowWrap == PEACH_ENUM_overflowWrap_break_word;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
      if (frozenSource_ && initialLetterScale_ <= 0 && !suppressBreakWord)
        return use(frozenSource_->metricFace(node).style);
#endif
      auto resolved = textStyle(value);
      if (suppressBreakWord) resolved.setCssOverflowWrap(PEACH_ENUM_overflowWrap_normal);
      use(resolved);
    };
    ParagraphStyle style;
    withStyle(container, root, [&](const TextStyle& value) { style.setTextStyle(value); });
    if (rtl) style.setTextDirection(TextDirection::kRtl);
    style.setTextAlign(root.align == kJustify ? TextAlign::kJustify : TextAlign::kLeft);
    style.setApplyRoundingHack(false);
    style.turnHintingOff();
    style.setKeepOverlongWords(true);
    style.setDeferOverlongWords(true);
    style.setRenderSoftHyphens(discretionaryHyphens);
    style.setWordSpacingByCSSSpec(true);
    std::unique_ptr<InlineParagraphBuilder> builder;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
    if (frozenSource_) builder = frozenSource_->resolvedFonts.builder(style, unicode_);
    else
#endif
    builder = factory_ ? factory_(style, sk_ref_sp(fonts), unicode_)
        : std::make_unique<SkiaInlineBuilder>(style, sk_ref_sp(fonts), unicode_);
    built.start.assign(count, 0);
    built.end.assign(count, 0);
    built.placeholder.assign(count, -1);
    built.forced.assign(count, false);
    built.preserved.assign(count, false);
    built.utf8.assign(count, 0);
    built.text.clear();
    built.nonAscii = false;
    uint32_t bytes = 0;
    uint32_t cursor = 0;
    int32_t placeholders = 0;
    std::vector<uint8_t> wrapping;
    // an inline box's edge is glued to the text beside it, so only an atomic
    // inline offers line breaks of its own
    const auto placeholder = [&](size_t index, double width, double height, double baseline,
                                 bool glued) {
      PlaceholderStyle placeholderStyle(static_cast<SkScalar>(width), static_cast<SkScalar>(height),
          PlaceholderAlignment::kBaseline, TextBaseline::kAlphabetic, static_cast<SkScalar>(baseline));
      placeholderStyle.fGlued = glued;
      builder->addPlaceholder(placeholderStyle);
      built.placeholder[index] = placeholders++;
      ++cursor;
      // skparagraph stands U+FFFC in for a placeholder and U+034F for a glued one
      const std::string_view stand = glued ? "\xcd\x8f" : "\xef\xbf\xbc";
      bytes += static_cast<uint32_t>(stand.size());
      built.text += stand;
    };
    for (size_t index = 0; index < count; ++index) {
      const InlineItem& item = items[index];
      built.start[index] = cursor;
      built.utf8[index] = bytes;
      if (item.kind == InlineItem::kRun) {
        std::string& text = texts[index];
        built.forced[index] = text.find('\n') != std::string::npos;
        built.preserved[index] = !collapses(whiteSpace[index]);
        if (!text.empty()) {
          built.nonAscii |= !rtl && !built.nonAscii &&
              std::any_of(text.begin(), text.end(), [](unsigned char byte) { return byte >= 0x80; });
          cursor += static_cast<uint32_t>(utf16Length(text));
          bytes += static_cast<uint32_t>(text.size());
          built.text += text;
          withStyle(item.node, *faces[index], [&](const TextStyle& value) {
            builder->addText(value, std::move(text));
          });
        }
      } else if (item.kind == InlineItem::kAtomicInline) {
        const auto mode = wrapping.empty() ? root.whiteSpace : wrapping.back();
        placeholder(index, minimum ? item.minWidth : item.width, item.ascent + item.descent,
                    item.ascent, noSoftWrap(mode));
      } else if (item.margin + item.inner != 0) {
        placeholder(index, item.margin + item.inner, 0, 0, true);
      }
      if (item.kind == InlineItem::kOpen) {
        Face storage;
        wrapping.push_back(sourceFace(item.node, storage).whiteSpace);
      } else if (item.kind == InlineItem::kClose) wrapping.pop_back();
      built.end[index] = cursor;
    }
    if (cursor) built.paragraph = builder->build();
  }

  Source& source_;
  double initialLetterScale_ = 0;
  ParagraphFactory* factory_;
  sk_sp<SkUnicode> unicode_;
  sk_sp<FontCollection> runFonts_;
  uint64_t runFontGeneration_ = 0;
  uint64_t nextInkRevision_ = 0;
  std::array<std::optional<SingleRun>, 128> singleRuns_;
#if defined(__ANDROID__)
  SkLRUCache<int32_t, Context> contexts_{64};
#else
  SkLRUCache<int32_t, Context> contexts_{512};
#endif
  std::unordered_map<int32_t, Context> coldContexts_;
#if defined(SK_BUILD_FOR_MAC) || defined(SK_BUILD_FOR_IOS)
  CoreTextShapeCache shapes_;
  std::vector<CoreTextPreparation> coldInputs_;
  const FrozenInlineSource* frozenSource_ = nullptr;
#endif
  struct FontBoxEntry {
    SkScalar size;
    SkFontStyle style;
    FontFamilies families;
    std::vector<SkFontArguments::VariationPosition::Coordinate> axes;
    FontBox box;
  };
  sk_sp<FontCollection> fontBoxFonts_;
  uint64_t fontBoxFontGeneration_ = 0;
  std::array<std::optional<FontBoxEntry>, 8> fontBoxes_;
  size_t nextFontBox_ = 0;
  std::vector<std::vector<Glyphs>> glyphStorage_;
  std::vector<std::vector<Glyphs>>* glyphs_ = &glyphStorage_;
  std::vector<uint64_t> glyphGenStorage_;
  std::vector<uint64_t>* glyphGens_ = &glyphGenStorage_;
};

}  // namespace

std::unique_ptr<Engine> make(Source& source) { return make(source, nullptr); }

std::unique_ptr<Engine> make(Source& source, ParagraphFactory* factory) {
  return std::make_unique<Paragraphs>(source, factory);
}

}  // namespace peach_inline
