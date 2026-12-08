#pragma once
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "modules/skparagraph/include/Paragraph.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string_view>
#include <vector>

namespace peach_text {
using skia::textlayout::LineMetrics;
using skia::textlayout::Paragraph;
using skia::textlayout::RectHeightStyle;
using skia::textlayout::RectWidthStyle;

struct Pill {
  size_t start, end;
  SkColor4f color;
  double radius, padding;
  double endKern = 0;
};
struct PillText {
  std::vector<Pill> pills;
  std::vector<std::pair<size_t, double>> kerns;

  void add(size_t start, size_t end, SkColor4f color, double radius, double padding) {
    if (end <= start) return;
    if (!pills.empty()) {
      auto& previous = pills.back();
      if (previous.end == start && previous.color == color && previous.radius == radius &&
          previous.padding == padding) {
        previous.end = end;
        return;
      }
    }
    pills.push_back({start, end, color, radius, padding});
  }

  template<class Char>
  static size_t beforeCharacter(std::basic_string_view<Char> text, size_t offset) {
    size_t at = offset - 1;
    if constexpr (sizeof(Char) == 1) {
      while (at && (static_cast<unsigned char>(text[at]) & 0xc0) == 0x80) --at;
    } else if (at && text[at] >= 0xdc00 && text[at] < 0xe000 &&
               text[at - 1] >= 0xd800 && text[at - 1] < 0xdc00) {
      --at;
    }
    return at;
  }

  // textkit puts a padded range's two advances on its preceding and last characters
  template<class Char>
  void space(std::basic_string_view<Char> text) {
    const auto breaks = [&](size_t at) { return text[at] == '\n' || text[at] == '\r'; };
    std::map<size_t, double> kerns;
    for (size_t index = 0; index < pills.size(); ++index) {
      auto& pill = pills[index];
      if (pill.padding <= 0) continue;
      if (pill.start > 0) {
        const size_t before = beforeCharacter(text, pill.start);
        if (!breaks(before)) {
          kerns[before] += pill.padding;
          if (index > 0 && pills[index - 1].end == pill.start) pills[index - 1].endKern += pill.padding;
        }
      }
      if (pill.end < text.size() && !breaks(pill.end)) {
        kerns[beforeCharacter(text, pill.end)] += pill.padding;
        pill.endKern += pill.padding;
      }
    }
    this->kerns.assign(kerns.begin(), kerns.end());
  }
};

template<class Units>
inline std::vector<float> pillLineShifts(const std::vector<LineMetrics>& lines,
    const std::vector<Pill>& pills, double width, Units utf16) {
  std::vector<float> shifts;
  std::vector<std::array<size_t, 2>> units;
  for (const auto& pill : pills) units.push_back({utf16(pill.start), utf16(pill.end)});
  const auto paddingAt = [&](size_t unit, bool trailing) -> double {
    for (size_t index = 0; index < pills.size(); ++index)
      if (pills[index].padding > 0 && units[index][0] <= unit && unit < units[index][1] &&
          (!trailing || unit + 1 < units[index][1] || pills[index].endKern == 0))
        return pills[index].padding;
    return 0;
  };
  for (size_t index = 0; index < lines.size(); ++index) {
    const auto& line = lines[index];
    if (line.fEndExcludingWhitespaces <= line.fStartIndex) continue;
    const double left = paddingAt(line.fStartIndex, false);
    if (left == 0) continue;
    const double right = paddingAt(line.fEndExcludingWhitespaces - 1, true);
    const double slack = std::max(0.0, width - line.fWidth);
    if (slack == 0) continue;
    if (shifts.empty()) shifts.resize(lines.size());
    const double available = slack < left + right && right > 0 ? slack * 0.5 : slack;
    shifts[index] = std::min(left, available);
  }
  return shifts;
}
// each pill line by line in the paragraph's content box: its glyph bounds less
// trailing whitespace and the padding kerned after it, widened by the padding,
// from 2 to 3pt over the cap height down to the descender, inside the line
// fragment (PeachText.mm pillVerticalBounds)
template<class Char, class Units>
inline void drawPills(SkCanvas* canvas, Paragraph& paragraph, std::basic_string_view<Char> text, Units utf16,
    const std::vector<Pill>& pills, const std::vector<LineMetrics>& lines,
    const std::vector<float>& shifts, double width) {
  SkPaint paint;
  paint.setAntiAlias(true);
  for (const auto& pill : pills) {
    size_t end = pill.end;
    while (end > pill.start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\n' || text[end - 1] == '\r')) --end;
    if (end == pill.start) continue;
    const auto first = utf16(pill.start);
    const auto boxes = paragraph.getRectsForRange(first, utf16(end),
        RectHeightStyle::kTight, RectWidthStyle::kTight);
    const auto font = paragraph.getFontAtUTF16Offset(first);
    SkFontMetrics metrics;
    font.getMetrics(&metrics);
    for (size_t index = 0; index < lines.size(); ++index) {
      const auto& line = lines[index];
      const double top = line.fBaseline - line.fAscent;
      const double bottom = line.fBaseline + line.fDescent;
      double left = INFINITY, right = -INFINITY;
      for (const auto& box : boxes) {
        const double middle = (box.rect.fTop + box.rect.fBottom) / 2;
        if (middle < top || middle >= bottom) continue;
        left = std::min<double>(left, box.rect.fLeft);
        right = std::max<double>(right, box.rect.fRight);
      }
      if (!(left < right)) continue;
      // the padding kerned after the pill's last character sits on that character's line
      const double last = (boxes.back().rect.fTop + boxes.back().rect.fBottom) / 2;
      if (end == pill.end && last >= top && last < bottom) right -= pill.endKern;
      if (!shifts.empty()) {
        left += shifts[index];
        right += shifts[index];
      }
      const double capHeight = metrics.fCapHeight > 0 ? metrics.fCapHeight : (bottom - top) * 0.55;
      const double descent = metrics.fDescent > 0 ? metrics.fDescent : (bottom - top) * 0.16;
      const double padTop = std::max(2.0, std::min(3.0, capHeight * 0.28));
      const double padBottom = std::max(descent + 0.5, padTop);
      double pillTop = std::max(top + 1, line.fBaseline - capHeight - padTop);
      double pillBottom = std::min(bottom - 1, line.fBaseline + padBottom);
      if (pillBottom <= pillTop) {
        pillTop = top + 0.5;
        pillBottom = bottom - 0.5;
      }
      const auto rect = SkRect::MakeLTRB(std::max(0.0, left - pill.padding), pillTop,
          std::min(width, right + pill.padding), pillBottom);
      if (rect.isEmpty()) continue;
      const double radius = std::min({pill.radius, rect.width() * 0.5, rect.height() * 0.5});
      paint.setColor4f(pill.color);
      canvas->drawRRect(SkRRect::MakeRectXY(rect, radius, radius), paint);
    }
  }
}
}  // namespace peach_text
