#pragma once
#include <array>
#include <cmath>
#include "../core/style/text_style.h"
#include "text_measurements.h"
namespace peach_text {
inline double textViewCaretHeight(double lineHeight, double scale) {
  return std::ceil(lineHeight * scale + 5 - 1e-6) / scale;
}

// TXT2 previously repeated the attributed flag (0 or 1) in the span lane.
constexpr double kLineSpan = 0, kTextFieldSpan = 2, kTextViewSpan = 3;
inline void setSelectionSpan(double* record, double span) {
  const double natural = record[6], scale = record[7];
  record[33] = record[34] = 0;
  if (!std::isfinite(natural) || !(scale > 0)) return;
  if (span == kTextFieldSpan) {
    // a field excludes the point above and third below its caret.
    record[33] = std::ceil((natural + 5.0 / 3) * scale - 1e-6) / scale - 4.0 / 3;
  } else if (span == kTextViewSpan) {
    record[33] = textViewCaretHeight(natural, scale);
    record[34] = 1;
  }
}

struct SelectionStyle {
  double height = 0, fontSize = 16, parentWidth = 0, x = 0;
  int align = 0;
  bool rtl = false, input = false, field = false, placeholder = false;
  bool readonly = false, hidden = false;
  void textStyle(const double* t) {
    using namespace peach_style_store;
    fontSize = t[kTOutHasFontSize] && t[kTOutFontSize] > 0 ? t[kTOutFontSize] : 16;
    const auto direction = paragraphDirection(t[kTOutHasWritingDirection] ? int(t[kTOutWritingDirection]) : -1);
    align = paragraphAlignment(t[kTOutHasTextAlign] ? int(t[kTOutTextAlign]) : -1, direction);
    rtl = direction == 0u;
  }
};
inline std::array<double, 30> selectionOptions(const double* record, const SelectionStyle& style) {
  std::array<double, 30> out{};
  for (int i = 0; i < 4; ++i) out[i] = record[i + 2];
  out[4] = style.height;
  out[5] = style.fontSize;
  out[6] = record[33];
  out[7] = record[11];
  out[8] = style.field;
  out[9] = style.placeholder;
  out[10] = record[6];
  out[11] = record[7];
  out[12] = style.align;
  out[13] = style.rtl;
  out[14] = record[10];
  out[15] = record[34];
  out[16] = style.readonly && record[11];
  out[17] = style.input && record[11];
  out[18] = style.hidden;
  out[19] = record[11];
  if (out[19]) { out[20] = 30; out[21] = 10; out[22] = 37; out[23] = 35; }
  out[24] = style.input;
  out[25] = style.parentWidth;
  out[26] = record[8];
  out[27] = record[9];
  out[28] = style.x;
  return out;
}
}
