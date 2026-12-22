#pragma once
#include <array>
#include <cmath>
#include "../core/style/text_style.h"
namespace peach_text {
inline double textViewCaretHeight(double lineHeight, double scale) {
  return std::ceil(lineHeight * scale + 5 - 1e-6) / scale;
}

struct SelectionStyle {
  double height = 0, fontSize = 16, parentWidth = 0, x = 0;
  int align = 0;
  bool rtl = false, input = false, field = false, placeholder = false;
  bool readonly = false, hidden = false;
  void textStyle(const double* t) {
    using namespace peach_style_store;
    fontSize = t[kTOutHasFontSize] && t[kTOutFontSize] > 0 ? t[kTOutFontSize] : 16;
    const int code = t[kTOutTextAlign];
    const int alignments[] = {0, 0, 1, 2, 3, 4, 5};
    align = code >= 0 && code <= 6 ? alignments[code] : 0;
    rtl = t[kTOutWritingDirection] == 2;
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
