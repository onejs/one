#include "core.h"
#include "css.h"
#include <algorithm>
#include <cmath>

bool peach_core_impl::domTextSize(peach_core* core, int slot, double width, double* out) {
  const auto found = core->domText.find(slot);
  if (found == core->domText.end() || !(found->second.flags & PEACH_DOM_TEXT_MULTILINE)) return false;
  const auto& field = found->second;
  double fontSize = 16, lineHeight = 19;
  bool content = false;
#ifndef PEACH_NO_CSS_CASCADE
  const auto metrics = cssStyleFieldMetrics(core, slot);
  fontSize = metrics.fontSize;
  lineHeight = metrics.lineHeight;
  content = metrics.content;
#endif
  if (content && core->leafMeasurer.measures_dom_text) return false;
  const double advance = std::max(1.0, fontSize * 0.6);
  double lines = field.rows;
  double columns = 20;
  if (content) {
    lines = 0;
    columns = 1;
    const double limit = std::isfinite(width) ? std::max(1.0, std::floor(width / advance)) : INFINITY;
    size_t start = 0;
    for (size_t end = 0; end <= field.value.size(); ++end) {
      if (end != field.value.size() && field.value[end] != u'\n') continue;
      const double count = double(end - start);
      columns = std::max(columns, std::min(count, limit));
      lines += std::max(1.0, std::ceil(count / limit));
      start = end + 1;
    }
  }
  out[0] = columns * advance;
  out[1] = lines * lineHeight;
  return true;
}
