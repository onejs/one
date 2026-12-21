#include "attributed_paragraph.h"
#include "word_fade.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include <algorithm>
#include <cmath>

namespace peach_text {
void paragraphRangeRects(skia::textlayout::Paragraph* paragraph,
                         peach_text::AttributedParagraph* attributed, size_t first, size_t last,
                         std::vector<SkRect>& out) {
  using skia::textlayout::RectHeightStyle;
  using skia::textlayout::RectWidthStyle;
  if (last <= first) return;
  if (attributed) {
    for (const auto& box : attributed->rects(static_cast<uint32_t>(first), static_cast<uint32_t>(last),
                                             RectHeightStyle::kMax, RectWidthStyle::kTight)) {
      out.push_back(SkRect::MakeLTRB(static_cast<float>(box.left), static_cast<float>(box.top),
                                     static_cast<float>(box.right), static_cast<float>(box.bottom)));
    }
    return;
  }
  if (!paragraph) return;
  for (const auto& box : paragraph->getRectsForRange(first, last, RectHeightStyle::kMax,
                                                     RectWidthStyle::kTight)) {
    out.push_back(box.rect);
  }
}

void paintTextFade(SkCanvas* canvas, double x, double y, skia::textlayout::Paragraph* paragraph,
                   peach_text::AttributedParagraph* attributed, std::span<const peach_text::WordFadeSpan> ink) {
  if (!canvas) return;
  SkPaint mask;
  mask.setBlendMode(SkBlendMode::kDstIn);
  std::vector<SkRect> boxes;
  for (const auto& span : ink) {
    boxes.clear();
    paragraphRangeRects(paragraph, attributed, span.start, span.end, boxes);
    mask.setAlphaf(std::isfinite(span.alpha) ? std::clamp(static_cast<float>(span.alpha), 0.0f, 1.0f) : 0.0f);
    for (const auto& box : boxes) canvas->drawRect(box.makeOffset(x, y), mask);
  }
}


namespace {
SkRect rect(double x, double y, double width, double height) {
  return SkRect::MakeLTRB(x, y, x + width, y + height);
}
}
std::shared_ptr<paragraph::Paragraph> AttributedParagraph::markerProgram(
    const uint8_t* program, size_t length, int& status) const {
  auto marker = buildProgram(collection_, program, length, &status);
  if (marker) marker->layout(1e7);
  return marker;
}

void AttributedParagraph::drawDecorations(SkCanvas* canvas, double x, double y, double scale) const {
  if (!canvas) return;
  SkPaint paint;
  paint.setAntiAlias(true);
  for (size_t index = 0; index < fragments_.size(); ++index) {
    const auto& fragment = fragments_[index];
    if (fragment.style.style >= decorations_.size()) continue;
    const auto& style = decorations_[fragment.style.style];
    if (!style.background) continue;
    double bottom = fragment.top + fragment.height;
    while (index + 1 < fragments_.size()) {
      const auto& next = fragments_[index + 1];
      if (next.style.style >= decorations_.size()) break;
      const auto& nextStyle = decorations_[next.style.style];
      if (!nextStyle.background || nextStyle.backgroundKey != style.backgroundKey ||
          nextStyle.radius != style.radius) break;
      bottom = next.top + next.height;
      ++index;
    }
    if (std::isfinite(width_) && width_ > 0) {
      paint.setColor4f(style.backgroundColor);
      canvas->drawRRect(SkRRect::MakeRectXY(rect(x, y + fragment.top,
          width_, bottom - fragment.top), style.radius, style.radius), paint);
    }
  }
  for (const auto& fragment : fragments_) {
    if (fragment.style.style >= decorations_.size()) continue;
    const auto& style = decorations_[fragment.style.style];
    if (style.quote) {
      paint.setColor4f(style.quoteColor);
      canvas->drawRect(rect(x, y + fragment.top, style.quoteWidth, fragment.height), paint);
    }
    if (!fragment.first || !style.markerKind || !fragment.paragraph) continue;
    std::vector<paragraph::LineMetrics> lines;
    fragment.paragraph->getLineMetrics(lines);
    const double baseline = lines.empty() ? fragment.paragraph->getAlphabeticBaseline() : lines[0].fBaseline;
    const double ascent = lines.empty() ? baseline : lines[0].fAscent;
    const double lineHeight = lines.empty() ? fragment.paragraph->getHeight() : lines[0].fHeight;
    const double height = std::min(lineHeight, style.referenceHeight);
    const double centerY = y + fragment.y + baseline - ascent + lineHeight - height / 2;
    const double indent = fragment.style.firstIndent;
    if (style.markerKind == 1 && std::isfinite(style.size) && style.size > 0) {
      paint.setColor4f(style.markerColor);
      canvas->drawCircle(x + indent - style.gap - style.size / 2, centerY, style.size / 2, paint);
    } else if (style.markerKind == 2 && style.image && style.image->width() > 0 && style.image->height() > 0) {
      const double size = std::min(style.size, height);
      if (std::isfinite(size) && size > 0) {
        paint.setColor(SK_ColorWHITE);
        canvas->drawImageRect(style.image, SkRect::MakeWH(style.image->width(), style.image->height()),
            rect(x + indent - style.gap - size, centerY - size / 2, size, size),
            SkSamplingOptions(), &paint, SkCanvas::kStrict_SrcRectConstraint);
      }
    } else if (style.markerKind == 3 && style.marker) {
      style.marker->paint(canvas, x + indent - style.gap - style.marker->getLongestLine() / 2,
          y + fragment.y + baseline - style.marker->getAlphabeticBaseline(), scale);
    }
  }
}

SkRect AttributedParagraph::inkBounds() const {
  SkRect ink = SkRect::MakeEmpty();
  for (const auto& fragment : fragments_) {
    if (!fragment.paragraph) continue;
    SkRect local = SkRect::MakeEmpty();
    std::vector<paragraph::LineMetrics> lines;
    fragment.paragraph->getLineMetrics(lines);
    for (const auto& line : lines) {
      local.join(SkRect::MakeLTRB(line.fLeft, line.fBaseline - line.fAscent,
          line.fLeft + line.fWidth, line.fBaseline + line.fDescent));
      for (const auto& [start, style] : line.fLineMetrics) {
        const auto& font = style.font_metrics;
        local.join(SkRect::MakeLTRB(line.fLeft, line.fBaseline + font.fTop,
            line.fLeft + line.fWidth, line.fBaseline + std::max(font.fBottom,
                font.fUnderlinePosition + font.fUnderlineThickness * 3)));
      }
    }
    fragment.paragraph->visit([&](int, const paragraph::Paragraph::VisitorInfo* run) {
      if (!run || run->count <= 0 || !run->glyphs || !run->positions) return;
      std::vector<SkRect> bounds(run->count);
      run->font.getBounds({run->glyphs, bounds.size()}, bounds, nullptr);
      for (int index = 0; index < run->count; ++index)
        local.join(bounds[index].makeOffset(run->origin + run->positions[index]));
    });
    ink.join(local.makeOffset(fragment.x, fragment.y));
    if (fragment.style.style >= decorations_.size()) continue;
    const auto& style = decorations_[fragment.style.style];
    if (style.background) ink.join(rect(0, fragment.top, width_, fragment.height));
    if (style.quote) ink.join(rect(0, fragment.top, style.quoteWidth, fragment.height));
    if (!fragment.first || !style.markerKind) continue;
    const double baseline = lines.empty() ? fragment.paragraph->getAlphabeticBaseline() : lines[0].fBaseline;
    const double ascent = lines.empty() ? baseline : lines[0].fAscent;
    const double lineHeight = lines.empty() ? fragment.paragraph->getHeight() : lines[0].fHeight;
    const double height = std::min(lineHeight, style.referenceHeight);
    const double centerY = fragment.y + baseline - ascent + lineHeight - height / 2;
    if (style.markerKind == 1 || (style.markerKind == 2 && style.image)) {
      const double size = style.markerKind == 1 ? style.size : std::min(style.size, height);
      ink.join(rect(fragment.style.firstIndent - style.gap - size, centerY - size / 2, size, size));
    } else if (style.markerKind == 3 && style.marker) {
      const double width = style.marker->getLongestLine();
      ink.join(rect(fragment.style.firstIndent - style.gap - width / 2,
          fragment.y + baseline - style.marker->getAlphabeticBaseline(), width, style.marker->getHeight()));
    }
  }
  return ink;
}
}
