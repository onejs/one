#include "attributed_paragraph.h"
#include "../core/paragraph_program.h"
#include "text_whitespace.h"
#include "text_measurements.h"
#include "modules/skunicode/include/SkUnicode_icu.h"
#include <algorithm>
#include <cmath>

namespace peach_text {
namespace {
namespace para = skia::textlayout;
constexpr double kUnwrappedWidth = 1e7;
void addText(para::ParagraphBuilder& builder, const std::u16string& text) {
  std::string bytes;
  for (size_t at = 0; at < text.size(); ++at) {
    uint32_t code = text[at];
    if (code >= 0xd800 && code <= 0xdbff && at + 1 < text.size() &&
        text[at + 1] >= 0xdc00 && text[at + 1] <= 0xdfff) {
      code = 0x10000 + ((code & 0x3ff) << 10) + (text[++at] & 0x3ff);
    } else if (code >= 0xd800 && code <= 0xdfff) {
      code = 0xfffd;
    }
    if (code < 0x80) bytes += static_cast<char>(code);
    else if (code < 0x800) {
      bytes += static_cast<char>(0xc0 | code >> 6); bytes += static_cast<char>(0x80 | code & 63);
    } else if (code < 0x10000) {
      bytes += static_cast<char>(0xe0 | code >> 12); bytes += static_cast<char>(0x80 | code >> 6 & 63);
      bytes += static_cast<char>(0x80 | code & 63);
    } else {
      bytes += static_cast<char>(0xf0 | code >> 18); bytes += static_cast<char>(0x80 | code >> 12 & 63);
      bytes += static_cast<char>(0x80 | code >> 6 & 63); bytes += static_cast<char>(0x80 | code & 63);
    }
  }
  builder.addText(bytes.data(), bytes.size());
}
}

AttributedParagraph::AttributedParagraph(sk_sp<para::FontCollection> collection,
    para::ParagraphStyle style, std::u16string text, std::vector<AttributedRun> runs,
    ParagraphAttributes emptyStyle, std::string ellipsize, GraphemeBoundaries boundaries)
    : collection_(std::move(collection)), style_(std::move(style)), text_(std::move(text)),
      runs_(std::move(runs)), emptyStyle_(emptyStyle), ellipsize_(std::move(ellipsize)),
      boundaries_(std::move(boundaries)) {
  byteOffsets_.resize(text_.size() + 1);
  uint32_t bytes = 0;
  for (size_t at = 0; at < text_.size(); ++at) {
    byteOffsets_[at] = bytes;
    const uint16_t code = text_[at];
    if (code >= 0xd800 && code <= 0xdbff && at + 1 < text_.size() &&
        text_[at + 1] >= 0xdc00 && text_[at + 1] <= 0xdfff) {
      byteOffsets_[++at] = bytes;
      bytes += 4;
    } else bytes += code < 0x80 ? 1 : code < 0x800 ? 2 : 3;
  }
  byteOffsets_.back() = bytes;
}

AttributedParagraph::~AttributedParagraph() {
  peach_paragraph_program::forget(this);
}

std::shared_ptr<para::Paragraph> AttributedParagraph::build(uint32_t start, uint32_t end,
    const ParagraphAttributes& attributes, size_t maxLines, std::optional<TextCut> cut,
    bool unwrapped) const {
  const auto first = std::lower_bound(runs_.begin(), runs_.end(), start,
      [](const auto& run, uint32_t offset) { return run.end <= offset; });
  auto style = style_;
  style.setEllipsis(SkString());
  style.setMaxLines(maxLines);
  if (!runs_.empty()) style.setTextStyle((first == runs_.end() ? runs_.back() : *first).style);
  if (attributes.align >= 0) style.setTextAlign(static_cast<para::TextAlign>(attributes.align));
  if (unwrapped) style.setTextAlign(para::TextAlign::kLeft);
  auto builder = para::ParagraphBuilder::make(style, collection_, SkUnicodes::ICU::Make());
  if (!builder) return nullptr;
  bool ellipsisAdded = false;
  for (auto at = first; at != runs_.end() && at->start < end; ++at) {
    const auto& run = *at;
    builder->pushStyle(run.style);
    const uint32_t from = std::max(start, run.start), to = std::min(end, run.end);
    if (cut && from < cut->end && to > cut->start) {
      if (from < cut->start) addText(*builder, text_.substr(from, cut->start - from));
      if (!ellipsisAdded) { addText(*builder, u"\u2026"); ellipsisAdded = true; }
      if (to > cut->end) addText(*builder, text_.substr(cut->end, to - cut->end));
    } else if (run.placeholder) builder->addPlaceholder(*run.placeholder);
    else addText(*builder, text_.substr(from, to - from));
    builder->pop();
  }
  return builder->Build();
}

std::pair<std::shared_ptr<para::Paragraph>, TextCut> AttributedParagraph::truncate(
    uint32_t start, uint32_t end, double width, const ParagraphAttributes& style) const {
  if (start >= end) {
    TextCut cut{start, start};
    auto paragraph = build(start, start, style, 1, cut);
    if (paragraph) paragraph->layout(width);
    return {std::move(paragraph), cut};
  }
  auto boundaries = boundaries_(text_.substr(start, end - start));
  if (boundaries.empty()) {
    TextCut cut{start, end};
    auto paragraph = build(start, end, style, 1, cut);
    if (paragraph) paragraph->layout(width);
    return {std::move(paragraph), cut};
  }
  for (auto& boundary : boundaries) boundary += start;
  const auto count = static_cast<int64_t>(boundaries.size() - 1);
  std::shared_ptr<para::Paragraph> best;
  TextCut bestCut{};
  int64_t low = 0, high = std::max<int64_t>(0, count - 1);
  while (low <= high) {
    const int64_t keep = (low + high) / 2;
    const int64_t prefix = ellipsize_ == "middle" ? std::max<int64_t>(0, (keep - 1) / 2) :
        ellipsize_ == "tail" ? keep : 0;
    const int64_t suffix = keep - prefix;
    TextCut cut{boundaries[prefix], ellipsize_ == "tail" ? end : boundaries[count - suffix]};
    while (cut.start > start && textWhitespace(text_[cut.start - 1])) --cut.start;
    if (ellipsize_ != "tail") while (cut.end < end && textWhitespace(text_[cut.end])) ++cut.end;
    auto paragraph = build(start, end, style, 1, cut);
    if (!paragraph) return {nullptr, cut};
    paragraph->layout(width);
    if (!paragraph->didExceedMaxLines() && paragraph->getLongestLine() <= width) {
      best = std::move(paragraph); bestCut = cut; low = keep + 1;
    } else high = keep - 1;
  }
  if (best) return {std::move(best), bestCut};
  TextCut cut{start, end};
  auto paragraph = build(start, end, style, 1, cut);
  if (paragraph) paragraph->layout(width);
  return {std::move(paragraph), cut};
}

uint32_t AttributedParagraph::sourceOffset(const AttributedFragment& fragment, uint32_t local) const {
  const uint32_t offset = fragment.start + local;
  return !fragment.cut || offset <= fragment.cut->start ? offset :
      offset + fragment.cut->end - fragment.cut->start - 1;
}
uint32_t AttributedParagraph::localOffset(const AttributedFragment& fragment, uint32_t source) const {
  if (source <= fragment.start) return 0;
  if (!fragment.cut || source <= fragment.cut->start) return source - fragment.start;
  return std::max<int64_t>(fragment.cut->start + 1,
      int64_t(source) - fragment.cut->end + fragment.cut->start + 1) - fragment.start;
}
uint32_t AttributedParagraph::byteOffset(uint32_t utf16) const {
  return byteOffsets_[std::min<size_t>(utf16, byteOffsets_.size() - 1)];
}

void AttributedParagraph::layout(double width) {
  if (std::isnan(width) || width < 0) width = 0;
  clear(); width_ = width; height_ = 0; exceeded_ = false; intrinsicWidth_ = 0; lines_.clear();
  const double limit = style_.getMaxLines() == SIZE_MAX ? INFINITY : style_.getMaxLines();
  const bool rtl = style_.getTextDirection() == para::TextDirection::kRtl;
  uint32_t start = 0;
  size_t runIndex = 0;
  double spacingAfter = 0;
  do {
    uint32_t end = start;
    while (end < text_.size() && text_[end] != '\r' && text_[end] != '\n' && text_[end] != 0x2029) ++end;
    const bool boundary = end < text_.size();
    const uint32_t hardEnd = boundary ? end + (text_[end] == '\r' && end + 1 < text_.size() && text_[end + 1] == '\n' ? 2 : 1) : end;
    while (runIndex + 1 < runs_.size() && runs_[runIndex].end <= start) ++runIndex;
    const auto attributes = start == text_.size() ? emptyStyle_ : runs_.empty() ? ParagraphAttributes{} : runs_[runIndex].paragraph;
    const auto align = attributes.align >= 0 ? static_cast<para::TextAlign>(attributes.align) : style_.getTextAlign();
    // CR-0a80ea1c. line spacing sits above every line but the text's first. an empty paragraph's
    // line is taller by it instead
    const bool trailing = start > 0 && start == text_.size(), blank = start == end && !trailing;
    const double right = attributes.tailIndent > 0 ? std::min(width, attributes.tailIndent) : width + attributes.tailIndent;
    uint32_t fragmentStart = start;
    bool first = true;
    std::vector<uint32_t> plannedEnds;
    size_t plannedIndex = 0;
    do {
      double x = first ? attributes.firstIndent : attributes.headIndent;
      const double remaining = limit - lines_.size();
      if (remaining <= 0) { exceeded_ = true; return; }
      const double available = std::max(0.0, right - x);
      const bool unwrapped = ellipsize_ == "clip" && remaining == 1;
      std::optional<uint32_t> planned;
      if (remaining > 1 && plannedIndex < plannedEnds.size()) planned = plannedEnds[plannedIndex++];
      const uint32_t buildEnd = !planned ? end : plannedIndex < plannedEnds.size() ? plannedEnds[plannedIndex] : end;
      auto paragraph = build(fragmentStart, buildEnd, attributes,
          planned ? 1 : std::isfinite(remaining) ? static_cast<size_t>(remaining) : SIZE_MAX, {}, unwrapped);
      if (!paragraph) return;
      paragraph->layout(unwrapped ? kUnwrappedWidth : available);
      if (unwrapped && fragmentStart < buildEnd) {
        // alignment places only a line that fits. a longer one starts at its leading edge (RAN: iOS 27, centered and
        // right-aligned UILabels, fixtures/fundamentals/clippedlabel)
        if (rtl || paragraph->getLongestLine() <= available)
          x += singleLineClipOffset(static_cast<int>(align), rtl, available, paragraph->getLongestLine());
      }
      if (first) intrinsicWidth_ = std::max(intrinsicWidth_, x + paragraph->getMaxIntrinsicWidth() + std::max(0.0, -attributes.tailIndent));
      uint32_t fragmentEnd = planned.value_or(end);
      std::optional<TextCut> cut;
      bool truncated = false;
      std::vector<para::LineMetrics> measured;
      paragraph->getLineMetrics(measured);
      const bool expands = attributes.lineSpacing > 0 || std::any_of(measured.begin(), measured.end(),
          [&](const auto& line) { return attributes.lineHeight(line.fHeight) != line.fHeight; });
      const bool separates = paragraph->didExceedMaxLines() && remaining > 1;
      const bool indents = first && attributes.firstIndent != attributes.headIndent;
      if (!planned && (indents || expands || separates) && measured.size() > 1 && remaining > 1) {
        const size_t count = separates && !expands && !indents ? static_cast<size_t>(remaining - 1) : 1;
        fragmentEnd = fragmentStart + measured[count - 1].fEndIndex;
        if (expands && !indents) {
          plannedEnds.clear();
          for (size_t i = count; i < measured.size(); ++i) plannedEnds.push_back(fragmentStart + measured[i].fEndIndex);
          plannedIndex = 0;
        }
        paragraph = build(fragmentStart, plannedIndex < plannedEnds.size() ? plannedEnds[plannedIndex] : end, attributes, count);
        if (!paragraph) return;
        paragraph->layout(available);
      }
      if (ellipsize_ != "clip" && remaining == 1 && paragraph->didExceedMaxLines()) {
        auto result = truncate(fragmentStart, end, available, attributes);
        if (!result.first) return;
        paragraph = std::move(result.first); cut = result.second; truncated = true;
      }
      double extra = paragraph->lineNumber() <= 1 ? attributes.lineHeight(paragraph->getHeight()) - paragraph->getHeight() : 0;
      if (start > 0 && first) height_ += spacingAfter + (trailing ? 0 : attributes.spacingBefore);
      if (start > 0 && blank) extra += attributes.lineSpacing;
      else if (start > 0 || !first) height_ += attributes.lineSpacing;
      AttributedFragment fragment{paragraph, fragmentStart, fragmentEnd, fragmentEnd == end ? hardEnd : fragmentEnd,
          x, height_ + extra, height_, paragraph->getHeight() + extra, attributes, first, cut, {}};
      std::vector<para::LineMetrics> local;
      paragraph->getLineMetrics(local);
      if (fragmentStart == fragmentEnd && local.empty()) {
        const double baseline = paragraph->getAlphabeticBaseline(), height = paragraph->getHeight();
        para::LineMetrics line;
        line.fAscent = baseline; line.fDescent = height - baseline; line.fHeight = height;
        line.fLeft = singleLineClipOffset(static_cast<int>(align), rtl, available, 0);
        line.fBaseline = baseline;
        local.push_back(std::move(line));
      }
      for (size_t index = 0; index < local.size(); ++index) {
        auto line = local[index];
        const bool last = index == local.size() - 1;
        line.fStartIndex = sourceOffset(fragment, line.fStartIndex);
        line.fEndIndex = std::min<uint32_t>(sourceOffset(fragment, line.fEndIndex), end);
        line.fEndExcludingWhitespaces = std::min<uint32_t>(sourceOffset(fragment, line.fEndExcludingWhitespaces), end);
        line.fEndIncludingNewline = last && !paragraph->didExceedMaxLines() ? fragment.hardEnd :
            std::min<size_t>(end, line.fEndIncludingNewline + fragmentStart);
        line.fHardBreak = last && !paragraph->didExceedMaxLines() && hardEnd > end && fragmentEnd == end;
        line.fLeft += x; line.fBaseline += fragment.y; line.fAscent += extra; line.fHeight += extra;
        line.fLineNumber = lines_.size(); lines_.push_back(std::move(line));
      }
      if (!lines_.empty()) fragment.lastLine = lines_.back();
      height_ += fragment.height;
      fragments_.push_back(std::move(fragment));
      exceeded_ = exceeded_ || truncated || (fragmentEnd == end && paragraph->didExceedMaxLines());
      if (exceeded_ || (fragmentStart < end && fragmentEnd <= fragmentStart)) return;
      fragmentStart = fragmentEnd; first = false;
    } while (fragmentStart < end);
    if (!boundary) break;
    spacingAfter = attributes.spacing;
    start = hardEnd;
  } while (start <= text_.size());
}

void AttributedParagraph::clear() { fragments_.clear(); decorations_.clear(); }
void AttributedParagraph::draw(SkCanvas* canvas, double x, double y, double scale) {
  if (!canvas) return;
  for (const auto& fragment : fragments_)
    if (fragment.paragraph) fragment.paragraph->paint(canvas, x + fragment.x, y + fragment.y, scale);
}
double AttributedParagraph::longestLine() const {
  double width = 0;
  for (const auto& fragment : fragments_)
    if (fragment.paragraph) width = std::max(width, fragment.x + fragment.paragraph->getLongestLine());
  return width;
}
double AttributedParagraph::minIntrinsicWidth() const {
  double width = 0;
  for (const auto& fragment : fragments_)
    if (fragment.paragraph) width = std::max(width, fragment.x + fragment.paragraph->getMinIntrinsicWidth());
  return width;
}
double AttributedParagraph::alphabeticBaseline() const {
  return fragments_.empty() || !fragments_.front().paragraph ? 0 : fragments_.front().y + fragments_.front().paragraph->getAlphabeticBaseline();
}
double AttributedParagraph::ideographicBaseline() const {
  return fragments_.empty() || !fragments_.front().paragraph ? 0 : fragments_.front().y + fragments_.front().paragraph->getIdeographicBaseline();
}
paragraph::PositionWithAffinity AttributedParagraph::position(double x, double y) const {
  if (fragments_.empty()) return {0, para::Affinity::kDownstream};
  const auto found = std::find_if(fragments_.begin(), fragments_.end(), [&](const auto& f) { return y < f.top + f.height; });
  const auto& fragment = found == fragments_.end() ? fragments_.back() : *found;
  if (!fragment.paragraph) return {0, para::Affinity::kDownstream};
  auto position = fragment.paragraph->getGlyphPositionAtCoordinate(x - fragment.x, y - fragment.y);
  position.position = std::min(fragment.end, sourceOffset(fragment, position.position));
  return position;
}
paragraph::SkRange<size_t> AttributedParagraph::wordBoundary(uint32_t offset) const {
  const auto found = std::find_if(fragments_.begin(), fragments_.end(), [&](const auto& f) { return offset >= f.start && offset <= f.end; });
  if (found == fragments_.end() || !found->paragraph) return {offset, offset};
  const auto range = found->paragraph->getWordBoundary(localOffset(*found, offset));
  return {sourceOffset(*found, range.start), sourceOffset(*found, range.end)};
}
std::vector<AttributedRect> AttributedParagraph::rects(uint32_t start, uint32_t end,
    para::RectHeightStyle height, para::RectWidthStyle width) const {
  std::vector<AttributedRect> out;
  for (const auto& f : fragments_) {
    if (!f.paragraph || end <= f.start || start >= f.hardEnd) continue;
    const TextCut ranges[] = {{std::max(f.start, start), std::min(f.cut ? f.cut->start : f.end, end)},
        {std::max(f.cut ? f.cut->end : f.end, start), std::min(f.end, end)}};
    for (const auto range : ranges) if (range.start < range.end) {
      for (const auto& box : f.paragraph->getRectsForRange(localOffset(f, range.start), localOffset(f, range.end), height, width))
        out.push_back({box.rect.left() + f.x, box.rect.top() + f.y, box.rect.right() + f.x, box.rect.bottom() + f.y, box.direction});
    }
    if (end > f.end && f.hardEnd > f.end && !f.paragraph->didExceedMaxLines() && f.lastLine) {
      const auto& line = *f.lastLine;
      const bool rtl = style_.getTextDirection() == para::TextDirection::kRtl;
      const double x = line.fLeft + (rtl ? 0 : line.fWidth);
      out.push_back({x, line.fBaseline - line.fAscent, x, line.fBaseline + line.fDescent,
          rtl ? para::TextDirection::kRtl : para::TextDirection::kLtr});
    }
  }
  return out;
}
std::vector<AttributedRect> AttributedParagraph::placeholders() const {
  std::vector<AttributedRect> out;
  for (const auto& f : fragments_)
    if (f.paragraph)
      for (const auto& box : f.paragraph->getRectsForPlaceholders())
        out.push_back({box.rect.left() + f.x, box.rect.top() + f.y, box.rect.right() + f.x, box.rect.bottom() + f.y, box.direction});
  return out;
}
std::optional<CaretGeometry> AttributedParagraph::caret(uint32_t offset, double scale, int align, bool rtl) const {
  if (!std::isfinite(scale) || scale <= 0) return {};
  auto found = std::find_if(lines_.begin(), lines_.end(), [&](const auto& line) { return line.fStartIndex == offset; });
  if (found == lines_.end()) found = std::find_if(lines_.begin(), lines_.end(),
      [&](const auto& line) { return line.fStartIndex <= offset && offset <= line.fEndIncludingNewline; });
  if (found == lines_.end()) return {};
  CaretGeometry geometry{std::floor((found->fBaseline - found->fAscent) * scale + 0.5) / scale - 1,
      std::ceil((found->fHeight + 5.0 / 3) * scale - 1e-6) / scale, {}};
  if (found->fStartIndex == offset) {
    const auto fragment = std::find_if(fragments_.begin(), fragments_.end(),
        [&](const auto& f) { return f.start == offset || (f.start < offset && offset < f.end); });
    if (fragment != fragments_.end()) {
      const int alignment = fragment->style.align >= 0 ? fragment->style.align : align;
      if (!rtl && (alignment < 0 || alignment == static_cast<int>(para::TextAlign::kLeft) || alignment == static_cast<int>(para::TextAlign::kStart)))
        geometry.x = fragment->start == offset ? fragment->x : fragment->style.headIndent;
    }
  }
  return geometry;
}
}  // namespace peach_text
